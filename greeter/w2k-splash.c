/* Show Windows 2000's "Please wait..." status dialog while its shell starts,
 * or while the session ends: the Windows 2000 counterpart of xp-splash
 * (greeter/xp-splash.c), with its arguments and the words it reads from stdin
 * ('logoff', 'updating', 'saving', 'shutdown'). After yuyukkuri's greeter/w2k-splash.py in
 * PR #14.
 *
 *   w2k-splash logon|logoff [--dpi N] [--xp [--assets DIR]]
 *
 * msgina's status dialog (2450) on the winlogon desktop's colour, one third
 * down the screen, with Shut Down's banner and the strip under it moving, as
 * msgina moves it (5 pixels every 30 ms); its line is one of winlogon.exe's
 * status strings: "Applying personal settings..." while the shell starts,
 * "Running logoff scripts...", "Saving your settings..." and "Windows is
 * shutting down..." while the session ends. The files are the logon screen's
 * (/etc/win4wine/win2k-greeter.json, greeter/install.sh --win2k) or, without
 * it, the session prefix's (win2k-shell.json's "assets"); it exits with status
 * 2 when there are none, so the session goes on without it. The window stays
 * above the windows mapped after it. The DPI is not used: msgina's dialogs are
 * drawn at 96.
 *
 * --xp is XP's with the Welcome screen turned off (greeter/xp-splash.c runs it
 * so): XP's msgina and winlogon.exe, from --assets or the greeter's
 * configuration (/etc/win4wine/greeter.json). When they cannot draw it, XP's
 * Welcome screen is shown after all.
 *
 * For tests: --assets DIR [--lang LANG] stands for those files; --render
 * FILE.png --size WxH [--word WORD] [--phase N] draws the screen into a PNG file
 * and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w2k-splash. */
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

#include "w2kdialog.h"
#include "welcome.h"
#include "xwin.h"

/* winlogon.exe's lines for the words (Windows 2000's has no "Logging off..."
 * of XP's: the log off takes the first step of its own sequence). */
typedef struct {
    const char *word;
    guint32 number;
} Line;
static const Line LINES[] = {{"logon", W2K_IDS_STATUS_PERSONAL}, {"logoff", W2K_IDS_STATUS_LOGOFF},
                             {"saving", W2K_IDS_STATUS_SAVING}, {"shutdown", W2K_IDS_STATUS_SHUTDOWN},
                             {"updating", 0 /* updating_line() */}};

static const Line *line_of(const char *word)
{
    for (gsize i = 0; i < G_N_ELEMENTS(LINES); i++)
        if (!strcmp(LINES[i].word, word))
            return &LINES[i];
    return NULL;
}

/* XP's winlogon has the "Logging off..." line that Windows 2000's has not. */
enum { XP_IDS_STATUS_LOGOFF = 1691 };
static gboolean xp;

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

static W2kScreen *screen;
static W2kStatus *status;
static Display *d;
static Window window;
static GC gc;
static int width, height, phase;
static double started;

static W2kStatus *status_for(const Line *line)
{
    guint32 number = line->number ? line->number : W2K_IDS_STATUS_LOGOFF;
    if (xp && number == W2K_IDS_STATUS_LOGOFF)
        number = XP_IDS_STATUS_LOGOFF;
    char *text = w2k_winlogon_string(screen->assets, number);
    if (!line->number) {
        char *logoff = text;
        text = updating_line(has_kana(logoff));
        g_free(logoff);
    }
    W2kStatus *made = w2k_status_new(screen, text, width, height);
    g_free(text);
    return made;
}

/* The strip at PHASE onto the window. */
static void animate(void)
{
    Rect r = status->place;
    cairo_surface_t *patch = cairo_image_surface_create(CAIRO_FORMAT_RGB24, r.w, r.h);
    cairo_t *cr = cairo_create(patch);
    w2k_status_wave(status, cr, 0, 0, phase);
    cairo_destroy(cr);
    cairo_surface_flush(patch);
    Pixmap pixmap = xwin_pixmap(d, patch);
    XCopyArea(d, pixmap, window, gc, 0, 0, r.w, r.h, r.x, r.y);
    XFreePixmap(d, pixmap);
    cairo_surface_destroy(patch);
    XFlush(d);
}

static void show(const Line *line)
{
    w2k_status_free(status);
    status = status_for(line);
    xwin_show(d, window, status->base);
    animate();
}

