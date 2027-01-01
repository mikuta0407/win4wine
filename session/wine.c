/* win4wine-wine [--shell xp|reactos|win7|win2k] [WINE ARGUMENTS...]
 *
 * Run "wine" as the session runs it: in the shell's prefix, with the session's
 * Wine and its opt-ins (WIN4WINE_EXTERNAL_SHELL and the rest, session/shells.c),
 * so that a program started from outside the session, for example over ssh or
 * from another desktop, looks and behaves as one started from the shell.
 * Without them Wine runs the program with its own look (no Windows 7 Basic or
 * Luna frames), and plain "wine" uses ~/.wine and the first Wine in PATH.
 *
 * The shell is the one set up with setup.sh (~/.config/win4wine); with more
 * than one, the one used last, or --shell's (not another's while a session
 * runs). In a terminal of the session, plain "wine" has all
 * this already, unless the terminal's profile sets PATH anew (Solus); this runs
 * the session's Wine there, with the environment unchanged. A shell of another
 * install (one for all users in /opt/win4wine or one in a checkout) is left to
 * that install's win4wine-wine.
 *
 * Built as .local/bridge/win4wine-wine; session/install.sh puts a wrapper
 * into ~/.local/bin, and scripts/system-install.sh one into /usr/local/bin. */
#define _GNU_SOURCE
#include "prefix-update.h"
#include "shells.h"
#include "w4w.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char HELP[] =
    "win4wine-wine [--shell xp|reactos|win7|win2k] [WINE ARGUMENTS...]\n"
    "\n"
    "Run \"wine\" as the session runs it: in the shell's prefix, with the session's\n"
    "Wine and its opt-ins (WIN4WINE_EXTERNAL_SHELL and the rest, session/shells.c),\n"
    "so that a program started from outside the session, for example over ssh or\n"
    "from another desktop, looks and behaves as one started from the shell.\n"
    "Without them Wine runs the program with its own look (no Windows 7 Basic or\n"
    "Luna frames), and plain \"wine\" uses ~/.wine and the first Wine in PATH.\n"
    "\n"
    "The shell is the one set up with setup.sh (~/.config/win4wine); with more\n"
    "than one, the one used last, or --shell's (not another's while a session\n"
    "runs). In a terminal of the session, plain \"wine\" has all\n"
    "this already, unless the terminal's profile sets PATH anew (Solus); this runs\n"
    "the session's Wine there, with the environment unchanged.\n";

static int fail(const char *format, ...) G_GNUC_PRINTF(1, 2);
static int fail(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    fputs("win4wine-wine: ", stderr);
    vfprintf(stderr, format, ap);
    fputc('\n', stderr);
    va_end(ap);
    return 2;
}

static char *shell_names(const char *separator)
{
    GString *out = g_string_new(NULL);
    for (size_t i = 0; i < SHELL_COUNT; i++)
        g_string_append_printf(out, "%s%s", i ? separator : "", SHELLS[i].key);
    return g_string_free(out, FALSE);
}

static char *config_dir(void)
{
    const char *config = g_getenv("XDG_CONFIG_HOME");
    return config && *config ? g_build_filename(config, "win4wine", NULL)
                             : g_build_filename(g_get_home_dir(), ".config/win4wine", NULL);
}

/* VALUE as an existing path, resolved (~/ is the home folder); NULL with errno. */
static char *resolve(const char *value)
{
    if (!value) {
        errno = ENOENT;
        return NULL;
    }
    char *expanded = g_str_has_prefix(value, "~/") ? g_build_filename(g_get_home_dir(), value + 2, NULL)
                                                   : g_strdup(value);
    char *real = realpath(expanded, NULL);
    int saved = errno;
    g_free(expanded);
    char *result = real ? g_strdup(real) : NULL;
    free(real);
    errno = saved;
    return result;
}

static const Shell *active_in(const char *prefix)
{
    char *file = g_build_filename(prefix, ".win4wine/state.json", NULL), *problem = NULL;
    Json *state = json_read_file(file, &problem);
    const char *key = state ? json_str(state, "active", NULL) : NULL;
    const Shell *shell = key ? shell_find(key) : NULL;
    json_free(state);
    g_free(problem);
    g_free(file);
    return shell;
}

/* The last session's shell, where the sessions run in prefixes that shells share
 * (w4w shared): its part is there now. With an install for all users, the shells
 * can be in two prefixes, the user's own and a checkout's (a shell not logged on
 * to since); the one whose registry Wine wrote last counts. */
