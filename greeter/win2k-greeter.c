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
#include <glib-unix.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "ldm.h"
#include "w2kdialog.h"
#include "xwin.h"

#define NAME "win2k-greeter"
#define CARET_BLINK 530   /* ms, the default caret blink time */
#define LONGEST 127       /* characters of a name or a password */

static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs(NAME ": ", stderr);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    fflush(stderr);
}

static W2kScreen *screen;
static const LdmUser *accounts;
static int account_count;
static Display *d;
static Window window;
static int width, height;
static XwinFrame frame;
static gboolean dirty = TRUE;
static gboolean ctrl_alt_del;
static gboolean xp;
static gboolean waiting;   /* a password was given and LightDM checks it */
static gboolean leaving;   /* the session starts, or the computer shuts down */

static void refresh(void)
{
    dirty = TRUE;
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
    if (!dirty || leaving)
        return;
    dirty = FALSE;
    cairo_surface_t *surface = w2k_render(screen, width, height);
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    keep_up();
}

/* msgina's status dialog with winlogon's line NUMBER (0: none) over the screen. */
static void show_status(guint32 number)
{
    char *line = number ? w2k_winlogon_string(screen->assets, number) : g_strdup("");
    W2kStatus *status = w2k_status_new(screen, line, width, height);
    xwin_present(d, window, &frame, status->base);
    XSync(d, False);
    w2k_status_free(status);
    g_free(line);
}

static gboolean editing(void)
{
    return screen->page == W2K_LOGON && (screen->focus == W2K_IDC_USERNAME || screen->focus == W2K_IDC_PASSWORD);
}

static gboolean blink(gpointer unused)
{
    (void)unused;
    if (editing() && !screen->message && !waiting && !leaving) {
        screen->caret = !screen->caret;
        refresh();
        draw();
        XFlush(d);
    }
    return G_SOURCE_CONTINUE;
}

/* ---- authentication ------------------------------------------------------------------------- */

static void log_on(void)
{
    if (!screen->user->len || waiting)
        return;
    waiting = TRUE;
    screen->authenticating = TRUE;
    if (ldm_in_authentication())
        ldm_cancel();
    ldm_authenticate(screen->user->str);
}

static void on_prompt(const char *text, gboolean secret, void *data)
{
    (void)data;
    if (waiting && secret)
        ldm_respond(screen->password->str);
    else {
        log_line("unexpected prompt '%s'", text);
        ldm_cancel();
    }
}

static void on_message(const char *text, void *data)
{
    (void)data;
    log_line("message: %s", text);
}

static void start_session(void)
{
    char *problem = NULL;
    const char *saved = NULL;
    for (int i = 0; i < account_count; i++)
        if (!strcmp(accounts[i].name, screen->user->str))
            saved = accounts[i].session;
    char *session = ldm_session_for(saved);
    /* The status dialog stays on the root window while the session starts: its
     * splash (greeter/w2k-splash.c) adds the line. Another shell's session gets
     * the desktop's colour. A connection of its own: what it leaves behind is
     * kept by the server. */
    Display *other = XOpenDisplay(NULL);
    if (other) {
        cairo_surface_t *surface;
        if (session && g_str_has_prefix(session, xp ? "xp-shell" : "win2k-shell")) {
            /* XP's has its first line at once; the splash keeps it. */
            char *line = xp ? w2k_winlogon_string(screen->assets, W2K_IDS_STATUS_PERSONAL) : g_strdup("");
            W2kStatus *status = w2k_status_new(screen, line, width, height);
            g_free(line);
            surface = cairo_surface_reference(status->base);
            w2k_status_free(status);
        } else
            surface = w2k_background(width, height);
        xwin_set_root_background(other, surface);
        cairo_surface_destroy(surface);
        XCloseDisplay(other);
    }
    if (!ldm_start_session(session, &problem)) {
        log_line("cannot start session %s: %s", session ? session : "(default)", problem);
        g_free(problem);
    }
    g_free(session);
}

static void on_complete(void *data)
{
    (void)data;
    if (!waiting)
        return;
    waiting = FALSE;
    screen->authenticating = FALSE;
    screen->pressed = 0;
    if (ldm_is_authenticated()) {
        start_session();
        return;
    }
    /* msgina: "The system could not log you on..." in a message box; the password is cleared. */
    w2k_set_message(screen, w2k_string(screen->assets, W2K_IDS_LOGONTITLE),
                    w2k_string(screen->assets, W2K_IDS_WRONG));
    g_string_truncate(screen->password, 0);
    screen->focus = W2K_IDC_PASSWORD;
    refresh();
    draw();
    XFlush(d);
}

/* ---- input ---------------------------------------------------------------------------------- */

static void power_off(void (*command)(void))
{
    /* winlogon's "Windows is shutting down..." while systemd takes over. */
    show_status(W2K_IDS_STATUS_SHUTDOWN);
    leaving = TRUE;
    command();
}

