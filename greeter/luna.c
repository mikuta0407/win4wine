/* Luna's parts for cairo (luna.h). */
#include "luna.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INI "NORMALBLUE_INI"

struct Luna {
    char *path, *missing;
    Resources *resources;
    GHashTable *sections;   /* lower-case section -> GHashTable of lower-case key -> value */
    GHashTable *bitmaps;    /* resource name -> Bitmap */
};

int dpi_px(int value, int dpi)
{
    return floor_div(value * dpi + 48, 96);
}

void stretch(cairo_t *cr, cairo_surface_t *surface, Rect source, Rect dest, gboolean smooth)
{
    cairo_surface_t *piece = cairo_surface_create_for_rectangle(surface, source.x, source.y, source.w, source.h);
    cairo_save(cr);
    cairo_translate(cr, dest.x, dest.y);
    cairo_scale(cr, (double)dest.w / source.w, (double)dest.h / source.h);
    cairo_set_source_surface(cr, piece, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), smooth ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_PAD);
    cairo_rectangle(cr, 0, 0, source.w, source.h);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_surface_destroy(piece);
}

Luna *luna_open(const char *path, char **problem)
{
    Resources *resources = res_open(path);
    gsize size;
    const guint8 *data = resources ? res_find_in(resources, RES_TEXT("TEXTFILE"), RES_TEXT(INI), 0, &size) : NULL;

    *problem = NULL;
    if (!data) {
        *problem = resources ? g_strdup_printf("%s: no %s", path, INI) : g_strdup_printf("%s: no theme file", path);
        res_free(resources);
        return NULL;
    }
    /* UTF-16 with its byte order mark. */
    char *text = g_convert((const char *)data, size, "UTF-8", "UTF-16", NULL, NULL, NULL);
    if (!text) {
        *problem = g_strdup_printf("%s: %s is no text", path, INI);
        res_free(resources);
        return NULL;
    }
    Luna *luna = g_new0(Luna, 1);
    luna->path = g_strdup(path);
    luna->resources = resources;
    luna->sections = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_hash_table_destroy);
    luna->bitmaps = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char **lines = g_strsplit_set(text, "\r\n", -1);
    GHashTable *current = NULL;
    for (char **line = lines; *line; line++) {
        char *comment = strchr(*line, ';');
        if (comment)
            *comment = 0;
        g_strstrip(*line);
        size_t length = strlen(*line);
        if (length >= 2 && (*line)[0] == '[' && (*line)[length - 1] == ']') {
            char *name = g_utf8_strdown(*line + 1, length - 2);
            current = g_hash_table_lookup(luna->sections, name);
            if (!current) {
                current = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
                g_hash_table_insert(luna->sections, name, current);
            } else
                g_free(name);
        } else if (current && strchr(*line, '=')) {
            char *equals = strchr(*line, '='), *key = g_strndup(*line, equals - *line);
            char *lower = g_utf8_strdown(g_strstrip(key), -1);
            g_hash_table_replace(current, lower, g_strdup(g_strstrip(equals + 1)));
            g_free(key);
        }
    }
    g_strfreev(lines);
    g_free(text);
    return luna;
}

const char *luna_missing(const Luna *luna)
{
    return luna->missing;
}

static void miss(Luna *luna, const char *format, ...) G_GNUC_PRINTF(2, 3);
static void miss(Luna *luna, const char *format, ...)
{
    va_list arguments;
    if (luna->missing)
        return;
    va_start(arguments, format);
    char *what = g_strdup_vprintf(format, arguments);
    va_end(arguments);
    luna->missing = g_strdup_printf("%s: %s", luna->path, what);
    g_free(what);
}

static const char *value(Luna *luna, const char *section, const char *key)
{
    char *s = g_utf8_strdown(section, -1), *k = g_utf8_strdown(key, -1);
    GHashTable *keys = g_hash_table_lookup(luna->sections, s);
    const char *found = keys ? g_hash_table_lookup(keys, k) : NULL;
    g_free(s);
    g_free(k);
    if (!found)
        miss(luna, "no [%s] %s in %s", section, key, INI);
    return found;
}

/* COUNT numbers of [SECTION] KEY, separated by commas or by spaces. */
static gboolean numbers(Luna *luna, const char *section, const char *key, int count, int *out)
{
    const char *text = value(luna, section, key);
    if (!text)
        return FALSE;
    char **parts = strchr(text, ',') ? g_strsplit(text, ",", -1) : g_strsplit_set(text, " \t", -1);
    int found = 0;
    gboolean ok = TRUE;
    for (char **part = parts; *part && ok; part++) {
        char *end, *word = g_strstrip(*part);
        if (!*word) {
            ok = strchr(text, ',') == NULL;   /* an empty field between commas is no number */
            continue;
        }
        long number = strtol(word, &end, 10);
        if (*end || found >= count)
            ok = FALSE;
        else
            out[found++] = (int)number;
    }
    g_strfreev(parts);
    if (!ok || found != count) {
        miss(luna, "[%s] %s is not %d numbers: '%s'", section, key, count, text);
        return FALSE;
    }
    return TRUE;
}

