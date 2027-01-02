/* The small animations in Windows' resources (type "AVI", for its animation control):
 * 8 bits a pixel, uncompressed or run-length encoded (rleavi.c). */
#ifndef GREETER_RLEAVI_H
#define GREETER_RLEAVI_H

#include <cairo.h>
#include <glib.h>

typedef struct {
    int width, height, count;
    int frame_ms;
    cairo_surface_t **frames;   /* ARGB32; the first frame's first colour is transparent */
} RleAvi;

/* The animation in DATA, or NULL when it is of another kind. */
RleAvi *rle_avi_read(const guint8 *data, gsize size);
void rle_avi_free(RleAvi *avi);

#endif
