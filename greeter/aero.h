/* Windows 7's aero.msstyles (a visual style of format 4), read for the parts
 * that the session's own dialogs draw (aero.c): images with their state
 * counts and sizing margins.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_AERO_H
#define GREETER_AERO_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

typedef struct Aero Aero;

/* The theme at PATH, or NULL with *PROBLEM (to be freed). */
Aero *aero_open(const char *path, char **problem);
/* The first part that could not be drawn (NULL when all were there). */
const char *aero_missing(const Aero *aero);
/* STATE (counted from 1) of the part over the rectangle, stretching all but
 * the sizing margins, which get their size at DPI. The states of an image are
 * one above the other. */
void aero_part(Aero *aero, cairo_t *cr, const char *class_name, int part, int state, Rect rect, int dpi);
/* STATE of a caption button's glyph in the middle of the rectangle. */
void aero_glyph(Aero *aero, cairo_t *cr, const char *class_name, int part, int state, Rect rect, int dpi);

/* A pixbuf's picture as a cairo surface, as Gdk paints it (premultiplied). */
typedef struct _GdkPixbuf GdkPixbuf;
cairo_surface_t *pixbuf_surface(GdkPixbuf *pixbuf);

#endif
