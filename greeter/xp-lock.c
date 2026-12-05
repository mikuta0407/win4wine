/* Lock the XP session behind XP's Welcome screen, as Fast User Switching shows it.
 *
 *   xp-lock [--dpi N] [--assets DIR] [--behind] [--grace SECONDS] [--standby]
 *
 * The session supervisor runs this (session/screen.py). It covers the screen
 * with a window of its own, which the WM keeps on top (_WIN4WINE_LOCK), holds
 * the keyboard and the pointer, and shows the session's user with the number of
 * programs running. PAM checks the password (/etc/pam.d/win4wine-lock,
 * greeter/install.sh); no Microsoft code sees it.
 *
 * It draws the screen as greeter/welcome.py does, from the user's XP files
 * (logonui.exe's bitmaps and strings, the XP fonts), for its one state: the
 * list with the session's user, without "Turn off computer". tests/lock_render.py
 * compares the two pixel for pixel.
 *
 * With --behind a screen saver is starting: the window goes below the screen
 * saver's as soon as that one is there, takes no input, and comes to the front
 * when the screen saver's window goes. Within --grace seconds of the start that
 * unlocks without a password, as XP's grace period does.
 *
 * With --standby it is started ahead of the lock: it loads and draws what it
 * can without the display, then waits on stdin for "start", followed by any
 * of --behind and --grace, and locks. It holds no X connection while it waits,
 * so nothing wakes it, and it reads the keyboard layout and the screen's size
 * when it locks.
 *
 * Lines on stdin:  yield (a screen saver starts over the locked screen),
 * saver-ended, lock (no grace period any more).  Lines on stdout: locked (it
 * holds the keyboard and the pointer), behind.
 *
 * Exit status: 0 unlocked, 2 it cannot lock on this machine (not set up), any
 * other: it failed while the screen should be locked. One that had waited
 * (--standby) and then fails exits with 1, so that a new one is tried.
 *
 * For tests: --render FILE.png --size WxH --state STATE draws one state into a
 * PNG file and ends (STATE: list, note, one, hover, empty, password, caret, error), with
 * --picture as the user's picture.
 *
 * bridge-wm/build.sh builds it into .local/bridge/xp-lock.
 */
#include <cairo.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#define SERVICE "win4wine-lock"
#define CONFIG "/etc/win4wine/greeter.json"
#define SETTLE_US 300000                      /* a screen saver's window may be away within the grace period */
#define GRAB_FAST_US 100000                   /* between tries to grab, while they hurry */
#define GRAB_SLOW_US 500000
#define GRAB_HURRY_US 2000000
#define CARET_BLINK_US 530000                 /* Windows' default */
#define LONGEST 127                           /* characters of a password, as XP's box takes */

/* welcome.py's layout, at 96 DPI */
#define TOP 80
#define PANEL 384
#define ITEM 80
#define INSET 2
#define MESSAGE 320
static const int BOTTOM_PARTS[] = {2, 20, 26, 2, 26, 20};
static const guint8 BACKGROUND[] = {90, 126, 220}, TOP_COLOR[] = {0, 48, 156}, BOTTOM_LEFT[] = {57, 52, 173},
                    BOTTOM_RIGHT[] = {0, 48, 156}, TEXT[] = {239, 247, 255}, STATUS[] = {0, 48, 156},
                    WHITE[] = {255, 255, 255}, BLACK[] = {0, 0, 0};

static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list args;
    char *text;

    va_start(args, format);
    text = g_strdup_vprintf(format, args);
    va_end(args);
    fprintf(stderr, "xp-lock: %s\n", text);
    g_free(text);
}

static void report(const char *word)
{
    /* When the supervisor is gone the screen stays locked. */
    if (printf("%s\n", word) >= 0)
        fflush(stdout);
}

/* Python's // and %: floor division. */
static int fdiv(int a, int b)
{
    int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

/* ---- PE resources (xpres.py) ---------------------------------------------------------- */

typedef struct {
    guint8 *data;
    gsize size;
    guint32 base;
    struct {
        guint32 address, size, raw;
    } sections[96];
    int count;
} Resources;

static guint16 u16(const Resources *r, gsize at)
{
    return at + 2 <= r->size ? r->data[at] | r->data[at + 1] << 8 : 0;
}

static guint32 u32(const Resources *r, gsize at)
{
    return at + 4 <= r->size ? (guint32)u16(r, at) | (guint32)u16(r, at + 2) << 16 : 0;
}

static gboolean rva_offset(const Resources *r, guint32 rva, guint32 *out)
{
    for (int i = 0; i < r->count; i++)
        if (r->sections[i].address <= rva && rva < r->sections[i].address + r->sections[i].size) {
            *out = rva - r->sections[i].address + r->sections[i].raw;
            return TRUE;
        }
    return FALSE;
}

static Resources *resources_open(const char *path)
{
    Resources *r = g_new0(Resources, 1);
    guint32 pe, directories, table;
    guint16 sections, optional, magic;

    if (!g_file_get_contents(path, (char **)&r->data, &r->size, NULL) || r->size < 0x40)
        goto fail;
    pe = u32(r, 0x3c);
    if (pe + 24 > r->size || memcmp(r->data + pe, "PE\0\0", 4))
        goto fail;
    sections = u16(r, pe + 6);
    optional = u16(r, pe + 20);
    magic = u16(r, pe + 24);
    directories = pe + 24 + (magic == 0x10b ? 96 : 112);
    table = pe + 24 + optional;
    r->count = MIN(sections, 96);
    for (int i = 0; i < r->count; i++) {
        guint32 size = u32(r, table + 40 * i + 8), address = u32(r, table + 40 * i + 12),
                raw_size = u32(r, table + 40 * i + 16), raw = u32(r, table + 40 * i + 20);
        r->sections[i].address = address;
        r->sections[i].size = MAX(size, raw_size);
        r->sections[i].raw = raw;
    }
    if (!rva_offset(r, u32(r, directories + 2 * 8), &r->base))
        goto fail;
    return r;
fail:
    g_free(r->data);
    g_free(r);
    return NULL;
}

/* An entry's name: its number, or -1 for a named one (the lock asks only for numbers). */
static gint64 entry_number(guint32 entry)
{
    return entry & 0x80000000 ? -1 : (gint64)entry;
}

/* The data of resource TYPE/NAME in its first language, or NULL. */
static const guint8 *resource_find(const Resources *r, guint32 type, guint32 name, gsize *size)
{
    guint32 level = r->base;
    gint64 keys[] = {type, name, -2};

    for (int k = 0; k < 3; k++) {
        guint16 named = u16(r, level + 12), numbered = u16(r, level + 14);
        gboolean found = FALSE;
        guint32 target = 0;
        for (int i = 0; i < named + numbered; i++) {
            guint32 entry = u32(r, level + 16 + 8 * i);
            if (keys[k] == -2 || entry_number(entry) == keys[k]) {
                target = u32(r, level + 16 + 8 * i + 4);
                found = TRUE;
                break;
            }
        }
        if (!found)
            return NULL;
        level = r->base + (target & 0x7fffffff);
        if (!(target & 0x80000000)) {
            guint32 start;
            if (!rva_offset(r, u32(r, level), &start) || start + u32(r, level + 4) > r->size)
                return NULL;
            *size = u32(r, level + 4);
            return r->data + start;
        }
    }
    return NULL;
}

/* A string resource as UTF-8, or "" (never NULL). */
static char *resource_string(const Resources *r, guint32 number)
{
    gsize size;
    const guint8 *block = resource_find(r, 6, number / 16 + 1, &size);
    gsize position = 0;
    guint16 length;

    if (!block)
        return g_strdup("");
    for (guint32 i = 0; i < number % 16 && position + 2 <= size; i++)
        position += 2 + 2 * (block[position] | block[position + 1] << 8);
    if (position + 2 > size)
        return g_strdup("");
    length = block[position] | block[position + 1] << 8;
    if (position + 2 + 2 * length > size)
        return g_strdup("");
    {
        char *text = g_convert((const char *)block + position + 2, 2 * length, "UTF-8", "UTF-16LE", NULL, NULL,
                               NULL);
        return text ? text : g_strdup("");
    }
}

/* Whether the string table has Japanese (LANGID 0x411) among its languages. */
static gboolean has_japanese(const Resources *r)
{
    guint16 named = u16(r, r->base + 12), numbered = u16(r, r->base + 14);

    for (int i = 0; i < named + numbered; i++) {
        guint32 entry = u32(r, r->base + 16 + 8 * i), target = u32(r, r->base + 16 + 8 * i + 4);
        if (entry_number(entry) != 6 || !(target & 0x80000000))
            continue;
        {
            guint32 names = r->base + (target & 0x7fffffff);
            int count = u16(r, names + 12) + u16(r, names + 14);
            for (int n = 0; n < count; n++) {
                guint32 sub = u32(r, names + 16 + 8 * n + 4);
                if (!(sub & 0x80000000))
                    continue;
                guint32 languages = r->base + (sub & 0x7fffffff);
                int many = u16(r, languages + 12) + u16(r, languages + 14);
                for (int l = 0; l < many; l++)
                    if (entry_number(u32(r, languages + 16 + 8 * l)) == 0x411)
                        return TRUE;
            }
        }
        return FALSE;
    }
    return FALSE;
}

/* ---- bitmaps (welcome.Bitmap) --------------------------------------------------------- */

typedef struct {
    int width, height;
    cairo_surface_t *surface;
} Bitmap;

enum { KEY_NONE, KEY_CORNER, KEY_MAGENTA };

static void rle8(const guint8 *data, gsize size, int width, int height, guint8 *out)
{
    int x = 0, y = 0;
    gsize i = 0;

    memset(out, 0, (gsize)width * height);
    while (y < height && i + 1 < size) {
        guint8 count = data[i], value = data[i + 1];
        i += 2;
        if (count) {
            for (int k = 0; k < count; k++, x++)
                if (x < width)
                    out[y * width + x] = value;
        } else if (value == 0) {
            y++;
            x = 0;
        } else if (value == 1) {
            break;
        } else if (value == 2) {
            /* As welcome.Bitmap.rle8: a move down starts the new row at the move's x. */
            if (i + 1 >= size)
                break;
            if (data[i + 1]) {
                y += data[i + 1];
                x = data[i];
            } else {
                x += data[i];
            }
            i += 2;
        } else {
            for (int k = 0; k < value && i + k < size; k++, x++)
                if (x < width && y < height)
                    out[y * width + x] = data[i + k];
            i += value + (value & 1);
        }
    }
}

/* A DIB (or .bmp file) decoded to a premultiplied ARGB32 surface. */
static Bitmap *bitmap_decode(const guint8 *data, gsize size, int key, gboolean alpha)
{
    guint32 header, compression, used;
    int width, height, bits, colors = 0;
    gboolean bottom_up;
    const guint8 *pixels;
    guint8 palette[256][3] = {{0}}, *indices = NULL, *buffer;
    int stride;
    Bitmap *b;
    guint8 key_rgb[3];
    gboolean keyed = key != KEY_NONE;

    if (size >= 2 && data[0] == 'B' && data[1] == 'M') {
        data += 14;
        size -= 14;
    }
    if (size < 40)
        return NULL;
    header = data[0] | data[1] << 8 | data[2] << 16 | (guint32)data[3] << 24;
    width = (gint32)(data[4] | data[5] << 8 | data[6] << 16 | (guint32)data[7] << 24);
    height = (gint32)(data[8] | data[9] << 8 | data[10] << 16 | (guint32)data[11] << 24);
    bits = data[14] | data[15] << 8;
    compression = data[16] | data[17] << 8 | data[18] << 16 | (guint32)data[19] << 24;
    used = data[32] | data[33] << 8 | data[34] << 16 | (guint32)data[35] << 24;
    bottom_up = height > 0;
    height = ABS(height);
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
        return NULL;
    if (bits <= 8) {
        colors = used ? (int)MIN(used, 256u) : 1 << bits;
        for (int i = 0; i < colors; i++) {
            gsize at = header + 4 * i;
            if (at + 3 > size)
                return NULL;
            palette[i][0] = data[at + 2];
            palette[i][1] = data[at + 1];
            palette[i][2] = data[at];
        }
    }
    pixels = data + header + 4 * colors + (compression == 3 && header == 40 ? 12 : 0);
    if (pixels > data + size)
        return NULL;
    stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, width);
    buffer = g_malloc0((gsize)stride * height);
    if (compression == 1) {
        indices = g_malloc((gsize)width * height);
        rle8(pixels, data + size - pixels, width, height, indices);
    }
    for (int row = 0; row < height; row++) {
        int y = bottom_up ? height - 1 - row : row; /* the row as stored, top-down in the surface */
        for (int x = 0; x < width; x++) {
            guint8 r, g, bl, a = 255;
            if (compression == 1) {
                guint8 i = indices[row * width + x];
                r = palette[i][0], g = palette[i][1], bl = palette[i][2];
            } else {
                int line = (width * bits + 31) / 32 * 4, step = bits / 8;
                const guint8 *p = pixels + (gsize)row * line;
                if (p + line > data + size) {
                    r = g = bl = 0;
                } else if (bits == 8) {
                    r = palette[p[x]][0], g = palette[p[x]][1], bl = palette[p[x]][2];
                } else {
                    r = p[x * step + 2], g = p[x * step + 1], bl = p[x * step];
                    if (alpha && step == 4)
                        a = p[x * step + 3];
                }
            }
            {
                guint8 *out = buffer + (gsize)y * stride + 4 * x;
                out[0] = bl * a / 255, out[1] = g * a / 255, out[2] = r * a / 255, out[3] = a;
            }
        }
    }
    /* DirectUI's content images take the top-left color as transparent; others magenta. */
    if (keyed) {
        if (key == KEY_MAGENTA) {
            key_rgb[0] = 255, key_rgb[1] = 0, key_rgb[2] = 255;
        } else {
            guint8 *first = buffer; /* the top-left pixel, as decoded (opaque) */
            key_rgb[0] = first[2], key_rgb[1] = first[1], key_rgb[2] = first[0];
        }
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++) {
                guint8 *p = buffer + (gsize)y * stride + 4 * x;
                if (p[3] == 255 && p[2] == key_rgb[0] && p[1] == key_rgb[1] && p[0] == key_rgb[2])
                    memset(p, 0, 4);
            }
    }
    g_free(indices);
    b = g_new(Bitmap, 1);
    b->width = width;
    b->height = height;
    b->surface = cairo_image_surface_create_for_data(buffer, CAIRO_FORMAT_ARGB32, width, height, stride);
    return b;
}

