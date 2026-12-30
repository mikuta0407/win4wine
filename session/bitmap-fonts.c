/* Windows' bitmap fonts (System, MS Sans Serif, Terminal: .fon files) for Linux
 * applications.
 *
 * FreeType opens a .fon file, but gives it no Unicode character map, so Qt finds
 * no letter in it and draws every one from some other font; Pango (GTK) reads
 * OpenType files alone. Each size of a font is written as an OpenType file that
 * has the same pixels, and no outlines. */
#include "bitmap-fonts.h"
#include <glib/gstdio.h>
#include <stdbool.h>
#include <string.h>

typedef struct {
    char *path;         /* of the .fon file */
    const guint8 *data; /* a FNT resource */
    gsize size;
    char *family;
} Strike;

static guint16 u16(const guint8 *p)
{
    return p[0] | p[1] << 8;
}

static guint32 u32(const guint8 *p)
{
    return u16(p) | (guint32)u16(p + 2) << 16;
}

/* The font at DATA, unless it is a vector font, or its characters are neither
 * Windows' Western ones nor the PC's (Terminal). */
static void add_strike(GArray *strikes, const char *path, const guint8 *data, gsize size)
{
    if (size < 150 || (u16(data) != 0x200 && u16(data) != 0x300) || u16(data + 66) & 1 ||
        (data[85] != 0 && data[85] != 255) || !u16(data + 88) || u16(data + 88) > 200 ||
        u16(data + 76) >= u16(data + 88))
        return;
    guint32 face = u32(data + 105);
    if (face >= size || !memchr(data + face, 0, size - face) || !data[face])
        return;
    char *family = g_convert((const char *)data + face, -1, "UTF-8", "CP1252", NULL, NULL, NULL);
    if (!family)
        return;
    Strike strike = { g_strdup(path), data, size, family };
    g_array_append_val(strikes, strike);
}

/* The font resources of a .fon file, a 16-bit (NE) library */
static void read_fon(GArray *strikes, const char *path, const guint8 *data, gsize size)
{
    if (size < 0x40 || u16(data) != 0x5a4d)
        return;
    gsize ne = u32(data + 0x3c);
    if (ne > size || size - ne < 0x40 || u16(data + ne) != 0x454e)
        return;
    gsize at = ne + u16(data + ne + 0x24);
    if (at + 2 > size)
        return;
    int shift = u16(data + at);
    if (shift > 16)
        return;
    for (at += 2; at + 8 <= size && u16(data + at);) {
        int type = u16(data + at), count = u16(data + at + 2);
        for (at += 8; count-- && at + 12 <= size; at += 12) {
            gsize start = (gsize)u16(data + at) << shift, length = (gsize)u16(data + at + 2) << shift;
            if (type == 0x8008 && start < size)
                add_strike(strikes, path, data + start, MIN(length, size - start));
        }
    }
}

/* What CODE of CHARSET is in Unicode, or 0 */
static gunichar unicode(guint8 code, int charset)
{
    if (code < 32)
        return 0;
    char *text = g_convert((const char *)&code, 1, "UTF-8", charset == 255 ? "CP437" : "CP1252", NULL, NULL, NULL);
    gunichar result = text ? g_utf8_get_char(text) : 0;
    g_free(text);
    return result;
}

/* ---- The OpenType file ---- */

static void p8(GByteArray *out, int n)
{
    guint8 byte = (guint8)n;
    g_byte_array_append(out, &byte, 1);
}

static void p16(GByteArray *out, int n)
{
    guint8 bytes[] = { (guint8)(n >> 8), (guint8)n };
    g_byte_array_append(out, bytes, 2);
}

static void p32(GByteArray *out, guint32 n)
{
    p16(out, n >> 16);
    p16(out, n & 0xffff);
}

static void zeros(GByteArray *out, int count)
{
    while (count-- > 0)
        p8(out, 0);
}

typedef struct {
    gunichar character;
    int width;
    const guint8 *bits; /* column after column of 8 pixels */
} Glyph;

