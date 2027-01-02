/* LightDM for the logon screens (ldm.h).
 *
 * LightDM and PAM log the user in; a greeter only draws the screen and passes
 * the password on. liblightdm-gobject-1 is loaded at run time and called by
 * its documented functions.
 *
 * For tests: with WIN4WINE_GREETER_FAKE=FILE no library is loaded. FILE is a
 * JSON object: "users" [{"name", "display", "image", "session", "password"}],
 * "sessions" [...], "default" (the default session), "select" (the user's name
 * that LightDM hints at), "can_suspend", "can_hibernate", and "log",
 * a file that gets a line for each session started and each power action; a
 * started session ends the program as LightDM would. */
#define _GNU_SOURCE
#include "ldm.h"

#include <dlfcn.h>
#include <glib-object.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const LdmCallbacks *callbacks;
static void *callback_data;
static LdmUser *users;
static int user_count;

/* ---- the stand-in ------------------------------------------------------------------------- */

static gboolean fake;
static char **fake_passwords, **fake_sessions, *fake_default, *fake_log, *fake_user;
static gboolean fake_menu, fake_can_suspend, fake_can_hibernate, fake_authenticating, fake_authenticated;
static char *fake_select, *fake_state;
/* The user being authenticated, for ldm_last_user. */
static char *auth_user;
static gboolean no_users_allowed;

