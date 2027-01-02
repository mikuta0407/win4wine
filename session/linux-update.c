/* The Linux side of "Linux Update" (session/linux-update-page.c): asks
 * PackageKit over D-Bus which updates there are. It installs nothing.
 *
 *   linux-update REQUEST
 *   linux-update --installed     nothing but the status: 0 if there is a PackageKit,
 *                                unless it says that it cannot list updates
 *
 * REQUEST is the page's file (session/request.h). Its lines:
 *
 *   op=list       the updates that PackageKit knows of
 *   op=check      the same, after it has read the package lists again
 *   test=FILE     read the updates from FILE instead, without PackageKit
 *   seconds=N     give PackageKit so long instead of SECONDS, for tests
 *   distribution=WORDS   ID and ID_LIKE instead of those in /etc/os-release, for tests
 *   debug=1       print the start of the answer; without it only what went wrong
 *
 * The answer after "ok" is:
 *
 *   status=ok, missing (no PackageKit) or error
 *   error=what went wrong, in PackageKit's words
 *   checked=when the package lists were last read, in seconds since 1970; 0: unknown
 *   system=the distribution's name, NAME in /etc/os-release
 *   update=important or other|NAME|VERSION|DESCRIPTION      one line for each
 *
 * FILE has one update on each line, either as above without "update=", or as
 * "pkgcli list-updates" prints it (which has neither the description nor
 * what is important):
 *
 *   important|openssl|3.5.1-40|Secure sockets
 *   ▲ rsync 3.5.3-27.x86_64 [Solus]
 *
 * Important are the updates that PackageKit marks as security or as critical.
 * On Ubuntu none are: see security_unknown.
 *
 * PackageKit may not ask for a password: the transaction is not interactive.
 * bridge-wm/build.sh builds it into .local/bridge/linux-update. */
#include <gio/gio.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "request.h"

#define PACKAGEKIT "org.freedesktop.PackageKit"
#define TRANSACTION PACKAGEKIT ".Transaction"

/* PackageKit's enumerations (pk-enum.h), which are part of its D-Bus interface. */
#define ROLE_GET_UPDATES 9
#define ROLE_REFRESH_CACHE 13
#define EXIT_SUCCESS_PK 1
#define FILTER_NONE (1 << 1)
/* In Package's "info", the kind of update is in the low 16 bits and, since
 * PackageKit 1.2.5, how severe it is in the high ones. */
#define INFO_SECURITY 8
#define INFO_BLOCKED 9
#define INFO_INSTALLING 12
#define INFO_REMOVING 13
#define INFO_OBSOLETING 15
#define INFO_DOWNGRADING 20
#define INFO_CRITICAL 26
/* Since 1.3.0, instead of the four with "ING". */
#define INFO_INSTALL 27
#define INFO_REMOVE 28
#define INFO_OBSOLETE 29
#define INFO_DOWNGRADE 30

/* For all that PackageKit is asked, together. The page waits longer (HELPER_WAIT there). */
#define SECONDS 280
/* For the time of the last check, which the page can do without. */
#define SINCE_SECONDS 5
/* For what PackageKit can do: the login waits for it. */
#define ROLES_MS 3000
#define TOO_LONG "PackageKit took too long"

typedef struct {
    bool important;
    char *name, *version, *summary;
} Update;

typedef struct {
    GPtrArray *updates;
    char *error;    /* NULL if all went well */
    bool missing;   /* no PackageKit */
    bool unmarked;  /* what PackageKit says of security is not to be used */
    gint64 checked;
} Answer;

static void update_free(gpointer data)
{
    Update *update = data;
    g_free(update->name);
    g_free(update->version);
    g_free(update->summary);
    g_free(update);
}

/* A field of the answer: one line, and "|" only in the description, the last. */
static char *field(const char *text, bool last)
{
    char *valid = g_utf8_make_valid(text, -1), *words = join_words(valid);
    g_free(valid);
    return last ? words : g_strdelimit(words, "|", '/');
}

