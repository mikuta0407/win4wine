/* The shells a session can start, and the environment its Wine programs run in (session/shells.h). */
#include "shells.h"

#include <string.h>

const Shell SHELLS[] = {
    { "xp", "xp-shell.json", "xp-explorer", "C:\\xp\\xp-explorer.exe", { "stage", NULL },
      "xp-splash", true, NULL, NULL, "session.json", NULL },
    { "reactos", "reactos-shell.json", "ros-explorer", "C:\\ros\\ros-explorer.exe", { "reactos", "stage" },
      NULL, true, "reactos", "reactos", "reactos-session.json", NULL },
    /* Experimental: Windows 7's x64 explorer (w4w win7). */
    { "win7", "win7-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "win7", "stage" },
      "w7-splash", true, "win7", "win7", "win7-session.json", NULL },
    /* Windows Vista's x64 explorer (w4w vista), whose files have the places of
     * Windows 7's: Wine's changes for Windows 7's shell hold for it too, and
     * WIN4WINE_SHELL_VERSION tells it apart where the two differ. */
    { "vista", "vista-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "vista", "stage" },
      "w7-splash", true, "win7", "win7", "vista-session.json", "vista" },
    /* Windows 8's x64 explorer (w4w win8), in the same way. */
    { "win8", "win8-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "win8", "stage" },
      NULL, true, "win7", "win7", "win8-session.json", "8" },
    /* Windows 8.1's (w4w win81): Wine and the session do the same as for 8. */
    { "win81", "win81-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "win81", "stage" },
      NULL, true, "win7", "win7", "win81-session.json", "8" },
    /* Windows 10's (w4w win10), likewise. */
    { "win10", "win10-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "win10", "stage" },
      NULL, true, "win7", "win7", "win10-session.json", "8" },
    /* The same of version 1507's usual editions, with their Store apps (w4w win1507). */
    { "win1507", "win1507-shell.json", "w7-explorer", "C:\\w7\\w7-explorer.exe", { "win1507", "stage" },
      NULL, true, "win7", "win7", "win1507-session.json", "8" },
    /* Windows 2000's explorer (w4w win2k), after yuyukkuri's PR #14. */
    { "win2k", "win2k-shell.json", "w2k-explorer", "C:\\win2k\\w2k-explorer.exe", { "win2k", "stage" },
      "w2k-splash", true, "win2k", NULL, "win2k-session.json", NULL },
    /* Windows NT 4.0's (w4w nt4), whose files have the places of Windows
     * 2000's, as Vista's have 7's. */
    { "nt4", "nt4-shell.json", "w2k-explorer", "C:\\win2k\\w2k-explorer.exe", { "nt4", "stage" },
      NULL, true, "win2k", NULL, "nt4-session.json", "nt4" },
    /* Windows Me's, 98's and 95's (w4w winme, win98, win95), likewise: 32-bit shells with 16-bit halves. */
    { "winme", "winme-shell.json", "w2k-explorer", "C:\\win2k\\w2k-explorer.exe", { "winme", "stage" },
      NULL, true, "win2k", NULL, "winme-session.json", "me" },
    { "win98", "win98-shell.json", "w2k-explorer", "C:\\win2k\\w2k-explorer.exe", { "win98", "stage" },
      NULL, true, "win2k", NULL, "win98-session.json", "98" },
    { "win95", "win95-shell.json", "w2k-explorer", "C:\\win2k\\w2k-explorer.exe", { "win95", "stage" },
      NULL, true, "win2k", NULL, "win95-session.json", "95" },
    /* Windows NT 3.51's (w4w nt351): Program Manager, and the desktop behind
     * it (xp-explorer/helpers/nt351shell.c). */
    { "nt351", "nt351-shell.json", "nt351-shell", "C:\\win2k\\nt351-shell.exe", { "nt351", "stage" },
      NULL, true, "win2k", NULL, "nt351-session.json", "nt351" },
    /* Windows for Workgroups 3.11's (w4w wfw311), likewise: every program a 16-bit one. */
    { "wfw311", "wfw311-shell.json", "nt351-shell", "C:\\win2k\\nt351-shell.exe", { "wfw311", "stage" },
      NULL, true, "win2k", NULL, "wfw311-session.json", "wfw311" },
    /* Windows 2.11's and 1.01's (w4w win211, w4w win101), likewise: the MS-DOS Executive. */
    { "win211", "win211-shell.json", "nt351-shell", "C:\\win2k\\nt351-shell.exe", { "win211", "stage" },
      NULL, true, "win2k", NULL, "win211-session.json", "win211" },
    { "win101", "win101-shell.json", "nt351-shell", "C:\\win2k\\nt351-shell.exe", { "win101", "stage" },
      NULL, true, "win2k", NULL, "win101-session.json", "win101" },
};
const size_t SHELL_COUNT = G_N_ELEMENTS(SHELLS);

