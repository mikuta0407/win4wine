/* The session's polkit agent: it has the permission prompt ask for an
 * administrator's password.
 *
 *   polkit-agent [--dpi N] [--assets DIR] [--lock-request PATH] [--hidden]
 *   polkit-agent --process PID --prompt COMMAND    only for tests
 *
 * --dpi, --assets and --lock-request (what Win+L in the prompt writes) go to the
 * prompt. With --hidden it starts as after "hide".
 *
 * It registers with polkitd at /org/win4wine/PolicyKit1/AuthenticationAgent as
 * the agent of this login session (XDG_SESSION_ID, or the one logind names for
 * this process), or of the process PID, and again each time polkitd appears on
 * the bus. Another agent being registered ends it with exit status 2.
 *
 * It decides nothing. polkit takes an approval only from its own setuid helper
 * (polkit-agent-helper-1), which the prompt starts and which checks the
 * password with PAM. The agent only says that the prompt has ended.
 *
 * polkitd calls it (org.freedesktop.PolicyKit1.AuthenticationAgent), and nobody
 * else may:
 *
 *   BeginAuthentication(action, message, icon, details, cookie, identities)
 *       answered when the prompt has ended. One prompt shows at a time; further
 *       requests wait in the order they came, for 120 s at most.
 *   CancelAuthentication(cookie)
 *       ends that prompt, or takes the request out of the queue.
 *
 * The prompt (greeter/xp-permission.py) gets one line of JSON on stdin, which
 * stays open while it runs: "cookie", "message", "action" (the action's
 * description, or its ID), "program" (the name of the process that asks, or
 * empty) and "users", the administrators as {"uid", "name", "fullname"}, the
 * session's user first. It answers with one line on stdout: "ok", "failed" (both
 * end the request, and polkit knows from its helper whether it is approved) or
 * "cancel". Anything else fails the request. SIGTERM ends it.
 *
 * Lines on stdin, from the supervisor (session/screen.py):
 *   hide    end the prompt and cancel all requests, those to come too; then
 *           print "hidden", once the prompt's process has ended
 *   show    take requests again
 * The end of stdin ends the prompt and the agent.
 *
 * The log (stderr) names the action, the program and the outcome, never the
 * cookie or polkit's message.
 *
 * For tests also --wait and --kill-after (seconds) and --proc (another /proc).
 *
 * bridge-wm/build.sh builds it into .local/bridge/polkit-agent.
 */
#include <gio/gio.h>
#include <glib-unix.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PATH "/org/win4wine/PolicyKit1/AuthenticationAgent"
#define INTERFACE "org.freedesktop.PolicyKit1.AuthenticationAgent"
#define AUTHORITY "org.freedesktop.PolicyKit1"
#define AUTHORITY_PATH "/org/freedesktop/PolicyKit1/Authority"
#define AUTHORITY_INTERFACE AUTHORITY ".Authority"
#define LOGIN "org.freedesktop.login1"
#define LOGIN_PATH "/org/freedesktop/login1"
#define CANCELLED "org.freedesktop.PolicyKit1.Error.Cancelled"
#define FAILED "org.freedesktop.PolicyKit1.Error.Failed"
#define DENIED "org.freedesktop.DBus.Error.AccessDenied"

/* polkit's texts may come from any program: how much of them the prompt gets
 * (it draws less), so that its one line always fits into the pipe. */
#define LONGEST_MESSAGE 2000
#define LONGEST_TEXT 200
#define MOST_USERS 32
#define LONGEST_OUTPUT 64 /* longer than any answer */

static const char XML[] =
    "<node><interface name='" INTERFACE "'>"
    "<method name='BeginAuthentication'>"
    "<arg type='s' direction='in'/><arg type='s' direction='in'/><arg type='s' direction='in'/>"
    "<arg type='a{ss}' direction='in'/><arg type='s' direction='in'/><arg type='a(sa{sv})' direction='in'/>"
    "</method>"
    "<method name='CancelAuthentication'><arg type='s' direction='in'/></method>"
    "</interface></node>";