/* XP's Welcome screen in this program's place, with ARGV less --xp; returns
 * only when it cannot be run. */
static void run_welcome(char **argv)
{
    char *program = sibling_program("xp-splash", "xp-splash");
    GPtrArray *command = g_ptr_array_new();
    g_ptr_array_add(command, program);
    for (char **a = argv + 1; *a; a++)
        if (strcmp(*a, "--xp"))
            g_ptr_array_add(command, *a);
    g_ptr_array_add(command, NULL);
    g_setenv("WIN4WINE_NO_CLASSIC", "1", TRUE);
    execv(program, (char **)command->pdata);
    fprintf(stderr, "w2k-splash: cannot run %s: %s\n", program, g_strerror(errno));
    g_ptr_array_free(command, TRUE);
    g_free(program);
}

int main(int argc, char **argv)
{
    int dpi = 96, phase_option = 0;
    char *assets_option = NULL, *lang_option = NULL, *render_file = NULL, *render_size = NULL, *render_word = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels (the dialog is drawn at 96)", "N"},
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"xp", 0, 0, G_OPTION_ARG_NONE, &xp, "XP's, with the Welcome screen turned off", NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"phase", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &phase_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, "Show Windows 2000's status dialog while its shell starts, or while the "
                                          "session ends.");
    g_option_context_add_main_entries(context, entries, NULL);
    char **given = g_strdupv(argv);   /* parsing takes the options out of argv */
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 ||
        (strcmp(argv[1], "logon") && strcmp(argv[1], "logoff"))) {
        fprintf(stderr, "%s\nusage: w2k-splash logon|logoff [--dpi N]\n", error ? error->message : "");
        return 2;
    }
    (void)dpi;

    /* The logon screen's files, or the session prefix's; without them the session runs without this. */
    char *config = NULL, *root = NULL, *lang = NULL, *problem = NULL;
    if (assets_option) {
        root = g_strdup(assets_option);
        lang = g_strdup(lang_option);
    } else if (g_file_get_contents(xp ? WELCOME_CONFIG : W2K_CONFIG, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        lang = json_value(config, "lang");
    } else if (!xp)
        w2k_session_assets(&root, &lang);
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    char *cache = xdg && *xdg ? g_build_filename(xdg, "win4wine/w2k-splash", NULL)
                              : g_build_filename(g_get_home_dir(), ".cache/win4wine/w2k-splash", NULL);
    W2kAssets *assets = !root ? NULL
                        : xp ? w2k_assets_open_xp(root, cache, &problem)
                             : w2k_assets_open(root, lang ? lang : "ja", cache, &problem);
    if (!assets || !assets->winlogon) {
        fprintf(stderr, "w2k-splash: %s\n",
                assets ? "missing system32/winlogon.exe"
                : problem ? problem
                : xp ? "no XP files (--assets, " WELCOME_CONFIG ")"
                     : "no Windows 2000 files (" W2K_CONFIG ", win2k-shell.json)");
        if (xp)
            run_welcome(given);
        return 2;
    }
    screen = w2k_screen_new(assets, "", NULL);
    const Line *line = line_of(argv[1]);

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (render_word && line_of(render_word))
            line = line_of(render_word);
        status = status_for(line);
        cairo_t *cr = cairo_create(status->base);
        w2k_status_wave(status, cr, status->place.x, status->place.y, phase_option % status->place.w);
        cairo_destroy(cr);
        return cairo_surface_write_to_png(status->base, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = XOpenDisplay(NULL))) {
        fputs("w2k-splash: cannot open the display\n", stderr);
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
    double next_frame = started + W2K_STATUS_FRAME_MS / 1000.0;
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
            int frames = (int)((now - started) * 1000 / W2K_STATUS_FRAME_MS);
            phase = (int)(((gint64)frames * W2K_STATUS_STEP) % status->place.w);
            next_frame = started + (frames + 1) * W2K_STATUS_FRAME_MS / 1000.0;
            animate();
        }
    }
    if (strcmp(argv[1], "logon")) {
        /* Keep the last line on the screen until the display manager ends the X server. */
        cairo_t *cr = cairo_create(status->base);
        w2k_status_wave(status, cr, status->place.x, status->place.y, phase);
        cairo_destroy(cr);
        xwin_set_root_background(d, status->base);
    }
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