/* ---- assets (welcome.Assets) ---------------------------------------------------------- */

typedef struct {
    char *root, *fonts;
    Resources *logonui;
    char *face, *bottom_face, *account_face;
    const char *system_face;
    int system_size;
    GHashTable *bitmaps;   /* "number key alpha": Bitmap */
    GHashTable *metrics;   /* font file: int[5] or NULL */
} Assets;

static Assets *assets;

static char *string(int number)
{
    return resource_string(assets->logonui, number);
}

static int string_int(int number, int fallback)
{
    char *text = string(number);
    char *end;
    gint64 value = g_ascii_strtoll(g_strstrip(text), &end, 10);
    int result = *text && !*end ? (int)value : fallback;
    g_free(text);
    return result;
}

static Bitmap *bitmap(int number, int key, gboolean alpha)
{
    char *name = g_strdup_printf("%d %d %d", number, key, alpha);
    Bitmap *b = g_hash_table_lookup(assets->bitmaps, name);

    if (!b) {
        gsize size;
        const guint8 *dib = resource_find(assets->logonui, 2, number, &size);
        b = dib ? bitmap_decode(dib, size, key, alpha) : NULL;
        if (!b) {
            log_line("logonui.exe has no bitmap %d", number);
            b = g_new0(Bitmap, 1);
            b->width = b->height = 1;
            b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        }
        g_hash_table_insert(assets->bitmaps, name, b);
    } else {
        g_free(name);
    }
    return b;
}

/* A user picture at XP's 48x48: a BMP as it is, other formats scaled. */
static Bitmap *picture(const char *path)
{
    char *data = NULL;
    gsize size;
    Bitmap *b = NULL;

    if (!g_file_get_contents(path, &data, &size, NULL))
        return NULL;
    if (size >= 2 && data[0] == 'B' && data[1] == 'M') {
        b = bitmap_decode((guint8 *)data, size, KEY_NONE, FALSE);
    } else {
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file_at_scale(path, 48, 48, FALSE, NULL);
        if (pixbuf) {
            /* As Gdk.cairo_set_source_pixbuf and a paint: premultiplied, unscaled. */
            int stride = cairo_format_stride_for_width(CAIRO_FORMAT_ARGB32, 48);
            guint8 *buffer = g_malloc0(stride * 48);
            int channels = gdk_pixbuf_get_n_channels(pixbuf), row = gdk_pixbuf_get_rowstride(pixbuf);
            const guint8 *in = gdk_pixbuf_read_pixels(pixbuf);
            for (int y = 0; y < MIN(48, gdk_pixbuf_get_height(pixbuf)); y++)
                for (int x = 0; x < MIN(48, gdk_pixbuf_get_width(pixbuf)); x++) {
                    const guint8 *p = in + y * row + x * channels;
                    guint8 a = channels == 4 ? p[3] : 255, *o = buffer + y * stride + 4 * x;
                    /* cairo's rounding of premultiplication: (c * a + 127) / 255 */
                    unsigned t;
                    t = p[2] * a + 0x80, o[0] = (t + (t >> 8)) >> 8;
                    t = p[1] * a + 0x80, o[1] = (t + (t >> 8)) >> 8;
                    t = p[0] * a + 0x80, o[2] = (t + (t >> 8)) >> 8;
                    o[3] = a;
                }
            g_object_unref(pixbuf);
            b = g_new(Bitmap, 1);
            b->width = b->height = 48;
            b->surface = cairo_image_surface_create_for_data(buffer, CAIRO_FORMAT_ARGB32, 48, 48, stride);
        }
    }
    g_free(data);
    return b;
}

/* ---- text (welcome.Text): GDI's DrawText with Pango --------------------------------- */

static const struct {
    const char *family, *file;
    int index;
} FONT_FILES[] = {{"ms ui gothic", "msgothic.ttc", 2}, {"arial", "arial.ttf", 0}, {"tahoma", "tahoma.ttf", 0},
                  {"franklin gothic medium", "framd.ttf", 0}, {"microsoft sans serif", "micross.ttf", 0}};
static const struct {
    const char *family;
    gboolean bold, italic;
    const char *file;
} STYLE_FILES[] = {{"arial", TRUE, FALSE, "arialbd.ttf"},   {"arial", FALSE, TRUE, "ariali.ttf"},
                   {"arial", TRUE, TRUE, "arialbi.ttf"},    {"tahoma", TRUE, FALSE, "tahomabd.ttf"},
                   {"franklin gothic medium", FALSE, TRUE, "framdit.ttf"}};

static PangoContext *context;

static int font_index(const char *family)
{
    for (gsize i = 0; i < G_N_ELEMENTS(FONT_FILES); i++)
        if (!strcmp(FONT_FILES[i].family, family))
            return (int)i;
    return -1;
}

/* NAME as the family it is drawn with, in lower case if it is one of the XP fonts. */
static char *font_family(const char *name)
{
    char *key = g_ascii_strdown(name, -1);

    if (!strcmp(key, "ms shell dlg")) {
        g_free(key);
        key = g_strdup("microsoft sans serif");
    } else if (!strcmp(key, "franklin gothic")) {
        g_free(key);
        key = g_strdup("franklin gothic medium");
    }
    if (font_index(key) >= 0)
        return key;
    g_free(key);
    return g_strdup(name);
}

