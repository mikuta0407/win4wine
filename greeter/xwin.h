/* cairo images on X drawables with Xlib, no toolkit (xwin.c): for the screens
 * in this folder that cover the display.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_XWIN_H
#define GREETER_XWIN_H

#include <cairo.h>
#include <X11/Xlib.h>

/* A server pixmap holding SURFACE (cairo RGB24 or ARGB32), of the root's depth. */
Pixmap xwin_pixmap(Display *d, cairo_surface_t *surface);
/* Rows TOP to BOTTOM (excluded) of SURFACE onto DRAWABLE. */
void xwin_put_rows(Display *d, Drawable drawable, cairo_surface_t *surface, int top, int bottom);
/* SURFACE as WINDOW's background, shown at once. */
void xwin_show(Display *d, Window window, cairo_surface_t *surface);
/* Leave SURFACE as the root window's background after this client exits.
 *
 * The display manager keeps the X server for the session, so the screen shows
 * this image instead of black until the session draws. The previous image set
 * this way is freed first, as Esetroot does. */
void xwin_set_root_background(Display *d, cairo_surface_t *surface);
/* A window over the whole screen that no window manager handles, not yet mapped. */
Window xwin_cover(Display *d, long event_mask, int *width, int *height);

#endif
