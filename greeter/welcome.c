/* XP's Welcome screen drawn with cairo and Pango from the user's XP files (welcome.h).
 *
 * Images and strings come from the user's logonui.exe, msgina.dll and
 * winlogon.exe at run time. The layout below is XP's at 96 DPI; the numbers
 * were measured on the reference XP. At other DPI settings XP scales the
 * layout, the fonts and most images with the DPI. */
#define _GNU_SOURCE
#include "textedit.h"
#include "welcome.h"

#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <math.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TOP 80
static const int BOTTOM_PARTS[] = {2, 20, 26, 2, 26, 20};   /* each scaled on its own above 96 DPI */
#define PANEL 384     /* width of the left and the right panel */
#define ITEM 80       /* height of one account */
#define LIST_PAD 26   /* above and below the accounts when they scroll (measured) */
#define SCROLL_BAR 17 /* the scroll bar's width */
#define INSET 2       /* DirectUI draws text 2px in from its element's left and right edges */
#define MESSAGE 320   /* where the left panel's message wraps, at every DPI */
static const guint8 BACKGROUND[] = {90, 126, 220}, TOP_COLOR[] = {0, 48, 156}, BOTTOM_LEFT[] = {57, 52, 173},
                    BOTTOM_RIGHT[] = {0, 48, 156}, TEXT[] = {239, 247, 255}, SHADOW[] = {49, 81, 181},
                    STATUS[] = {0, 48, 156}, WHITE[] = {255, 255, 255}, BLACK[] = {0, 0, 0};
/* The faded screen behind the shutdown dialog: an affine fit per channel of XP's final state. */
static const double DIM[3][4] = {{0.1435, 0.6198, 0.1571, -4.37}, {0.0952, 0.6789, 0.1426, -3.11},
                                 {0.0722, 0.6450, 0.1985, -3.15}};

int floor_div(int a, int b)
{
    int q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

/* ---- bitmaps ---------------------------------------------------------------------------- */

void dim_color(const guint8 in[3], guint8 out[3])
{
    guint8 result[3];
    for (int c = 0; c < 3; c++) {
        double value = rint(DIM[c][0] * in[0] + DIM[c][1] * in[1] + DIM[c][2] * in[2] + DIM[c][3]);
        result[c] = (guint8)CLAMP(value, 0, 255);
    }
    memcpy(out, result, 3);
}

/* BI_RLE8, or BI_RLE4 with FOUR: two pixels a byte, the high one first. */
static void rle(const guint8 *data, gsize size, int width, int height, guint8 *out, gboolean four)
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
                    out[y * width + x] = !four ? value : k & 1 ? value & 0xf : value >> 4;
        } else if (value == 0) {
            y++;
            x = 0;
        } else if (value == 1) {
            break;
        } else if (value == 2) {
            /* A move down starts the new row at the move's x. */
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
            int bytes = four ? (value + 1) / 2 : value;
            for (int k = 0; k < value && i + (four ? k / 2 : k) < size; k++, x++)
                if (x < width && y < height)
                    out[y * width + x] = !four ? data[i + k] : k & 1 ? data[i + k / 2] & 0xf : data[i + k / 2] >> 4;
            i += bytes + (bytes & 1);
        }
    }
}

Bitmap *bitmap_decode(const guint8 *data, gsize size, int key, gboolean alpha, gboolean dimmed)
{
    guint32 header, compression, used;
    int width, height, bits, colors = 0, stride;
    gboolean bottom_up;
    const guint8 *pixels;
    guint8 palette[256][3] = {{0}}, *indices = NULL, *buffer, key_rgb[3] = {255, 0, 255};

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
    if (compression == 1 || compression == 2) {
        indices = g_malloc((gsize)width * height);
        rle(pixels, data + size - pixels, width, height, indices, compression == 2);
    } else if (bits == 1 || bits == 4) {
        gsize line = (gsize)(width * bits + 31) / 32 * 4;
        indices = g_malloc0((gsize)width * height);
        for (int row = 0; row < height && pixels + (gsize)(row + 1) * line <= data + size; row++)
            for (int x = 0; x < width; x++) {
                guint8 byte = pixels[(gsize)row * line + x * bits / 8];
                indices[row * width + x] = byte >> (8 - bits - x * bits % 8) & ((1 << bits) - 1);
            }
    }
    /* First as it is stored, not premultiplied: R, G, B, A. */
    for (int row = 0; row < height; row++) {
        int y = bottom_up ? height - 1 - row : row; /* the row as stored, top-down in the surface */
        for (int x = 0; x < width; x++) {
            guint8 r, g, bl, a = 255;
            if (indices) {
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
            guint8 *out = buffer + (gsize)y * stride + 4 * x;
            out[0] = r, out[1] = g, out[2] = bl, out[3] = a;
        }
    }
    /* DirectUI's content images take the top-left color as transparent; others magenta. */
    if (key == KEY_CORNER)
        memcpy(key_rgb, buffer, 3);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            guint8 *p = buffer + (gsize)y * stride + 4 * x, rgb[3] = {p[0], p[1], p[2]}, a = p[3];
            if (key != KEY_NONE && !memcmp(rgb, key_rgb, 3)) {
                memset(p, 0, 4);
                continue;
            }
            if (dimmed)
                dim_color(rgb, rgb);
            p[0] = rgb[2] * a / 255, p[1] = rgb[1] * a / 255, p[2] = rgb[0] * a / 255, p[3] = a;
        }
    g_free(indices);
    Bitmap *b = g_new(Bitmap, 1);
    b->width = width;
    b->height = height;
    b->surface = cairo_image_surface_create_for_data(buffer, CAIRO_FORMAT_ARGB32, width, height, stride);
    static const cairo_user_data_key_t owner;
    cairo_surface_set_user_data(b->surface, &owner, buffer, g_free);
    return b;
}

void bitmap_free(Bitmap *bitmap)
{
    if (!bitmap)
        return;
    cairo_surface_destroy(bitmap->surface);
    g_free(bitmap);
}

/* ---- the XP files ------------------------------------------------------------------------- */

char *json_value(const char *text, const char *key)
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

gboolean config_classic_logon(const char *config)
{
    return config && g_regex_match_simple("\"classic_logon\"\\s*:\\s*true\\s*[,}]", config, 0, 0);
}

char *sibling_program(const char *installed, const char *built)
{
    char *self = g_file_read_link("/proc/self/exe", NULL);
    char *directory = g_path_get_dirname(self ? self : ".");
    char *program = g_build_filename(directory, installed, NULL);
    if (!g_file_test(program, G_FILE_TEST_IS_EXECUTABLE)) {
        g_free(program);
        program = g_build_filename(directory, built, NULL);
    }
    g_free(directory);
    g_free(self);
    return program;
}

int config_dpi(const char *config)
{
    GRegex *regex = g_regex_new("\"dpi\"\\s*:\\s*\"?(-?[0-9]+)\"?\\s*[,}]", 0, 0, NULL);
    GMatchInfo *match = NULL;
    int dpi = 96;

    if (config && g_regex_match(regex, config, 0, &match)) {
        char *number = g_match_info_fetch(match, 1);
        gint64 value = g_ascii_strtoll(number, NULL, 10);
        if (value >= 19 && value <= 480)
            dpi = (int)value;
        g_free(number);
    }
    g_match_info_free(match);
    g_regex_unref(regex);
    return dpi;
}

char *welcome_fontconfig(const char *fonts, const char *directory, gboolean english)
{
    char *path, *text, *real_fonts, *real_directory;
    GString *rules = g_string_new(NULL);
    /* XP follows each font's gasp table: MS UI Gothic is drawn without
     * antialiasing (from its bitmaps) up to 24 pixels, Arial up to 17. */
    static const struct {
        const char *family;
        int size;
    } bitmaps[] = {{"MS UI Gothic", 24}, {"Arial", 17}};
    static const char *const hinted[] = {"Arial", "Tahoma", "Franklin Gothic Medium", "Microsoft Sans Serif"};

    g_mkdir_with_parents(directory, 0755);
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
        /* English XP's fonts are fully hinted. */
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
    path = g_build_filename(real_directory ? real_directory : directory, "fonts.conf", NULL);
    g_file_set_contents(path, text, -1, NULL);
    g_free(text);
    g_string_free(rules, TRUE);
    free(real_fonts);
    free(real_directory);
    return path;
}

static Resources *module_of(const Assets *a, int module)
{
    return module == MODULE_LOGONUI ? a->logonui : module == MODULE_MSGINA ? a->msgina
           : module == MODULE_WINLOGON ? a->winlogon : a->luna;
}

char *assets_string(const Assets *a, int module, int number)
{
    Resources *r = module_of(a, module);
    return r ? res_string(r, number) : g_strdup("");
}

int assets_int(const Assets *a, int module, int number, int fallback)
{
    char *text = assets_string(a, module, number), *end;
    gint64 value = g_ascii_strtoll(g_strstrip(text), &end, 10);
    int result = *text && !*end ? (int)value : fallback;
    g_free(text);
    return result;
}

static PangoContext *context;

PangoContext *text_context(void)
{
    if (!context) {
        cairo_font_options_t *options = cairo_font_options_create();
        context = pango_font_map_create_context(pango_cairo_font_map_get_default());
        pango_cairo_context_set_resolution(context, 96);
        cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_ON);
        pango_cairo_context_set_font_options(context, options);
        cairo_font_options_destroy(options);
    }
    return context;
}

