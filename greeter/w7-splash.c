/* Show Windows 7's Welcome screen while its shell starts, or its log-off or
 * shut-down screen while the session ends: the Windows 7 counterpart of
 * xp-splash (greeter/xp-splash.c), with its arguments and the words it reads
 * from stdin ('logoff', 'updating', 'saving', 'shutdown').
 *
 *   w7-splash logon|logoff [--dpi N] [--assets DIR]
 *
 * For greeter/install.sh: "starting-up ASSETS WxH FILE" writes "Please wait..." with its ring, which
 * greeter/last-picture.c shows between the boot screen and the logon screen, as Windows 7 does (SP1, seen in a
 * virtual machine; there the screen is black before it for as long as Windows needs).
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
 * For tests: --render FILE.png --size WxH [--word WORD] [--phase N] draws the
 * screen into a PNG file and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w7-splash. */
#define _GNU_SOURCE
#include <glib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "splash.h"
#include "starting-up.h"
#include "w7logon.h"

/* imageres.dll's wait animation: frame sizes and their strips */
static const int WAIT_SIZES[] = {12, 16, 20, 25, 30};
static const int WAIT_STRIPS[] = {5000, 5001, 5002, 5003, 5004};
#define FRAMES 18
enum { FRAME_MS = 50 };
/* authui's UIFILE 12400: the status element is at least 36 high, the animation
 * 20x20 with a 5 margin on its right; centred (flowlayout(0,0,2,2)). Its top
 * measured from the screen's centre. The animation is drawn 4 pixels left of
 * its place in that layout (measured with two lines of different widths; the
 * line is where the layout puts it). */
enum { STATUS_HEIGHT = 36, WAIT_SIZE = 20, WAIT_MARGIN = 5, STATUS_Y = -66, WAIT_SHIFT = -4 };
#define FONT W7_FONT_LARGE

static W7Assets *assets;
static W7Screen *screen;
static Resources *winlogon, *wininit;
static double scale;
static int wait_size, place_x, place_y;
static Bitmap *wait;
static cairo_surface_t *base;   /* the screen last rendered */
static char *assets_option;

/* winlogon.exe.mui's Welcome and log-off lines, then wininit.exe.mui's
 * shut-down line, for a restart too (the reference machine's sequence;
 * winlogon's own "Windows is shutting down..." is not the one shown). */
static char *line(SplashWord word)
{
    if (word == SPLASH_UPDATING)
        return NULL;
    if (word == SPLASH_SHUTDOWN)
        return wininit ? res_string(wininit, 1002) : res_string(winlogon, 1100);
    return res_string(winlogon, word == SPLASH_LOGON ? 1002 : 1003);
}

static int scaled(double value)
{
    return (int)rint(value * scale);   /* halves to even, as the measured layout was fitted */
}

/* The screen without the animation, and the animation's place. */
static cairo_surface_t *render(int width, int height, const char *text)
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
    int text_width, text_height;
    w7_text_size(screen, text, FONT, &text_width, &text_height);
    int margin = scaled(WAIT_MARGIN), top = floor_div(height, 2) + scaled(STATUS_Y);
    int box = MAX(scaled(STATUS_HEIGHT), text_height);
    int x = floor_div(width - (wait_size + margin + text_width), 2);
    w7_text(screen, cr, text, FONT, x + wait_size + margin, top + floor_div(box - text_height, 2), NULL, -1, -1);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    place_x = x + scaled(WAIT_SHIFT);
    place_y = top + floor_div(box - wait_size, 2);
    return base = surface;
}

/* The animation's frame PHASE over the background and the line. */
static cairo_surface_t *moving(gint64 phase, int *x, int *y)
{
    cairo_surface_t *part = cairo_image_surface_create(CAIRO_FORMAT_RGB24, wait_size, wait_size);
    cairo_t *cr = cairo_create(part);
    cairo_set_source_surface(cr, base, -place_x, -place_y);
    cairo_paint(cr);
    if (wait) {
        cairo_set_source_surface(cr, wait->surface, -(double)(phase % FRAMES) * wait_size, 0);
        cairo_rectangle(cr, 0, 0, wait_size, wait_size);
        cairo_fill(cr);
    }
    cairo_destroy(cr);
    *x = place_x, *y = place_y;
    return part;
}

/* The screen's files in ROOT; FALSE with a message when one is missing. */
static gboolean open_root(const char *root)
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

static gboolean open_files(gboolean logoff, int dpi)
{
    /* The session's files, or the logon screen's. */
    char *config = NULL;
    if (!(assets_option && open_root(assets_option))) {
        char *root = g_file_get_contents(W7_CONFIG, &config, NULL, NULL) ? json_value(config, "assets") : NULL;
        if (!root && !assets_option)
            fputs("w7-splash: " W7_CONFIG " is missing\n", stderr);
        if (!root || !open_root(root))
            return FALSE;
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
    return TRUE;
}

/* The animation in the frames of starting-up.h, which are shorter. */
static cairo_surface_t *moving_at(gint64 frame, int *x, int *y)
{
    return moving(frame * STARTING_UP_MS / FRAME_MS, x, y);
}

/* "starting-up ASSETS WxH FILE": the screen while the computer starts (starting-up.h). */
static int write_starting_up(char *root, const char *size, const char *file)
{
    int width, height, frames = FRAMES * FRAME_MS / STARTING_UP_MS;   /* once round */
    assets_option = root;
    if (sscanf(size, "%dx%d", &width, &height) != 2 || width <= 0 || height <= 0) {
        fputs("w7-splash: no such size\n", stderr);
        return 1;
    }
    if (!open_files(FALSE, 96))
        return 1;
    char *text = res_string(winlogon, 1008);
    if (!text) {
        fputs("w7-splash: no \"Please wait...\" in winlogon.exe.mui\n", stderr);
        return 1;
    }
    return splash_write_starting_up(file, render(width, height, text), 0, 0, width, height, moving_at, frames, 1);
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "starting-up"))
        return write_starting_up(argv[2], argv[3], argv[4]);
    static const GOptionEntry options[] = {
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option, "w4w extract-win7's output", "DIR"},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash win7 = {
        .name = "w7-splash", .usage = " [--assets DIR]", .options = options,
        .summary = "Show Windows 7's Welcome screen while its shell starts, or its log-off or shut-down screen while "
                   "the session ends.",
        .frame_ms = FRAME_MS, .step = 1, .round = FRAMES, .open = open_files, .line = line, .render = render, .moving = moving,
    };
    return splash_run(&win7, argc, argv);
}