static gint by_character(gconstpointer a, gconstpointer b)
{
    const Glyph *x = a, *y = b;
    return (x->character > y->character) - (x->character < y->character);
}

/* The characters that STRIKE has, in Unicode's order; the first is the one for all others. */
static GArray *glyphs_of(const Strike *strike)
{
    const guint8 *d = strike->data;
    const int height = u16(d + 88), first = d[95], last = d[96], entry = u16(d) == 0x300 ? 6 : 4;
    const gsize table = u16(d) == 0x300 ? 148 : 118;
    GArray *glyphs = g_array_new(FALSE, TRUE, sizeof(Glyph));
    Glyph missing = { 0, 0, NULL };
    for (int code = first; code <= last; code++) {
        const gsize at = table + (code - first) * entry;
        if (at + entry > strike->size)
            break;
        const int width = u16(d + at), columns = (width + 7) / 8;
        const gsize bits = entry == 6 ? u32(d + at + 2) : u16(d + at + 2);
        Glyph glyph = { unicode(code, d[85]), width, d + bits };
        if (!width || width > 255 || bits > strike->size || strike->size - bits < (gsize)columns * height)
            continue;
        if (!missing.bits || code == first + d[97])
            missing = (Glyph){ 0, width, d + bits };
        if (glyph.character && glyph.character <= 0xffff)
            g_array_append_val(glyphs, glyph);
    }
    g_array_sort(glyphs, by_character);
    for (guint i = 1; i < glyphs->len;)
        if (g_array_index(glyphs, Glyph, i).character == g_array_index(glyphs, Glyph, i - 1).character)
            g_array_remove_index(glyphs, i);
        else
            i++;
    if (glyphs->len)
        g_array_prepend_val(glyphs, missing);
    return glyphs;
}

/* A character map of runs of consecutive characters (format 4) */
static void write_cmap(GByteArray *out, const GArray *glyphs)
{
    GArray *starts = g_array_new(FALSE, FALSE, sizeof(guint));
    for (guint i = 1; i < glyphs->len; i++)
        if (i == 1 || g_array_index(glyphs, Glyph, i).character != g_array_index(glyphs, Glyph, i - 1).character + 1)
            g_array_append_val(starts, i);
    const int runs = (int)starts->len + 1; /* and the one that ends the list */
    int power = 1, log = 0;
    for (; power * 2 <= runs; power *= 2)
        log++;
    p16(out, 0), p16(out, 1), p16(out, 3), p16(out, 1), p32(out, 12);
    p16(out, 4), p16(out, 16 + 8 * runs), p16(out, 0);
    p16(out, 2 * runs), p16(out, 2 * power), p16(out, log), p16(out, 2 * (runs - power));
    for (guint i = 0; i < starts->len; i++) {
        const guint end = i + 1 < starts->len ? g_array_index(starts, guint, i + 1) : glyphs->len;
        p16(out, (int)g_array_index(glyphs, Glyph, end - 1).character);
    }
    p16(out, 0xffff), p16(out, 0);
    for (guint i = 0; i < starts->len; i++)
        p16(out, (int)g_array_index(glyphs, Glyph, g_array_index(starts, guint, i)).character);
    p16(out, 0xffff);
    for (guint i = 0; i < starts->len; i++) {
        const guint start = g_array_index(starts, guint, i);
        p16(out, (int)start - (int)g_array_index(glyphs, Glyph, start).character);
    }
    p16(out, 1);
    zeros(out, 2 * runs);
    g_array_free(starts, TRUE);
}

