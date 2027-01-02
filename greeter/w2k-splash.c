/* Show Windows 2000's "Please wait..." status dialog while its shell starts,
 * or while the session ends: the Windows 2000 counterpart of xp-splash
 * (greeter/xp-splash.c), with its arguments and the words it reads from stdin
 * ('logoff', 'updating', 'saving', 'saved', 'shutdown'). After yuyukkuri's greeter/w2k-splash.py in
 * PR #14.
 *
 *   w2k-splash logon|logoff [--dpi N] [--xp [--assets DIR]]
 *
 * msgina's status dialog (2450), one third
 * down the screen, with Shut Down's banner and the strip under it moving, as
 * msgina moves it (5 pixels every 20 ms); its line is one of winlogon.exe's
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
 * The user's desktop (WINEPREFIX's wallpaper) is behind the dialog while the shell starts, and then
 * stays on the root window, and while the user is logged off, until the settings are saved; otherwise
 * the winlogon desktop's colour.
 *
 * For tests: --assets DIR [--lang LANG] stands for those files; --render
 * FILE.png --size WxH [--word WORD] [--phase N] draws the screen into a PNG file
 * and ends, without a display.
 *
 * For greeter/install.sh: "starting-up ASSETS FILE" writes the dialog that greeter/last-picture.c shows
 * while the computer starts.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w2k-splash. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "splash.h"
#include "w2kdialog.h"
#include "wallpaper.h"
#include "welcome.h"

static W2kScreen *screen;
static W2kStatus *status;
static char *assets_option, *lang_option;
static gboolean xp;
static gboolean on_desktop;   /* the last line's place is the user's desktop */
static char **given;   /* the command line: parsing takes the options out of argv */

/* XP's winlogon has the "Logging off..." line that Windows 2000's has not. */
enum { XP_IDS_STATUS_LOGOFF = 1691 };

/* winlogon.exe's lines (Windows 2000's has no "Logging off..." of XP's: the
 * log off takes the first step of its own sequence). */
static char *line(SplashWord word)
{
    static const guint32 numbers[] = {[SPLASH_LOGOFF] = W2K_IDS_STATUS_LOGOFF, [SPLASH_SAVING] = W2K_IDS_STATUS_SAVING,
                                      [SPLASH_SHUTDOWN] = W2K_IDS_STATUS_SHUTDOWN};
    on_desktop = word != SPLASH_SHUTDOWN;
    /* XP goes on to "Applying your personal settings..." only when there is group policy to apply
     * (seen on XP Professional, with and without a logon script); win4wine has none. */
    if (word == SPLASH_LOGON)
        return w2k_logon_line(screen->assets);
    if (xp && word == SPLASH_LOGOFF)
        return w2k_winlogon_string(screen->assets, XP_IDS_STATUS_LOGOFF);
    return word == SPLASH_UPDATING ? NULL : w2k_winlogon_string(screen->assets, numbers[word]);
}

static void saved(void)
{
    on_desktop = FALSE;
}

static cairo_surface_t *render(int width, int height, const char *text)
{
    /* The user's desktop is behind it until the user's settings are saved, and
     * the winlogon desktop's colour from there on (seen on both). */
    static cairo_surface_t *wallpaper;
    if (on_desktop && !wallpaper)
        wallpaper = wallpaper_desktop(g_getenv("WINEPREFIX"), width, height);
    screen->desktop = on_desktop ? wallpaper : NULL;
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

static gint64 now(void)
{
    return w2k_status_now(status);
}

/* The dialog is dragged by its title bar. */
static gboolean press(int x, int y)
{
    return w2k_status_press(screen, status, x, y);
}

static gboolean drag(int x, int y)
{
    return w2k_status_move(screen, x, y);
}

static void place(int x, int y, int grip_x, int grip_y)
{
    w2k_status_place(screen, x, y, grip_x, grip_y);
}

static cairo_surface_t *desktop(void)
{
    return screen->desktop;
}

/* XP's Welcome screen in this program's place, with its arguments less --xp;
 * returns only when it cannot be run. */
static void run_welcome(void)
{
    char *program = sibling_program("xp-splash", "xp-splash");
    GPtrArray *command = g_ptr_array_new();
    g_ptr_array_add(command, program);
    for (char **a = given + 1; *a; a++)
        if (strcmp(*a, "--xp"))
            g_ptr_array_add(command, *a);
    g_ptr_array_add(command, NULL);
    g_setenv("WIN4WINE_NO_CLASSIC", "1", TRUE);
    execv(program, (char **)command->pdata);
    fprintf(stderr, "w2k-splash: cannot run %s: %s\n", program, g_strerror(errno));
    g_ptr_array_free(command, TRUE);
    g_free(program);
}

static gboolean open_files(gboolean logoff, int dpi)
{
    /* The logon screen's files, or the session prefix's. */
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
            run_welcome();
        return FALSE;
    }
    screen = w2k_screen_new(assets, "", NULL);
    return TRUE;
}

/* "starting-up ASSETS FILE [LANG]": the dialog while the computer starts (starting-up.h). Windows 2000's with LANG,
 * otherwise XP's. */
static int write_starting_up(const char *assets, const char *file, const char *lang)
{
    enum { W = 1280, H = 1024 };
    char *problem = NULL, *cache = g_build_filename(g_get_user_cache_dir(), "win4wine", "w2k-splash", NULL);
    W2kAssets *a = lang ? w2k_assets_open(assets, lang, cache, &problem) : w2k_assets_open_xp(assets, cache, &problem);
    if (!a || !a->winlogon) {
        fprintf(stderr, "w2k-splash: %s\n", problem ? problem : "missing system32/winlogon.exe");
        return 1;
    }
    screen = w2k_screen_new(a, "", NULL);
    char *text = w2k_winlogon_string(a, W2K_IDS_STATUS_STARTING);
    if (!text || !*text)
        return 1;
    status = w2k_status_new(screen, text, W, H);
    /* The dialog is what is not the background. */
    const guint32 *pixels = (const void *)cairo_image_surface_get_data(status->base);
    int line = cairo_image_surface_get_stride(status->base) / 4, x0 = W, y0 = H, x1 = 0, y1 = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if ((pixels[y * line + x] ^ pixels[0]) & 0xffffff) {
                x0 = MIN(x0, x), x1 = MAX(x1, x + 1);
                y0 = MIN(y0, y), y1 = MAX(y1, y + 1);
            }
    return splash_write_starting_up(file, status->base, x0, y0, x1 - x0, y1 - y0, moving, status->place.w,
                                    W2K_STATUS_STEP);
}

int main(int argc, char **argv)
{
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "starting-up"))
        return write_starting_up(argv[2], argv[3], argv[4]);
    static const GOptionEntry options[] = {
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"xp", 0, 0, G_OPTION_ARG_NONE, &xp, "XP's, with the Welcome screen turned off", NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash win2k = {
        .name = "w2k-splash", .usage = " [--xp [--assets DIR]]", .options = options,
        .summary = "Show Windows 2000's status dialog while its shell starts, or while the session ends.",
        .frame_ms = W2K_STATUS_FRAME_MS, .step = W2K_STATUS_STEP, .now = now, .keeps_frame = TRUE,
        .open = open_files, .line = line, .render = render, .moving = moving, .press = press, .drag = drag,
        .place = place,
        .desktop = desktop,
        .saved = saved,
    };
    given = g_strdupv(argv);
    return splash_run(&win2k, argc, argv);
}
