/* Lines of text as high as Windows has them: a font's ascent and descent at a
 * size come from its VDMX table, or from the OS/2 table's rounded to the
 * nearest pixel. FreeType, and so Pango, rounds both up, which makes lines one
 * or two pixels higher, and with them every list, menu and field.
 *
 * Pango's class for the system's fonts is asked for a line's size by all of
 * GTK: its two functions for that are replaced. Only Microsoft's fonts (those
 * with a VDMX table) and the shell's own are changed. */
#include "look.h"
#include <hb.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <string.h>

typedef struct { int ascent, descent; } Line; /* in Pango's units; 0, 0: Pango's own */

static void (*own_extents)(PangoFont *, PangoGlyph, PangoRectangle *, PangoRectangle *);
static PangoFontMetrics *(*own_metrics)(PangoFont *, PangoLanguage *);

static guint32 be16(Bytes b, gint64 at)
{
    return u8at(b, at) << 8 | u8at(b, at + 1);
}

static bool vdmx(Bytes b, int pixels, Line *line)
{
    const guint32 ratios = be16(b, 4);
    for (guint32 i = 0; i < ratios && i < 256; i++) {
        const gint64 r = 6 + 4 * (gint64)i;
        const guint32 x = u8at(b, r + 1), from = u8at(b, r + 2), to = u8at(b, r + 3);
        if (!u8at(b, r) || !((!x && !from && !to) || (x == 1 && from <= 1 && to >= 1)))
            continue;
        const gint64 group = be16(b, 6 + 4 * (gint64)ratios + 2 * (gint64)i);
        for (guint32 j = 0; j < be16(b, group); j++) {
            const gint64 record = group + 4 + 6 * (gint64)j;
            if (be16(b, record) == (guint32)pixels) {
                line->ascent = (gint16)be16(b, record + 2);
                line->descent = -(gint16)be16(b, record + 4);
                return true;
            }
        }
        return false;
    }
    return false;
}

static bool shell_font(const char *family)
{
    return family && (!g_ascii_strcasecmp(family, look.message.family) || !g_ascii_strcasecmp(family, look.menu_font.family) ||
                      !g_ascii_strcasecmp(family, look.status.family));
}

static const Line *line_of(PangoFont *font)
{
    static GQuark key;
    if (!key)
        key = g_quark_from_static_string("win4wine-line");
    Line *line = g_object_get_qdata(G_OBJECT(font), key);
    if (line)
        return line;
    line = g_new0(Line, 1);
    PangoFontDescription *d = pango_font_describe_with_absolute_size(font);
    hb_face_t *face = hb_font_get_face(pango_font_get_hb_font(font));
    hb_blob_t *table = hb_face_reference_table(face, HB_TAG('V', 'D', 'M', 'X')), *os2 = hb_face_reference_table(face, HB_TAG('O', 'S', '/', '2'));
    unsigned int size, size2;
    const char *data = hb_blob_get_data(table, &size), *data2 = hb_blob_get_data(os2, &size2);
    const Bytes b = { (const guint8 *)data, size }, o = { (const guint8 *)data2, size2 };
    const double em = pango_font_description_get_size(d) / (double)PANGO_SCALE;
    const int pixels = (int)floor(em + 0.5);
    /* (Not text that is scaled to sizes between two pixels, as on a zoomed page) */
    if (pixels > 0 && fabs(em - pixels) < 0.02 && (size || shell_font(pango_font_description_get_family(d)))) {
        const double units = hb_face_get_upem(face);
        if (!vdmx(b, pixels, line) && size2 >= 78) {
            line->ascent = (int)floor(be16(o, 74) * pixels / units + 0.5);
            line->descent = (int)floor(be16(o, 76) * pixels / units + 0.5);
        }
        line->ascent *= PANGO_SCALE;
        line->descent *= PANGO_SCALE;
    }
    hb_blob_destroy(table);
    hb_blob_destroy(os2);
    pango_font_description_free(d);
    g_object_set_qdata_full(G_OBJECT(font), key, line, g_free);
    return line;
}

static void extents(PangoFont *font, PangoGlyph glyph, PangoRectangle *ink, PangoRectangle *logical)
{
    own_extents(font, glyph, ink, logical);
    if (!logical || !logical->height)
        return;
    const Line *line = line_of(font);
    if (line->ascent + line->descent > 0) {
        logical->y = -line->ascent;
        logical->height = line->ascent + line->descent;
    }
}

static PangoFontMetrics *metrics(PangoFont *font, PangoLanguage *language)
{
    PangoFontMetrics *m = own_metrics(font, language);
    const Line *line = line_of(font);
    if (!m || line->ascent + line->descent <= 0)
        return m;
#if PANGO_VERSION_CHECK(1, 44, 0)
    /* The font keeps M and gives it out again: the same values are set each time. */
    m->ascent = line->ascent;
    m->descent = line->descent;
    m->height = line->ascent + line->descent;
#endif
    return m;
}

void text_like_windows(void)
{
    if (own_extents || pango_version_check(1, 44, 0))
        return;
    PangoContext *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    PangoFontDescription *d = pango_font_description_from_string("Sans 11px");
    PangoFont *font = pango_context_load_font(context, d);
    if (font) {
        PangoFontClass *class = PANGO_FONT_GET_CLASS(font); /* PangoCairoFcFont's */
        own_extents = class->get_glyph_extents;
        own_metrics = class->get_metrics;
        class->get_glyph_extents = extents;
        class->get_metrics = metrics;
        g_object_unref(font);
    }
    pango_font_description_free(d);
    g_object_unref(context);
}

int text_line(const Font *f)
{
    PangoContext *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    PangoFontDescription *d = pango_font_description_new();
    pango_font_description_set_family(d, f->family);
    pango_font_description_set_absolute_size(d, f->pixels * PANGO_SCALE);
    if (f->bold)
        pango_font_description_set_weight(d, PANGO_WEIGHT_BOLD);
    PangoLayout *layout = pango_layout_new(context);
    int height;
    pango_layout_set_font_description(layout, d);
    pango_layout_set_text(layout, "Xg", -1);
    pango_layout_get_pixel_size(layout, NULL, &height);
    g_object_unref(layout);
    pango_font_description_free(d);
    g_object_unref(context);
    return height;
}
