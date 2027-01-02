/* A LightDM greeter that looks like Windows 2000's logon screen.
 *
 *   win2k-greeter
 *
 * After yuyukkuri's greeter/win2k-greeter.py in PR #14. LightDM and PAM log
 * the user in; this program only draws Windows 2000's msgina dialogs
 * (greeter/w2kdialog.c) from Windows 2000's files that greeter/install.sh
 * copies: the Logon dialog (folded, as msgina shows it; its Options button
 * grows it by the dial-up row and the Shut Down button), with the user name
 * filled in and the password field holding the focus, so logging on is typing
 * the password and pressing Enter. "Press Ctrl-Alt-Delete to begin" comes first
 * only when the configuration asks for it ("ctrl_alt_del": true in
 * /etc/win4wine/win2k-greeter.json; off by default, as on a Windows 2000
 * machine with DisableCAD set). When those files or LightDM's library are
 * missing, it starts the usual greeter instead ("fallback",
 * lightdm-gtk-greeter by default).
 *
 * With --xp it is XP's classic logon: the same dialogs from XP's msgina.dll on
 * XP's blue, with /etc/win4wine/greeter.json for its configuration; xp-greeter
 * starts it, and it goes back to xp-greeter when XP's files cannot be used.
 *
 * After a right password msgina's status dialog stays on the root window, so
 * that the session's greeter/w2k-splash.c takes over from it; Shut Down shows
 * its "Windows is shutting down..." line.
 *
 * For tests: --assets DIR and --lang LANG stand for the configuration where
 * there is no /etc/win4wine/win2k-greeter.json (--ctrl-alt-del for its
 * "ctrl_alt_del": true), and WIN4WINE_GREETER_FAKE for LightDM (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/win2k-greeter. */
#define _GNU_SOURCE
#include <glib.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xatom.h>

#include "greeter.h"
#include "w2kdialog.h"
#include "welcome.h"
#include "xwin.h"

static W2kScreen *screen;
static W2kAssets *assets;
static gboolean ctrl_alt_del;
static gboolean xp;
static gboolean from_welcome;   /* Ctrl+Alt+Delete was pressed twice on XP's Welcome screen */
static guint32 status_line;     /* of the status dialog shown */
static gboolean leaving;   /* the session starts, or the computer shuts down */
static W2kStatus *status_shown;   /* on this window while its strip moves */
static guint strip_timer;

static cairo_surface_t *render(void)
{
    return leaving || status_shown ? NULL : w2k_render(screen, width, height);
}

/* msgina's status dialog with winlogon's line NUMBER (0: none) over the screen. */
static void show_status(guint32 number)
{
    char *line = number ? w2k_winlogon_string(screen->assets, number) : g_strdup("");
    status_line = number;
    w2k_status_free(status_shown);
    status_shown = w2k_status_new(screen, line, width, height);
    show_now(status_shown->base);
    g_free(line);
}

static gboolean move_strip(void *data)
{
    (void)data;
    cairo_t *cr = cairo_create(status_shown->base);
    w2k_status_wave(status_shown, cr, status_shown->place.x, status_shown->place.y,
                    w2k_status_now(status_shown));
    cairo_destroy(cr);
    show_now(status_shown->base);
    return G_SOURCE_CONTINUE;
}

static void start_strip(void)
{
    strip_timer = g_timeout_add(W2K_STATUS_FRAME_MS, move_strip, NULL);
}

/* msgina moves the strip of its logon dialog too while it checks the password (seen on both). */
static void show_checking(gboolean checking)
{
    if (checking) {
        status_shown = w2k_status_of_page(screen, width, height);
        show_now(status_shown->base);
        start_strip();
    } else if (status_shown) {
        g_source_remove(strip_timer);
        w2k_status_free(status_shown);
        status_shown = NULL;
    }
}

/* ---- the strip between this program and the session's splash --------------------------------- */

static int no_display(Display *d)
{
    (void)d;
    _exit(0);
}