static const Shell *active_shell(const char *directory, const Shell **found, size_t count)
{
    const Shell *last = NULL;
    struct timespec newest = { 0 };
    for (size_t i = 0; i < count; i++) {
        char *file = g_build_filename(directory, found[i]->config, NULL), *problem = NULL;
        Json *config = json_read_file(file, &problem);
        const char *prefix = config && json_str(config, "template", NULL) ? json_str(config, "prefix", NULL) : NULL;
        if (!prefix)
            return NULL;
        char *registry = g_build_filename(prefix, "user.reg", NULL);
        struct stat st;
        if (active_in(prefix) == found[i] && !stat(registry, &st) &&
            (!last || st.st_mtim.tv_sec > newest.tv_sec ||
             (st.st_mtim.tv_sec == newest.tv_sec && st.st_mtim.tv_nsec > newest.tv_nsec))) {
            last = found[i];
            newest = st.st_mtim;
        }
        g_free(registry);
        json_free(config);
        g_free(problem);
        g_free(file);
    }
    return last;
}

/* Where the configured WINE is of another install than this program (.local of
 * a checkout or of /opt/win4wine), runs that install's win4wine-wine: its
 * programs fit its Wine and templates. Returns when this is the one. */
static void run_its_own(const char *wine, const Shell *shell, char **args, int count)
{
    const char *local = wine ? g_strrstr(wine, "/.local/") : NULL;
    if (!local)
        return;
    char *root = g_strndup(wine, local - wine);
    char *program = g_build_filename(root, ".local/bridge/win4wine-wine", NULL);
    char *theirs = resolve(program), *ours = resolve("/proc/self/exe");
    if (theirs && ours && strcmp(theirs, ours) && !access(theirs, X_OK)) {
        char **command = strv_new(theirs, "--shell", shell->key, NULL);
        for (int i = 0; i < count; i++)
            strv_append(&command, args[i]);
        execv(theirs, command);
    }
    g_free(ours);
    g_free(theirs);
    g_free(program);
    g_free(root);
}

/* The part of SHELL in the prefix of all shells (w4w shared): 0, or w4w's status. */
static int use_shell(const Shell *shell, const char *prefix, const char *template)
{
    char *w4w = g_build_filename(checkout_root(), ".local/bin/w4w", NULL);
    char *command[] = { w4w, "shared", "use", (char *)prefix, (char *)shell->key, (char *)template, NULL };
    int status = 1;
    if (!g_spawn_sync(NULL, command, NULL, G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL, NULL, NULL, &status, NULL))
        status = 1;
    g_free(w4w);
    return status;
}

/* Has Wine leave an outdated prefix alone (w4w wine-hold); 0 when done. */
static int hold_update(const char *wine, const char *prefix)
{
    char *w4w = g_build_filename(checkout_root(), ".local/bin/w4w", NULL);
    char *command[] = { w4w, "wine-hold", (char *)prefix, "--wine", (char *)wine, NULL };
    int status = 1;
    if (!g_spawn_sync(NULL, command, NULL, G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL, NULL, NULL, &status, NULL))
        status = 1;
    g_free(w4w);
    return status;
}

/* The Wine of the session this was started from, whose prefix is PREFIX, by the
 * configuration of its shell. Not by PATH: a terminal's profile may set it anew,
 * and another Wine cannot run in the session's prefix. NULL if PREFIX is
 * another prefix than the configuration's, or there is no configuration. */
static char *session_wine(const char *prefix)
{
    const char *name = g_getenv("WIN4WINE_SHELL"); /* unset: XP's */
    const Shell *shell = NULL;
    for (size_t i = 0; i < SHELL_COUNT && !shell; i++)
        if (!g_strcmp0(SHELLS[i].name, name))
            shell = &SHELLS[i];
    if (!shell)
        return NULL;
    char *directory = config_dir(), *file = g_build_filename(directory, shell->config, NULL), *problem = NULL;
    Json *config = json_read_file(file, &problem);
    char *wine = NULL;
    if (config && config->type == J_OBJECT) {
        char *own = resolve(json_str(config, "prefix", NULL)), *used = resolve(prefix);
        if (own && used && !strcmp(own, used))
            wine = resolve(json_str(config, "wine", NULL));
        g_free(own);
        g_free(used);
    }
    json_free(config);
    g_free(problem);
    g_free(file);
    g_free(directory);
    return wine;
}