static void write_names(GByteArray *out, const char *family, bool bold, bool italic, int size)
{
    const char *style = bold ? italic ? "Bold Italic" : "Bold" : italic ? "Italic" : "Regular";
    char *whole = g_strdup_printf("%s %s %d", family, style, size), *plain = g_strdup(whole);
    g_strcanon(plain, G_CSET_A_2_Z G_CSET_a_2_z G_CSET_DIGITS, '-');
    const struct { int id; const char *text; } names[] = { { 1, family }, { 2, style }, { 3, whole }, { 4, whole }, { 5, "Version 1.0" }, { 6, plain } };
    const int count = G_N_ELEMENTS(names);
    GByteArray *texts = g_byte_array_new();
    p16(out, 0), p16(out, count), p16(out, 6 + 12 * count);
    for (int i = 0; i < count; i++) {
        glong units = 0;
        gunichar2 *text = g_utf8_to_utf16(names[i].text, -1, NULL, &units, NULL);
        p16(out, 3), p16(out, 1), p16(out, 0x409), p16(out, names[i].id), p16(out, (int)units * 2), p16(out, (int)texts->len);
        for (glong k = 0; k < units; k++)
            p16(texts, text[k]);
        g_free(text);
    }
    g_byte_array_append(out, texts->data, texts->len);
    g_byte_array_free(texts, TRUE);
    g_free(whole);
    g_free(plain);
}

static guint32 checksum(const guint8 *data, gsize size)
{
    guint32 sum = 0;
    for (gsize i = 0; i < size; i++)
        sum += (guint32)data[i] << (24 - i % 4 * 8);
    return sum;
}

