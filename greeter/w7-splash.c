/* Show Windows 7's Welcome screen while its shell starts, or its log-off or
 * shut-down screen while the session ends: the Windows 7 counterpart of
 * xp-splash (greeter/xp-splash.c), with its arguments and the words it reads
 * from stdin ('logoff', 'updating', 'saving', 'shutdown').
 *
 *   w7-splash logon|logoff [--dpi N] [--assets DIR]
 *
 * LogonUI shows these as its status (authui's UIFILE 12400, atom(Status)): the
 * wait animation (imageres.dll's BITMAP 5000-5004, 18 frames of 12 to 30
 * pixels; 20 at 96 DPI) and, 5 pixels on, the line of winlogon.exe.mui or
 * wininit.exe.mui ("Welcome", "Logging off...", "Shutting down...") in
 * authui's font 11804, centred, over the logon screen's background with the
 * edition's name below. The pieces come from ASSETS (w4w extract-win7's
 * output) or, without it or when it is not whole, from the logon screen's files
 * (greeter/install.sh --win7); it exits with status 2 when there are none, so
 * the session goes on without it. Measured on Windows 7 SP1 at 1280x800.
 *
 * For tests: --render FILE.png --size WxH [--word
 * WORD] [--frame N] draws the screen into a PNG file and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w7-splash. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "w7logon.h"
#include "xwin.h"

/* imageres.dll's wait animation: frame sizes and their strips */
static const int WAIT_SIZES[] = {12, 16, 20, 25, 30};
static const int WAIT_STRIPS[] = {5000, 5001, 5002, 5003, 5004};
#define FRAMES 18
#define FRAME_TIME 0.05
/* authui's UIFILE 12400: the status element is at least 36 high, the animation
 * 20x20 with a 5 margin on its right; centred (flowlayout(0,0,2,2)). Its top
 * measured from the screen's centre. The animation is drawn 4 pixels left of
 * its place in that layout (measured with two lines of different widths; the
 * line is where the layout puts it). */
enum { STATUS_HEIGHT = 36, WAIT_SIZE = 20, WAIT_MARGIN = 5, STATUS_Y = -66, WAIT_SHIFT = -4 };
#define FONT W7_FONT_LARGE

/* The lines: winlogon.exe.mui's Welcome and log-off lines, then wininit.exe.mui's
 * shut-down line, for a restart too (the reference machine's sequence;
 * winlogon's own "Windows is shutting down..." is not the one shown). */
typedef struct {
    const char *word;
    gboolean wininit;
    guint32 number;
} Line;
static const Line LINES[] = {
    {"logon", FALSE, 1002}, {"logoff", FALSE, 1003}, {"saving", FALSE, 1003}, {"shutdown", TRUE, 1002},
    {"updating", FALSE, 0 /* updating_line() */}};

static const Line *status_of(const char *word)
{
    for (gsize i = 0; i < G_N_ELEMENTS(LINES); i++)
        if (!strcmp(LINES[i].word, word))
            return &LINES[i];
    return NULL;
}

static W7Assets *assets;
static W7Screen *screen;
static Resources *winlogon, *wininit;
static double scale;
static int wait_size;
static Bitmap *wait;

static char *line_of(const Line *status)
{
    if (!status->number) {
        char *logoff = res_string(winlogon, 1003), *line = updating_line(has_kana(logoff));
        g_free(logoff);
        return line;
    }
    if (status->wininit && !wininit)
        return res_string(winlogon, 1100);   /* its "Windows is shutting down..." */
    return res_string(status->wininit ? wininit : winlogon, status->number);
}

static int scaled(double value)
{
    return (int)rint(value * scale);   /* halves to even, as the measured layout was fitted */
}

