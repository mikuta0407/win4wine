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
 *   ros-splash starting-up ASSETS FILE LANG
 *
 * writes the dialog with "ReactOS is starting up..." for the time before the logon
 * screen (starting-up.h).
 *
 * For tests: --render FILE.png --size WxH [--word WORD] [--phase N] draws the
 * screen into a PNG file and ends, without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/ros-splash. */
#define _GNU_SOURCE
#include <glib.h>
#include <stdio.h>
#include <string.h>

#include "rosdialog.h"
#include "splash.h"
#include "xwin.h"

static RosScreen *screen;
static gboolean japanese; /* ReactOS has not all its lines in Japanese */
static Rect bar;
static char *assets_option, *lang_option;

static char *line(SplashWord word)
{
    static const guint32 numbers[] = {ROS_IDS_PERSONAL, ROS_IDS_LOGGINGOFF, ROS_IDS_SAVING, ROS_IDS_SHUTTINGDOWN};
    return word == SPLASH_UPDATING ? updating_line(japanese) : ros_winlogon_string(screen->assets, numbers[word]);
}

static cairo_surface_t *render(int width, int height, const char *text)
{
    g_free(screen->status);
    screen->status = g_strdup(text);
    bar = ros_bar(screen, width, height);
    return ros_render(screen, width, height);
}

static cairo_surface_t *moving(gint64 phase, int *x, int *y)
{
    cairo_surface_t *part = cairo_image_surface_create(CAIRO_FORMAT_RGB24, bar.w, bar.h);
    cairo_t *cr = cairo_create(part);
    screen->bar = (int)(phase % bar.w);
    ros_draw_bar(screen, cr, 0, 0);
    cairo_destroy(cr);
    *x = bar.x, *y = bar.y;
    return part;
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

static gboolean open_files(gboolean logoff, int dpi)
{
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
        return FALSE;
    }
    screen = ros_screen_new(assets, "", NULL);
    screen->page = ROS_STATUS;
    return TRUE;
}

/* ReactOS has it on the desktop's plain color, before the wallpaper: as recorded on ReactOS 0.4.16; the line is
 * that of its winlogon.c. */
static int write_starting_up(const char *assets, const char *file, const char *lang)
{
    enum { W = 1280, H = 1024 };
    RosAssets *a = open_assets(assets, lang);
    char *text = a ? ros_winlogon_string(a, ROS_IDS_STARTINGUP) : NULL;
    if (!text || !*text) {
        fputs("ros-splash: no line for the start\n", stderr);
        return 1;
    }
    screen = ros_screen_new(a, "", NULL);
    screen->page = ROS_STATUS;
    cairo_surface_t *base = render(W, H, text);
    Rect dialog;
    ros_geometry(screen, W, H, &dialog, NULL, NULL);
    cairo_t *cr = cairo_create(base);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_rectangle(cr, dialog.x, dialog.y, dialog.w, dialog.h);
    cairo_set_source_rgb(cr, 58 / 255.0, 110 / 255.0, 165 / 255.0);
    cairo_fill(cr);
    cairo_destroy(cr);
    return splash_write_starting_up(file, base, dialog.x, dialog.y, dialog.w, dialog.h, moving, bar.w, ROS_BAR_STEP);
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "starting-up"))
        return write_starting_up(argv[2], argv[3], argv[4]);
    static const GOptionEntry options[] = {
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option, "w4w extract-reactos's output", "DIR"},
        {"lang", 0, 0, G_OPTION_ARG_STRING, &lang_option, "the dialogs' language", "ja|en"},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash reactos = {
        .name = "ros-splash", .usage = " [--assets DIR] [--lang ja|en]", .options = options,
        .summary = "Show ReactOS's status dialog while its shell starts, or while the session ends.",
        .frame_ms = ROS_BAR_MS, .step = ROS_BAR_STEP, .keeps_frame = TRUE,
        .open = open_files, .line = line, .render = render, .moving = moving,
    };
    return splash_run(&reactos, argc, argv);
}