Assets *assets_open(const char *root, const char *cache, char **problem)
{
    /* What the screen needs from w4w extract's output. */
    static const char *const required[] = {"system32/logonui.exe", "system32/msgina.dll", "system32/winlogon.exe",
                                           "fonts/msgothic.ttc"};
    GString *missing = g_string_new(NULL);
    char *path;

    *problem = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(required); i++) {
        path = g_build_filename(root, required[i], NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR))
            g_string_append_printf(missing, "%s%s", missing->len ? ", " : "", required[i]);
        g_free(path);
    }
    if (missing->len) {
        *problem = g_strdup_printf("missing %s", missing->str);
        g_string_free(missing, TRUE);
        return NULL;
    }
    g_string_free(missing, TRUE);
    Assets *a = g_new0(Assets, 1);
    a->root = g_strdup(root);
    a->fonts = g_build_filename(root, "fonts", NULL);
    a->pictures = g_build_filename(root, "pictures", NULL);
    static const char *const files[] = {"system32/logonui.exe", "system32/msgina.dll", "system32/winlogon.exe",
                                        "themes/Luna/luna.msstyles"};
    Resources **modules[] = {&a->logonui, &a->msgina, &a->winlogon, &a->luna};
    for (int i = 0; i < 4; i++) {
        path = g_build_filename(root, files[i], NULL);
        *modules[i] = g_file_test(path, G_FILE_TEST_IS_REGULAR) ? res_open(path) : NULL;
        if (!*modules[i] && i < 3) {
            *problem = g_strdup_printf("%s is no PE file", files[i]);
            g_free(path);
            return NULL;
        }
        g_free(path);
    }
    a->bitmaps = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    a->metrics = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    /* The faces logonui's UI file names: rcstr(1) for the left panel, rcstr(2)
     * for the bottom band, rcstr(3) for the accounts (all MS UI Gothic on
     * Japanese XP; arial, tahoma and tahoma on English XP). */
    a->face = res_string(a->logonui, 1);
    if (!*a->face) {
        g_free(a->face);
        a->face = g_strdup("MS UI Gothic");
    }
    a->bottom_face = res_string(a->logonui, 2);
    if (!*a->bottom_face) {
        g_free(a->bottom_face);
        a->bottom_face = g_strdup(a->face);
    }
    a->account_face = res_string(a->logonui, 3);
    if (!*a->account_face) {
        g_free(a->account_face);
        a->account_face = g_strdup(a->face);
    }
    GArray *languages = res_languages(a->logonui, RT_STRING);
    gboolean japanese_first = !languages->len || g_array_index(languages, guint32, 0) == 0x411;
    a->english = TRUE;
    for (guint i = 0; i < languages->len; i++)
        if (g_array_index(languages, guint32, i) == 0x411)
            a->english = FALSE;
    g_array_unref(languages);
    /* The font of tooltips and balloons (SPI's status font) by the language of
     * logonui: Japanese XP's MS UI Gothic 9pt, English XP's Tahoma 8pt. */
    a->system_face = japanese_first ? "MS UI Gothic" : "Tahoma";
    a->system_size = japanese_first ? 9 : 8;
    a->dialog = res_dialog(a->msgina, RES_NUMBER(20100), 0);

    if (a->english)
        /* GDI's TrueType hinting, as FreeType's older interpreter does it: XP's
         * Arial and Tahoma get their 2px stems at the Welcome screen's sizes.
         * FreeType reads this once, when it draws the first text. */
        g_setenv("FREETYPE_PROPERTIES", "truetype:interpreter-version=35", FALSE);
    char *directory = cache ? g_strdup(cache) : g_build_filename(g_get_user_cache_dir(), "win4wine", "welcome", NULL);
    path = welcome_fontconfig(a->fonts, directory, a->english);
    g_setenv("FONTCONFIG_FILE", path, TRUE);
    g_free(path);
    g_free(directory);
    return a;
}

Bitmap *assets_bitmap(Assets *a, int module, ResName name, int key, gboolean alpha, gboolean dimmed)
{
    char *cached = g_strdup_printf("%d %s %u %d %d %d", module, name.text ? name.text : "", name.number, key, alpha,
                                   dimmed);
    Bitmap *b = g_hash_table_lookup(a->bitmaps, cached);

    if (b) {
        g_free(cached);
        return b;
    }
    Resources *r = module_of(a, module);
    gsize size;
    const guint8 *dib = r ? res_find_in(r, RES_NUMBER(RT_BITMAP), name, 0, &size) : NULL;
    b = dib ? bitmap_decode(dib, size, key, alpha, dimmed) : NULL;
    if (!b) {
        fprintf(stderr, "welcome: no bitmap %s%u\n", name.text ? name.text : "", name.number);
        b = g_new0(Bitmap, 1);
        b->width = b->height = 1;
        b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    }
    g_hash_table_insert(a->bitmaps, cached, b);
    return b;
}

static Bitmap *bitmap(Assets *a, int number, int key, gboolean alpha, gboolean dimmed)
{
    return assets_bitmap(a, MODULE_LOGONUI, RES_NUMBER(number), key, alpha, dimmed);
}

/* What User Accounts writes to WELCOME_SHARED (xp-explorer/helpers/useraccounts.c):
 * a 24-bit bitmap of this side. */
#define CHOSEN_SIDE 48
#define CHOSEN_BYTES (54 + CHOSEN_SIDE * CHOSEN_SIDE * 3)

static guint32 little(const guint8 *at, int bytes)
{
    guint32 value = 0;
    while (bytes--)
        value = value << 8 | at[bytes];
    return value;
}

/* The CHOSEN_BYTES of PATH, a file of WELCOME_SHARED (to be freed), or NULL.
 * Every user may write there, and this is read before anyone has logged on: only
 * a file of the account it is named after counts, and only the one kind of
 * bitmap, as the root helper checks it (session/account-root.c is_picture). It
 * is checked as it is read, so that nothing can take its place in between. */
static guint8 *chosen_picture(const char *path)
{
    char *name = g_path_get_basename(path);
    struct passwd *entry = getpwnam(name);
    struct stat found;
    guint8 *data = g_malloc(CHOSEN_BYTES + 1);
    gsize length = 0;
    gssize n;
    int fd = entry ? open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC) : -1;

    g_free(name);
    if (fd >= 0) {
        if (!fstat(fd, &found) && S_ISREG(found.st_mode) && found.st_uid == entry->pw_uid)
            while (length <= CHOSEN_BYTES && (n = read(fd, data + length, CHOSEN_BYTES + 1 - length)) > 0)
                length += n;
        close(fd);
    }
    if (length == CHOSEN_BYTES && data[0] == 'B' && data[1] == 'M' && little(data + 2, 4) == CHOSEN_BYTES &&
        little(data + 10, 4) == 54 && little(data + 14, 4) == 40 && little(data + 18, 4) == CHOSEN_SIDE &&
        little(data + 22, 4) == CHOSEN_SIDE && little(data + 26, 2) == 1 && little(data + 28, 2) == 24 &&
        little(data + 30, 4) == 0)
        return data;
    g_free(data);
    return NULL;
}

Bitmap *assets_picture(Assets *a, const char *path, gboolean dimmed)
{
    char *cached = g_strdup_printf("picture %s %d", path, dimmed), *data = NULL;
    gsize size;
    Bitmap *b = g_hash_table_lookup(a->bitmaps, cached);

    if (!b && g_str_has_prefix(path, WELCOME_SHARED "/")) {
        data = (char *)chosen_picture(path);
        size = CHOSEN_BYTES;
    } else if (!b)
        g_file_get_contents(path, &data, &size, NULL);
    if (!data) {
        g_free(cached);
        return b;
    }
    if (size >= 2 && data[0] == 'B' && data[1] == 'M') {
        b = bitmap_decode((guint8 *)data, size, KEY_NONE, FALSE, dimmed);
    } else {
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file_at_scale(path, 48, 48, FALSE, NULL);
        if (pixbuf) {
            /* As Gdk.cairo_set_source_pixbuf and a paint: premultiplied, unscaled. */
            cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 48, 48);
            int stride = cairo_image_surface_get_stride(surface);
            guint8 *buffer = cairo_image_surface_get_data(surface);
            int channels = gdk_pixbuf_get_n_channels(pixbuf), row = gdk_pixbuf_get_rowstride(pixbuf);
            const guint8 *in = gdk_pixbuf_read_pixels(pixbuf);
            for (int y = 0; y < MIN(48, gdk_pixbuf_get_height(pixbuf)); y++)
                for (int x = 0; x < MIN(48, gdk_pixbuf_get_width(pixbuf)); x++) {
                    const guint8 *p = in + y * row + x * channels;
                    guint8 alpha = channels == 4 ? p[3] : 255, *o = buffer + y * stride + 4 * x;
                    /* cairo's rounding of premultiplication: (c * a + 127) / 255 */
                    unsigned t;
                    t = p[2] * alpha + 0x80, o[0] = (t + (t >> 8)) >> 8;
                    t = p[1] * alpha + 0x80, o[1] = (t + (t >> 8)) >> 8;
                    t = p[0] * alpha + 0x80, o[2] = (t + (t >> 8)) >> 8;
                    o[3] = alpha;
                    if (dimmed && alpha) {
                        guint8 rgb[3] = {o[2] * 255 / alpha, o[1] * 255 / alpha, o[0] * 255 / alpha};
                        dim_color(rgb, rgb);
                        o[0] = rgb[2] * alpha / 255, o[1] = rgb[1] * alpha / 255, o[2] = rgb[0] * alpha / 255;
                    }
                }
            g_object_unref(pixbuf);
            cairo_surface_mark_dirty(surface);
            b = g_new(Bitmap, 1);
            b->width = b->height = 48;
            b->surface = surface;
        }
    }
    g_free(data);
    if (b)
        g_hash_table_insert(a->bitmaps, cached, b);
    else
        g_free(cached);
    return b;
}

/* ---- text: GDI's DrawText with Pango ---------------------------------------------------- */

