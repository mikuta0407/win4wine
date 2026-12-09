/* End what else runs in the login session at a log off, as XP ends every program.
 *
 * The supervisor ends what it started. A Linux program that left its process
 * group is not among that, such as Redshift's icon from the StartUp folder: it
 * used to go only when the X server did, and then without ending its redshift,
 * which stayed after each log off. So at the end of a login each process of
 * logind's session gets SIGTERM while the X server is still there.
 *
 * Only the session's own supervisor may do this: the one that comes from the
 * first process of an X11 login session and draws on that session's display. A
 * supervisor started by hand (over ssh, from a terminal, in a test container)
 * ends nothing, as the programs around it are not its session's. */
#define _GNU_SOURCE
#include "logoff.h"
#include "w4w.h"

#include <errno.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

GArray *logoff_ancestors(pid_t pid)
{
    GArray *found = g_array_new(FALSE, FALSE, sizeof(pid_t));
    for (;;) {
        char file[64];
        snprintf(file, sizeof(file), "/proc/%d/stat", pid);
        char *stat = read_text(file);
        if (!stat)
            return found;
        char *close = strrchr(stat, ')');
        int parent = 0;
        bool ok = close && sscanf(close + 2, "%*s %d", &parent) == 1;
        g_free(stat);
        if (!ok || parent <= 0)
            return found;
        g_array_append_val(found, parent);
        pid = parent;
    }
}

char *logoff_show_session(const char *name)
{
    char **command = strv_new("loginctl", "show-session", name, "-p", "Type", "-p", "Display", "-p", "Leader",
                              NULL);
    char *output = run_output(command, NULL, 5);
    g_strfreev(command);
    return output;
}

/* cgroup v2's line; logind puts a login's processes into session-ID.scope:
 * ^0::(/.* /session-([^/\n]+)\.scope)$, the first such line. */
static bool session_scope(const char *cgroup, char **scope, char **session)
{
    char **lines = g_strsplit(cgroup, "\n", -1);
    bool found = false;
    for (char **l = lines; *l && !found; l++) {
        if (strncmp(*l, "0::/", 4))
            continue;
        const char *p = *l + 3, *last = strrchr(p, '/');
        size_t length = strlen(last);
        if (last == p || !g_str_has_prefix(last, "/session-") || !g_str_has_suffix(last, ".scope") ||
            length <= strlen("/session-.scope"))
            continue;
        *scope = g_strdup(p);
        *session = g_strndup(last + 9, length - 9 - 6);
        found = true;
    }
    g_strfreev(lines);
    return found;
}

char *logoff_login_scope(const char *display, const char *cgroup, LogoffShow show)
{
    char *own = NULL;
    if (!cgroup)
        cgroup = own = read_text("/proc/self/cgroup");
    char *scope = NULL, *session = NULL;
    bool found = cgroup && session_scope(cgroup, &scope, &session);
    g_free(own);
    if (!found || !display || !*display) {
        g_free(scope);
        g_free(session);
        return NULL;
    }
    char *output = (show ? show : logoff_show_session)(session);
    g_free(session);
    if (!output) {
        g_free(scope);
        return NULL;
    }
    const char *type = NULL, *shown = NULL, *leader_text = NULL;
    char **values = g_strsplit(output, "\n", -1);
    for (char **v = values; *v; v++) {
        if (g_str_has_prefix(*v, "Type="))
            type = *v + 5;
        else if (g_str_has_prefix(*v, "Display="))
            shown = *v + 8;
        else if (g_str_has_prefix(*v, "Leader="))
            leader_text = *v + 7;
    }
    long leader = leader_text && *leader_text ? strtol(leader_text, NULL, 10) : 0;
    GArray *mine = logoff_ancestors(getpid());
    bool from_leader = false;
    for (guint i = 0; i < mine->len; i++)
        from_leader = from_leader || g_array_index(mine, pid_t, i) == leader;
    g_array_free(mine, TRUE);
    char *result = NULL;
    if (type && !strcmp(type, "x11") && shown && !strcmp(shown, display) && from_leader)
        result = g_strconcat("/sys/fs/cgroup", scope, NULL);
    g_strfreev(values);
    g_free(output);
    g_free(scope);
    return result;
}

