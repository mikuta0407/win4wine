/* cairo images on X drawables with Xlib, no toolkit (xwin.c): for the screens
 * in this folder that cover the display.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_XWIN_H
#define GREETER_XWIN_H

#include <cairo.h>
#include <glib.h>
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
 * this way is freed first, as Esetroot does. So a client does this only once; the
 * pixmap returned can be drawn on later. */
Pixmap xwin_set_root_background(Display *d, cairo_surface_t *surface);

/* Where the moving strip of the status dialog is on the screen: greeter/last-picture.c, which keeps the
 * picture after the X server, goes on moving it. */
#define XWIN_STRIP "_WIN4WINE_STRIP"
void xwin_note_strip(Display *d, int x, int y, int w, int h);
/* On the root window: the user dragged the logon screen's status dialog, before the session's splash was there.
 * Its place, where in it the pointer holds it, and whether it still does. */
#define XWIN_DIALOG "_WIN4WINE_DIALOG"
/* A window over the whole screen that no window manager handles, not yet mapped. */
Window xwin_cover(Display *d, long event_mask, int *width, int *height);

/* A window's picture kept on the server: only the rows that changed are sent. */
typedef struct {
    Pixmap pixmap;
    unsigned char *shown;
    int width, height, stride;
} XwinFrame;

/* SURFACE as WINDOW's background, through FRAME (zeroed at first). */
void xwin_present(Display *d, Window window, XwinFrame *frame, cairo_surface_t *surface);
/* Forget what FRAME holds (the window's size changed). */
void xwin_frame_reset(Display *d, XwinFrame *frame);

/* The display, opened with the keyboard extension; NULL when there is none. */
Display *xwin_open(void);
/* A key press as its X keysym name ("" without one) and the character it types
 * (0 for none; Ctrl, Alt and Win combinations type nothing). */
const char *xwin_key(Display *d, XKeyEvent *event, unsigned int *character);
/* Whether a password box takes CHARACTER. */
gboolean printable(gunichar character);
/* Whether NAME is one of the names after it. */
#define is(name, ...) g_strv_contains((const char *const[]){__VA_ARGS__, NULL}, name)
/* An error handler, for requests that the server may refuse. */
int xwin_ignore_error(Display *d, XErrorEvent *event);
/* The theme's arrow and hand. */
void xwin_cursors(Display *d, Cursor *arrow, Cursor *hand);

/* The log-off screens' line while win4wine is being updated ("updating"), in
 * Japanese or English; to be freed. */
char *updating_line(int japanese);
/* Whether TEXT, a line of the shell's own, is in Japanese. */
int has_kana(const char *text);

#endif
