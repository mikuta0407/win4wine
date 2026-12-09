/* GdkPixbuf's pictures for cairo (pixbuf.h). */
#include "pixbuf.h"

#include <stdlib.h>
#include <string.h>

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

GdkPixbuf *pixbuf_load(const guint8 *data, gsize size)
{
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    GdkPixbuf *pixbuf = NULL;
    if (data && gdk_pixbuf_loader_write(loader, data, size, NULL) && gdk_pixbuf_loader_close(loader, NULL))
        pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
    else
        gdk_pixbuf_loader_close(loader, NULL);
    if (pixbuf)
        g_object_ref(pixbuf);
    g_object_unref(loader);
    return pixbuf;
}

GdkPixbuf *pixbuf_icon(const Resources *resources, guint32 number, int size)
{
    gsize group_size, data_size;
    const guint8 *group = res_find(resources, RT_GROUP_ICON, number, &group_size), *best = NULL, *data;
    if (!group || group_size < 6)
        return NULL;
    int count = group[4] | group[5] << 8;
    for (int i = 0; i < count && 6 + 14 * (gsize)(i + 1) <= group_size; i++) {
        const guint8 *e = group + 6 + 14 * i;
        if (!best) {
            best = e;
            continue;
        }
        int distance = abs((e[0] ? e[0] : 256) - size), best_distance = abs((best[0] ? best[0] : 256) - size);
        int bits = e[6] | e[7] << 8, best_bits = best[6] | best[7] << 8;
        if (distance < best_distance || (distance == best_distance && bits > best_bits))
            best = e;
    }
    if (!best || !(data = res_find(resources, RT_ICON, best[12] | best[13] << 8, &data_size)))
        return NULL;
    GByteArray *file = g_byte_array_new();
    if (data_size < 4 || memcmp(data, "\x89PNG", 4)) {
        /* An icon file of this one image (an image of 256 is a PNG of its own). */
        guint8 header[22] = {0, 0, 1, 0, 1, 0};
        guint32 length = GUINT32_TO_LE((guint32)data_size), offset = GUINT32_TO_LE(22);
        memcpy(header + 6, best, 8);
        memcpy(header + 14, &length, 4);
        memcpy(header + 18, &offset, 4);
        g_byte_array_append(file, header, 22);
    }
    g_byte_array_append(file, data, data_size);
    GdkPixbuf *pixbuf = pixbuf_load(file->data, file->len);
    g_byte_array_free(file, TRUE);
    return pixbuf;
}