int main(int argc, char **argv)
{
    char **args = argv + 1;
    int count = argc - 1;
    const char *wanted = NULL;
    if (count && (!strcmp(args[0], "-h") || !strcmp(args[0], "--help"))) {
        fputs(HELP, stdout);
        return 0;
    }
    if (count && g_str_has_prefix(args[0], "--shell")) {
        char *names = shell_names(", ");
        if (!strcmp(args[0], "--shell")) {
            if (count < 2)
                return fail("--shell needs one of %s", names);
            wanted = args[1];
            args += 2;
            count -= 2;
        } else if (g_str_has_prefix(args[0], "--shell=")) {
            wanted = args[0] + strlen("--shell=");
            args++;
            count--;
        }
        if (!shell_find(wanted))
            return fail("unknown shell '%s'; one of %s", wanted ? wanted : "", names);
        g_free(names);
    }

    const char *external = g_getenv("WIN4WINE_EXTERNAL_SHELL"), *prefix_env = g_getenv("WINEPREFIX");
    if (external && prefix_env && *prefix_env && !wanted) {
        /* Started from the session: its environment is the session's own. */
        char *own = session_wine(prefix_env);
        const char *wine = own ? own : "wine";
        char **command = strv_new(wine, NULL);
        for (int i = 0; i < count; i++)
            strv_append(&command, args[i]);
        execvp(wine, command);
        return fail("%s: %s", wine, strerror(errno));
    }

    char *directory = config_dir();
    const Shell *found[8];
    size_t nfound = 0;
    for (size_t i = 0; i < SHELL_COUNT; i++) {
        char *file = g_build_filename(directory, SHELLS[i].config, NULL);
        if (is_file(file))
            found[nfound++] = &SHELLS[i];
        g_free(file);
    }
    const Shell *shell = NULL;
    if (!wanted) {
        if (!nfound)
            return fail("no session set up in %s (scripts/setup.sh)", directory);
        if (nfound > 1) {
            GString *names = g_string_new(NULL);
            shell = active_shell(directory, found, nfound);
            for (size_t i = 0; i < nfound; i++)
                g_string_append_printf(names, "%s%s", i ? "|" : "", found[i]->key);
            if (!shell)
                return fail("more than one shell is set up; choose with --shell %s", names->str);
            g_string_free(names, TRUE);
        } else
            shell = found[0];
    } else {
        shell = shell_find(wanted);
        bool set_up = false;
        for (size_t i = 0; i < nfound; i++)
            set_up |= found[i] == shell;
        if (!set_up) {
            char *file = g_build_filename(directory, shell->config, NULL);
            return fail("the %s shell is not set up (%s)", shell->key, file);
        }
    }

    char *file = g_build_filename(directory, shell->config, NULL), *problem = NULL;
    Json *config = json_read_file(file, &problem);
    if (!config || config->type != J_OBJECT)
        return fail("%s: %s", file, problem ? problem : "not an object");
    const char *configured = json_str(config, "shell", "xp");
    if (strcmp(configured, shell->key))
        return fail("%s is for the %s shell", file, configured);
    run_its_own(json_str(config, "wine", NULL), shell, args, count);
    /* Another shell's session (--shell from its terminal) leaves none of its own opt-ins. */
    char **env = g_get_environ();
    char **base = g_new0(char *, g_strv_length(env) + 1);
    for (size_t i = 0, n = 0; env[i]; i++)
        if (!g_str_has_prefix(env[i], "WIN4WINE_"))
            base[n++] = g_strdup(env[i]);
    g_strfreev(env);
    const char *names[] = { "wine", "prefix" };
    char *paths[2];
    for (int i = 0; i < 2; i++) {
        const char *value = json_str(config, names[i], NULL);
        if (!(paths[i] = resolve(value)))
            return fail("%s: %s", value ? value : names[i], strerror(errno));
    }
    const char *template = json_str(config, "template", NULL);
    if (template && active_in(paths[1]) != shell && use_shell(shell, paths[1], template))
        return fail("another shell's session uses the programs' prefix; leave out --shell");
    char *settings = g_build_filename(checkout_root(), ".local/bridge/settings", NULL);
    base = shell_environment(base, shell, paths[0], paths[1], json_str(config, "locale", NULL), settings);
    PrefixUpdate update = prefix_update(paths[0], paths[1]);
    if (update == PREFIX_UPDATING)
        fprintf(stderr, "win4wine-wine: the update of %s to this Wine is not finished; the next login finishes it\n",
                paths[1]);
    if (update == PREFIX_OUTDATED) {
        /* Wine would update the prefix by itself and put its registrations over
         * the shell's: the update is the next login's (the supervisor's note). */
        if (hold_update(paths[0], paths[1])) {
            fprintf(stderr, "win4wine-wine: %s is not up to date with this Wine; Wine updates it now\n", paths[1]);
            /* Registering mscoree would offer to install Wine Mono. */
            char *overrides = g_strconcat("mscoree=;", g_environ_getenv(base, "WINEDLLOVERRIDES"), NULL);
            base = g_environ_setenv(base, "WINEDLLOVERRIDES", overrides, TRUE);
            g_free(overrides);
        } else
            fprintf(stderr, "win4wine-wine: %s is not up to date with this Wine; the next login updates it\n",
                    paths[1]);
    }
    char *marker = g_build_filename(paths[1], shell->marker, NULL);
    if (!is_file(marker))
        return fail("%s is not the %s shell's prefix", paths[1], shell->key);
    /* Wine's fixmes stay out of the terminal, as in the session's logs. */
    if (!g_environ_getenv(base, "WINEDEBUG"))
        base = g_environ_setenv(base, "WINEDEBUG", "fixme-all", TRUE);
    char **command = strv_new(paths[0], NULL);
    for (int i = 0; i < count; i++)
        strv_append(&command, args[i]);
    execve(paths[0], command, base);
    return fail("%s: %s", paths[0], strerror(errno));
}