/* A string member of a small JSON object text, or NULL (flat objects only). */
static char *member(const char *object, const char *key)
{
    char *pattern = g_strdup_printf("\"%s\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"", key), *value = NULL;
    GRegex *regex = g_regex_new(pattern, 0, 0, NULL);
    GMatchInfo *match;
    if (g_regex_match(regex, object, 0, &match)) {
        char *raw = g_match_info_fetch(match, 1);
        value = g_strcompress(raw);
        g_free(raw);
    }
    g_match_info_free(match);
    g_regex_unref(regex);
    g_free(pattern);
    return value;
}

static void fake_note(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void fake_note(const char *format, ...)
{
    va_list arguments;
    FILE *log = fake_log ? fopen(fake_log, "a") : NULL;
    if (!log)
        return;
    va_start(arguments, format);
    vfprintf(log, format, arguments);
    va_end(arguments);
    fputc('\n', log);
    fclose(log);
}

static gboolean fake_open(const char *file, char **problem)
{
    char *text = NULL;
    if (!g_file_get_contents(file, &text, NULL, NULL)) {
        *problem = g_strdup_printf("cannot read %s", file);
        return FALSE;
    }
    /* The users: each {...} inside "users": [...]. */
    GRegex *list = g_regex_new("\"users\"\\s*:\\s*\\[(.*?)\\]", G_REGEX_DOTALL, 0, NULL);
    GRegex *each = g_regex_new("\\{[^{}]*\\}", 0, 0, NULL);
    GMatchInfo *match, *item;
    GPtrArray *passwords = g_ptr_array_new();
    GArray *found = g_array_new(FALSE, TRUE, sizeof(LdmUser));
    if (g_regex_match(list, text, 0, &match)) {
        char *inner = g_match_info_fetch(match, 1);
        for (g_regex_match(each, inner, 0, &item); g_match_info_matches(item); g_match_info_next(item, NULL)) {
            char *object = g_match_info_fetch(item, 0), *password = member(object, "password");
            LdmUser user = {member(object, "name"), member(object, "display"), member(object, "image"),
                            member(object, "session")};
            if (user.name) {
                g_array_append_val(found, user);
                g_ptr_array_add(passwords, password ? password : g_strdup(""));
            }
            g_free(object);
        }
        g_match_info_free(item);
        g_free(inner);
    }
    g_match_info_free(match);
    g_regex_unref(each);
    g_regex_unref(list);
    user_count = found->len;
    users = (LdmUser *)g_array_free(found, FALSE);
    g_ptr_array_add(passwords, NULL);
    fake_passwords = (char **)g_ptr_array_free(passwords, FALSE);
    GRegex *sessions = g_regex_new("\"sessions\"\\s*:\\s*\\[(.*?)\\]", G_REGEX_DOTALL, 0, NULL);
    GPtrArray *names = g_ptr_array_new();
    if (g_regex_match(sessions, text, 0, &match)) {
        char *inner = g_match_info_fetch(match, 1), **parts = g_strsplit_set(inner, "\", \n", -1);
        for (char **part = parts; *part; part++)
            if (**part)
                g_ptr_array_add(names, g_strdup(*part));
        g_strfreev(parts);
        g_free(inner);
    }
    g_match_info_free(match);
    g_regex_unref(sessions);
    g_ptr_array_add(names, NULL);
    fake_sessions = (char **)g_ptr_array_free(names, FALSE);
    fake_default = member(text, "default");
    fake_log = member(text, "log");
    fake_select = member(text, "select");
    fake_state = member(text, "state");
    fake_menu = g_regex_match_simple("\"menu\"\\s*:\\s*true", text, 0, 0);
    fake_can_suspend = g_regex_match_simple("\"can_suspend\"\\s*:\\s*true", text, 0, 0);
    fake_can_hibernate = g_regex_match_simple("\"can_hibernate\"\\s*:\\s*true", text, 0, 0);
    g_free(text);
    fake = TRUE;
    return TRUE;
}

static gboolean fake_complete(gpointer unused)
{
    (void)unused;
    if (callbacks->complete)
        callbacks->complete(callback_data);
    return G_SOURCE_REMOVE;
}

/* A user whose password is empty is not asked for it. */
static gboolean fake_prompt(gpointer unused)
{
    if (!fake_authenticating)
        return G_SOURCE_REMOVE;
    for (int i = 0; i < user_count; i++)
        if (!g_strcmp0(users[i].name, fake_user) && !*fake_passwords[i]) {
            fake_authenticating = FALSE;
            fake_authenticated = TRUE;
            return fake_complete(unused);
        }
    if (callbacks->prompt)
        callbacks->prompt("Password: ", TRUE, callback_data);
    return G_SOURCE_REMOVE;
}

/* ---- the library ---------------------------------------------------------------------------- */

static void *greeter;
static struct {
    void *(*greeter_new)(void);
    gboolean (*connect_to_daemon_sync)(void *, GError **);
    gboolean (*authenticate)(void *, const char *, GError **);
    gboolean (*get_in_authentication)(void *);
    gboolean (*cancel_authentication)(void *, GError **);
    gboolean (*respond)(void *, const char *, GError **);
    gboolean (*get_is_authenticated)(void *);
    gboolean (*start_session_sync)(void *, const char *, GError **);
    const char *(*get_default_session_hint)(void *);
    const char *(*get_select_user_hint)(void *);
    void *(*user_list_get_instance)(void);
    GList *(*user_list_get_users)(void *);
    const char *(*user_get_name)(void *);
    const char *(*user_get_display_name)(void *);
    const char *(*user_get_image)(void *);
    const char *(*user_get_session)(void *);
    GList *(*get_sessions)(void);
    const char *(*session_get_key)(void *);
    const char *(*session_get_name)(void *);
    gboolean (*get_can_suspend)(void);
    gboolean (*suspend)(GError **);
    gboolean (*get_can_hibernate)(void);
    gboolean (*hibernate)(GError **);
    gboolean (*shutdown)(GError **);
    gboolean (*restart)(GError **);
} l;

static void on_prompt(void *g, const char *text, int type, gpointer data)
{
    (void)g;
    (void)data;
    if (callbacks->prompt)
        callbacks->prompt(text, type == 1 /* LIGHTDM_PROMPT_TYPE_SECRET */, callback_data);
}

static void on_message(void *g, const char *text, int type, gpointer data)
{
    (void)g;
    (void)type;
    (void)data;
    if (callbacks->message)
        callbacks->message(text, callback_data);
}

static void on_complete(void *g, gpointer data)
{
    (void)g;
    (void)data;
    if (callbacks->complete)
        callbacks->complete(callback_data);
}

gboolean ldm_open(const LdmCallbacks *given, void *data, char **problem)
{
    const char *file = g_getenv("WIN4WINE_GREETER_FAKE");
    callbacks = given;
    callback_data = data;
    *problem = NULL;
    if (file && *file)
        return fake_open(file, problem);

    void *library = dlopen("liblightdm-gobject-1.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!library) {
        *problem = g_strdup("LightDM's library (liblightdm-gobject-1) is missing");
        return FALSE;
    }
    struct {
        void *where;
        const char *name;
    } functions[] = {
        {&l.greeter_new, "lightdm_greeter_new"},
        {&l.connect_to_daemon_sync, "lightdm_greeter_connect_to_daemon_sync"},
        {&l.authenticate, "lightdm_greeter_authenticate"},
        {&l.get_in_authentication, "lightdm_greeter_get_in_authentication"},
        {&l.cancel_authentication, "lightdm_greeter_cancel_authentication"},
        {&l.respond, "lightdm_greeter_respond"},
        {&l.get_is_authenticated, "lightdm_greeter_get_is_authenticated"},
        {&l.start_session_sync, "lightdm_greeter_start_session_sync"},
        {&l.get_default_session_hint, "lightdm_greeter_get_default_session_hint"},
        {&l.get_select_user_hint, "lightdm_greeter_get_select_user_hint"},
        {&l.user_list_get_instance, "lightdm_user_list_get_instance"},
        {&l.user_list_get_users, "lightdm_user_list_get_users"},
        {&l.user_get_name, "lightdm_user_get_name"},
        {&l.user_get_display_name, "lightdm_user_get_display_name"},
        {&l.user_get_image, "lightdm_user_get_image"},
        {&l.user_get_session, "lightdm_user_get_session"},
        {&l.get_sessions, "lightdm_get_sessions"},
        {&l.session_get_key, "lightdm_session_get_key"},
        {&l.session_get_name, "lightdm_session_get_name"},
        {&l.get_can_suspend, "lightdm_get_can_suspend"},
        {&l.suspend, "lightdm_suspend"},
        {&l.get_can_hibernate, "lightdm_get_can_hibernate"},
        {&l.hibernate, "lightdm_hibernate"},
        {&l.shutdown, "lightdm_shutdown"},
        {&l.restart, "lightdm_restart"},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(functions); i++) {
        void *function = dlsym(library, functions[i].name);
        if (!function) {
            *problem = g_strdup_printf("LightDM's library has no %s", functions[i].name);
            return FALSE;
        }
        memcpy(functions[i].where, &function, sizeof(function));
    }
    greeter = l.greeter_new();
    GArray *found = g_array_new(FALSE, TRUE, sizeof(LdmUser));
    for (GList *item = l.user_list_get_users(l.user_list_get_instance()); item; item = item->next) {
        const char *name = l.user_get_name(item->data), *display = l.user_get_display_name(item->data);
        const char *image = l.user_get_image(item->data), *session = l.user_get_session(item->data);
        LdmUser user = {g_strdup(name), g_strdup(display && *display ? display : name),
                        image && *image ? g_strdup(image) : NULL, session && *session ? g_strdup(session) : NULL};
        if (name)
            g_array_append_val(found, user);
    }
    user_count = found->len;
    users = (LdmUser *)g_array_free(found, FALSE);
    if (!user_count && !no_users_allowed) {
        *problem = g_strdup("LightDM lists no users");
        return FALSE;
    }
    g_signal_connect(greeter, "show-prompt", G_CALLBACK(on_prompt), NULL);
    g_signal_connect(greeter, "show-message", G_CALLBACK(on_message), NULL);
    g_signal_connect(greeter, "authentication-complete", G_CALLBACK(on_complete), NULL);
    GError *error = NULL;
    if (!l.connect_to_daemon_sync(greeter, &error)) {
        *problem = g_strdup(error ? error->message : "cannot connect to LightDM");
        g_clear_error(&error);
        return FALSE;
    }
    return TRUE;
}

const LdmUser *ldm_users(int *count)
{
    *count = user_count;
    return users;
}

void ldm_authenticate(const char *user)
{
    g_free(auth_user);
    auth_user = g_strdup(user);
    if (fake) {
        g_free(fake_user);
        fake_user = g_strdup(user);
        fake_authenticating = TRUE;
        fake_authenticated = FALSE;
        g_idle_add(fake_prompt, NULL);
        return;
    }
    l.authenticate(greeter, user, NULL);
}

gboolean ldm_in_authentication(void)
{
    return fake ? fake_authenticating : l.get_in_authentication(greeter);
}

void ldm_cancel(void)
{
    if (fake)
        fake_authenticating = FALSE;
    else
        l.cancel_authentication(greeter, NULL);
}

void ldm_respond(const char *text)
{
    if (fake) {
        fake_authenticated = FALSE;
        for (int i = 0; i < user_count; i++)
            if (!g_strcmp0(users[i].name, fake_user))
                fake_authenticated = !strcmp(fake_passwords[i], text);
        fake_authenticating = FALSE;
        g_idle_add(fake_complete, NULL);
        return;
    }
    l.respond(greeter, text, NULL);
}

gboolean ldm_is_authenticated(void)
{
    return fake ? fake_authenticated : l.get_is_authenticated(greeter);
}

char *ldm_login_session(const char *saved, char **installed, const char *default_session)
{
    /* The shell a session runs: its name without the display server
     * ("windows7-shell-wayland" -> "windows7-shell").
     *
     * The screens' menu (sessions.h) chooses a session for one logon, so a saved
     * session does not decide which shell comes next. Not kept is one that is no longer installed (LightDM
     * would refuse to start it), one of another shell (with XP and Windows 7
     * both installed, the Windows 7 logon screen would otherwise log a user who
     * last used XP in to XP, with no way to get to Windows 7: the logon screen
     * chooses the shell, the saved session only X11 or Wayland), and LightDM's
     * "lightdm-xsession" (the system's default X session, which LightDM records
     * for a user who logged in through its usual greeter before this one was
     * installed: on a system without a desktop that is a lone terminal, and the
     * user could never get to the shell). */
    gboolean keep = saved && *saved && installed && g_strv_contains((const char *const *)installed, saved) &&
                    strcmp(saved, "lightdm-xsession") && strcmp(saved, "default");
    if (keep && default_session && *default_session) {
        char *a = g_str_has_suffix(saved, "-wayland") ? g_strndup(saved, strlen(saved) - 8) : g_strdup(saved);
        char *b = g_str_has_suffix(default_session, "-wayland")
                      ? g_strndup(default_session, strlen(default_session) - 8) : g_strdup(default_session);
        keep = !strcmp(a, b);
        g_free(a);
        g_free(b);
    }
    return keep ? g_strdup(saved) : default_session && *default_session ? g_strdup(default_session) : NULL;
}

/* The session that the settings tool chose for the next login
 * (session/setup-root.c login-screen), if it is an INSTALLED one: LightDM knows
 * its own user-session only from when it started. */
static char *chosen_session(char **installed)
{
    char *text = NULL;
    if (!g_file_get_contents("/etc/win4wine/login-session", &text, NULL, NULL))
        return NULL;
    g_strstrip(text);
    if (g_strv_contains((const char *const *)installed, text))
        return text;
    g_free(text);
    return NULL;
}

char *ldm_session_for(const char *saved)
{
    if (fake)
        return ldm_login_session(saved, fake_sessions, fake_default);
    GPtrArray *installed = g_ptr_array_new_with_free_func(g_free);
    for (GList *item = l.get_sessions(); item; item = item->next)
        g_ptr_array_add(installed, g_strdup(l.session_get_key(item->data)));
    g_ptr_array_add(installed, NULL);
    char *chosen = chosen_session((char **)installed->pdata);
    char *session = ldm_login_session(saved, (char **)installed->pdata,
                                      chosen ? chosen : l.get_default_session_hint(greeter));
    g_free(chosen);
    g_ptr_array_free(installed, TRUE);
    return session;
}

char **ldm_sessions(void)
{
    GPtrArray *list = g_ptr_array_new();
    /* The stand-in: only when it is to have a menu, so that a test without it sees the screen alone. */
    for (char **key = fake && fake_menu ? fake_sessions : NULL; key && *key; key++) {
        g_ptr_array_add(list, g_strdup(*key));
        g_ptr_array_add(list, g_strdup(*key));
    }
    for (GList *item = fake ? NULL : l.get_sessions(); item; item = item->next) {
        const char *key = l.session_get_key(item->data), *name = l.session_get_name(item->data);
        if (!key || !strcmp(key, "lightdm-xsession"))
            continue;
        g_ptr_array_add(list, g_strdup(key));
        g_ptr_array_add(list, g_strdup(name && *name ? name : key));
    }
    g_ptr_array_add(list, NULL);
    return (char **)g_ptr_array_free(list, FALSE);
}

/* Where the name of the user who last logged on from this screen is kept: in
 * the greeter user's cache, as lightdm-gtk-greeter keeps its own; the stand-in
 * names its own file ("state"). NULL for none; to be freed. */
static char *last_user_file(void)
{
    if (fake)
        return fake_state ? g_strdup(fake_state) : NULL;
    return g_build_filename(g_get_user_cache_dir(), "win4wine-greeter", "last-user", NULL);
}

static void remember_user(void)
{
    char *file = last_user_file();
    if (file && auth_user && *auth_user) {
        char *folder = g_path_get_dirname(file);
        g_mkdir_with_parents(folder, 0700);
        g_file_set_contents(file, auth_user, -1, NULL);
        g_free(folder);
    }
    g_free(file);
}

gboolean ldm_start_session(const char *session, char **problem)
{
    *problem = NULL;
    remember_user();
    if (fake) {
        if (session && g_str_has_prefix(session, "refused")) {
            *problem = g_strdup("the stand-in refuses this session");
            return FALSE;
        }
        fake_note("session %s %s", fake_user ? fake_user : "", session ? session : "(default)");
        exit(0);
    }
    GError *error = NULL;
    if (l.start_session_sync(greeter, session, &error))
        return TRUE;
    *problem = g_strdup(error ? error->message : "LightDM refused");
    g_clear_error(&error);
    return FALSE;
}

const char *ldm_select_user_hint(void)
{
    const char *hint = fake ? fake_select : l.get_select_user_hint(greeter);
    return hint && *hint ? hint : NULL;
}

const char *ldm_last_user(void)
{
    static char *last;
    const char *hint = ldm_select_user_hint();
    if (hint)
        return hint;
    if (!last) {
        char *file = last_user_file();
        if (!file || !g_file_get_contents(file, &last, NULL, NULL) || !*g_strstrip(last))
            g_clear_pointer(&last, g_free);
        g_free(file);
    }
    return last;
}

void ldm_allow_no_users(void)
{
    no_users_allowed = TRUE;
}

gboolean ldm_can_suspend(void)
{
    return fake ? fake_can_suspend : l.get_can_suspend();
}

gboolean ldm_can_hibernate(void)
{
    return fake ? fake_can_hibernate : l.get_can_hibernate();
}

void ldm_hibernate(void)
{
    if (fake)
        fake_note("hibernate");
    else
        l.hibernate(NULL);
}

void ldm_suspend(void)
{
    if (fake)
        fake_note("suspend");
    else
        l.suspend(NULL);
}

void ldm_shutdown(void)
{
    if (fake)
        fake_note("shutdown");
    else
        l.shutdown(NULL);
}

void ldm_restart(void)
{
    if (fake)
        fake_note("restart");
    else
        l.restart(NULL);
}

void ldm_fallback(const char *program, const char *config, const char *reason)
{
    char *text = NULL, *name = NULL, *desktop, *found;
    char **command = NULL;

    if (g_file_get_contents(config, &text, NULL, NULL))
        name = member(text, "fallback");
    g_free(text);
    if (!name || !*name) {
        g_free(name);
        name = g_strdup("lightdm-gtk-greeter");
    }
    desktop = g_strdup_printf("/usr/share/xgreeters/%s.desktop", name);
    if (g_file_get_contents(desktop, &text, NULL, NULL)) {
        char **lines = g_strsplit(text, "\n", -1);
        for (char **line = lines; *line && !command; line++)
            if (g_str_has_prefix(*line, "Exec="))
                command = g_strsplit_set(g_strstrip(*line + 5), " \t", -1);
        g_strfreev(lines);
        g_free(text);
    }
    if (!command || !command[0]) {
        g_strfreev(command);
        command = g_new0(char *, 2);
        command[0] = g_strdup(name);
    }
    /* LightDM finds greeters in sbin too, which the greeter's PATH lacks. */
    char *path = g_strdup_printf("%s:/usr/local/sbin:/usr/sbin:/sbin", g_getenv("PATH") ? g_getenv("PATH") : "");
    g_setenv("PATH", path, TRUE);
    found = g_find_program_in_path(command[0]);
    char *joined = g_strjoinv(" ", command);
    fprintf(stderr, "%s: %s; starting %s\n", program, reason, joined);
    fflush(stderr);
    execv(found ? found : command[0], command);
    fprintf(stderr, "%s: cannot start %s\n", program, joined);
    exit(1);
}