/* winAscent, winDescent, unitsPerEm and the underline's position and thickness of a TrueType font. */
static const int *win_metrics(const char *file, int index)
{
    int *m;
    char *path, *data = NULL;
    gsize size;

    if (g_hash_table_contains(assets->metrics, file))
        return g_hash_table_lookup(assets->metrics, file);
    path = g_build_filename(assets->fonts, file, NULL);
    m = NULL;
    if (g_file_get_contents(path, &data, &size, NULL) && size > 12) {
        const guint8 *d = (const guint8 *)data;
#define BE16(at) ((gsize)(at) + 2 <= size ? (d[at] << 8 | d[(at) + 1]) : 0)
#define BE32(at) ((gsize)(at) + 4 <= size ? ((guint32)BE16(at) << 16 | BE16((at) + 2)) : 0)
        gsize offset = 0, head = 0, os2 = 0, post = 0;
        if (!memcmp(d, "ttcf", 4))
            offset = BE32(12 + 4 * index);
        for (int i = 0; i < BE16(offset + 4); i++) {
            gsize at = offset + 12 + 16 * i;
            if (at + 16 > size)
                break;
            if (!memcmp(d + at, "head", 4))
                head = BE32(at + 8);
            else if (!memcmp(d + at, "OS/2", 4))
                os2 = BE32(at + 8);
            else if (!memcmp(d + at, "post", 4))
                post = BE32(at + 8);
        }
        if (head && os2 && post) {
            m = g_new(int, 5);
            m[0] = BE16(os2 + 74);
            m[1] = BE16(os2 + 76);
            m[2] = BE16(head + 18);
            m[3] = (gint16)BE16(post + 8);
            m[4] = (gint16)BE16(post + 10);
        }
#undef BE16
#undef BE32
    }
    g_free(data);
    g_free(path);
    g_hash_table_insert(assets->metrics, g_strdup(file), m);
    return m;
}

static int scale(int value, int px, int em)
{
    int scaled = (abs(value) * px * 2 + em) / (2 * em);
    return value >= 0 ? scaled : -scaled;
}

typedef struct {
    PangoLayout *layout;
    int x;
} Run;

typedef struct {
    GArray *runs; /* Run */
    int width;
} Line;

typedef struct {
    GArray *lines; /* Line */
    int ascent, descent;
    int bold;      /* strikes to add */
    double shear;
    int box;       /* -1: none */
    char align;    /* 'l', 'c', 'r' */
} Block;

static gboolean wide(gunichar c)
{
    return g_unichar_iswide(c);
}

/* A Pango layout of TEXT and its advance as GDI takes it. */
static PangoLayout *shape(const char *text, int length, PangoFontDescription *font, int bold, int *advance)
{
    PangoLayout *layout = pango_layout_new(context);
    PangoRectangle logical;

    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, length);
    if (bold) {
        PangoAttrList *attributes = pango_attr_list_new();
        pango_attr_list_insert(attributes, pango_attr_letter_spacing_new(PANGO_SCALE));
        pango_layout_set_attributes(layout, attributes);
        pango_attr_list_unref(attributes);
    }
    pango_layout_get_extents(layout, NULL, &logical);
    /* Pango spaces bold letters between them only; GDI widens every advance. */
    *advance = (logical.width + PANGO_SCALE - 1) / PANGO_SCALE + bold;
    return layout;
}

/* The runs of wide or narrow characters of LINE (byte offsets); spaces stay with the run before them. */
static GArray *chunks(const char *line)
{
    GArray *out = g_array_new(FALSE, FALSE, sizeof(int) * 2);
    int start = -1;
    gboolean kind = FALSE;

    for (const char *p = line; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (start >= 0 && (c == ' ' || wide(c) == kind))
            continue;
        if (start >= 0) {
            int span[2] = {start, (int)(p - line)};
            g_array_append_vals(out, span, 1);
        }
        start = p - line;
        kind = wide(c);
    }
    if (start >= 0) {
        int span[2] = {start, (int)strlen(line)};
        g_array_append_vals(out, span, 1);
    }
    return out;
}

static int line_width(const char *line, PangoFontDescription *font, int bold)
{
    GArray *spans = chunks(line);
    int total = 0;

    for (guint i = 0; i < spans->len; i++) {
        int *span = &g_array_index(spans, int, i * 2), advance;
        g_object_unref(shape(line + span[0], span[1] - span[0], font, bold, &advance));
        total += advance;
    }
    g_array_unref(spans);
    return total;
}

static void wrap(GPtrArray *lines, const char *paragraph, PangoFontDescription *font, int bold, int width)
{
    GString *line = g_string_new(NULL);

    if (width < 0 || !*paragraph) {
        g_ptr_array_add(lines, g_strdup(paragraph));
        g_string_free(line, TRUE);
        return;
    }
    for (const char *p = paragraph; *p; p = g_utf8_next_char(p)) {
        int n = g_utf8_next_char(p) - p;
        if (line->len) {
            GString *longer = g_string_new(line->str);
            g_string_append_len(longer, p, n);
            if (line_width(longer->str, font, bold) > width) {
                g_ptr_array_add(lines, g_strdup(line->str));
                g_string_truncate(line, 0);
                if (!g_unichar_isspace(g_utf8_get_char(p)))
                    g_string_append_len(line, p, n);
                g_string_free(longer, TRUE);
                continue;
            }
            g_string_free(longer, TRUE);
        }
        g_string_append_len(line, p, n);
    }
    g_ptr_array_add(lines, g_string_free(line, FALSE));
}

static Block *layout(const char *text, int px, gboolean bold, gboolean italic, const char *family_name, int width,
                     char align)
{
    char *family = font_family(family_name ? family_name : assets->face);
    const char *style = NULL;
    int index = font_index(family);
    gboolean simulated;
    PangoFontDescription *font = pango_font_description_new();
    Block *block = g_new0(Block, 1);
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
    char **paragraphs = g_strsplit(text, "\n", -1);
    const int *m;

    if (bold || italic) {
        for (gsize i = 0; i < G_N_ELEMENTS(STYLE_FILES); i++)
            if (!strcmp(STYLE_FILES[i].family, family) && STYLE_FILES[i].bold == bold &&
                STYLE_FILES[i].italic == italic) {
                char *path = g_build_filename(assets->fonts, STYLE_FILES[i].file, NULL);
                if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
                    style = STYLE_FILES[i].file;
                g_free(path);
            }
    }
    simulated = index >= 0 && !style;
    /* Set, not parsed: from_string() takes the "Medium" of Franklin Gothic Medium for a weight. */
    pango_font_description_set_family(font, family);
    pango_font_description_set_absolute_size(font, px * PANGO_SCALE);
    if (bold && !simulated)
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
    if (italic && !simulated)
        pango_font_description_set_style(font, PANGO_STYLE_ITALIC);
    block->bold = bold && simulated ? 1 : 0;
    block->shear = italic && simulated ? 1.0 / 3 : 0;
    block->box = width;
    block->align = align;
    for (char **p = paragraphs; *p; p++)
        wrap(lines, *p, font, block->bold, width);
    g_strfreev(paragraphs);
    block->lines = g_array_new(FALSE, FALSE, sizeof(Line));
    for (guint i = 0; i < lines->len; i++) {
        const char *line = lines->pdata[i];
        GArray *spans = chunks(line);
        Line laid = {g_array_new(FALSE, FALSE, sizeof(Run)), 0};
        for (guint k = 0; k < spans->len; k++) {
            int *span = &g_array_index(spans, int, k * 2), advance;
            Run r = {shape(line + span[0], span[1] - span[0], font, block->bold, &advance), laid.width};
            g_array_append_val(laid.runs, r);
            laid.width += advance;
        }
        g_array_unref(spans);
        g_array_append_val(block->lines, laid);
    }
    g_ptr_array_unref(lines);
    pango_font_description_free(font);
    m = style ? win_metrics(style, 0) : index >= 0 ? win_metrics(FONT_FILES[index].file, FONT_FILES[index].index)
                                                   : NULL;
    if (m) {
        block->ascent = scale(m[0], px, m[2]);
        block->descent = scale(m[1], px, m[2]);
    } else {
        block->ascent = (int)lround(px * 0.86);
        if (fabs(px * 0.86 - floor(px * 0.86) - 0.5) < 1e-9) /* Python rounds half to even */
            block->ascent = (int)(2 * round(px * 0.86 / 2));
        block->descent = px - block->ascent;
    }
    g_free(family);
    return block;
}

static void block_free(Block *block)
{
    for (guint i = 0; i < block->lines->len; i++) {
        Line *line = &g_array_index(block->lines, Line, i);
        for (guint k = 0; k < line->runs->len; k++)
            g_object_unref(g_array_index(line->runs, Run, k).layout);
        g_array_unref(line->runs);
    }
    g_array_unref(block->lines);
    g_free(block);
}

static void block_size(const Block *block, int *width, int *height)
{
    int w = 0;
    for (guint i = 0; i < block->lines->len; i++)
        w = MAX(w, g_array_index(block->lines, Line, i).width);
    if (width)
        *width = w;
    if (height)
        *height = block->lines->len * (block->ascent + block->descent);
}

static void set_color(cairo_t *cr, const guint8 *c)
{
    cairo_set_source_rgb(cr, c[0] / 255.0, c[1] / 255.0, c[2] / 255.0);
}

static void draw_text(cairo_t *cr, const Block *block, int x, int y, const guint8 *color)
{
    cairo_save(cr);
    set_color(cr, color);
    pango_cairo_update_context(cr, context);
    for (guint row = 0; row < block->lines->len; row++) {
        const Line *line = &g_array_index(block->lines, Line, row);
        int baseline = y + block->ascent + row * (block->ascent + block->descent), offset = 0;
        if (block->box >= 0 && block->align != 'l') {
            offset = block->box - line->width;
            if (block->align == 'c')
                offset = fdiv(offset, 2);
        }
        cairo_save(cr);
        if (block->shear) {
            cairo_matrix_t shear;
            cairo_matrix_init(&shear, 1, 0, -block->shear, 1, block->shear * baseline, 0);
            cairo_transform(cr, &shear);
        }
        for (guint k = 0; k < line->runs->len; k++) {
            const Run *r = &g_array_index(line->runs, Run, k);
            PangoLayoutLine *first = pango_layout_get_line_readonly(r->layout, 0);
            for (int strike = 0; strike <= block->bold; strike++) {
                cairo_move_to(cr, x + offset + r->x + strike, baseline);
                pango_cairo_show_layout_line(cr, first);
            }
        }
        cairo_restore(cr);
    }
    cairo_restore(cr);
}

/* ---- the screen (welcome.Screen, mode "list", one user) -------------------------------- */

