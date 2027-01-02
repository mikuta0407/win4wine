/* Cut XP's or Windows 2000's boot screen out of the user's own ntoskrnl.exe, or make Windows 7's
 * from its files, into the pictures of a Plymouth theme (boot/install.sh runs it). It reads the bitmap resources
 * and, for the colors (below), looks through the file's bytes for a table of 16
 * colors. Nothing in the file is run or disassembled.
 *
 *   boot-art [--home] [--palette OFFSET] [--prefix TEXT] NTOSKRNL.EXE OUTDIR
 *   boot-art --win2k [--prefix TEXT] NTOSKRNL.EXE OUTDIR
 *   boot-art --win7 [--prefix TEXT] ASSETS OUTDIR
 *   boot-art --palettes NTOSKRNL.EXE OUTDIR
 *   boot-art --dump NTOSKRNL.EXE OUTDIR
 *
 * OUTDIR gets background.png (RT_BITMAP 1, 640x480) and bar-00.png to
 * bar-17.png, the frames of the progress bar's inside: the block (bitmap 8, or
 * 9 with --home for Home Edition) stepping 8 pixels at a time. --dump writes
 * every bitmap as bitmap-N.png, to see what a kernel holds. --prefix comes before
 * the pictures' names.
 *
 * With --win2k: background.png (also RT_BITMAP 1, in its own colors), band.png,
 * the blue band of it that goes round, and cell.png, a cell of the progress bar.
 * Their places are measured on Windows 2000 SP4 running in a virtual machine.
 *
 * With --win7: ASSETS is w4w extract-win7's output. frame-00.png to frame-104.png
 * are the moving flag (boot/activity.bmp: 200x200 pictures below each other), and
 * background.png has the two lines of text, 1024x768. Windows 7 SP1 running in a virtual
 * machine showed the places, the colors and the copyright line; the other is
 * winload.exe.mui's message 9016. The font is Segoe UI or, for Japanese, Meiryo.
 *
 * XP's bitmaps have all-black color tables: the kernel holds the screen's 16
 * colors apart from them, as plain data. Without a full-screen bitmap that has
 * them, the file is searched for tables that look like one. A single find is
 * used; of several, the first that gives the logo its known colors (a white
 * word, a red, green, blue and yellow flag). When none does, --palettes draws
 * the logo with each (palette-OFFSET.png) for the user to pick one for --palette.
 *
 * The bar's place and steps follow ReactOS (ntoskrnl/inbv), which reimplements
 * this screen; they have not been compared with XP running.
 *
 * bridge-wm/build.sh builds it into .local/bridge/boot-art. */
#include <cairo-ft.h>
#include <glib.h>
#include <stdio.h>
#include <string.h>

#include "res.h"
#include "welcome.h"

enum { LOGO = 1, BAR_PROFESSIONAL = 8, BAR_HOME = 9 };
enum { WIDTH = 640, HEIGHT = 480 };
/* Windows 2000's band, and the size of a cell. boot/win4wine-xp.script has the same. */
enum { BAND_TOP = 416, BAND_HEIGHT = 10, CELL = 8 };
/* Windows 7's screen, and the flag's pictures. The theme's script has the same. */
enum { WIDTH_7 = 1024, HEIGHT_7 = 768, FLAG = 200, FLAG_FRAMES = 105, RT_MESSAGETABLE = 11, STARTING_WINDOWS = 9016 };
/* The bar's inside is at (261, 354) of the screen; boot/win4wine-xp.script has the same. */
enum { BAR_WIDTH = 118, BAR_STEP = 8, BAR_FRAMES = 18 };

static guint32 le32(const guint8 *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (guint32)p[3] << 24;
}

/* Where a 16-color DIB's color table is, or 0. */
static gsize color_table(const guint8 *data, gsize size)
{
    if (size < 40)
        return 0;
    gsize header = le32(data);
    if (header < 40 || header > size || size - header < 64 || data[14] != 4 || (le32(data + 32) && le32(data + 32) != 16))
        return 0;
    return header;
}

static gboolean black_table(const guint8 *data, gsize table)
{
    for (int i = 0; i < 16; i++)
        if (data[table + 4 * i] || data[table + 4 * i + 1] || data[table + 4 * i + 2])
            return FALSE;
    return TRUE;
}

