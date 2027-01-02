/* Cut XP's or Windows 2000's boot screen out of the user's own ntoskrnl.exe into the pictures of
 * a Plymouth theme (boot/install.sh runs it). It reads the bitmap resources
 * and, for the colors (below), looks through the file's bytes for a table of 16
 * colors. Nothing in the file is run or disassembled.
 *
 *   boot-art [--home] [--palette OFFSET] [--prefix TEXT] NTOSKRNL.EXE OUTDIR
 *   boot-art --win2k [--prefix TEXT] NTOSKRNL.EXE OUTDIR
 *   boot-art --reactos [--prefix TEXT] NTOSKRNL.EXE OUTDIR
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
 * With --reactos: background.png (the logo, the empty progress bar and the copyright),
 * fill.png, the bar's inside when it is full, and band.png, which goes round at the
 * bottom. Their places are measured on ReactOS 0.4.16 running in a virtual machine;
 * they are also in its source (ntoskrnl/inbv/bootanim.c).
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
#include <glib.h>
#include <stdio.h>
#include <string.h>

#include "res.h"
#include "welcome.h"

enum { LOGO = 1, BAR_PROFESSIONAL = 8, BAR_HOME = 9 };
enum { WIDTH = 640, HEIGHT = 480 };
/* Windows 2000's band, and the size of a cell. boot/win4wine-xp.script has the same. */
enum { BAND_TOP = 416, BAND_HEIGHT = 10, CELL = 8 };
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

static int reactos_screen(const Resources *r, const char *directory)
{
    static const struct { int id, width, height, x, y; } PARTS[] = {
        {5, 190, 224, 225, 94},   /* the logo */
        {21, 138, 15, 251, 351},  /* the progress bar's frame */
        {22, 185, 26, 22, 434},   /* the copyright */
        {20, WIDTH, 6, 0, 0},     /* the band, a picture of its own */
    };
    enum { BAR = 1, BAND = 3, FILL_X = 8, FILL_WIDTH = 122, FILL_HEIGHT = 13 };
    cairo_surface_t *screen = cairo_image_surface_create(CAIRO_FORMAT_RGB24, WIDTH, HEIGHT), *fill = NULL;
    cairo_t *cr = cairo_create(screen);
    for (gsize i = 0; i < G_N_ELEMENTS(PARTS); i++) {
        Bitmap *part = load(r, PARTS[i].id, NULL);
        if (!part)
            return 1;
        if (part->width != PARTS[i].width || part->height != PARTS[i].height) {
            fprintf(stderr, "boot-art: not ReactOS's boot screen (bitmap %d is %dx%d)\n", PARTS[i].id, part->width,
                    part->height);
            return 1;
        }
        if (i == BAND) {
            if (!save(part->surface, directory, "band.png"))
                return 1;
            continue;
        }
        cairo_set_source_surface(cr, part->surface, PARTS[i].x, PARTS[i].y);
        cairo_paint(cr);
        if (i == BAR) {
            /* Filled with the white of the frame's upper line. */
            fill = cairo_image_surface_create(CAIRO_FORMAT_RGB24, FILL_WIDTH, FILL_HEIGHT);
            cairo_t *inside = cairo_create(fill);
            for (int y = 0; y < FILL_HEIGHT; y++) {
                cairo_set_source_surface(inside, part->surface, -FILL_X, y);
                cairo_rectangle(inside, 0, y, FILL_WIDTH, 1);
                cairo_fill(inside);
            }
            cairo_destroy(inside);
        }
    }
    cairo_destroy(cr);
    return save(screen, directory, "background.png") && save(fill, directory, "fill.png") ? 0 : 1;
}

int main(int argc, char **argv)
{
    gboolean win2k = FALSE, reactos = FALSE, home = FALSE, all = FALSE, list = FALSE;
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
        else if (!strcmp(argv[i], "--reactos"))
            reactos = TRUE;
        else if (!strcmp(argv[i], "--prefix") && i + 1 < argc)
            prefix = argv[++i];
        else
            break;
    }
    if (argc - i != 2) {
        fputs("usage: boot-art [--win2k | --reactos | --home] [--palette OFFSET | --palettes | --dump] [--prefix TEXT] NTOSKRNL.EXE OUTDIR\n", stderr);
        return 2;
    }
    const char *kernel = argv[i], *directory = argv[i + 1];
    Resources *r = res_open(kernel);
    if (!r) {
        fprintf(stderr, "boot-art: %s is not a Windows program\n", kernel);
        return 1;
    }
    if (g_mkdir_with_parents(directory, 0755)) {
        fprintf(stderr, "boot-art: cannot make %s\n", directory);
        return 1;
    }
    if (all)
        return dump(r, directory);
    if (list)
        return previews(r, directory);
    if (win2k)
        return win2k_screen(r, directory);
    if (reactos)
        return reactos_screen(r, directory);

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
