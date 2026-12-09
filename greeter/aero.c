/* Windows 7's aero.msstyles for cairo (aero.h).
 *
 * A format 4 theme has no ini text (Wine patch 0113 reads the same): VMAP
 * names the variants, CMAP the classes, and a VARIANT resource holds the
 * properties as records of property id, type, class (an index into CMAP),
 * part, state, a resource id and the size of the data that follows, padded to
 * eight bytes. With a resource id nothing follows; for an image file it names
 * an IMAGE resource, a PNG whose colors already have the alpha multiplied in. */
#include "aero.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <string.h>

#include "luna.h"

/* Property ids and types (vssym32.h) */
enum { IMAGECOUNT = 2401, IMAGEFILE = 3001, SIZINGMARGINS = 3601, TMT_FILENAME = 206 };

typedef struct {
    gboolean file;   /* an IMAGE resource's number, in NUMBERS[0] */
    int count;       /* 0: a value that is no list of numbers */
    int *numbers;
} Property;

struct Aero {
    char *path, *missing;
    Resources *resources;
    GHashTable *properties;   /* "class part state id" -> Property */
    GHashTable *images;       /* number -> surface */
};

static gint32 le32(const guint8 *p)
{
    return (gint32)(p[0] | p[1] << 8 | p[2] << 16 | (guint32)p[3] << 24);
}

static char *key_of(const char *class_name, int part, int state, int id)
{
    return g_strdup_printf("%s %d %d %d", class_name, part, state, id);
}

