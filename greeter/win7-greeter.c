/* A LightDM greeter that looks like Windows 7's logon screen.
 *
 *   win7-greeter
 *
 * LightDM and PAM log the user in; this program only draws LogonUI's screen
 * (greeter/w7logon.c) from the Windows 7 files that greeter/install.sh --win7
 * copies: the users to choose from when there are several, the chosen user's
 * tile and password field (with Switch User back to the list), the Ease of
 * Access button, the edition's name and the shutdown button with its menu.
 * When those files or LightDM's library are missing, it starts the usual
 * greeter instead (/etc/win4wine/win7-greeter.json "fallback",
 * lightdm-gtk-greeter by default).
 *
 * For tests: --assets DIR stands for the configuration's files where there is
 * no /etc/win4wine/win7-greeter.json, and WIN4WINE_GREETER_FAKE for LightDM
 * (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/win7-greeter. */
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
#include "w7logon.h"
#include "xwin.h"

#define NAME "win7-greeter"
#define CARET_BLINK 530   /* ms, the default caret blink time */
#define LONGEST 127       /* characters of a password */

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

static W7Screen *screen;
static const LdmUser *accounts;
static int account_count;
static Display *d;
static Window window;
static int width, height;
static XwinFrame frame;
static gboolean dirty = TRUE;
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
    cairo_surface_t *surface = w7_render(screen, width, height);
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    keep_up();
}

static gboolean blink(gpointer unused)
{
    (void)unused;
    if (!strcmp(screen->focus, "password") && !screen->message && !screen->menu) {
        screen->caret = !screen->caret;
        refresh();
        draw();
    }
    return G_SOURCE_CONTINUE;
}

/* ---- authentication ------------------------------------------------------------------------- */

static void log_on(void)
{
    if (!*screen->user || waiting)
        return;
    waiting = screen->busy = TRUE;
    if (ldm_in_authentication())
        ldm_cancel();
    ldm_authenticate(screen->user);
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
    /* The background stays on the root window while the session starts. A
     * connection of its own: what it leaves behind is kept by the server. */
    Display *other = XOpenDisplay(NULL);
    if (other) {
        xwin_set_root_background(other, w7_background(screen->assets, width, height));
        XCloseDisplay(other);
    }
    for (int i = 0; i < account_count; i++)
        if (!strcmp(accounts[i].name, screen->user))
            saved = accounts[i].session;
    char *session = ldm_session_for(saved);
    if (!ldm_start_session(session, &problem)) {
        log_line("cannot start session %s: %s", session ? session : "(default)", problem);
        g_free(problem);
        screen->busy = FALSE;
        refresh();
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
        draw();
        return;
    }
    /* LogonUI: "The user name or password is incorrect." with OK, the password cleared. */
    char *text = w7_string(screen->assets, W7_IDS_WRONG);
    screen->busy = FALSE;
    w7_set_message(screen, text);
    g_free(text);
    g_string_truncate(screen->password, 0);
    w7_set(screen->focus, "ok");
    refresh();
    draw();
}

/* ---- input ---------------------------------------------------------------------------------- */

static void open_menu(void)
{
    W7Item items[5];
    int count = 0;
    items[count++] = (W7Item){"restart", w7_string(screen->assets, W7_IDS_RESTART)};
    items[count++] = (W7Item){NULL, g_strdup("")};
    if (ldm_can_suspend())
        items[count++] = (W7Item){"suspend", w7_string(screen->assets, W7_IDS_SLEEP)};
    if (ldm_can_hibernate())
        items[count++] = (W7Item){"hibernate", w7_string(screen->assets, W7_IDS_HIBERNATE)};
    items[count++] = (W7Item){"shutdown", w7_string(screen->assets, W7_IDS_POWER_OFF)};
    w7_set_menu(screen, items, count);
    for (int i = 0; i < count; i++)
        g_free(items[i].text);
}

static void run_action(const char *action)
{
    char *chosen = g_strdup(action);
    w7_set_menu(screen, NULL, 0);
    if (!strcmp(chosen, "restart"))
        ldm_restart();
    else if (!strcmp(chosen, "suspend"))
        ldm_suspend();
    else if (!strcmp(chosen, "hibernate"))
        ldm_hibernate();
    else if (!strcmp(chosen, "shutdown"))
        ldm_shutdown();
    g_free(chosen);
}

static void cancel(void)
{
    if (ldm_in_authentication())
        ldm_cancel();
}