/* For the session's splash, which goes on with the dialog there. */
static void note_dialog(Display *d, const W2kStatus *status, gboolean held)
{
    long place[5] = {status->outer.x, status->outer.y, screen->drag_x, screen->drag_y, held};
    XChangeProperty(d, DefaultRootWindow(d), XInternAtom(d, XWIN_DIALOG, False), XA_INTEGER, 32, PropModeReplace,
                    (unsigned char *)place, 5);
}

/* "--moving-strip ASSETS LANG" ("xp" for XP's files): LightDM ends the greeter some seconds before the session can show its
 * splash. This process stays and moves the strip of the picture that the greeter left on the
 * root window, until a window covers the screen; a minute at most. The dialog can be dragged. LightDM has logind end
 * all of the greeter's session, so it ignores those signals (own_session). */
static int moving_strip(const char *root, const char *lang)
{
    char *problem = NULL;
    char *cache = g_build_filename(g_get_home_dir(), ".cache/win2k-greeter", NULL);
    Display *d = XOpenDisplay(NULL);
    assets = !strcmp(lang, "xp") ? w2k_assets_open_xp(root, cache, &problem) : w2k_assets_open(root, lang, cache, &problem);
    if (!d || !assets)
        return 1;
    /* For start_moving_strip: LightDM may end the greeter now. */
    (void)!write(STDOUT_FILENO, "\n", 1);
    close(STDOUT_FILENO);
    XSetErrorHandler(xwin_ignore_error);
    XSetIOErrorHandler(no_display);
    Window window = DefaultRootWindow(d);
    GC gc = DefaultGC(d, DefaultScreen(d));
    width = DisplayWidth(d, DefaultScreen(d)), height = DisplayHeight(d, DefaultScreen(d));
    screen = w2k_screen_new(assets, "", NULL);
    char *line = w2k_logon_line(assets);
    W2kStatus *status = w2k_status_new(screen, line, width, height);
    Rect r = status->place;
    /* It takes the mouse, unseen: the root window's events may be the window manager's. */
    XSetWindowAttributes unseen = {.override_redirect = True, .event_mask = ButtonPressMask | ButtonReleaseMask |
                                                                            Button1MotionMask};
    Window mouse = XCreateWindow(d, window, 0, 0, width, height, 0, 0, InputOnly, CopyFromParent,
                                 CWOverrideRedirect | CWEventMask, &unseen);
    Pixmap picture = None;
    gboolean held = FALSE;
    XSelectInput(d, window, SubstructureNotifyMask);
    XMapRaised(d, mouse);
    gint64 started = g_get_monotonic_time();
    while (g_get_monotonic_time() - started < 60 * G_USEC_PER_SEC) {
        while (XPending(d)) {
            XEvent e;
            XWindowAttributes a;
            XNextEvent(d, &e);
            if (e.type == ButtonPress && e.xbutton.button == 1) {
                held = w2k_status_press(screen, status, e.xbutton.x_root, e.xbutton.y_root);
            } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
                if (held)
                    note_dialog(d, status, FALSE);
                held = FALSE;
            } else if (e.type == MotionNotify) {
                /* Only the last of the motions that wait, up to another event. */
                XEvent next;
                while (XPending(d) && (XPeekEvent(d, &next), next.type == MotionNotify))
                    XNextEvent(d, &e);
                if (!held || !w2k_status_move(screen, e.xmotion.x_root, e.xmotion.y_root))
                    continue;
                w2k_status_free(status);
                status = w2k_status_new(screen, line, width, height);
                r = status->place;
                cairo_t *cr = cairo_create(status->base);
                w2k_status_wave(status, cr, r.x, r.y, w2k_status_now(status));
                cairo_destroy(cr);
                if (!picture)
                    picture = xwin_set_root_background(d, status->base);
                else {
                    xwin_put_rows(d, picture, status->base, 0, height);
                    XSetWindowBackgroundPixmap(d, window, picture);
                    XClearWindow(d, window);
                }
                note_dialog(d, status, TRUE);
            } else if (e.type == MapNotify && e.xmap.window != mouse && XGetWindowAttributes(d, e.xmap.window, &a) && a.width >= width &&
                a.height >= height)
                return 0;
        }
        cairo_surface_t *part = cairo_image_surface_create(CAIRO_FORMAT_RGB24, r.w, r.h);
        cairo_t *cr = cairo_create(part);
        w2k_status_wave(status, cr, 0, 0, w2k_status_now(status));
        cairo_destroy(cr);
        Pixmap pixmap = xwin_pixmap(d, part);
        XCopyArea(d, pixmap, window, gc, 0, 0, r.w, r.h, r.x, r.y);
        XFreePixmap(d, pixmap);
        XFlush(d);
        cairo_surface_destroy(part);
        struct pollfd p = {ConnectionNumber(d), POLLIN, 0};
        poll(&p, 1, W2K_STATUS_FRAME_MS);
    }
    return 0;
}

