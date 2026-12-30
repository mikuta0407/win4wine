/* Make an X cursor theme from the cursors in the user's XP user32.dll.
 *
 *   cursor-theme USER32.DLL THEME_DIRECTORY [--reactos]
 *   cursor-theme --win7 USER32.DLL CURSORS_DIRECTORY THEME_DIRECTORY
 *
 * With --reactos the user32.dll is ReactOS's: its cursors get no shadow, as in
 * ReactOS and Windows 2000 (NT 3.51's winsrv.dll, which has them by their
 * OCR_ numbers, is read too). With --win7 the cursors are Windows 7's Aero
 * scheme: the .cur and .ani files of its Windows\Cursors (w4w extract-win7),
 * with the I-beam and the crosshair, which the scheme leaves to user32, from
 * Windows 7's user32.dll. Their images carry their own soft shadow in their
 * alpha; the animated ones (busy, working) become animated X cursors.
 *
 * Wine shows Windows' standard cursors through the X cursor theme (winex11
 * maps them to names such as left_ptr), Linux applications and the greeter
 * use the theme too; with this theme they all show XP's cursors. XP draws a
 * shadow under the cursor; it is put into the images (measured on the
 * reference XP). Pixels that XP inverts are drawn black, which X cursors can
 * show. Only the resources are read (greeter/res.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/cursor-theme. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "res.h"

enum { RT_CURSOR = 1, RT_GROUP_CURSOR = 12 };

/* XP user32's cursor groups and the X cursor names that stand for them: the
 * names winex11 asks for (dlls/winex11.drv/mouse.c) first, then the names
 * that toolkits use (freedesktop cursor-spec and the old X names). */
static const struct {
    guint32 number;
    const char *names[10];
} NAMES[] = {
    {100, {"left_ptr", "default", "arrow", "top_left_arrow", "X_cursor", "right_ptr", "draft_large", "draft_small"}},
    {101, {"xterm", "text", "ibeam", "vertical-text"}},
    {102, {"watch", "wait"}},
    {103, {"cross", "crosshair", "tcross", "cell"}},
    {104, {"center_ptr", "up-arrow", "sb_up_arrow"}},
    {105, {"top_left_corner", "nw-resize", "se-resize", "nwse-resize", "size_fdiag", "bottom_right_corner"}},
    {106, {"top_right_corner", "ne-resize", "sw-resize", "nesw-resize", "size_bdiag", "bottom_left_corner"}},
    {107, {"h_double_arrow", "size_hor", "ew-resize", "e-resize", "w-resize", "sb_h_double_arrow", "col-resize",
           "left_side", "right_side"}},
    {108, {"v_double_arrow", "size_ver", "ns-resize", "n-resize", "s-resize", "sb_v_double_arrow", "row-resize",
           "top_side", "bottom_side"}},
    {109, {"fleur", "size_all", "move", "all-scroll", "grabbing", "dnd-move"}},
    {110, {"not-allowed", "forbidden", "no-drop", "circle", "crossed_circle", "dnd-none"}},
    {111, {"left_ptr_watch", "progress", "half-busy"}},
    {112, {"question_arrow", "help", "whats_this", "left_ptr_help"}},
    {114, {"hand2", "pointer", "pointing-hand", "hand", "hand1", "openhand", "grab"}},
};
/* XP's cursor shadow (SPI_GETCURSORSHADOW), fitted on the reference XP's
 * arrow (largest error 0.003 in alpha): the cursor's opaque shape, moved 3px
 * right and 1px down, blurred by [1, 2, 3, 2, 1] both ways and darkening by
 * 0.318 of it. */
static const int SHADOW_DX = 3, SHADOW_DY = 1, KERNEL[5] = {1, 2, 3, 2, 1};
#define SHADOW_STRENGTH 0.318
#define SIZE 40   /* the image, with room for the shadow */
/* XP's cursors above 144 DPI (SM_CXCURSOR 64): each pixel doubled, the shadow
 * as at 32 (measured at 192 DPI, largest error 0.002 in alpha). */
#define LARGE 64
#define LARGE_SIZE 72

/* Windows 7's Aero scheme (HKLM\...\Control Panel\Cursors\Default of the
 * shell-cursors component): the user32 group whose X names each file stands
 * for. The I-beam (101) and the crosshair (103) are left to user32. */