typedef struct {
    int dpi;
    char *name, *display, *picture_path, *note;
    Bitmap *picture;
    gboolean picture_tried;
    gboolean hover, selected, prompt, error, caret;
    GString *password;
} LockScreen;

static LockScreen screen;

static int px(int value)
{
    return fdiv(value * screen.dpi + 48, 96);
}

static int pt(int points)
{
    return fdiv(points * screen.dpi + 36, 72);
}

static int bottom_band(void)
{
    int total = 0;
    for (gsize i = 0; i < G_N_ELEMENTS(BOTTOM_PARTS); i++)
        total += px(BOTTOM_PARTS[i]);
    return total;
}

typedef struct {
    int top, center, left, divider, item, list_x;
} Geometry;

static Geometry geometry(int width, int height)
{
    Geometry g;
    int panel = px(PANEL);

    g.top = px(TOP);
    g.center = fdiv(g.top + height - bottom_band(), 2);
    g.left = fdiv(width, 2) - 2 - panel - fdiv(panel - PANEL, 2);
    g.divider = g.left + panel;
    g.item = g.center - fdiv(px(ITEM), 2);
    g.list_x = g.divider + px(1 + 26);
    return g;
}

static Block *name_layout(void)
{
    char *face = assets->account_face;
    return layout(screen.display, pt(string_int(45, 12)), FALSE, FALSE, face, -1, 'l');
}

static int name_width(void)
{
    Block *b = name_layout();
    int w;
    block_size(b, &w, NULL);
    block_free(b);
    return w;
}

static gboolean item_at(int width, int height, int x, int y)
{
    Geometry g = geometry(width, height);
    int right = g.divider + px(PANEL);

    if (g.list_x <= x && x < right && g.item <= y && y < g.item + px(ITEM)) {
        if (screen.selected && y >= g.item + px(5 + 2 + 58 + 2))
            return FALSE;
        /* Only the picture and the name take the pointer, as in XP. */
        return x < g.list_x + px(7 + 58 + 7) + name_width() || screen.selected;
    }
    return FALSE;
}

typedef struct {
    int x, y, w, h;
} Rect;

static void password_rects(int width, int height, Rect *edit, Rect *go)
{
    Geometry g = geometry(width, height);
    int x = g.list_x + px(71);
    /* The edit is as tall as its Arial 16pt line and borders; above 96 DPI XP's
     * edit is a pixel lower than 29 scaled. */
    int h = px(29) - (screen.dpi > 96), row = g.item + px(ITEM) - h;

    *edit = (Rect){x, row, px(163), h};
    *go = (Rect){x + px(163) + 2 * px(5), row + px(1), px(26), px(26)};
}

static void fill(cairo_t *cr, const guint8 *color, int x, int y, int w, int h)
{
    set_color(cr, color);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

static void blit(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, gboolean nearest)
{
    if (w <= 0 || h <= 0)
        return;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, (double)w / b->width, (double)h / b->height);
    cairo_set_source_surface(cr, b->surface, 0, 0);
    if (nearest)
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
}

/* Stretch B over the rectangle keeping its borders (left, top, right, bottom). */
static void nine(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, int left, int top, int right, int bottom)
{
    int bw = b->width, bh = b->height;
    int columns[3][4] = {{0, left, x, left}, {left, bw - left - right, x + left, w - left - right},
                         {bw - right, right, x + w - right, right}};
    int rows[3][4] = {{0, top, y, top}, {top, bh - top - bottom, y + top, h - top - bottom},
                      {bh - bottom, bottom, y + h - bottom, bottom}};

    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            int sx = columns[c][0], sw = columns[c][1], dx = columns[c][2], dw = columns[c][3];
            int sy = rows[r][0], sh = rows[r][1], dy = rows[r][2], dh = rows[r][3];
            if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
                continue;
            cairo_save(cr);
            cairo_rectangle(cr, dx, dy, dw, dh);
            cairo_clip(cr);
            cairo_translate(cr, dx, dy);
            cairo_scale(cr, (double)dw / sw, (double)dh / sh);
            cairo_set_source_surface(cr, b->surface, -sx, -sy);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
            cairo_paint(cr);
            cairo_restore(cr);
        }
}

/* A balloon tip, as XP shows under the password box (welcome.Screen.draw_balloon). */
static void draw_balloon(cairo_t *cr, int tip_x, int tip_y)
{
    char *title_text = string(10), *body_text = string(8), **parts;
    Block *title, *body;
    int tw, th, bw, bh, left = tip_x - 16, top = tip_y + 19, width, height;
    static const int inset[] = {5, 3, 2, 1, 1};
    int first, count;
    int *x0, *x1;

    parts = g_strsplit(body_text, "\\n", -1);
    g_free(body_text);
    body_text = g_strjoinv("\n", parts);
    g_strfreev(parts);
    title = layout(title_text, fdiv(assets->system_size * 96 + 36, 72), TRUE, FALSE, assets->system_face, -1, 'l');
    body = layout(body_text, fdiv(assets->system_size * 96 + 36, 72), FALSE, FALSE, assets->system_face, -1, 'l');
    block_size(title, &tw, &th);
    block_size(body, &bw, &bh);
    width = MAX(36 + tw, 12 + bw) + 13;
    height = 30 + bh + 10;
    first = tip_y;
    count = top + height - tip_y;
    x0 = g_new(int, count);
    x1 = g_new(int, count);
    for (int r = tip_y; r < top; r++)
        x0[r - first] = tip_x, x1[r - first] = tip_x + r - tip_y + 1;
    for (int r = 0; r < height; r++) {
        int near = MIN(r, height - 1 - r), edge = near < 5 ? inset[near] : 0;
        x0[top + r - first] = left + edge;
        x1[top + r - first] = left + width - edge;
    }
#define INSIDE(xx, yy) ((yy) >= first && (yy) < first + count && x0[(yy) - first] <= (xx) && (xx) < x1[(yy) - first])
    cairo_save(cr);
    for (int i = 0; i < count; i++) {
        int y = first + i;
        cairo_set_source_rgb(cr, 1, 1, 225 / 255.0);
        cairo_rectangle(cr, x0[i], y, x1[i] - x0[i], 1);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        for (int x = x0[i]; x < x1[i]; x++) {
            gboolean all = TRUE;
            for (int dx = -1; dx <= 1; dx++)
                for (int dy = -1; dy <= 1; dy++)
                    all &= INSIDE(x + dx, y + dy);
            if (!all)
                cairo_rectangle(cr, x, y, 1, 1);
        }
        cairo_fill(cr);
    }
#undef INSIDE
    /* The error icon is drawn, not taken from user32. */
    {
        int ix = left + 11, iy = top + 9;
        cairo_arc(cr, ix + 7.5, iy + 7.5, 7, 0, 6.2832);
        cairo_set_source_rgb(cr, 0.86, 0.1, 0.1);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_set_line_width(cr, 2);
        cairo_move_to(cr, ix + 4.5, iy + 4.5);
        cairo_line_to(cr, ix + 10.5, iy + 10.5);
        cairo_move_to(cr, ix + 10.5, iy + 4.5);
        cairo_line_to(cr, ix + 4.5, iy + 10.5);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    draw_text(cr, title, left + 36, top + 11, BLACK);
    draw_text(cr, body, left + 12, top + 30, BLACK);
    block_free(title);
    block_free(body);
    g_free(x0);
    g_free(x1);
    g_free(title_text);
    g_free(body_text);
}

static void draw_password(cairo_t *cr, int width, int height)
{
    Rect edit, go;
    char *label_text = string(6), *label_face = string(48), *dots;
    Block *label, *dot_block;
    int lw, lh, tx, ty, count = g_utf8_strlen(screen.password->str, -1);
    GString *bullets = g_string_new(NULL);

    password_rects(width, height, &edit, &go);
    label = layout(label_text, pt(string_int(47, 9)), FALSE, FALSE, *label_face ? label_face : NULL, -1, 'l');
    block_size(label, &lw, &lh);
    draw_text(cr, label, edit.x + px(3 + INSET), edit.y - px(3) - lh, WHITE);
    nine(cr, bitmap(102, KEY_MAGENTA, FALSE), edit.x, edit.y, edit.w, edit.h, 3, 3, 5, 5);
    /* The EDIT control leaves 6px before the first character of Arial 16pt. */
    for (int i = 0; i < count; i++)
        g_string_append(bullets, "●");
    dots = g_string_free(bullets, FALSE);
    dot_block = layout(dots, pt(16), FALSE, FALSE, "Arial", -1, 'l');
    tx = edit.x + px(3 + 6);
    ty = edit.y + px(3);
    cairo_save(cr);
    cairo_rectangle(cr, edit.x + px(3), edit.y + px(3), edit.w - px(8), edit.h - px(8));
    cairo_clip(cr);
    if (count)
        draw_text(cr, dot_block, tx, ty, BLACK);
    if (screen.caret) {
        int dw = 0;
        if (count)
            block_size(dot_block, &dw, NULL);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, tx + dw, ty, 1, dot_block->ascent + dot_block->descent);
        cairo_fill(cr);
    }
    cairo_restore(cr);
    blit(cr, bitmap(103, KEY_CORNER, FALSE), go.x, go.y, go.w, go.h, TRUE);
    if (screen.error)
        draw_balloon(cr, edit.x + fdiv(edit.w, 2) - 1, edit.y + fdiv(edit.h, 2));
    block_free(label);
    block_free(dot_block);
    g_free(dots);
    g_free(label_text);
    g_free(label_face);
}

