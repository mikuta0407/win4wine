/* A LightDM greeter that looks like XP's Welcome screen.
 *
 *   xp-greeter
 *
 * LightDM and PAM log the user in; this program only draws the screen
 * (greeter/welcome.c), from the user's own XP files (greeter/install.sh copies
 * them). When those files or LightDM's library are missing, it starts the
 * usual greeter instead (/etc/win4wine/greeter.json "fallback",
 * lightdm-gtk-greeter by default).
 *
 * With "classic_logon": true in /etc/win4wine/greeter.json it starts XP's
 * classic logon in its place (greeter/win2k-greeter.c --xp).
 *
 * The mouse and the keyboard are XP's: an account is chosen with a click or
 * with the arrow keys and Enter, its password box takes the keys, and "Turn
 * off computer" opens XP's dialog over the screen, which fades behind it.
 *
 * For tests: --assets DIR stands for the configuration's files where there is
 * no /etc/win4wine/greeter.json, and WIN4WINE_GREETER_FAKE for LightDM
 * (greeter/ldm.c); --login-session SAVED DEFAULT INSTALLED... prints the session
 * a user gets.
 *
 * bridge-wm/build.sh builds it into .local/bridge/xp-greeter. */
#define _GNU_SOURCE
#include <glib.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "greeter.h"
#include "textedit.h"
#include "welcome.h"
#include "xwin.h"

#define TOOLTIP_DELAY 500   /* ms, Windows' default initial delay */
/* XP starts fading the screen about a second after the dialog. */
#define FADE_DELAY 1.0
#define FADE_TIME 2.5

static WelcomeScreen *screen;
static Assets *assets;
static TextEdit password_edit;
static const char *test_root;   /* --assets */
static double fade_start = -1;   /* when the dialog opened; < 0: not fading */
static guint tooltip_timer;
static int pointer_x, pointer_y;

/* ---- drawing ------------------------------------------------------------------------------ */

static double fade(void)
{
    if (!screen->dialog || fade_start < 0)
        return 1.0;
    return CLAMP((g_get_monotonic_time() / 1e6 - fade_start - FADE_DELAY) / FADE_TIME, 0.0, 1.0);
}

static cairo_surface_t *render(void)
{
    text_edit_selection(&password_edit, screen->password, &screen->selected_from, &screen->selected_to);
    screen->caret_at = password_edit.at;
    return welcome_render(screen, width, height, fade());
}

static gboolean *caret(void)
{
    return screen->selected >= 0 && screen->prompt && !screen->dialog ? &screen->caret : NULL;
}