static const struct {
    guint32 number;
    const char *file;
} AERO[] = {
    {100, "aero_arrow.cur"}, {102, "aero_busy.ani"},   {104, "aero_up.cur"},      {105, "aero_nwse.cur"},
    {106, "aero_nesw.cur"},  {107, "aero_ew.cur"},     {108, "aero_ns.cur"},      {109, "aero_move.cur"},
    {110, "aero_unavail.cur"}, {111, "aero_working.ani"}, {112, "aero_helpsel.cur"}, {114, "aero_link.cur"},
};
static const char *AERO_PEN = "aero_pen.cur", *AERO_PEN_NAMES[] = {"pencil", "draft", NULL};
static const int WIN7_SIZES[] = {32, 48};

/* An image in straight alpha, RGBA bytes row by row. */
typedef struct {
    int width, height, hot_x, hot_y;
    int key;           /* the width its file or group gives it, by which it is looked up */
    guint8 *pixels;
    gboolean shaded;   /* whether XP shades it */
} Image;

static void image_free(Image *image)
{
    if (image) {
        g_free(image->pixels);
        g_free(image);
    }
}

static guint32 le32(const guint8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (guint32)p[3] << 24;
}

static guint16 le16(const guint8 *p)
{
    return p[0] | p[1] << 8;
}

static void die(const char *what)
{
    fprintf(stderr, "cursor-theme: %s\n", what);
    exit(1);
}

/* A cursor's DIB (with its hot spot): its image; NULL when it is no DIB of
 * a size this can read. Mask 1 with a colour inverts the screen, which X
 * cursors cannot do: such pixels are black with a white edge, the same as XP's
 * inversion on white, still seen on black. */
static Image *decode(int hot_x, int hot_y, const guint8 *dib, gsize size)
{
    if (size < 40)
        return NULL;
    guint32 header = le32(dib);
    int width = (gint32)le32(dib + 4), height = (gint32)le32(dib + 8) / 2;
    int bits = le16(dib + 14);
    guint32 used = le32(dib + 32);
    guint32 colors = used ? used : bits <= 8 ? 1u << bits : 0;
    if (width <= 0 || height <= 0 || width > 512 || height > 512 || (bits != 1 && bits != 4 && bits != 8 &&
                                                                       bits != 24 && bits != 32))
        return NULL;
    gsize xor_offset = header + 4 * (gsize)colors;
    gsize xor_stride = ((gsize)width * bits + 31) / 32 * 4, and_stride = ((gsize)width + 31) / 32 * 4;
    if (xor_offset + xor_stride * height + and_stride * height > size)
        return NULL;
    const guint8 *xor = dib + xor_offset, *and_mask = xor + xor_stride * height;
    Image *image = g_new0(Image, 1);
    image->width = image->key = width, image->height = height, image->hot_x = hot_x, image->hot_y = hot_y;
    image->pixels = g_new0(guint8, (gsize)width * height * 4);
    guint8 *inverted = g_new0(guint8, (gsize)width * height);
    gboolean any_invert = FALSE;
    for (int y = 0; y < height; y++) {
        const guint8 *line = xor + (height - 1 - y) * xor_stride, *mask = and_mask + (height - 1 - y) * and_stride;
        for (int x = 0; x < width; x++) {
            guint8 *p = image->pixels + ((gsize)y * width + x) * 4;
            int transparent = mask[x / 8] >> (7 - x % 8) & 1;
            guint8 rgb[3];
            if (bits == 32) {
                p[0] = line[4 * x + 2], p[1] = line[4 * x + 1], p[2] = line[4 * x], p[3] = line[4 * x + 3];
                if (!p[0] && !p[1] && !p[2] && p[3] == 254)
                    any_invert = TRUE;   /* the same value as an inverted pixel */
                continue;
            }
            if (bits == 24)
                rgb[0] = line[3 * x + 2], rgb[1] = line[3 * x + 1], rgb[2] = line[3 * x];
            else {
                int index = line[x * bits / 8] >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
                const guint8 *entry = dib + header + 4 * (gsize)index;
                if ((guint32)index < colors)
                    rgb[0] = entry[2], rgb[1] = entry[1], rgb[2] = entry[0];
                else
                    rgb[0] = rgb[1] = rgb[2] = 0;
            }
            if (transparent) {
                if (rgb[0] || rgb[1] || rgb[2]) {
                    inverted[(gsize)y * width + x] = 1;
                    any_invert = TRUE;
                    p[3] = 254;
                }
            } else
                p[0] = rgb[0], p[1] = rgb[1], p[2] = rgb[2], p[3] = 255;
        }
    }
    image->shaded = !any_invert;
    if (any_invert) {
        guint8 *edge = g_new0(guint8, (gsize)width * height);
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                if (inverted[(gsize)y * width + x])
                    for (int j = -1; j <= 1; j++)
                        for (int i = -1; i <= 1; i++)
                            if (y + j >= 0 && y + j < height && x + i >= 0 && x + i < width)
                                edge[(gsize)(y + j) * width + x + i] = 1;
        for (gsize k = 0; k < (gsize)width * height; k++) {
            guint8 *p = image->pixels + k * 4;
            if (inverted[k])
                p[0] = p[1] = p[2] = 0, p[3] = 255;
            else if (p[3] == 0 && edge[k])
                p[0] = p[1] = p[2] = p[3] = 255;
        }
        g_free(edge);
    }
    g_free(inverted);
    return image;
}