static void own_session(void *data)
{
    (void)data;
    setsid();
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
}

static void start_moving_strip(void)
{
    char *program = g_file_read_link("/proc/self/exe", NULL);
    char *lang = xp ? "xp" : assets->language == 0x411 ? "ja" : "en";
    char *command[] = {program, "--moving-strip", assets->root, lang, NULL};
    int ready;
    if (program && g_spawn_async_with_pipes(NULL, command, NULL, G_SPAWN_STDERR_TO_DEV_NULL, own_session, NULL, NULL,
                                            NULL, &ready, NULL, NULL)) {
        /* Until it is connected: the display's authority may go with the greeter. */
        struct pollfd p = {ready, POLLIN, 0};
        poll(&p, 1, 1000);
        close(ready);
    }
    g_free(program);
}

static gboolean *caret(void)
{
    return w2k_field(screen) && !screen->message && !waiting && !leaving ? &screen->caret : NULL;
}

/* XP's big "welcome", which its Welcome screen goes on with. */
static cairo_surface_t *big_welcome(void)
{
    char *cache = g_build_filename(g_get_home_dir(), ".cache/win2k-greeter", NULL), *problem = NULL;
    Assets *files = assets_open(assets->root, cache, &problem);
    g_free(cache);
    if (!files)
        return w2k_background(width, height);
    WelcomeScreen *welcome = welcome_screen_new(files, 96);
    welcome->mode = MODE_WELCOME;
    return welcome_render(welcome, width, height, 1.0);
}

/* ---- authentication ------------------------------------------------------------------------- */

static void on_complete(void *data)
{
    (void)data;
    if (!waiting)
        return;
    waiting = FALSE;
    /* The dialog is enabled again only after the message. */
    screen->authenticating = !ldm_is_authenticated();
    show_checking(FALSE);
    screen->pressed = 0;
    if (ldm_is_authenticated()) {
        char *session = session_of(screen->user->str);
        /* The status dialog, with which the session's splash (greeter/w2k-splash.c)
         * goes on. Another shell's session gets the desktop's colour. */
        if (from_welcome)
            leave_behind(big_welcome());
        else if (session && g_str_has_prefix(session, xp ? "xp-shell" : "win2k-shell")) {
            char *line = w2k_logon_line(screen->assets);
            W2kStatus *status = w2k_status_new(screen, line, width, height);
            g_free(line);
            leave_behind(cairo_surface_reference(status->base));
            w2k_status_free(status);
            start_moving_strip();
        } else
            leave_behind(w2k_background(width, height));
        start_session(session);
        g_free(session);
        return;
    }
    /* msgina: "The system could not log you on..." in a message box; the password is cleared, on Windows 2000
     * when the message is closed (measured). */
    gboolean japanese = screen->assets->language == 0x411;
    char *none = no_password_yet(screen->user->str)
                     ? g_strconcat(NO_PASSWORD_TITLE(japanese), "\n", NO_PASSWORD_TEXT(japanese), NULL)
                     : NULL;
    w2k_set_message(screen, w2k_string(screen->assets, W2K_IDS_LOGONTITLE),
                    none ? none : w2k_string(screen->assets, W2K_IDS_WRONG));
    g_free(none);
    if (xp)
        g_string_truncate(screen->password, 0);
    screen->focus = W2K_IDC_PASSWORD;
    refresh();
    draw();
}

/* ---- input ---------------------------------------------------------------------------------- */