/* The screen without the animation (BASE), and the animation's place. */
static cairo_surface_t *render(int width, int height, const Line *status, int *place_x, int *place_y)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    cairo_set_source_surface(cr, w7_background(assets, width, height), 0, 0);
    cairo_paint(cr);
    Bitmap *brand = w7_bitmap(assets, W7_BRANDING, TRUE);
    if (brand) {
        cairo_set_source_surface(cr, brand->surface, floor_div(width - brand->width, 2),
                                 height - W7_OPTIONS_HEIGHT + floor_div(W7_OPTIONS_HEIGHT - brand->height, 2));
        cairo_paint(cr);
    }
    char *text = line_of(status);
    int text_width, text_height;
    w7_text_size(screen, text, FONT, &text_width, &text_height);
    int margin = scaled(WAIT_MARGIN), top = floor_div(height, 2) + scaled(STATUS_Y);
    int box = MAX(scaled(STATUS_HEIGHT), text_height);
    int x = floor_div(width - (wait_size + margin + text_width), 2);
    w7_text(screen, cr, text, FONT, x + wait_size + margin, top + floor_div(box - text_height, 2), NULL, -1, -1);
    g_free(text);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    *place_x = x + scaled(WAIT_SHIFT);
    *place_y = top + floor_div(box - wait_size, 2);
    return surface;
}

/* The animation's frame NUMBER over BASE, as a small surface. */
static cairo_surface_t *frame(cairo_surface_t *base, int place_x, int place_y, int number)
{
    cairo_surface_t *patch = cairo_image_surface_create(CAIRO_FORMAT_RGB24, wait_size, wait_size);
    cairo_t *cr = cairo_create(patch);
    cairo_set_source_surface(cr, base, -place_x, -place_y);
    cairo_paint(cr);
    if (wait) {
        cairo_set_source_surface(cr, wait->surface, -number * wait_size, 0);
        cairo_rectangle(cr, 0, 0, wait_size, wait_size);
        cairo_fill(cr);
    }
    cairo_destroy(cr);
    cairo_surface_flush(patch);
    return patch;
}