static void add_update(Answer *answer, bool important, const char *name, const char *version, const char *summary)
{
    Update *update = g_new0(Update, 1);
    update->important = important;
    update->name = field(name, false);
    update->version = field(version, false);
    update->summary = field(summary, true);
    g_ptr_array_add(answer->updates, update);
}

static void fail(Answer *answer, const char *message)
{
    if (!answer->error)
        answer->error = join_words(message && *message ? message : "PackageKit gave no reason");
}

/* PackageKit -------------------------------------------------------------- */

typedef struct {
    Answer *answer;
    GMainLoop *loop;
    bool updates;   /* its packages are the updates */
} Run;

static gint64 deadline;     /* g_get_monotonic_time */

/* The milliseconds until the deadline. */
static int time_left(void)
{
    return (int)(MAX(deadline - g_get_monotonic_time(), 0) / 1000);
}

/* Whether GetUpdates lists a package of this KIND only because the updates bring
 * or remove it, or because it is held back (the apt backend). Everything else is
 * an update: the dnf backends say "available" of one without an advisory. */
static bool no_update(guint32 kind)
{
    switch (kind) {
    case INFO_BLOCKED:
    case INFO_INSTALLING: case INFO_REMOVING: case INFO_OBSOLETING: case INFO_DOWNGRADING:
    case INFO_INSTALL: case INFO_REMOVE: case INFO_OBSOLETE: case INFO_DOWNGRADE:
        return true;
    }
    return false;
}

static void add_package(Answer *answer, guint32 info, const char *id, const char *summary)
{
    /* NAME;VERSION;ARCHITECTURE;REPOSITORY */
    char **parts = g_strsplit(id, ";", -1);
    guint32 kind = info & 0xffff, severity = info >> 16;
    bool important = !answer->unmarked &&
                     (kind == INFO_SECURITY || kind == INFO_CRITICAL || severity == INFO_CRITICAL);
    if (!no_update(kind) && g_strv_length(parts) >= 2)
        add_update(answer, important, parts[0], parts[1], summary);
    g_strfreev(parts);
}

static void on_signal(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                      const char *name, GVariant *values, gpointer data)
{
    Run *run = data;
    const char *id, *text;
    guint32 number;

    (void)bus, (void)sender, (void)path, (void)interface;
    if (run->updates && !strcmp(name, "Package") && g_variant_is_of_type(values, G_VARIANT_TYPE("(uss)"))) {
        g_variant_get(values, "(u&s&s)", &number, &id, &text);
        add_package(run->answer, number, id, text);
    } else if (run->updates && !strcmp(name, "Packages") && g_variant_is_of_type(values, G_VARIANT_TYPE("(a(uss))"))) {
        GVariantIter *packages;
        g_variant_get(values, "(a(uss))", &packages);
        while (g_variant_iter_next(packages, "(u&s&s)", &number, &id, &text))
            add_package(run->answer, number, id, text);
        g_variant_iter_free(packages);
    } else if (!strcmp(name, "ErrorCode") && g_variant_is_of_type(values, G_VARIANT_TYPE("(us)"))) {
        g_variant_get(values, "(u&s)", &number, &text);
        fail(run->answer, text);
    } else if (!strcmp(name, "Finished") && g_variant_is_of_type(values, G_VARIANT_TYPE("(uu)"))) {
        g_variant_get(values, "(uu)", &number, NULL);
        if (number != EXIT_SUCCESS_PK)
            fail(run->answer, NULL);
        g_main_loop_quit(run->loop);
    }
}

static void on_vanished(GDBusConnection *bus, const char *name, gpointer data)
{
    Run *run = data;

    (void)bus, (void)name;
    fail(run->answer, "PackageKit stopped");
    g_main_loop_quit(run->loop);
}

static gboolean on_timeout(gpointer data)
{
    Run *run = data;

    fail(run->answer, TOO_LONG);
    g_main_loop_quit(run->loop);
    return G_SOURCE_CONTINUE;   /* transact removes it */
}

