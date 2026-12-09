/* End what else runs in the login session at a log off (session/logoff.c). */
#ifndef LOGOFF_H
#define LOGOFF_H

#include <glib.h>
#include <sys/types.h>

/* Seconds for the programs to end; one that takes longer is left alone */
#define LOGOFF_WAIT 5

/* The processes PID comes from, its parent first. */
GArray *logoff_ancestors(pid_t pid);
/* What `loginctl show-session NAME -p Type -p Display -p Leader` says, or NULL. */
typedef char *(*LogoffShow)(const char *name);
char *logoff_show_session(const char *name);
/* The cgroup directory of this process's login session, if this is its X
 * session on DISPLAY, or NULL. CGROUP: /proc/self/cgroup's text (NULL: read
 * it); SHOW: NULL for logoff_show_session. */
char *logoff_login_scope(const char *display, const char *cgroup, LogoffShow show);
/* The processes in SCOPE, or NULL (errno set) when it cannot be read. */
GArray *logoff_members(const char *scope);
/* SIGTERM to PIDS, but not to this process, those it comes from or KEEP;
 * waits at most WAIT seconds for them. ENDED and LEFT get "name (PID)" each. */
void logoff_end(const pid_t *pids, int count, const pid_t *keep, int keep_count, double wait, GPtrArray *ended,
                GPtrArray *left);

#endif