/* The first VARIANT resource's name, as VMAP lists it, in upper case; or NULL. */
static char *first_variant(Resources *resources)
{
    gsize size;
    const guint8 *vmap = res_find_in(resources, RES_TEXT("VMAP"), RES_TEXT("VMAP"), 0, &size);
    if (!vmap || size < 4)
        return NULL;
    guint32 count = (guint32)le32(vmap);
    if (4 + 2 * (gsize)count > size)
        return NULL;
    char *name = g_convert((const char *)vmap + 4, 2 * count, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    if (!name)
        return NULL;
    char *upper = g_utf8_strup(name, -1);   /* it ends at the first NUL already */
    g_free(name);
    return upper;
}

Aero *aero_open(const char *path, char **problem)
{
    Resources *resources = res_open(path);
    char *variant = resources ? first_variant(resources) : NULL;
    gsize cmap_size = 0, size = 0;
    const guint8 *cmap = variant ? res_find_in(resources, RES_TEXT("CMAP"), RES_TEXT("CMAP"), 0, &cmap_size) : NULL;
    const guint8 *data = variant ? res_find_in(resources, RES_TEXT("VARIANT"), RES_TEXT(variant), 0, &size) : NULL;

    *problem = NULL;
    if (!cmap || !data) {
        *problem = !resources ? g_strdup_printf("%s: no theme file", path)
                   : !variant ? g_strdup_printf("%s: no VMAP", path)
                              : g_strdup_printf("%s: no CMAP or VARIANT %s", path, variant);
        g_free(variant);
        res_free(resources);
        return NULL;
    }
    g_free(variant);
    /* The classes: the names between the NULs, without the empty ones. */
    GPtrArray *classes = g_ptr_array_new_with_free_func(g_free);
    for (gsize start = 0, at = 0; at + 2 <= cmap_size + 2; at += 2) {
        gboolean end = at + 2 > cmap_size || (cmap[at] == 0 && cmap[at + 1] == 0);
        if (!end)
            continue;
        if (at > start) {
            char *name = g_convert((const char *)cmap + start, at - start, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
            if (name && *name)
                g_ptr_array_add(classes, g_utf8_strdown(name, -1));
            g_free(name);
        }
        start = at + 2;
    }
    Aero *aero = g_new0(Aero, 1);
    aero->path = g_strdup(path);
    aero->resources = resources;
    aero->properties = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    aero->images = g_hash_table_new(g_direct_hash, g_direct_equal);
    for (gsize offset = 0; offset + 32 <= size;) {
        const guint8 *record = data + offset;
        int id = le32(record), kind = le32(record + 4), index = le32(record + 8), part = le32(record + 12),
            state = le32(record + 16), resource = le32(record + 20), length = le32(record + 28);
        const guint8 *value = record + 32;
        offset += 32 + (resource || length < 0 ? 0 : ((gsize)length + 7) & ~(gsize)7);
        if (index < 0 || (guint)index >= classes->len)
            continue;
        Property *property = g_new0(Property, 1);
        if (resource) {
            if (kind == TMT_FILENAME) {
                property->file = TRUE;
                property->count = 1;
                property->numbers = g_new(int, 1);
                property->numbers[0] = resource;
            }
        } else if (length >= 0 && length % 4 == 0 && value + length <= data + size) {
            property->count = length / 4;
            property->numbers = g_new(int, property->count ? property->count : 1);
            for (int i = 0; i < property->count; i++)
                property->numbers[i] = le32(value + 4 * i);
        }
        g_hash_table_replace(aero->properties, key_of(classes->pdata[index], part, state, id), property);
    }
    g_ptr_array_free(classes, TRUE);
    return aero;
}

const char *aero_missing(const Aero *aero)
{
    return aero->missing;
}

/* A property of the state, else of the part, else of the class; an
 * application's class ("Explorer::ListView") takes what it lacks from the class
 * of the same name, and every class from globals. NULL when none has it. */
static const Property *value(Aero *aero, const char *class_name, int part, int state, int id)
{
    char *lower = g_utf8_strdown(class_name, -1);
    const char *names[3] = {lower, strstr(lower, "::") ? strstr(lower, "::") + 2 : NULL, "globals"};
    const Property *found = NULL;
    gboolean have = FALSE;
    for (int n = 0; n < 3 && !have; n++) {
        if (!names[n])
            continue;
        int keys[3][2] = {{part, state}, {part, 0}, {0, 0}};
        for (int k = 0; k < 3 && !have; k++) {
            char *key = key_of(names[n], keys[k][0], keys[k][1], id);
            have = g_hash_table_lookup_extended(aero->properties, key, NULL, (gpointer *)&found);
            g_free(key);
        }
    }
    g_free(lower);
    return have ? found : NULL;
}

/* The property's numbers: COUNT of them into OUT, or the FALLBACK ones when it is not there. */
static void numbers(Aero *aero, const char *class_name, int part, int state, int id, int count, int *out,
                    const int *fallback)
{
    const Property *property = value(aero, class_name, part, state, id);
    for (int i = 0; i < count; i++)
        out[i] = property && i < property->count ? property->numbers[i] : fallback[i];
}

/* IMAGE NUMBER as a cairo surface, its colors as they are (premultiplied). */
static cairo_surface_t *image(Aero *aero, int number)
{
    cairo_surface_t *surface = g_hash_table_lookup(aero->images, GINT_TO_POINTER(number));
    gsize size;
    const guint8 *data;
    if (surface)
        return surface;
    data = res_find_in(aero->resources, RES_TEXT("IMAGE"), RES_NUMBER(number), 0, &size);
    GdkPixbufLoader *loader = data ? gdk_pixbuf_loader_new() : NULL;
    GdkPixbuf *pixbuf = NULL;
    if (loader && gdk_pixbuf_loader_write(loader, data, size, NULL) && gdk_pixbuf_loader_close(loader, NULL))
        pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pixbuf) {
        if (!aero->missing)
            aero->missing = g_strdup_printf("%s: no IMAGE %d", aero->path, number);
        if (loader)
            g_object_unref(loader);
        return NULL;
    }
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    int stride = gdk_pixbuf_get_rowstride(pixbuf), channels = gdk_pixbuf_get_n_channels(pixbuf);
    const guint8 *pixels = gdk_pixbuf_read_pixels(pixbuf);
    surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    guint8 *out = cairo_image_surface_get_data(surface);
    int row = cairo_image_surface_get_stride(surface);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            const guint8 *p = pixels + y * stride + x * channels;
            guint8 *o = out + y * row + 4 * x;
            o[0] = p[2], o[1] = p[1], o[2] = p[0], o[3] = channels == 4 ? p[3] : 255;
        }
    cairo_surface_mark_dirty(surface);
    g_object_unref(loader);
    g_hash_table_insert(aero->images, GINT_TO_POINTER(number), surface);
    return surface;
}