/* The XP fonts by family (in lower case, as GDI matches names): file and index in a collection. */
static const struct {
    const char *family, *file;
    int index;
} FONT_FILES[] = {{"ms ui gothic", "msgothic.ttc", 2}, {"arial", "arial.ttf", 0}, {"tahoma", "tahoma.ttf", 0},
                  {"franklin gothic medium", "framd.ttf", 0}, {"microsoft sans serif", "micross.ttf", 0}};
/* Their own bold and italic faces. English XP media has them; where a face is
 * missing, GDI simulates the style from the regular one. */
static const struct {
    const char *family;
    gboolean bold, italic;
    const char *file;
} STYLE_FILES[] = {{"arial", TRUE, FALSE, "arialbd.ttf"},   {"arial", FALSE, TRUE, "ariali.ttf"},
                   {"arial", TRUE, TRUE, "arialbi.ttf"},    {"tahoma", TRUE, FALSE, "tahomabd.ttf"},
                   {"franklin gothic medium", FALSE, TRUE, "framdit.ttf"}};

static int font_index(const char *family)
{
    for (gsize i = 0; i < G_N_ELEMENTS(FONT_FILES); i++)
        if (!strcmp(FONT_FILES[i].family, family))
            return (int)i;
    return -1;
}

/* NAME as the family it is drawn with, in lower case if it is one of the XP
 * fonts: XP's font substitute for MS Shell Dlg, and the family XP's font mapper
 * picks for msgina's "Franklin Gothic". */