/* The cursor with each pixel doubled, as XP shows it at 64. */
static Image *doubled(const Image *in)
{
    Image *out = g_new0(Image, 1);
    *out = *in;
    out->width = 2 * in->width, out->height = 2 * in->height;
    out->pixels = g_new(guint8, (gsize)out->width * out->height * 4);
    for (int y = 0; y < out->height; y++)
        for (int x = 0; x < out->width; x++)
            memcpy(out->pixels + ((gsize)y * out->width + x) * 4,
                   in->pixels + ((gsize)(y / 2) * in->width + x / 2) * 4, 4);
    return out;
}

/* The cursor over its soft shadow, in a SIZE x SIZE image (straight alpha). */
static guint8 *with_shadow(const Image *in, gboolean shadowed, int size)
{
    int reach = 2, total = 9 * 9;
    double *mask = g_new0(double, (gsize)size * size);
    guint8 *out = g_new0(guint8, (gsize)size * size * 4);
    for (int y = 0; y < size && y < in->height; y++)
        for (int x = 0; x < size && x < in->width; x++)
            mask[y * size + x] = in->pixels[((gsize)y * in->width + x) * 4 + 3] / 255.0;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            double shadow = 0;
            for (int j = 0; j < 5; j++)
                for (int i = 0; i < 5; i++) {
                    int sx = x - SHADOW_DX + i - reach, sy = y - SHADOW_DY + j - reach;
                    if (0 <= sx && sx < size && 0 <= sy && sy < size)
                        shadow += KERNEL[i] * KERNEL[j] * mask[sy * size + sx];
                }
            shadow = shadowed ? shadow / total * SHADOW_STRENGTH : 0;
            guint8 rgba[4] = {0, 0, 0, 0};
            if (y < in->height && x < in->width)
                memcpy(rgba, in->pixels + ((gsize)y * in->width + x) * 4, 4);
            double alpha = rgba[3] / 255.0, combined = alpha + shadow * (1 - alpha);
            guint8 *p = out + ((gsize)y * size + x) * 4;
            if (combined <= 0)
                continue;
            /* Colour over a black shadow, as straight alpha; halves to even, as Python rounds. */
            for (int c = 0; c < 3; c++)
                p[c] = (guint8)rint(rgba[c] * alpha / combined);
            p[3] = (guint8)rint(combined * 255);
        }
    g_free(mask);
    return out;
}

/* ---- Xcursor files ------------------------------------------------------------------------- */

static void put32(GByteArray *out, guint32 value)
{
    guint8 bytes[4] = {value, value >> 8, value >> 16, value >> 24};
    g_byte_array_append(out, bytes, 4);
}