static void activate(const char *target)
{
    W7Screen *s = screen;
    if (g_str_has_prefix(target, "tile:"))
        w7_choose(s, atoi(target + 5));
    else if (!strcmp(target, "tiles"))
        w7_choose(s, s->selected);
    else if (!strcmp(target, "switch")) {
        cancel();
        w7_back_to_list(s);
    } else if (!strcmp(target, "submit"))
        log_on();
    else if (!strcmp(target, "ok")) {
        w7_set_message(s, NULL);
        w7_set(s->focus, "password");
    } else if (!strcmp(target, "shutdown"))
        run_action("shutdown");
    else if (!strcmp(target, "more")) {
        if (s->menu)
            w7_set_menu(s, NULL, 0);
        else
            open_menu();
    }
    /* accessibility: Windows 7 opens its Ease of Access options; there are none here */
    refresh();
}

/* The pointer moved; whether the screen changed. */
static void motion(int x, int y)
{
    W7Screen *s = screen;
    if (s->menu) {
        int hover = w7_menu_hit(s, width, height, x, y);
        if (hover != s->menu_hover) {
            s->menu_hover = hover;
            refresh();
        }
        return;
    }
    char hover[16];
    w7_hit(s, width, height, x, y, hover);
    if (strcmp(hover, s->hover)) {
        w7_set(s->hover, hover);
        refresh();
    }
}

static void press(int x, int y)
{
    W7Screen *s = screen;
    char target[16];
    if (waiting)
        return;
    if (s->menu) {
        int index = w7_menu_hit(s, width, height, x, y);
        if (index >= 0)
            run_action(s->menu[index].action);
        else {
            w7_hit(s, width, height, x, y, target);
            if (strcmp(target, "more"))
                w7_set_menu(s, NULL, 0);
        }
        refresh();
        if (index >= 0 || !s->menu)
            return;
    }
    w7_hit(s, width, height, x, y, target);
    if (g_str_has_prefix(target, "tile:")) {
        w7_set(s->focus, "tiles");
        s->selected = atoi(target + 5);
        w7_set(s->pressed, target);
    } else if (*target) {
        w7_set(s->focus, strcmp(target, "tile") ? target : "password");
        if (strcmp(target, "password"))
            w7_set(s->pressed, target);
    }
    refresh();
}

static void release(int x, int y)
{
    W7Screen *s = screen;
    char pressed[16], target[16];
    if (!*s->pressed)
        return;
    w7_set(pressed, s->pressed);
    w7_set(s->pressed, "");
    w7_hit(s, width, height, x, y, target);
    if (!strcmp(target, pressed))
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
    W7Screen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    if (waiting)
        return;
    if (s->menu) {
        int choices[8], count = 0, current = -1;
        for (int i = 0; i < s->menu_count; i++)
            if (s->menu[i].action) {
                if (i == s->menu_hover)
                    current = count;
                choices[count++] = i;
            }
        if (!strcmp(name, "Escape"))
            w7_set_menu(s, NULL, 0);
        else if (is(name, "Up", "Down") && count) {
            int step = !strcmp(name, "Down") ? 1 : -1;
            s->menu_hover = current >= 0 ? choices[((current + step) % count + count) % count]
                                         : choices[step > 0 ? 0 : count - 1];
        } else if ((is(name, "Return", "KP_Enter") || !strcmp(name, "space")) && s->menu_hover >= 0)
            run_action(s->menu[s->menu_hover].action);
        refresh();
        return;
    }
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            activate("ok");
        return;
    }
    const char *order[8];
    int count = 0;
    if (s->listing)
        order[count++] = "tiles";
    else {
        order[count++] = "password";
        order[count++] = "submit";
        if (s->count > 1)
            order[count++] = "switch";
    }
    order[count++] = "accessibility";
    order[count++] = "shutdown";
    order[count++] = "more";
    gboolean has_switch = !s->listing && s->count > 1;

    if (is(name, "Tab", "ISO_Left_Tab")) {
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1, current = 0;
        for (int i = 0; i < count; i++)
            if (!strcmp(order[i], s->focus))
                current = i;
        w7_set(s->focus, order[((current + step) % count + count) % count]);
    } else if (s->listing && !strcmp(s->focus, "tiles") &&
               (is(name, "Left", "Right") || is(name, "Up", "Down") || is(name, "Home", "End"))) {
        int last = s->count - 1;
        if (is(name, "Left", "Up"))
            s->selected = MAX(0, s->selected - 1);
        else if (is(name, "Right", "Down"))
            s->selected = MIN(last, s->selected + 1);
        else
            s->selected = !strcmp(name, "Home") ? 0 : last;
    } else if (s->listing && !strcmp(s->focus, "tiles") && (is(name, "Return", "KP_Enter") || !strcmp(name, "space"))) {
        activate("tiles");
        return;
    } else if (has_switch && (!strcmp(name, "Escape") || (alt && is(name, "w", "W")))) {
        /* Esc and Switch User's access key: back to the list, the password dropped */
        activate("switch");
        return;
    } else if (is(name, "Return", "KP_Enter")) {
        activate(is(s->focus, "password", "submit") ? "submit" : s->focus);
        return;
    } else if (!strcmp(name, "space") && strcmp(s->focus, "password")) {
        char focus[16];
        w7_set(focus, s->focus);
        activate(focus);
        return;
    } else if (!strcmp(name, "Escape"))
        g_string_truncate(s->password, 0);
    else if (!strcmp(s->focus, "password")) {
        GString *value = s->password;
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
        } else if (e.type == MotionNotify) {
            /* Only the last of the motions that wait. */
            while (XCheckTypedWindowEvent(d, window, MotionNotify, &e))
                ;
            motion(e.xmotion.x, e.xmotion.y);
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
    keep_up();
    return G_SOURCE_CONTINUE;
}