const Shell *shell_find(const char *key)
{
    for (size_t i = 0; key && i < SHELL_COUNT; i++)
        if (!strcmp(SHELLS[i].key, key))
            return &SHELLS[i];
    return NULL;
}

char **session_variables(char **env)
{
    env = g_environ_unsetenv(env, "WIN4WINE_SESSION_VARIABLES");
    GString *names = g_string_new(NULL);
    for (size_t i = 0; env[i]; i++) {
        const char *end = strchr(env[i], '=');
        if (end && end != env[i])
            g_string_append_printf(names, "%s%.*s", names->len ? ";" : "", (int)(end - env[i]), env[i]);
    }
    env = g_environ_setenv(env, "WIN4WINE_SESSION_VARIABLES", names->str, TRUE);
    g_string_free(names, TRUE);
    return env;
}

char **shell_environment(char **env, const Shell *shell, const char *wine, const char *prefix, const char *locale,
                         const char *settings)
{
    /* WIN4WINE_EXTERNAL_SHELL is the opt-in of win4wine's Wine changes: without
     * it a program gets Wine's own behaviour (no Windows 7 Basic frames, for one).
     * No winemenubuilder: for each link an installer saves on the desktop it
     * writes a Linux launcher (NAME.desktop) beside it, into the prefix's
     * Desktop folder, which the shell shows as a desktop item of its own.
     * mscoree stays Wine's: .NET 5 and later bring their own runtime, but Wine
     * loads its IL-only assemblies through it. Only creating and updating a
     * prefix run without it (w4w), as registering it offers Wine Mono.
     * No Gecko. In XP's prefix the registry disables mshtml (for
     * every program but iexplore.exe, which gets XP's): an override here would
     * beat it and leave Internet Explorer 6 without its HTML engine. Windows
     * 2000's prefix does the same for w2k-explorer.exe, whose Web view needs
     * its HTML engine (w4w win2k). */
    bool registry = !strcmp(shell->module, "xp-explorer") || !strcmp(shell->module, "w2k-explorer");
    char *overrides = g_strdup_printf("explorer=b;%s=n;%suxtheme=b;winemenubuilder.exe=d", shell->module,
                                      registry ? "" : "mshtml=;");
    env = g_environ_setenv(env, "WINEPREFIX", prefix, TRUE);
    env = g_environ_setenv(env, "WIN4WINE_EXTERNAL_SHELL", "1", TRUE);
    env = g_environ_setenv(env, "WINEDLLOVERRIDES", overrides, TRUE);
    g_free(overrides);
    /* Wine's explorer.exe hands folder windows to the shell's own explorer. */
    if (shell->folders)
        env = g_environ_setenv(env, "WIN4WINE_FOLDER_SHELL", shell->command, TRUE);
    /* The proxy draws ReactOS's Alt+Tab window instead of XP's. */
    if (shell->switcher)
        env = g_environ_setenv(env, "WIN4WINE_SWITCHER", shell->switcher, TRUE);
    /* Wine leaves ReactOS's own controls to it (Start button, dialogs); with
     * Windows 7's shell the XP shell's taskbar replacements are left out and
     * the Windows 7 changes apply (patches 0121 to 0142). */
    if (shell->name)
        env = g_environ_setenv(env, "WIN4WINE_SHELL", shell->name, TRUE);
    if (shell->version)
        env = g_environ_setenv(env, "WIN4WINE_SHELL_VERSION", shell->version, TRUE);
    else
        env = g_environ_unsetenv(env, "WIN4WINE_SHELL_VERSION");
    /* Windows' settings dialogs change the Linux system through this helper (Wine patch 0284). */
    env = g_environ_setenv(env, "WIN4WINE_SETTINGS", settings, TRUE);
    /* The prefix decides its architecture; the recovery prefix takes Wine's default. */
    env = g_environ_unsetenv(env, "WINEARCH");
    /* "wine" in the session's prefix must be this Wine, not another one in
     * PATH, which would update the prefix to its own version. */
    char *directory = g_path_get_dirname(wine);
    const char *old = g_environ_getenv(env, "PATH");
    char *joined = old && *old ? g_strconcat(directory, ":", old, NULL) : g_strdup(directory);
    env = g_environ_setenv(env, "PATH", joined, TRUE);
    g_free(joined);
    g_free(directory);
    /* Wine derives its user locale and ANSI code page from the Unix locale.
     * A Japanese XP shell expects Japanese formats and code page 932 even
     * when the Linux session itself runs in another locale. */
    if (locale && *locale) {
        env = g_environ_setenv(env, "LANG", locale, TRUE);
        env = g_environ_setenv(env, "LC_ALL", locale, TRUE);
    }
    return session_variables(env);
}
