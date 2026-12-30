/* The resources of a PE file: a visual style's text and images, and icons.
 * They are read at run time from the shell's own files, which stay on this
 * machine. Nothing of them is in this repository. */
#include "look.h"
#include <string.h>

guint32 u8at(Bytes b, gint64 at)
{
    return at >= 0 && (guint64)at < b.size ? b.data[at] : 0;
}

guint32 u16at(Bytes b, gint64 at)
{
    return u8at(b, at) | u8at(b, at + 1) << 8;
}

guint32 u32at(Bytes b, gint64 at)
{
    return u16at(b, at) | u16at(b, at + 2) << 16;
}

bool module_open(Module *m, const char *path)
{
    memset(m, 0, sizeof(*m));
    m->map = path && *path ? g_mapped_file_new(path, FALSE, NULL) : NULL;
    if (!m->map)
        return false;
    m->file = (Bytes){ (const guint8 *)g_mapped_file_get_contents(m->map), g_mapped_file_get_length(m->map) };
    const Bytes f = m->file;
    const gint64 pe = u32at(f, 0x3c), optional = pe + 24, sections = optional + u16at(f, pe + 20);
    if (u16at(f, 0) == 0x5a4d && u32at(f, pe) == 0x4550) {
        const guint32 resources = u32at(f, optional + (u16at(f, optional) == 0x20b ? 112 : 96) + 16);
        for (guint32 i = 0; resources && i < u16at(f, pe + 6); i++) {
            const gint64 s = sections + i * 40;
            const guint32 start = u32at(f, s + 12), length = MAX(u32at(f, s + 8), u32at(f, s + 16));
            if (resources >= start && resources - start < length) {
                m->base = (gsize)u32at(f, s + 20) + (resources - start);
                m->address = resources;
            }
        }
    }
    if (m->base)
        return true;
    module_close(m);
    return false;
}

void module_close(Module *m)
{
    if (m->map)
        g_mapped_file_unref(m->map);
    memset(m, 0, sizeof(*m));
}

static bool same_name(Bytes f, gint64 at, const char *name)
{
    const guint32 length = u16at(f, at);
    if (length != strlen(name))
        return false;
    for (guint32 i = 0; i < length; i++) {
        const guint32 c = u16at(f, at + 2 + 2 * (gint64)i);
        if (c > 127 || g_ascii_tolower((char)c) != g_ascii_tolower(name[i]))
            return false;
    }
    return true;
}

/* The entry of the directory at DIRECTORY (any for the number -1), or 0. */
static guint32 entry(const Module *m, guint32 directory, const char *name, int number)
{
    const Bytes f = m->file;
    const gint64 at = (gint64)m->base + directory;
    const guint32 named = u16at(f, at + 12), count = named + u16at(f, at + 14);
    for (guint32 i = 0; i < count && i < 8192; i++) {
        const guint32 id = u32at(f, at + 16 + i * 8), value = u32at(f, at + 20 + i * 8);
        if (name ? id & 0x80000000u && same_name(f, (gint64)m->base + (id & 0x7fffffffu), name)
                 : number < 0 || (i >= named && id == (guint32)number))
            return value;
    }
    return 0;
}

Bytes module_resource(const Module *m, const char *type, int type_number, const char *name, int name_number)
{
    const guint32 sub = 0x80000000u;
    const Bytes none = { NULL, 0 };
    if (!m->base)
        return none;
    const guint32 types = entry(m, 0, type, type_number);
    const guint32 names = types & sub ? entry(m, types & ~sub, name, name_number) : 0;
    const guint32 leaf = names & sub ? entry(m, names & ~sub, NULL, -1) : 0;
    if (!leaf || leaf & sub)
        return none;
    const gint64 at = (gint64)u32at(m->file, (gint64)m->base + leaf) - m->address + (gint64)m->base;
    const gsize size = u32at(m->file, (gint64)m->base + leaf + 4);
    if (at < 0 || (guint64)at > m->file.size || size > m->file.size - (gsize)at)
        return none;
    return (Bytes){ m->file.data + at, size };
}

static void drop(void *pixels)
{
    g_free(pixels);
}

/* RT_ICON as a DIB with its mask. (The PNG images of 256 pixels are too large for a dialog.) */
/* BI_RLE4's and BI_RLE8's rows as plain ones; pixels that are left out stay 0 */
static guint8 *expanded(Bytes r, gint64 at, int bits, int width, int height, gint64 stride)
{
    guint8 *out = g_malloc0((gsize)(stride * height));
    int x = 0, y = 0;
#define PUT(index) do { \
        const guint32 i_ = (index); \
        if (x < width && y < height) { \
            if (bits == 8) out[y * stride + x] = (guint8)i_; \
            else out[y * stride + x / 2] |= (guint8)(i_ << (x & 1 ? 0 : 4)); \
        } \
        x++; } while (0)
    while ((guint64)at + 2 <= r.size && y < height) {
        const guint32 count = u8at(r, at), value = u8at(r, at + 1);
        at += 2;
        if (count) {
            for (guint32 i = 0; i < count; i++)
                PUT(bits == 8 ? value : i & 1 ? value & 15 : value >> 4);
        } else if (value == 0) { /* the end of the row */
            x = 0;
            y++;
        } else if (value == 1) { /* of the bitmap */
            break;
        } else if (value == 2) {
            x += (int)u8at(r, at);
            y += (int)u8at(r, at + 1);
            at += 2;
        } else {
            for (guint32 i = 0; i < value; i++) {
                const guint32 b = u8at(r, at + (bits == 8 ? i : i / 2));
                PUT(bits == 8 ? b : i & 1 ? b & 15 : b >> 4);
            }
            at += ((bits == 8 ? value : (value + 1) / 2) + 1) / 2 * 2;
        }
    }