static char *font_family(const char *name)
{
    char *key = g_utf8_strdown(name, -1);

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
static const int *win_metrics(Assets *a, const char *file, int index)
{
    int *m = NULL;
    char *path, *data = NULL;
    gsize size;

    if (g_hash_table_contains(a->metrics, file))
        return g_hash_table_lookup(a->metrics, file);
    path = g_build_filename(a->fonts, file, NULL);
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
    g_hash_table_insert(a->metrics, g_strdup(file), m);
    return m;
}

/* VALUE font units at PX pixels per em, rounded half away from zero. */
static int scale(int value, int px, int em)
{
    int scaled = (abs(value) * px * 2 + em) / (2 * em);
    return value >= 0 ? scaled : -scaled;
}

typedef struct {
    int start, end;
} Span;

typedef struct {
    PangoLayout *layout;
    int x;
    GArray *spans; /* Span: what is underlined, in pixels from the run's left */
} Run;

typedef struct {
    GArray *runs; /* Run */
    int width;
} Line;

/* Laid out text: lines of runs, each run a Pango layout of one width class.
 *
 * Lines are tmHeight apart with baselines tmAscent below the top. The XP fonts
 * have no bold or italic faces: GDI draws bold by striking each glyph again 1px
 * to the right and widening every advance by 1px, and slants italic by 1/3
 * about the baseline. Underlines follow the font's post table. MS UI Gothic has
 * a BASE table, which Pango uses to move Latin text off the baseline of
 * Japanese text; GDI keeps one baseline, so each run of wide or narrow
 * characters is laid out on its own and placed on the line's baseline. */
struct Block {
    GArray *lines; /* Line */
    int ascent, descent, under, thickness;
    int bold;      /* strikes to add */
    double shear;
    int box;       /* -1: none */
    char align;
};

static gboolean wide(gunichar c)
{
    return g_unichar_iswide(c);
}

/* A Pango layout of TEXT and its advance as GDI takes it. */
static PangoLayout *shape(const char *text, int length, PangoFontDescription *font, int bold, int *advance)
{
    PangoLayout *layout = pango_layout_new(text_context());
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

/* The x of character K of a run's TEXT (LENGTH bytes, COUNT characters) in its layout, in pixels. */
static int char_x(PangoLayout *layout, const char *text, int count, int k)
{
    PangoRectangle rectangle;
    if (k >= count) {
        pango_layout_get_pixel_extents(layout, NULL, &rectangle);
        return rectangle.width;
    }
    pango_layout_index_to_pos(layout, g_utf8_offset_to_pointer(text, k) - text, &rectangle);
    return floor_div(rectangle.x, PANGO_SCALE);
}

Block *text_layout(Assets *a, const char *given, int px, TextStyle s)
{
    char *family = font_family(s.family ? s.family : a->face), *text;
    const char *style = NULL;
    int index = font_index(family);
    gboolean simulated;
    PangoFontDescription *font = pango_font_description_new();
    Block *block = g_new0(Block, 1);
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
    GHashTable *marks = g_hash_table_new(g_direct_hash, g_direct_equal);   /* character positions, + 1 */
    char **paragraphs;
    const int *m;

    if (s.bold || s.italic) {
        for (gsize i = 0; i < G_N_ELEMENTS(STYLE_FILES); i++)
            if (!strcmp(STYLE_FILES[i].family, family) && STYLE_FILES[i].bold == s.bold &&
                STYLE_FILES[i].italic == s.italic) {
                char *path = g_build_filename(a->fonts, STYLE_FILES[i].file, NULL);
                if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
                    style = STYLE_FILES[i].file;
                g_free(path);
            }
    }
    simulated = index >= 0 && !style;
    /* Set, not parsed: from_string() takes the "Medium" of Franklin Gothic Medium for a weight. */
    pango_font_description_set_family(font, family);
    pango_font_description_set_absolute_size(font, px * PANGO_SCALE);
    if (s.bold && !simulated)
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
    if (s.italic && !simulated)
        pango_font_description_set_style(font, PANGO_STYLE_ITALIC);
    block->bold = s.bold && simulated ? 1 : 0;
    block->shear = s.italic && simulated ? 1.0 / 3 : 0;
    block->box = s.width;
    block->align = s.align ? s.align : 'l';
    if (s.mnemonic) {
        /* Windows' "&S": underline the character, drop the ampersand. */
        GString *plain = g_string_new(NULL);
        int count = 0;
        for (const char *p = given; *p; p = g_utf8_next_char(p)) {
            if (*p == '&' && p[1]) {
                g_hash_table_add(marks, GINT_TO_POINTER(count + 1));
                p++;
            }
            g_string_append_len(plain, p, g_utf8_next_char(p) - p);
            count++;
        }
        text = g_string_free(plain, FALSE);
    } else {
        text = g_strdup(given);
        if (s.underline)
            for (int i = 0, n = g_utf8_strlen(text, -1); i < n; i++)
                g_hash_table_add(marks, GINT_TO_POINTER(i + 1));
    }
    if (*text)
        paragraphs = g_strsplit(text, "\n", -1);
    else {   /* no text is one empty line */
        paragraphs = g_new0(char *, 2);
        paragraphs[0] = g_strdup("");
    }
    for (char **p = paragraphs; *p; p++)
        wrap(lines, *p, font, block->bold, s.width);
    g_strfreev(paragraphs);
    block->lines = g_array_new(FALSE, FALSE, sizeof(Line));
    int position = 0;
    for (guint i = 0; i < lines->len; i++) {
        const char *line = lines->pdata[i];
        GArray *spans = chunks(line);
        Line laid = {g_array_new(FALSE, FALSE, sizeof(Run)), 0};
        for (guint k = 0; k < spans->len; k++) {
            int *span = &g_array_index(spans, int, k * 2), advance, length = span[1] - span[0];
            const char *chunk = line + span[0];
            int count = g_utf8_strlen(chunk, length);
            Run r = {shape(chunk, length, font, block->bold, &advance), laid.width,
                     g_array_new(FALSE, FALSE, sizeof(Span))};
            for (int c = 0; c < count; c++)
                if (g_hash_table_contains(marks, GINT_TO_POINTER(position + c + 1))) {
                    Span under = {char_x(r.layout, chunk, count, c) + block->bold,
                                  char_x(r.layout, chunk, count, c + 1) + block->bold};
                    g_array_append_val(r.spans, under);
                }
            g_array_append_val(laid.runs, r);
            laid.width += advance;
            position += count;
        }
        g_array_unref(spans);
        g_array_append_val(block->lines, laid);
        position += i + 1 < lines->len ? 1 : 0;
    }
    g_ptr_array_unref(lines);
    g_hash_table_destroy(marks);
    pango_font_description_free(font);
    m = style ? win_metrics(a, style, 0)
        : index >= 0 ? win_metrics(a, FONT_FILES[index].file, FONT_FILES[index].index) : NULL;
    if (m) {
        block->ascent = scale(m[0], px, m[2]);
        block->descent = scale(m[1], px, m[2]);
        block->under = -scale(m[3], px, m[2]);
        block->thickness = MAX(1, scale(m[4], px, m[2]));
    } else {
        block->ascent = (int)rint(px * 0.86);   /* Python rounds half to even, as rint does */
        block->descent = px - block->ascent;
        block->under = block->thickness = 1;
    }
    g_free(text);
    g_free(family);
    return block;
}

void text_free(Block *block)
{
    if (!block)
        return;
    for (guint i = 0; i < block->lines->len; i++) {
        Line *line = &g_array_index(block->lines, Line, i);
        for (guint k = 0; k < line->runs->len; k++) {
            g_object_unref(g_array_index(line->runs, Run, k).layout);
            g_array_unref(g_array_index(line->runs, Run, k).spans);
        }
        g_array_unref(line->runs);
    }
    g_array_unref(block->lines);
    g_free(block);
}

void text_size(const Block *block, int *width, int *height)
{
    int w = 0;
    for (guint i = 0; i < block->lines->len; i++)
        w = MAX(w, g_array_index(block->lines, Line, i).width);
    if (width)
        *width = w;
    if (height)
        *height = block->lines->len * (block->ascent + block->descent);
}

int text_line_height(const Block *block)
{
    return block->ascent + block->descent;
}

static void set_color(cairo_t *cr, const guint8 *c)
{
    cairo_set_source_rgb(cr, c[0] / 255.0, c[1] / 255.0, c[2] / 255.0);
}

void text_draw(cairo_t *cr, const Block *block, int x, int y, const guint8 color[3])
{
    cairo_save(cr);
    set_color(cr, color);
    pango_cairo_update_context(cr, text_context());
    for (guint row = 0; row < block->lines->len; row++) {
        const Line *line = &g_array_index(block->lines, Line, row);
        int baseline = y + block->ascent + row * (block->ascent + block->descent), offset = 0;
        /* DT_CENTER and DT_RIGHT round down as GDI does. */
        if (block->box >= 0 && block->align != 'l') {
            offset = block->box - line->width;
            if (block->align == 'c')
                offset = floor_div(offset, 2);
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
            for (guint u = 0; u < r->spans->len; u++) {
                const Span *span = &g_array_index(r->spans, Span, u);
                cairo_rectangle(cr, x + offset + r->x + span->start, baseline + block->under,
                                span->end - span->start, block->thickness);
                cairo_fill(cr);
            }
        }
        cairo_restore(cr);
    }
    cairo_restore(cr);
}

/* ---- drawing ------------------------------------------------------------------------------ */

void draw_fill(cairo_t *cr, const guint8 color[3], int x, int y, int w, int h)
{
    set_color(cr, color);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

void draw_blit(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, double alpha, gboolean nearest)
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
    cairo_paint_with_alpha(cr, alpha);
    cairo_restore(cr);
}

void draw_nine(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, int left, int top, int right, int bottom)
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

/* ---- the screen --------------------------------------------------------------------------- */

WelcomeScreen *welcome_screen_new(Assets *assets, int dpi)
{
    WelcomeScreen *s = g_new0(WelcomeScreen, 1);
    s->assets = assets;
    s->dpi = dpi;
    s->mode = MODE_LIST;
    s->hover = s->selected = -1;
    s->password = g_string_new(NULL);
    s->prompt = TRUE;
    s->status = g_strdup("");
    s->power = TRUE;
    s->dialog_focus = BUTTON_OFF;
    s->caret = TRUE;
    return s;
}

int welcome_add_user(WelcomeScreen *s, const char *name, const char *display, const char *picture)
{
    s->users = g_renew(WelcomeUser, s->users, s->count + 1);
    WelcomeUser *user = &s->users[s->count];
    user->name = g_strdup(name);
    user->display = g_strdup(display && *display ? display : name);
    user->picture = g_strdup(picture);
    user->password = TRUE;
    user->note = g_strdup("");
    return s->count++;
}

char *welcome_chosen_picture(const char *name)
{
    char *path = g_build_filename(WELCOME_SHARED, name, NULL);
    guint8 *data = chosen_picture(path);
    if (data) {
        g_free(data);
        return path;
    }
    g_free(path);
    return NULL;
}

void welcome_set_programs(WelcomeScreen *s, int user, int count)
{
    char *text = assets_string(s->assets, MODULE_LOGONUI, count == 1 ? 29 : 30);

    if (count > 0 && *text) {
        char *number = g_strdup_printf("%d", count), **parts = g_strsplit(text, "%d", -1);
        char *note = g_strjoinv(number, parts);
        welcome_set_note(s, user, note);
        g_free(note);
        g_strfreev(parts);
        g_free(number);
    } else {
        welcome_set_note(s, user, "");
    }
    g_free(text);
}

void welcome_set_note(WelcomeScreen *s, int user, const char *note)
{
    g_free(s->users[user].note);
    s->users[user].note = g_strdup(note ? note : "");
}

void welcome_set_status(WelcomeScreen *s, const char *status)
{
    g_free(s->status);
    s->status = g_strdup(status ? status : "");
}

void welcome_clear_layers(WelcomeScreen *s)
{
    for (int i = 0; i < 2; i++)
        g_clear_pointer(&s->layers[i], cairo_surface_destroy);
}

gboolean welcome_hibernates(const WelcomeScreen *s)
{
    return s->can_hibernate && (s->shift || !s->can_standby);
}

/* VALUE pixels at 96 DPI scaled to the screen's DPI, rounded as MulDiv does. */
int welcome_px(const WelcomeScreen *s, int value)
{
    return floor_div(value * s->dpi + 48, 96);
}

static int points(int pt, int dpi)
{
    return floor_div(pt * dpi + 36, 72);
}

int welcome_pt(const WelcomeScreen *s, int pt)
{
    return points(pt, s->dpi);
}

#define px(v) welcome_px(s, (v))
#define pt(v) welcome_pt(s, (v))

/* The bottom band's height: its parts scaled one by one (XP: 122 pixels at 120 DPI). */
static int bottom_band(const WelcomeScreen *s)
{
    int total = 0;
    for (gsize i = 0; i < G_N_ELEMENTS(BOTTOM_PARTS); i++)
        total += px(BOTTOM_PARTS[i]);
    return total;
}

/* ---- the scroll bar ----------------------------------------------------------------------- */

void scroll_to(Scroll *s, const ScrollArea *a, int offset)
{
    s->offset = a->bar.w ? CLAMP(offset, 0, MAX(0, a->content - a->bar.h)) : 0;
}

void scroll_show(Scroll *s, const ScrollArea *a, int top, int bottom)
{
    int offset = s->offset;
    if (bottom > offset + a->bar.h)
        offset = bottom - a->bar.h;
    if (top < offset)
        offset = top;
    scroll_to(s, a, offset);
}

Rect scroll_thumb(const Scroll *s, const ScrollArea *a)
{
    int track = a->bar.h - 2 * a->bar.w, range = MAX(1, a->content - a->bar.h);
    int h = CLAMP(floor_div(track * a->bar.h, MAX(1, a->content)), MIN(8, track), track);
    return (Rect){a->bar.x, a->bar.y + a->bar.w + floor_div((track - h) * MIN(s->offset, range), range), a->bar.w, h};
}

ScrollPart scroll_part_at(const Scroll *s, const ScrollArea *a, int x, int y)
{
    Rect bar = a->bar, thumb;
    if (!bar.w || x < bar.x || x >= bar.x + bar.w || y < bar.y || y >= bar.y + bar.h)
        return SCROLL_NONE;
    thumb = scroll_thumb(s, a);
    return y < bar.y + bar.w ? SCROLL_UP : y >= bar.y + bar.h - bar.w ? SCROLL_DOWN
           : y < thumb.y ? SCROLL_PAGE_UP : y >= thumb.y + thumb.h ? SCROLL_PAGE_DOWN : SCROLL_THUMB;
}

static void scroll_step(Scroll *s, const ScrollArea *a)
{
    int step = s->pressed == SCROLL_UP || s->pressed == SCROLL_DOWN ? SCROLL_LINE : a->bar.h - SCROLL_LINE;
    scroll_to(s, a, s->offset + (s->pressed == SCROLL_UP || s->pressed == SCROLL_PAGE_UP ? -step : step));
}

gboolean scroll_press(Scroll *s, const ScrollArea *a, int x, int y)
{
    s->pressed = scroll_part_at(s, a, x, y);
    if (s->pressed == SCROLL_THUMB)
        s->grip = y - scroll_thumb(s, a).y;
    else if (s->pressed != SCROLL_NONE)
        scroll_step(s, a);
    return s->pressed != SCROLL_NONE;
}

gboolean scroll_drag(Scroll *s, const ScrollArea *a, int y)
{
    int before = s->offset, room = a->bar.h - 2 * a->bar.w - scroll_thumb(s, a).h;
    if (s->pressed != SCROLL_THUMB || room <= 0)
        return FALSE;
    scroll_to(s, a, floor_div((y - s->grip - a->bar.y - a->bar.w) * (a->content - a->bar.h) + room / 2, room));
    return s->offset != before;
}

gboolean scroll_repeat(Scroll *s, const ScrollArea *a, int x, int y)
{
    int before = s->offset;
    if (s->pressed == SCROLL_NONE || s->pressed == SCROLL_THUMB || scroll_part_at(s, a, x, y) != s->pressed)
        return FALSE;
    scroll_step(s, a);
    return s->offset != before;
}

typedef struct {
    int center, left, divider, list_x;
    int right;   /* of the accounts: the panel's, or the scroll bar's left */
    int shown;   /* the accounts shown: all of them, the selected one alone (first), or none */
    int first;
    int top;     /* of the first one */
    ScrollArea area;
} Geometry;

static Geometry geometry(const WelcomeScreen *s, int width, int height)
{
    Geometry g;
    int top_band = px(TOP), panel = px(PANEL);

    g.center = floor_div(top_band + height - bottom_band(s), 2);
    if (s->mode == MODE_STATUS)
        g.left = floor_div(width - panel, 2);
    else
        /* XP: the divider of the right panel is at width/2 - 2 at every size (96 DPI); above,
         * it moves left by half of what the panel grew (measured at 120 and 144 DPI). */
        g.left = floor_div(width, 2) - 2 - panel - floor_div(panel - PANEL, 2);
    g.divider = g.left + panel;
    g.first = 0;
    if (s->mode == MODE_WELCOME)
        g.shown = 0;
    else if (s->mode == MODE_LOGON) {
        g.shown = s->selected >= 0 ? 1 : 0;
        g.first = MAX(s->selected, 0);
    } else
        g.shown = s->count;
    g.top = g.center - floor_div(px(ITEM) * g.shown, 2);
    g.right = g.divider + px(PANEL);
    g.area = (ScrollArea){{g.right, top_band, 0, height - bottom_band(s) - top_band}, 0};
    g.area.content = px(ITEM) * g.shown + 2 * px(LIST_PAD);
    if (s->mode == MODE_LIST && g.shown > 1 && g.area.content > g.area.bar.h) {
        g.right -= px(SCROLL_BAR);
        g.area.bar.x = g.right, g.area.bar.w = px(SCROLL_BAR);
        g.top = top_band + px(LIST_PAD) - CLAMP(s->scroll.offset, 0, g.area.content - g.area.bar.h);
    }
    if (s->mode == MODE_LOGON && s->slide > 0)
        g.top += (int)lround(s->slide * (g.center - floor_div(px(ITEM) * s->count, 2) + px(ITEM) * g.first - g.top));
    g.list_x = g.divider + px(1 + 26);
    return g;
}

ScrollArea welcome_scroll_area(WelcomeScreen *s, int width, int height)
{
    return geometry(s, width, height).area;
}

void welcome_show_user(WelcomeScreen *s, int width, int height, int index)
{
    ScrollArea area = welcome_scroll_area(s, width, height);
    if (index >= 0)
        scroll_show(&s->scroll, &area, px(LIST_PAD) + px(ITEM) * index, px(LIST_PAD) + px(ITEM) * (index + 1));
}

/* An account's name, logonui's account face at its size rcint(45); one that is
 * wider than its place ends in "...". */
static Block *name_layout(WelcomeScreen *s, const Geometry *g, const char *name)
{
    TextStyle style = TEXT_PLAIN;
    int size = pt(assets_int(s->assets, MODULE_LOGONUI, 45, 12)), w;
    /* Beside the scroll bar the dots may be cut themselves (measured). */
    int room = g->right + (g->area.bar.w ? px(5) : -px(5)) - g->list_x - px(5 + 2 + 58 + 7);
    style.family = s->assets->account_face;
    Block *b = text_layout(s->assets, name, size, style);
    text_size(b, &w, NULL);
    for (glong length = g_utf8_strlen(name, -1) - 1; w > room && length > 0; length--) {
        char *start = g_utf8_substring(name, 0, length), *cut = g_strconcat(start, "...", NULL);
        text_free(b);
        b = text_layout(s->assets, cut, size, style);
        text_size(b, &w, NULL);
        g_free(cut);
        g_free(start);
    }
    return b;
}

static int name_width(WelcomeScreen *s, const Geometry *g, int i)
{
    Block *b = name_layout(s, g, s->users[i].display);
    int w;
    text_size(b, &w, NULL);
    text_free(b);
    return w;
}

int welcome_item_at(WelcomeScreen *s, int width, int height, int x, int y)
{
    Geometry g = geometry(s, width, height);
    Rect view = g.area.bar;

    if (s->mode != MODE_LIST || s->dialog || (view.w && (y < view.y || y >= view.y + view.h)))
        return -1;
    for (int k = 0; k < g.shown; k++) {
        int i = g.first + k, top = g.top + px(ITEM) * k;
        if (g.list_x <= x && x < g.right && top <= y && y < top + px(ITEM)) {
            if (i == s->selected && y >= top + px(5 + 2 + 58 + 2))
                return -1;
            /* Only the picture and the name take the pointer, as in XP. */
            if (x < g.list_x + px(7 + 58 + 7) + name_width(s, &g, i) || i == s->selected)
                return i;
        }
    }
    return -1;
}

/* "Turn off computer": the bottom band's face at the buttons' size rcint(42). */
static Block *power_layout(WelcomeScreen *s, gboolean underline)
{
    char *words = assets_string(s->assets, MODULE_LOGONUI, 11);
    TextStyle style = TEXT_PLAIN;
    style.underline = underline;
    style.family = s->assets->bottom_face;
    Block *b = text_layout(s->assets, words, pt(assets_int(s->assets, MODULE_LOGONUI, 42, 12)), style);
    g_free(words);
    return b;
}

Rect welcome_power_rect(WelcomeScreen *s, int width, int height)
{
    Block *b = power_layout(s, FALSE);
    int w;
    (void)width;
    text_size(b, &w, NULL);
    text_free(b);
    return (Rect){px(25), height - bottom_band(s) + px(2) + px(20), px(26 + 2) + w, px(26)};
}

void welcome_password_rects(WelcomeScreen *s, int width, int height, Rect *edit, Rect *go)
{
    Geometry g = geometry(s, width, height);
    int k = s->mode == MODE_LOGON ? 0 : MAX(s->selected, 0);
    int top = g.top + px(ITEM) * k, x = g.list_x + px(71);
    /* The edit is as tall as its Arial 16pt line and borders; the empty keyboard element and
     * the go button each keep a 5px margin. Above 96 DPI XP's edit is a pixel lower than 29
     * scaled (35 at 120 DPI, 43 at 144), its bottom where it is at 96 DPI. */
    int h = px(29) - (s->dpi > 96), row = top + px(ITEM) - h;

    *edit = (Rect){x, row, px(163), h};
    *go = (Rect){x + px(163) + 2 * px(5), row + px(1), px(26), px(26)};
}

/* The shutdown dialog's control ID (the last of that number, as the template has it), or NULL. */
static const ResControl *control(const WelcomeScreen *s, guint32 id)
{
    const ResDialog *d = s->assets->dialog;
    for (int i = d ? d->count - 1 : -1; i >= 0; i--)
        if (d->controls[i].id == id)
            return &d->controls[i];
    return NULL;
}

static const char *control_text(const WelcomeScreen *s, guint32 id)
{
    const ResControl *c = control(s, id);
    return c ? c->label : "";
}

/* The shutdown dialog template's face and point size. */
static const char *dialog_font(const WelcomeScreen *s, int *size)
{
    const ResDialog *d = s->assets->dialog;
    if (d && d->face) {
        *size = d->size;
        return d->face;
    }
    *size = 9;
    return s->assets->face;
}

/* The dialog's base units: its font as GdiGetCharDimensions measures it. At 96 DPI, by the
 * template's face and size: Japanese XP's MS UI Gothic 9pt is 7x12, English XP's MS Shell
 * Dlg 8pt (Microsoft Sans Serif) 6x13 (the dialog is 313x199 there). */
static void base_units(WelcomeScreen *s, int *x, int *y)
{
    int size, width, height;
    const char *face = dialog_font(s, &size);
    char *lower = g_utf8_strdown(face, -1);
    gboolean known = TRUE;

    if (s->dpi == 96 && !strcmp(lower, "ms ui gothic") && size == 9)
        *x = 7, *y = 12;
    else if (s->dpi == 96 && !strcmp(lower, "ms shell dlg") && size == 8)
        *x = 6, *y = 13;
    else
        known = FALSE;
    g_free(lower);
    if (known)
        return;
    TextStyle style = TEXT_PLAIN;
    style.family = face;
    Block *b = text_layout(s->assets, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", pt(size), style);
    text_size(b, &width, &height);
    text_free(b);
    *x = floor_div(floor_div(width, 26) + 1, 2);
    *y = height;
}

static int dlu(int value, int base, int divisor)
{
    return floor_div(value * base + divisor / 2, divisor);
}

typedef struct {
    Rect frame, client, cancel, flag, title, standby, off, restart, standby_label, off_label, restart_label;
} DialogRects;

static DialogRects dialog_rects(WelcomeScreen *s, int width, int height)
{
    DialogRects r = {0};
    const ResDialog *d = s->assets->dialog;
    int base_x, base_y;

    if (!d)
        return r;
    base_units(s, &base_x, &base_y);
    int w = dlu(d->width, base_x, 4), h = dlu(d->height, base_y, 8);
    /* The 1px frame sits at (width - client) / 2 and one third down (XP at 800x600 and 1280x800). */
    int x = floor_div(width - w, 2) + 1, y = floor_div(height - h - 2, 3) + 2;
    r.frame = (Rect){x - 1, y - 1, w + 2, h + 2};
    r.client = (Rect){x, y, w, h};
    struct {
        Rect *rect;
        guint32 id;
    } places[] = {{&r.cancel, 2}, {&r.flag, 20101}, {&r.title, 20102}, {&r.standby, 20104}, {&r.off, 20103},
                  {&r.restart, 20105}, {&r.standby_label, 20108}, {&r.off_label, 20107}, {&r.restart_label, 20109}};
    for (gsize i = 0; i < G_N_ELEMENTS(places); i++) {
        /* As CreateDialog: x, y, cx and cy are each converted from DLUs. */
        const ResControl *c = control(s, places[i].id);
        if (c)
            *places[i].rect = (Rect){x + dlu(c->x, base_x, 4), y + dlu(c->y, base_y, 8), dlu(c->width, base_x, 4),
                                     dlu(c->height, base_y, 8)};
    }
    return r;
}

Rect welcome_dialog_rect(WelcomeScreen *s, int width, int height, WelcomeButton button)
{
    DialogRects r = dialog_rects(s, width, height);
    return button == BUTTON_STANDBY ? r.standby : button == BUTTON_OFF ? r.off : button == BUTTON_RESTART ? r.restart
           : button == BUTTON_CANCEL ? r.cancel : r.frame;
}

/* A color as the screen shows it: faded behind the shutdown dialog. */
static const guint8 *tint(gboolean dimmed, const guint8 color[3], guint8 out[3])
{
    if (dimmed)
        dim_color(color, out);
    else
        memcpy(out, color, 3);
    return out;
}

/* A balloon tip, as XP shows under the password box and over the shutdown buttons.
 *
 * The body starts 16px left of the stem and 19px below its tip; its corners
 * and outline follow the pixels of XP's rounded region (measured). XP keeps the
 * balloon's text and size at every DPI; only its error icon grows (to about
 * 32px at 144 DPI, not reproduced). TITLE and BODY NULL: the wrong password's. */
static void draw_balloon(WelcomeScreen *s, cairo_t *cr, int tip_x, int tip_y, const char *title_given,
                         const char *body_given, gboolean icon, int wrap_width)
{
    Assets *a = s->assets;
    char *title_text = title_given ? g_strdup(title_given) : assets_string(a, MODULE_LOGONUI, 10), *body_text;
    Block *title, *body;
    int tw, th, bw, bh, left = tip_x - 16, top = tip_y + 19, width, height;
    int title_left = icon ? 36 : 12, body_top = icon ? 30 : 38;
    static const int inset[] = {5, 3, 2, 1, 1};
    int first, count, *x0, *x1;
    TextStyle style = TEXT_PLAIN;

    if (body_given)
        body_text = g_strdup(body_given);
    else {
        char *raw = assets_string(a, MODULE_LOGONUI, 8), **parts = g_strsplit(raw, "\\n", -1);
        body_text = g_strjoinv("\n", parts);
        g_strfreev(parts);
        g_free(raw);
    }
    style.family = a->system_face;
    style.bold = TRUE;
    title = text_layout(a, title_text, points(a->system_size, 96), style);
    style.bold = FALSE;
    style.width = wrap_width;
    body = text_layout(a, body_text, points(a->system_size, 96), style);
    text_size(title, &tw, &th);
    text_size(body, &bw, &bh);
    width = MAX(title_left + tw, 12 + bw) + 13;
    height = body_top + bh + 10;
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
    if (icon) {
        /* The error icon is drawn, not taken from user32. */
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
    text_draw(cr, title, left + title_left, top + 11, BLACK);
    text_draw(cr, body, left + 12, top + body_top, BLACK);
    text_free(title);
    text_free(body);
    g_free(x0);
    g_free(x1);
    g_free(title_text);
    g_free(body_text);
}

/* COUNT bullets of the password box; its text's width. */
static Block *password_dots(Assets *a, WelcomeScreen *s, int count, int *w)
{
    GString *bullets = g_string_new(NULL);
    TextStyle style = TEXT_PLAIN;
    for (int i = 0; i < count; i++)
        g_string_append(bullets, "●");
    style.family = "Arial";
    Block *dots = text_layout(a, bullets->str, pt(16), style);
    g_string_free(bullets, TRUE);
    *w = 0;
    if (count)
        text_size(dots, w, NULL);
    return dots;
}

int welcome_password_at(WelcomeScreen *s, int width, int height, int x)
{
    Rect edit, go;
    int w, count = (int)g_utf8_strlen(s->password->str, -1);
    welcome_password_rects(s, width, height, &edit, &go);
    text_free(password_dots(s->assets, s, count, &w));
    if (!count || !w)
        return 0;
    /* The bullets are all of one width. */
    return CLAMP(floor_div((x - edit.x - px(3 + 6) + s->password_scroll) * count * 2 + w, 2 * w), 0, count);
}

static void draw_password(WelcomeScreen *s, cairo_t *cr, int width, int height, gboolean dimmed)
{
    Assets *a = s->assets;
    Rect edit, go;
    char *label_text = assets_string(a, MODULE_LOGONUI, 6), *label_face = assets_string(a, MODULE_LOGONUI, 48);
    Block *label, *dots;
    int lw, lh, tx, ty, dw, count = g_utf8_strlen(s->password->str, -1);
    TextStyle style = TEXT_PLAIN;
    guint8 color[3];

    welcome_password_rects(s, width, height, &edit, &go);
    style.family = *label_face ? label_face : NULL;
    label = text_layout(a, label_text, pt(assets_int(a, MODULE_LOGONUI, 47, 9)), style);
    text_size(label, &lw, &lh);
    text_draw(cr, label, edit.x + px(3 + INSET), edit.y - px(3) - lh, tint(dimmed, WHITE, color));
    draw_nine(cr, bitmap(a, 102, KEY_MAGENTA, FALSE, dimmed), edit.x, edit.y, edit.w, edit.h, 3, 3, 5, 5);
    /* The edit's formatting rectangle starts inside the 3px border; the EDIT control
     * leaves 6px before the first character of Arial 16pt (measured). */
    dots = password_dots(a, s, count, &dw);
    /* It scrolls so that the caret shows. */
    int inner = edit.w - px(8 + 6) - 1, at = MIN(s->caret_at, count);
    int caret = count ? dw * at / count : 0;
    s->password_scroll = CLAMP(MAX(0, MIN(s->password_scroll, dw - inner)), caret - inner, caret);
    tx = edit.x + px(3 + 6) - s->password_scroll;
    ty = edit.y + px(3);
    cairo_save(cr);
    cairo_rectangle(cr, edit.x + px(3), edit.y + px(3), edit.w - px(8), edit.h - px(8));
    cairo_clip(cr);
    if (count)
        text_draw(cr, dots, tx, ty, tint(dimmed, BLACK, color));
    int from = MIN(s->selected_from, count), to = MIN(s->selected_to, count);
    if (from < to) {
        static const guint8 selection[3] = {49, 106, 197};   /* Luna's Highlight */
        tint(dimmed, selection, color);
        cairo_set_source_rgb(cr, color[0] / 255.0, color[1] / 255.0, color[2] / 255.0);
        cairo_rectangle(cr, tx + dw * from / count, ty, dw * to / count - dw * from / count, text_line_height(dots));
        cairo_fill_preserve(cr);
        cairo_clip(cr);
        text_draw(cr, dots, tx, ty, tint(dimmed, WHITE, color));
    }
    if (s->caret && !s->dialog)
        text_edit_caret(cr, tx + caret, ty, text_line_height(dots));
    cairo_restore(cr);
    draw_blit(cr, bitmap(a, 103, KEY_CORNER, FALSE, dimmed), go.x, go.y, go.w, go.h, 1, TRUE);
    text_free(label);
    text_free(dots);
    g_free(label_text);
    g_free(label_face);
}

/* The balloon after a wrong password (or with another reason), over the list and its scroll bar. */
static void draw_error(WelcomeScreen *s, cairo_t *cr, int width, int height)
{
    Rect edit, go, view = welcome_scroll_area(s, width, height).bar;
    welcome_password_rects(s, width, height, &edit, &go);
    int y = edit.y + floor_div(edit.h, 2);
    if (!view.w || (y >= view.y && y < view.y + view.h))
        draw_balloon(s, cr, edit.x + floor_div(edit.w, 2) - 1, y, s->error_title, s->error_text, TRUE, -1);
}

/* Blend what was drawn over the area with what was there (UNDER), as AlphaBlend with a constant alpha. */
static void fade(cairo_surface_t *target, Rect area, const guint8 *under, int alpha)
{
    cairo_surface_flush(target);
    guint8 *data = cairo_image_surface_get_data(target);
    int stride = cairo_image_surface_get_stride(target);
    for (int r = 0; r < area.h; r++) {
        guint8 *row = data + (gsize)(area.y + r) * stride + 4 * area.x;
        const guint8 *old = under + (gsize)r * 4 * area.w;
        for (int i = 0; i < 4 * area.w; i++)
            row[i] = (row[i] * alpha + old[i] * (255 - alpha) + 127) / 255;
    }
    cairo_surface_mark_dirty(target);
}

static void draw_user(WelcomeScreen *s, cairo_t *cr, int width, int height, const Geometry *g, int i, int top,
                      gboolean dimmed)
{
    Assets *a = s->assets;
    WelcomeUser *user = &s->users[i];
    int x = g->list_x;
    gboolean list = s->mode == MODE_LIST, selected = i == s->selected;
    gboolean hot = list && (s->hover >= 0 || s->selected >= 0);
    gboolean lit = s->mode == MODE_LOGON || i == s->hover || selected || !hot;
    gboolean lit_frame = list && (selected || i == s->hover);
    Bitmap *frame = bitmap(a, lit_frame ? 119 : 113, KEY_NONE, TRUE, dimmed);
    /* The picture's frame keeps its 7px offset at every DPI (measured at 144 DPI). */
    int fx = x + 5 + 2, fy = top + 5 + 2, nh, name_x = x + px(5 + 2 + 58 + 7) + INSET;
    cairo_surface_t *target = cairo_get_target(cr);
    Rect area = {x, top, g->right - x, px(ITEM)}, view = g->area.bar;
    guint8 *under = NULL, color[3];
    Block *name;

    if (selected && list)
        /* The list keeps 5px free on its right. */
        draw_nine(cr, bitmap(a, 112, KEY_MAGENTA, FALSE, dimmed), x, top, g->right - (view.w ? 0 : px(5)) - x, px(72),
                  8, 8, 0, 8);
    if (!lit && cairo_surface_get_type(target) == CAIRO_SURFACE_TYPE_IMAGE) {
        /* Within the surface: what is outside is not drawn anyway. */
        int sw = cairo_image_surface_get_width(target), sh = cairo_image_surface_get_height(target);
        if (area.x < 0)
            area.w += area.x, area.x = 0;
        int first = view.w ? MAX(0, view.y) : 0;
        if (view.w)
            area.h = MIN(area.h, view.y + view.h - area.y);
        if (area.y < first)
            area.h -= first - area.y, area.y = first;
        area.w = MIN(area.w, sw - area.x);
        area.h = MIN(area.h, sh - area.y);
        if (area.w > 0 && area.h > 0) {
            cairo_surface_flush(target);
            const guint8 *data = cairo_image_surface_get_data(target);
            int stride = cairo_image_surface_get_stride(target);
            under = g_malloc((gsize)4 * area.w * area.h);
            for (int r = 0; r < area.h; r++)
                memcpy(under + (gsize)r * 4 * area.w, data + (gsize)(area.y + r) * stride + 4 * area.x, 4 * area.w);
        }
    }
    draw_blit(cr, frame, fx, fy, px(frame->width), px(frame->height), 1, s->dpi == 96);
    if (user->picture) {
        Bitmap *picture = assets_picture(a, user->picture, dimmed);
        if (!picture) {   /* An unreadable picture leaves the frame empty. */
            fprintf(stderr, "cannot read %s\n", user->picture);
            g_clear_pointer(&user->picture, g_free);
        } else
            draw_blit(cr, picture, fx + px(5), fy + px(5), px(48), px(48), 1, FALSE);
    }
    name = name_layout(s, g, user->display);
    text_draw(cr, name, name_x, fy, tint(dimmed, TEXT, color));
    text_size(name, NULL, &nh);
    /* The password's label takes the place of the account's note. */
    gboolean typing = selected && (s->prompt || s->error);
    const char *line = s->mode == MODE_LOGON ? s->status : list && !typing ? user->note : "";
    if (line && *line) {
        TextStyle style = TEXT_PLAIN;
        style.bold = TRUE;
        style.family = a->account_face;
        Block *note = text_layout(a, line, pt(assets_int(a, MODULE_LOGONUI, 46, 9)), style);
        text_draw(cr, note, name_x, fy + nh, tint(dimmed, selected && list ? TEXT : STATUS, color));
        text_free(note);
    }
    text_free(name);
    if (under) {
        fade(target, area, under, 96);
        g_free(under);
    }
    if (selected && list && (s->prompt || s->error))
        draw_password(s, cr, width, height, dimmed);
}

/* State STATE of COUNT in one of Luna's bitmaps, whose states are one above the other. */
static void luna_cell(Assets *a, cairo_t *cr, const char *name, int count, int state, Rect r, int margin_x, int margin_y,
                      int w, int h, gboolean dimmed)
{
    Bitmap *image = assets_bitmap(a, MODULE_LUNA, RES_TEXT(name), KEY_MAGENTA, FALSE, dimmed);
    int part = image->height / count;
    Bitmap cell = {image->width, part,
                   cairo_surface_create_for_rectangle(image->surface, 0, part * state, image->width, part)};
    if (w)   /* in the middle, W by H of it at 96 DPI */
        draw_blit(cr, &cell, r.x + floor_div(r.w - w, 2), r.y + floor_div(r.h - h, 2), w, h, 1, TRUE);
    else
        draw_nine(cr, &cell, r.x, r.y, r.w, r.h, margin_x, margin_y, margin_x, margin_y);
    cairo_surface_destroy(cell.surface);
}

/* The accounts' scroll bar, as Luna draws it; plain without the theme. */
static void draw_scroll(WelcomeScreen *s, cairo_t *cr, const ScrollArea *area, gboolean dimmed)
{
    Assets *a = s->assets;
    Rect bar = area->bar, thumb = scroll_thumb(&s->scroll, area);
    Rect up = {bar.x, bar.y, bar.w, bar.w}, down = {bar.x, bar.y + bar.h - bar.w, bar.w, bar.w};
    ScrollPart parts[3] = {SCROLL_UP, SCROLL_DOWN, SCROLL_THUMB};
    int states[3];

    for (int i = 0; i < 3; i++)
        states[i] = s->scroll.pressed == parts[i] ? 2 : s->scroll.hover == parts[i] ? 1 : 0;
    if (!a->luna) {
        Rect rects[3] = {up, down, thumb};
        cairo_set_source_rgb(cr, 0.93, 0.92, 0.88);
        cairo_rectangle(cr, bar.x, bar.y, bar.w, bar.h);
        cairo_fill(cr);
        for (int i = 0; i < 3; i++) {
            cairo_set_source_rgb(cr, 0.6, 0.7, 0.95);
            cairo_rectangle(cr, rects[i].x + 1, rects[i].y + 1, rects[i].w - 2, rects[i].h - 2);
            cairo_fill(cr);
        }
        return;
    }
    luna_cell(a, cr, "BLUE_SCROLLSHAFTVERTICAL_BMP", 4, 0, bar, 1, 0, 0, 0, dimmed);
    luna_cell(a, cr, "BLUE_SCROLLARROWS_BMP", 16, states[0], up, 5, 5, 0, 0, dimmed);
    luna_cell(a, cr, "BLUE_SCROLLARROWGLYPHS_BMP", 16, states[0], up, 0, 0, px(9), px(9), dimmed);
    luna_cell(a, cr, "BLUE_SCROLLARROWS_BMP", 16, 4 + states[1], down, 5, 5, 0, 0, dimmed);
    luna_cell(a, cr, "BLUE_SCROLLARROWGLYPHS_BMP", 16, 4 + states[1], down, 0, 0, px(9), px(9), dimmed);
    luna_cell(a, cr, "BLUE_SCROLLTHUMBVERTICAL_BMP", 4, states[2], thumb, 5, 5, 0, 0, dimmed);
    if (thumb.h >= px(17))
        luna_cell(a, cr, "BLUE_SCROLLTHUMBGRIPPERVERTICAL_BMP", 4, states[2], thumb, 0, 0, px(8), px(8), dimmed);
}

/* A push button as Luna draws it: Blue\button.bmp, five states, sizing margins 8, 8, 9, 9. */
static void draw_button(WelcomeScreen *s, cairo_t *cr, Rect rect, const char *caption)
{
    Assets *a = s->assets;
    int size, h;
    const char *face = dialog_font(s, &size);

    if (a->luna) {
        Bitmap *image = assets_bitmap(a, MODULE_LUNA, RES_TEXT("BLUE_BUTTON_BMP"), KEY_NONE, TRUE, FALSE);
        int state = s->dialog_pressed == BUTTON_CANCEL ? 2 : s->dialog_hover == BUTTON_CANCEL ? 1 : 0;
        int part = image->height / 5;
        Bitmap cell = {image->width, part,
                       cairo_surface_create_for_rectangle(image->surface, 0, part * state, image->width, part)};
        draw_nine(cr, &cell, rect.x, rect.y, rect.w, rect.h, 8, 9, 8, 9);
        cairo_surface_destroy(cell.surface);
    } else {
        cairo_set_source_rgb(cr, 0, 60 / 255.0, 116 / 255.0);
        cairo_rectangle(cr, rect.x, rect.y, rect.w, rect.h);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 243 / 255.0, 243 / 255.0, 239 / 255.0);
        cairo_rectangle(cr, rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2);
        cairo_fill(cr);
    }
    TextStyle style = TEXT_PLAIN;
    style.family = face;
    style.width = rect.w;
    style.align = 'c';
    Block *b = text_layout(a, caption, pt(size), style);
    text_size(b, NULL, &h);
    text_draw(cr, b, rect.x, rect.y + floor_div(rect.h - h, 2), BLACK);
    text_free(b);
}

static void draw_dialog(WelcomeScreen *s, cairo_t *cr, int width, int height)
{
    Assets *a = s->assets;
    DialogRects r = dialog_rects(s, width, height);
    Bitmap *background = assets_bitmap(a, MODULE_MSGINA, RES_NUMBER(20142), KEY_NONE, FALSE, FALSE);
    Bitmap *flag = assets_bitmap(a, MODULE_MSGINA, RES_NUMBER(20143), KEY_NONE, FALSE, FALSE);
    Bitmap *strip = assets_bitmap(a, MODULE_MSGINA, RES_NUMBER(20150), KEY_MAGENTA, FALSE, FALSE);
    char *face;
    int h;
    TextStyle style = TEXT_PLAIN;
    static const guint8 GREY[] = {160, 160, 160};
    guint32 standby_id = welcome_hibernates(s) ? 20106 : 20104;

    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_rectangle(cr, r.frame.x, r.frame.y, r.frame.w, r.frame.h);
    cairo_fill(cr);
    draw_blit(cr, background, r.client.x, r.client.y, r.client.w, r.client.h, 1, TRUE);
    draw_blit(cr, flag, r.flag.x + (r.flag.w - flag->width) / 2, r.flag.y + (r.flag.h - flag->height) / 2, flag->width,
              flag->height, 1, TRUE);
    face = assets_string(a, MODULE_MSGINA, 20125);
    style.family = *face ? face : NULL;
    Block *title = text_layout(a, control_text(s, 20102), pt(assets_int(a, MODULE_MSGINA, 20126, 14)), style);
    text_size(title, NULL, &h);
    text_draw(cr, title, r.title.x, r.title.y + floor_div(r.title.h - h, 2), WHITE);
    text_free(title);
    g_free(face);
    struct {
        WelcomeButton name;
        int base;
        guint32 id;
        Rect button, label;
    } buttons[] = {{BUTTON_STANDBY, 3, standby_id, r.standby, r.standby_label}, {BUTTON_OFF, 0, 20103, r.off, r.off_label},
                   {BUTTON_RESTART, 6, 20105, r.restart, r.restart_label}};
    face = assets_string(a, MODULE_MSGINA, 20127);
    for (int i = 0; i < 3; i++) {
        gboolean enabled = buttons[i].name != BUTTON_STANDBY || s->can_standby || s->can_hibernate;
        int index = 9;
        Rect b = buttons[i].button, l = buttons[i].label;
        if (enabled) {
            /* Each button has normal, pressed and lit images; the focused one is lit too. */
            int state = s->dialog_pressed == buttons[i].name ? 1
                        : buttons[i].name == s->dialog_hover || buttons[i].name == s->dialog_focus ? 2 : 0;
            index = buttons[i].base + state;
        }
        if (b.w > 0 && b.h > 0) {
            cairo_save(cr);
            cairo_rectangle(cr, b.x, b.y, b.w, b.h);
            cairo_clip(cr);
            cairo_translate(cr, b.x, b.y);
            cairo_scale(cr, b.w / 32.0, b.h / 32.0);
            cairo_set_source_surface(cr, strip->surface, 0, -32 * index);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        TextStyle label = TEXT_PLAIN;
        label.bold = TRUE;
        label.mnemonic = TRUE;
        label.width = l.w;
        label.align = 'c';
        label.family = *face ? face : NULL;
        Block *text = text_layout(a, control_text(s, buttons[i].id), pt(assets_int(a, MODULE_MSGINA, 20128, 9)),
                                  label);
        text_draw(cr, text, l.x, l.y, enabled ? WHITE : GREY);
        text_free(text);
    }
    g_free(face);
    draw_button(s, cr, r.cancel, control_text(s, 2));
    if (s->tooltip != BUTTON_NONE) {
        guint32 id = s->tooltip == BUTTON_STANDBY ? standby_id : s->tooltip == BUTTON_OFF ? 20103 : 20105;
        /* Where the computer can hibernate, standby's text tells of the Shift key. */
        int standby = welcome_hibernates(s) ? 20133 : s->can_hibernate ? 20131 : 20130;
        int number = s->tooltip == BUTTON_STANDBY ? standby : s->tooltip == BUTTON_OFF ? 20129 : 20132;
        char **parts = g_strsplit(control_text(s, id), "&", -1), *name = g_strjoinv("", parts);
        char *body = assets_string(a, MODULE_MSGINA, number);
        /* Below the pointer by half a cursor (SM_CYCURSOR 32), at most 300px of text wide. */
        draw_balloon(s, cr, s->tooltip_x, s->tooltip_y + 16, name, body, FALSE, 300);
        g_free(body);
        g_free(name);
        g_strfreev(parts);
    }
}

/* The screen; DIMMED as behind the shutdown dialog, WITH_DIALOG with that dialog over it. */
static void draw(WelcomeScreen *s, cairo_t *cr, int width, int height, gboolean dimmed, gboolean with_dialog)
{
    Assets *a = s->assets;
    Geometry g = geometry(s, width, height);
    int top_band = px(TOP), bottom = bottom_band(s), panel = px(PANEL), right = g.left + panel;
    /* Above 96 DPI XP stretches the pictures smoothly. */
    gboolean smooth = s->dpi != 96;
    guint8 color[3];
    Bitmap *glow;

    /* Bands. */
    draw_fill(cr, tint(dimmed, TOP_COLOR, color), 0, 0, width, top_band);
    draw_blit(cr, bitmap(a, 125, KEY_NONE, FALSE, dimmed), 0, top_band - px(2), width, px(2), 1, TRUE);
    draw_fill(cr, tint(dimmed, BACKGROUND, color), 0, top_band, width, height - bottom - top_band);
    {
        /* GradientFill steps each channel in 12.20 fixed point (matches XP at 800, 1024 and 1280 wide). */
        int stride = cairo_format_stride_for_width(CAIRO_FORMAT_RGB24, width), steps[3];
        guint8 *row = g_malloc0(stride);
        cairo_surface_t *gradient;
        for (int c = 0; c < 3; c++)
            steps[c] = floor_div((BOTTOM_RIGHT[c] - BOTTOM_LEFT[c]) * (1 << 20), width);
        for (int x = 0; x < width; x++) {
            guint8 rgb[3];
            for (int c = 0; c < 3; c++)
                rgb[c] = (guint8)((((gint64)BOTTOM_LEFT[c] << 20) + (gint64)x * steps[c]) >> 20);
            tint(dimmed, rgb, rgb);
            row[4 * x] = rgb[2], row[4 * x + 1] = rgb[1], row[4 * x + 2] = rgb[0];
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
    draw_blit(cr, bitmap(a, 126, KEY_NONE, FALSE, dimmed), 0, height - bottom, width, px(2), 1, TRUE);
    glow = bitmap(a, 100, KEY_NONE, FALSE, dimmed);
    draw_blit(cr, glow, 0, top_band, px(glow->width), px(glow->height), 1, !smooth);

    /* Left panel. */
    if (s->mode == MODE_WELCOME || s->mode == MODE_LOGON) {
        char *words = assets_string(a, MODULE_LOGONUI, 7);
        TextStyle style = TEXT_PLAIN;
        style.bold = style.italic = TRUE;
        Block *text = text_layout(a, words, pt(assets_int(a, MODULE_LOGONUI, 44, 32)), style);
        int w, h, x, y;
        text_size(text, &w, &h);
        y = g.center - floor_div(h + px(3), 2);
        if (s->mode == MODE_WELCOME)
            /* The word alone, a little right of the middle (measured on XP's screen:
             * it starts about 44 pixels left of the middle at 96 DPI). */
            x = floor_div(width, 2) - px(44);
        else
            /* GDI's extent of the emboldened, slanted line reaches 7px past its last advance (measured). */
            x = right - px(22) - w - px(7);
        text_draw(cr, text, x + px(2), y + px(3), tint(dimmed, SHADOW, color));
        text_draw(cr, text, x, y, tint(dimmed, TEXT, color));
        text_free(text);
        g_free(words);
    } else {
        /* The logo keeps its size at every DPI. */
        Bitmap *logo = bitmap(a, 123, KEY_CORNER, FALSE, dimmed);
        char *message = s->mode == MODE_STATUS ? g_strdup(s->status) : assets_string(a, MODULE_LOGONUI, 22);
        /* The message wraps at the same width at every DPI: between 313 and 326 pixels on
         * XP at 120 and 144 DPI (at 96 DPI it fits on one line). */
        TextStyle style = TEXT_PLAIN;
        style.width = MESSAGE;
        style.align = 'r';
        Block *text = text_layout(a, message, pt(assets_int(a, MODULE_LOGONUI, 45, 12)), style);
        int h, top;
        text_size(text, NULL, &h);
        top = g.center - floor_div(logo->height + px(20) + h, 2);
        draw_blit(cr, logo, right - px(20) - logo->width, top, logo->width, logo->height, 1, TRUE);
        text_draw(cr, text, right - px(40) - MESSAGE - px(INSET), top + logo->height + px(20),
                  tint(dimmed, TEXT, color));
        text_free(text);
        g_free(message);
    }

    /* Right panel. */
    if (s->mode != MODE_STATUS && s->mode != MODE_WELCOME) {
        draw_blit(cr, bitmap(a, 124, KEY_NONE, FALSE, dimmed), g.divider, top_band, px(1), height - bottom - top_band, 1,
                  TRUE);
        Rect view = g.area.bar;
        cairo_save(cr);
        if (view.w) {
            cairo_rectangle(cr, g.divider, view.y, view.x - g.divider, view.h);
            cairo_clip(cr);
        }
        for (int k = 0; k < g.shown; k++) {
            int top = g.top + px(ITEM) * k;
            if (!view.w || (top + px(ITEM) > view.y && top < view.y + view.h))
                draw_user(s, cr, width, height, &g, g.first + k, top, dimmed);
        }
        cairo_restore(cr);
        if (view.w)
            draw_scroll(s, cr, &g.area, dimmed);
        if (s->mode == MODE_LIST && s->selected >= 0 && s->error && !s->dialog)
            draw_error(s, cr, width, height);
    }

    /* Bottom band. */
    if (s->mode == MODE_LIST) {
        Rect power = welcome_power_rect(s, width, height);
        if (s->power) {
            draw_blit(cr, bitmap(a, 107, KEY_CORNER, FALSE, dimmed), power.x, power.y, px(26), px(26), 1, !smooth);
            Block *words = power_layout(s, s->power_hover);
            text_draw(cr, words, power.x + px(28 + INSET), power.y, tint(dimmed, WHITE, color));
            text_free(words);
        }
        char *hint = assets_string(a, MODULE_LOGONUI, 25), **parts = g_strsplit(hint, "\\n", -1);
        char *joined = g_strjoinv("\n", parts);
        TextStyle style = TEXT_PLAIN;
        style.width = px(325 - 18);
        style.family = a->bottom_face;
        Block *text = text_layout(a, joined, pt(assets_int(a, MODULE_LOGONUI, 43, 9)), style);
        text_draw(cr, text, width - px(25 + 325 - 18) + INSET, power.y, tint(dimmed, WHITE, color));
        text_free(text);
        g_free(joined);
        g_strfreev(parts);
        g_free(hint);
    }

    if (s->dialog && with_dialog)
        draw_dialog(s, cr, width, height);
}

void welcome_draw(WelcomeScreen *s, cairo_t *cr, int width, int height)
{
    draw(s, cr, width, height, s->dialog, TRUE);
}

/* The screen behind the dialog, plain or faded: nothing changes there, so both
 * are kept until welcome_clear_layers. */
static cairo_surface_t *render_layer(WelcomeScreen *s, int width, int height, gboolean dimmed)
{
    if (s->layer_width != width || s->layer_height != height) {
        welcome_clear_layers(s);
        s->layer_width = width;
        s->layer_height = height;
    }
    if (!s->layers[dimmed]) {
        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        cairo_t *cr = cairo_create(surface);
        draw(s, cr, width, height, dimmed, FALSE);
        cairo_destroy(cr);
        cairo_surface_flush(surface);
        s->layers[dimmed] = surface;
    }
    return s->layers[dimmed];
}

cairo_surface_t *welcome_render(WelcomeScreen *s, int width, int height, double fade_in)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);

    if (s->dialog) {
        if (fade_in < 1) {
            cairo_set_source_surface(cr, render_layer(s, width, height, FALSE), 0, 0);
            cairo_paint(cr);
        }
        if (fade_in > 0) {
            cairo_set_source_surface(cr, render_layer(s, width, height, TRUE), 0, 0);
            cairo_paint_with_alpha(cr, fade_in);
        }
        draw_dialog(s, cr, width, height);
    } else {
        draw(s, cr, width, height, FALSE, TRUE);
    }
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}
