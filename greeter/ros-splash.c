/* Show ReactOS's "Please wait..." status dialog while its shell starts, or
 * while the session ends: the ReactOS counterpart of xp-splash
 * (greeter/xp-splash.c), with its arguments and the words it reads from stdin
 * ('logoff', 'updating', 'saving', 'shutdown').
 *
 *   ros-splash logon|logoff [--dpi N] [--assets DIR] [--lang ja|en]
 *
 * msgina's status dialog (1000) over the logon screen's wallpaper, its bar
 * going round as msgina moves it (7 pixels every 20 ms); its line is one of
 * winlogon.exe's: "Applying your personal settings..." while the shell starts,
 * "Logging off...", "Saving your settings..." and "Shutting down..." while the
 * session ends (no line without winlogon.exe). ASSETS is w4w extract-reactos's
 * output; without it, or when it is not whole, the files are the logon
 * screen's (/etc/win4wine/reactos-greeter.json). It exits with status 2 when
 * there are none, so the session goes on without it. The window stays above
 * the windows mapped after it. The DPI is not used: msgina's dialogs are drawn
 * at 96.
 *
 * For tests: --render FILE.png --size WxH [--word WORD] [--phase N] draws the
 * screen into a PNG file and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/ros-splash. */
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

#include "rosdialog.h"
#include "xwin.h"

/* winlogon.exe's lines for the words */
typedef struct {
    const char *word;
    guint32 number;
} Line;
static const Line LINES[] = {{"logon", ROS_IDS_PERSONAL}, {"logoff", ROS_IDS_LOGGINGOFF},
                             {"saving", ROS_IDS_SAVING}, {"shutdown", ROS_IDS_SHUTTINGDOWN},
                             {"updating", 0 /* updating_line() */}};

static const Line *line_of(const char *word)
{
    for (gsize i = 0; i < G_N_ELEMENTS(LINES); i++)
        if (!strcmp(LINES[i].word, word))
            return &LINES[i];
    return NULL;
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

static RosScreen *screen;
static gboolean japanese; /* ReactOS has not all its lines in Japanese */
static cairo_surface_t *base;
static Rect bar;
static Display *d;
static Window window;
static GC gc;
static int width, height;
static double started;

/* The whole screen with LINE and the bar where it is. */
static void draw(const Line *line)
{
    g_free(screen->status);
    screen->status = line->number ? ros_winlogon_string(screen->assets, line->number) : updating_line(japanese);
    if (base)
        cairo_surface_destroy(base);
    base = ros_render(screen, width, height);
    bar = ros_bar(screen, width, height);
}

static void animate(void)
{
    cairo_surface_t *patch = cairo_image_surface_create(CAIRO_FORMAT_RGB24, bar.w, bar.h);
    cairo_t *cr = cairo_create(patch);
    ros_draw_bar(screen, cr, 0, 0);
    cairo_destroy(cr);
    cairo_surface_flush(patch);
    Pixmap pixmap = xwin_pixmap(d, patch);
    XCopyArea(d, pixmap, window, gc, 0, 0, bar.w, bar.h, bar.x, bar.y);
    XFreePixmap(d, pixmap);
    cairo_surface_destroy(patch);
    XFlush(d);
}

static void show(const Line *line)
{
    draw(line);
    xwin_show(d, window, base);
    XFlush(d);
}

static RosAssets *open_assets(const char *root, const char *lang)
{
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    char *cache = xdg && *xdg ? g_build_filename(xdg, "win4wine/ros-splash", NULL)
                              : g_build_filename(g_get_home_dir(), ".cache/win4wine/ros-splash", NULL);
    japanese = lang && !strcmp(lang, "ja");
    char *problem = NULL;
    RosAssets *assets = ros_assets_open(root, lang ? lang : "en", cache, &problem);
    if (!assets)
        fprintf(stderr, "ros-splash: %s: %s\n", root, problem);
    g_free(problem);
    g_free(cache);
    return assets;
}

int main(int argc, char **argv)
{
    int dpi = 96, phase_option = 0;
    char *assets_option = NULL, *lang_option = NULL, *render_file = NULL, *render_size = NULL, *render_word = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels (the dialog is drawn at 96)", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option, "w4w extract-reactos's output", "DIR"},
        {"lang", 0, 0, G_OPTION_ARG_STRING, &lang_option, "the dialogs' language", "ja|en"},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"phase", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &phase_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, "Show ReactOS's status dialog while its shell starts, or while the "
                                          "session ends.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 ||
        (strcmp(argv[1], "logon") && strcmp(argv[1], "logoff"))) {
        fprintf(stderr, "%s\nusage: ros-splash logon|logoff [--dpi N] [--assets DIR] [--lang ja|en]\n", error ? error->message : "");
        return 2;
    }
    (void)dpi;

    char *config = NULL;
    RosAssets *assets = assets_option ? open_assets(assets_option, lang_option) : NULL;
    if (!assets && g_file_get_contents(ROS_CONFIG, &config, NULL, NULL)) {
        char *root = json_value(config, "assets"), *lang = json_value(config, "lang");
        assets = root ? open_assets(root, lang) : NULL;
        g_free(root);
        g_free(lang);
    }
    if (!assets) {
        fputs("ros-splash: no ReactOS files\n", stderr);
        return 2;
    }
    screen = ros_screen_new(assets, "", NULL);
    screen->page = ROS_STATUS;
    const Line *line = line_of(argv[1]);

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (render_word && line_of(render_word))
            line = line_of(render_word);
        screen->bar = phase_option;
        draw(line);
        return cairo_surface_write_to_png(base, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = XOpenDisplay(NULL))) {
        fputs("ros-splash: cannot open the display\n", stderr);
        return 1;
    }
    window = xwin_cover(d, ExposureMask, &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    gc = XCreateGC(d, window, 0, NULL);
    show(line);
    /* The supervisor waits for this name before it goes on to end the session. */
    XStoreName(d, window, "win4wine-splash");
    XMapWindow(d, window);
    XFlush(d);

    struct sigaction action = {.sa_handler = on_terminate};
    sigaction(SIGTERM, &action, NULL);
    int words = strcmp(argv[1], "logoff") ? -1 : STDIN_FILENO;
    started = monotonic();
    double next_frame = started + ROS_BAR_MS / 1000.0;
    while (!terminated) {
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            /* Stay above what the session maps or raises meanwhile. */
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
                    const Line *next = line_of(*word);
                    if (next && next->number != line->number) {
                        line = next;
                        show(line);
                    }
                }
                g_strfreev(given);
            }
        }
        double now = monotonic();
        if (now >= next_frame) {
            int frames = (int)((now - started) * 1000 / ROS_BAR_MS);
            screen->bar = (int)(((gint64)frames * ROS_BAR_STEP) % bar.w);
            next_frame = started + (frames + 1) * ROS_BAR_MS / 1000.0;
            animate();
        }
    }
    if (strcmp(argv[1], "logon")) {
        /* Keep the last line on the screen until the display manager ends the X server. */
        draw(line);
        xwin_set_root_background(d, base);
    }
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
