/* What the logon screens share (greeter.h). */
#include "greeter.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

#include "welcome.h"
#include "xwin.h"

#define CARET_BLINK 530   /* ms, Windows' default */
#define LONGEST 127       /* characters of a name or a password */

int width, height;
const LdmUser *accounts;
int account_count;
unsigned int pointer_state;
gboolean waiting;

static const GreeterScreen *screen;
static Display *d;
static Window window;
static XwinFrame frame;
static Cursor cursors[2];   /* the arrow and the hand */
static gboolean hand;
static gboolean dirty = TRUE;

void log_line(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fprintf(stderr, "%s: ", screen->name);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    fflush(stderr);
}

/* ---- the window ----------------------------------------------------------------------------- */

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused);

/* Xlib reads the events that arrive while it sends a picture into its queue,
 * where the connection's being readable no longer tells of them: they are
 * taken from there when the loop is idle. */
static guint drain_source;

static gboolean drain(gpointer unused)
{
    drain_source = 0;
    on_x(-1, G_IO_IN, NULL);
    return G_SOURCE_REMOVE;
}

void refresh(void)
{
    dirty = TRUE;
}

void draw(void)
{
    cairo_surface_t *surface = dirty ? screen->render() : NULL;
    if (!surface)
        return;
    dirty = FALSE;
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    if (!drain_source && XEventsQueued(d, QueuedAlready))
        drain_source = g_idle_add(drain, NULL);
}

void show_now(cairo_surface_t *surface)
{
    xwin_present(d, window, &frame, surface);
    XSync(d, False);
}

static gboolean blink(gpointer unused)
{
    gboolean *caret = screen->caret();
    if (caret) {
        *caret = !*caret;
        refresh();
        draw();
    }
    return G_SOURCE_CONTINUE;
}

/* The left button stays down (on a scroll bar's arrow): again after a while, then quickly. */
enum { HELD_FIRST = 400, HELD_NEXT = 50 };
static guint held_timer;

static gboolean held(gpointer first)
{
    gboolean more = screen->held();
    draw();
    if (more && !first)
        return G_SOURCE_CONTINUE;
    held_timer = more ? g_timeout_add(HELD_NEXT, held, NULL) : 0;
    return G_SOURCE_REMOVE;
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused)
{
    if (condition & (G_IO_HUP | G_IO_ERR))
        exit(0);   /* the X server is gone */
    while (XPending(d)) {
        XEvent e;
        XNextEvent(d, &e);
        if ((e.type == KeyPress || e.type == KeyRelease) && screen->shift) {
            KeySym symbol = XLookupKeysym(&e.xkey, 0);
            if (symbol == XK_Shift_L || symbol == XK_Shift_R)
                screen->shift(e.type == KeyPress);
        }
        if (e.type == KeyPress) {
            unsigned int character;
            const char *name = xwin_key(d, &e.xkey, &character);
            screen->key(name, character, e.xkey.state);
        } else if (e.type == MotionNotify) {
            /* Only the last of the motions that wait, up to a button's event. */
            XEvent next;
            while (XPending(d) && (XPeekEvent(d, &next), next.type == MotionNotify))
                XNextEvent(d, &e);
            if (screen->motion(e.xmotion.x, e.xmotion.y) != hand) {
                hand = !hand;
                XDefineCursor(d, window, cursors[hand]);
            }
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            pointer_state = e.xbutton.state;
            screen->press(e.xbutton.x, e.xbutton.y);
            if (screen->held && !held_timer)
                held_timer = g_timeout_add(HELD_FIRST, held, GINT_TO_POINTER(TRUE));
        } else if (e.type == ButtonPress && (e.xbutton.button == 4 || e.xbutton.button == 5)) {
            if (screen->wheel)
                screen->wheel(e.xbutton.button == 4 ? -1 : 1);
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            if (held_timer)
                g_source_remove(held_timer);
            held_timer = 0;
            screen->release(e.xbutton.x, e.xbutton.y);
        } else if (e.type == ConfigureNotify && e.xconfigure.window == DefaultRootWindow(d) &&
                   (e.xconfigure.width != width || e.xconfigure.height != height)) {
            /* The screen's size changed (a monitor was set up). */
            width = e.xconfigure.width, height = e.xconfigure.height;
            XResizeWindow(d, window, width, height);
            if (screen->resized)
                screen->resized();
            refresh();
        }
    }
    draw();
    XFlush(d);
    return G_SOURCE_CONTINUE;
}

