/* Show Windows 2000's "Please wait..." status dialog while its shell starts,
 * or while the session ends: the Windows 2000 counterpart of xp-splash
 * (greeter/xp-splash.c), with its arguments and the words it reads from stdin
 * ('logoff', 'updating', 'saving', 'shutdown'). After yuyukkuri's greeter/w2k-splash.py in
 * PR #14.
 *
 *   w2k-splash logon|logoff [--dpi N]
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
 * For tests: --assets DIR [--lang LANG] stands for those files; --render
 * FILE.png --size WxH [--word WORD] [--phase N] draws the screen into a PNG file
 * and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w2k-splash. */
#define _GNU_SOURCE
#include <glib.h>
#include <stdio.h>
#include <string.h>

#include "splash.h"
#include "w2kdialog.h"

static W2kScreen *screen;
static W2kStatus *status;
static char *assets_option, *lang_option;

/* winlogon.exe's lines (Windows 2000's has no "Logging off..." of XP's: the
 * log off takes the first step of its own sequence). */
static char *line(SplashWord word)
{
    static const guint32 numbers[] = {W2K_IDS_STATUS_PERSONAL, W2K_IDS_STATUS_LOGOFF, W2K_IDS_STATUS_SAVING,
                                      W2K_IDS_STATUS_SHUTDOWN};
    return word == SPLASH_UPDATING ? NULL : w2k_winlogon_string(screen->assets, numbers[word]);
}

static cairo_surface_t *render(int width, int height, const char *text)
{
    w2k_status_free(status);
    status = w2k_status_new(screen, text, width, height);
    return cairo_surface_reference(status->base);
}

static cairo_surface_t *moving(gint64 phase, int *x, int *y)
{
    Rect r = status->place;
    cairo_surface_t *part = cairo_image_surface_create(CAIRO_FORMAT_RGB24, r.w, r.h);
    cairo_t *cr = cairo_create(part);
    w2k_status_wave(status, cr, 0, 0, (int)(phase % r.w));
    cairo_destroy(cr);
    *x = r.x, *y = r.y;
    return part;
}

static gboolean open_files(gboolean logoff, int dpi)
{
    /* The logon screen's files, or the session prefix's. */
    char *config = NULL, *root = NULL, *lang = NULL, *problem = NULL;
    if (assets_option) {
        root = g_strdup(assets_option);
        lang = g_strdup(lang_option);
    } else if (g_file_get_contents(W2K_CONFIG, &config, NULL, NULL)) {
        root = json_value(config, "assets");
        lang = json_value(config, "lang");
    } else
        w2k_session_assets(&root, &lang);
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    char *cache = xdg && *xdg ? g_build_filename(xdg, "win4wine/w2k-splash", NULL)
                              : g_build_filename(g_get_home_dir(), ".cache/win4wine/w2k-splash", NULL);
    W2kAssets *assets = root ? w2k_assets_open(root, lang ? lang : "ja", cache, &problem) : NULL;
    if (!assets) {
        fprintf(stderr, "w2k-splash: %s\n", problem ? problem : "no Windows 2000 files (" W2K_CONFIG ", win2k-shell.json)");
        return FALSE;
    }
    if (!assets->winlogon) {
        fputs("w2k-splash: missing system32/winlogon.exe\n", stderr);
        return FALSE;
    }
    screen = w2k_screen_new(assets, "", NULL);
    return TRUE;
}

int main(int argc, char **argv)
{
    static const GOptionEntry options[] = {
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash win2k = {
        .name = "w2k-splash", .usage = "", .options = options,
        .summary = "Show Windows 2000's status dialog while its shell starts, or while the session ends.",
        .frame_ms = W2K_STATUS_FRAME_MS, .step = W2K_STATUS_STEP, .keeps_frame = TRUE,
        .open = open_files, .line = line, .render = render, .moving = moving,
    };
    return splash_run(&win2k, argc, argv);
}
