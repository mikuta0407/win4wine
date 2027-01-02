/* Luna's parts for cairo, from the user's luna.msstyles (luna.c), for the
 * permission prompt: the bitmaps and their sizing margins come from the theme
 * file at run time, as its NORMALBLUE_INI names them; only Luna's blue.
 * Nothing of them is written anywhere.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_LUNA_H
#define GREETER_LUNA_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

typedef struct Luna Luna;

/* The theme at PATH, or NULL with *PROBLEM (to be freed). */
Luna *luna_open(const char *path, char **problem);
/* A part that is missing ends the program's drawing: the first one is kept
 * here (NULL when all were there), to be said and answered with a failure. */
const char *luna_missing(const Luna *luna);
/* A color of [SECTION] KEY, each channel from 0 to 1; black when missing. */
void luna_color(Luna *luna, const char *section, const char *key, double rgb[3]);
/* State INDEX of SECTION over the rectangle, stretching all but the sizing
 * margins, which get their size at DPI. */
/* FALSE when the theme has no such part. */
gboolean luna_part(Luna *luna, cairo_t *cr, const char *section, int index, Rect rect, int dpi);
/* State INDEX of the section's glyph, in the middle of the rectangle. */
gboolean luna_glyph(Luna *luna, cairo_t *cr, const char *section, int index, Rect rect, int dpi);
/* [SECTION] KEY's colour where the theme has it; FALSE, RGB untouched, without. */
gboolean luna_try_color(Luna *luna, const char *section, const char *key, double rgb[3]);

/* The rectangle SOURCE of SURFACE over the rectangle DEST. */
void stretch(cairo_t *cr, cairo_surface_t *surface, Rect source, Rect dest, gboolean smooth);
/* VALUE pixels at 96 DPI at DPI, rounded as MulDiv does. */
int dpi_px(int value, int dpi);

#endif