static GVariant *call(GDBusConnection *bus, const char *path, const char *interface, const char *method,
                      GVariant *values, const char *type, GError **error)
{
    /* With no time left it fails at once. */
    return g_dbus_connection_call_sync(bus, PACKAGEKIT, path, interface, method, values,
                                       type ? G_VARIANT_TYPE(type) : NULL, G_DBUS_CALL_FLAGS_NONE, MAX(time_left(), 1),
                                       NULL, error);
}

/* A call failed: what went wrong, in PackageKit's words. Takes ERROR. */
static void fail_call(Answer *answer, GError *error)
{
    g_dbus_error_strip_remote_error(error);
    fail(answer, g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT) ? TOO_LONG : error->message);
    g_error_free(error);
}

/* Whether ERROR says that nobody has PackageKit's name on the bus, nor can be started for it. */
static bool no_service(const GError *error)
{
    return g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) ||
           g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER) ||
           g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SPAWN_SERVICE_NOT_FOUND);
}

/* Whether this is Ubuntu or made from it; WORDS: ID and ID_LIKE, or NULL for the
 * system's. Its security updates are in "-updates" too, and the apt backend looks
 * only at the first place that has the version: it says "bug fix" of most of
 * them, and "security" of those that are in "-security" alone. */
static bool security_unknown(const char *words)
{
    char *id = g_get_os_info(G_OS_INFO_KEY_ID), *like = g_get_os_info("ID_LIKE");
    char *all = words ? g_strdup(words) : g_strdup_printf("%s %s", id ? id : "", like ? like : "");
    char **parts = g_strsplit(all, " ", -1);
    bool ubuntu = g_strv_contains((const char *const *)parts, "ubuntu");
    g_strfreev(parts);
    g_free(all);
    g_free(like);
    g_free(id);
    return ubuntu;
}

/* Run METHOD in a transaction of its own until it has finished. */
static void transact(GDBusConnection *bus, Answer *answer, const char *method, GVariant *values)
{
    GError *error = NULL;
    GVariant *reply, *made = call(bus, "/org/freedesktop/PackageKit", PACKAGEKIT, "CreateTransaction", NULL, "(o)",
                                  &error);
    g_variant_ref_sink(values);
    if (!made) {
        answer->missing = no_service(error);
        fail_call(answer, error);
        g_variant_unref(values);
        return;
    }
    const char *path;
    g_variant_get(made, "(&o)", &path);

    Run run = { answer, g_main_loop_new(NULL, FALSE), !strcmp(method, "GetUpdates") };
    guint signals = g_dbus_connection_signal_subscribe(bus, PACKAGEKIT, TRANSACTION, NULL, path, NULL,
                                                       G_DBUS_SIGNAL_FLAGS_NONE, on_signal, &run, NULL);
    guint watch = g_bus_watch_name_on_connection(bus, PACKAGEKIT, G_BUS_NAME_WATCHER_FLAGS_NONE, NULL, on_vanished,
                                                 &run, NULL);
    /* No password, and what it knows may be a minute old at most. */
    const char *language = g_getenv("LANG"), *hints[] = { NULL, "interactive=false", "cache-age=60",
                                                        "supports-plural-signals=true", NULL };
    char *locale = g_strdup_printf("locale=%s", language && *language ? language : "C");
    hints[0] = locale;
    if ((reply = call(bus, path, TRANSACTION, "SetHints", g_variant_new("(^as)", hints), NULL, &error))) {
        g_variant_unref(reply);
        reply = call(bus, path, TRANSACTION, method, values, NULL, &error);
    }
    g_free(locale);
    if (reply) {
        guint timer = g_timeout_add(time_left(), on_timeout, &run);
        g_variant_unref(reply);
        g_main_loop_run(run.loop);
        g_source_remove(timer);
    } else
        fail_call(answer, error);
    g_bus_unwatch_name(watch);
    g_dbus_connection_signal_unsubscribe(bus, signals);
    g_main_loop_unref(run.loop);
    g_variant_unref(values);
    g_variant_unref(made);
}