gboolean edit(GString *value, const char *name, gunichar character)
{
    if (!strcmp(name, "BackSpace")) {
        if (value->len)
            g_string_truncate(value, g_utf8_prev_char(value->str + value->len) - value->str);
    } else if (character && printable(character) && g_utf8_strlen(value->str, -1) < LONGEST) {
        g_string_append_unichar(value, character);
        return TRUE;
    }
    return FALSE;
}

/* ---- LightDM -------------------------------------------------------------------------------- */

static const GString *given;   /* the password that log_on checks */

gboolean log_on(const char *user, const GString *password)
{
    if (*user && !waiting) {
        waiting = TRUE;
        given = password;
        if (ldm_in_authentication())
            ldm_cancel();
        ldm_authenticate(user);
    }
    return waiting;
}

void answer_prompt(const char *text, gboolean secret, void *data)
{
    if (waiting && secret)
        ldm_respond(given->str);
    else {
        log_line("unexpected prompt '%s'", text);
        ldm_cancel();
    }
}

void log_message(const char *text, void *data)
{
    log_line("message: %s", text);
}

gboolean no_password_yet(const char *user)
{
    /* For tests, with LightDM's stand-in only: another folder than /etc. */
    const char *etc = g_getenv("WIN4WINE_GREETER_FAKE") ? g_getenv("WIN4WINE_GREETER_ETC") : NULL;
    char *list = g_build_filename(etc ? etc : "/etc", "win4wine/no-password-yet", NULL);
    char *shadow = g_build_filename(etc ? etc : "/etc", "shadow", NULL), *text = NULL;
    struct stat listed, changed;
    gboolean found = FALSE;

    /* A password set without the root helper is newer than its list. */
    if (user && !stat(list, &listed) && !stat(shadow, &changed) &&
        (listed.st_mtim.tv_sec > changed.st_mtim.tv_sec ||
         (listed.st_mtim.tv_sec == changed.st_mtim.tv_sec && listed.st_mtim.tv_nsec >= changed.st_mtim.tv_nsec)) &&
        g_file_get_contents(list, &text, NULL, NULL)) {
        char **names = g_strsplit(text, "\n", -1);
        found = *user && g_strv_contains((const char *const *)names, user);
        g_strfreev(names);
    }
    g_free(text);
    g_free(shadow);
    g_free(list);
    return found;
}

char *session_of(const char *user)
{
    const char *saved = NULL;
    for (int i = 0; i < account_count; i++)
        if (!strcmp(accounts[i].name, user))
            saved = accounts[i].session;
    return ldm_session_for(saved);
}

gboolean start_session(const char *session)
{
    char *problem = NULL;
    if (ldm_start_session(session, &problem))
        return TRUE;
    log_line("cannot start session %s: %s", session ? session : "(default)", problem);
    g_free(problem);
    return FALSE;
}

void leave_behind(cairo_surface_t *surface)
{
    /* A connection of its own: what it leaves behind is kept by the server. */
    Display *other = XOpenDisplay(NULL);
    if (other) {
        xwin_set_root_background(other, surface);
        XCloseDisplay(other);
    }
    cairo_surface_destroy(surface);
}

/* The X server ends this program before that. */
static void stay(int number)
{
    (void)number;
    alarm(30);
}

static gboolean (*power_command)(void);
static void (*power_refused)(void);

static gboolean go_on(void *data)
{
    (void)data;
    signal(SIGTERM, SIG_DFL);
    signal(SIGHUP, SIG_DFL);
    log_line("the system refused to go off");
    power_refused();
    refresh();
    draw();
    return G_SOURCE_REMOVE;
}

/* LightDM's library waits for logind's answer: the screen goes on meanwhile. */
static void *ask_power_off(void *data)
{
    (void)data;
    if (!power_command())
        g_idle_add(go_on, NULL);
    return NULL;
}

void stay_until_off(cairo_surface_t *surface, gboolean (*command)(void), void (*refused)(void))
{
    /* LightDM would end the X server, and the text console show, as soon as this program goes. */
    leave_behind(surface);
    signal(SIGTERM, stay);
    signal(SIGHUP, SIG_IGN);
    power_command = command;
    power_refused = refused;
    g_thread_unref(g_thread_new("power off", ask_power_off, NULL));
}

/* ---- the start ------------------------------------------------------------------------------ */