typedef struct {
    GDBusMethodInvocation *invocation;
    char *action, *message, *cookie, *program, *users; /* users: a JSON array */
    guint timer;           /* while it waits */
    GPid pid;              /* its prompt's */
    int input, output;     /* the prompt's stdin and stdout */
    GString *said;         /* what the prompt wrote */
    guint reader, killer, watch;
    gboolean exited;
    char *ended_by;        /* why the agent ends its prompt */
} Request;

static GMainLoop *loop;
static GDBusConnection *bus;
static char **prompt;
static double wait_seconds = 120, kill_after = 1;
static const char *proc = "/proc";
static char *polkitd;          /* its unique name on the bus */
static GQueue queue = G_QUEUE_INIT;
static Request *current;
static gboolean hidden, closing;
static int hides;              /* "hidden" lines owed */
static int status;
static GVariant *subject;      /* (sa{sv}) */
static char *locale;
static GHashTable *descriptions;
static GString *commands;

static void advance(void);

static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list args;
    char *text;

    va_start(args, format);
    text = g_strdup_vprintf(format, args);
    va_end(args);
    fprintf(stderr, "polkit-agent: %s\n", text);
    g_free(text);
}

static void say(const char *word)
{
    printf("%s\n", word);
    fflush(stdout); /* when the supervisor is gone, the end of stdin ends the agent */
}

/* The first LIMIT characters of TEXT (valid UTF-8). */
static char *cut(const char *text, long limit)
{
    return g_utf8_strlen(text, -1) > limit ? g_utf8_substring(text, 0, limit) : g_strdup(text);
}

/* TEXT for one line of the log: printable characters only, as Python's isprintable() takes them. */
static char *plain(const char *text)
{
    char *valid = g_utf8_make_valid(text, -1), *short_one = cut(valid, LONGEST_TEXT);
    GString *out = g_string_new(NULL);

    for (const char *p = short_one; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        GUnicodeType type = g_unichar_type(c);
        gboolean printable = c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT ||
                                           type == G_UNICODE_UNASSIGNED || type == G_UNICODE_PRIVATE_USE ||
                                           type == G_UNICODE_SURROGATE || type == G_UNICODE_LINE_SEPARATOR ||
                                           type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                                           type == G_UNICODE_SPACE_SEPARATOR);
        if (printable)
            g_string_append_unichar(out, c);
        else
            g_string_append_c(out, '?');
    }
    g_free(short_one);
    g_free(valid);
    return g_string_free(out, FALSE);
}

static void json_string(GString *out, const char *text)
{
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\')
            g_string_append_printf(out, "\\%c", *p);
        else if (*p < 0x20 || *p == 0x7f)
            g_string_append_printf(out, "\\u%04x", *p);
        else
            g_string_append_c(out, *p);
    }
    g_string_append_c(out, '"');
}

typedef struct {
    guint32 uid;
    char *name, *fullname;
} User;

/* The users among polkit's identities, in its order, with the uid OWN first, as a JSON array. */
static char *administrators(GVariant *identities, guint32 own, gboolean *any)
{
    GArray *found = g_array_new(FALSE, FALSE, sizeof(User));
    GVariantIter iter;
    const char *kind;
    GVariant *values;
    GString *out = g_string_new("[");
    int written = 0;

    g_variant_iter_init(&iter, identities);
    while (g_variant_iter_loop(&iter, "(&s@a{sv})", &kind, &values)) {
        GVariant *value;
        struct passwd *entry;
        gboolean seen = FALSE;
        gint64 uid;

        if (strcmp(kind, "unix-user") || !(value = g_variant_lookup_value(values, "uid", NULL)))
            continue;
        if (g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32))
            uid = g_variant_get_uint32(value);
        else if (g_variant_is_of_type(value, G_VARIANT_TYPE_INT32))
            uid = g_variant_get_int32(value);
        else
            uid = -1;
        g_variant_unref(value);
        if (uid < 0 || !(entry = getpwuid((uid_t)uid)))
            continue;
        for (guint i = 0; i < found->len; i++)
            seen |= g_array_index(found, User, i).uid == entry->pw_uid;
        if (!seen) {
            char **gecos = g_strsplit(entry->pw_gecos ? entry->pw_gecos : "", ",", 2);
            char *valid = g_utf8_make_valid(gecos[0] ? gecos[0] : "", -1);
            User user = {entry->pw_uid, g_utf8_make_valid(entry->pw_name, -1), cut(valid, LONGEST_TEXT)};
            g_free(valid);
            g_strfreev(gecos);
            g_array_append_val(found, user);
        }
    }
    /* The session's user first, the others in polkit's order. */
    for (int pass = 0; pass < 2; pass++) {
        for (guint i = 0; i < found->len; i++) {
            User *user = &g_array_index(found, User, i);
            if ((user->uid == own) != (pass == 0) || written >= MOST_USERS)
                continue;
            g_string_append_printf(out, "%s{\"uid\": %u, \"name\": ", written++ ? ", " : "", user->uid);
            json_string(out, user->name);
            g_string_append(out, ", \"fullname\": ");
            json_string(out, user->fullname);
            g_string_append_c(out, '}');
        }
    }
    for (guint i = 0; i < found->len; i++) {
        g_free(g_array_index(found, User, i).name);
        g_free(g_array_index(found, User, i).fullname);
    }
    g_array_unref(found);
    *any = written > 0;
    g_string_append_c(out, ']');
    return g_string_free(out, FALSE);
}