static void ask_packagekit(Answer *answer, bool refresh, int seconds)
{
    deadline = g_get_monotonic_time() + seconds * G_USEC_PER_SEC;
    GError *error = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (!bus) {
        fail(answer, error->message);
        g_error_free(error);
        return;
    }
    if (refresh)
        transact(bus, answer, "RefreshCache", g_variant_new("(b)", FALSE));
    if (!answer->error)
        transact(bus, answer, "GetUpdates", g_variant_new("(t)", (guint64)FILTER_NONE));
    deadline = MIN(deadline, g_get_monotonic_time() + SINCE_SECONDS * G_USEC_PER_SEC);
    GVariant *reply = answer->missing || !time_left() ? NULL
        : call(bus, "/org/freedesktop/PackageKit", PACKAGEKIT, "GetTimeSinceAction",
               g_variant_new("(u)", ROLE_REFRESH_CACHE), "(u)", NULL);
    if (reply) {
        guint32 seconds;
        g_variant_get(reply, "(u)", &seconds);
        if (seconds != G_MAXUINT32)   /* never */
            answer->checked = g_get_real_time() / G_USEC_PER_SEC - seconds;
        g_variant_unref(reply);
    }
    g_object_unref(bus);
}

/* The test list ----------------------------------------------------------- */

/* A line of "pkgcli list-updates": a sign, NAME VERSION.ARCHITECTURE [REPOSITORY]. */
static bool add_printed(Answer *answer, const char *line)
{
    char *words = join_words(line), **parts = g_strsplit(words, " ", -1), *dot;
    bool good = g_strv_length(parts) == 4 && parts[3][0] == '[';
    if (good) {
        if ((dot = strrchr(parts[2], '.')))
            *dot = 0;
        add_update(answer, false, parts[1], parts[2], "");
    }
    g_strfreev(parts);
    g_free(words);
    return good;
}

static bool add_written(Answer *answer, const char *line)
{
    char **parts = g_strsplit(line, "|", 4);
    bool important = !strcmp(parts[0], "important");
    bool good = g_strv_length(parts) == 4 && (important || !strcmp(parts[0], "other"));
    if (good)
        add_update(answer, important, parts[1], parts[2], parts[3]);
    g_strfreev(parts);
    return good;
}

static void read_test(Answer *answer, const char *path)
{
    GError *error = NULL;
    char *text = NULL;
    struct stat info;
    if (!g_file_get_contents(path, &text, NULL, &error)) {
        fail(answer, error->message);
        g_error_free(error);
        return;
    }
    if (!stat(path, &info))
        answer->checked = info.st_mtime;
    char *valid = g_utf8_make_valid(text, -1), **lines = g_strsplit(valid, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        if (!*g_strstrip(lines[i]))
            continue;
        if (!(strchr(lines[i], '|') ? add_written : add_printed)(answer, lines[i])) {
            char *message = g_strdup_printf("%s: line %d is not an update", path, i + 1);
            fail(answer, message);
            g_free(message);
            break;
        }
    }
    g_strfreev(lines);
    g_free(valid);
    g_free(text);
}

/* The answer -------------------------------------------------------------- */

static int by_name(gconstpointer a, gconstpointer b)
{
    const Update *x = *(Update *const *)a, *y = *(Update *const *)b;
    int order = g_ascii_strcasecmp(x->name, y->name);
    return order ? order : strcmp(x->name, y->name);
}

