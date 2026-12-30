/* Show XP's Welcome screen while the XP shell starts, or its log-off screen
 * while the session ends.
 *
 *   xp-splash logon|logoff [--dpi N] [--assets DIR]
 *
 * The session supervisor runs this. 'logon' goes on with the logon
 * screen's last picture (xp-greeter.c), as XP keeps it until the desktop is
 * there: "welcome", the account and winlogon's status line, until it is
 * terminated; 'logoff' shows "Logging off..." and changes its line for each
 * word read from stdin ('logoff', 'updating', 'saving', 'shutdown'). It exits with status 2
 * when the Welcome screen's files are not set up (greeter/install.sh), so the
 * session goes on without it. The window stays above the windows mapped after
 * it.
 *
 * --assets is w4w extract's output, without the greeter's configuration.
 *
 * With "classic_logon": true in the greeter's configuration it runs w2k-splash
 * --xp beside it in its place: XP with the Welcome screen turned off shows
 * msgina's status dialog.
 *
 * For tests: --render FILE.png --size WxH [--word WORD] draws the screen (for
 * 'logoff' with WORD's line) into a PNG file and ends, without a display;
 * --print-string N prints winlogon's string N.
 *
 * For greeter/install.sh: "starting-up ASSETS WxH FILE" writes the screen that greeter/last-picture.c shows
 * while the computer starts.
 *
 * bridge-wm/build.sh builds it into .local/bridge/xp-splash. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "splash.h"
#include "welcome.h"

static WelcomeScreen *screen;
static char *assets_option;
static int print_string;
static char **given;   /* the command line: parsing takes the options out of argv */

/* winlogon's lines. */
static char *line(SplashWord word)
{
    static const int numbers[] = {1682, 1691, 1687, 1684};
    return word == SPLASH_UPDATING ? NULL : assets_string(screen->assets, MODULE_WINLOGON, numbers[word]);
}

static cairo_surface_t *render(int width, int height, const char *text)
{
    welcome_set_status(screen, text);
    return welcome_render(screen, width, height, 1.0);
}

/* w2k-splash --xp with the same arguments; returns only when it cannot be run. */
static void run_classic(void)
{
    char *program = sibling_program("w2k-splash", "w2k-splash");
    GPtrArray *command = g_ptr_array_new();
    g_ptr_array_add(command, program);
    g_ptr_array_add(command, (char *)"--xp");
    for (char **a = given + 1; *a; a++)
        g_ptr_array_add(command, *a);
    g_ptr_array_add(command, NULL);
    execv(program, (char **)command->pdata);
    fprintf(stderr, "xp-splash: cannot run %s: %s\n", program, g_strerror(errno));
    g_ptr_array_free(command, TRUE);
    g_free(program);
}

static gboolean open_files(gboolean logoff, int dpi)
{
    /* The greeter's configuration; without it ASSETS stands for it. */
    char *config = NULL, *root = NULL, *picture_name = NULL, *problem = NULL;
    gboolean configured = g_file_get_contents(WELCOME_CONFIG, &config, NULL, NULL);
    if (!print_string && config_classic_logon(config) && !g_getenv("WIN4WINE_NO_CLASSIC"))
        run_classic();
    if (configured) {
        root = json_value(config, "assets");
        picture_name = json_value(config, "picture");
    } else if (assets_option)
        root = g_strdup(assets_option);
    Assets *assets = root ? assets_open(root, NULL, &problem) : NULL;
    if (!assets) {
        fprintf(stderr, "xp-splash: %s\n", problem ? problem : WELCOME_CONFIG " is missing");
        return FALSE;
    }
    if (print_string) {
        char *line = assets_string(assets, MODULE_WINLOGON, print_string);
        puts(line);
        exit(0);
    }
    struct passwd *entry = getpwuid(getuid());
    const char *name = entry ? entry->pw_name : "?";
    char **gecos = g_strsplit(entry && entry->pw_gecos ? entry->pw_gecos : "", ",", 2), *picture = NULL;
    char *own[] = {g_build_filename("/var/lib/AccountsService/icons", name, NULL),
                   g_build_filename(entry ? entry->pw_dir : g_get_home_dir(), ".face", NULL)};
    for (int i = 0; i < 2; i++)
        if (!picture && g_file_test(own[i], G_FILE_TEST_IS_REGULAR) && !access(own[i], R_OK))
            picture = g_strdup(own[i]);
    if (!picture)   /* as xp-greeter.c */
        picture = welcome_chosen_picture(name);
    if (!picture)   /* the picture of users without their own: XP's beach.bmp */
        picture = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    screen = welcome_screen_new(assets, dpi);
    welcome_add_user(screen, name, gecos[0] && *gecos[0] ? gecos[0] : NULL, picture);
    screen->mode = logoff ? MODE_STATUS : MODE_LOGON;
    screen->selected = logoff ? -1 : 0;
    return TRUE;
}

/* "starting-up ASSETS WxH FILE": the screen while the computer starts (starting-up.h). */
static int write_starting_up(const char *root, const char *size, const char *file)
{
    int width, height;
    char *problem = NULL;
    Assets *assets = assets_open(root, NULL, &problem);
    if (!assets || sscanf(size, "%dx%d", &width, &height) != 2 || width <= 0 || height <= 0) {
        fprintf(stderr, "xp-splash: %s\n", problem ? problem : "no such size");
        return 1;
    }
    screen = welcome_screen_new(assets, 96);
    screen->mode = MODE_STATUS;
    screen->selected = -1;
    cairo_surface_t *base = render(width, height, assets_string(assets, MODULE_WINLOGON, 1690));
    return splash_write_starting_up(file, base, 0, 0, width, height, NULL, 0, 1);
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "starting-up"))
        return write_starting_up(argv[2], argv[3], argv[4]);
    static const GOptionEntry options[] = {
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option,
         "w4w extract's output, without the greeter's configuration", "DIR"},
        {"print-string", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &print_string, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const Splash xp = {
        .name = "xp-splash", .usage = " [--assets DIR]", .options = options,
        .summary = "Show XP's Welcome screen while the XP shell starts, or its log-off screen while the session ends.",
        .open = open_files, .line = line, .render = render,
    };
    given = g_strdupv(argv);
    return splash_run(&xp, argc, argv);
}