/* The kernel sets the screen's palette itself, so a bitmap's own color table may
 * be all black: take that of another full-screen bitmap. Returns the color
 * table found, or NULL. */
static const guint8 *screen_colors(const Resources *r)
{
    int count;
    ResName *names = res_names(r, RT_BITMAP, &count);
    const guint8 *found = NULL;
    for (int i = 0; i < count && !found; i++) {
        gsize size;
        const guint8 *data = res_find_in(r, RES_NUMBER(RT_BITMAP), names[i], 0, &size);
        gsize table = data ? color_table(data, size) : 0;
        if (table && le32(data + 4) == WIDTH && le32(data + 8) == HEIGHT && !black_table(data, table))
            found = data + table;
    }
    res_names_free(names, count);
    return found;
}

/* 16 RGBQUADs that could be the screen's colors: the first black, the fourth
 * byte of each zero, and mostly real colors (a green part rules out UTF-16
 * text and small numbers), some bright and some distinct. */
static gboolean looks_like_palette(const guint8 *p)
{
    if (le32(p))
        return FALSE;
    int colored = 0, bright = 0, distinct = 1;
    for (int i = 1; i < 16; i++) {
        const guint8 *c = p + 4 * i;
        if (c[3])
            return FALSE;
        colored += c[1] && (c[0] || c[2]);
        bright += c[0] >= 0xc0 || c[1] >= 0xc0 || c[2] >= 0xc0;
        int j = 0;
        while (j < i && memcmp(c, p + 4 * j, 4))
            j++;
        distinct += j == i;
    }
    return colored >= 9 && bright >= 1 && distinct >= 10;
}

/* The offsets (gsize) of the different such tables in the file. */
static GArray *find_palettes(const Resources *r)
{
    gsize size;
    const guint8 *file = res_file(r, &size);
    GArray *found = g_array_new(FALSE, FALSE, sizeof(gsize));
    for (gsize at = 0; at + 64 <= size; at += 4) {
        if (!looks_like_palette(file + at))
            continue;
        guint i = 0;
        while (i < found->len && memcmp(file + at, file + g_array_index(found, gsize, i), 64))
            i++;
        if (i == found->len)
            g_array_append_val(found, at);
    }
    return found;
}

/* Bitmap NUMBER decoded, with COLORS when its own are all black. */
static Bitmap *load(const Resources *r, guint32 number, const guint8 *colors)
{
    gsize size;
    const guint8 *data = res_find(r, RT_BITMAP, number, &size);
    if (!data) {
        fprintf(stderr, "boot-art: no bitmap %u\n", number);
        return NULL;
    }
    guint8 *copy = g_memdup2(data, size);
    gsize table = color_table(data, size);
    if (table && black_table(data, table) && colors)
        memcpy(copy + table, colors, 64);
    Bitmap *bitmap = bitmap_decode(copy, size, KEY_NONE, FALSE, FALSE);
    g_free(copy);
    if (!bitmap)
        fprintf(stderr, "boot-art: cannot decode bitmap %u\n", number);
    return bitmap;
}

/* The average color (RGB) of a part of the picture, without its black background. */
static void average(cairo_surface_t *surface, const cairo_rectangle_int_t *part, int rgb[3])
{
    cairo_surface_flush(surface);
    const guint8 *data = cairo_image_surface_get_data(surface);
    int stride = cairo_image_surface_get_stride(surface), sum[3] = {0}, count = 0;
    for (int y = part->y; y < part->y + part->height; y++)
        for (int x = part->x; x < part->x + part->width; x++) {
            guint32 pixel = ((const guint32 *)(data + y * stride))[x] & 0xffffff;
            for (int i = 0; i < 3; i++)
                sum[i] += pixel >> (16 - 8 * i) & 0xff;
            count += pixel != 0;
        }
    for (int i = 0; i < 3; i++)
        rgb[i] = count ? sum[i] / count : 0;
}

/* Whether LOGO has the colors that everyone knows it by: "Windows" nearly white,
 * and the flag's panes red, green, blue and yellow. */
