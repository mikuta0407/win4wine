/* Taking a bus name from a stale host (see ipc-host.h). */
#define _GNU_SOURCE
#include "ipc-host.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* A host left by a session that ended (or was killed) keeps the bus name, so
 * the new session's host would exit and everything would go to the dead
 * session's IPC directory. If the owner is this same program and no proxy or
 * supervisor uses its directory any more, end it and wait for the name.
 * Another desktop's program, or another win4wine session that is still
 * running, keeps the name. */

static char *proc_link(pid_t pid, const char *name)
{
    char path[64], target[PATH_MAX];
    ssize_t length;
    snprintf(path, sizeof(path), "/proc/%d/%s", (int)pid, name);
    length = readlink(path, target, sizeof(target) - 1);
    if (length < 0) return NULL;
    target[length] = 0;
    return g_strdup(target);
}

static void strip_deleted(char *path)
{
    size_t length = strlen(path), deleted = strlen(" (deleted)");
    if (length > deleted && !strcmp(path + length - deleted, " (deleted)")) path[length - deleted] = 0;
}

static char *process_ipc(pid_t pid)
{
    char path[64], buffer[4096];
    ssize_t length;
    int fd;
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    length = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    if (length <= 0) return NULL;
    buffer[length] = 0;
    for (char *p = buffer; p < buffer + length; p += strlen(p) + 1)
    {
        if (!strcmp(p, "--ipc") && p + strlen(p) + 1 < buffer + length) return g_strdup(p + strlen(p) + 1);
        if (!strncmp(p, "--ipc=", 6)) return g_strdup(p + 6);
    }
    return NULL;
}

/* Whether the proxy of that session still holds proxy.lock (a POSIX lock
 * under wineserver's lock file). */
static gboolean proxy_running(const char *ipc)
{
    char *path = g_build_filename(ipc, "proxy.lock", NULL);
    struct flock lock = {0};
    gboolean running = FALSE;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd >= 0)
    {
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        if (fcntl(fd, F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK) running = TRUE;
        close(fd);
    }
    g_free(path);
    return running;
}

/* The supervisor of a session that is still starting (its proxy is not yet
 * there) writes this. */
static gboolean supervisor_alive(const char *ipc)
{
    char *path = g_build_filename(ipc, "supervisor.pid", NULL), *text = NULL;
    gboolean alive = FALSE;
    if (g_file_get_contents(path, &text, NULL, NULL))
    {
        char *end;
        long pid = strtol(text, &end, 10);
        if (end != text && pid > 0 && pid <= INT_MAX && (kill((pid_t)pid, 0) == 0 || errno == EPERM))
            alive = TRUE;
    }
    g_free(text);
    g_free(path);
    return alive;
}

/* Whether this host may have the name; a stale owner goes to stale_pid and stale_ipc. */
static gboolean name_free(IpcHost *host)
{
    GVariant *reply = g_dbus_connection_call_sync(host->bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                                                  g_variant_new("(s)", host->name), G_VARIANT_TYPE("(u)"),
                                                  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, NULL);
    guint32 pid;
    char *exe, *self, *ipc = NULL;
    if (!reply) return TRUE;
    g_variant_get(reply, "(u)", &pid);
    g_variant_unref(reply);
    exe = pid ? proc_link((pid_t)pid, "exe") : NULL;
    self = proc_link(getpid(), "exe");
    if (exe && self)
    {
        strip_deleted(exe);
        strip_deleted(self);
        if (strcmp(exe, self))
            fprintf(stderr, "another %s (%s) owns the name; exiting\n", host->others, exe);
        else
            ipc = process_ipc((pid_t)pid);
    }
    g_free(exe);
    g_free(self);
    if (!ipc) return FALSE;
    if (proxy_running(ipc) || supervisor_alive(ipc))
    {
        fprintf(stderr, "another %s (this login's %s %d) owns the name; exiting\n", host->others, host->kind,
                (int)pid);
        g_free(ipc);
        return FALSE;
    }
    fprintf(stderr, "taking over the stale %s %d (%s)\n", host->kind, (int)pid, ipc);
    host->stale_pid = (pid_t)pid;
    host->stale_ipc = ipc;
    return TRUE;
}

static gboolean stop_waiting(gpointer data)
{
    IpcHost *host = data;
    if (host->taking_over)
    {
        fprintf(stderr, "could not take over the stale %s's name; exiting\n", host->kind);
        g_main_loop_quit(host->loop);
    }
    return G_SOURCE_REMOVE;
}

static gboolean kill_stale(gpointer data)
{
    IpcHost *host = data;
    if (host->taking_over && host->stale_pid > 0)
    {
        char *ipc = process_ipc(host->stale_pid);
        /* The PID may have been reused while the name was being released. */
        if (ipc && host->stale_ipc && !strcmp(ipc, host->stale_ipc))
        {
            fprintf(stderr, "the stale %s %d did not stop; killing it\n", host->kind, (int)host->stale_pid);
            kill(host->stale_pid, SIGKILL);
        }
        g_free(ipc);
        host->stale_pid = 0;
        g_timeout_add(2000, stop_waiting, host);
    }
    return G_SOURCE_REMOVE;
}

/* A session that ended without stopping its host must not keep the name
 * forever. The proxy's lock and the supervisor's PID say whether this host's
 * session still exists; the first half minute covers the startup before the
 * proxy is there. */
static gboolean session_still_there(gpointer data)
{
    IpcHost *host = data;
    static gint64 started;
    if (!started) started = g_get_monotonic_time();
    if (g_get_monotonic_time() - started > 30 * G_USEC_PER_SEC &&
        !proxy_running(host->ipc) && !supervisor_alive(host->ipc))
    {
        fprintf(stderr, "the session's proxy and supervisor are gone; exiting\n");
        g_main_loop_quit(host->loop);
    }
    return G_SOURCE_CONTINUE;
}

gboolean ipc_host_claim(IpcHost *host, GBusNameOwnerFlags *flags)
{
    *flags = G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE;
    if (!name_free(host)) return FALSE;
    if (host->stale_pid)
    {
        if (host->harvest) host->harvest();
        /* The current owner may not allow replacement (it predates
         * ALLOW_REPLACEMENT): end it, then queue for the name it releases.
         * The old host handles SIGTERM; a version that did not would be
         * ended by the signal's default action. */
        fprintf(stderr, "stopping the stale %s %d\n", host->kind, (int)host->stale_pid);
        host->taking_over = TRUE;
        kill(host->stale_pid, SIGTERM);
        g_timeout_add(3000, kill_stale, host);
        g_timeout_add(6000, stop_waiting, host);
        /* Queue for the name, but do not make this host replaceable. */
        *flags = G_BUS_NAME_OWNER_FLAGS_NONE;
    }
    g_timeout_add_seconds(5, session_still_there, host);
    return TRUE;
}

void ipc_host_acquired(IpcHost *host)
{
    host->taking_over = FALSE;
    host->stale_pid = 0;
    g_clear_pointer(&host->stale_ipc, g_free);
}

gboolean ipc_host_waiting(const IpcHost *host)
{
    /* Queued behind the stale host until SIGTERM ends it; g_bus_own_name
     * calls the lost handler for a queued request too. */
    if (host->taking_over) fprintf(stderr, "waiting for the stale %s to release the name\n", host->kind);
    return host->taking_over;
}