/* One image chunk: premultiplied ARGB. */
static GByteArray *chunk(int nominal, int width, int height, int hot_x, int hot_y, guint32 delay, const guint8 *rgba)
{
    GByteArray *out = g_byte_array_new();
    guint32 header[9] = {36, 0xfffd0002, nominal, 1, width, height, hot_x, hot_y, delay};
    for (int i = 0; i < 9; i++)
        put32(out, header[i]);
    for (gsize k = 0; k < (gsize)width * height; k++) {
        const guint8 *p = rgba + k * 4;
        guint32 a = p[3];
        put32(out, a << 24 | (p[0] * a / 255) << 16 | (p[1] * a / 255) << 8 | (p[2] * a / 255));
    }
    return out;
}

/* An Xcursor file of CHUNKS (GByteArray *, each with its nominal size in NOMINALS). */
static GByteArray *xcursor(GPtrArray *chunks, GArray *nominals)
{
    GByteArray *out = g_byte_array_new();
    g_byte_array_append(out, (const guint8 *)"Xcur", 4);
    put32(out, 16);
    put32(out, 0x10000);
    put32(out, chunks->len);
    guint32 position = 16 + 12 * chunks->len;
    for (guint i = 0; i < chunks->len; i++) {
        put32(out, 0xfffd0002);
        put32(out, g_array_index(nominals, int, i));
        put32(out, position);
        position += ((GByteArray *)chunks->pdata[i])->len;
    }
    for (guint i = 0; i < chunks->len; i++)
        g_byte_array_append(out, ((GByteArray *)chunks->pdata[i])->data, ((GByteArray *)chunks->pdata[i])->len);
    return out;
}

static void write_names(const char *directory, const char *const *names, GByteArray *data)
{
    char *first = g_build_filename(directory, "cursors", names[0], NULL);
    GError *error = NULL;
    if (!g_file_set_contents(first, (const char *)data->data, data->len, &error))
        die(error->message);
    g_free(first);
    for (int i = 1; names[i]; i++) {
        char *link = g_build_filename(directory, "cursors", names[i], NULL);
        if (g_unlink(link) && errno != ENOENT)
            die(g_strerror(errno));
        if (symlink(names[0], link))
            die(g_strerror(errno));
        g_free(link);
    }
}

static void write_index(const char *directory, const char *text)
{
    char *path = g_build_filename(directory, "index.theme", NULL);
    GError *error = NULL;
    if (!g_file_set_contents(path, text, -1, &error))
        die(error->message);
    g_free(path);
}

static void make_directory(const char *directory)
{
    char *cursors = g_build_filename(directory, "cursors", NULL);
    if (g_mkdir_with_parents(cursors, 0755))
        die(g_strerror(errno));
    g_free(cursors);
}

/* ---- XP's and ReactOS's user32 ------------------------------------------------------------- */

/* A group's entries: width, height, bits, resource number. */
typedef struct {
    int width, height, bits;
    guint32 number;
    int order;
} Entry;

static GArray *group_entries(const guint8 *data, gsize size)
{
    GArray *entries = g_array_new(FALSE, FALSE, sizeof(Entry));
    if (size < 6)
        return entries;
    int count = le16(data + 4);
    for (int i = 0; i < count && 6 + 14 * (gsize)(i + 1) <= size; i++) {
        const guint8 *e = data + 6 + 14 * i;
        Entry entry = {le16(e), le16(e + 2) / 2, le16(e + 6), le16(e + 12), i};
        g_array_append_val(entries, entry);
    }
    return entries;
}

/* 32 wide first, then the most colours; else in the group's order (a stable sort's). */
static int by_choice(gconstpointer a, gconstpointer b)
{
    const Entry *x = a, *y = b;
    int kx = x->width != 32, ky = y->width != 32;
    if (kx != ky)
        return kx - ky;
    if (x->bits != y->bits)
        return y->bits - x->bits;
    return x->order - y->order;
}

static Image *cursor_resource(const Resources *r, guint32 number)
{
    gsize size;
    const guint8 *data = res_find(r, RT_CURSOR, number, &size);
    return data && size >= 4 ? decode(le16(data), le16(data + 2), data + 4, size - 4) : NULL;
}