static void draw_user(cairo_t *cr, int width, int height, const Geometry *g)
{
    int x = g->list_x, top = g->item;
    gboolean lit_frame = screen.selected || screen.hover;
    Bitmap *frame = bitmap(lit_frame ? 119 : 113, KEY_NONE, TRUE);
    int fx = x + 5 + 2, fy = top + 5 + 2, nh, name_x = x + px(5 + 2 + 58 + 7) + INSET;
    Block *name;

    if (screen.selected)
        /* The list keeps 5px free on its right. */
        nine(cr, bitmap(112, KEY_MAGENTA, FALSE), x, top, g->divider + px(PANEL) - px(5) - x, px(72), 8, 8, 0, 8);
    /* The picture's frame keeps its 7px offset at every DPI. */
    blit(cr, frame, fx, fy, px(frame->width), px(frame->height), screen.dpi == 96);
    if (screen.picture_path && !screen.picture_tried) {
        screen.picture_tried = TRUE;
        screen.picture = picture(screen.picture_path);
        if (!screen.picture)
            log_line("cannot read %s", screen.picture_path);
    }
    if (screen.picture)
        blit(cr, screen.picture, fx + px(5), fy + px(5), px(48), px(48), FALSE);
    name = name_layout();
    draw_text(cr, name, name_x, fy, TEXT);
    block_size(name, NULL, &nh);
    /* The password's label takes the place of the account's note. */
    if (!(screen.selected && (screen.prompt || screen.error)) && screen.note && *screen.note) {
        Block *note = layout(screen.note, pt(string_int(46, 9)), TRUE, FALSE, assets->account_face, -1, 'l');
        draw_text(cr, note, name_x, fy + nh, screen.selected ? TEXT : STATUS);
        block_free(note);
    }
    block_free(name);
    if (screen.selected && (screen.prompt || screen.error))
        draw_password(cr, width, height);
}

static void draw(cairo_t *cr, int width, int height)
{
    Geometry g = geometry(width, height);
    int top_band = px(TOP), bottom = bottom_band(), panel = px(PANEL), right = g.left + panel;
    gboolean smooth = screen.dpi != 96;
    Bitmap *glow, *logo;

    /* Bands. */
    fill(cr, TOP_COLOR, 0, 0, width, top_band);
    blit(cr, bitmap(125, KEY_NONE, FALSE), 0, top_band - px(2), width, px(2), TRUE);
    fill(cr, BACKGROUND, 0, top_band, width, height - bottom - top_band);
    {
        /* GradientFill steps each channel in 12.20 fixed point. */
        int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, width), steps[3];
        guint8 *row = g_malloc0(stride);
        cairo_surface_t *gradient;
        for (int c = 0; c < 3; c++)
            steps[c] = fdiv((BOTTOM_RIGHT[c] - BOTTOM_LEFT[c]) * (1 << 20), width);
        for (int x = 0; x < width; x++)
            for (int c = 0; c < 3; c++) {
                gint64 value = ((gint64)BOTTOM_LEFT[c] << 20) + (gint64)x * steps[c];
                row[4 * x + 2 - c] = (guint8)(value >> 20);
            }
        gradient = cairo_image_surface_create_for_data(row, CAIRO_FORMAT_RGB24, width, 1, stride);
        cairo_save(cr);
        cairo_rectangle(cr, 0, height - bottom, width, bottom);
        cairo_clip(cr);
        cairo_translate(cr, 0, height - bottom);
        cairo_scale(cr, 1, bottom);
        cairo_set_source_surface(cr, gradient, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_surface_destroy(gradient);
        g_free(row);
    }
    blit(cr, bitmap(126, KEY_NONE, FALSE), 0, height - bottom, width, px(2), TRUE);
    glow = bitmap(100, KEY_NONE, FALSE);
    blit(cr, glow, 0, top_band, px(glow->width), px(glow->height), !smooth);

    /* Left panel: the logo keeps its size at every DPI; the message wraps at the same width. */
    logo = bitmap(123, KEY_CORNER, FALSE);
    {
        char *message = string(22);
        Block *text = layout(message, pt(string_int(45, 12)), FALSE, FALSE, NULL, MESSAGE, 'r');
        int h, top;
        block_size(text, NULL, &h);
        top = g.center - fdiv(logo->height + px(20) + h, 2);
        blit(cr, logo, right - px(20) - logo->width, top, logo->width, logo->height, TRUE);
        draw_text(cr, text, right - px(40) - MESSAGE - px(INSET), top + logo->height + px(20), TEXT);
        block_free(text);
        g_free(message);
    }

    /* Right panel. */
    blit(cr, bitmap(124, KEY_NONE, FALSE), g.divider, top_band, px(1), height - bottom - top_band, TRUE);
    draw_user(cr, width, height, &g);

    /* Bottom band: no "Turn off computer" on the lock screen, the hint on the right. */
    {
        int y = height - bottom + px(2) + px(20);
        char *hint = string(25), **parts = g_strsplit(hint, "\\n", -1), *joined = g_strjoinv("\n", parts);
        Block *text = layout(joined, pt(string_int(43, 9)), FALSE, FALSE, assets->bottom_face, px(325 - 18), 'l');
        draw_text(cr, text, width - px(25 + 325 - 18) + INSET, y, WHITE);
        block_free(text);
        g_free(joined);
        g_strfreev(parts);
        g_free(hint);
    }
}