static void activate(guint32 id)
{
    W2kScreen *s = screen;

    if (s->page == W2K_LOGON) {
        if (id == W2K_IDOK)
            log_on();
        else if (id == W2K_IDC_OPTIONS) {
            s->expanded = !s->expanded;
            s->focus = W2K_IDC_OPTIONS;
        } else if (id == W2K_IDC_DIALUP) {
            s->dialup = !s->dialup;
            s->focus = W2K_IDC_DIALUP;
        } else if (id == W2K_IDC_SHUTDOWN && s->expanded) {
            s->page = W2K_SHUTDOWN, s->focus = W2K_IDC_ACTION, s->action = 0;
            s->combo_open = FALSE;
        }
        /* Cancel is disabled in msgina's logon dialog. */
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
                s->page = W2K_LOGON, s->focus = W2K_IDC_PASSWORD;
            }
        } else if (id == W2K_IDCANCEL) {
            s->page = W2K_LOGON;
            s->focus = s->expanded ? W2K_IDC_SHUTDOWN : s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME;
        }
    }
    refresh();
}

static void press(int x, int y)
{
    W2kScreen *s = screen;
    if (s->message) {
        /* The message box is modal: only its OK button answers the pointer. */
        s->message_pressed = w2k_message_ok_hit(s, width, height, x, y);
        refresh();
        return;
    }
    if (waiting || s->page == W2K_WELCOME)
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
        s->focus = target;
        if (target != W2K_IDC_USERNAME && target != W2K_IDC_PASSWORD)
            s->pressed = target;
        s->caret = TRUE;
    }
    refresh();
}

static void release(int x, int y)
{
    W2kScreen *s = screen;
    if (s->message) {
        gboolean held = s->message_pressed;
        s->message_pressed = FALSE;
        if (held && w2k_message_ok_hit(s, width, height, x, y))
            w2k_set_message(s, NULL, NULL);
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

static void motion(int x, int y)
{
    W2kScreen *s = screen;
    if (w2k_hover(s, width, height, x, y))
        refresh();
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        int target = w2k_combo_target(s, width, height, x, y);
        if (target >= 0 && target != s->combo_highlight) {
            s->combo_highlight = target;
            refresh();
        }
    }
}

static gboolean printable(gunichar c)
{
    GUnicodeType type = g_unichar_type(c);
    return c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
                         type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
                         type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                         type == G_UNICODE_SPACE_SEPARATOR);
}

static gboolean is(const char *name, const char *a, const char *b)
{
    return !strcmp(name, a) || (b && !strcmp(name, b));
}

static gboolean is_button(guint32 id)
{
    return id == W2K_IDOK || id == W2K_IDCANCEL || id == W2K_IDC_SHUTDOWN || id == W2K_IDC_OPTIONS;
}

static void key(const char *name, gunichar character, unsigned int state)
{
    W2kScreen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    if (waiting || leaving)
        return;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape")) {
            w2k_set_message(s, NULL, NULL);
            refresh();
        }
        return;
    }
    if (s->page == W2K_WELCOME) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            s->page = W2K_LOGON;
            s->focus = s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME;
            refresh();
        }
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
            s->focus = order[((at + step) % count + count) % count];
        s->caret = TRUE;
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
    } else if (editing()) {
        GString *value = s->focus == W2K_IDC_USERNAME ? s->user : s->password;
        if (!strcmp(name, "BackSpace")) {
            if (value->len)
                g_string_truncate(value, g_utf8_find_prev_char(value->str, value->str + value->len) - value->str);
        } else if (character && printable(character) && !ctrl && g_utf8_strlen(value->str, -1) < LONGEST)
            g_string_append_unichar(value, character);
        s->caret = TRUE;
    }
    refresh();
}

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
            unsigned int character, state = e.xkey.state;
            const char *name = xwin_key(d, &e.xkey, &character);
            /* Alt combinations type nothing; their letter is still the mnemonic. */
            if (!character && (state & Mod1Mask) && name[0] && !name[1])
                character = (unsigned char)name[0];
            key(name, character, state);
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            press(e.xbutton.x, e.xbutton.y);
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            release(e.xbutton.x, e.xbutton.y);
        } else if (e.type == MotionNotify) {
            motion(e.xmotion.x, e.xmotion.y);
        } else if (e.type == ConfigureNotify && e.xconfigure.window == DefaultRootWindow(d) &&
                   (e.xconfigure.width != width || e.xconfigure.height != height)) {
            /* The screen's size changed (a monitor was set up). */
            width = e.xconfigure.width, height = e.xconfigure.height;
            XResizeWindow(d, window, width, height);
            refresh();
        }
    }
    draw();
    XFlush(d);
    return G_SOURCE_CONTINUE;
}

