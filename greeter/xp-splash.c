/* Show XP's Welcome screen while the XP shell starts, or its log-off screen
 * while the session ends.
 *
 *   xp-splash logon|logoff [--dpi N] [--assets DIR]
 *
 * The session supervisor runs this. 'logon' shows XP's big "welcome" until it
 * is terminated; 'logoff' shows "Logging off..." and changes its line for each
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
 * bridge-wm/build.sh builds it into .local/bridge/xp-splash. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "welcome.h"
#include "xwin.h"

enum { UPDATING = -1 }; /* updating_line() */

/* winlogon's line for a word. */
static int status_number(const char *word)
{
    return !strcmp(word, "logon") ? 1679 : !strcmp(word, "logoff") ? 1691 : !strcmp(word, "saving") ? 1687
           : !strcmp(word, "shutdown") ? 1684 : !strcmp(word, "updating") ? UPDATING : 0;
}

static WelcomeScreen *screen;

static void set_status(const char *word)
{
    int number = status_number(word);
    char *line = assets_string(screen->assets, MODULE_WINLOGON, number == UPDATING ? status_number("logoff") : number);
    if (number == UPDATING) {
        char *logoff = line;
        line = updating_line(has_kana(logoff));
        g_free(logoff);
    }
    welcome_set_status(screen, line);
    g_free(line);
}

static volatile sig_atomic_t terminated;

static void on_terminate(int number)
{
    (void)number;
    terminated = 1;
}

/* w2k-splash --xp with ARGV's arguments; returns only when it cannot be run. */
static void run_classic(char **argv)
{
    char *program = sibling_program("w2k-splash", "w2k-splash");
    GPtrArray *command = g_ptr_array_new();
    g_ptr_array_add(command, program);
    g_ptr_array_add(command, (char *)"--xp");
    for (char **a = argv + 1; *a; a++)
        g_ptr_array_add(command, *a);
    g_ptr_array_add(command, NULL);
    execv(program, (char **)command->pdata);
    fprintf(stderr, "xp-splash: cannot run %s: %s\n", program, g_strerror(errno));
    g_ptr_array_free(command, TRUE);
    g_free(program);
}

int main(int argc, char **argv)
{
    int dpi = 96, width = 0, height = 0, print_string = 0;
    char *assets_option = NULL, *render_file = NULL, *render_size = NULL, *render_word = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the XP shell's LogPixels", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option,
         "w4w extract's output, without the greeter's configuration", "DIR"},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"print-string", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &print_string, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, "Show XP's Welcome screen while the XP shell starts, or its log-off "
                                          "screen while the session ends.");
    g_option_context_add_main_entries(context, entries, NULL);
    char **given = g_strdupv(argv);   /* parsing takes the options out of argv */
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 ||
        (strcmp(argv[1], "logon") && strcmp(argv[1], "logoff"))) {
        fprintf(stderr, "%s\nusage: xp-splash logon|logoff [--dpi N] [--assets DIR]\n", error ? error->message : "");
        return 2;
    }
    gboolean logoff = !strcmp(argv[1], "logoff");

    /* The greeter's configuration; without it ASSETS stands for it. */
    char *config = NULL, *root = NULL, *picture_name = NULL, *problem = NULL;
    gboolean configured = g_file_get_contents(WELCOME_CONFIG, &config, NULL, NULL);
    if (!print_string && config_classic_logon(config) && !g_getenv("WIN4WINE_NO_CLASSIC"))
        run_classic(given);
    if (configured) {
        root = json_value(config, "assets");
        picture_name = json_value(config, "picture");
    } else if (assets_option)
        root = g_strdup(assets_option);
    Assets *assets = root ? assets_open(root, NULL, &problem) : NULL;
    if (!assets) {   /* Not set up: the session runs without it. */
        fprintf(stderr, "xp-splash: %s\n", problem ? problem : WELCOME_CONFIG " is missing");
        return 2;
    }
    if (print_string) {
        char *line = assets_string(assets, MODULE_WINLOGON, print_string);
        puts(line);
        return 0;
    }
    struct passwd *entry = getpwuid(getuid());
    const char *name = entry ? entry->pw_name : "?";
    char **gecos = g_strsplit(entry && entry->pw_gecos ? entry->pw_gecos : "", ",", 2), *picture = NULL;
    char *own[] = {g_build_filename("/var/lib/AccountsService/icons", name, NULL),
                   g_build_filename(entry ? entry->pw_dir : g_get_home_dir(), ".face", NULL)};
    for (int i = 0; i < 2; i++)
        if (!picture && g_file_test(own[i], G_FILE_TEST_IS_REGULAR) && !access(own[i], R_OK))
            picture = g_strdup(own[i]);
    if (!picture)   /* the picture of users without their own: XP's beach.bmp */
        picture = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    screen = welcome_screen_new(assets, dpi);
    welcome_add_user(screen, name, gecos[0] && *gecos[0] ? gecos[0] : NULL, picture);
    screen->mode = logoff ? MODE_STATUS : MODE_WELCOME;
    set_status(argv[1]);

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (render_word && status_number(render_word))
            set_status(render_word);
        cairo_surface_t *surface = welcome_render(screen, width, height, 1.0);
        return cairo_surface_write_to_png(surface, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "xp-splash: cannot open the display\n");
        return 1;
    }
    Window window = xwin_cover(d, ExposureMask, &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    cairo_surface_t *surface = welcome_render(screen, width, height, 1.0);
    xwin_show(d, window, surface);
    /* The supervisor waits for this name before it goes on to end the session. */
    XStoreName(d, window, "win4wine-splash");
    XMapWindow(d, window);
    XFlush(d);

    struct sigaction action = {.sa_handler = on_terminate};
    sigaction(SIGTERM, &action, NULL);
    int words = logoff ? STDIN_FILENO : -1;
    while (!terminated) {
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            /* Stay above what the session maps or raises meanwhile, as XP's Welcome screen does. */
            gboolean mapped = event.type == MapNotify && event.xmap.window != window;
            gboolean raised = event.type == ConfigureNotify && event.xconfigure.window != window &&
                              event.xconfigure.above == window;
            if (mapped || raised) {
                XRaiseWindow(d, window);
                XFlush(d);
            }
        }
        struct pollfd fds[2] = {{ConnectionNumber(d), POLLIN, 0}, {words, POLLIN, 0}};
        if (poll(fds, words >= 0 ? 2 : 1, -1) < 0)
            continue;   /* a signal */
        if (fds[0].revents & (POLLERR | POLLHUP))
            return 0;   /* the X server is gone */
        if (words >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            char text[257];
            ssize_t n = read(words, text, 256);
            if (n <= 0) {
                words = -1;   /* The supervisor is gone; stay until the X server ends. */
                continue;
            }
            text[n] = 0;
            char **given = g_strsplit_set(text, " \t\r\n", -1);
            for (char **word = given; *word; word++)
                if (status_number(*word)) {
                    set_status(*word);
                    cairo_surface_destroy(surface);
                    surface = welcome_render(screen, width, height, 1.0);
                    xwin_show(d, window, surface);
                }
            g_strfreev(given);
        }
    }
    if (logoff)
        /* Keep the last line on the screen until the display manager ends the X server. */
        xwin_set_root_background(d, surface);
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