static cairo_surface_t *render(int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);

    draw(cr, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

/* ---- setting up -------------------------------------------------------------------------- */

/* A string value of KEY in a small JSON object, or NULL. */
static char *json_value(const char *text, const char *key)
{
    char *pattern = g_strdup_printf("\"%s\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"", key);
    GRegex *regex = g_regex_new(pattern, 0, 0, NULL);
    GMatchInfo *match;
    char *value = NULL;

    if (g_regex_match(regex, text, 0, &match)) {
        char *raw = g_match_info_fetch(match, 1);
        value = g_strcompress(raw);
        g_free(raw);
    }
    g_match_info_free(match);
    g_regex_unref(regex);
    g_free(pattern);
    return value;
}

/* fontconfig pointed at the XP fonts, as welcome.fontconfig() writes it. */
static void use_fonts(const char *root, gboolean english)
{
    const char *cache_home = g_get_user_cache_dir();
    char *directory = g_build_filename(cache_home, "win4wine", "welcome", NULL), *fonts, *path, *text;
    char *real_fonts, *real_directory;
    GString *rules = g_string_new(NULL);
    static const struct {
        const char *family;
        int size;
    } bitmaps[] = {{"MS UI Gothic", 24}, {"Arial", 17}};
    static const char *const hinted[] = {"Arial", "Tahoma", "Franklin Gothic Medium", "Microsoft Sans Serif"};

    if (english)
        /* GDI's TrueType hinting, as FreeType's older interpreter does it. */
        g_setenv("FREETYPE_PROPERTIES", "truetype:interpreter-version=35", FALSE);
    g_mkdir_with_parents(directory, 0755);
    fonts = g_build_filename(root, "fonts", NULL);
    real_fonts = realpath(fonts, NULL);
    real_directory = realpath(directory, NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(bitmaps); i++)
        g_string_append_printf(rules,
                               "\n  <match target=\"font\">\n    <test name=\"family\"><string>%s</string></test>\n"
                               "    <test name=\"pixelsize\" compare=\"less_eq\"><double>%d</double></test>\n"
                               "    <edit name=\"antialias\" mode=\"assign\"><bool>false</bool></edit>\n"
                               "    <edit name=\"embeddedbitmap\" mode=\"assign\"><bool>true</bool></edit>\n"
                               "    <edit name=\"hintstyle\" mode=\"assign\"><const>hintfull</const></edit>\n"
                               "  </match>",
                               bitmaps[i].family, bitmaps[i].size);
    if (english)
        for (gsize i = 0; i < G_N_ELEMENTS(hinted); i++)
            g_string_append_printf(rules,
                                   "\n  <match target=\"font\">\n    <test name=\"family\"><string>%s</string></test>\n"
                                   "    <edit name=\"hinting\" mode=\"assign\"><bool>true</bool></edit>\n"
                                   "    <edit name=\"autohint\" mode=\"assign\"><bool>false</bool></edit>\n"
                                   "    <edit name=\"hintstyle\" mode=\"assign\"><const>hintfull</const></edit>\n"
                                   "    <edit name=\"rgba\" mode=\"assign\"><const>none</const></edit>\n"
                                   "  </match>",
                                   hinted[i]);
    text = g_strdup_printf("<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                           "<fontconfig>\n  <include ignore_missing=\"yes\">/etc/fonts/fonts.conf</include>\n"
                           "  <dir>%s</dir>\n  <cachedir>%s/cache</cachedir>%s\n</fontconfig>\n",
                           real_fonts ? real_fonts : fonts, real_directory ? real_directory : directory, rules->str);
    path = g_build_filename(directory, "fonts.conf", NULL);
    g_file_set_contents(path, text, -1, NULL);
    g_setenv("FONTCONFIG_FILE", path, TRUE);
    g_free(path);
    g_free(text);
    g_string_free(rules, TRUE);
    free(real_fonts);
    free(real_directory);
    g_free(fonts);
    g_free(directory);
}

/* The assets and the screen with the session's user alone; FALSE with a message when something is missing. */
static gboolean setup(const char *assets_option, int dpi)
{
    static const char *const required[] = {"system32/logonui.exe", "system32/msgina.dll", "system32/winlogon.exe",
                                           "fonts/msgothic.ttc"};
    char *config = NULL, *root = NULL, *picture_name = NULL, *path;
    struct passwd *entry = getpwuid(getuid());
    PangoFontMap *fontmap;
    cairo_font_options_t *options;

    if (g_file_get_contents(CONFIG, &config, NULL, NULL) || !assets_option) {
        if (!config) {
            log_line("cannot lock the screen: %s is missing", CONFIG);
            return FALSE;
        }
        root = json_value(config, "assets");
        picture_name = json_value(config, "picture");
    } else {
        root = g_strdup(assets_option);
    }
    g_free(config);
    if (!root) {
        log_line("cannot lock the screen: no assets");
        return FALSE;
    }
    for (gsize i = 0; i < G_N_ELEMENTS(required); i++) {
        path = g_build_filename(root, required[i], NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            log_line("cannot lock the screen: missing %s", path);
            g_free(path);
            return FALSE;
        }
        g_free(path);
    }
    assets = g_new0(Assets, 1);
    assets->root = root;
    assets->fonts = g_build_filename(root, "fonts", NULL);
    path = g_build_filename(root, "system32/logonui.exe", NULL);
    assets->logonui = resources_open(path);
    g_free(path);
    if (!assets->logonui) {
        log_line("cannot lock the screen: logonui.exe is no PE file");
        return FALSE;
    }
    assets->bitmaps = g_hash_table_new(g_str_hash, g_str_equal);
    assets->metrics = g_hash_table_new(g_str_hash, g_str_equal);
    /* The faces logonui's UI file names: rcstr(1), (2) and (3). */
    assets->face = string(1);
    if (!*assets->face) {
        g_free(assets->face);
        assets->face = g_strdup("MS UI Gothic");
    }
    assets->bottom_face = string(2);
    if (!*assets->bottom_face) {
        g_free(assets->bottom_face);
        assets->bottom_face = g_strdup(assets->face);
    }
    assets->account_face = string(3);
    if (!*assets->account_face) {
        g_free(assets->account_face);
        assets->account_face = g_strdup(assets->face);
    }
    {
        gboolean japanese = has_japanese(assets->logonui);
        /* The font of balloons: Japanese XP's MS UI Gothic 9pt, English XP's Tahoma 8pt. */
        assets->system_face = japanese ? "MS UI Gothic" : "Tahoma";
        assets->system_size = japanese ? 9 : 8;
        use_fonts(root, !japanese);
    }
    fontmap = pango_cairo_font_map_get_default();
    context = pango_font_map_create_context(fontmap);
    pango_cairo_context_set_resolution(context, 96);
    options = cairo_font_options_create();
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_ON);
    pango_cairo_context_set_font_options(context, options);
    cairo_font_options_destroy(options);

    screen.dpi = dpi;
    screen.name = g_strdup(entry ? entry->pw_name : "?");
    {
        char **gecos = g_strsplit(entry && entry->pw_gecos ? entry->pw_gecos : "", ",", 2);
        screen.display = g_strdup(gecos[0] && *gecos[0] ? gecos[0] : screen.name);
        g_strfreev(gecos);
    }
    {
        char *own[] = {g_build_filename("/var/lib/AccountsService/icons", screen.name, NULL),
                       g_build_filename(entry ? entry->pw_dir : g_get_home_dir(), ".face", NULL)};
        for (int i = 0; i < 2; i++) {
            if (!screen.picture_path && g_file_test(own[i], G_FILE_TEST_IS_REGULAR) && !access(own[i], R_OK))
                screen.picture_path = g_strdup(own[i]);
            g_free(own[i]);
        }
        if (!screen.picture_path)
            screen.picture_path = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    }
    g_free(picture_name);
    screen.prompt = TRUE;
    screen.caret = TRUE;
    screen.password = g_string_new(NULL);
    screen.note = g_strdup("");
    return TRUE;
}

/* The note under the name: "N programs running." */
static void set_note(int count)
{
    char *text = string(count == 1 ? 29 : 30), **parts;

    g_free(screen.note);
    if (count && *text) {
        char *number = g_strdup_printf("%d", count);
        parts = g_strsplit(text, "%d", -1);
        screen.note = g_strjoinv(number, parts);
        g_strfreev(parts);
        g_free(number);
    } else {
        screen.note = g_strdup("");
    }
    g_free(text);
}

/* Draw off screen what the lock screen will show, so that its images and fonts
 * are loaded: the list with the note, then the password box with the balloon. */
static void warm(void)
{
    cairo_surface_t *surface;

    set_note(2);
    surface = render(1024, 600);
    cairo_surface_destroy(surface);
    screen.selected = TRUE;
    screen.error = TRUE;
    surface = render(1024, 600);
    cairo_surface_destroy(surface);
    screen.selected = screen.error = FALSE;
    set_note(0);
}

/* ---- PAM, through dlopen (no headers needed) ------------------------------------------ */

struct pam_message {
    int msg_style;
    const char *msg;
};
struct pam_response {
    char *resp;
    int resp_retcode;
};
struct pam_conv {
    int (*conv)(int, const struct pam_message **, struct pam_response **, void *);
    void *appdata_ptr;
};

static int converse(int count, const struct pam_message **messages, struct pam_response **responses, void *data)
{
    struct pam_response *answers = calloc(count, sizeof *answers);

    if (!answers)
        return 5; /* PAM_BUF_ERR */
    for (int i = 0; i < count; i++)
        if (messages[i]->msg_style == 1) { /* PAM_PROMPT_ECHO_OFF */
            answers[i].resp = strdup(data);
            if (!answers[i].resp) {
                for (int k = 0; k < i; k++)
                    free(answers[k].resp);
                free(answers);
                return 19; /* PAM_CONV_ERR */
            }
        }
    *responses = answers;
    return 0;
}

/* Whether PASSWORD is the user's. A wrong one takes about two seconds (pam_unix's delay). */
static gboolean pam_check(const char *user, const char *password)
{
    static void *library;
    int (*start)(const char *, const char *, const struct pam_conv *, void **);
    int (*authenticate)(void *, int), (*account)(void *, int), (*end)(void *, int);
    struct pam_conv conversation = {converse, (void *)password};
    void *handle = NULL;
    int status;

    if (!library && !(library = dlopen("libpam.so.0", RTLD_NOW))) {
        log_line("no libpam.so.0");
        return FALSE;
    }
    start = dlsym(library, "pam_start");
    authenticate = dlsym(library, "pam_authenticate");
    account = dlsym(library, "pam_acct_mgmt");
    end = dlsym(library, "pam_end");
    if (!start || !authenticate || !account || !end)
        return FALSE;
    if (start(SERVICE, user, &conversation, &handle) != 0)
        return FALSE;
    status = authenticate(handle, 0);
    if (status == 0) {
        status = account(handle, 0);
        /* An expired password must still unlock: it cannot be changed here. */
        if (status == 12) /* PAM_NEW_AUTHTOK_REQD */
            status = 0;
    }
    end(handle, status);
    return status == 0;
}

/* ---- the lock -------------------------------------------------------------------------- */

typedef enum { WAIT, BEHIND, FRONT } State;

static Display *d;
static Window root, window, saver;
static int width, height, depth;
static State state = WAIT;
static gboolean grabbed, hand, dirty = TRUE;
static gint64 grab_at, grab_since, blink_at, settle_at, started;
static double grace;
static Cursor cursor_default, cursor_pointer;
static Pixmap pixmap;
static GC gc;
static cairo_surface_t *frames[2];   /* the screen with the caret off and on */
static guint8 *shown;               /* what the X server has, row by row */
static int finished[2] = {-1, -1};   /* the PAM thread's pipe */
static pthread_t checker;
static gboolean checking, result;
static char *secret;
static Atom atom_lock, atom_client_list, atom_class, atom_state, atom_skip, atom_type, atom_dock, atom_desktop;
static guint32 (*keysym_to_utf32)(guint32);

static int ignore_errors(Display *display, XErrorEvent *event)
{
    return 0; /* a window that went meanwhile */
}

static void refresh(void)
{
    for (int i = 0; i < 2; i++)
        if (frames[i]) {
            cairo_surface_destroy(frames[i]);
            frames[i] = NULL;
        }
    dirty = TRUE;
}

/* Draw the screen, and send the X server the rows that changed. */
static void draw_screen(void)
{
    int caret = screen.caret ? 1 : 0, stride, top, bottom;
    guint8 *data;
    XImage *image;

    dirty = FALSE;
    /* A blinking caret goes between two images. */
    if (!frames[caret])
        frames[caret] = render(width, height);
    data = cairo_image_surface_get_data(frames[caret]);
    stride = cairo_image_surface_get_stride(frames[caret]);
    if (!pixmap) {
        pixmap = XCreatePixmap(d, root, width, height, depth);
        top = 0, bottom = height;
        g_free(shown);
        shown = g_malloc((gsize)stride * height);
    } else {
        top = -1, bottom = -1;
        for (int y = 0; y < height; y++)
            if (memcmp(data + (gsize)y * stride, shown + (gsize)y * stride, stride)) {
                if (top < 0)
                    top = y;
                bottom = y + 1;
            }
        if (top < 0)
            return;
    }
    image = XCreateImage(d, DefaultVisual(d, DefaultScreen(d)), depth, ZPixmap, 0,
                         (char *)data + (gsize)top * stride, width, bottom - top, 32, stride);
    XPutImage(d, pixmap, gc, image, 0, 0, 0, top, width, bottom - top);
    image->data = NULL;
    XDestroyImage(image);
    memcpy(shown + (gsize)top * stride, data + (gsize)top * stride, (gsize)(bottom - top) * stride);
    /* Set again: the server may have copied the pixmap. */
    XSetWindowBackgroundPixmap(d, window, pixmap);
    XClearArea(d, window, 0, top, width, bottom - top, False);
}

static void resize(int w, int h)
{
    width = w, height = h;
    XResizeWindow(d, window, w, h);
    if (pixmap) {
        XFreePixmap(d, pixmap);
        pixmap = 0;
    }
    refresh();
}

static unsigned char *property(Window w, Atom name, Atom type, unsigned long *count)
{
    Atom actual;
    int format;
    unsigned long after;
    unsigned char *value = NULL;

    *count = 0;
    if (XGetWindowProperty(d, w, name, 0, 4096, False, type, &actual, &format, count, &after, &value) != Success ||
        actual == None) {
        if (value)
            XFree(value);
        *count = 0;
        return NULL;
    }
    return value;
}

static gboolean has_atom(Window w, Atom name, Atom wanted1, Atom wanted2)
{
    unsigned long count;
    Atom *atoms = (Atom *)property(w, name, XA_ATOM, &count);
    gboolean found = FALSE;

    for (unsigned long i = 0; atoms && i < count; i++)
        found |= atoms[i] == wanted1 || (wanted2 && atoms[i] == wanted2);
    if (atoms)
        XFree(atoms);
    return found;
}

/* The WM_CLASS instance name, lower case, or NULL. */
static char *instance(Window w)
{
    XClassHint hint = {NULL, NULL};
    char *name = NULL;

    if (XGetClassHint(d, w, &hint)) {
        name = hint.res_name ? g_ascii_strdown(hint.res_name, -1) : NULL;
        if (hint.res_name)
            XFree(hint.res_name);
        if (hint.res_class)
            XFree(hint.res_class);
    }
    return name;
}

/* The windows that have a button on the taskbar, as far as X tells them apart. */
static int programs(void)
{
    unsigned long count, n;
    Window *clients = (Window *)property(root, atom_client_list, XA_WINDOW, &count);
    int found = 0;

    for (unsigned long i = 0; clients && i < count; i++) {
        Window w = clients[i], owner;
        unsigned char *raw = property(w, atom_class, AnyPropertyType, &n);
        char *class_name = raw ? g_ascii_strdown((char *)raw, n) : g_strdup(""), *names = instance(w);
        gboolean skip = !strcmp(class_name, "shell_traywnd") || !strcmp(class_name, "progman") ||
                        !strcmp(class_name, "workerw") || XGetTransientForHint(d, w, &owner) ||
                        has_atom(w, atom_state, atom_skip, 0) || has_atom(w, atom_type, atom_dock, atom_desktop) ||
                        (names && g_str_has_suffix(names, ".scr"));
        if (raw)
            XFree(raw);
        g_free(class_name);
        g_free(names);
        found += !skip;
    }
    if (clients)
        XFree(clients);
    return found;
}

static void reset(void)
{
    screen.selected = screen.hover = screen.error = FALSE;
    screen.prompt = FALSE;
    g_string_truncate(screen.password, 0);
    refresh();
}

static void grab(void)
{
    int keyboard, pointer;
    gint64 now;

    grab_at = 0;
    keyboard = XGrabKeyboard(d, window, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    pointer = XGrabPointer(d, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                           GrabModeAsync, None, cursor_default, CurrentTime);
    if (keyboard == GrabSuccess && pointer == GrabSuccess) {
        XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
        hand = FALSE;
        if (!grabbed) {
            grabbed = TRUE;
            report("locked");
        }
        return;
    }
    /* Another program holds one, such as an open menu: it lets go when it
     * notices that it lost the focus. */
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    now = g_get_monotonic_time();
    grab_at = now + (now - grab_since < GRAB_HURRY_US ? GRAB_FAST_US : GRAB_SLOW_US);
}

static void ungrab(void)
{
    XUngrabKeyboard(d, CurrentTime);
    XUngrabPointer(d, CurrentTime);
    grabbed = FALSE;
    grab_at = 0;
}

static void front(void)
{
    state = FRONT;
    saver = 0;
    settle_at = 0;
    reset();
    set_note(programs());
    draw_screen();
    XMapRaised(d, window);
    XSync(d, False);
    grab_since = g_get_monotonic_time();
    grab();
}

/* Whether W is a screen saver that covers the screen. */
static gboolean saver_window(Window w)
{
    char *names = instance(w);
    XWindowAttributes attributes;
    gboolean yes = names && g_str_has_suffix(names, ".scr") && XGetWindowAttributes(d, w, &attributes) &&
                   attributes.map_state == IsViewable && attributes.width >= width && attributes.height >= height;

    g_free(names);
    return yes;
}

static Window find_saver(void)
{
    Window parent, root_return, *children = NULL, found = 0;
    unsigned int count = 0;

    if (XQueryTree(d, root, &root_return, &parent, &children, &count)) {
        for (int i = (int)count - 1; i >= 0 && !found; i--)
            if (saver_window(children[i]))
                found = children[i];
        if (children)
            XFree(children);
    }
    return found;
}

static void stack_below(Window sibling)
{
    XWindowChanges changes = {.sibling = sibling, .stack_mode = Below};
    XConfigureWindow(d, window, CWSibling | CWStackMode, &changes);
}

/* Wait below the screen saver's window, without the keyboard and the pointer. */
static void behind(Window w)
{
    gboolean first = state != BEHIND;

    if (state == FRONT) {
        ungrab();
        reset();
    }
    state = BEHIND;
    saver = w;
    settle_at = 0;
    stack_below(w);
    if (first) {
        draw_screen();
        XMapWindow(d, window);
        stack_below(w);
        report("behind");
    }
    XSync(d, False);
}

static void unlock(void)
{
    XUnmapWindow(d, window);
    ungrab();
    XSync(d, False);
    exit(0);
}

static void saver_gone(void)
{
    if (grace > 0 && (g_get_monotonic_time() - started) / 1e6 < grace)
        unlock();
    front();
}

static void command(const char *word)
{
    if (!strcmp(word, "yield") && state == FRONT) {
        grace = 0;
        ungrab();
        reset();
        state = BEHIND; /* its window raises itself above */
        saver = 0;
        draw_screen();
    } else if (!strcmp(word, "lock")) {
        grace = 0;
    } else if (!strcmp(word, "saver-ended") && state != FRONT) {
        saver_gone();
    }
}

static void select_user(gboolean on)
{
    screen.selected = on;
    g_string_truncate(screen.password, 0);
    screen.error = FALSE;
    screen.caret = TRUE;
    screen.prompt = on;
    refresh();
}

static void *check_password(void *data)
{
    char byte = '.';

    result = pam_check(screen.name, secret);
    if (write(finished[1], &byte, 1) < 0) {
        /* the main loop notices nothing: it waits */
    }
    return NULL;
}

static void submit(void)
{
    if (!screen.prompt || checking)
        return;
    screen.prompt = screen.error = FALSE;
    g_free(secret);
    secret = g_strdup(screen.password->str);
    checking = TRUE;
    if (pthread_create(&checker, NULL, check_password, NULL)) {
        checking = FALSE;
        result = FALSE;
    }
    refresh();
}

static void checked(void)
{
    char byte;

    if (read(finished[0], &byte, 1) < 0)
        return;
    pthread_join(checker, NULL);
    checking = FALSE;
    if (secret) {
        memset(secret, 0, strlen(secret));
        g_free(secret);
        secret = NULL;
    }
    if (result)
        unlock();
    if (state != FRONT)
        return;
    /* XP: the balloon says the password was wrong; the box is empty again. */
    if (screen.selected) {
        screen.error = screen.prompt = TRUE;
        g_string_truncate(screen.password, 0);
        screen.caret = TRUE;
        refresh();
    }
}

static gboolean printable(gunichar c)
{
    GUnicodeType type = g_unichar_type(c);
    return c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
                         type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
                         type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                         type == G_UNICODE_SPACE_SEPARATOR);
}

/* welcomeinput.Input.key(), for the lock's one user. */
static void key(const char *name, gunichar character)
{
    if (screen.selected && screen.prompt) {
        if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter")) {
            submit();
        } else if (!strcmp(name, "Escape")) {
            select_user(FALSE);
        } else if (!strcmp(name, "BackSpace")) {
            if (screen.password->len) {
                const char *last = g_utf8_prev_char(screen.password->str + screen.password->len);
                g_string_truncate(screen.password, last - screen.password->str);
            }
        } else if (character && printable(character) && g_utf8_strlen(screen.password->str, -1) < LONGEST) {
            g_string_append_unichar(screen.password, character);
            screen.error = FALSE;
        }
        screen.caret = TRUE;
        refresh();
        return;
    }
    if (!strcmp(name, "Up") || !strcmp(name, "Down")) {
        screen.hover = TRUE;
        refresh();
    } else if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "space")) {
        select_user(TRUE);
    } else if (!strcmp(name, "Escape") && screen.selected) {
        select_user(FALSE);
    }
}