/* The name of the process that asks (for pkexec, the one that ran it). */
static char *program_name(GVariant *details)
{
    static const char *const keys[] = {"polkit.subject-pid", "polkit.caller-pid"};

    for (int k = 0; k < 2; k++) {
        const char *pid = NULL;
        char *path, *text = NULL, *valid, *name;
        gboolean digits;

        if (!g_variant_lookup(details, keys[k], "&s", &pid) || !*pid)
            continue;
        digits = TRUE;
        for (const char *p = pid; *p; p++)
            digits &= *p >= '0' && *p <= '9';
        if (!digits)
            continue;
        path = g_build_filename(proc, pid, "comm", NULL);
        if (g_file_get_contents(path, &text, NULL, NULL)) {
            g_free(path);
            valid = g_utf8_make_valid(text, -1);
            g_free(text);
            if (g_str_has_suffix(valid, "\n"))
                valid[strlen(valid) - 1] = 0;
            name = cut(valid, LONGEST_TEXT);
            g_free(valid);
            return name;
        }
        g_free(path);
    }
    return g_strdup("");
}

static void free_request(Request *request)
{
    g_free(request->action);
    g_free(request->message);
    g_free(request->cookie);
    g_free(request->program);
    g_free(request->users);
    g_free(request->ended_by);
    if (request->said)
        g_string_free(request->said, TRUE);
    g_free(request);
}

static void answer(Request *request, const char *error, const char *outcome)
{
    char *action = plain(request->action), *program = plain(request->program);

    log_line("%s (%s): %s", action, program, outcome);
    g_free(program);
    g_free(action);
    if (error)
        g_dbus_method_invocation_return_dbus_error(request->invocation, error, outcome);
    else
        g_dbus_method_invocation_return_value(request->invocation, NULL);
    request->invocation = NULL;
}

/* A request that waits, cancelled. */
static void drop(Request *request, const char *why)
{
    g_queue_remove(&queue, request);
    if (request->timer)
        g_source_remove(request->timer);
    request->timer = 0;
    answer(request, CANCELLED, why);
    free_request(request);
}

static gboolean on_waited(gpointer data)
{
    Request *request = data;
    char *why = g_strdup_printf("cancelled: waited %g s for its turn", wait_seconds);

    request->timer = 0;
    drop(request, why);
    g_free(why);
    return G_SOURCE_REMOVE;
}

static gboolean on_stubborn(gpointer data)
{
    Request *request = data;

    request->killer = 0;
    if (!request->exited) {
        log_line("the prompt does not end: killed");
        kill(request->pid, SIGKILL);
    }
    return G_SOURCE_REMOVE;
}

static void end_prompt(const char *why)
{
    Request *request = current;

    if (request->ended_by)
        return;
    request->ended_by = g_strdup(why);
    kill(request->pid, SIGTERM);
    request->killer = g_timeout_add((guint)(kill_after * 1000), on_stubborn, request);
}