#undef PUT
    return out;
}

/* A bitmap in memory. An icon's has its mask below it; in another one of a few
 * colors, the first pixel's color is the transparent one. */
static cairo_surface_t *dib_image(Bytes r, bool icon)
{
    const gint64 header = u32at(r, 0);
    const int width = (int)u32at(r, 4), height = (int)u32at(r, 8) / (icon ? 2 : 1), bits = (int)u16at(r, 14);
    if (header != 40 || width <= 0 || width > 1024 || height <= 0 || height > 256 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
        return NULL;
    const int used = (int)u32at(r, 32), colors = bits <= 8 ? (used > 0 && used <= 256 ? used : 1 << bits) : 0;
    const gint64 stride = (width * bits + 31) / 32 * 4, mask_stride = (width + 31) / 32 * 4;
    gint64 pixels = header + colors * 4;
    const gint64 mask = pixels + stride * height;
    const guint32 compression = u32at(r, 16);
    if ((guint64)pixels > r.size || compression > 2 || (compression && (icon || bits != (compression == 1 ? 8 : 4))) ||
        (!compression && (guint64)mask > r.size))
        return NULL;
    guint8 *plain = compression ? expanded(r, pixels, bits, width, height, stride) : NULL;
    const Bytes rows = plain ? (Bytes){ plain, (gsize)(stride * height) } : r;
    if (plain)
        pixels = 0;
    guint32 *out = g_new0(guint32, (gsize)width * height), clear = 0;
    for (int y = 0; y < height; y++) {
        const gint64 row = pixels + (height - 1 - y) * stride, mask_row = mask + (height - 1 - y) * mask_stride;
        for (int x = 0; x < width; x++) {
            guint32 c;
            if (bits <= 8) {
                const guint32 index = u8at(rows, row + x * bits / 8) >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
                c = u32at(r, header + index * 4) & 0xffffff;
            } else {
                c = bits == 32 ? u32at(rows, row + x * 4) : u16at(rows, row + x * 3) | u8at(rows, row + x * 3 + 2) << 16;
            }
            if (!icon) {
                if (!x && !y)
                    clear = c;
                if (bits == 24 || (bits <= 8 && c != clear))
                    c |= 0xff000000u;
            } else if (!(bits == 32 && c >> 24) && !(u8at(r, mask_row + x / 8) >> (7 - x % 8) & 1)) {
                c |= 0xff000000u;
            }
            const guint32 a = c >> 24;
            out[y * width + x] = a << 24 | (c >> 16 & 255) * a / 255 << 16 | (c >> 8 & 255) * a / 255 << 8 | (c & 255) * a / 255;
        }
    }
    g_free(plain);
    static cairo_user_data_key_t key;
    cairo_surface_t *s = cairo_image_surface_create_for_data((unsigned char *)out, CAIRO_FORMAT_ARGB32, width, height, width * 4);
    cairo_surface_set_user_data(s, &key, out, drop);
    return s;
}

cairo_surface_t *module_bitmap(const Module *m, int id)
{
    return dib_image(module_resource(m, NULL, 2 /* RT_BITMAP */, NULL, id), false);
}

cairo_surface_t *module_icon(const Module *m, int id, int size)
{
    const Bytes group = module_resource(m, NULL, 14 /* RT_GROUP_ICON */, NULL, id);
    cairo_surface_t *best = NULL;
    int best_width = 0, best_bits = 0;
    for (guint32 i = 0; i < u16at(group, 4); i++) {
        const gint64 at = 6 + i * 14;
        const int width = (int)u8at(group, at) ? (int)u8at(group, at) : 256, bits = (int)u16at(group, at + 6);
        const bool nearer = !best || (width == best_width ? bits > best_bits
                                      : best_width == size ? false
                                      : width == size ? true
                                      : best_width < size ? width > best_width : width > size && width < best_width);
        if (!nearer)
            continue;
        cairo_surface_t *image = dib_image(module_resource(m, NULL, 3 /* RT_ICON */, NULL, (int)u16at(group, at + 12)), true);
        if (!image)
            continue;
        if (best)
            cairo_surface_destroy(best);
        best = image;
        best_width = width;
        best_bits = bits;
    }
    return best;
}
