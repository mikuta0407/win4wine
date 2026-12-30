/* The shells a session can start, and the environment its Wine programs run
 * in: the supervisor's (session/supervisor.c) and win4wine-wine's
 * (session/wine.c), so that a program started from outside the session gets
 * the session's prefix, Wine and opt-ins. */
#ifndef WIN4WINE_SHELLS_H
#define WIN4WINE_SHELLS_H

#include <glib.h>
#include <stdbool.h>
#include <stddef.h>

/* The prefix is made for one of them (w4w create, w4w reactos, w4w win7,
 * w4w vista, w4w win8, w4w win81, w4w win10, w4w win1507, w4w win2k, w4w nt4, w4w winme,
 * w4w win98, w4w win95, w4w nt351, w4w wfw311, w4w win211, w4w win101); its
 * staging step runs before each start. */
typedef struct {
    const char *key, *marker, *module, *command;
    const char *stage[2]; /* w4w COMMAND [SUBCOMMAND] PREFIX --wine WINE */
    const char *welcome; /* the screen over the shell's start and the session's end */
    bool folders;
    const char *name, *switcher;
    const char *config;  /* its session.json in ~/.config/win4wine (scripts/setup.sh) */
    const char *version; /* WIN4WINE_SHELL_VERSION: tells a shell apart that runs as another one (NAME) */
} Shell;

extern const Shell SHELLS[];
extern const size_t SHELL_COUNT;

/* The shell of KEY (xp, reactos, win7, ..., win101: SHELLS' first fields), or NULL. */
const Shell *shell_find(const char *key);

/* ENV (consumed) with the variables every Wine program of SHELL's session
 * needs: WINE and PREFIX resolved, LOCALE (may be NULL) the session.json's,
 * SETTINGS the settings helper (session/settings.c). */
char **shell_environment(char **env, const Shell *shell, const char *wine, const char *prefix, const char *locale,
                         const char *settings);

/* ENV (consumed) with the names of its variables in WIN4WINE_SESSION_VARIABLES:
 * the shell makes its environment anew from the registry when an installer
 * changes PATH, and Wine's ntdll keeps these (Wine patch 0254). For the
 * finished environment; shell_environment() has done it for its own. */
char **session_variables(char **env);

#endif
