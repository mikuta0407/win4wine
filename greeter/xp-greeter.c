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
#include <glib-unix.h>
#include <glib.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "ldm.h"
#include "welcome.h"
#include "xwin.h"

/* The pictures chosen in XP's User Accounts (xp-explorer/helpers/useraccounts.c), one per login name. */
#define PICTURES "/var/lib/win4wine/pictures"
#define CARET_BLINK 530     /* ms, Windows' default */
#define LONGEST 127         /* characters of a password, as XP's box takes */
#define TOOLTIP_DELAY 500   /* ms, Windows' default initial delay */
/* XP starts fading the screen about a second after the dialog. */
#define FADE_DELAY 1.0
#define FADE_TIME 2.5

static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs("xp-greeter: ", stderr);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    fflush(stderr);
}

static WelcomeScreen *screen;
static const LdmUser *accounts;
static Display *d;
static Window window;
static int width, height;
static XwinFrame frame;
static Cursor cursor_arrow, cursor_hand;
static gboolean dirty = TRUE;
static double fade_start = -1;   /* when the dialog opened; < 0: not fading */
static guint tooltip_timer;
static int pointer_x, pointer_y;

/* ---- drawing ------------------------------------------------------------------------------ */

static void refresh(void)
{
    dirty = TRUE;
}

static double fade(void)
{
    if (!screen->dialog || fade_start < 0)
        return 1.0;
    return CLAMP((g_get_monotonic_time() / 1e6 - fade_start - FADE_DELAY) / FADE_TIME, 0.0, 1.0);
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused);

/* Xlib reads the events that arrive while it sends a picture into its queue,
 * where the connection's being readable no longer tells of them: they are
 * taken from there when the loop is idle. */
static guint drain_source;

static gboolean drain(gpointer unused)
{
    (void)unused;
    drain_source = 0;
    on_x(-1, G_IO_IN, NULL);
    return G_SOURCE_REMOVE;
}

static void keep_up(void)
{
    if (!drain_source && XEventsQueued(d, QueuedAlready))
        drain_source = g_idle_add(drain, NULL);
}

static void draw(void)
{
    if (!dirty)
        return;
    dirty = FALSE;
    cairo_surface_t *surface = welcome_render(screen, width, height, fade());
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    keep_up();
}