void luna_color(Luna *luna, const char *section, const char *key, double rgb[3])
{
    int n[3] = {0, 0, 0};
    numbers(luna, section, key, 3, n);
    for (int i = 0; i < 3; i++)
        rgb[i] = n[i] / 255.0;
}

/* The bitmap a section names: "Blue\button.bmp" is BLUE_BUTTON_BMP. */
static Bitmap *bitmap(Luna *luna, const char *section, const char *key)
{
    const char *file = value(luna, section, key);
    if (!file)
        return NULL;
    char *name = g_ascii_strup(file, -1);
    for (char *c = name; *c; c++)
        if (*c == '\\' || *c == '.')
            *c = '_';
    Bitmap *found = g_hash_table_lookup(luna->bitmaps, name);
    if (!found) {
        gsize size;
        const guint8 *data = res_find_in(luna->resources, RES_NUMBER(RT_BITMAP), RES_TEXT(name), 0, &size);
        /* 32 bits per pixel have their alpha; others leave magenta out. */
        gboolean alpha = data && size >= 16 && data[14] == 32 && data[15] == 0;
        found = data ? bitmap_decode(data, size, alpha ? KEY_NONE : KEY_MAGENTA, alpha, FALSE) : NULL;
        if (!found) {
            miss(luna, "no bitmap %s ([%s] %s)", name, section, key);
            g_free(name);
            return NULL;
        }
        g_hash_table_insert(luna->bitmaps, name, found);
    } else
        g_free(name);
    return found;
}

/* The bitmap, the top and the height of state INDEX; the states are one above the other. */
static Bitmap *state(Luna *luna, const char *section, int index, const char *key, int *top, int *height)
{
    Bitmap *image = bitmap(luna, section, key);
    int count;
    if (!image || !numbers(luna, section, "ImageCount", 1, &count) || count < 1)
        return NULL;
    *height = image->height / count;
    *top = MIN(index, count - 1) * *height;
    return image;
}

static const char *present(Luna *luna, const char *section, const char *key);

gboolean luna_part(Luna *luna, cairo_t *cr, const char *section, int index, Rect rect, int dpi)
{
    int top_of_state, sh, m[4];
    /* A part with one bitmap per resolution (the check box) names them ImageFile1 and on. */
    const char *key = !present(luna, section, "ImageFile") && present(luna, section, "ImageFile1") ? "ImageFile1"
                                                                                           : "ImageFile";
    Bitmap *image = state(luna, section, index, key, &top_of_state, &sh);
    if (!image)
        return FALSE;
    if (!present(luna, section, "SizingMargins"))
        m[0] = m[1] = m[2] = m[3] = 0, rect.w = image->width, rect.h = sh;
    else if (!numbers(luna, section, "SizingMargins", 4, m))
        return FALSE;
    int left = m[0], right = m[1], top = m[2], bottom = m[3], sw = image->width;
    int l = dpi_px(left, dpi), r = dpi_px(right, dpi), t = dpi_px(top, dpi), b = dpi_px(bottom, dpi);
    int columns[3][4] = {{0, left, rect.x, l}, {left, sw - left - right, rect.x + l, rect.w - l - r},
                         {sw - right, right, rect.x + rect.w - r, r}};
    int rows[3][4] = {{0, top, rect.y, t}, {top, sh - top - bottom, rect.y + t, rect.h - t - b},
                      {sh - bottom, bottom, rect.y + rect.h - b, b}};
    for (int c = 0; c < 3; c++)
        for (int row = 0; row < 3; row++) {
            if (columns[c][1] <= 0 || rows[row][1] <= 0 || columns[c][3] <= 0 || rows[row][3] <= 0)
                continue;
            stretch(cr, image->surface, (Rect){columns[c][0], top_of_state + rows[row][0], columns[c][1], rows[row][1]},
                    (Rect){columns[c][2], rows[row][2], columns[c][3], rows[row][3]}, FALSE);
        }
    return TRUE;
}

static const char *present(Luna *luna, const char *section, const char *key)
{
    char *s = g_utf8_strdown(section, -1), *k = g_utf8_strdown(key, -1);
    GHashTable *keys = g_hash_table_lookup(luna->sections, s);
    const char *found = keys ? g_hash_table_lookup(keys, k) : NULL;
    g_free(s);
    g_free(k);
    return found;
}

gboolean luna_try_color(Luna *luna, const char *section, const char *key, double rgb[3])
{
    if (!present(luna, section, key))
        return FALSE;
    luna_color(luna, section, key, rgb);
    return TRUE;
}

gboolean luna_glyph(Luna *luna, cairo_t *cr, const char *section, int index, Rect rect, int dpi)
{
    int top, height;
    const char *key = present(luna, section, "GlyphImageFile") ? "GlyphImageFile"
                      : present(luna, section, "GlyphImageFile1") ? "GlyphImageFile1" : NULL;
    Bitmap *image = key ? state(luna, section, index, key, &top, &height) : NULL;
    if (!image)
        return FALSE;
    int w = dpi_px(image->width, dpi), h = dpi_px(height, dpi);
    stretch(cr, image->surface, (Rect){0, top, image->width, height},
            (Rect){rect.x + floor_div(rect.w - w, 2), rect.y + floor_div(rect.h - h, 2), w, h}, FALSE);
    return TRUE;
}