static gboolean looks_like_logo(const Bitmap *logo)
{
    static const cairo_rectangle_int_t word = {212, 232, 200, 34}, red = {328, 130, 32, 30}, green = {376, 142, 36, 34},
                                       blue = {314, 176, 34, 32}, yellow = {362, 186, 38, 32};
    enum { WHITE = 0xc0, CLEARLY = 0x20 };
    int c[3];
    if (logo->width != WIDTH || logo->height != HEIGHT)
        return FALSE;
    average(logo->surface, &word, c);
    if (MIN(c[0], MIN(c[1], c[2])) < WHITE)
        return FALSE;
    average(logo->surface, &red, c);
    if (c[0] < MAX(c[1], c[2]) + CLEARLY)
        return FALSE;
    average(logo->surface, &green, c);
    if (c[1] < MAX(c[0], c[2]) + CLEARLY)
        return FALSE;
    average(logo->surface, &blue, c);
    if (c[2] < MAX(c[0], c[1]) + CLEARLY)
        return FALSE;
    average(logo->surface, &yellow, c);
    return MIN(c[0], c[1]) >= c[2] + CLEARLY;
}

/* The first of the tables FOUND that suits the logo, or NULL. The first,
 * because the bitmaps' own tables, near the file's end, can be nearly the same. */
static const guint8 *suitable(const Resources *r, const GArray *found)
{
    gsize length;
    const guint8 *file = res_file(r, &length);
    for (guint i = 0; i < found->len; i++) {
        gsize at = g_array_index(found, gsize, i);
        Bitmap *logo = load(r, LOGO, file + at);
        if (!logo)
            return NULL;
        gboolean suits = looks_like_logo(logo);
        bitmap_free(logo);
        if (suits) {
            printf("Color table %" G_GSIZE_MODIFIER "x, of %u possible ones\n", at, found->len);
            return file + at;
        }
    }
    return NULL;
}

/* The colors for the bitmaps that have none: CHOSEN's table (an offset in
 * hexadecimal), another bitmap's, or one found in the file. NULL with a
 * message and *FAILED when there is a need and none; NULL without *FAILED when
 * the logo has its own. */
static const guint8 *pick_colors(const Resources *r, const char *chosen, gboolean *failed)
{
    gsize size, length;
    const guint8 *file = res_file(r, &length);
    *failed = TRUE;
    if (chosen) {
        char *end;
        guint64 at = g_ascii_strtoull(chosen, &end, 16);
        if (*end || !*chosen || length < 64 || at > length - 64) {
            fprintf(stderr, "boot-art: no color table at %s\n", chosen);
            return NULL;
        }
        *failed = FALSE;
        return file + at;
    }
    const guint8 *logo = res_find(r, RT_BITMAP, LOGO, &size);
    gsize table = logo ? color_table(logo, size) : 0;
    const guint8 *colors = screen_colors(r);
    if (colors || !table || !black_table(logo, table)) {
        *failed = FALSE;
        return colors;
    }
    GArray *found = find_palettes(r);
    if (found->len == 1)
        colors = file + g_array_index(found, gsize, 0);
    else
        colors = suitable(r, found);
    *failed = !colors;
    if (!colors && found->len)
        fprintf(stderr, "boot-art: none of the %u possible color tables clearly suits the logo. To pick one:\n"
                "  scripts/setup.sh --shell xp --boot-palettes, then --boot-palette NUMBER\n"
                "  (with boot/install.sh: --palettes, then --palette NUMBER)\n", found->len);
    else if (!colors)
        fprintf(stderr, "boot-art: the bitmaps have no colors of their own, and none were found in the file\n");
    g_array_free(found, TRUE);
    return colors;
}

static const char *prefix = "";

static gboolean save(cairo_surface_t *surface, const char *directory, const char *name)
{
    char *file = g_strconcat(prefix, name, NULL), *path = g_build_filename(directory, file, NULL);
    g_free(file);
    gboolean ok = cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS;
    if (!ok)
        fprintf(stderr, "boot-art: cannot write %s\n", path);
    g_free(path);
    return ok;
}