static bool answer_request(GHashTable *request, char **reply, Refusal *why)
{
    const char *op = request_text(request, "op"), *test = request_get(request, "test");
    const char *limit = request_get(request, "seconds");
    bool check = !strcmp(op, "check");
    if (!check && strcmp(op, "list"))
        return refuse(why, ERROR_INVALID_PARAMETER, "unknown operation: %s", op);

    Answer answer = { .updates = g_ptr_array_new_with_free_func(update_free),
                      .unmarked = security_unknown(request_get(request, "distribution")) };
    if (test)
        read_test(&answer, test);
    else
        ask_packagekit(&answer, check, limit ? CLAMP(atoi(limit), 1, SECONDS) : SECONDS);
    g_ptr_array_sort(answer.updates, by_name);

    GString *out = g_string_new(NULL);
    char *name = g_get_os_info(G_OS_INFO_KEY_NAME), *system = field(name ? name : "Linux", true);
    g_string_append_printf(out, "status=%s\nerror=%s\nchecked=%" G_GINT64_FORMAT "\nsystem=%s\n",
                           answer.missing ? "missing" : answer.error ? "error" : "ok", answer.error ? answer.error : "",
                           answer.checked, system);
    g_free(system);
    g_free(name);
    for (guint i = 0; !answer.error && i < answer.updates->len; i++) {
        Update *update = answer.updates->pdata[i];
        g_string_append_printf(out, "update=%s|%s|%s|%s\n", update->important ? "important" : "other", update->name,
                               update->version, update->summary);
    }
    g_ptr_array_unref(answer.updates);
    g_free(answer.error);
    *reply = g_string_free(out, FALSE);
    return true;
}

static char *subject(GHashTable *request)
{
    return g_strdup(request_get(request, "test") ? "test list" : "PackageKit");
}

/* Whether PackageKit can list updates: some systems have it without a backend that
 * does. This may start it. Yes also if it does not say so in time. */
static bool lists_updates(GDBusConnection *bus)
{
    GVariant *value, *reply = g_dbus_connection_call_sync(bus, PACKAGEKIT, "/org/freedesktop/PackageKit",
                                                         "org.freedesktop.DBus.Properties", "Get",
                                                         g_variant_new("(ss)", PACKAGEKIT, "Roles"), G_VARIANT_TYPE("(v)"),
                                                         G_DBUS_CALL_FLAGS_NONE, ROLES_MS, NULL, NULL);
    if (!reply)
        return true;
    g_variant_get(reply, "(v)", &value);
    bool lists = !g_variant_is_of_type(value, G_VARIANT_TYPE_UINT64) ||
                 g_variant_get_uint64(value) & (G_GUINT64_CONSTANT(1) << ROLE_GET_UPDATES);
    g_variant_unref(value);
    g_variant_unref(reply);
    return lists;
}

/* Whether PackageKit runs or D-Bus can start it, and it can list updates. */
static bool installed(void)
{
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
    static const char *const lists[] = { "ListActivatableNames", "ListNames" };
    bool found = false;
    for (int i = 0; bus && !found && i < 2; i++) {
        GVariant *reply = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                      "org.freedesktop.DBus", lists[i], NULL, G_VARIANT_TYPE("(as)"),
                                                      G_DBUS_CALL_FLAGS_NONE, 5000, NULL, NULL);
        if (!reply)
            continue;
        const char **names;
        g_variant_get(reply, "(^a&s)", &names);
        found = g_strv_contains(names, PACKAGEKIT);
        g_free(names);
        g_variant_unref(reply);
    }
    found = found && lists_updates(bus);
    g_clear_object(&bus);
    return found;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: linux-update REQUEST | --installed\n");
        return 2;
    }
    if (!strcmp(argv[1], "--installed"))
        return installed() ? 0 : 1;
    GHashTable *request = request_read(argv[1]);
    if (!request)
        return 1;
    char *text = request_answer(request, answer_request), *about = subject(request);
    if (request_get(request, "debug") || !g_str_has_prefix(text, "ok\nstatus=ok\n"))
        request_log(request, about, text);
    int status = request_write_result(request_get(request, "result"), text, ".new") ? 0 : 1;
    g_free(about);
    g_free(text);
    request_free(request);
    return status;
}