void aero_glyph(Aero *aero, cairo_t *cr, const char *class_name, int part, int state, Rect rect, int dpi)
{
    /* Windows 7's CloseButton keeps its glyphs in ImageFile1 to 3 (the image
     * file's properties after the first), for 96, 120 and 144 DPI and more. */
    int files[3], found = 0, count, one = 1;
    for (int n = 1; n <= 3; n++) {
        const Property *property = value(aero, class_name, part, state, IMAGEFILE + n);
        if (property && property->count && property->numbers[0])
            files[found++] = property->numbers[0];
    }
    if (!found)
        return;
    cairo_surface_t *picture = image(aero, files[MIN(found - 1, dpi < 120 ? 0 : dpi < 144 ? 1 : 2)]);
    if (!picture)
        return;
    numbers(aero, class_name, part, state, IMAGECOUNT, 1, &count, &one);
    int width = cairo_image_surface_get_width(picture), height = cairo_image_surface_get_height(picture) / count;
    stretch(cr, picture, (Rect){0, (MIN(MAX(state, 1), count) - 1) * height, width, height},
            (Rect){rect.x + floor_div(rect.w - width, 2), rect.y + floor_div(rect.h - height, 2), width, height}, FALSE);
}

void aero_part(Aero *aero, cairo_t *cr, const char *class_name, int part, int state, Rect rect, int dpi)
{
    const Property *file = value(aero, class_name, part, state, IMAGEFILE);
    static const int none[4] = {0, 0, 0, 0};
    int count, one = 1, m[4];
    if (!file || !file->file) {
        if (!aero->missing)
            aero->missing = g_strdup_printf("%s: no property %d of %s %d %d", aero->path, IMAGEFILE, class_name, part,
                                            state);
        return;
    }
    cairo_surface_t *picture = image(aero, file->numbers[0]);
    if (!picture)
        return;
    numbers(aero, class_name, part, state, IMAGECOUNT, 1, &count, &one);
    numbers(aero, class_name, part, state, SIZINGMARGINS, 4, m, none);
    int left = m[0], right = m[1], top = m[2], bottom = m[3];
    int sw = cairo_image_surface_get_width(picture), sh = cairo_image_surface_get_height(picture) / count;
    int top_of_state = (MIN(MAX(state, 1), count) - 1) * sh;
    int l = dpi_px(left, dpi), r = dpi_px(right, dpi), t = dpi_px(top, dpi), b = dpi_px(bottom, dpi);
    int columns[3][4] = {{0, left, rect.x, l}, {left, sw - left - right, rect.x + l, rect.w - l - r},
                         {sw - right, right, rect.x + rect.w - r, r}};
    int rows[3][4] = {{0, top, rect.y, t}, {top, sh - top - bottom, rect.y + t, rect.h - t - b},
                      {sh - bottom, bottom, rect.y + rect.h - b, b}};
    for (int c = 0; c < 3; c++)
        for (int row = 0; row < 3; row++) {
            if (columns[c][1] <= 0 || rows[row][1] <= 0 || columns[c][3] <= 0 || rows[row][3] <= 0)
                continue;
            stretch(cr, picture, (Rect){columns[c][0], top_of_state + rows[row][0], columns[c][1], rows[row][1]},
                    (Rect){columns[c][2], rows[row][2], columns[c][3], rows[row][3]}, FALSE);
        }
}

cairo_surface_t *pixbuf_surface(GdkPixbuf *pixbuf)
{
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    int stride = gdk_pixbuf_get_rowstride(pixbuf), channels = gdk_pixbuf_get_n_channels(pixbuf);
    const guint8 *pixels = gdk_pixbuf_read_pixels(pixbuf);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    guint8 *out = cairo_image_surface_get_data(surface);
    int row = cairo_image_surface_get_stride(surface);

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            const guint8 *p = pixels + y * stride + x * channels;
            guint8 alpha = channels == 4 ? p[3] : 255, *o = out + y * row + 4 * x;
            /* cairo's rounding of premultiplication, as Gdk does it */
            unsigned t;
            t = p[2] * alpha + 0x80, o[0] = (t + (t >> 8)) >> 8;
            t = p[1] * alpha + 0x80, o[1] = (t + (t >> 8)) >> 8;
            t = p[0] * alpha + 0x80, o[2] = (t + (t >> 8)) >> 8;
            o[3] = alpha;
        }
    cairo_surface_mark_dirty(surface);
    return surface;
}