/* Cancel everything, when WHY says that nobody may be asked now. */
static void forget(const char *why)
{
    while (!g_queue_is_empty(&queue))
        drop(g_queue_peek_head(&queue), why);
    if (current)
        end_prompt(why);
}

/* Take what the prompt wrote; FALSE at the end of its stdout. */
static gboolean read_output(Request *request)
{
    char chunk[4096];

    for (;;) {
        ssize_t got = read(request->output, chunk, sizeof chunk);
        if (got < 0)
            return TRUE; /* nothing more now */
        if (got == 0)
            return FALSE;
        if (request->said->len < LONGEST_OUTPUT)
            g_string_append_len(request->said, chunk, MIN((gsize)got, LONGEST_OUTPUT - request->said->len));
    }
}

static gboolean on_output(int fd, GIOCondition condition, gpointer data)
{
    Request *request = data;

    if (read_output(request))
        return G_SOURCE_CONTINUE;
    request->reader = 0;
    return G_SOURCE_REMOVE;
}

static void quit(void)
{
    g_main_loop_quit(loop);
}

static void on_exit_prompt(GPid pid, gint wait_status, gpointer data)
{
    Request *request = data;
    GString *said = request->said;
    char *outcome;

    request->exited = TRUE;
    request->watch = 0;
    g_spawn_close_pid(pid);
    read_output(request);
    if (request->reader)
        g_source_remove(request->reader);
    if (request->killer)
        g_source_remove(request->killer);
    request->reader = request->killer = 0;
    close(request->input);
    close(request->output);
    current = NULL;
    if (said->len && said->str[said->len - 1] == '\n')
        g_string_truncate(said, said->len - 1);
    if (request->ended_by) {
        answer(request, CANCELLED, request->ended_by);
    } else if (!strcmp(said->str, "ok") || !strcmp(said->str, "failed")) {
        /* polkit has heard from its helper, or not. */
        outcome = g_strdup_printf("the prompt says %s", said->str);
        answer(request, NULL, outcome);
        g_free(outcome);
    } else if (!strcmp(said->str, "cancel")) {
        answer(request, CANCELLED, "cancelled in the prompt");
    } else {
        outcome = g_strdup_printf("failed: the prompt ended with status %d and no answer",
                                  WIFEXITED(wait_status) ? WEXITSTATUS(wait_status)
                                                         : -(WIFSIGNALED(wait_status) ? WTERMSIG(wait_status) : 0));
        answer(request, FAILED, outcome);
        g_free(outcome);
    }
    free_request(request);
    while (hides) {
        hides--;
        say("hidden");
    }
    if (closing)
        quit();
    else
        advance();
}

static gboolean fetch_descriptions(gpointer data)
{
    GError *error = NULL;
    GVariant *result = g_dbus_connection_call_sync(
        bus, AUTHORITY, AUTHORITY_PATH, AUTHORITY_INTERFACE, "EnumerateActions", g_variant_new("(s)", locale),
        G_VARIANT_TYPE("(a(ssssssuuua{ss}))"), G_DBUS_CALL_FLAGS_NONE, 10000, NULL, &error);
    GVariantIter *iter;
    const char *id, *description;

    if (!result) { /* asked again when a prompt needs one */
        log_line("no descriptions of the actions: %s", error->message);
        g_error_free(error);
        return G_SOURCE_REMOVE;
    }
    g_hash_table_remove_all(descriptions);
    g_variant_get(result, "(a(ssssssuuua{ss}))", &iter);
    while (g_variant_iter_loop(iter, "(&s&sssssuuua{ss})", &id, &description, NULL, NULL, NULL, NULL, NULL,
                               NULL, NULL, NULL))
        g_hash_table_replace(descriptions, g_strdup(id), g_strdup(description));
    g_variant_iter_free(iter);
    g_variant_unref(result);
    return G_SOURCE_REMOVE;
}

/* The description of ACTION. */
static const char *describe(const char *action)
{
    const char *found;

    if (!g_hash_table_contains(descriptions, action)) /* not fetched, or installed since */
        fetch_descriptions(NULL);
    found = g_hash_table_lookup(descriptions, action);
    return found && *found ? found : action;
}