/* STRIKE as an OpenType font with bitmaps and no outlines, or NULL */
static GByteArray *opentype(const Strike *strike)
{
    enum { EBDT, EBLC, OS2, CMAP, HEAD, HHEA, HMTX, MAXP, NAME, POST, TABLES };
    static const char tags[TABLES][5] = { "EBDT", "EBLC", "OS/2", "cmap", "head", "hhea", "hmtx", "maxp", "name", "post" };
    enum { UNIT = 64 }; /* of the font, in a pixel */
    const guint8 *d = strike->data;
    const int height = u16(d + 88), ascent = u16(d + 74), descent = height - ascent, em = height - u16(d + 76);
    const bool bold = u16(d + 83) >= 600, italic = d[80] != 0, fixed = !(d[90] & 1);
    if (height > 127 || ascent > height || em < 1)
        return NULL;
    GArray *glyphs = glyphs_of(strike);
    const int count = (int)glyphs->len;
    if (!count) {
        g_array_free(glyphs, TRUE);
        return NULL;
    }
    GByteArray *t[TABLES];
    for (int i = 0; i < TABLES; i++)
        t[i] = g_byte_array_new();

    /* The pixels, and where each character's are */
    int widest = 0;
    gint64 sum = 0;
    GByteArray *offsets = g_byte_array_new();
    p32(t[EBDT], 0x20000);
    for (int i = 0; i < count; i++) {
        const Glyph *g = &g_array_index(glyphs, Glyph, i);
        p32(offsets, t[EBDT]->len - 4);
        p8(t[EBDT], height), p8(t[EBDT], g->width), p8(t[EBDT], 0), p8(t[EBDT], ascent), p8(t[EBDT], g->width);
        for (int y = 0; y < height; y++)
            for (int x = 0; x < (g->width + 7) / 8; x++)
                p8(t[EBDT], g->bits[x * height + y]);
        p16(t[HMTX], g->width * UNIT), p16(t[HMTX], 0);
        widest = MAX(widest, g->width);
        sum += g->width;
    }
    p32(offsets, t[EBDT]->len - 4);
    p32(t[EBLC], 0x20000), p32(t[EBLC], 1);
    p32(t[EBLC], 56), p32(t[EBLC], 8 + 8 + offsets->len), p32(t[EBLC], 1), p32(t[EBLC], 0);
    for (int i = 0; i < 2; i++) { /* the lines, horizontal and vertical */
        p8(t[EBLC], ascent), p8(t[EBLC], -descent), p8(t[EBLC], widest), p8(t[EBLC], 1);
        zeros(t[EBLC], 4);
        p8(t[EBLC], ascent), p8(t[EBLC], -descent);
        zeros(t[EBLC], 2);
    }
    p16(t[EBLC], 0), p16(t[EBLC], count - 1);
    p8(t[EBLC], em), p8(t[EBLC], em), p8(t[EBLC], 1), p8(t[EBLC], 1);
    p16(t[EBLC], 0), p16(t[EBLC], count - 1), p32(t[EBLC], 8);
    p16(t[EBLC], 1), p16(t[EBLC], 1), p32(t[EBLC], 4);
    g_byte_array_append(t[EBLC], offsets->data, offsets->len);
    g_byte_array_free(offsets, TRUE);

    write_cmap(t[CMAP], glyphs);
    write_names(t[NAME], strike->family, bold, italic, em);

    p16(t[OS2], 3), p16(t[OS2], (int)(sum * UNIT / count)), p16(t[OS2], bold ? 700 : 400), p16(t[OS2], 5), p16(t[OS2], 0);
    for (int i = 0; i < 2; i++) /* subscript, superscript */
        p16(t[OS2], em * UNIT / 2), p16(t[OS2], em * UNIT / 2), p16(t[OS2], 0), p16(t[OS2], em * UNIT / 4);
    p16(t[OS2], UNIT), p16(t[OS2], ascent * UNIT / 3), p16(t[OS2], 0);
    p8(t[OS2], 2), p8(t[OS2], 0), p8(t[OS2], 0), p8(t[OS2], fixed ? 9 : 0);
    zeros(t[OS2], 6);
    p32(t[OS2], 1), p32(t[OS2], 0), p32(t[OS2], 0), p32(t[OS2], 0);
    g_byte_array_append(t[OS2], (const guint8 *)"w4w ", 4);
    p16(t[OS2], (italic ? 1 : 0) | (bold ? 0x20 : 0) | (bold || italic ? 0 : 0x40));
    p16(t[OS2], (int)g_array_index(glyphs, Glyph, count > 1 ? 1 : 0).character), p16(t[OS2], (int)g_array_index(glyphs, Glyph, count - 1).character);
    p16(t[OS2], ascent * UNIT), p16(t[OS2], -descent * UNIT), p16(t[OS2], 0), p16(t[OS2], ascent * UNIT), p16(t[OS2], descent * UNIT);
    p32(t[OS2], 1), p32(t[OS2], 0), p16(t[OS2], ascent * UNIT / 2), p16(t[OS2], ascent * UNIT * 3 / 4);
    p16(t[OS2], 0), p16(t[OS2], 32), p16(t[OS2], 0);

    p32(t[HEAD], 0x10000), p32(t[HEAD], 0x10000), p32(t[HEAD], 0), p32(t[HEAD], 0x5f0f3cf5), p16(t[HEAD], 0x3), p16(t[HEAD], em * UNIT);
    zeros(t[HEAD], 16); /* dates */
    p16(t[HEAD], 0), p16(t[HEAD], -descent * UNIT), p16(t[HEAD], widest * UNIT), p16(t[HEAD], ascent * UNIT);
    p16(t[HEAD], (bold ? 1 : 0) | (italic ? 2 : 0)), p16(t[HEAD], em), p16(t[HEAD], 2), p16(t[HEAD], 0), p16(t[HEAD], 0);

    p32(t[HHEA], 0x10000), p16(t[HHEA], ascent * UNIT), p16(t[HHEA], -descent * UNIT), p16(t[HHEA], 0), p16(t[HHEA], widest * UNIT);
    p16(t[HHEA], 0), p16(t[HHEA], 0), p16(t[HHEA], widest * UNIT), p16(t[HHEA], 1);
    zeros(t[HHEA], 14);
    p16(t[HHEA], count);

    p32(t[MAXP], 0x10000), p16(t[MAXP], count);
    zeros(t[MAXP], 26);
    p32(t[POST], 0x30000), p32(t[POST], 0), p16(t[POST], -UNIT), p16(t[POST], UNIT), p32(t[POST], fixed);
    zeros(t[POST], 16);

    GByteArray *out = g_byte_array_new();
    p32(out, 0x10000), p16(out, TABLES), p16(out, 128), p16(out, 3), p16(out, TABLES * 16 - 128);
    guint32 at = 12 + 16 * TABLES, head = 0;
    for (int i = 0; i < TABLES; i++) {
        g_byte_array_append(out, (const guint8 *)tags[i], 4);
        p32(out, checksum(t[i]->data, t[i]->len)), p32(out, at), p32(out, t[i]->len);
        if (i == HEAD)
            head = at;
        at += (t[i]->len + 3) & ~3u;
    }
    for (int i = 0; i < TABLES; i++) {
        g_byte_array_append(out, t[i]->data, t[i]->len);
        zeros(out, (int)(-t[i]->len & 3));
        g_byte_array_free(t[i], TRUE);
    }
    const guint32 whole = 0xb1b0afbau - checksum(out->data, out->len);
    for (int i = 0; i < 4; i++)
        out->data[head + 8 + i] = (guint8)(whole >> (24 - 8 * i));
    g_array_free(glyphs, TRUE);
    return out;
}