static int dump(const Resources *r, const char *directory)
{
    int count, written = 0;
    ResName *names = res_names(r, RT_BITMAP, &count);
    const guint8 *colors = screen_colors(r);
    for (int i = 0; i < count; i++) {
        if (names[i].text)
            continue;
        Bitmap *bitmap = load(r, names[i].number, colors);
        if (!bitmap)
            continue;
        char *name = g_strdup_printf("bitmap-%u.png", names[i].number);
        if (save(bitmap->surface, directory, name)) {
            printf("%s %dx%d\n", name, bitmap->width, bitmap->height);
            written++;
        }
        g_free(name);
    }
    res_names_free(names, count);
    return written ? 0 : 1;
}

/* The logo with each table found. */
static int previews(const Resources *r, const char *directory)
{
    gsize length;
    const guint8 *file = res_file(r, &length);
    GArray *found = find_palettes(r);
    int written = 0;
    for (guint i = 0; i < found->len; i++) {
        gsize at = g_array_index(found, gsize, i);
        Bitmap *logo = load(r, LOGO, file + at);
        if (!logo)
            break;
        char *name = g_strdup_printf("palette-%" G_GSIZE_MODIFIER "x.png", at);
        if (save(logo->surface, directory, name)) {
            printf("%s\n", name);
            written++;
        }
        g_free(name);
    }
    if (!found->len)
        fputs("boot-art: no color tables found\n", stderr);
    g_array_free(found, TRUE);
    return written ? 0 : 1;
}

static int win2k_screen(const Resources *r, const char *directory)
{
    Bitmap *screen = load(r, LOGO, NULL);
    if (!screen)
        return 1;
    if (screen->width != WIDTH || screen->height != HEIGHT) {
        fprintf(stderr, "boot-art: not Windows 2000's boot screen (%dx%d)\n", screen->width, screen->height);
        return 1;
    }
    cairo_surface_t *band = cairo_image_surface_create(CAIRO_FORMAT_RGB24, WIDTH, BAND_HEIGHT),
                    *cell = cairo_image_surface_create(CAIRO_FORMAT_RGB24, CELL, CELL);
    cairo_t *cr = cairo_create(band);
    cairo_set_source_surface(cr, screen->surface, 0, -BAND_TOP);
    cairo_paint(cr);
    cairo_destroy(cr);
    /* A cell has the color of the band's ends. */
    cairo_surface_flush(band);
    guint32 color = *(const guint32 *)cairo_image_surface_get_data(band);
    cr = cairo_create(cell);
    cairo_set_source_rgb(cr, (color >> 16 & 0xff) / 255., (color >> 8 & 0xff) / 255., (color & 0xff) / 255.);
    cairo_paint(cr);
    cairo_destroy(cr);
    return save(screen->surface, directory, "background.png") && save(band, directory, "band.png") &&
           save(cell, directory, "cell.png") ? 0 : 1;
}

static guint32 le16(const guint8 *p)
{
    return p[0] | p[1] << 8;
}

/* Message ID of the first message table as UTF-8 without its line end, or NULL. */
static char *message(const Resources *r, guint32 id)
{
    gsize size;
    const guint8 *table = res_find(r, RT_MESSAGETABLE, 1, &size);
    guint32 blocks = table && size >= 4 ? le32(table) : 0;
    for (gsize at = 4; blocks && at + 12 <= size; at += 12, blocks--) {
        guint32 low = le32(table + at), high = le32(table + at + 4);
        if (id < low || id > high)
            continue;
        gsize entry = le32(table + at + 8);
        for (guint32 i = low; entry + 4 <= size; i++) {
            guint32 length = le16(table + entry), unicode = le16(table + entry + 2);
            if (length < 4 || entry + length > size)
                return NULL;
            if (i < id) {
                entry += length;
                continue;
            }
            if (unicode != 1)
                return NULL;
            guint32 count = (length - 4) / 2;
            gunichar2 *text = g_new0(gunichar2, count + 1);
            for (guint32 j = 0; j < count; j++)
                text[j] = le16(table + entry + 4 + 2 * j);
            char *line = g_utf16_to_utf8(text, -1, NULL, NULL, NULL);
            g_free(text);
            return line ? g_strchomp(line) : NULL;
        }
    }
    return NULL;
}