static char **environment(void)
{
    static const char *const kept[] = {"PATH", "HOME", "LANG", "DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR"};
    char **all = g_get_environ();
    GPtrArray *out = g_ptr_array_new();

    for (char **e = all; *e; e++) {
        gboolean keep = g_str_has_prefix(*e, "LC_");
        for (gsize i = 0; i < G_N_ELEMENTS(kept); i++) {
            size_t n = strlen(kept[i]);
            keep |= !strncmp(*e, kept[i], n) && (*e)[n] == '=';
        }
        if (keep)
            g_ptr_array_add(out, g_strdup(*e));
    }
    g_ptr_array_add(out, NULL);
    g_strfreev(all);
    return (char **)g_ptr_array_free(out, FALSE);
}

static gboolean start(Request *request)
{
    GError *error = NULL;
    char **env = environment(), *action, *message;
    GString *line = g_string_new("{\"cookie\": ");
    ssize_t written;

    action = cut(describe(request->action), LONGEST_TEXT);
    message = cut(request->message, LONGEST_MESSAGE);
    json_string(line, request->cookie);
    g_string_append(line, ", \"message\": ");
    json_string(line, message);
    g_string_append(line, ", \"action\": ");
    json_string(line, action);
    g_string_append(line, ", \"program\": ");
    json_string(line, request->program);
    g_string_append_printf(line, ", \"users\": %s}\n", request->users);
    g_free(message);
    g_free(action);
    /* In the agent's process group: whoever kills that ends the prompt too. */
    if (!g_spawn_async_with_pipes(NULL, prompt, env, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH, NULL,
                                  NULL, &request->pid, &request->input, &request->output, NULL, &error)) {
        g_error_free(error); /* only that it failed: the text might quote the request */
        g_strfreev(env);
        g_string_free(line, TRUE);
        return FALSE;
    }
    g_strfreev(env);
    {
        char *action_log = plain(request->action), *program_log = plain(request->program);
        log_line("%s (%s): asking", action_log, program_log);
        g_free(program_log);
        g_free(action_log);
    }
    current = request;
    request->said = g_string_new(NULL);
    g_unix_set_fd_nonblocking(request->input, TRUE, NULL);
    g_unix_set_fd_nonblocking(request->output, TRUE, NULL);
    fcntl(request->input, F_SETFD, FD_CLOEXEC);
    fcntl(request->output, F_SETFD, FD_CLOEXEC);
    request->reader = g_unix_fd_add(request->output, G_IO_IN | G_IO_HUP, on_output, request);
    request->watch = g_child_watch_add(request->pid, on_exit_prompt, request);
    /* It fits into an empty pipe (LONGEST_MESSAGE), unless the cookie is huge. */
    written = write(request->input, line->str, line->len);
    if (written < 0 ? errno == EAGAIN : (gsize)written != line->len)
        kill(request->pid, SIGKILL); /* otherwise it exited; its exit is handled */
    g_string_free(line, TRUE);
    return TRUE;
}

static void advance(void)
{
    while (!current && !g_queue_is_empty(&queue) && !hidden) {
        Request *request = g_queue_pop_head(&queue);
        if (request->timer)
            g_source_remove(request->timer);
        request->timer = 0;
        if (!start(request)) { /* the request is answered whatever happens */
            answer(request, FAILED, "failed: cannot start the prompt");
            free_request(request);
        }
    }
}

static void begin(GDBusMethodInvocation *invocation, GVariant *parameters)
{
    const char *action, *message, *icon, *cookie;
    GVariant *details, *identities;
    Request *request = g_new0(Request, 1);
    gboolean any;

    g_variant_get(parameters, "(&s&s&s@a{ss}&s@a(sa{sv}))", &action, &message, &icon, &details, &cookie,
                  &identities);
    request->invocation = invocation;
    request->action = g_strdup(action);
    request->message = g_strdup(message);
    request->cookie = g_strdup(cookie);
    request->program = program_name(details);
    request->users = administrators(identities, getuid(), &any);
    g_variant_unref(details);
    g_variant_unref(identities);
    if (!any) {
        answer(request, FAILED, "no user who could be asked");
        free_request(request);
    } else if (hidden) {
        answer(request, CANCELLED, "cancelled: the screen is not free");
        free_request(request);
    } else {
        request->timer = g_timeout_add((guint)(wait_seconds * 1000), on_waited, request);
        g_queue_push_tail(&queue, request);
        advance();
    }
}