/* The OCR_ number (winuser.h) of a cursor of NAMES, or 0. */
static guint32 ocr_number(guint32 number)
{
    static const guint32 numbers[] = {32512, 32513, 32514, 32515, 32516, 32642, 32643, 32644, 32645, 32646, 32648,
                                      32650, 32651};
    return number >= 100 && number - 100 < G_N_ELEMENTS(numbers) ? numbers[number - 100] : 0;
}

static void write_theme(const char *user32, const char *directory, gboolean reactos)
{
    Resources *r = res_open(user32);
    if (!r)
        die("cannot read user32.dll");
    make_directory(directory);
    for (gsize n = 0; n < G_N_ELEMENTS(NAMES); n++) {
        gsize size;
        const guint8 *group = res_find(r, RT_GROUP_CURSOR, NAMES[n].number, &size);
        if (!group && ocr_number(NAMES[n].number))
            group = res_find(r, RT_GROUP_CURSOR, ocr_number(NAMES[n].number), &size);
        if (!group)
            continue;
        GArray *entries = group_entries(group, size);
        if (!entries->len)
            die("an empty cursor group");
        g_array_sort(entries, by_choice);
        Image *image = cursor_resource(r, g_array_index(entries, Entry, 0).number);
        g_array_free(entries, TRUE);
        if (!image)
            die("a cursor this cannot read");
        gboolean shadowed = image->shaded && !reactos;
        Image *large = doubled(image);
        guint8 *small_pixels = with_shadow(image, shadowed, SIZE), *large_pixels = with_shadow(large, shadowed,
                                                                                                 LARGE_SIZE);
        GPtrArray *chunks = g_ptr_array_new_with_free_func((GDestroyNotify)(void *)g_byte_array_unref);
        GArray *nominals = g_array_new(FALSE, FALSE, sizeof(int));
        /* The nominal size is XP's cursor size; the image is larger only for the shadow. */
        g_ptr_array_add(chunks, chunk(32, SIZE, SIZE, image->hot_x, image->hot_y, 0, small_pixels));
        g_ptr_array_add(chunks, chunk(LARGE, LARGE_SIZE, LARGE_SIZE, 2 * image->hot_x, 2 * image->hot_y, 0,
                                      large_pixels));
        int sizes[2] = {32, LARGE};
        g_array_append_vals(nominals, sizes, 2);
        GByteArray *data = xcursor(chunks, nominals);
        write_names(directory, NAMES[n].names, data);
        g_byte_array_unref(data);
        g_ptr_array_free(chunks, TRUE);
        g_array_free(nominals, TRUE);
        g_free(small_pixels);
        g_free(large_pixels);
        image_free(large);
        image_free(image);
    }
    write_index(directory, reactos ? "[Icon Theme]\nName=win4wine-reactos\nComment=ReactOS cursors\n"
                                   : "[Icon Theme]\nName=win4wine-xp\nComment=Windows XP cursors from the user's media\n");
}

/* ---- Windows 7's cursor files -------------------------------------------------------------- */

/* A frame's images by width, in the order the widths first came (a later
 * image of the same width takes the place of the earlier one). */
typedef struct {
    GPtrArray *images;   /* Image * */
    guint32 delay;       /* ms */
} Frame;

static void frame_put(Frame *frame, Image *image)
{
    for (guint i = 0; i < frame->images->len; i++) {
        Image *old = frame->images->pdata[i];
        if (old->key == image->key) {
            image_free(old);
            frame->images->pdata[i] = image;
            return;
        }
    }
    g_ptr_array_add(frame->images, image);
}

static Frame *frame_new(void)
{
    Frame *frame = g_new0(Frame, 1);
    frame->images = g_ptr_array_new_with_free_func((GDestroyNotify)image_free);
    return frame;
}

static void frame_free(Frame *frame)
{
    g_ptr_array_free(frame->images, TRUE);
    g_free(frame);
}

/* The images of a .cur file (PNG images are left out). */
static Frame *cur_images(const guint8 *data, gsize size)
{
    Frame *frame = frame_new();
    if (size < 6)
        return frame;
    int count = le16(data + 4);
    for (int i = 0; i < count && 6 + 16 * (gsize)(i + 1) <= size; i++) {
        const guint8 *e = data + 6 + 16 * i;
        int width = e[0] ? e[0] : 256;
        guint32 length = le32(e + 8), offset = le32(e + 12);
        if (offset > size || length > size - offset)
            continue;
        const guint8 *dib = data + offset;
        if (length >= 4 && !memcmp(dib, "\x89PNG", 4))
            continue;
        Image *image = decode(le16(e + 4), le16(e + 6), dib, length);
        if (image) {
            image->key = width;
            frame_put(frame, image);
        }
    }
    return frame;
}