#define OLD_DISPLAY "WIN4WINE_GREETER_DISPLAY"   /* the connection that become left open */

static void close_old_display(void)
{
    const char *old = g_getenv(OLD_DISPLAY);
    if (old && atoi(old) > 2)
        close(atoi(old));
    g_unsetenv(OLD_DISPLAY);
}

/* The usual greeter, which the window of the program before this one must not cover. */
static void fall_back(const char *reason)
{
    close_old_display();
    ldm_fallback(screen->name, screen->config, reason);
}

void become(char *const command[])
{
    int connection = ConnectionNumber(d), flags = fcntl(connection, F_GETFD);
    char *number = g_strdup_printf("%d", connection);
    if (ldm_in_authentication())
        ldm_cancel();
    XSync(d, False);
    fcntl(connection, F_SETFD, flags & ~FD_CLOEXEC);
    g_setenv(OLD_DISPLAY, number, TRUE);
    execv(command[0], command);
    log_line("cannot start %s", command[0]);
    fcntl(connection, F_SETFD, flags);
    g_unsetenv(OLD_DISPLAY);
    g_free(number);
}

int greeter_run(const GreeterScreen *given_screen, int argc, char **argv)
{
    char *assets = NULL, *config = NULL, *root = NULL, *theme = NULL, *problem = NULL;
    GOptionEntry entries[] = {
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    screen = given_screen;
    GOptionContext *context = g_option_context_new(NULL);
    g_option_context_set_summary(context, screen->summary);
    g_option_context_add_main_entries(context, entries, NULL);
    if (screen->options)
        g_option_context_add_main_entries(context, screen->options, NULL);
    if (!g_option_context_parse(context, &argc, &argv, NULL) || argc != 1) {
        fprintf(stderr, "usage: %s\n", screen->name);
        return 2;
    }

    /* The files and the configuration; without them the usual greeter. */
    if (g_file_get_contents(screen->config, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        theme = json_value(config, "cursor_theme");
    } else
        root = assets;
    const char *home = g_getenv("HOME");
    char *cache = g_build_filename(home && *home ? home : "/var/lib/lightdm", ".cache", screen->name, NULL);
    if (!root || !screen->open(root, config, cache, &problem)) {
        char *reason = problem ? g_strdup_printf("%s (%s)", screen->unavailable, problem)
                               : g_strdup_printf("%s (%s is missing)", screen->unavailable, screen->config);
        fall_back(reason);
    }
    /* The shell's cursors (greeter/cursors.c), for this window and the root. */
    if (!theme)
        theme = g_strdup(screen->cursor_theme);
    char *arrow = g_strdup_printf("/usr/share/icons/%s/cursors/left_ptr", theme);
    if (*theme && g_file_test(arrow, G_FILE_TEST_IS_REGULAR)) {
        g_setenv("XCURSOR_THEME", theme, TRUE);
        g_setenv("XCURSOR_SIZE", screen->large_cursors && config_dpi(config) > 144 ? "64" : "32", TRUE);
    }
    g_free(arrow);

    if (!(d = xwin_open()))
        fall_back("cannot start (no display)");
    /* Before LightDM's connection is used, the usual greeter can still take over. */
    if (!screen->needs_users)
        ldm_allow_no_users();
    if (!ldm_open(&screen->ldm, NULL, &problem)) {
        char *reason = g_strdup_printf("cannot start (%s)", problem);
        fall_back(reason);
    }
    /* A request the server refuses (the focus for a window not yet shown) ends nothing. */
    XSetErrorHandler(xwin_ignore_error);
    accounts = ldm_users(&account_count);
    if (screen->needs_users && !account_count)
        fall_back("cannot start (LightDM lists no users)");
    screen->begin();

    window = xwin_cover(d, KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                           (screen->motion ? PointerMotionMask : 0), &width, &height);
    xwin_cursors(d, &cursors[0], &cursors[1]);
    XDefineCursor(d, window, cursors[0]);
    XDefineCursor(d, DefaultRootWindow(d), cursors[0]);
    XSelectInput(d, DefaultRootWindow(d), StructureNotifyMask);
    XStoreName(d, window, screen->name);
    draw();
    XMapRaised(d, window);
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    XSync(d, False);
    close_old_display();

    g_unix_fd_add(ConnectionNumber(d), G_IO_IN | G_IO_HUP | G_IO_ERR, on_x, NULL);
    g_timeout_add(CARET_BLINK, blink, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}