static void cancel(const char *cookie)
{
    GList *matching = NULL;

    if (current && !strcmp(current->cookie, cookie))
        end_prompt("cancelled by polkit");
    for (GList *l = queue.head; l; l = l->next)
        if (!strcmp(((Request *)l->data)->cookie, cookie))
            matching = g_list_prepend(matching, l->data);
    for (GList *l = matching; l; l = l->next)
        drop(l->data, "cancelled by polkit while waiting");
    g_list_free(matching);
}

static void on_call(GDBusConnection *connection, const char *sender, const char *path, const char *interface,
                    const char *method, GVariant *parameters, GDBusMethodInvocation *invocation, gpointer data)
{
    if (!polkitd || !sender || strcmp(sender, polkitd)) {
        char *what = plain(method), *who = plain(sender ? sender : "?");
        log_line("refused %s from %s, which is not polkitd", what, who);
        g_free(who);
        g_free(what);
        g_dbus_method_invocation_return_dbus_error(invocation, DENIED, "Only polkitd may ask");
    } else if (!strcmp(method, "BeginAuthentication")) {
        begin(invocation, parameters);
    } else if (!strcmp(method, "CancelAuthentication")) {
        const char *cookie;
        g_variant_get(parameters, "(&s)", &cookie);
        g_dbus_method_invocation_return_value(invocation, NULL);
        cancel(cookie);
    } else {
        g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.UnknownMethod",
                                                   "Unknown method");
    }
}

/* End the prompt, then quit. */
static void close_agent(void)
{
    if (closing)
        return;
    closing = hidden = TRUE;
    forget("cancelled: the agent ends");
    if (!current)
        quit();
}

static void command(const char *word)
{
    if (!strcmp(word, "hide")) {
        hidden = TRUE;
        forget("cancelled: the screen is not free");
        if (current)
            hides++;
        else
            say("hidden");
    } else if (!strcmp(word, "show")) {
        if (!closing)
            hidden = FALSE;
    } else if (*word) {
        char *text = plain(word);
        log_line("unknown command %s", text);
        g_free(text);
    }
}

static gboolean on_input(int fd, GIOCondition condition, gpointer data)
{
    char chunk[256], *start, *end;
    ssize_t got = read(fd, chunk, sizeof chunk);

    if (got <= 0) {
        close_agent();
        return G_SOURCE_REMOVE;
    }
    g_string_append_len(commands, chunk, got);
    start = commands->str;
    while ((end = memchr(start, '\n', commands->str + commands->len - start))) {
        char *word = g_strstrip(g_strndup(start, end - start));
        command(word);
        g_free(word);
        start = end + 1;
    }
    g_string_erase(commands, 0, start - commands->str);
    return G_SOURCE_CONTINUE;
}

static gboolean on_signal(gpointer data)
{
    close_agent();
    return G_SOURCE_CONTINUE;
}