static bool made_for(const Strike *strike, int dpi)
{
    int res = u16(strike->data + 70);
    return (res >= 108) == (dpi >= 108);
}

char **bitmap_fonts(const char *fonts, const char *target, int dpi)
{
    GPtrArray *replaced = g_ptr_array_new();
    GArray *strikes = g_array_new(FALSE, FALSE, sizeof(Strike));
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    GHashTable *written = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GDir *dir = g_dir_open(fonts, 0, NULL);
    const char *name;
    while (dir && (name = g_dir_read_name(dir))) {
        gsize length = strlen(name);
        char *path = g_build_filename(fonts, name, NULL), *data = NULL;
        if (length > 4 && !g_ascii_strcasecmp(name + length - 4, ".fon") && g_file_get_contents(path, &data, &length, NULL)) {
            guint before = strikes->len;
            read_fon(strikes, path, (const guint8 *)data, length);
            if (strikes->len > before)
                g_ptr_array_add(replaced, g_strdup(path));
            g_ptr_array_add(files, data);
        }
        g_free(path);
    }
    if (dir)
        g_dir_close(dir);
    g_mkdir_with_parents(target, 0700);
    for (guint i = 0; i < strikes->len; i++) {
        const Strike *strike = &g_array_index(strikes, Strike, i);
        bool other = false; /* the family has fonts for DPI, and this is not one */
        if (!made_for(strike, dpi))
            for (guint k = 0; k < strikes->len && !other; k++)
                other = !strcmp(g_array_index(strikes, Strike, k).family, strike->family) &&
                        made_for(&g_array_index(strikes, Strike, k), dpi);
        if (other)
            continue;
        char *stem = g_path_get_basename(strike->path);
        char *file = g_strdup_printf("%.*s-%u-%d.otb", (int)strlen(stem) - 4, stem, i, u16(strike->data + 88));
        char *path = g_build_filename(target, file, NULL), *old = NULL;
        gsize length = 0;
        GByteArray *font = opentype(strike);
        /* Not written again: fontconfig would read the folder anew. */
        if (font && (!g_file_get_contents(path, &old, &length, NULL) || length != font->len || memcmp(old, font->data, length)))
            g_file_set_contents(path, (const char *)font->data, font->len, NULL);
        if (font)
            g_byte_array_free(font, TRUE);
        g_free(old);
        g_free(path);
        g_free(stem);
        g_hash_table_add(written, file);
    }
    /* another prefix's, or an earlier version's */
    dir = g_dir_open(target, 0, NULL);
    while (dir && (name = g_dir_read_name(dir)))
        if ((g_str_has_suffix(name, ".otb") || g_str_has_suffix(name, ".bdf")) && !g_hash_table_contains(written, name)) {
            char *path = g_build_filename(target, name, NULL);
            g_unlink(path);
            g_free(path);
        }
    if (dir)
        g_dir_close(dir);
    for (guint i = 0; i < strikes->len; i++) {
        g_free(g_array_index(strikes, Strike, i).path);
        g_free(g_array_index(strikes, Strike, i).family);
    }
    g_array_free(strikes, TRUE);
    g_ptr_array_free(files, TRUE);
    g_hash_table_destroy(written);
    g_ptr_array_add(replaced, NULL);
    return (char **)g_ptr_array_free(replaced, FALSE);
}