static void keyboard(XKeyEvent *event)
{
    KeySym keysym = NoSymbol;
    unsigned int modifiers;
    const char *name;
    gunichar code = 0;

    if (!XkbLookupKeySym(d, event->keycode, event->state, &modifiers, &keysym) || keysym == NoSymbol || checking)
        return;
    if (keysym_to_utf32)
        code = keysym_to_utf32(keysym);
    else if ((keysym >= 0x20 && keysym <= 0x7e) || (keysym >= 0xa0 && keysym <= 0xff))
        code = keysym;
    else if (keysym >= 0x1000100 && keysym <= 0x110ffff)
        code = keysym - 0x1000000;
    if (event->state & (ControlMask | Mod1Mask | Mod4Mask))
        code = 0; /* Win+L's own L, Alt and Ctrl combinations type nothing (AltGr is Mod5) */
    name = XKeysymToString(keysym);
    key(name ? name : "", code);
}

/* What is under the pointer: 1 the user, 2 the go button, 0 nothing. */
static int target(int x, int y)
{
    if (screen.selected && screen.prompt) {
        Rect edit, go;
        password_rects(width, height, &edit, &go);
        if (go.x <= x && x < go.x + go.w && go.y <= y && y < go.y + go.h)
            return 2;
    }
    return item_at(width, height, x, y) ? 1 : 0;
}

static int pressed = -1;

static void event(XEvent *e)
{
    if (e->type == KeyPress && state == FRONT) {
        keyboard(&e->xkey);
    } else if ((e->type == ButtonPress || e->type == ButtonRelease) && state == FRONT) {
        if (e->xbutton.button != 1 || checking)
            return;
        if (e->type == ButtonPress) {
            pressed = target(e->xbutton.x_root, e->xbutton.y_root);
        } else {
            int now = target(e->xbutton.x_root, e->xbutton.y_root), was = pressed;
            pressed = -1;
            if (now != was) {
                refresh();
                return;
            }
            if (now == 0) {
                if (screen.selected && !item_at(width, height, e->xbutton.x_root, e->xbutton.y_root))
                    select_user(FALSE);
            } else if (now == 1) {
                if (!screen.selected)
                    select_user(TRUE);
            } else {
                submit();
            }
            refresh();
        }
    } else if (e->type == MotionNotify && state == FRONT) {
        int now = target(e->xmotion.x_root, e->xmotion.y_root);
        gboolean over = now == 1, is_hand;
        if (over != screen.hover) {
            screen.hover = over;
            refresh();
        }
        is_hand = now != 0 && !(now == 1 && screen.selected);
        if (is_hand != hand && grabbed) {
            hand = is_hand;
            XChangeActivePointerGrab(d, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                                     hand ? cursor_pointer : cursor_default, CurrentTime);
        }
    } else if (e->type == VisibilityNotify && state == FRONT) {
        if (e->xvisibility.state != VisibilityUnobscured)
            XRaiseWindow(d, window);
    } else if (e->type == ConfigureNotify && e->xconfigure.window == root) {
        if (e->xconfigure.width != width || e->xconfigure.height != height)
            resize(e->xconfigure.width, e->xconfigure.height);
    } else if ((e->type == MapNotify || e->type == ConfigureNotify) &&
               (e->type == MapNotify ? e->xmap.window : e->xconfigure.window) != window) {
        Window w = e->type == MapNotify ? e->xmap.window : e->xconfigure.window;
        if (saver != w && saver_window(w))
            behind(w);
    } else if ((e->type == UnmapNotify || e->type == DestroyNotify) &&
               (e->type == UnmapNotify ? e->xunmap.window : e->xdestroywindow.window) == saver && saver) {
        if (grace > 0 && (g_get_monotonic_time() - started) / 1e6 < grace)
            /* Wine may only be mapping it anew: look again shortly. */
            settle_at = g_get_monotonic_time() + SETTLE_US;
        else
            front();
    }
}

