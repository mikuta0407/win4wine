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
 * this already; this runs it unchanged there.
 *
 * Built as .local/bridge/win4wine-wine; session/install.sh puts a wrapper
 * into ~/.local/bin. */
#define _GNU_SOURCE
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
    "this already; this runs it unchanged there.\n";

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

/* Whether Wine updates PREFIX when its next program starts: .update-timestamp
 * has the time of the wine.inf it was last updated from (or "disable").
 * While w4w updates a prefix (shellprefix.UpdateWine) it says
 * "disable:w4w-update", and still does after an update that was cut off:
 * Wine does not update by itself then, the shell's next stage does. */
static bool prefix_outdated(const char *wine, const char *prefix)
{
    char *bin = g_path_get_dirname(wine), *root = g_path_get_dirname(bin);
    char *inf = g_build_filename(root, "share/wine/wine.inf", NULL);
    char *file = g_build_filename(prefix, ".update-timestamp", NULL), *text = NULL;
    struct stat info;
    bool outdated = false;
    if (!stat(inf, &info)) {
        if (!g_file_get_contents(file, &text, NULL, NULL))
            outdated = true;
        else if (g_str_has_prefix(text, "disable:w4w-update"))
            fprintf(stderr, "win4wine-wine: the update of %s to this Wine is not finished; the next login finishes it\n",
                    prefix);
        else if (!g_str_has_prefix(text, "disable"))
            outdated = g_ascii_strtoll(text, NULL, 10) != (gint64)info.st_mtime;
    }
    g_free(text);
    g_free(file);
    g_free(inf);
    g_free(root);
    g_free(bin);
    return outdated;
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

/* The last session's shell, where all sessions run in one prefix (w4w
 * shared): its part is there now. */
static const Shell *active_shell(const char *directory, const Shell **found, size_t count)
{
    char *shared = NULL;
    for (size_t i = 0; i < count; i++) {
        char *file = g_build_filename(directory, found[i]->config, NULL), *problem = NULL;
        Json *config = json_read_file(file, &problem);
        const char *prefix = config && json_str(config, "template", NULL) ? json_str(config, "prefix", NULL) : NULL;
        if (!prefix || (shared && strcmp(shared, prefix)))
            return NULL;
        if (!shared)
            shared = g_strdup(prefix);
        json_free(config);
        g_free(problem);
        g_free(file);
    }
    const Shell *shell = active_in(shared);
    g_free(shared);
    return shell;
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
        char **command = strv_new("wine", NULL);
        for (int i = 0; i < count; i++)
            strv_append(&command, args[i]);
        execvp("wine", command);
        return fail("wine: %s", strerror(errno));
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
    if (prefix_outdated(paths[0], paths[1])) {
        /* The update registers mscoree, which would offer to install Wine Mono. */
        char *overrides = g_strconcat("mscoree=;", g_environ_getenv(base, "WINEDLLOVERRIDES"), NULL);
        base = g_environ_setenv(base, "WINEDLLOVERRIDES", overrides, TRUE);
        g_free(overrides);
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