static void note_strip(void)
{
    Display *other = XOpenDisplay(NULL);
    if (other) {
        Rect r = status_shown->place;
        xwin_note_strip(other, r.x, r.y, r.w, r.h);
        XCloseDisplay(other);
    }
}

static void not_off(void)
{
    leaving = FALSE;
    show_checking(FALSE);   /* the status dialog goes */
    w2k_close_over(screen, W2K_IDC_PASSWORD);
}

static void power_off(gboolean (*command)(void))
{
    /* winlogon's "Windows is shutting down..." while systemd takes over. */
    show_status(W2K_IDS_STATUS_SHUTDOWN);
    if (!leaving)
        start_strip();
    note_strip();
    leaving = TRUE;
    stay_until_off(cairo_surface_reference(status_shown->base), command, not_off);
}

static gboolean next_help_picture(void *data)
{
    (void)data;
    if (screen->page != W2K_HELP)
        return G_SOURCE_REMOVE;
    refresh();
    draw();
    g_timeout_add(w2k_help_wait(screen), next_help_picture, NULL);
    return G_SOURCE_REMOVE;
}

static void open_help(void)
{
    if (w2k_open_help(screen))
        g_timeout_add(w2k_help_wait(screen), next_help_picture, NULL);
    refresh();
}

/* Back to where the logon dialog came from. */
static void cancel_logon(void)
{
    if (from_welcome) {
        char *program = sibling_program("win4wine-xp-greeter", "xp-greeter");
        gboolean installed = g_file_test(WELCOME_CONFIG, G_FILE_TEST_EXISTS);
        char *command[] = {program, installed ? NULL : "--assets", assets->root, NULL};
        become(command);
        g_free(program);
    } else {
        w2k_turn_to(screen, W2K_WELCOME, W2K_IDC_HELP_LINK);
        g_string_truncate(screen->password, 0);
    }
}

static void close_message(void)
{
    w2k_set_message(screen, NULL, NULL);
    g_string_truncate(screen->password, 0);
    screen->authenticating = FALSE;
}

static void activate(guint32 id)
{
    W2kScreen *s = screen;

    if (s->page == W2K_WELCOME) {
        if (id == W2K_IDC_HELP_LINK)
            open_help();
    } else if (s->page == W2K_HELP) {
        if (id == W2K_IDOK || id == W2K_IDCANCEL)
            w2k_close_over(s, W2K_IDC_HELP_LINK);
    } else if (s->page == W2K_LOGON) {
        if (id == W2K_IDOK) {
            s->authenticating = log_on(s->user->str, s->password);
            if (s->authenticating && !status_shown)
                show_checking(TRUE);
        } else if (id == W2K_IDC_OPTIONS) {
            s->expanded = !s->expanded;
            s->focus = W2K_IDC_OPTIONS;
        } else if (id == W2K_IDC_DIALUP) {
            s->dialup = !s->dialup;
            s->focus = W2K_IDC_DIALUP;
        } else if (id == W2K_IDC_SHUTDOWN && s->expanded) {
            w2k_open_over(s, W2K_SHUTDOWN, W2K_IDC_ACTION);
            s->action = 0;
            s->combo_open = FALSE;
        }
        else if (id == W2K_IDCANCEL && s->can_cancel)
            cancel_logon();
    } else if (s->page == W2K_SHUTDOWN) {
        s->combo_open = FALSE;
        if (id == W2K_IDOK) {
            guint32 action = s->actions[s->action][0];
            if (action == W2K_IDS_SHUTDOWN)
                power_off(ldm_shutdown);
            else if (action == W2K_IDS_RESTART)
                power_off(ldm_restart);
            else {
                if (action == W2K_IDS_HIBERNATE)
                    ldm_hibernate();
                else
                    ldm_suspend();
                w2k_close_over(s, W2K_IDC_PASSWORD);
            }
        } else if (id == W2K_IDCANCEL) {
            w2k_close_over(s, s->expanded ? W2K_IDC_SHUTDOWN : s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME);
        }
    }
    refresh();
}