/* XP's Welcome screen takes over where the classic logon cannot be drawn. */
static void welcome_screen(const char *assets, const char *reason)
{
    char *program = sibling_program("win4wine-xp-greeter", "xp-greeter");
    log_line("the classic logon is not available (%s): the Welcome screen", reason);
    g_setenv("WIN4WINE_NO_CLASSIC", "1", TRUE);
    if (assets)
        execl(program, program, "--assets", assets, (char *)NULL);
    else
        execl(program, program, (char *)NULL);
    g_free(program);
}

int main(int argc, char **argv)
{
    char *assets_option = NULL, *lang_option = NULL, *config = NULL, *root = NULL, *lang = NULL, *theme = NULL;
    char *problem = NULL;
    gboolean ctrl_alt_del_option = FALSE;
    GOptionEntry entries[] = {
        {"xp", 0, 0, G_OPTION_ARG_NONE, &xp, "XP's classic logon", NULL},
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"ctrl-alt-del", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &ctrl_alt_del_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "A LightDM greeter that looks like Windows 2000's logon screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, NULL) || argc != 1) {
        fputs("usage: " NAME "\n", stderr);
        return 2;
    }

    /* The files and the configuration; without them the usual greeter. */
    const char *config_file = xp ? WELCOME_CONFIG : W2K_CONFIG;
    if (g_file_get_contents(config_file, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        lang = json_value(config, "lang");
        theme = json_value(config, "cursor_theme");
        /* "ctrl_alt_del": true (anything but what Python calls false) */
        ctrl_alt_del = g_regex_match_simple("\"ctrl_alt_del\"\\s*:", config, 0, 0) &&
                       !g_regex_match_simple("\"ctrl_alt_del\"\\s*:\\s*(false|null|0(\\.0*)?|\"\"|\\[\\s*\\]|\\{\\s*\\})"
                                             "\\s*[,}]", config, 0, 0);
    } else if (assets_option) {
        root = g_strdup(assets_option);
        lang = g_strdup(lang_option);
        ctrl_alt_del = ctrl_alt_del_option;
    }
    const char *home = g_getenv("HOME");
    char *cache = g_build_filename(home && *home ? home : "/var/lib/lightdm", ".cache/win2k-greeter", NULL);
    W2kAssets *assets = !root ? NULL : xp ? w2k_assets_open_xp(root, cache, &problem)
                        : w2k_assets_open(root, lang ? lang : "ja", cache, &problem);
    if (!assets) {
        char *reason = g_strdup_printf("the logon screen is not available (%s)",
                                       problem ? problem : "its configuration is missing");
        if (xp)
            welcome_screen(assets_option, reason);
        ldm_fallback(NAME, config_file, reason);
    }
    /* Windows 2000's cursors (greeter/cursors.c), for this window and the root. */
    if (!theme)
        theme = g_strdup(xp ? "win4wine-xp" : "win4wine-win2k");
    char *arrow = g_strdup_printf("/usr/share/icons/%s/cursors/left_ptr", theme);
    if (*theme && g_file_test(arrow, G_FILE_TEST_IS_REGULAR)) {
        g_setenv("XCURSOR_THEME", theme, TRUE);
        g_setenv("XCURSOR_SIZE", "32", TRUE);
    }
    g_free(arrow);

    static const LdmCallbacks callbacks = {on_prompt, on_message, on_complete};
    if (!(d = xwin_open()))
        ldm_fallback(NAME, config_file, "cannot start (no display)");
    /* Before LightDM's connection is used, the usual greeter can still take over. */
    ldm_allow_no_users();   /* the dialog takes any name */
    if (!ldm_open(&callbacks, NULL, &problem)) {
        char *reason = g_strdup_printf("cannot start (%s)", problem);
        ldm_fallback(NAME, config_file, reason);
    }
    XSetErrorHandler(ignore_errors);
    accounts = ldm_users(&account_count);
    const char *hint = ldm_last_user();
    screen = w2k_screen_new(assets, hint ? hint : account_count ? accounts[0].name : "", g_get_host_name());
    screen->page = ctrl_alt_del ? W2K_WELCOME : W2K_LOGON;
    w2k_set_actions(screen, FALSE, ldm_can_suspend(), ldm_can_hibernate());

    Cursor cursor_arrow, cursor_hand;
    window = xwin_cover(d, KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask, &width, &height);
    xwin_cursors(d, &cursor_arrow, &cursor_hand);
    XDefineCursor(d, window, cursor_arrow);
    XDefineCursor(d, DefaultRootWindow(d), cursor_arrow);
    XSelectInput(d, DefaultRootWindow(d), StructureNotifyMask);
    XStoreName(d, window, NAME);
    draw();
    XMapRaised(d, window);
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    XFlush(d);

    g_unix_fd_add(ConnectionNumber(d), G_IO_IN | G_IO_HUP | G_IO_ERR, on_x, NULL);
    g_timeout_add(CARET_BLINK, blink, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}
