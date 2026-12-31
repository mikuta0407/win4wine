/* What the splash screens share (splash.h). */
#include "splash.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include "xwin.h"

static const char *const WORDS[] = {"logon", "logoff", "saving", "shutdown", "updating", NULL};

static const Splash *splash;
static Display *d;
static Window window;
static int width, height;
static char *line;
static cairo_surface_t *base;   /* the screen without what moves */
static gint64 phase;

static volatile sig_atomic_t terminated;

static void on_terminate(int number)
{
    terminated = 1;
}

/* Render the screen for WORD; FALSE when it is none, or its line is there already. */
static gboolean set_word(const char *word)
{
    int number = 0;
    while (WORDS[number] && strcmp(WORDS[number], word))
        number++;
    if (!WORDS[number])
        return FALSE;
    char *next = splash->line(number);
    if (!next) {
        char *logoff = splash->line(SPLASH_LOGOFF);
        next = updating_line(has_kana(logoff));
        g_free(logoff);
    }
    if (!g_strcmp0(next, line)) {
        g_free(next);
        return FALSE;
    }
    g_free(line);
    line = next;
    if (base)
        cairo_surface_destroy(base);
    base = splash->render(width, height, line);
    return TRUE;
}

/* The moving part onto the window. */
static void animate(void)
{
    int x, y;
    if (!splash->frame_ms)
        return;
    cairo_surface_t *part = splash->moving(phase, &x, &y);
    Pixmap pixmap = xwin_pixmap(d, part);
    XCopyArea(d, pixmap, window, DefaultGC(d, DefaultScreen(d)), 0, 0, cairo_image_surface_get_width(part),
              cairo_image_surface_get_height(part), x, y);
    XFreePixmap(d, pixmap);
    cairo_surface_destroy(part);
    XFlush(d);
}

/* The moving part onto the picture. */
static void add_moving(void)
{
    int x, y;
    if (!splash->frame_ms)
        return;
    cairo_surface_t *part = splash->moving(phase, &x, &y);
    cairo_t *cr = cairo_create(base);
    cairo_set_source_surface(cr, part, x, y);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(part);
}

static void show(void)
{
    xwin_show(d, window, base);
    animate();
}

int splash_run(const Splash *given, int argc, char **argv)
{
    int dpi = 96;
    char *render_file = NULL, *render_size = NULL, *render_word = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels", "N"},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"phase", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT64, &phase, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    splash = given;
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, splash->summary);
    g_option_context_add_main_entries(context, entries, NULL);
    g_option_context_add_main_entries(context, splash->options, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 || !is(argv[1], "logon", "logoff")) {
        fprintf(stderr, "%s\nusage: %s logon|logoff [--dpi N]%s\n", error ? error->message : "", splash->name,
                splash->usage);
        return 2;
    }
    gboolean logoff = !strcmp(argv[1], "logoff");
    if (!splash->open(logoff, dpi))
        return 2;   /* the session runs without it */

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (!render_word || !set_word(render_word))
            set_word(argv[1]);
        add_moving();
        return cairo_surface_write_to_png(base, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = XOpenDisplay(NULL))) {
        fprintf(stderr, "%s: cannot open the display\n", splash->name);
        return 1;
    }
    window = xwin_cover(d, ExposureMask, &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    set_word(argv[1]);
    show();
    /* The supervisor waits for this name before it goes on to end the session. */
    XStoreName(d, window, "win4wine-splash");
    /* bridge-wm/frames.c draws it above all others: what is raised over it would show until this program knows. */
    long yes = 1;
    XChangeProperty(d, window, XInternAtom(d, "_WIN4WINE_COVER", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&yes, 1);
    XMapWindow(d, window);
    XFlush(d);

    struct sigaction action = {.sa_handler = on_terminate};
    sigaction(SIGTERM, &action, NULL);
    int words = logoff ? STDIN_FILENO : -1;
    gint64 started = g_get_monotonic_time(), frame = 1000 * splash->frame_ms, next_frame = started + frame;
    while (!terminated) {
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            /* Stay above what the session maps or raises meanwhile, as Windows' screens do. */
            gboolean mapped = event.type == MapNotify && event.xmap.window != window;
            gboolean raised = event.type == ConfigureNotify && event.xconfigure.window != window &&
                              event.xconfigure.above == window;
            if (mapped || raised) {
                XRaiseWindow(d, window);
                XFlush(d);
            } else if (event.type == Expose && event.xexpose.window == window && event.xexpose.count == 0)
                animate();
        }
        struct pollfd fds[2] = {{ConnectionNumber(d), POLLIN, 0}, {words, POLLIN, 0}};
        int timeout = frame ? (int)((MAX(0, next_frame - g_get_monotonic_time()) + 999) / 1000) : -1;
        int ready = poll(fds, words >= 0 ? 2 : 1, timeout);
        if (ready < 0 && errno != EINTR)
            break;
        if (ready > 0 && (fds[0].revents & (POLLERR | POLLHUP)))
            return 0;   /* the X server is gone */
        if (ready > 0 && words >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            char text[257];
            ssize_t n = read(words, text, 256);
            if (n <= 0)
                words = -1;   /* The supervisor is gone; stay until the X server ends. */
            else {
                text[n] = 0;
                char **asked = g_strsplit_set(text, " \t\r\n", -1);
                for (char **word = asked; *word; word++)
                    if (set_word(*word))
                        show();
                g_strfreev(asked);
            }
        }
        gint64 now = g_get_monotonic_time();
        if (frame && now >= next_frame) {
            gint64 frames = (now - started) / frame;
            phase = frames * splash->step;
            next_frame = started + (frames + 1) * frame;
            animate();
        }
    }
    if (logoff) {
        /* Keep the last line on the screen until the display manager ends the X server. */
        if (splash->keeps_frame)
            add_moving();
        xwin_set_root_background(d, base);
    }
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
