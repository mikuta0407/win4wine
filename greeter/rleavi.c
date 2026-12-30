/* Read Windows' 8-bit AVI animations (rleavi.h), as Microsoft documents the format:
 * "AVI RIFF File Reference" and "Bitmap Compression" (BI_RLE8). */
#include "rleavi.h"

#include <string.h>

enum { MOST_FRAMES = 1000, LARGEST = 2048 };

typedef struct {
    RleAvi *avi;
    guint32 palette[256];
    guint8 *pixels;         /* bottom-up, STRIDE bytes a line */
    int stride;
    gboolean encoded;
    guint8 clear;           /* the transparent colour */
} Reader;

static guint32 le32(const guint8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (guint32)p[3] << 24;
}

static void put(Reader *r, int x, int y, guint8 value)
{
    if (x >= 0 && x < r->avi->width && y >= 0 && y < r->avi->height)
        r->pixels[y * r->stride + x] = value;
}

/* A frame holds what changed since the one before. */
static void decode(Reader *r, const guint8 *p, const guint8 *end)
{
    int x = 0, y = 0;
    while (end - p >= 2) {
        int count = p[0], value = p[1];
        p += 2;
        if (count) {
            while (count--)
                put(r, x++, y, value);
        } else if (value == 0)
            x = 0, y++;
        else if (value == 1)
            return;
        else if (value == 2) {
            if (end - p < 2)
                return;
            x += p[0], y += p[1];
            p += 2;
        } else {
            if (end - p < value)
                return;
            for (int i = 0; i < value; i++)
                put(r, x++, y, p[i]);
            p += MIN(end - p, value + (value & 1));
        }
    }
}

static void add_frame(Reader *r)
{
    RleAvi *a = r->avi;
    if (a->count >= MOST_FRAMES)
        return;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, a->width, a->height);
    guint8 *data = cairo_image_surface_get_data(surface);
    if (!data) {
        cairo_surface_destroy(surface);
        return;
    }
    if (!a->count)
        r->clear = r->pixels[(a->height - 1) * r->stride];
    for (int y = 0; y < a->height; y++) {
        guint32 *line = (guint32 *)(void *)(data + y * cairo_image_surface_get_stride(surface));
        const guint8 *from = r->pixels + (a->height - 1 - y) * r->stride;
        for (int x = 0; x < a->width; x++)
            line[x] = from[x] == r->clear ? 0 : 0xff000000 | r->palette[from[x]];
    }
    cairo_surface_mark_dirty(surface);
    a->frames = g_renew(cairo_surface_t *, a->frames, a->count + 1);
    a->frames[a->count++] = surface;
}

static gboolean format(Reader *r, const guint8 *p, guint32 size)
{
    if (size < 40 || le32(p) < 40 || le32(p) > size)
        return FALSE;
    int width = (int)le32(p + 4), height = (int)le32(p + 8);
    guint32 compression = le32(p + 16), colors = le32(p + 32), at = le32(p);
    if (width <= 0 || width > LARGEST || height <= 0 || height > LARGEST || (p[14] | p[15] << 8) != 8 ||
        compression > 1 || r->pixels)
        return FALSE;
    if (!colors || colors > 256)
        colors = 256;
    for (guint32 i = 0; i < colors && at + 4 * i + 4 <= size; i++)
        r->palette[i] = le32(p + at + 4 * i) & 0xffffff;
    r->avi->width = width, r->avi->height = height;
    r->encoded = compression == 1;
    r->stride = (width + 3) & ~3;
    r->pixels = g_malloc0((gsize)r->stride * height);
    return TRUE;
}

static gboolean walk(Reader *r, const guint8 *p, const guint8 *end)
{
    while (end - p >= 8) {
        guint32 size = le32(p + 4);
        const guint8 *data = p + 8;
        if (size > (gsize)(end - data))
            size = (guint32)(end - data);
        if (!memcmp(p, "LIST", 4) && size >= 4) {
            if (!walk(r, data + 4, data + size))
                return FALSE;
        } else if (!memcmp(p, "avih", 4) && size >= 4)
            r->avi->frame_ms = (int)CLAMP(le32(data) / 1000, 10, 1000);
        else if (!memcmp(p, "strf", 4)) {
            if (!format(r, data, size))
                return FALSE;
        } else if (r->pixels && (!memcmp(p, "00dc", 4) || !memcmp(p, "00db", 4))) {
            if (r->encoded)
                decode(r, data, data + size);
            else
                memcpy(r->pixels, data, MIN(size, (gsize)r->stride * r->avi->height));
            add_frame(r);
        }
        if (size + (size & 1) >= (gsize)(end - data))
            break;
        p = data + size + (size & 1);
    }
    return TRUE;
}

RleAvi *rle_avi_read(const guint8 *data, gsize size)
{
    Reader r = {.avi = g_new0(RleAvi, 1)};
    gboolean fine = data && size > 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "AVI ", 4) &&
                    walk(&r, data + 12, data + size) && r.avi->count;
    g_free(r.pixels);
    if (!fine) {
        rle_avi_free(r.avi);
        return NULL;
    }
    if (!r.avi->frame_ms)
        r.avi->frame_ms = 100;
    return r.avi;
}

void rle_avi_free(RleAvi *a)
{
    for (int i = 0; i < a->count; i++)
        cairo_surface_destroy(a->frames[i]);
    g_free(a->frames);
    g_free(a);
}