static int by_name(gconstpointer a, gconstpointer b)
{
    char *x = g_utf8_casefold(((const LdmUser *)a)->name, -1), *y = g_utf8_casefold(((const LdmUser *)b)->name, -1);
    int order = strcmp(x, y);
    g_free(x);
    g_free(y);
    return order;
}

int main(int argc, char **argv)
{
    char *assets_option = NULL, *config = NULL, *root = NULL, *theme = NULL, *problem = NULL;
    GOptionEntry entries[] = {
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, "A LightDM greeter that looks like Windows 7's logon screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, NULL) || argc != 1) {
        fputs("usage: " NAME "\n", stderr);
        return 2;
    }

    /* The files and the configuration; without them the usual greeter. */
    if (g_file_get_contents(W7_CONFIG, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        theme = json_value(config, "cursor_theme");
    } else if (assets_option)
        root = g_strdup(assets_option);
    const char *home = g_getenv("HOME");
    char *cache = g_build_filename(home && *home ? home : "/var/lib/lightdm", ".cache/win7-greeter", NULL);
    W7Assets *assets = root ? w7_assets_open(root, cache, &problem) : NULL;
    if (!assets) {
        char *reason = g_strdup_printf("the logon screen is not available (%s)",
                                       problem ? problem : W7_CONFIG " is missing");
        ldm_fallback(NAME, W7_CONFIG, reason);
    }
    /* Windows 7's cursors (greeter/cursors.py), for this window and the root. */
    if (!theme)
        theme = g_strdup("win4wine-win7");
    char *arrow = g_strdup_printf("/usr/share/icons/%s/cursors/left_ptr", theme);
    if (*theme && g_file_test(arrow, G_FILE_TEST_IS_REGULAR)) {
        g_setenv("XCURSOR_THEME", theme, TRUE);
        g_setenv("XCURSOR_SIZE", "32", TRUE);
    }
    g_free(arrow);

    static const LdmCallbacks callbacks = {on_prompt, on_message, on_complete};
    if (!(d = xwin_open()))
        ldm_fallback(NAME, W7_CONFIG, "cannot start (no display)");
    /* Before LightDM's connection is used, the usual greeter can still take over. */
    ldm_allow_no_users();
    if (!ldm_open(&callbacks, NULL, &problem)) {
        char *reason = g_strdup_printf("cannot start (%s)", problem);
        ldm_fallback(NAME, W7_CONFIG, reason);
    }
    XSetErrorHandler(ignore_errors);
    accounts = ldm_users(&account_count);

    /* LogonUI lists the users in name order; LightDM's hint (a user to switch
     * to) goes to that user's tile directly. */
    GArray *sorted = g_array_new(FALSE, FALSE, sizeof(LdmUser));
    g_array_append_vals(sorted, accounts, account_count);
    g_array_sort(sorted, by_name);
    W7User *listed = g_new0(W7User, MAX(1, account_count));
    const char *hint = ldm_select_user_hint(), *name = "", *picture = NULL;
    for (int i = 0; i < account_count; i++) {
        const LdmUser *u = &g_array_index(sorted, LdmUser, i);
        listed[i] = (W7User){u->name, u->image};
        if (hint && !strcmp(hint, u->name))
            name = u->name, picture = u->image;
    }
    screen = w7_screen_new(assets, name, picture, listed, account_count);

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