static void run(gboolean start_behind)
{
    int commands = STDIN_FILENO;
    GString *buffer = g_string_new(NULL);

    fcntl(commands, F_SETFL, fcntl(commands, F_GETFL) | O_NONBLOCK);
    if (start_behind) {
        Window w;
        draw_screen(); /* ready to be shown at once */
        if ((w = find_saver()))
            behind(w);
    } else {
        front();
    }
    for (;;) {
        gint64 now, wake = 0;
        struct pollfd fds[3];
        int n = 0, timeout;

        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            event(&e);
        }
        now = g_get_monotonic_time();
        if (grab_at && now >= grab_at)
            grab();
        if (settle_at && now >= settle_at) {
            Window w;
            settle_at = 0;
            if ((w = find_saver()))
                behind(w);
            else
                saver_gone();
        }
        /* The caret blinks only while the password box shows. */
        if (state == FRONT && screen.selected && screen.prompt) {
            if (!blink_at) {
                blink_at = now + CARET_BLINK_US;
            } else if (now >= blink_at) {
                blink_at = now + CARET_BLINK_US;
                screen.caret = !screen.caret;
                dirty = TRUE;
            }
        } else {
            blink_at = 0;
        }
        if (dirty && state == FRONT)
            draw_screen();
        XFlush(d);
        if (XPending(d))
            continue;
        {
            gint64 times[] = {grab_at, settle_at, blink_at};
            for (int i = 0; i < 3; i++)
                if (times[i] && (!wake || times[i] < wake))
                    wake = times[i];
        }
        fds[n++] = (struct pollfd){ConnectionNumber(d), POLLIN, 0};
        fds[n++] = (struct pollfd){finished[0], POLLIN, 0};
        if (commands >= 0)
            fds[n++] = (struct pollfd){commands, POLLIN, 0};
        timeout = wake ? (int)MAX(0, (wake - g_get_monotonic_time() + 999) / 1000) : -1;
        if (poll(fds, n, timeout) < 0)
            continue;
        if (fds[1].revents & POLLIN)
            checked();
        if (commands >= 0 && fds[2].revents & (POLLIN | POLLHUP)) {
            char chunk[256], *end;
            ssize_t got = read(commands, chunk, sizeof chunk);
            if (got == 0 || (got < 0 && errno != EAGAIN)) {
                /* The supervisor is gone: stay locked, in front. */
                commands = -1;
                if (state != FRONT) {
                    grace = 0;
                    front();
                }
            } else if (got > 0) {
                g_string_append_len(buffer, chunk, got);
                while ((end = memchr(buffer->str, '\n', buffer->len))) {
                    char *word = g_strstrip(g_strndup(buffer->str, end - buffer->str));
                    g_string_erase(buffer, 0, end - buffer->str + 1);
                    command(word);
                    g_free(word);
                }
            }
        }
    }
}

/* The options of the "start" line on stdin, or NULL when stdin ends. Read a
 * byte at a time: what follows it is for run(). */
static char **wait_for_start(void)
{
    GString *line = g_string_new(NULL);

    for (;;) {
        char byte;
        ssize_t got = read(STDIN_FILENO, &byte, 1);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            g_string_free(line, TRUE);
            return NULL;
        }
        if (byte != '\n') {
            g_string_append_c(line, byte);
            continue;
        }
        {
            char **words = g_strsplit_set(g_strstrip(line->str), " \t", -1);
            if (words[0] && !strcmp(words[0], "start")) {
                g_string_free(line, TRUE);
                return words;
            }
            g_strfreev(words);
        }
        g_string_truncate(line, 0);
    }
}

static gboolean open_display(void)
{
    XSetWindowAttributes attributes;
    long one = 1;
    XClassHint hint = {"xp-lock", "Win4wineLock"};
    int major = XkbMajorVersion, minor = XkbMinorVersion;
    void *xkb = dlopen("libxkbcommon.so.0", RTLD_NOW);

    if (xkb)
        keysym_to_utf32 = (guint32(*)(guint32))dlsym(xkb, "xkb_keysym_to_utf32");
    if (!XkbLibraryVersion(&major, &minor) || !(d = XkbOpenDisplay(NULL, NULL, NULL, &major, &minor, NULL)))
        return FALSE;
    XSetErrorHandler(ignore_errors);
    root = DefaultRootWindow(d);
    width = DisplayWidth(d, DefaultScreen(d));
    height = DisplayHeight(d, DefaultScreen(d));
    depth = DefaultDepth(d, DefaultScreen(d));
    cursor_default = XcursorLibraryLoadCursor(d, "default");
    if (!cursor_default)
        cursor_default = XcursorLibraryLoadCursor(d, "left_ptr");
    cursor_pointer = XcursorLibraryLoadCursor(d, "pointer");
    if (!cursor_pointer)
        cursor_pointer = XcursorLibraryLoadCursor(d, "hand2");
    attributes.override_redirect = True;
    attributes.event_mask =
        KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | VisibilityChangeMask;
    attributes.cursor = cursor_default;
    window = XCreateWindow(d, root, 0, 0, width, height, 0, depth, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWEventMask | CWCursor, &attributes);
    XStoreName(d, window, "win4wine-lock");
    XSetClassHint(d, window, &hint);
    atom_lock = XInternAtom(d, "_WIN4WINE_LOCK", False);
    XChangeProperty(d, window, atom_lock, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&one, 1);
    atom_client_list = XInternAtom(d, "_NET_CLIENT_LIST", False);
    atom_class = XInternAtom(d, "_WIN4WINE_CLASS", False);
    atom_state = XInternAtom(d, "_NET_WM_STATE", False);
    atom_skip = XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False);
    atom_type = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    atom_dock = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", False);
    atom_desktop = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    XSelectInput(d, root, SubstructureNotifyMask | StructureNotifyMask);
    gc = XCreateGC(d, window, 0, NULL);
    return TRUE;
}

static int render_test(const char *file, const char *size, const char *test_state)
{
    int w, h;
    cairo_surface_t *surface;

    if (!size || sscanf(size, "%dx%d", &w, &h) != 2)
        return 2;
    if (!strcmp(test_state, "note")) {
        set_note(2);
    } else if (!strcmp(test_state, "one")) {
        set_note(1);
    } else if (!strcmp(test_state, "hover")) {
        set_note(3);
        screen.hover = TRUE;
    } else if (!strcmp(test_state, "password") || !strcmp(test_state, "caret")) {
        screen.selected = screen.prompt = TRUE;
        g_string_assign(screen.password, "paß wörd");
        screen.caret = !strcmp(test_state, "caret");
    } else if (!strcmp(test_state, "empty")) {
        screen.selected = screen.prompt = TRUE;
    } else if (!strcmp(test_state, "error")) {
        screen.selected = screen.prompt = screen.error = TRUE;
    }
    surface = render(w, h);
    cairo_surface_write_to_png(surface, file);
    cairo_surface_destroy(surface);
    return 0;
}

int main(int argc, char **argv)
{
    int dpi = 96;
    char *assets_option = NULL, *render_file = NULL, *render_size = NULL, *render_state = NULL, *picture_option = NULL;
    gboolean standby = FALSE, start_behind = FALSE, waited = FALSE;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the XP shell's LogPixels", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option,
         "extract/extract.py's output, without the greeter's configuration", "DIR"},
        {"behind", 0, 0, G_OPTION_ARG_NONE, &start_behind, "below the screen saver that is starting", NULL},
        {"grace", 0, 0, G_OPTION_ARG_DOUBLE, &grace, "seconds in which no password is asked for", "SECONDS"},
        {"standby", 0, 0, G_OPTION_ARG_NONE, &standby, "get ready, then wait on stdin for \"start [OPTIONS]\"", NULL},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"state", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_state, NULL, NULL},
        {"picture", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &picture_option, NULL, NULL},
        {NULL}};
    GOptionContext *options = g_option_context_new(NULL);
    GError *error = NULL;
    char *service;

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    g_option_context_add_main_entries(options, entries, NULL);
    if (!g_option_context_parse(options, &argc, &argv, &error)) {
        log_line("%s", error->message);
        return 2;
    }
    if (render_file) {
        if (!setup(assets_option, dpi))
            return 2;
        if (picture_option) {
            g_free(screen.picture_path);
            screen.picture_path = picture_option;
        }
        return render_test(render_file, render_size, render_state ? render_state : "list");
    }
    service = g_build_filename("/etc/pam.d", SERVICE, NULL);
    if (!g_file_test(service, G_FILE_TEST_IS_REGULAR)) {
        log_line("cannot lock the screen: %s is missing (greeter/install.sh)", service);
        return 2;
    }
    g_free(service);
    if (!setup(assets_option, dpi))
        return 2;
    started = g_get_monotonic_time();
    if (standby) {
        char **words;
        warm();
        words = wait_for_start();
        if (!words)
            return 0; /* never asked to lock */
        for (char **w = words + 1; *w; w++) {
            if (!strcmp(*w, "--behind"))
                start_behind = TRUE;
            else if (!strcmp(*w, "--grace") && w[1])
                grace = g_ascii_strtod(*++w, NULL);
        }
        g_strfreev(words);
        waited = TRUE;
        started = g_get_monotonic_time(); /* the grace period begins now */
    }
    if (pipe(finished) < 0 || !open_display()) {
        log_line("cannot lock the screen: cannot open the display");
        return waited ? 1 : 2;
    }
    fcntl(finished[0], F_SETFD, FD_CLOEXEC);
    fcntl(finished[1], F_SETFD, FD_CLOEXEC);
    run(start_behind);
    return 0;
}
