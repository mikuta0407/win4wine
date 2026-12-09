/* GdkPixbuf's pictures for cairo (pixbuf.c): the files and resources that
 * Windows 7's screens read (PNG, JPEG, icons) and the users' pictures.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_PIXBUF_H
#define GREETER_PIXBUF_H

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

#include "res.h"

/* A pixbuf's picture as a cairo surface, as Gdk paints it (premultiplied). */
cairo_surface_t *pixbuf_surface(GdkPixbuf *pixbuf);
/* An image file's bytes (PNG, JPEG, ICO...) as a pixbuf, or NULL. */
GdkPixbuf *pixbuf_load(const guint8 *data, gsize size);
/* Icon group NUMBER of RESOURCES: the image nearest to SIZE pixels (the
 * deepest of those), as it is; NULL without it. */
GdkPixbuf *pixbuf_icon(const Resources *resources, guint32 number, int size);

#endif
