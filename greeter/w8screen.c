/* The screens of Windows 8 and later outside the desktop (w8screen.h). */
#include <glib.h>
#include <math.h>
#include <string.h>

#include "welcome.h"
#include "w8screen.h"

#define RGB(r, g, b) {(r) / 255.0, (g) / 255.0, (b) / 255.0}
#define TEXTS {12136, 12140, 12137, 12138, 12139}, 3013, 3016, 3019, 12124
static const W8Look LOOKS[] = {
    {"win8", RGB(24, 0, 82), RGB(156, 114, 255), 33.3, 27, -104, -214, 46, 36, "Segoe UI Symbol", "\xee\x81\xbf",
     "\xee\x81\xbd", 63, -63, -63, "Segoe UI Semilight", TEXTS},
    {"win81", RGB(24, 0, 83), RGB(150, 104, 255), 33.3, 26.67, -103, -214, 46, 36, "Segoe UI Symbol", "\xee\x81\xbf",
     "\xee\x81\xbd", 63, -63, -63, "Segoe UI Semilight", TEXTS},
    {"win10", RGB(0, 90, 158), RGB(204, 222, 236), 30, 15, -68, -168, 44, 20, "Segoe MDL2 Assets", "\xee\x9d\xb6",
     "\xee\x9f\xa8", -105, -55, -46, "Segoe UI", TEXTS},
};

const W8Look *w8_look(const char *kind)
{
    for (gsize i = 0; i < G_N_ELEMENTS(LOOKS); i++)
        if (!strcmp(LOOKS[i].name, kind))
            return &LOOKS[i];
    return NULL;
}

char *w8_session(const char **kind)
{
    static const char *const kinds[] = {"win7", "vista", "win8", "win81", "win10", "win1507"};
    const char *prefix = g_getenv("WINEPREFIX");
    char *found = NULL;
    for (gsize i = 0; prefix && !found && i < G_N_ELEMENTS(kinds); i++) {
        char *name = g_strconcat(kinds[i], "-shell.json", NULL), *marker = g_build_filename(prefix, name, NULL);
        char *text = NULL;
        if (g_file_get_contents(marker, &text, NULL, NULL) && (found = json_value(text, "assets")))
            *kind = strcmp(kinds[i], "win1507") ? kinds[i] : "win10"; /* the same look */
        g_free(text);
        g_free(marker);
        g_free(name);
    }
    return found;
}

void w8_source(cairo_t *cr, const double c[3])
{
    cairo_set_source_rgb(cr, c[0], c[1], c[2]);
}

PangoLayout *w8_layout(cairo_t *cr, const char *text, const char *face, double pixels)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string(face);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    pango_font_description_set_absolute_size(font, pixels * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, text, -1);
    return layout;
}

void w8_symbol(cairo_t *cr, const char *text, const char *face, double pixels, double x, double y)
{
    PangoLayout *layout = w8_layout(cr, text, face, pixels);
    PangoRectangle ink;
    pango_layout_get_pixel_extents(layout, &ink, NULL);
    cairo_move_to(cr, floor(x - ink.width / 2.0 + 0.5) - ink.x, floor(y - ink.height / 2.0 + 0.5) - ink.y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}
