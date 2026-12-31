/* What the tray bridge (bridge-wm/tray.c) and the notification bridge
 * (notify.c) write to the IPC directory. */
#ifndef IPC_FILE_H
#define IPC_FILE_H

#include <gdk-pixbuf/gdk-pixbuf.h>

/* DATA to the file NAME of the directory IPC, through NAME with its extension replaced by TEMPORARY. */
void ipc_write(const char *ipc, const char *name, const char *temporary, const void *data, gsize length);
/* Whitespace runs become one space and at most LIMIT characters stay. */
char *one_line(const char *text, int limit);
/* A W4I1 image of SIZE x SIZE, the picture scaled to fit and centred; NULL without a picture. */
GBytes *pixbuf_bytes(GdkPixbuf *pixbuf, int size);

#endif
