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
 * "w7-splash desktop" puts the user's wallpaper (WINEPREFIX's) on the root window and ends: Windows 7 shows
 * it between the end of the taskbar and "Logging off..." (seen on SP1). The logon screen left "Welcome" there.
 *
 * For tests: --render FILE.png --size WxH [--word WORD] [--phase N] draws the
 * screen into a PNG file and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w7-splash. */
#define _GNU_SOURCE
#include <glib.h>
#include <stdio.h>
#include <string.h>

#include "splash.h"
#include "w7logon.h"
#include "wallpaper.h"
#include "xwin.h"

static W7Assets *assets;
static W7Screen *screen;
static Resources *winlogon, *wininit;
static double scale;
static Rect place;              /* the animation's */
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

/* The screen without the animation, and the animation's place. */
static cairo_surface_t *render(int width, int height, const char *text)
{
    return base = w7_status(screen, width, height, text, scale, &place);
}

/* The animation's frame PHASE over the background and the line. */
static cairo_surface_t *moving(gint64 phase, int *x, int *y)
{
    cairo_surface_t *part = cairo_image_surface_create(CAIRO_FORMAT_RGB24, place.w, place.h);
    cairo_t *cr = cairo_create(part);
    cairo_set_source_surface(cr, base, -place.x, -place.y);
    cairo_paint(cr);
    w7_draw_wait(screen, cr, (Rect){0, 0, place.w, place.h}, phase);
    cairo_destroy(cr);
    *x = place.x, *y = place.y;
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
    screen = w7_screen_new(assets, "", NULL, NULL, 0);
    return TRUE;
}

static int leave_desktop(void)
{
    Display *d = XOpenDisplay(NULL);
    if (!d)
        return 1;
    int number = DefaultScreen(d);
    cairo_surface_t *desktop = wallpaper_desktop(g_getenv("WINEPREFIX"), DisplayWidth(d, number), DisplayHeight(d, number));
    if (desktop)
        xwin_set_root_background(d, desktop);
    XCloseDisplay(d);
    return desktop ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "desktop"))
        return leave_desktop();
    static const GOptionEntry options[] = {
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option, "w4w extract-win7's output", "DIR"},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash win7 = {
        .name = "w7-splash", .usage = " [--assets DIR]", .options = options,
        .summary = "Show Windows 7's Welcome screen while its shell starts, or its log-off or shut-down screen while "
                   "the session ends.",
        .frame_ms = W7_WAIT_MS, .step = 1, .keeps_frame = TRUE, .open = open_files, .line = line,
        .render = render, .moving = moving,
    };
    return splash_run(&win7, argc, argv);
}
