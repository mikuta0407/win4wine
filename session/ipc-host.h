/* The session bus names of the tray bridge (bridge-wm/tray.c) and the
 * notification bridge (notify.c): owned by one live session at a time. */
#ifndef IPC_HOST_H
#define IPC_HOST_H

#include <gio/gio.h>
#include <sys/types.h>

typedef struct {
    const char *kind;   /* this host in the messages, e.g. "tray host" */
    const char *others; /* what another program that owns the name is, e.g. "StatusNotifierWatcher" */
    const char *name;   /* the bus name */
    const char *ipc;
    GDBusConnection *bus;
    GMainLoop *loop;
    void (*harvest)(void); /* before a stale host is stopped, or NULL */
    gboolean taking_over;  /* a stale host's name is being awaited */
    pid_t stale_pid;
    char *stale_ipc;
} IpcHost;

/* Look at who owns the name. FALSE: another desktop's program or a live session
 * does, and this host must exit. Otherwise FLAGS are the ones to own the name
 * with, and a stale host is being stopped. HOST must stay where it is. */
gboolean ipc_host_claim(IpcHost *host, GBusNameOwnerFlags *flags);
/* The name is this host's now. */
void ipc_host_acquired(IpcHost *host);
/* For the name's lost handler: whether the name is still being awaited. */
gboolean ipc_host_waiting(const IpcHost *host);

#endif