/* The frames of an .ani file in display order. */
static GPtrArray *ani_frames(const guint8 *data, gsize size)
{
    GPtrArray *frames = g_ptr_array_new(), *ordered = g_ptr_array_new_with_free_func((GDestroyNotify)frame_free);
    GArray *rate = NULL, *seq = NULL;
    guint32 jiffies = 1;
    for (gsize start = 12; start + 8 <= size;) {
        const guint8 *tag = data + start;
        guint32 length = le32(data + start + 4);
        gsize body = start + 8;
        if (body + length > size)
            break;
        if (!memcmp(tag, "anih", 4) && length >= 36)
            jiffies = le32(data + body + 28);
        else if (!memcmp(tag, "rate", 4) || !memcmp(tag, "seq ", 4)) {
            GArray *values = g_array_new(FALSE, FALSE, sizeof(guint32));
            for (guint32 i = 0; i + 4 <= length; i += 4) {
                guint32 v = le32(data + body + i);
                g_array_append_val(values, v);
            }
            if (!memcmp(tag, "rate", 4))
                rate = values;
            else
                seq = values;
        } else if (!memcmp(tag, "LIST", 4) && length >= 4 && !memcmp(data + body, "fram", 4)) {
            for (gsize s = body + 4; s + 8 <= body + length;) {
                guint32 n = le32(data + s + 4);
                if (s + 8 + n > body + length)
                    break;
                if (!memcmp(data + s, "icon", 4))
                    g_ptr_array_add(frames, cur_images(data + s + 8, n));
                s += 8 + n + (n & 1);
            }
        }
        start = body + length + (length & 1);
    }
    guint count = seq ? seq->len : frames->len;
    for (guint i = 0; i < count; i++) {
        guint32 index = seq ? g_array_index(seq, guint32, i) : i;
        if (index >= frames->len)
            die("an .ani file's sequence points past its frames");
        /* Frames may be shown more than once: each place gets its own copy. */
        Frame *source = frames->pdata[index], *frame = frame_new();
        for (guint k = 0; k < source->images->len; k++) {
            Image *copy = g_new(Image, 1), *from = source->images->pdata[k];
            *copy = *from;
            copy->pixels = g_memdup2(from->pixels, (gsize)from->width * from->height * 4);
            g_ptr_array_add(frame->images, copy);
        }
        guint32 jiffy = rate && i < rate->len ? g_array_index(rate, guint32, i) : jiffies;
        frame->delay = (guint32)rint(jiffy * 1000 / 60.0);
        g_ptr_array_add(ordered, frame);
    }
    for (guint i = 0; i < frames->len; i++)
        frame_free(frames->pdata[i]);
    g_ptr_array_free(frames, TRUE);
    if (rate)
        g_array_free(rate, TRUE);
    if (seq)
        g_array_free(seq, TRUE);
    return ordered;
}

/* An Xcursor file of animated images: each frame at 32 and 48 where it has that size. */
static GByteArray *xcursor_frames(GPtrArray *frames)
{
    GPtrArray *chunks = g_ptr_array_new_with_free_func((GDestroyNotify)(void *)g_byte_array_unref);
    GArray *nominals = g_array_new(FALSE, FALSE, sizeof(int));
    for (gsize s = 0; s < G_N_ELEMENTS(WIN7_SIZES); s++) {
        int nominal = WIN7_SIZES[s];
        for (guint f = 0; f < frames->len; f++) {
            Frame *frame = frames->pdata[f];
            Image *image = NULL;
            /* That size, else the nearest (the first of equally near ones) */
            for (guint i = 0; i < frame->images->len; i++) {
                Image *candidate = frame->images->pdata[i];
                if (candidate->key == nominal) {
                    image = candidate;
                    break;
                }
            }
            for (guint i = 0; !image && i < frame->images->len; i++) {
                Image *candidate = frame->images->pdata[i];
                if (!image || abs(candidate->key - nominal) < abs(image->key - nominal))
                    image = candidate;
            }
            if (!image || image->width != nominal || image->height != nominal)
                continue;
            g_ptr_array_add(chunks, chunk(nominal, image->width, image->height, image->hot_x, image->hot_y,
                                          frames->len > 1 ? frame->delay : 0, image->pixels));
            g_array_append_val(nominals, nominal);
        }
    }
    GByteArray *out = xcursor(chunks, nominals);
    g_ptr_array_free(chunks, TRUE);
    g_array_free(nominals, TRUE);
    return out;
}

