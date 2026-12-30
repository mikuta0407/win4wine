/* ReactOS's classic look for cairo (classic.c): no visual style, the "Windows
 * Standard" colors, two-line 3D borders. For the screens that draw ReactOS's
 * dialogs. Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_CLASSIC_H
#define GREETER_CLASSIC_H

#include <cairo.h>
#include <glib.h>

/* ReactOS's default classic colors (win32ss/gdi/ntgdi/stockobj.c), Windows 2000's too. */
extern guint8 CLASSIC_FACE[3], CLASSIC_HIGHLIGHT[3], CLASSIC_SHADOW[3], CLASSIC_DARK[3], CLASSIC_WINDOW[3],
    CLASSIC_TEXT[3], CLASSIC_GRAY[3], CLASSIC_CAPTION[3], CLASSIC_CAPTION_END[3], CLASSIC_SELECTION[3];
/* Windows NT 4.0's "Windows Standard" instead, for the rest of the program. */
void classic_nt4(void);

/* A border's colors: the outer and the inner line, each top-left then bottom-right. */
typedef struct {
    const guint8 *outer[2], *inner[2];
} ClassicEdge;
extern const ClassicEdge CLASSIC_RAISED /* buttons */, CLASSIC_FRAMED /* window frames */,
    CLASSIC_SUNKEN /* edits, combo boxes */, CLASSIC_PUSHED;

void classic_rgb(cairo_t *cr, const guint8 color[3]);
void classic_fill(cairo_t *cr, const guint8 color[3], int x, int y, int w, int h);
/* A classic two-line 3D border. */
void classic_edge(cairo_t *cr, int x, int y, int w, int h, const ClassicEdge *edge);
/* Windows NT 3.51's button: a black outline without its corners' pixels, a
 * highlight of one pixel and a shadow of two; pressed, a shadow at the top and
 * left (as Wine's include/wine/nt351.h draws it in the session). */
void classic_nt351_button(cairo_t *cr, int x, int y, int w, int h, gboolean pressed);
/* DrawFocusRect: a dotted rectangle, every other pixel. */
void classic_focus_rect(cairo_t *cr, int x, int y, int w, int h);

#endif