static gboolean tick(gpointer unused)
{
    (void)unused;
    /* Measured before the picture: the last one is drawn with the screen fully faded. */
    double reached = fade();
    refresh();
    draw();
    return screen->dialog && reached < 1 ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* ---- authentication ----------------------------------------------------------------------- */

/* The only account was chosen by begin(), and LightDM has not asked for its password yet. */
static gboolean unasked;

/* Choose an account (-1: none): LightDM is asked about it. */
static void select_user(int index)
{
    unasked = FALSE;
    if (ldm_in_authentication())
        ldm_cancel();
    screen->selected = index;
    g_string_truncate(screen->password, 0);
    screen->error = FALSE;
    screen->prompt = FALSE;
    screen->caret = TRUE;
    if (index >= 0)
        ldm_authenticate(accounts[index].name);
    welcome_show_user(screen, width, height, index);
    refresh();
}

static void on_prompt(const char *text, gboolean secret, void *data)
{
    (void)data;
    unasked = FALSE;
    if (secret) {
        screen->prompt = TRUE;
        g_string_truncate(screen->password, 0);
        refresh();
        draw();
    } else {
        /* A question other than the password (we always name the user): answer nothing. */
        log_line("unexpected prompt '%s'", text);
        ldm_cancel();
    }
}

/* XP moves the account from its place in the list to the middle, slowly at the
 * start and the end (logonui's UIFILE: "rectangle | s | mediumfast"). */
#define SLIDE_US 500000

static void slide(void)
{
    gint64 start = g_get_monotonic_time(), passed;

    while (screen->count > 1 && (passed = g_get_monotonic_time() - start) < SLIDE_US) {
        double t = (double)passed / SLIDE_US;
        screen->slide = 1 - t * t * (3 - 2 * t);
        show_now(welcome_render(screen, width, height, 1.0));
        g_usleep(8000);
    }
    screen->slide = 0;
}

static void logged_on(int index)
{
    char *status = assets_string(screen->assets, MODULE_WINLOGON, 1682);

    screen->mode = MODE_LOGON;
    welcome_set_status(screen, status);
    g_free(status);
    screen->hover = -1;
    slide();
    refresh();
    draw();
    leave_behind(welcome_render(screen, width, height, 1.0));
    char *session = session_of(accounts[index].name);
    if (!start_session(session)) {
        screen->mode = MODE_LIST;
        welcome_set_status(screen, "");
        select_user(-1);
    }
    g_free(session);
}

static void on_complete(void *data)
{
    (void)data;
    int index = screen->selected;
    if (index < 0)
        return;
    if (unasked) {
        /* An account without a password: nobody is logged on without a click. */
        select_user(-1);
        draw();
        return;
    }
    if (ldm_is_authenticated()) {
        logged_on(index);
        draw();
        return;
    }
    /* XP: the balloon says the password was wrong; the box is empty again. */
    gboolean none = no_password_yet(accounts[index].name);
    screen->error_title = none ? NO_PASSWORD_TITLE(!screen->assets->english) : NULL;
    screen->error_text = none ? NO_PASSWORD_TEXT(!screen->assets->english) : NULL;
    screen->error = TRUE;
    g_string_truncate(screen->password, 0);
    screen->prompt = FALSE;
    ldm_authenticate(accounts[index].name);
    refresh();
    draw();
}

static void submit(void)
{
    if (screen->prompt && ldm_in_authentication()) {
        screen->prompt = FALSE;
        ldm_respond(screen->password->str);
        refresh();
    }
}

/* ---- the mouse and the keyboard ----------------------------------------------------------- */

/* What is under the pointer. */
typedef enum { NOTHING, USER, GO, POWER, DIALOG } Kind;

typedef struct {
    Kind kind;
    int index;   /* USER: the account; DIALOG: the WelcomeButton */
} Target;

static gboolean same(Target a, Target b)
{
    return a.kind == b.kind && a.index == b.index;
}

static gboolean inside(Rect r, int x, int y)
{
    return r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h;
}

static Target target_at(int x, int y)
{
    Target none = {NOTHING, 0};

    if (screen->dialog) {
        for (WelcomeButton b = BUTTON_STANDBY; b <= BUTTON_CANCEL; b++)
            if (inside(welcome_dialog_rect(screen, width, height, b), x, y)) {
                if (b == BUTTON_STANDBY && !screen->can_standby && !screen->can_hibernate)
                    return none;
                return (Target){DIALOG, b};
            }
        return none;
    }
    if (screen->mode != MODE_LIST)
        return none;
    if (screen->power && inside(welcome_power_rect(screen, width, height), x, y))
        return (Target){POWER, 0};
    if (screen->selected >= 0 && screen->prompt) {
        Rect edit, go;
        welcome_password_rects(screen, width, height, &edit, &go);
        Rect view = welcome_scroll_area(screen, width, height).bar;
        if (inside(go, x, y) && (!view.w || (y >= view.y && y < view.y + view.h)))
            return (Target){GO, 0};
    }
    int index = welcome_item_at(screen, width, height, x, y);
    return index >= 0 ? (Target){USER, index} : none;
}

static gboolean show_tooltip(gpointer name)
{
    tooltip_timer = 0;
    if (screen->dialog && (int)screen->dialog_hover == GPOINTER_TO_INT(name)) {
        screen->tooltip = GPOINTER_TO_INT(name);
        screen->tooltip_x = pointer_x;
        screen->tooltip_y = pointer_y;
        refresh();
        draw();
    }
    return G_SOURCE_REMOVE;
}

/* The pointer moved; whether it is now a hand. */
static gboolean motion(int x, int y)
{
    Target target = target_at(x, y);
    WelcomeButton dialog_hover = target.kind == DIALOG ? target.index : BUTTON_NONE;
    int hover = target.kind == USER ? target.index : -1;
    gboolean power = target.kind == POWER;

    pointer_x = x, pointer_y = y;
    if (screen->mode == MODE_LIST && !screen->dialog) {
        ScrollArea area = welcome_scroll_area(screen, width, height);
        ScrollPart part = scroll_part_at(&screen->scroll, &area, x, y);
        if (scroll_drag(&screen->scroll, &area, y) || part != screen->scroll.hover) {
            screen->scroll.hover = part;
            refresh();
        }
        if (screen->scroll.pressed != SCROLL_NONE)
            return FALSE;
    }
    if (password_edit.held && screen->prompt) {
        text_edit_move(&password_edit, screen->password, welcome_password_at(screen, width, height, x));
        refresh();
        return FALSE;
    }
    if (dialog_hover != screen->dialog_hover) {
        /* The dialog's buttons explain themselves after the pointer rests on them. */
        if (tooltip_timer)
            g_source_remove(tooltip_timer);
        tooltip_timer = 0;
        screen->tooltip = BUTTON_NONE;
        if (dialog_hover == BUTTON_STANDBY || dialog_hover == BUTTON_OFF || dialog_hover == BUTTON_RESTART)
            tooltip_timer = g_timeout_add(TOOLTIP_DELAY, show_tooltip, GINT_TO_POINTER(dialog_hover));
        screen->dialog_hover = dialog_hover;
        refresh();
    }
    if (hover != screen->hover || power != screen->power_hover) {
        screen->hover = hover;
        screen->power_hover = power;
        refresh();
    }
    return target.kind != NOTHING && !(target.kind == USER && target.index == screen->selected);
}

static void open_dialog(void)
{
    screen->dialog = TRUE;
    screen->dialog_focus = BUTTON_OFF;
    screen->dialog_hover = BUTTON_NONE;
    welcome_clear_layers(screen);
    /* The screen behind the dialog as it is now, plain and faded: both at once,
     * so that what the pointer does meanwhile shows in neither. */
    cairo_surface_destroy(welcome_render(screen, width, height, 0.5));
    fade_start = g_get_monotonic_time() / 1e6;
    g_timeout_add(100, tick, NULL);
    refresh();
}

static void hibernate(void)
{
    screen->tooltip = BUTTON_NONE;
    screen->dialog = FALSE;
    ldm_hibernate();
}

/* A Shift key went down or up. */
static void shift(gboolean down)
{
    screen->shift = down;
    if (screen->dialog)
        refresh();
}

/* The session's log-off screen (greeter/xp-splash.c) with "Windows is shutting down...". */
static void not_off(void)
{
    screen->mode = MODE_LIST;
    welcome_set_status(screen, "");
}

static void power_off(gboolean (*command)(void))
{
    char *status = assets_string(screen->assets, MODULE_WINLOGON, 1684);
    screen->dialog = FALSE;
    fade_start = -1;
    screen->mode = MODE_STATUS;
    screen->selected = screen->hover = -1;
    welcome_set_status(screen, status);
    g_free(status);
    cairo_surface_t *shown = welcome_render(screen, width, height, 1.0);
    show_now(shown);
    stay_until_off(shown, command, not_off);
}

static void dialog_action(WelcomeButton name)
{
    screen->tooltip = BUTTON_NONE;
    if (name == BUTTON_CANCEL) {
        screen->dialog = FALSE;
        fade_start = -1;
    } else if (name == BUTTON_STANDBY && welcome_hibernates(screen)) {
        hibernate();
    } else if (name == BUTTON_STANDBY && screen->can_standby) {
        screen->dialog = FALSE;
        ldm_suspend();
    } else if (name == BUTTON_OFF) {
        power_off(ldm_shutdown);
    } else if (name == BUTTON_RESTART) {
        power_off(ldm_restart);
    }
    refresh();
}

static Target pressed;

/* The left button went down. */
static void press(int x, int y)
{
    static gint64 last;
    static int last_x, last_y, clicks;
    Rect box, go;
    if (screen->mode == MODE_LIST && !screen->dialog) {
        ScrollArea area = welcome_scroll_area(screen, width, height);
        if (scroll_press(&screen->scroll, &area, x, y)) {
            refresh();
            return;
        }
    }
    pressed = target_at(x, y);
    if (screen->mode == MODE_LIST && !screen->dialog && screen->selected >= 0 && screen->prompt) {
        welcome_password_rects(screen, width, height, &box, &go);
        if (inside(box, x, y)) {
            /* Windows' double click: half a second, 4 pixels. */
            gint64 now = g_get_monotonic_time();
            gboolean again = now - last < 500000 && ABS(x - last_x) <= 2 && ABS(y - last_y) <= 2;
            clicks = again ? clicks + 1 : 1;
            last = now, last_x = x, last_y = y;
            text_edit_press(&password_edit, screen->password, welcome_password_at(screen, width, height, x),
                            (pointer_state & ShiftMask) != 0, clicks, TRUE);
            screen->caret = TRUE;
            refresh();
        }
    }
    if (pressed.kind == DIALOG) {
        screen->dialog_pressed = pressed.index;
        refresh();
    }
}

/* The left button came up: a click where it also went down. */
static void release(int x, int y)
{
    Target target = target_at(x, y), was = pressed;

    if (screen->scroll.pressed != SCROLL_NONE) {
        screen->scroll.pressed = SCROLL_NONE;
        refresh();
        return;
    }
    if (password_edit.held) {
        password_edit.held = FALSE;
        return;
    }
    screen->dialog_pressed = BUTTON_NONE;
    pressed = (Target){NOTHING, 0};
    if (!same(target, was)) {
        refresh();
        return;
    }
    if (target.kind == NOTHING) {
        if (!screen->dialog && screen->selected >= 0 && welcome_item_at(screen, width, height, x, y) < 0)
            select_user(-1);
    } else if (target.kind == USER) {
        if (target.index != screen->selected)
            select_user(target.index);
    } else if (target.kind == GO) {
        submit();
    } else if (target.kind == POWER) {
        open_dialog();
    } else {
        dialog_action(target.index);
    }
    refresh();
}

static gboolean held(void)
{
    ScrollArea area = welcome_scroll_area(screen, width, height);
    if (scroll_repeat(&screen->scroll, &area, pointer_x, pointer_y))
        refresh();
    return screen->scroll.pressed != SCROLL_NONE;
}

static void wheel(int step)
{
    if (screen->mode != MODE_LIST || screen->dialog)
        return;
    ScrollArea area = welcome_scroll_area(screen, width, height);
    scroll_to(&screen->scroll, &area, screen->scroll.offset + step * SCROLL_WHEEL);
    motion(pointer_x, pointer_y);
    refresh();
}

/* A key by its X keysym name, with the character it types (0 for none). */
static void key(const char *name, gunichar character, unsigned int state)
{
    /* XP: twice Ctrl+Alt+Delete, however far apart, is the way to the classic logon. */
    static int presses;
    if (screen->mode == MODE_LIST && !screen->dialog && (state & ControlMask) && (state & Mod1Mask) &&
        is(name, "Delete", "KP_Delete", NULL)) {
        if (++presses < 2)
            return;
        presses = 0;
        char *program = sibling_program("win4wine-xp-classic-greeter", "win2k-greeter");
        char *command[] = {program, "--xp", "--from-welcome", test_root ? "--assets" : NULL, (char *)test_root, NULL};
        become(command);
        g_free(program);
        return;
    }
    if (screen->dialog) {
        WelcomeButton order[3];
        int count = 0, current = 0;
        if (screen->can_standby || screen->can_hibernate)
            order[count++] = BUTTON_STANDBY;
        order[count++] = BUTTON_OFF;
        order[count++] = BUTTON_RESTART;
        for (int i = 0; i < count; i++)
            if (order[i] == screen->dialog_focus)
                current = i;
        if (!strcmp(name, "Escape")) {
            dialog_action(BUTTON_CANCEL);
        } else if (is(name, "Left", "Right", "Tab") || !strcmp(name, "ISO_Left_Tab")) {
            int step = is(name, "Left", "ISO_Left_Tab", NULL) ? -1 : 1;
            screen->dialog_focus = order[(current + step + count) % count];
        } else if (is(name, "Return", "KP_Enter", "space")) {
            dialog_action(screen->dialog_focus);
        } else if (strlen(name) == 1) {
            char letter = g_ascii_tolower(name[0]);
            WelcomeButton by_letter = letter == 's' && !welcome_hibernates(screen) ? BUTTON_STANDBY : letter == 'u' ? BUTTON_OFF
                                      : letter == 'r' ? BUTTON_RESTART : BUTTON_NONE;
            if (letter == 'h' && screen->can_hibernate)   /* with Shift or without */
                hibernate();
            else if (by_letter != BUTTON_NONE && (by_letter != BUTTON_STANDBY || screen->can_standby))
                dialog_action(by_letter);
        }
        refresh();
        return;
    }
    if (screen->mode != MODE_LIST)
        return;
    if (screen->selected >= 0 && screen->prompt) {
        if (is(name, "Return", "KP_Enter", NULL)) {
            submit();
        } else if (!strcmp(name, "Escape")) {
            select_user(-1);
        } else if (!(state & Mod1Mask)) {
            gsize before = screen->password->len;
            text_edit_key(&password_edit, screen->password, name, character, (state & ControlMask) != 0,
                          (state & ShiftMask) != 0, 127, TRUE);
            if (screen->password->len > before)
                screen->error = FALSE;
        }
        screen->caret = TRUE;
        refresh();
        return;
    }
    if (is(name, "Up", "Down", NULL)) {
        gboolean down = !strcmp(name, "Down");
        int current = screen->hover >= 0 ? screen->hover : down ? -1 : screen->count;
        screen->hover = CLAMP(current + (down ? 1 : -1), 0, screen->count - 1);
        welcome_show_user(screen, width, height, screen->hover);
        refresh();
    } else if (is(name, "Return", "KP_Enter", "space") && (screen->hover >= 0 || screen->count == 1)) {
        select_user(MAX(screen->hover, 0));
    } else if (!strcmp(name, "Escape") && screen->selected >= 0) {
        select_user(-1);
    }
}

/* A request the server refuses (the focus for a window not yet shown) ends nothing. */
static void resized(void)
{
    welcome_clear_layers(screen);
}

/* ---- the start ---------------------------------------------------------------------------- */

static char *standard;   /* the picture of users without their own */
static int dpi;
static gboolean classic;

/* The programs in NAME's locked session, as its lock screen counted them; 0
 * without one. A session that ended without unlocking leaves its file: the
 * user's runtime directory is gone then, and a file from before the start of
 * this computer says nothing. */
static int programs_of(const char *name)
{
    struct passwd *entry = getpwnam(name);
    char *path = g_strdup_printf(WELCOME_SHARED "/.programs-%s", name), *text = NULL;
    char *runtime = entry ? g_strdup_printf("/run/user/%lu", (unsigned long)entry->pw_uid) : NULL;
    struct timespec up = {0};
    struct stat found;
    int count = 0;

    clock_gettime(CLOCK_BOOTTIME, &up);
    if (entry && !lstat(path, &found) && S_ISREG(found.st_mode) && found.st_uid == entry->pw_uid &&
        found.st_size < 16 && found.st_mtime >= time(NULL) - up.tv_sec && !access(runtime, F_OK) &&
        g_file_get_contents(path, &text, NULL, NULL))
        count = CLAMP(atoi(text), 0, 9999);
    g_free(text);
    g_free(runtime);
    g_free(path);
    return count;
}

static gboolean open_files(const char *root, const char *config, const char *cache, char **problem)
{
    /* The classic logon is another program; it comes back here, with the
     * variable set, when it cannot be drawn. */
    if ((classic || config_classic_logon(config)) && !g_getenv("WIN4WINE_NO_CLASSIC")) {
        char *program = sibling_program("win4wine-xp-classic-greeter", "win2k-greeter");
        if (!config)   /* ROOT is --assets */
            execl(program, program, "--xp", "--assets", root, (char *)NULL);
        else
            execl(program, program, "--xp", (char *)NULL);
        log_line("cannot start the classic logon (%s): the Welcome screen", program);
        g_free(program);
    }
    /* XP's beach.bmp, as the XP prefix gives them. */
    test_root = config ? NULL : root;
    char *picture_name = config ? json_value(config, "picture") : NULL;
    standard = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    dpi = config_dpi(config);
    assets = assets_open(root, cache, problem);
    return assets != NULL;
}

static void begin(void)
{
    screen = welcome_screen_new(assets, dpi);
    for (int i = 0; i < account_count; i++) {
        const char *image = accounts[i].image;
        gboolean own = image && g_file_test(image, G_FILE_TEST_IS_REGULAR) && !access(image, R_OK);
        char *chosen = own ? NULL : welcome_chosen_picture(accounts[i].name);
        welcome_add_user(screen, accounts[i].name, accounts[i].display, own ? image : chosen ? chosen : standard);
        welcome_set_programs(screen, i, programs_of(accounts[i].name));
        g_free(chosen);
    }
    screen->prompt = FALSE;
    screen->can_standby = ldm_can_suspend();
    screen->can_hibernate = ldm_can_hibernate();
    /* XP (SP3, one account with a password): its password box is open from the start. */
    if (account_count == 1) {
        screen->selected = 0;
        screen->caret = unasked = TRUE;
        ldm_authenticate(accounts[0].name);
    }
}

int main(int argc, char **argv)
{
    static const GOptionEntry options[] = {
        {"classic", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &classic, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const GreeterScreen xp = {
        .name = "xp-greeter", .summary = "A LightDM greeter that looks like XP's Welcome screen.",
        .config = WELCOME_CONFIG, .unavailable = "the Welcome screen is not available", .cursor_theme = "win4wine-xp",
        .options = options, .large_cursors = TRUE, .needs_users = TRUE, .open = open_files, .begin = begin, .render = render,
        .caret = caret, .key = key, .motion = motion, .press = press, .release = release,
        .wheel = wheel, .shift = shift, .held = held, .resized = resized,
        .ldm = {on_prompt, NULL, on_complete},
    };
    /* For tests: the session a user gets (SAVED, DEFAULT, the installed ones). */
    if (argc >= 4 && !strcmp(argv[1], "--login-session")) {
        char *session = ldm_login_session(argv[2], argv + 4, argv[3]);
        printf("%s\n", session ? session : "");
        return 0;
    }
    return greeter_run(&xp, argc, argv);
}
