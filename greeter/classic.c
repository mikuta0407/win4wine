/* ReactOS's classic look for cairo (classic.h). */
#include "classic.h"

#include <string.h>

guint8 CLASSIC_FACE[3] = {212, 208, 200}, CLASSIC_HIGHLIGHT[3] = {255, 255, 255},
             CLASSIC_SHADOW[3] = {128, 128, 128}, CLASSIC_DARK[3] = {64, 64, 64}, CLASSIC_WINDOW[3] = {255, 255, 255},
             CLASSIC_TEXT[3] = {0, 0, 0}, CLASSIC_GRAY[3] = {128, 128, 128}, CLASSIC_CAPTION[3] = {10, 36, 106},
             CLASSIC_CAPTION_END[3] = {166, 202, 240}, CLASSIC_SELECTION[3] = {10, 36, 106};

const ClassicEdge CLASSIC_RAISED = {{CLASSIC_HIGHLIGHT, CLASSIC_DARK}, {CLASSIC_FACE, CLASSIC_SHADOW}},
                  CLASSIC_FRAMED = {{CLASSIC_FACE, CLASSIC_DARK}, {CLASSIC_HIGHLIGHT, CLASSIC_SHADOW}},
                  CLASSIC_SUNKEN = {{CLASSIC_SHADOW, CLASSIC_HIGHLIGHT}, {CLASSIC_DARK, CLASSIC_FACE}},
                  CLASSIC_PUSHED = {{CLASSIC_DARK, CLASSIC_HIGHLIGHT}, {CLASSIC_SHADOW, CLASSIC_FACE}};

void classic_nt4(void)
{
    static const guint8 navy[3] = {0, 0, 128};
    memset(CLASSIC_FACE, 192, 3);
    memset(CLASSIC_DARK, 0, 3);
    memcpy(CLASSIC_CAPTION, navy, 3);
    memcpy(CLASSIC_CAPTION_END, navy, 3);   /* no gradient before Windows 98 and 2000 */
    memcpy(CLASSIC_SELECTION, navy, 3);
}

void classic_rgb(cairo_t *cr, const guint8 color[3])
{
    cairo_set_source_rgb(cr, color[0] / 255.0, color[1] / 255.0, color[2] / 255.0);
}

void classic_fill(cairo_t *cr, const guint8 color[3], int x, int y, int w, int h)
{
    classic_rgb(cr, color);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

void classic_edge(cairo_t *cr, int x, int y, int w, int h, const ClassicEdge *edge)
{
    for (int inset = 0; inset < 2; inset++) {
        const guint8 *light = inset ? edge->inner[0] : edge->outer[0], *dark = inset ? edge->inner[1] : edge->outer[1];
        classic_fill(cr, light, x + inset, y + inset, w - 2 * inset - 1, 1);
        classic_fill(cr, light, x + inset, y + inset, 1, h - 2 * inset - 1);
        classic_fill(cr, dark, x + inset, y + h - inset - 1, w - 2 * inset, 1);
        classic_fill(cr, dark, x + w - inset - 1, y + inset, 1, h - 2 * inset);
    }
}

void classic_nt351_button(cairo_t *cr, int x, int y, int w, int h, gboolean pressed)
{
    classic_fill(cr, CLASSIC_TEXT, x + 1, y, w - 2, h);
    classic_fill(cr, CLASSIC_TEXT, x, y + 1, w, h - 2);
    x++, y++, w -= 2, h -= 2;
    if (pressed) {
        classic_fill(cr, CLASSIC_SHADOW, x, y, w, h);
        classic_fill(cr, CLASSIC_FACE, x + 1, y + 1, w - 1, h - 1);
        return;
    }
    classic_fill(cr, CLASSIC_SHADOW, x, y, w, h);
    classic_fill(cr, CLASSIC_HIGHLIGHT, x, y, w - 1, 1);
    classic_fill(cr, CLASSIC_HIGHLIGHT, x, y, 1, h - 1);
    classic_fill(cr, CLASSIC_FACE, x + 1, y + 1, w - 3, h - 3);
}

void classic_focus_rect(cairo_t *cr, int x, int y, int w, int h)
{
    classic_rgb(cr, CLASSIC_TEXT);
    for (int i = 0; i < w; i += 2) {
        cairo_rectangle(cr, x + i, y, 1, 1);
        cairo_rectangle(cr, x + i, y + h - 1, 1, 1);
    }
    for (int j = 0; j < h; j += 2) {
        cairo_rectangle(cr, x, y + j, 1, 1);
        cairo_rectangle(cr, x + w - 1, y + j, 1, 1);
    }
    cairo_fill(cr);
}