static double monotonic(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static volatile sig_atomic_t terminated;

static void on_terminate(int number)
{
    (void)number;
    terminated = 1;
}

static Display *d;
static Window window;
static GC gc;
static cairo_surface_t *base;
static int place_x, place_y, frame_number;

static void animate(void)
{
    cairo_surface_t *patch = frame(base, place_x, place_y, frame_number);
    Pixmap pixmap = xwin_pixmap(d, patch);
    XCopyArea(d, pixmap, window, gc, 0, 0, wait_size, wait_size, place_x, place_y);
    XFreePixmap(d, pixmap);
    cairo_surface_destroy(patch);
    XFlush(d);
}

static void show(int width, int height, const Line *status)
{
    if (base)
        cairo_surface_destroy(base);
    base = render(width, height, status, &place_x, &place_y);
    xwin_show(d, window, base);
    animate();
}

/* The screen's files in ROOT; FALSE with a message when one is missing. */
static gboolean open_files(const char *root)
{
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    char *cache = xdg && *xdg ? g_build_filename(xdg, "win4wine/w7logon", NULL)
                              : g_build_filename(g_get_home_dir(), ".cache/win4wine/w7logon", NULL);
    char *problem = NULL;
    assets = w7_assets_open(root, cache, &problem);
    g_free(cache);
    if (!assets) {
        fprintf(stderr, "w7-splash: %s\n", problem);
        g_free(problem);
        return FALSE;
    }
    char *path = w7_file(assets, "winlogon.exe.mui");
    winlogon = path ? res_open(path) : NULL;
    g_free(path);
    if (!winlogon) {
        fprintf(stderr, "w7-splash: missing winlogon.exe.mui in %s: run setup.sh again\n", root);
        return FALSE;
    }
    path = w7_file(assets, "wininit.exe.mui");
    wininit = path ? res_open(path) : NULL;
    g_free(path);
    return TRUE;
}

int main(int argc, char **argv)
{
    int dpi = 96, width = 0, height = 0, frame_option = 0;
    char *assets_option = NULL, *render_file = NULL, *render_size = NULL, *render_word = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option, "w4w extract-win7's output", "DIR"},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"frame", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &frame_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, "Show Windows 7's Welcome screen while its shell starts, or its log-off "
                                          "or shut-down screen while the session ends.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 ||
        (strcmp(argv[1], "logon") && strcmp(argv[1], "logoff"))) {
        fprintf(stderr, "%s\nusage: w7-splash logon|logoff [--dpi N] [--assets DIR]\n", error ? error->message : "");
        return 2;
    }

    /* The session's files, or the logon screen's; without them the session runs without this. */
    char *config = NULL;
    if (!(assets_option && open_files(assets_option))) {
        char *root = g_file_get_contents(W7_CONFIG, &config, NULL, NULL) ? json_value(config, "assets") : NULL;
        if (!root && !assets_option)
            fputs("w7-splash: " W7_CONFIG " is missing\n", stderr);
        if (!root || !open_files(root))
            return 2;
        g_free(root);
    }
    scale = dpi / 96.0;
    int best = 0;
    for (gsize i = 1; i < G_N_ELEMENTS(WAIT_SIZES); i++)
        if (fabs(WAIT_SIZES[i] - WAIT_SIZE * scale) < fabs(WAIT_SIZES[best] - WAIT_SIZE * scale))
            best = (int)i;
    wait_size = WAIT_SIZES[best];
    wait = w7_imageres_bitmap(assets, WAIT_STRIPS[best]);
    screen = w7_screen_new(assets, "", NULL, NULL, 0);
    const Line *status = status_of(argv[1]);

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (render_word && status_of(render_word))
            status = status_of(render_word);
        cairo_surface_t *surface = render(width, height, status, &place_x, &place_y);
        cairo_surface_t *patch = frame(surface, place_x, place_y, frame_option % FRAMES);
        cairo_t *cr = cairo_create(surface);
        cairo_set_source_surface(cr, patch, place_x, place_y);
        cairo_paint(cr);
        cairo_destroy(cr);
        return cairo_surface_write_to_png(surface, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = XOpenDisplay(NULL))) {
        fputs("w7-splash: cannot open the display\n", stderr);
        return 1;
    }
    window = xwin_cover(d, ExposureMask, &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    gc = XCreateGC(d, window, 0, NULL);
    show(width, height, status);
    /* The supervisor waits for this name before it goes on to end the session. */
    XStoreName(d, window, "win4wine-splash");
    XMapWindow(d, window);
    XFlush(d);

    struct sigaction action = {.sa_handler = on_terminate};
    sigaction(SIGTERM, &action, NULL);
    int words = strcmp(argv[1], "logoff") ? -1 : STDIN_FILENO;
    double next_frame = monotonic() + FRAME_TIME;
    while (!terminated) {
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            /* Stay above what the session maps or raises meanwhile, as LogonUI does. */
            gboolean mapped = event.type == MapNotify && event.xmap.window != window;
            gboolean raised = event.type == ConfigureNotify && event.xconfigure.window != window &&
                              event.xconfigure.above == window;
            if (mapped || raised) {
                XRaiseWindow(d, window);
                XFlush(d);
            } else if (event.type == Expose && event.xexpose.window == window && event.xexpose.count == 0)
                animate();
        }
        int timeout = (int)ceil(MAX(0, next_frame - monotonic()) * 1000);
        struct pollfd fds[2] = {{ConnectionNumber(d), POLLIN, 0}, {words, POLLIN, 0}};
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
                char **given = g_strsplit_set(text, " \t\r\n", -1);
                for (char **word = given; *word; word++) {
                    const Line *next = status_of(*word);
                    if (next && (next->wininit != status->wininit || next->number != status->number)) {
                        status = next;
                        show(width, height, status);
                    }
                }
                g_strfreev(given);
            }
        }
        if (monotonic() >= next_frame) {
            frame_number = (frame_number + 1) % FRAMES;
            next_frame += FRAME_TIME;
            if (next_frame < monotonic())
                next_frame = monotonic() + FRAME_TIME;
            animate();
        }
    }
    if (strcmp(status->word, "logon"))
        /* Keep the last line on the screen until the display manager ends the X server. */
        xwin_set_root_background(d, base);
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