static void on_polkitd(GDBusConnection *connection, const char *name, const char *owner, gpointer data)
{
    GError *error = NULL;
    GVariant *result;
    const char *kind;
    GVariant *values, *id;
    char *what;

    g_free(polkitd);
    polkitd = g_strdup(owner);
    g_hash_table_remove_all(descriptions);
    result = g_dbus_connection_call_sync(bus, AUTHORITY, AUTHORITY_PATH, AUTHORITY_INTERFACE,
                                         "RegisterAuthenticationAgent",
                                         g_variant_new("(@(sa{sv})ss)", subject, locale, PATH), NULL,
                                         G_DBUS_CALL_FLAGS_NONE, 10000, NULL, &error);
    if (!result) {
        gboolean taken = strstr(error->message, "already exists") != NULL;
        if (taken)
            log_line("another agent is registered already");
        else
            log_line("cannot register: %s", error->message);
        g_error_free(error);
        status = taken ? 2 : 1;
        close_agent();
        return;
    }
    g_variant_unref(result);
    g_variant_get(subject, "(&s@a{sv})", &kind, &values);
    id = g_variant_lookup_value(values, strcmp(kind, "unix-session") ? "pid" : "session-id", NULL);
    what = id ? g_variant_print(id, FALSE) : g_strdup("?");
    if (id && g_variant_is_of_type(id, G_VARIANT_TYPE_STRING)) {
        g_free(what);
        what = g_variant_dup_string(id, NULL);
    }
    log_line("registered for the %s %s", g_str_has_prefix(kind, "unix-") ? kind + 5 : kind, what);
    g_free(what);
    if (id)
        g_variant_unref(id);
    g_variant_unref(values);
    /* Now, while nobody waits: it takes a moment on an Atom. */
    g_idle_add(fetch_descriptions, NULL);
}

static void on_polkitd_gone(GDBusConnection *connection, const char *name, gpointer data)
{
    if (polkitd) {
        log_line("polkitd is gone");
        g_clear_pointer(&polkitd, g_free);
        /* It has forgotten the requests, and no helper can answer it. */
        forget("cancelled: polkitd is gone");
    }
}

static GVariant *ask(const char *name, const char *path, const char *interface, const char *method,
                     GVariant *arguments, const char *reply, GError **error)
{
    return g_dbus_connection_call_sync(bus, name, path, interface, method, arguments, G_VARIANT_TYPE(reply),
                                       G_DBUS_CALL_FLAGS_NONE, 10000, NULL, error);
}

static GVariant *session_subject(GError **error)
{
    const char *session = g_getenv("XDG_SESSION_ID");
    char *found = NULL, *object;
    GVariant *result, *value;
    GVariantBuilder values;

    if (!session || !*session) {
        if (!(result = ask(LOGIN, LOGIN_PATH, LOGIN ".Manager", "GetSessionByPID",
                           g_variant_new("(u)", (guint32)getpid()), "(o)", error)))
            return NULL;
        g_variant_get(result, "(o)", &object);
        g_variant_unref(result);
        result = ask(LOGIN, object, "org.freedesktop.DBus.Properties", "Get",
                     g_variant_new("(ss)", LOGIN ".Session", "Id"), "(v)", error);
        g_free(object);
        if (!result)
            return NULL;
        g_variant_get(result, "(v)", &value);
        found = g_variant_dup_string(value, NULL);
        g_variant_unref(value);
        g_variant_unref(result);
        session = found;
    }
    g_variant_builder_init(&values, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&values, "{sv}", "session-id", g_variant_new_string(session));
    result = g_variant_ref_sink(g_variant_new("(sa{sv})", "unix-session", &values));
    g_free(found);
    return result;
}

static GVariant *process_subject(int pid)
{
    char *path = g_strdup_printf("/proc/%d/stat", pid), *text = NULL, *after;
    char **fields;
    guint64 started = 0;
    struct stat st;
    GVariantBuilder values;

    if (g_file_get_contents(path, &text, NULL, NULL) && (after = strrchr(text, ')'))) {
        fields = g_strsplit_set(after + 1, " ", -1);
        /* After the name: state is the first, starttime the twentieth. */
        if (g_strv_length(fields) > 20)
            started = g_ascii_strtoull(fields[20], NULL, 10);
        g_strfreev(fields);
    }
    g_free(text);
    g_free(path);
    path = g_strdup_printf("/proc/%d", pid);
    st.st_uid = getuid();
    stat(path, &st);
    g_free(path);
    g_variant_builder_init(&values, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&values, "{sv}", "pid", g_variant_new_uint32(pid));
    g_variant_builder_add(&values, "{sv}", "start-time", g_variant_new_uint64(started));
    g_variant_builder_add(&values, "{sv}", "uid", g_variant_new_int32(st.st_uid));
    return g_variant_ref_sink(g_variant_new("(sa{sv})", "unix-process", &values));
}

