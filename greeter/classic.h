/* The classic look for cairo (classic.c): no visual style, the "Windows
 * Standard" colors, two-line 3D borders. For the screens in this folder that
 * draw the dialogs of ReactOS and Windows 2000 without Wine (logon, lock,
 * shutdown, permission). Built into each program that needs it
 * (bridge-wm/build.sh). */
#ifndef GREETER_CLASSIC_H
#define GREETER_CLASSIC_H

#include <cairo.h>
#include <glib.h>
#include <pango/pangocairo.h>

/* ReactOS's default classic colors (win32ss/gdi/ntgdi/stockobj.c). */
extern const guint8 CLASSIC_FACE[3], CLASSIC_HIGHLIGHT[3], CLASSIC_SHADOW[3], CLASSIC_DARK[3], CLASSIC_WINDOW[3],
    CLASSIC_TEXT[3], CLASSIC_GRAY[3], CLASSIC_CAPTION[3], CLASSIC_CAPTION_END[3], CLASSIC_SELECTION[3];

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
/* DrawFocusRect: a dotted rectangle, every other pixel. */
void classic_focus_rect(cairo_t *cr, int x, int y, int w, int h);
/* A push button without its text; OUTLINED with the default button's black line. */
void classic_button(cairo_t *cr, int x, int y, int w, int h, gboolean outlined, const ClassicEdge *edge);
/* TEXT in FAMILY at PX pixels, unsmoothed, with the letter after its first
 * "&" underlined. To be freed with g_object_unref. */
PangoLayout *classic_layout(cairo_t *cr, const char *text, gboolean bold, const char *family, int px);

#endif
