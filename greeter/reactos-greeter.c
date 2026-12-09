/* A LightDM greeter that looks like ReactOS's logon screen.
 *
 *   reactos-greeter
 *
 * LightDM and PAM log the user in; this program only draws ReactOS's msgina
 * dialogs (greeter/rosdialog.c) from ReactOS's files that greeter/install.sh
 * copies: "Press Ctrl-Alt-Delete to begin", then the Logon dialog (user name,
 * password, Shut Down). When those files or LightDM's library are missing, it
 * starts the usual greeter instead (/etc/win4wine/reactos-greeter.json
 * "fallback", lightdm-gtk-greeter by default).
 *
 * For tests: --assets DIR and --lang LANG stand for the configuration where
 * there is no /etc/win4wine/reactos-greeter.json (--no-ctrl-alt-del for its
 * "ctrl_alt_del": false), and WIN4WINE_GREETER_FAKE for LightDM
 * (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/reactos-greeter. */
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
#include "rosdialog.h"
#include "xwin.h"

#define NAME "reactos-greeter"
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

static RosScreen *screen;
static const LdmUser *accounts;
static int account_count;
static Display *d;
static Window window;
static int width, height;
static XwinFrame frame;
static gboolean dirty = TRUE;
static gboolean ctrl_alt_del = TRUE;
static gboolean waiting;   /* a password was given and LightDM checks it */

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
    if (!dirty)
        return;
    dirty = FALSE;
    cairo_surface_t *surface = ros_render(screen, width, height);
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    keep_up();
}