static gboolean blink(gpointer unused)
{
    (void)unused;
    if (screen->selected >= 0 && screen->prompt && !screen->dialog) {
        screen->caret = !screen->caret;
        refresh();
        draw();
    }
    return G_SOURCE_CONTINUE;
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

/* Choose an account (-1: none): LightDM is asked about it. */
static void select_user(int index)
{
    if (ldm_in_authentication())
        ldm_cancel();
    screen->selected = index;
    g_string_truncate(screen->password, 0);
    screen->error = FALSE;
    screen->prompt = FALSE;
    screen->caret = TRUE;
    if (index >= 0)
        ldm_authenticate(accounts[index].name);
    refresh();
}

static void on_prompt(const char *text, gboolean secret, void *data)
{
    (void)data;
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

static void log_on(int index)
{
    char *status = assets_string(screen->assets, MODULE_WINLOGON, 1682), *problem = NULL;

    screen->mode = MODE_LOGON;
    welcome_set_status(screen, status);
    g_free(status);
    screen->hover = -1;
    refresh();
    draw();
    /* The screen stays on the root window while the session starts. A
     * connection of its own: what it leaves behind is kept by the server. */
    Display *other = XOpenDisplay(NULL);
    if (other) {
        cairo_surface_t *surface = welcome_render(screen, width, height, 1.0);
        xwin_set_root_background(other, surface);
        cairo_surface_destroy(surface);
        XCloseDisplay(other);
    }
    char *session = ldm_session_for(accounts[index].session);
    if (!ldm_start_session(session, &problem)) {
        log_line("cannot start session %s: %s", session ? session : "(default)", problem);
        g_free(problem);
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
    if (ldm_is_authenticated()) {
        log_on(index);
        draw();
        return;
    }
    /* XP: the balloon says the password was wrong; the box is empty again. */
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
                if (b == BUTTON_STANDBY && !screen->can_standby)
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
        if (inside(go, x, y))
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

static void dialog_action(WelcomeButton name)
{
    screen->tooltip = BUTTON_NONE;
    if (name == BUTTON_CANCEL) {
        screen->dialog = FALSE;
        fade_start = -1;
    } else if (name == BUTTON_STANDBY && screen->can_standby) {
        screen->dialog = FALSE;
        ldm_suspend();
    } else if (name == BUTTON_OFF) {
        ldm_shutdown();
    } else if (name == BUTTON_RESTART) {
        ldm_restart();
    }
    refresh();
}

static Target pressed;

/* The left button went down. */
static void press(int x, int y)
{
    pressed = target_at(x, y);
    if (pressed.kind == DIALOG) {
        screen->dialog_pressed = pressed.index;
        refresh();
    }
}

/* The left button came up: a click where it also went down. */
static void release(int x, int y)
{
    Target target = target_at(x, y), was = pressed;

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

static gboolean printable(gunichar c)
{
    GUnicodeType type = g_unichar_type(c);
    return c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
                         type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
                         type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                         type == G_UNICODE_SPACE_SEPARATOR);
}

static gboolean is(const char *name, const char *a, const char *b, const char *c)
{
    return !strcmp(name, a) || (b && !strcmp(name, b)) || (c && !strcmp(name, c));
}

/* A key by its X keysym name, with the character it types (0 for none). */
static void key(const char *name, gunichar character)
{
    if (screen->dialog) {
        WelcomeButton order[3];
        int count = 0, current = 0;
        if (screen->can_standby)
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
            WelcomeButton by_letter = letter == 's' ? BUTTON_STANDBY : letter == 'u' ? BUTTON_OFF
                                      : letter == 'r' ? BUTTON_RESTART : BUTTON_NONE;
            if (by_letter != BUTTON_NONE && (by_letter != BUTTON_STANDBY || screen->can_standby))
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
        } else if (!strcmp(name, "BackSpace")) {
            if (screen->password->len) {
                const char *last = g_utf8_prev_char(screen->password->str + screen->password->len);
                g_string_truncate(screen->password, last - screen->password->str);
            }
        } else if (character && printable(character) && g_utf8_strlen(screen->password->str, -1) < LONGEST) {
            g_string_append_unichar(screen->password, character);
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
        refresh();
    } else if (is(name, "Return", "KP_Enter", "space") && (screen->hover >= 0 || screen->count == 1)) {
        select_user(MAX(screen->hover, 0));
    } else if (!strcmp(name, "Escape") && screen->selected >= 0) {
        select_user(-1);
    }
}

/* A request the server refuses (the focus for a window not yet shown) ends nothing. */
static int ignore_errors(Display *display, XErrorEvent *event)
{
    (void)display;
    (void)event;
    return 0;
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused)
{
    (void)fd;
    (void)unused;
    if (condition & (G_IO_HUP | G_IO_ERR))
        exit(0);   /* the X server is gone */
    while (XPending(d)) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == KeyPress) {
            unsigned int character;
            const char *name = xwin_key(d, &e.xkey, &character);
            key(name, character);
        } else if (e.type == MotionNotify) {
            /* Only the last of the motions that wait. */
            while (XCheckTypedWindowEvent(d, window, MotionNotify, &e))
                ;
            gboolean hand = motion(e.xmotion.x, e.xmotion.y);
            XDefineCursor(d, window, hand ? cursor_hand : cursor_arrow);
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            press(e.xbutton.x, e.xbutton.y);
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            release(e.xbutton.x, e.xbutton.y);
        } else if (e.type == ConfigureNotify && e.xconfigure.window == DefaultRootWindow(d) &&
                   (e.xconfigure.width != width || e.xconfigure.height != height)) {
            /* The screen's size changed (a monitor was set up). */
            width = e.xconfigure.width, height = e.xconfigure.height;
            XResizeWindow(d, window, width, height);
            welcome_clear_layers(screen);
            refresh();
        }
    }
    draw();
    XFlush(d);
    return G_SOURCE_CONTINUE;
}

/* The picture NAME chose in XP, or NULL. Every user may write in the folder, so only the account's own file counts. */
static char *chosen_picture(const char *name)
{
    struct passwd *entry = getpwnam(name);
    char *path = g_build_filename(PICTURES, name, NULL);
    struct stat found;
    if (entry && !lstat(path, &found) && S_ISREG(found.st_mode) && found.st_uid == entry->pw_uid && !access(path, R_OK))
        return path;
    g_free(path);
    return NULL;
}

int main(int argc, char **argv)
{
    char *assets_option = NULL, *config = NULL, *root = NULL, *picture_name = NULL, *theme = NULL, *problem = NULL;
    gboolean classic = FALSE;
    GOptionEntry entries[] = {
        {"classic", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &classic, NULL, NULL},
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    /* For tests: the session a user gets (SAVED, DEFAULT, the installed ones). */
    if (argc >= 4 && !strcmp(argv[1], "--login-session")) {
        char *session = ldm_login_session(argv[2], argv + 4, argv[3]);
        printf("%s\n", session ? session : "");
        return 0;
    }
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "A LightDM greeter that looks like XP's Welcome screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, NULL) || argc != 1) {
        fputs("usage: xp-greeter\n", stderr);
        return 2;
    }

    /* The files and the configuration; without them the usual greeter. */
    if (g_file_get_contents(WELCOME_CONFIG, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        picture_name = json_value(config, "picture");
        theme = json_value(config, "cursor_theme");
    } else if (assets_option)
        root = g_strdup(assets_option);
    /* The classic logon is another program; it comes back here, with the
     * variable set, when it cannot be drawn. */
    if ((classic || config_classic_logon(config)) && !g_getenv("WIN4WINE_NO_CLASSIC")) {
        char *program = sibling_program("win4wine-xp-classic-greeter", "win2k-greeter");
        if (assets_option)
            execl(program, program, "--xp", "--assets", assets_option, (char *)NULL);
        else
            execl(program, program, "--xp", (char *)NULL);
        log_line("cannot start the classic logon (%s): the Welcome screen", program);
        g_free(program);
    }
    const char *home = g_getenv("HOME");
    char *cache = g_build_filename(home && *home ? home : "/var/lib/lightdm", ".cache/xp-greeter", NULL);
    Assets *assets = root ? assets_open(root, cache, &problem) : NULL;
    if (!assets) {
        char *reason = g_strdup_printf("the Welcome screen is not available (%s)",
                                       problem ? problem : WELCOME_CONFIG " is missing");
        ldm_fallback("xp-greeter", WELCOME_CONFIG, reason);
    }
    int dpi = config_dpi(config);
    /* XP's cursors (greeter/cursors.c), for this window and the root. */
    if (!theme)
        theme = g_strdup("win4wine-xp");
    char *arrow = g_strdup_printf("/usr/share/icons/%s/cursors/left_ptr", theme);
    if (*theme && g_file_test(arrow, G_FILE_TEST_IS_REGULAR)) {
        g_setenv("XCURSOR_THEME", theme, TRUE);
        g_setenv("XCURSOR_SIZE", dpi > 144 ? "64" : "32", TRUE);   /* XP's cursors double above 144 DPI */
    }
    g_free(arrow);

    static const LdmCallbacks callbacks = {on_prompt, NULL, on_complete};
    int count;
    if (!(d = xwin_open()))
        ldm_fallback("xp-greeter", WELCOME_CONFIG, "cannot start (no display)");
    /* Before LightDM's connection is used, the usual greeter can still take over. */
    if (!ldm_open(&callbacks, NULL, &problem)) {
        char *reason = g_strdup_printf("cannot start (%s)", problem);
        ldm_fallback("xp-greeter", WELCOME_CONFIG, reason);
    }
    XSetErrorHandler(ignore_errors);
    accounts = ldm_users(&count);
    if (!count)
        ldm_fallback("xp-greeter", WELCOME_CONFIG, "cannot start (LightDM lists no users)");

    /* The picture of users without their own: XP's beach.bmp, as the XP prefix gives them. */
    char *standard = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    screen = welcome_screen_new(assets, dpi);
    for (int i = 0; i < count; i++) {
        const char *image = accounts[i].image;
        gboolean own = image && g_file_test(image, G_FILE_TEST_IS_REGULAR) && !access(image, R_OK);
        char *chosen = own ? NULL : chosen_picture(accounts[i].name);
        welcome_add_user(screen, accounts[i].name, accounts[i].display, own ? image : chosen ? chosen : standard);
        g_free(chosen);
    }
    screen->prompt = FALSE;
    screen->can_standby = ldm_can_suspend();

    window = xwin_cover(d, KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask, &width, &height);
    xwin_cursors(d, &cursor_arrow, &cursor_hand);
    XDefineCursor(d, window, cursor_arrow);
    XDefineCursor(d, DefaultRootWindow(d), cursor_arrow);
    XSelectInput(d, DefaultRootWindow(d), StructureNotifyMask);
    XStoreName(d, window, "xp-greeter");
    draw();
    XMapRaised(d, window);
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    XFlush(d);

    g_unix_fd_add(ConnectionNumber(d), G_IO_IN | G_IO_HUP | G_IO_ERR, on_x, NULL);
    g_timeout_add(CARET_BLINK, blink, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}