static void press(int x, int y)
{
    W2kScreen *s = screen;
    if (leaving) {
        if (status_shown)
            w2k_status_press(s, status_shown, x, y);
        return;
    }
    if (!waiting && w2k_pointer_press(s, width, height, x, y, (pointer_state & ShiftMask) != 0)) {
        refresh();
        return;
    }
    if (s->message) {
        /* The message box is modal: only its OK button answers the pointer. */
        s->message_pressed = w2k_message_ok_hit(s, width, height, x, y);
        refresh();
        return;
    }
    if (waiting)
        return;
    if (s->page == W2K_SHUTDOWN) {
        /* The drop-down takes the press first: on the field it opens or
         * closes, on an item it chooses it, anywhere else it closes. */
        int target = w2k_combo_target(s, width, height, x, y);
        if (s->combo_open) {
            if (target >= 0)
                s->action = target;
            s->combo_open = FALSE;
            refresh();
            return;
        }
        if (target == -2) {
            s->focus = W2K_IDC_ACTION;
            s->combo_open = TRUE;
            s->combo_highlight = s->action;
            refresh();
            return;
        }
    }
    guint32 target = w2k_hit(s, width, height, x, y);
    if (target) {
        s->focus = s->pressed = target;
        s->caret = TRUE;
    }
    refresh();
}

static void release(int x, int y)
{
    W2kScreen *s = screen;
    if (w2k_pointer_release(s))
        return;
    if (s->message) {
        int held = s->message_pressed;
        s->message_pressed = FALSE;
        if (held && w2k_message_ok_hit(s, width, height, x, y) == held)
            close_message();
        refresh();
        return;
    }
    if (!s->pressed)
        return;
    guint32 pressed = s->pressed;
    s->pressed = 0;
    if (w2k_hit(s, width, height, x, y) == pressed)
        activate(pressed);
    refresh();
}

static gboolean motion(int x, int y)
{
    W2kScreen *s = screen;
    if (leaving) {
        if (status_shown && w2k_status_move(s, x, y))
            show_status(status_line);
        return FALSE;
    }
    if (!waiting && w2k_pointer_move(s, width, height, x, y)) {
        refresh();
        return FALSE;
    }
    if (w2k_hover(s, width, height, x, y))
        refresh();
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        int target = w2k_combo_target(s, width, height, x, y);
        if (target >= 0 && target != s->combo_highlight) {
            s->combo_highlight = target;
            refresh();
        }
    }
    return !waiting && !s->message && w2k_hit(s, width, height, x, y) == W2K_IDC_HELP_LINK;
}

static gboolean is_button(guint32 id)
{
    return id == W2K_IDOK || id == W2K_IDCANCEL || id == W2K_IDC_SHUTDOWN || id == W2K_IDC_OPTIONS;
}

static void key(const char *name, gunichar character, unsigned int state)
{
    W2kScreen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    /* Alt combinations type nothing; their letter is still the mnemonic. */
    if (!character && alt && name[0] && !name[1])
        character = (unsigned char)name[0];

    if (waiting || leaving)
        return;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape")) {
            close_message();
            refresh();
        }
        return;
    }
    if (s->page == W2K_WELCOME) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            w2k_turn_to(s, W2K_LOGON, s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME);
            refresh();
        } else if (is(name, "Return", "KP_Enter") || !strcmp(name, "space"))
            activate(W2K_IDC_HELP_LINK);
        return;
    }
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        /* The keys work on the open list's highlight, not on the choice. */
        if (is(name, "Up", "Down"))
            s->combo_highlight = CLAMP(s->combo_highlight + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
        else if (is(name, "Return", "KP_Enter")) {
            s->action = s->combo_highlight;
            s->combo_open = FALSE;
        } else if (is(name, "Escape", "Tab") || !strcmp(name, "ISO_Left_Tab"))
            s->combo_open = FALSE;
        refresh();
        return;
    }
    if (is(name, "Tab", "ISO_Left_Tab")) {
        guint32 order[32];
        int count = w2k_tab_order(s, order, 32), at = 0;
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1;
        for (int i = 0; i < count; i++)
            if (order[i] == s->focus)
                at = i;
        if (count)
            w2k_set_focus(s, order[((at + step) % count + count) % count]);
    } else if (is(name, "Return", "KP_Enter")) {
        /* The focused button, or the default button (OK) when a field or the check box has the focus. */
        activate(is_button(s->focus) ? s->focus : W2K_IDOK);
        return;
    } else if (!strcmp(name, "Escape")) {
        activate(W2K_IDCANCEL);
        return;
    } else if (!strcmp(name, "space") && (is_button(s->focus) || s->focus == W2K_IDC_DIALUP)) {
        activate(s->focus);
        return;
    } else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION &&
               (!strcmp(name, "F4") || (alt && is(name, "Down", "Up")))) {
        s->combo_open = TRUE;
        s->combo_highlight = s->action;
    } else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION && is(name, "Up", "Down")) {
        s->action = CLAMP(s->action + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
    } else if (alt && character) {
        guint32 id = w2k_mnemonic(s, character);
        if (id) {
            activate(id);
            return;
        }
    } else
        w2k_edit_key(s, name, character, ctrl, state & ShiftMask);
    refresh();
}