static gboolean blink(gpointer unused)
{
    (void)unused;
    if (screen->page == ROS_LOGON && (screen->focus == ROS_IDC_USERNAME || screen->focus == ROS_IDC_PASSWORD) &&
        !screen->message) {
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
    /* The wallpaper stays on the root window while the session starts. A
     * connection of its own: what it leaves behind is kept by the server. */
    Display *other = XOpenDisplay(NULL);
    if (other) {
        cairo_surface_t *surface = ros_background(screen, width, height);
        xwin_set_root_background(other, surface);
        cairo_surface_destroy(surface);
        XCloseDisplay(other);
    }
    for (int i = 0; i < account_count; i++)
        if (!strcmp(accounts[i].name, screen->user->str))
            saved = accounts[i].session;
    char *session = ldm_session_for(saved);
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
    if (ldm_is_authenticated()) {
        start_session();
        return;
    }
    /* msgina: "The system could not log you on..." in a message box; the password is cleared. */
    char *title = ros_string(screen->assets, ROS_IDS_LOGONTITLE), *text = ros_string(screen->assets, ROS_IDS_WRONG);
    ros_set_message(screen, title, text);
    g_free(title);
    g_free(text);
    g_string_truncate(screen->password, 0);
    screen->focus = ROS_IDC_PASSWORD;
    refresh();
    draw();
    XFlush(d);
}

/* ---- input ---------------------------------------------------------------------------------- */

static void activate(guint32 id)
{
    RosScreen *s = screen;

    if (s->page == ROS_LOGON) {
        if (id == ROS_IDOK)
            log_on();
        else if (id == ROS_IDCANCEL) {
            g_string_truncate(s->password, 0);
            s->page = ctrl_alt_del ? ROS_WELCOME : ROS_LOGON;
            s->focus = s->user->len ? ROS_IDC_PASSWORD : ROS_IDC_USERNAME;
        } else if (id == ROS_IDC_SHUTDOWN)
            s->page = ROS_SHUTDOWN, s->focus = ROS_IDC_ACTION, s->action = 0;
    } else if (s->page == ROS_SHUTDOWN) {
        if (id == ROS_IDOK) {
            guint32 action = s->actions[s->action][0];
            if (action == ROS_IDS_SHUTDOWN)
                ldm_shutdown();
            else if (action == ROS_IDS_RESTART)
                ldm_restart();
            else {
                ldm_suspend();
                s->page = ROS_LOGON, s->focus = ROS_IDC_PASSWORD;
            }
        } else if (id == ROS_IDCANCEL)
            s->page = ROS_LOGON, s->focus = ROS_IDC_SHUTDOWN;
    }
    refresh();
}

static void press(int x, int y)
{
    RosScreen *s = screen;
    if (s->message || waiting || s->page == ROS_WELCOME)
        return;
    guint32 target = ros_hit(s, width, height, x, y);
    if (target) {
        s->focus = target;
        if (target != ROS_IDC_USERNAME && target != ROS_IDC_PASSWORD && target != ROS_IDC_DOMAIN &&
            target != ROS_IDC_ACTION)
            s->pressed = target;
    }
    refresh();
}

static void release(int x, int y)
{
    RosScreen *s = screen;
    if (!s->pressed)
        return;
    guint32 pressed = s->pressed;
    s->pressed = 0;
    if (ros_hit(s, width, height, x, y) == pressed)
        activate(pressed);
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

static gboolean is(const char *name, const char *a, const char *b)
{
    return !strcmp(name, a) || (b && !strcmp(name, b));
}

static void key(const char *name, gunichar character, unsigned int state)
{
    RosScreen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    if (waiting)
        return;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape")) {
            ros_set_message(s, NULL, NULL);
            refresh();
        }
        return;
    }
    if (s->page == ROS_WELCOME) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            s->page = ROS_LOGON;
            s->focus = s->user->len ? ROS_IDC_PASSWORD : ROS_IDC_USERNAME;
            refresh();
        }
        return;
    }
    gboolean button = s->focus == ROS_IDOK || s->focus == ROS_IDCANCEL || s->focus == ROS_IDC_SHUTDOWN;
    if (is(name, "Tab", "ISO_Left_Tab")) {
        guint32 order[32];
        int count = ros_tab_order(s, order, 32), at = 0;
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1;
        for (int i = 0; i < count; i++)
            if (order[i] == s->focus)
                at = i;
        if (count)
            s->focus = order[((at + step) % count + count) % count];
    } else if (is(name, "Return", "KP_Enter")) {
        /* The default button (OK), unless another button has the focus. */
        activate(s->focus == ROS_IDCANCEL || s->focus == ROS_IDC_SHUTDOWN ? s->focus : ROS_IDOK);
        return;
    } else if (!strcmp(name, "Escape")) {
        activate(ROS_IDCANCEL);
        return;
    } else if (!strcmp(name, "space") && button) {
        activate(s->focus);
        return;
    } else if (s->page == ROS_SHUTDOWN && is(name, "Up", "Down") && s->focus == ROS_IDC_ACTION) {
        s->action = CLAMP(s->action + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
    } else if (s->page == ROS_LOGON && alt && is(name, "s", "S")) {
        activate(ROS_IDC_SHUTDOWN);
        return;
    } else if (s->page == ROS_LOGON && (s->focus == ROS_IDC_USERNAME || s->focus == ROS_IDC_PASSWORD)) {
        GString *value = s->focus == ROS_IDC_USERNAME ? s->user : s->password;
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
            key(name, character, state);
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            press(e.xbutton.x, e.xbutton.y);
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            release(e.xbutton.x, e.xbutton.y);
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

int main(int argc, char **argv)
{
    char *assets_option = NULL, *lang_option = NULL, *config = NULL, *root = NULL, *lang = NULL, *theme = NULL;
    char *problem = NULL;
    gboolean no_ctrl_alt_del = FALSE;
    GOptionEntry entries[] = {
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"no-ctrl-alt-del", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &no_ctrl_alt_del, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "A LightDM greeter that looks like ReactOS's logon screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, NULL) || argc != 1) {
        fputs("usage: " NAME "\n", stderr);
        return 2;
    }

    /* The files and the configuration; without them the usual greeter. */
    if (g_file_get_contents(ROS_CONFIG, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        lang = json_value(config, "lang");
        theme = json_value(config, "cursor_theme");
        /* "ctrl_alt_del": anything but what Python calls false */
        ctrl_alt_del = !g_regex_match_simple("\"ctrl_alt_del\"\\s*:\\s*(false|null|0(\\.0*)?|\"\"|\\[\\s*\\]|\\{\\s*\\})\\s*[,}]",
                                             config, 0, 0);
    } else if (assets_option) {
        root = g_strdup(assets_option);
        lang = g_strdup(lang_option);
        ctrl_alt_del = !no_ctrl_alt_del;
    }
    const char *home = g_getenv("HOME");
    char *cache = g_build_filename(home && *home ? home : "/var/lib/lightdm", ".cache/reactos-greeter", NULL);
    RosAssets *assets = root ? ros_assets_open(root, lang ? lang : "en", cache, &problem) : NULL;
    if (!assets) {
        char *reason = g_strdup_printf("the logon screen is not available (%s)",
                                       problem ? problem : ROS_CONFIG " is missing");
        ldm_fallback(NAME, ROS_CONFIG, reason);
    }
    /* ReactOS's cursors (greeter/cursors.py), for this window and the root. */
    if (!theme)
        theme = g_strdup("win4wine-reactos");
    char *arrow = g_strdup_printf("/usr/share/icons/%s/cursors/left_ptr", theme);
    if (*theme && g_file_test(arrow, G_FILE_TEST_IS_REGULAR)) {
        g_setenv("XCURSOR_THEME", theme, TRUE);
        g_setenv("XCURSOR_SIZE", "32", TRUE);
    }
    g_free(arrow);

    static const LdmCallbacks callbacks = {on_prompt, on_message, on_complete};
    if (!(d = xwin_open()))
        ldm_fallback(NAME, ROS_CONFIG, "cannot start (no display)");
    /* Before LightDM's connection is used, the usual greeter can still take over. */
    ldm_allow_no_users();   /* the dialog takes any name */
    if (!ldm_open(&callbacks, NULL, &problem)) {
        char *reason = g_strdup_printf("cannot start (%s)", problem);
        ldm_fallback(NAME, ROS_CONFIG, reason);
    }
    XSetErrorHandler(ignore_errors);
    accounts = ldm_users(&account_count);
    const char *hint = ldm_select_user_hint();
    screen = ros_screen_new(assets, hint ? hint : account_count ? accounts[0].name : "", g_get_host_name());
    if (!ctrl_alt_del)
        screen->page = ROS_LOGON;
    if (ldm_can_suspend()) {
        screen->actions[2][0] = ROS_IDS_SLEEP, screen->actions[2][1] = ROS_IDS_SLEEP_DESC;
        screen->action_count = 3;
    }

    Cursor cursor_arrow, cursor_hand;
    window = xwin_cover(d, KeyPressMask | ButtonPressMask | ButtonReleaseMask, &width, &height);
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
