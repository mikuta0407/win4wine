/* Ask for the lock screen when logind wants the session locked, or before sleep.
 *
 * The session supervisor runs this (session/screen.c). It prints "lock" on the
 * session's Lock signal (loginctl lock-session) and before the machine suspends
 * (a closed lid, Stand By). Until it reads "locked" on stdin, or three seconds
 * pass, it delays the suspend with a logind inhibitor, so that the Welcome
 * screen is there when the machine wakes. It ends when stdin does.
 *
 *   logind-watch --shutdown COMMAND...
 *
 * runs COMMAND instead before the machine shuts down or restarts, and delays
 * that until the command has ended, or four seconds pass: the supervisor has
 * session/end-programs.c tell the Windows programs. It ends with the command.
 *
 * bridge-wm/build.sh builds it into .local/bridge/logind-watch.
 */
#include <gio/gio.h>
#include <gio/gunixfdlist.h>
#include <glib-unix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NAME "org.freedesktop.login1"
#define PATH "/org/freedesktop/login1"
#define MANAGER NAME ".Manager"
#define SESSION NAME ".Session"
/* logind itself waits 5 s at most (InhibitDelayMaxSec). */
#define WAIT 3 /* s for the lock screen */
#define END_WAIT 4 /* s for the command before a shutdown */

static GDBusConnection *bus;
static GMainLoop *loop;
static int inhibitor = -1;
static guint timer;
static GString *buffer;
static char **command;    /* --shutdown's */

static void inhibit(void)
{
    GUnixFDList *descriptors = NULL;
    GError *error = NULL;
    GVariant *result;
    gint32 index;

    if (inhibitor >= 0)
        return;
    result = g_dbus_connection_call_with_unix_fd_list_sync(
        bus, NAME, PATH, MANAGER, "Inhibit",
        g_variant_new("(ssss)", command ? "shutdown" : "sleep", "win4wine",
                      command ? "Let the Windows programs save" : "Lock the screen before sleep", "delay"),
        G_VARIANT_TYPE("(h)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, &descriptors, NULL, &error);
    if (!result) {
        fprintf(stderr, "logind-watch: cannot delay %s: %s\n", command ? "the shutdown" : "sleep", error->message);
        g_error_free(error);
        return;
    }
    g_variant_get(result, "(h)", &index);
    inhibitor = descriptors ? g_unix_fd_list_get(descriptors, index, NULL) : -1;
    g_variant_unref(result);
    g_clear_object(&descriptors);
}

static void release(void)
{
    if (timer) {
        g_source_remove(timer);
        timer = 0;
    }
    if (inhibitor >= 0) {
        close(inhibitor);
        inhibitor = -1;
    }
}

static void say(const char *word)
{
    printf("%s\n", word);
    fflush(stdout);
}

static void on_lock(GDBusConnection *c, const char *sender, const char *path, const char *interface,
                    const char *signal, GVariant *parameters, gpointer data)
{
    say("lock");
}

/* The display manager unlocks the session when its logon screen has let the
 * user back in (Switch User, then the same user's password): LightDM calls
 * logind's UnlockSession, which sends Unlock. */
static void on_unlock(GDBusConnection *c, const char *sender, const char *path, const char *interface,
                      const char *signal, GVariant *parameters, gpointer data)
{
    say("unlock");
}

static gboolean on_timeout(gpointer data)
{
    fprintf(stderr, "logind-watch: the screen was not locked in time\n");
    timer = 0;
    release();
    return G_SOURCE_REMOVE;
}

static void on_sleep(GDBusConnection *c, const char *sender, const char *path, const char *interface,
                     const char *signal, GVariant *parameters, gpointer data)
{
    gboolean going;

    if (!g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)")))
        return;
    g_variant_get(parameters, "(b)", &going);
    if (going) {
        if (inhibitor >= 0 && !timer)
            timer = g_timeout_add_seconds(WAIT, on_timeout, NULL);
        say("lock");
    } else {
        inhibit();
    }
}

static void on_ended(GPid pid, gint status, gpointer data)
{
    g_main_loop_quit(loop);
}

static gboolean on_end_timeout(gpointer data)
{
    fprintf(stderr, "logind-watch: the programs did not end in time\n");
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

static void on_shutdown(GDBusConnection *c, const char *sender, const char *path, const char *interface,
                        const char *signal, GVariant *parameters, gpointer data)
{
    static gboolean begun;
    GError *error = NULL;
    gboolean going;
    GPid pid;

    if (!g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)")))
        return;
    g_variant_get(parameters, "(b)", &going);
    if (!going || begun)
        return;
    begun = TRUE;
    if (!g_spawn_async(NULL, command, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &pid, &error)) {
        fprintf(stderr, "logind-watch: %s\n", error->message);
        g_error_free(error);
        g_main_loop_quit(loop);
        return;
    }
    g_child_watch_add(pid, on_ended, NULL);
    g_timeout_add_seconds(END_WAIT, on_end_timeout, NULL);
}

static gboolean on_input(int fd, GIOCondition condition, gpointer data)
{
    char chunk[256];
    ssize_t got = read(fd, chunk, sizeof chunk);
    char *start, *end;

    if (got <= 0) {
        g_main_loop_quit(loop);
        return G_SOURCE_REMOVE;
    }
    g_string_append_len(buffer, chunk, got);
    /* "locked" lets the machine sleep; at other times there is nothing to do. */
    start = buffer->str;
    while ((end = memchr(start, '\n', buffer->str + buffer->len - start))) {
        if (end - start == 6 && !memcmp(start, "locked", 6) && timer)
            release();
        start = end + 1;
    }
    g_string_erase(buffer, 0, start - buffer->str);
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv)
{
    const char *session = getenv("XDG_SESSION_ID");
    GError *error = NULL;
    GVariant *result;
    char *path;

    setvbuf(stderr, NULL, _IONBF, 0);
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (!bus) {
        fprintf(stderr, "logind-watch: no system bus: %s\n", error->message);
        return 1;
    }
    if (argc > 2 && !strcmp(argv[1], "--shutdown")) {
        command = argv + 2;
        g_dbus_connection_signal_subscribe(bus, NAME, MANAGER, "PrepareForShutdown", PATH, NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE, on_shutdown, NULL, NULL);
        inhibit();
        loop = g_main_loop_new(NULL, FALSE);
        g_main_loop_run(loop);
        release();
        return 0;
    }
    result = g_dbus_connection_call_sync(
        bus, NAME, PATH, MANAGER, session && *session ? "GetSession" : "GetSessionByPID",
        session && *session ? g_variant_new("(s)", session) : g_variant_new("(u)", (guint32)getpid()),
        G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, &error);
    if (!result) {
        fprintf(stderr, "logind-watch: no session: %s\n", error->message);
        return 1;
    }
    g_variant_get(result, "(o)", &path);
    g_variant_unref(result);
    g_dbus_connection_signal_subscribe(bus, NAME, SESSION, "Lock", path, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                       on_lock, NULL, NULL);
    g_dbus_connection_signal_subscribe(bus, NAME, SESSION, "Unlock", path, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                       on_unlock, NULL, NULL);
    g_dbus_connection_signal_subscribe(bus, NAME, MANAGER, "PrepareForSleep", PATH, NULL,
                                       G_DBUS_SIGNAL_FLAGS_NONE, on_sleep, NULL, NULL);
    g_free(path);
    inhibit();
    buffer = g_string_new(NULL);
    loop = g_main_loop_new(NULL, FALSE);
    g_unix_fd_add(STDIN_FILENO, G_IO_IN | G_IO_HUP, on_input, NULL);
    g_main_loop_run(loop);
    return 0;
}