/* ---- the start ------------------------------------------------------------------------------ */

static char *lang_option;

/* XP's Welcome screen takes over where the classic logon cannot be drawn. */
static void welcome_screen(const char *root, const char *reason)
{
    char *program = sibling_program("win4wine-xp-greeter", "xp-greeter");
    log_line("the classic logon is not available (%s): the Welcome screen", reason);
    g_setenv("WIN4WINE_NO_CLASSIC", "1", TRUE);
    if (root)
        execl(program, program, "--assets", root, (char *)NULL);
    else
        execl(program, program, (char *)NULL);
    g_free(program);
}

static gboolean open_files(const char *root, const char *config, const char *cache, char **problem)
{
    char *lang = config ? json_value(config, "lang") : lang_option;
    if (config)
        /* "ctrl_alt_del": true (anything but what Python calls false) */
        ctrl_alt_del = g_regex_match_simple("\"ctrl_alt_del\"\\s*:", config, 0, 0) &&
                       !g_regex_match_simple("\"ctrl_alt_del\"\\s*:\\s*(false|null|0(\\.0*)?|\"\"|\\[\\s*\\]|"
                                             "\\{\\s*\\})\\s*[,}]", config, 0, 0);
    assets = xp ? w2k_assets_open_xp(root, cache, problem)
                : w2k_assets_open(root, lang ? lang : "ja", cache, problem);
    if (!assets && xp)
        welcome_screen(config ? NULL : root, *problem ? *problem : "its files cannot be read");
    return assets != NULL;
}

static void begin(void)
{
    const char *hint = ldm_last_user();
    screen = w2k_screen_new(assets, hint ? hint : account_count ? accounts[0].name : "", g_get_host_name());
    screen->page = ctrl_alt_del && !from_welcome ? W2K_WELCOME : W2K_LOGON;
    screen->can_cancel = ctrl_alt_del || from_welcome;
    w2k_set_actions(screen, FALSE, ldm_can_suspend(), ldm_can_hibernate());
}

int main(int argc, char **argv)
{
    static const GOptionEntry options[] = {
        {"xp", 0, 0, G_OPTION_ARG_NONE, &xp, "XP's classic logon", NULL},
        {"from-welcome", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &from_welcome, NULL, NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"ctrl-alt-del", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &ctrl_alt_del, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static GreeterScreen logon = {
        .name = "win2k-greeter", .summary = "A LightDM greeter that looks like Windows 2000's logon screen.",
        .config = W2K_CONFIG, .unavailable = "the logon screen is not available", .cursor_theme = "win4wine-win2k",
        .options = options, .open = open_files, .begin = begin, .render = render, .caret = caret, .key = key,
        .motion = motion, .press = press, .release = release, .ldm = {answer_prompt, log_message, on_complete},
    };
    if (argc == 4 && !strcmp(argv[1], "--moving-strip"))
        return moving_strip(argv[2], argv[3]);
    /* XP's configuration and cursors: greeter_run needs them as it starts. */
    if (g_strv_contains((const char *const *)argv, "--xp")) {
        logon.config = WELCOME_CONFIG;
        logon.cursor_theme = "win4wine-xp";
    }
    return greeter_run(&logon, argc, argv);
}