/* The first of the FONTS in ASSETS that has all of TEXT. */
static FT_Face font_for(FT_Library library, const char *assets, const char *text)
{
    static const char *const FONTS[] = {"segoeui.ttf", "meiryo.ttc"};
    for (gsize i = 0; i < G_N_ELEMENTS(FONTS); i++) {
        char *path = g_build_filename(assets, "fonts", FONTS[i], NULL);
        FT_Face face;
        gboolean opened = !FT_New_Face(library, path, 0, &face);
        g_free(path);
        if (!opened)
            continue;
        const char *p = text;
        while (*p && FT_Get_Char_Index(face, g_utf8_get_char(p)))
            p = g_utf8_next_char(p);
        if (!*p)
            return face;
        FT_Done_Face(face);
    }
    return NULL;
}

/* TEXT in the middle of the screen. */
static gboolean centered(cairo_t *cr, FT_Library library, const char *assets, const char *text, double size, int baseline,
                         double gray)
{
    FT_Face face = font_for(library, assets, text);
    if (!face) {
        fprintf(stderr, "boot-art: no font in %s has all of \"%s\"\n", assets, text);
        return FALSE;
    }
    cairo_font_face_t *font = cairo_ft_font_face_create_for_ft_face(face, FT_LOAD_NO_HINTING);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
    cairo_set_font_options(cr, options);
    cairo_set_font_face(cr, font);
    cairo_set_font_size(cr, size);
    cairo_text_extents_t extents;
    cairo_text_extents(cr, text, &extents);
    cairo_set_source_rgb(cr, gray, gray, gray);
    cairo_move_to(cr, (int)((WIDTH_7 - extents.x_advance) / 2), baseline);
    cairo_show_text(cr, text);
    cairo_font_options_destroy(options);
    /* The face stays: cairo may keep the font until the program ends. */
    cairo_font_face_destroy(font);
    return cairo_status(cr) == CAIRO_STATUS_SUCCESS;
}

static gboolean win7_text(const char *assets, const char *directory)
{
    char *path = g_build_filename(assets, "boot", "winload.exe.mui", NULL);
    Resources *r = res_open(path);
    char *starting = r ? message(r, STARTING_WINDOWS) : NULL;
    if (!starting)
        fprintf(stderr, "boot-art: no text for the boot screen in %s\n", path);
    g_free(path);
    if (r)
        res_free(r);
    FT_Library library;
    if (!starting || FT_Init_FreeType(&library))
        return FALSE;
    cairo_surface_t *screen = cairo_image_surface_create(CAIRO_FORMAT_RGB24, WIDTH_7, HEIGHT_7);
    cairo_t *cr = cairo_create(screen);
    gboolean ok = centered(cr, library, assets, starting, 24, 543, 1) &&
                  centered(cr, library, assets, "\302\251 Microsoft Corporation", 44 / 3., 731, 127 / 255.) &&
                  save(screen, directory, "background.png");
    cairo_destroy(cr);
    cairo_surface_destroy(screen);
    g_free(starting);
    return ok;
}

static int win7_screen(const char *assets, const char *directory)
{
    char *path = g_build_filename(assets, "boot", "activity.bmp", NULL), *contents = NULL;
    gsize size = 0;
    enum { HEADERS = 54, STRIDE = FLAG * 3, LINES = FLAG * FLAG_FRAMES };
    gboolean read = g_file_get_contents(path, &contents, &size, NULL);
    const guint8 *data = (const guint8 *)contents;
    gsize pixels = read && size >= HEADERS ? le32(data + 10) : 0;
    if (!pixels || data[0] != 'B' || data[1] != 'M' || le32(data + 18) != FLAG || le32(data + 22) != LINES ||
        le16(data + 28) != 24 || le32(data + 30) || size < (gsize)STRIDE * LINES || pixels > size - (gsize)STRIDE * LINES) {
        fprintf(stderr, "boot-art: %s is not the %d pictures of Windows 7's boot screen\n", path, FLAG_FRAMES);
        return 1;
    }
    gboolean ok = TRUE;
    for (int i = 0; ok && i < FLAG_FRAMES; i++) {
        cairo_surface_t *frame = cairo_image_surface_create(CAIRO_FORMAT_RGB24, FLAG, FLAG);
        guint8 *out = cairo_image_surface_get_data(frame);
        int stride = cairo_image_surface_get_stride(frame);
        for (int y = 0; y < FLAG; y++) {
            const guint8 *line = data + pixels + (gsize)STRIDE * (LINES - 1 - (i * FLAG + y));   /* the last line is first */
            for (int x = 0; x < FLAG; x++)
                ((guint32 *)(out + y * stride))[x] = line[3 * x] | line[3 * x + 1] << 8 | (guint32)line[3 * x + 2] << 16;
        }
        cairo_surface_mark_dirty(frame);
        char *name = g_strdup_printf("frame-%02d.png", i);
        ok = save(frame, directory, name);
        g_free(name);
        cairo_surface_destroy(frame);
    }
    g_free(contents);
    g_free(path);
    return ok && win7_text(assets, directory) ? 0 : 1;
}