GArray *logoff_members(const char *scope)
{
    char *file = g_build_filename(scope, "cgroup.procs", NULL);
    char *text = read_text(file);
    g_free(file);
    if (!text)
        return NULL;
    GArray *pids = g_array_new(FALSE, FALSE, sizeof(pid_t));
    char **words = g_strsplit_set(text, " \n\t", -1);
    for (char **w = words; *w; w++)
        if (**w) {
            pid_t pid = atoi(*w);
            g_array_append_val(pids, pid);
        }
    g_strfreev(words);
    g_free(text);
    return pids;
}

void logoff_end(const pid_t *pids, int count, const pid_t *keep, int keep_count, double wait, GPtrArray *ended,
                GPtrArray *left)
{
    GHashTable *spare = g_hash_table_new(g_direct_hash, g_direct_equal);
    g_hash_table_add(spare, GINT_TO_POINTER(getpid()));
    GArray *mine = logoff_ancestors(getpid());
    for (guint i = 0; i < mine->len; i++)
        g_hash_table_add(spare, GINT_TO_POINTER(g_array_index(mine, pid_t, i)));
    g_array_free(mine, TRUE);
    for (int i = 0; i < keep_count; i++)
        g_hash_table_add(spare, GINT_TO_POINTER(keep[i]));
    GArray *waiting = g_array_new(FALSE, FALSE, sizeof(int));
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; i < count; i++) {
        pid_t pid = pids[i];
        if (g_hash_table_contains(spare, GINT_TO_POINTER(pid)))
            continue;
        int fd = syscall(SYS_pidfd_open, pid, 0);
        if (fd < 0)
            continue;
        char file[64];
        snprintf(file, sizeof(file), "/proc/%d/comm", pid);
        char *comm = read_text(file);
        struct pollfd gone = { fd, POLLIN, 0 };
        /* gone, not yet collected by its parent; gone meanwhile, or another user's */
        if (!comm || poll(&gone, 1, 0) > 0 || syscall(SYS_pidfd_send_signal, fd, SIGTERM, NULL, 0) < 0) {
            g_free(comm);
            close(fd);
            continue;
        }
        g_array_append_val(waiting, fd);
        g_ptr_array_add(names, g_strdup_printf("%s (%d)", g_strstrip(comm), pid));
        g_free(comm);
    }
    g_hash_table_destroy(spare);
    double deadline = monotonic() + wait;
    while (waiting->len) {
        double rest = deadline - monotonic();
        struct pollfd *p = g_new0(struct pollfd, waiting->len);
        for (guint i = 0; i < waiting->len; i++)
            p[i] = (struct pollfd){ g_array_index(waiting, int, i), POLLIN, 0 };
        int r = poll(p, waiting->len, rest > 0 ? (int)ceil(rest * 1000) : 0);
        if (r < 0 && errno == EINTR) {
            g_free(p);
            continue;
        }
        if (r <= 0) {
            g_free(p);
            break;
        }
        for (int i = waiting->len - 1; i >= 0; i--)
            if (p[i].revents) {
                close(g_array_index(waiting, int, i));
                g_array_remove_index(waiting, i);
                g_ptr_array_add(ended, g_ptr_array_steal_index(names, i));
            }
        g_free(p);
    }
    for (guint i = 0; i < waiting->len; i++) {
        close(g_array_index(waiting, int, i));
        g_ptr_array_add(left, g_strdup(names->pdata[i]));
    }
    g_ptr_array_free(names, TRUE);
    g_array_free(waiting, TRUE);
}