int main(int argc, char **argv)
{
    int dpi = 96, process = 0;
    gboolean start_hidden = FALSE;
    char *assets = NULL, *lock_request = NULL, *prompt_text = NULL, *proc_dir = NULL;
    GOptionEntry options[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the XP shell's LogPixels, for the prompt", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets, "extract/extract.py's output, for the prompt", "DIR"},
        {"lock-request", 0, 0, G_OPTION_ARG_FILENAME, &lock_request,
         "the file that asks the session to lock, for the prompt's Win+L", "PATH"},
        {"hidden", 0, 0, G_OPTION_ARG_NONE, &start_hidden, "the screen is not free: cancel all until \"show\"",
         NULL},
        {"process", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT, &process, NULL, NULL},
        {"prompt", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &prompt_text, NULL, NULL},
        {"wait", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_DOUBLE, &wait_seconds, NULL, NULL},
        {"kill-after", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_DOUBLE, &kill_after, NULL, NULL},
        {"proc", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &proc_dir, NULL, NULL},
        {NULL}};
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;
    GDBusNodeInfo *node;
    GDBusInterfaceVTable vtable = {on_call, NULL, NULL, {0}};
    const char *names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    g_option_context_add_main_entries(context, options, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        fprintf(stderr, "polkit-agent: %s\n", error->message);
        return 1;
    }
    if (proc_dir)
        proc = proc_dir;
    if (prompt_text) {
        if (!g_shell_parse_argv(prompt_text, NULL, &prompt, &error)) {
            fprintf(stderr, "polkit-agent: --prompt: %s\n", error->message);
            return 1;
        }
    } else {
        /* greeter/xp-permission.py, from .local/bridge where this program is. */
        char *self = g_file_read_link("/proc/self/exe", NULL), *bridge, *root;
        GPtrArray *command = g_ptr_array_new();
        if (!self) {
            fprintf(stderr, "polkit-agent: cannot find itself\n");
            return 1;
        }
        bridge = g_path_get_dirname(self);
        root = g_build_filename(bridge, "..", "..", NULL);
        g_ptr_array_add(command, g_strdup("python3"));
        g_ptr_array_add(command, g_build_filename(root, "greeter", "xp-permission.py", NULL));
        g_ptr_array_add(command, g_strdup("--dpi"));
        g_ptr_array_add(command, g_strdup_printf("%d", dpi));
        if (assets) {
            g_ptr_array_add(command, g_strdup("--assets"));
            g_ptr_array_add(command, g_strdup(assets));
        }
        if (lock_request) {
            g_ptr_array_add(command, g_strdup("--lock-request"));
            g_ptr_array_add(command, g_strdup(lock_request));
        }
        g_ptr_array_add(command, NULL);
        prompt = (char **)g_ptr_array_free(command, FALSE);
        g_free(root);
        g_free(bridge);
        g_free(self);
    }
    locale = g_strdup("en_US.UTF-8");
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++) {
        const char *value = g_getenv(names[i]);
        if (value && *value) {
            g_free(locale);
            locale = g_strdup(value);
            break;
        }
    }
    loop = g_main_loop_new(NULL, FALSE);
    descriptions = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    if (!(bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error)) ||
        !(subject = process ? process_subject(process) : session_subject(&error))) {
        /* no system bus, or logind names no session */
        log_line("cannot start: %s", error->message);
        return 1;
    }
    hidden = start_hidden; /* before polkitd can ask */
    node = g_dbus_node_info_new_for_xml(XML, NULL);
    if (!g_dbus_connection_register_object(bus, PATH, node->interfaces[0], &vtable, NULL, NULL, &error)) {
        log_line("cannot start: %s", error->message);
        return 1;
    }
    g_bus_watch_name_on_connection(bus, AUTHORITY, G_BUS_NAME_WATCHER_FLAGS_AUTO_START, on_polkitd,
                                   on_polkitd_gone, NULL, NULL);
    commands = g_string_new(NULL);
    g_unix_fd_add(STDIN_FILENO, G_IO_IN | G_IO_HUP, on_input, NULL);
    g_unix_signal_add(SIGTERM, on_signal, NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);
    g_unix_signal_add(SIGHUP, on_signal, NULL);
    g_main_loop_run(loop);
    return status;
}