int main(int argc, char **argv)
{
    gboolean win2k = FALSE, win7 = FALSE, home = FALSE, all = FALSE, list = FALSE;
    const char *chosen = NULL;
    int i = 1;
    for (; i < argc && g_str_has_prefix(argv[i], "--"); i++) {
        if (!strcmp(argv[i], "--home"))
            home = TRUE;
        else if (!strcmp(argv[i], "--dump"))
            all = TRUE;
        else if (!strcmp(argv[i], "--palettes"))
            list = TRUE;
        else if (!strcmp(argv[i], "--palette") && i + 1 < argc)
            chosen = argv[++i];
        else if (!strcmp(argv[i], "--win2k"))
            win2k = TRUE;
        else if (!strcmp(argv[i], "--win7"))
            win7 = TRUE;
        else if (!strcmp(argv[i], "--prefix") && i + 1 < argc)
            prefix = argv[++i];
        else
            break;
    }
    if (argc - i != 2) {
        fputs("usage: boot-art [--win2k | --home] [--palette OFFSET | --palettes | --dump] [--prefix TEXT] NTOSKRNL.EXE OUTDIR\n"
              "       boot-art --win7 [--prefix TEXT] ASSETS OUTDIR\n", stderr);
        return 2;
    }
    const char *kernel = argv[i], *directory = argv[i + 1];
    if (g_mkdir_with_parents(directory, 0755)) {
        fprintf(stderr, "boot-art: cannot make %s\n", directory);
        return 1;
    }
    if (win7)
        return win7_screen(kernel, directory);
    Resources *r = res_open(kernel);
    if (!r) {
        fprintf(stderr, "boot-art: %s is not a Windows program\n", kernel);
        return 1;
    }
    if (all)
        return dump(r, directory);
    if (list)
        return previews(r, directory);
    if (win2k)
        return win2k_screen(r, directory);

    gboolean failed;
    const guint8 *colors = pick_colors(r, chosen, &failed);
    if (failed)
        return 1;
    Bitmap *logo = load(r, LOGO, colors), *block = load(r, home ? BAR_HOME : BAR_PROFESSIONAL, colors);
    if (!logo || !block)
        return 1;
    if (logo->width != WIDTH || logo->height != HEIGHT || block->width > BAR_WIDTH || block->height > 12) {
        fprintf(stderr, "boot-art: not XP's boot screen (logo %dx%d, block %dx%d)\n", logo->width, logo->height,
                block->width, block->height);
        return 1;
    }
    if (!save(logo->surface, directory, "background.png"))
        return 1;
    for (int i = 0; i < BAR_FRAMES; i++) {
        /* The block comes in from the left and leaves at the right. */
        cairo_surface_t *frame = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, BAR_WIDTH, block->height);
        cairo_t *cr = cairo_create(frame);
        cairo_set_source_surface(cr, block->surface, (i - 2) * BAR_STEP, 0);
        cairo_paint(cr);
        cairo_destroy(cr);
        char *name = g_strdup_printf("bar-%02d.png", i);
        gboolean ok = save(frame, directory, name);
        g_free(name);
        cairo_surface_destroy(frame);
        if (!ok)
            return 1;
    }
    return 0;
}