static GPtrArray *read_cursor_file(const char *path)
{
    gchar *data;
    gsize size;
    GError *error = NULL;
    if (!g_file_get_contents(path, &data, &size, &error))
        die(error->message);
    GPtrArray *frames;
    if (g_str_has_suffix(path, ".ani"))
        frames = ani_frames((const guint8 *)data, size);
    else {
        frames = g_ptr_array_new_with_free_func((GDestroyNotify)frame_free);
        g_ptr_array_add(frames, cur_images((const guint8 *)data, size));
    }
    g_free(data);
    return frames;
}

static void write_theme_win7(const char *user32, const char *cursor_files, const char *directory)
{
    Resources *r = res_open(user32);
    if (!r)
        die("cannot read user32.dll");
    make_directory(directory);
    for (gsize n = 0; n < G_N_ELEMENTS(NAMES); n++) {
        const char *file = NULL;
        for (gsize a = 0; a < G_N_ELEMENTS(AERO); a++)
            if (AERO[a].number == NAMES[n].number)
                file = AERO[a].file;
        GPtrArray *frames;
        if (file) {
            char *path = g_build_filename(cursor_files, file, NULL);
            frames = read_cursor_file(path);
            g_free(path);
        } else {
            gsize size;
            const guint8 *group = res_find(r, RT_GROUP_CURSOR, NAMES[n].number, &size);
            if (!group)
                continue;
            GArray *entries = group_entries(group, size);
            Frame *frame = frame_new();
            /* The first image of each width */
            for (guint i = 0; i < entries->len; i++) {
                Entry *e = &g_array_index(entries, Entry, i);
                gboolean seen = FALSE;
                for (guint k = 0; k < frame->images->len; k++)
                    seen |= ((Image *)frame->images->pdata[k])->key == e->width;
                if (seen)
                    continue;
                Image *image = cursor_resource(r, e->number);
                if (!image)
                    die("a cursor this cannot read");
                image->key = e->width;
                g_ptr_array_add(frame->images, image);
            }
            g_array_free(entries, TRUE);
            frames = g_ptr_array_new_with_free_func((GDestroyNotify)frame_free);
            g_ptr_array_add(frames, frame);
        }
        GByteArray *data = xcursor_frames(frames);
        write_names(directory, NAMES[n].names, data);
        g_byte_array_unref(data);
        g_ptr_array_free(frames, TRUE);
    }
    char *pen = g_build_filename(cursor_files, AERO_PEN, NULL);
    GPtrArray *frames = read_cursor_file(pen);
    GByteArray *data = xcursor_frames(frames);
    write_names(directory, AERO_PEN_NAMES, data);
    g_byte_array_unref(data);
    g_ptr_array_free(frames, TRUE);
    g_free(pen);
    /* The theme has its directory's name: Windows Vista's cursors are this scheme too. */
    char *name = g_path_get_basename(directory);
    char *index = g_strdup_printf("[Icon Theme]\nName=%s\nComment=Aero cursors from the user's media\n", name);
    write_index(directory, index);
    g_free(index);
    g_free(name);
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "--win7")) {
        write_theme_win7(argv[2], argv[3], argv[4]);
        return 0;
    }
    if (argc == 3 || (argc == 4 && !strcmp(argv[3], "--reactos"))) {
        write_theme(argv[1], argv[2], argc == 4);
        return 0;
    }
    fputs("usage: cursor-theme USER32.DLL THEME_DIRECTORY [--reactos]\n"
          "       cursor-theme --win7 USER32.DLL CURSORS_DIRECTORY THEME_DIRECTORY\n", stderr);
    return 2;
}
