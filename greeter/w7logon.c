/* Draw Windows 7's logon screen (LogonUI) with cairo and Pango (w7logon.h).
 *
 * The pieces come from the user's Windows 7 files at run time (greeter/install.sh
 * --win7 copies them): the background (imageres.dll), the user tile's frame, the
 * password field, the buttons and their glyphs (authui.dll), the strings and
 * fonts of authui's MUI file, and the edition's name (basebrd.dll). The layout
 * follows authui's own layout file (UIFILE 12400: sizes, paddings, which bitmap
 * each state shows) and was measured on Windows 7 SP1 at 1024x768 and 1280x800. */
#include "w7logon.h"

#include <math.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>

#include "pixbuf.h"

/* imageres.dll's logon backgrounds: IMAGE 5031... and their sizes (5044... are another set) */
static const struct {
    int number, width, height;
} BACKGROUNDS[] = {{5031, 1280, 1024}, {5032, 1280, 960}, {5033, 1024, 768}, {5034, 1600, 1200}, {5035, 1440, 900},
                   {5036, 1920, 1200}, {5037, 1280, 768}, {5038, 1360, 768}, {5039, 1024, 1280}, {5040, 960, 1280},
                   {5041, 900, 1440}, {5042, 768, 1280}, {5043, 768, 1360}};
/* authui.dll (UIFILE 12400) */
enum { TILE_FRAME = 12223, TILE_SIZE = 190, PICTURE_INSET = 32, PICTURE_SIZE = 126 };
enum { EDIT_NORMAL = 11003, EDIT_HOT = 11002, EDIT_W = 225, EDIT_H = 25, EDIT_BORDER = 4 };
enum { SUBMIT_NORMAL = 12288, SUBMIT_HOT = 12286, SUBMIT_FOCUSED = 12286, SUBMIT_PRESSED = 12287, SUBMIT_SIZE = 30 };
/* normal, focused, hot, hotfocused, pressed */
static const guint32 OPTION[5] = {12263, 12259, 12260, 12261, 12262};
static const guint32 SHUTDOWN[5] = {12296, 12293, 12294, 12292, 12295};
static const guint32 MORE[5] = {12302, 12299, 12300, 12298, 12301};
enum { NORMAL, FOCUSED, HOT, HOTFOCUSED, PRESSED };
enum { ACCESSIBILITY_W = 38, ACCESSIBILITY_H = 28, ACCESSIBILITY_GLYPH = 12213 };
enum { SHUTDOWN_W = 38, SHUTDOWN_H = 28, SHUTDOWN_GLYPH = 12215, MORE_W = 20, MORE_H = 28, MORE_GLYPH = 12217 };
enum { OPTIONS_PADDING = 34 };
enum { ERROR_ICON = 98 };   /* imageres.dll */
/* Measured on Windows 7 SP1: the failed logon's message (icon, text) and its OK button */
enum { MESSAGE_Y = 107, MESSAGE_TEXT_X = 42, OK_Y = 179, OK_W = 93, OK_H = 31 };
/* The menu (aero.msstyles' Menu, measured): border, padding, item and separator heights, text inset */
enum { MENU_WIDTH = 174, MENU_PAD = 3, MENU_ITEM = 22, MENU_SEPARATOR = 9, MENU_TEXT_X = 35, MENU_GUTTER = 29 };
/* DirectUI's text shadow (shadowintensity 75): box blur radius, passes, offset, opacity (fitted) */
enum { SHADOW_RADIUS = 2, SHADOW_PASSES = 1, SHADOW_OFFSET = 1 };
#define SHADOW_STRENGTH 0.45
/* Measured on Windows 7 SP1 (the screen's centre to the elements' top left) */
enum { TILE_X = -96, TILE_Y = -124, EDIT_X = -113, EDIT_Y = 107 };
/* Several users: LogonUI first lists them (UserTileTemplate unzoomed: an 80x80
 * frame, the picture 48x48 inside a 16 padding, the name below), in name order,
 * one row centred, the frames 180 apart (measured with 2 and 4 users, short
 * and long names); the frames' top 31 below the centre. A chosen user's tile
 * is zoomed as with one user, 15 higher, with "Switch User" (GenericButton:
 * at least 93x28, the text with 17 beside it) where a failed logon's OK is. */
enum { LIST_NORMAL = 12222, LIST_HOT = 12218, LIST_SELECTED = 12219, LIST_SELECTEDHOT = 12220 };
enum { LIST_SIZE = 80, LIST_INSET = 16, LIST_PICTURE = 48, LIST_STEP = 180, LIST_Y = 31, LIST_ROW = 143 };
enum { SWITCH_SHIFT = -15 };
/* The locked computer (measured on Windows 7 SP1 at 1280x800, Win+L): the
 * chosen user's layout with Switch User, the tile and the name 18 higher,
 * "Locked" between the name and the password field (its glyphs 33 below the
 * name's), and no shutdown buttons. */
enum { SECURITY_X = -95, SECURITY_Y = -48, SECURITY_W = 190, SECURITY_H = 31, SECURITY_STEP = 37, SECURITY_COUNT = 5 };
enum { LOCKED_Y = 36, LOCKED_SHIFT = -18, LIST_NAME_Y = 0 };

/* The security options (SecurityCommandLink; measured on Windows 7 SP1 at
 * 1904x944): normal, focused, hot, hot and focused, pressed. */
static const guint32 LINK_ARROW[5] = {12227, 12224, 12225, 12225, 12226};
static const guint32 LINK_FRAME[5] = {0, 12228, 12229, 12229, 12230};
static const guint32 LINK_TEXT[SECURITY_COUNT] = {W7_IDS_LOCK, W7_IDS_SWITCH_USER, W7_IDS_LOGOFF, W7_IDS_CHANGE,
                                                  W7_IDS_TASK_MANAGER};

/* Windows Vista's logon screen (UIFILE 11000 of its authui.dll) is laid out as
 * Windows 7's, with the same sizes; its pictures, and some of its strings, have
 * numbers of their own. */
static const struct {
    guint32 win7, vista;
} VISTA[] = {
    {TILE_FRAME, 11142}, {EDIT_NORMAL, 11114}, {EDIT_HOT, 11113},
    {SUBMIT_NORMAL, 11153}, {SUBMIT_HOT, 11151}, {SUBMIT_PRESSED, 11152},
    {12263, 11123}, {12259, 11119}, {12260, 11120}, {12261, 11121}, {12262, 11122}, /* OPTION */
    {12296, 11129}, {12293, 11126}, {12294, 11127}, {12292, 11124}, {12295, 11128}, /* SHUTDOWN */
    {12302, 11136}, {12299, 11133}, {12300, 11134}, {12298, 11131}, {12301, 11135}, /* MORE */
    {ACCESSIBILITY_GLYPH, 11118}, {SHUTDOWN_GLYPH, 11125}, {MORE_GLYPH, 11132},
    {LIST_NORMAL, 11141}, {LIST_HOT, 11137}, {LIST_SELECTED, 11138}, {LIST_SELECTEDHOT, 11139},
    {W7_IDS_OK, 11415}, {W7_IDS_SWITCH_USER, 11413},
    {W7_IDS_LOCK, 11402}, {W7_IDS_LOGOFF, 11403}, {W7_IDS_CHANGE, 11404}, {W7_IDS_TASK_MANAGER, 11405},
    {W7_IDS_CANCEL, 11414},
    {12224, 11143}, {12225, 11144}, {12226, 11145}, {12227, 11146}, /* LINK_ARROW */
    {12228, 11147}, {12229, 11148}, {12230, 11149},                 /* LINK_FRAME */
    {W7_FONT_BUTTON, 11801}, {W7_FONT_MESSAGE, 11802}, {W7_FONT_LARGE, 11803},
};

struct W7Assets {
    gboolean vista;
    char *root;
    gboolean extracted;
    Resources *authui, *strings, *imageres, *basebrd;
    char *default_picture;
    GHashTable *bitmaps;    /* (number << 2 | which) -> Bitmap */
    GHashTable *pictures;   /* "size path" -> cairo surface (NULL: none) */
    cairo_surface_t *background;
    int background_width, background_height;
};

/* ---- the files ------------------------------------------------------------------------------- */

static char *in_root(const char *root, gboolean extracted, const char *installed, const char *folder)
{
    char *base = g_path_get_basename(installed);
    char *path = extracted ? g_build_filename(root, folder, base, NULL) : g_build_filename(root, installed, NULL);
    g_free(base);
    return path;
}

/* The first FOLDER/NAME below DIRECTORY in name order (sorted glob), or NULL. */
static char *first_below(const char *directory, const char *name)
{
    GDir *dir = g_dir_open(directory, 0, NULL);
    GPtrArray *found = g_ptr_array_new_with_free_func(g_free);
    const char *entry;
    char *path = NULL;
    while (dir && (entry = g_dir_read_name(dir))) {
        char *candidate = g_build_filename(directory, entry, name, NULL);
        if (g_file_test(candidate, G_FILE_TEST_EXISTS))
            g_ptr_array_add(found, candidate);
        else
            g_free(candidate);
    }
    if (dir)
        g_dir_close(dir);
    if (found->len) {
        char *best = NULL;
        for (guint i = 0; i < found->len; i++)
            if (!best || strcmp(found->pdata[i], best) < 0)
                best = found->pdata[i];
        path = g_strdup(best);
    }
    g_ptr_array_free(found, TRUE);
    return path;
}

W7Assets *w7_assets_open(const char *root, const char *cache, char **problem)
{
    char *probe = g_build_filename(root, "system32/authui.dll", NULL);
    gboolean extracted = g_file_test(probe, G_FILE_TEST_IS_REGULAR);
    g_free(probe);
    static const struct {
        const char *installed, *folder;
    } required[] = {{"authui.dll", "system32"}, {"imageres.dll", "system32"}, {"basebrd.dll", "branding"},
                    {"user.bmp", "pictures"}};
    GString *missing = g_string_new(NULL);
    char *paths[G_N_ELEMENTS(required)];

    *problem = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(required); i++) {
        paths[i] = in_root(root, extracted, required[i].installed, required[i].folder);
        if (!g_file_test(paths[i], G_FILE_TEST_IS_REGULAR))
            g_string_append_printf(missing, "%s%s", missing->len ? ", " : "", required[i].installed);
    }
    if (missing->len) {
        *problem = g_strdup_printf("missing %s", missing->str);
        g_string_free(missing, TRUE);
        for (gsize i = 0; i < G_N_ELEMENTS(required); i++)
            g_free(paths[i]);
        return NULL;
    }
    g_string_free(missing, TRUE);

    W7Assets *a = g_new0(W7Assets, 1);
    a->root = g_strdup(root);
    a->extracted = extracted;
    a->authui = res_open(paths[0]);
    a->imageres = res_open(paths[1]);
    a->basebrd = res_open(paths[2]);
    a->default_picture = paths[3];
    char *system = extracted ? g_build_filename(root, "system32", NULL) : g_strdup(root);
    char *mui = first_below(system, "authui.dll.mui");
    a->strings = mui ? res_open(mui) : NULL;
    if (!a->strings)
        a->strings = a->authui;
    g_free(mui);
    g_free(system);
    for (gsize i = 0; i < 3; i++)
        g_free(paths[i]);
    if (!a->authui || !a->imageres || !a->basebrd) {
        *problem = g_strdup("authui.dll, imageres.dll or basebrd.dll is no PE file");
        return NULL;
    }
    gsize size;
    a->vista = !res_find(a->authui, RT_BITMAP, TILE_FRAME, &size);
    a->bitmaps = g_hash_table_new(g_direct_hash, g_direct_equal);
    a->pictures = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char *fonts = g_build_filename(root, "fonts", NULL), *file = welcome_fontconfig(fonts, cache, FALSE);
    g_setenv("FONTCONFIG_FILE", file, TRUE);
    g_free(file);
    g_free(fonts);
    return a;
}

/* What the files call Windows 7's authui.dll NUMBER. */
static guint32 own_number(const W7Assets *a, guint32 number)
{
    for (gsize i = 0; a->vista && i < G_N_ELEMENTS(VISTA); i++)
        if (VISTA[i].win7 == number)
            return VISTA[i].vista;
    return number;
}

char *w7_string(const W7Assets *a, guint32 number)
{
    return res_string(a->strings, own_number(a, number));
}

char *w7_file(const W7Assets *a, const char *name)
{
    /* Installed, the MUI files are in a folder of their language; extracted, below system32. */
    char *system = a->extracted ? g_build_filename(a->root, "system32", NULL) : g_strdup(a->root);
    char *path = g_build_filename(system, name, NULL);
    if (!g_file_test(path, G_FILE_TEST_EXISTS)) {
        g_free(path);
        path = first_below(system, name);
    }
    g_free(system);
    return path;
}

static Bitmap *cached_bitmap(W7Assets *a, const Resources *resources, guint32 number, int which)
{
    gpointer key = GUINT_TO_POINTER(number << 2 | which);
    Bitmap *b = g_hash_table_lookup(a->bitmaps, key);
    gsize size;
    const guint8 *data;
    if (!b && (data = res_find(resources, RT_BITMAP, number, &size))) {
        b = bitmap_decode(data, size, KEY_NONE, TRUE, FALSE);
        if (b)
            g_hash_table_insert(a->bitmaps, key, b);
    }
    return b;
}

Bitmap *w7_bitmap(W7Assets *a, guint32 number, gboolean basebrd)
{
    return cached_bitmap(a, basebrd ? a->basebrd : a->authui, basebrd ? number : own_number(a, number), basebrd ? 1 : 0);
}

Bitmap *w7_imageres_bitmap(W7Assets *a, guint32 number)
{
    return cached_bitmap(a, a->imageres, number, 2);
}

cairo_surface_t *w7_background(W7Assets *a, int width, int height)
{
    if (a->background && a->background_width == width && a->background_height == height)
        return a->background;
    /* The background closest in shape to the screen, scaled to it (as LogonUI does). */
    gsize best = 0;
    for (gsize i = 1; i < G_N_ELEMENTS(BACKGROUNDS); i++) {
        double shape = fabs((double)BACKGROUNDS[i].width / BACKGROUNDS[i].height - (double)width / height);
        double best_shape =
            fabs((double)BACKGROUNDS[best].width / BACKGROUNDS[best].height - (double)width / height);
        if (shape < best_shape ||
            (shape == best_shape && abs(BACKGROUNDS[i].width - width) < abs(BACKGROUNDS[best].width - width)))
            best = i;
    }
    gsize size;
    const guint8 *data = res_find_in(a->imageres, RES_TEXT("IMAGE"), RES_NUMBER(BACKGROUNDS[best].number), 0, &size);
    GdkPixbuf *pixbuf = data ? pixbuf_load(data, size) : NULL;
    if (a->background)
        cairo_surface_destroy(a->background);
    a->background = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    a->background_width = width, a->background_height = height;
    if (pixbuf) {
        if (gdk_pixbuf_get_width(pixbuf) != width || gdk_pixbuf_get_height(pixbuf) != height) {
            GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pixbuf, width, height, GDK_INTERP_BILINEAR);
            g_object_unref(pixbuf);
            pixbuf = scaled;
        }
        cairo_surface_t *picture = pixbuf_surface(pixbuf);
        cairo_t *cr = cairo_create(a->background);
        cairo_set_source_surface(cr, picture, 0, 0);
        cairo_paint(cr);
        cairo_destroy(cr);
        cairo_surface_destroy(picture);
        g_object_unref(pixbuf);
    }
    return a->background;
}

/* The user's picture (an image LightDM knows of) or Windows 7's default
 * user.bmp, scaled to SIZE; NULL without either. */
static cairo_surface_t *picture(W7Assets *a, const char *path, int size)
{
    char *key = g_strdup_printf("%d %s", size, path ? path : "");
    gpointer found;
    if (g_hash_table_lookup_extended(a->pictures, key, NULL, &found)) {
        g_free(key);
        return found;
    }
    const char *candidates[2] = {path, a->default_picture};
    cairo_surface_t *surface = NULL;
    for (int i = 0; i < 2 && !surface; i++) {
        GdkPixbuf *pixbuf = candidates[i] && g_file_test(candidates[i], G_FILE_TEST_IS_REGULAR)
                                ? gdk_pixbuf_new_from_file(candidates[i], NULL) : NULL;
        if (pixbuf) {
            GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pixbuf, size, size, GDK_INTERP_HYPER);
            surface = pixbuf_surface(scaled);
            g_object_unref(scaled);
            g_object_unref(pixbuf);
        }
    }
    g_hash_table_insert(a->pictures, key, surface);
    return surface;
}

/* ---- the screen's state ---------------------------------------------------------------------- */

void w7_set(char target[16], const char *name)
{
    g_strlcpy(target, name ? name : "", 16);
}

static gboolean is(const char *a, const char *b)
{
    return !strcmp(a, b);
}

W7Screen *w7_screen_new(W7Assets *assets, const char *user, const char *picture_path, const W7User *users, int count)
{
    W7Screen *s = g_new0(W7Screen, 1);
    s->assets = assets;
    if (count > 0) {
        s->users = g_new0(W7User, count);
        for (int i = 0; i < count; i++)
            s->users[i] = (W7User){g_strdup(users[i].name), g_strdup(users[i].picture)};
        s->count = count;
    } else {
        s->users = g_new0(W7User, 1);
        s->users[0] = (W7User){g_strdup(user ? user : ""), g_strdup(picture_path)};
        s->count = 1;
    }
    s->user = g_strdup(user ? user : "");
    s->picture = g_strdup(picture_path);
    s->listing = !*s->user && s->count > 1;
    if (!s->listing && !*s->user) {
        g_free(s->user);
        g_free(s->picture);
        s->user = g_strdup(s->users[0].name);
        s->picture = g_strdup(s->users[0].picture);
    }
    s->password = g_string_new(NULL);
    w7_set(s->focus, s->listing ? "tiles" : "password");
    s->caret = TRUE;
    s->menu_hover = -1;
    s->subpixel = TRUE;
    return s;
}

void w7_set_message(W7Screen *s, const char *text)
{
    g_free(s->message);
    s->message = g_strdup(text);
}

void w7_set_menu(W7Screen *s, const W7Item *items, int count)
{
    for (int i = 0; i < s->menu_count; i++)
        g_free(s->menu[i].text);
    g_free(s->menu);
    s->menu = NULL;
    s->menu_count = 0;
    if (items && count) {
        s->menu = g_new0(W7Item, count);
        for (int i = 0; i < count; i++)
            s->menu[i] = (W7Item){items[i].action, g_strdup(items[i].text ? items[i].text : "")};
        s->menu_count = count;
    }
    s->menu_hover = -1;
}

void w7_choose(W7Screen *s, int index)
{
    g_free(s->user);
    g_free(s->picture);
    s->user = g_strdup(s->users[index].name);
    s->picture = g_strdup(s->users[index].picture);
    s->selected = index, s->listing = FALSE;
    g_string_truncate(s->password, 0);
    w7_set(s->focus, "password");
    w7_set_message(s, NULL);
}

void w7_back_to_list(W7Screen *s)
{
    s->selected = 0;
    for (int i = 0; i < s->count; i++)
        if (!strcmp(s->users[i].name, s->user)) {
            s->selected = i;
            break;
        }
    s->listing = TRUE;
    g_string_truncate(s->password, 0);
    w7_set(s->focus, "tiles");
    w7_set_message(s, NULL);
}

/* ---- text ------------------------------------------------------------------------------------ */

/* authui's font strings: "size;weight;effects;face" (points at 96 DPI). */
static void font_of(W7Screen *s, guint32 number, char **face, double *pixels, gboolean *bold, gboolean *shadow)
{
    char *text = w7_string(s->assets, number);
    char **parts = g_strsplit(*text ? text : "9;normal;shadow;Segoe UI", ";", -1);
    if (g_strv_length(parts) != 4) {
        g_strfreev(parts);
        parts = g_strsplit("9;normal;shadow;Segoe UI", ";", -1);
    }
    *pixels = atoi(parts[0]) * 96 / 72.0;
    *bold = !strcmp(parts[1], "bold");
    *shadow = strstr(parts[2], "shadow") != NULL;
    *face = g_strdup(parts[3]);
    g_strfreev(parts);
    g_free(text);
}

static PangoLayout *layout_of(W7Screen *s, cairo_t *cr, const char *text, guint32 font, gboolean subpixel)
{
    char *face;
    double pixels;
    gboolean bold, shadow;
    font_of(s, font, &face, &pixels, &bold, &shadow);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    cairo_font_options_t *options = cairo_font_options_create();
    /* ClearType, as LogonUI draws (on the opaque screen surface) */
    cairo_font_options_set_antialias(options, subpixel ? CAIRO_ANTIALIAS_SUBPIXEL : CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_RGB);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    PangoFontDescription *description = pango_font_description_from_string(face);
    pango_font_description_set_absolute_size(description, pixels * PANGO_SCALE);
    if (bold)
        pango_font_description_set_weight(description, PANGO_WEIGHT_BOLD);
    pango_layout_set_font_description(layout, description);
    pango_font_description_free(description);
    pango_layout_set_text(layout, text, -1);
    g_free(face);
    return layout;
}

void w7_text_size(W7Screen *s, const char *text, guint32 font, int *width, int *height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t *cr = cairo_create(surface);
    PangoLayout *layout = layout_of(s, cr, text, font, s->subpixel);
    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    if (width)
        *width = logical.width;
    if (height)
        *height = logical.height;
    g_object_unref(layout);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

/* A box blur, applied PASSES times, of an A8 surface's alpha (in place). */
static void blur_alpha(cairo_surface_t *surface, int radius, int passes)
{
    int width = cairo_image_surface_get_width(surface), height = cairo_image_surface_get_height(surface);
    int stride = cairo_image_surface_get_stride(surface), size = 2 * radius + 1;
    guint8 *data = cairo_image_surface_get_data(surface);
    double *values = g_new(double, (gsize)width * height), *line = g_new(double, MAX(width, height) + 1);

    cairo_surface_flush(surface);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            values[y * width + x] = data[y * stride + x];
    for (int pass = 0; pass < passes; pass++) {
        for (int y = 0; y < height; y++) {
            double *row = values + (gsize)y * width, total = 0;
            for (int x = 0; x < radius && x < width; x++)
                total += row[x];
            for (int x = 0; x < width; x++) {
                if (x + radius < width)
                    total += row[x + radius];
                line[x] = total / size;
                if (x - radius >= 0)
                    total -= row[x - radius];
            }
            memcpy(row, line, sizeof(double) * width);
        }
        for (int x = 0; x < width; x++) {
            double total = 0;
            for (int y = 0; y < height; y++)
                line[y] = values[(gsize)y * width + x];
            for (int y = 0; y < radius && y < height; y++)
                total += line[y];
            for (int y = 0; y < height; y++) {
                if (y + radius < height)
                    total += line[y + radius];
                values[(gsize)y * width + x] = total / size;
                if (y - radius >= 0)
                    total -= line[y - radius];
            }
        }
    }
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            data[y * stride + x] = (guint8)MIN(255, (int)(values[(gsize)y * width + x] + 0.5));
    cairo_surface_mark_dirty(surface);
    g_free(values);
    g_free(line);
}

int w7_text(W7Screen *s, cairo_t *cr, const char *text, guint32 font, int x, int y, const double color[3],
            int center_width, int shadow)
{
    static const double white[3] = {1, 1, 1};
    PangoLayout *layout = layout_of(s, cr, text, font, s->subpixel);
    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    if (center_width >= 0)
        x += floor_div(center_width - logical.width, 2);
    if (shadow < 0) {
        char *face;
        double pixels;
        gboolean bold, has_shadow;
        font_of(s, font, &face, &pixels, &bold, &has_shadow);
        g_free(face);
        shadow = has_shadow;
    }
    if (shadow) {
        /* DirectUI's "shadow": a soft dark glow behind white text. */
        int pad = SHADOW_PASSES * SHADOW_RADIUS + 2;
        cairo_surface_t *mask = cairo_image_surface_create(CAIRO_FORMAT_A8, logical.width + 2 * pad,
                                                           logical.height + 2 * pad);
        cairo_t *mc = cairo_create(mask);
        PangoLayout *gray = layout_of(s, mc, text, font, FALSE);
        cairo_move_to(mc, pad + SHADOW_OFFSET, pad + SHADOW_OFFSET);
        pango_cairo_show_layout(mc, gray);
        g_object_unref(gray);
        cairo_destroy(mc);
        cairo_surface_flush(mask);
        blur_alpha(mask, SHADOW_RADIUS, SHADOW_PASSES);
        cairo_save(cr);
        cairo_set_source_rgba(cr, 0, 0, 0, SHADOW_STRENGTH);
        cairo_mask_surface(cr, mask, x - pad, y - pad);
        cairo_restore(cr);
        cairo_surface_destroy(mask);
    }
    color = color ? color : white;
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return logical.width;
}

/* ---- the layout ------------------------------------------------------------------------------ */

typedef struct {
    char name[16];
    Rect rect;
} Place;

/* A button's string without its access key's '&' (LogonUI hides the underline until Alt). */
static char *button_label(W7Screen *s, guint32 number)
{
    char *text = w7_string(s->assets, number);
    GString *out = g_string_new(NULL);
    for (const char *p = text; *p; p++)
        if (*p != '&')
            g_string_append_c(out, *p);
    g_free(text);
    return g_string_free(out, FALSE);
}

/* The listed users' frames, in rows as wide as the screen allows. */
static void list_rects(W7Screen *s, int width, int height, Rect *rects)
{
    int count = s->count;
    int per_row = MAX(1, MIN(count, floor_div(width + LIST_STEP - LIST_SIZE, LIST_STEP)));
    int rows = floor_div(count + per_row - 1, per_row);
    int top = floor_div(height, 2) + LIST_Y - floor_div((rows - 1) * LIST_ROW, 2);
    for (int index = 0; index < count; index++) {
        int row = index / per_row, column = index % per_row;
        int in_row = MIN(per_row, count - row * per_row);
        int left = floor_div(width, 2) - floor_div(in_row * LIST_SIZE + (in_row - 1) * (LIST_STEP - LIST_SIZE), 2);
        rects[index] = (Rect){left + column * LIST_STEP, top + row * LIST_ROW, LIST_SIZE, LIST_SIZE};
    }
}

static Rect switch_rect(W7Screen *s, int width, int height)
{
    /* The text's width, 10 padding and 4 border each side, and 3 more each side
     * (measured: 196 wide around 162 of text in Japanese) */
    char *label = button_label(s, W7_IDS_SWITCH_USER);
    int text_width;
    w7_text_size(s, label, W7_FONT_BUTTON, &text_width, NULL);
    g_free(label);
    int w = MAX(93, text_width + 34);
    return (Rect){floor_div(width - w, 2), floor_div(height, 2) + OK_Y, w, OK_H};
}

static Rect ok_rect(int width, int height)
{
    return (Rect){floor_div(width - OK_W, 2), floor_div(height, 2) + OK_Y, OK_W, OK_H};
}

/* The screen's targets in order (the first that holds a point is hit); their number. */
static int places(W7Screen *s, int width, int height, Place **out)
{
    GArray *list = g_array_new(FALSE, TRUE, sizeof(Place));
    int cx = floor_div(width, 2), cy = floor_div(height, 2);
    int oy = height - W7_OPTIONS_HEIGHT + OPTIONS_PADDING;
    Rect accessibility = {OPTIONS_PADDING, oy, ACCESSIBILITY_W, ACCESSIBILITY_H};
    Rect more = {width - OPTIONS_PADDING - MORE_W, oy, MORE_W, MORE_H};
    Rect shutdown = {more.x - SHUTDOWN_W, oy, SHUTDOWN_W, SHUTDOWN_H};
    Place p;
#define ADD(n, r) (w7_set(p.name, (n)), p.rect = (r), g_array_append_val(list, p))
    if (s->security) {
        for (int i = s->security_first; i < SECURITY_COUNT; i++) {
            char name[16];
            g_snprintf(name, sizeof(name), "option:%d", i);
            ADD(name, ((Rect){cx + SECURITY_X, cy + SECURITY_Y + (i - s->security_first) * SECURITY_STEP, SECURITY_W, SECURITY_H}));
        }
        ADD("cancel", ((Rect){cx - OK_W / 2, cy + OK_Y + 1, OK_W, 28}));
        ADD("accessibility", accessibility);
        ADD("shutdown", shutdown);
        ADD("more", more);
    } else if (s->listing) {
        Rect *frames = g_new(Rect, s->count);
        list_rects(s, width, height, frames);
        for (int i = 0; i < s->count; i++) {
            /* A user's tile takes its frame and the name below (UserTile: 123 high) */
            char name[16];
            g_snprintf(name, sizeof(name), "tile:%d", i);
            ADD(name, ((Rect){frames[i].x - floor_div(LIST_STEP - LIST_SIZE, 2), frames[i].y, LIST_STEP, 123 - 20}));
        }
        g_free(frames);
        ADD("accessibility", accessibility);
        ADD("shutdown", shutdown);
        ADD("more", more);
    } else {
        gboolean has_switch = s->count > 1 || s->locked;
        cy += has_switch ? SWITCH_SHIFT : 0;
        ADD("tile", ((Rect){cx + TILE_X, cy + TILE_Y + (s->locked ? LOCKED_SHIFT : 0), TILE_SIZE, TILE_SIZE}));
        ADD("password", ((Rect){cx + EDIT_X, cy + EDIT_Y + 3, EDIT_W, EDIT_H}));
        ADD("submit", ((Rect){cx + EDIT_X + EDIT_W + 4, cy + EDIT_Y, SUBMIT_SIZE, SUBMIT_SIZE}));
        if (has_switch)
            ADD("switch", switch_rect(s, width, height));
        ADD("accessibility", accessibility);
        if (!s->locked) {
            ADD("shutdown", shutdown);
            ADD("more", more);
        }
    }
#undef ADD
    int count = (int)list->len;
    *out = (Place *)g_array_free(list, FALSE);
    return count;
}

gboolean w7_rect(W7Screen *s, int width, int height, const char *name, Rect *rect)
{
    if (is(name, "ok")) {
        *rect = ok_rect(width, height);
        return TRUE;
    }
    Place *list;
    int count = places(s, width, height, &list);
    gboolean found = FALSE;
    for (int i = 0; i < count && !found; i++)
        if (is(list[i].name, name))
            *rect = list[i].rect, found = TRUE;
    g_free(list);
    return found;
}

void w7_hit(W7Screen *s, int width, int height, int px, int py, char target[16])
{
    Place *list;
    int count = places(s, width, height, &list);
    w7_set(target, "");
    if (s->message) {
        /* Only OK and the options. */
        Rect ok = ok_rect(width, height);
        if (ok.x <= px && px < ok.x + ok.w && ok.y <= py && py < ok.y + ok.h) {
            w7_set(target, "ok");
            g_free(list);
            return;
        }
    }
    for (int i = 0; i < count; i++) {
        Rect r = list[i].rect;
        const char *name = list[i].name;
        if (is(name, "tile"))
            continue;
        if (s->message && !is(name, "accessibility") && !is(name, "shutdown") && !is(name, "more"))
            continue;
        if (r.x <= px && px < r.x + r.w && r.y <= py && py < r.y + r.h) {
            w7_set(target, name);
            break;
        }
    }
    g_free(list);
}

/* ---- drawing --------------------------------------------------------------------------------- */

/* resbmp(..., 7, ...): the bitmap stretched with its borders (left, top, right, bottom) kept. */
static void nine_grid(cairo_t *cr, const Bitmap *b, int x, int y, int width, int height, int left, int top,
                      int right, int bottom)
{
    if (!b)
        return;
    int sw = b->width, sh = b->height;
    int columns[3][4] = {{0, left, x, left}, {left, sw - left - right, x + left, width - left - right},
                         {sw - right, right, x + width - right, right}};
    int rows[3][4] = {{0, top, y, top}, {top, sh - top - bottom, y + top, height - top - bottom},
                      {sh - bottom, bottom, y + height - bottom, bottom}};
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++) {
            int sx = columns[c][0], swidth = columns[c][1], dx = columns[c][2], dwidth = columns[c][3];
            int sy = rows[r][0], sheight = rows[r][1], dy = rows[r][2], dheight = rows[r][3];
            if (swidth <= 0 || sheight <= 0 || dwidth <= 0 || dheight <= 0)
                continue;
            cairo_save(cr);
            cairo_rectangle(cr, dx, dy, dwidth, dheight);
            cairo_clip(cr);
            cairo_translate(cr, dx, dy);
            cairo_scale(cr, (double)dwidth / swidth, (double)dheight / sheight);
            cairo_set_source_surface(cr, b->surface, -sx, -sy);
            cairo_pattern_set_filter(cairo_get_source(cr), dwidth == swidth && dheight == sheight
                                                               ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_BILINEAR);
            cairo_paint(cr);
            cairo_restore(cr);
        }
}

static void paint(cairo_t *cr, cairo_surface_t *surface, int x, int y)
{
    if (surface) {
        cairo_set_source_surface(cr, surface, x, y);
        cairo_paint(cr);
    }
}

static int state_of(W7Screen *s, const char *name)
{
    if (is(s->pressed, name))
        return PRESSED;
    gboolean hot = is(s->hover, name), focused = is(s->focus, name);
    return hot && focused ? HOTFOCUSED : hot ? HOT : focused ? FOCUSED : NORMAL;
}

static void button(W7Screen *s, cairo_t *cr, Rect r, const guint32 backgrounds[5], int mx, int my, guint32 glyph,
                   const char *name)
{
    nine_grid(cr, w7_bitmap(s->assets, backgrounds[state_of(s, name)], FALSE), r.x, r.y, r.w, r.h, mx, my, mx, my);
    Bitmap *image = w7_bitmap(s->assets, glyph, FALSE);
    if (image)
        paint(cr, image->surface, r.x + floor_div(r.w - image->width, 2), r.y + floor_div(r.h - image->height, 2));
}

static void generic_button(W7Screen *s, cairo_t *cr, Rect r, const char *label, const char *name)
{
    nine_grid(cr, w7_bitmap(s->assets, OPTION[state_of(s, name)], FALSE), r.x, r.y, r.w, r.h, 4, 3, 4, 3);
    w7_text(s, cr, label, W7_FONT_BUTTON, r.x, r.y + 3, NULL, r.w, -1);
}

static gboolean find(Place *list, int count, const char *name, Rect *rect)
{
    for (int i = 0; i < count; i++)
        if (is(list[i].name, name)) {
            *rect = list[i].rect;
            return TRUE;
        }
    return FALSE;
}

static void draw_list(W7Screen *s, cairo_t *cr, int width, int height)
{
    /* The users to choose from: pictures in small frames, names below. */
    Rect *frames = g_new(Rect, s->count);
    list_rects(s, width, height, frames);
    for (int i = 0; i < s->count; i++) {
        Rect r = frames[i];
        paint(cr, picture(s->assets, s->users[i].picture, LIST_PICTURE), r.x + LIST_INSET, r.y + LIST_INSET);
        gboolean selected = i == s->selected && is(s->focus, "tiles");
        char name[16];
        g_snprintf(name, sizeof(name), "tile:%d", i);
        gboolean hot = is(s->hover, name);
        Bitmap *frame = w7_bitmap(s->assets, selected && hot ? LIST_SELECTEDHOT : selected ? LIST_SELECTED
                                                          : hot ? LIST_HOT : LIST_NORMAL, FALSE);
        if (frame)
            paint(cr, frame->surface, r.x, r.y);
        w7_text(s, cr, s->users[i].name, W7_FONT_SMALL, r.x + floor_div(r.w, 2) - 500, r.y + r.w + LIST_NAME_Y,
                NULL, 1000, -1);
    }
    g_free(frames);
}

static Rect menu_rect(W7Screen *s, Rect more)
{
    int h = 2 * MENU_PAD;
    for (int i = 0; i < s->menu_count; i++)
        h += s->menu[i].action ? MENU_ITEM : MENU_SEPARATOR;
    return (Rect){more.x + more.w - MENU_WIDTH, more.y - h, MENU_WIDTH, h};
}

static void fill(cairo_t *cr, int r, int g, int b, int x, int y, int w, int h)
{
    cairo_set_source_rgb(cr, r / 255.0, g / 255.0, b / 255.0);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

/* The Aero (Basic) popup menu, as aero.msstyles draws it. */
static void draw_menu(W7Screen *s, cairo_t *cr, Rect more)
{
    static const double black[3] = {0, 0, 0};
    Rect m = menu_rect(s, more);
    int x = m.x, y = m.y, w = m.w, h = m.h;
    fill(cr, 151, 151, 151, x, y, w, h);
    fill(cr, 245, 245, 245, x + 1, y + 1, w - 2, h - 2);
    fill(cr, 240, 240, 240, x + 3, y + 3, w - 6, h - 6);
    fill(cr, 226, 227, 227, x + MENU_GUTTER, y + 3, 1, h - 6);
    fill(cr, 255, 255, 255, x + MENU_GUTTER + 1, y + 3, 1, h - 6);
    int top = y + MENU_PAD;
    for (int i = 0; i < s->menu_count; i++) {
        int size = s->menu[i].action ? MENU_ITEM : MENU_SEPARATOR;
        if (!s->menu[i].action) {
            fill(cr, 224, 224, 224, x + MENU_GUTTER + 1, top + 4, w - MENU_GUTTER - 4, 1);
            fill(cr, 255, 255, 255, x + MENU_GUTTER + 1, top + 5, w - MENU_GUTTER - 4, 1);
            top += size;
            continue;
        }
        if (s->menu_hover == i) {
            cairo_set_source_rgba(cr, 0.2, 0.56, 0.93, 0.18);
            cairo_rectangle(cr, x + 3, top, w - 6, size);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 0.5, 0.7, 0.95, 1);
            cairo_rectangle(cr, x + 3.5, top + 0.5, w - 7, size - 1);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
        }
        w7_text(s, cr, s->menu[i].text, W7_FONT_SMALL, x + MENU_TEXT_X, top + 2, black, -1, 0);
        top += size;
    }
}

int w7_menu_hit(W7Screen *s, int width, int height, int px, int py)
{
    Rect more;
    if (!s->menu || !w7_rect(s, width, height, "more", &more))
        return -1;
    Rect m = menu_rect(s, more);
    if (!(m.x <= px && px < m.x + m.w))
        return -1;
    int top = m.y + MENU_PAD;
    for (int i = 0; i < s->menu_count; i++) {
        int size = s->menu[i].action ? MENU_ITEM : MENU_SEPARATOR;
        if (s->menu[i].action && top <= py && py < top + size)
            return i;
        top += size;
    }
    return -1;
}

static void draw_options(W7Screen *s, cairo_t *cr, int width, int height, Place *list, int count)
{
    Rect r;
    /* The options along the bottom */
    if (find(list, count, "accessibility", &r))
        button(s, cr, r, OPTION, 4, 2, ACCESSIBILITY_GLYPH, "accessibility");
    Bitmap *brand = w7_bitmap(s->assets, W7_BRANDING, TRUE);
    if (brand)
        paint(cr, brand->surface, floor_div(width - brand->width, 2),
              height - W7_OPTIONS_HEIGHT + floor_div(W7_OPTIONS_HEIGHT - brand->height, 2));
    if (find(list, count, "shutdown", &r)) {
        /* shutdown's margins (4, 1, 4, 1), more's (4, 3, 4, 3) */
        nine_grid(cr, w7_bitmap(s->assets, SHUTDOWN[state_of(s, "shutdown")], FALSE), r.x, r.y, r.w, r.h, 4, 1, 4, 1);
        Bitmap *glyph = w7_bitmap(s->assets, SHUTDOWN_GLYPH, FALSE);
        if (glyph)
            paint(cr, glyph->surface, r.x + floor_div(r.w - glyph->width, 2), r.y + floor_div(r.h - glyph->height, 2));
        Rect more;
        find(list, count, "more", &more);
        button(s, cr, more, MORE, 4, 3, MORE_GLYPH, "more");
        if (s->menu)
            draw_menu(s, cr, more);
    }
}

/* A failed logon: the error icon and LogonUI's message in place of the tile, and OK. */
static void draw_message(W7Screen *s, cairo_t *cr, int width, int height)
{
    PangoLayout *layout = layout_of(s, cr, s->message, W7_FONT_SMALL, s->subpixel);
    PangoRectangle logical;
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    g_object_unref(layout);
    int x = floor_div(width - (MESSAGE_TEXT_X + logical.width), 2) - 3, y = floor_div(height, 2) + MESSAGE_Y;
    GdkPixbuf *icon = pixbuf_icon(s->assets->imageres, ERROR_ICON, 32);
    if (icon) {
        cairo_surface_t *surface = pixbuf_surface(icon);
        paint(cr, surface, x, y);
        cairo_surface_destroy(surface);
        g_object_unref(icon);
    }
    w7_text(s, cr, s->message, W7_FONT_SMALL, x + MESSAGE_TEXT_X, y + 10, NULL, -1, -1);
    Rect b = ok_rect(width, height);
    int state = is(s->pressed, "ok") ? PRESSED : is(s->hover, "ok") ? HOTFOCUSED : FOCUSED;
    nine_grid(cr, w7_bitmap(s->assets, OPTION[state], FALSE), b.x, b.y, b.w, b.h, 4, 3, 4, 3);
    char *ok = w7_string(s->assets, W7_IDS_OK);
    w7_text(s, cr, *ok ? ok : "OK", W7_FONT_BUTTON, b.x, b.y + 3, NULL, b.w, -1);
    g_free(ok);
}

/* Ctrl+Alt+Del's list: an arrow and a text each, in a frame when chosen; and Cancel. */
static void draw_security(W7Screen *s, cairo_t *cr, Place *list, int count)
{
    for (int i = 0; i < count && g_str_has_prefix(list[i].name, "option:"); i++) {
        Rect r = list[i].rect;
        int state = state_of(s, list[i].name);
        if (LINK_FRAME[state])
            nine_grid(cr, w7_bitmap(s->assets, LINK_FRAME[state], FALSE), r.x, r.y, r.w, r.h, 5, 5, 5, 4);
        Bitmap *arrow = w7_bitmap(s->assets, LINK_ARROW[state], FALSE);
        if (arrow)
            paint(cr, arrow->surface, r.x + 6, r.y + 6);
        char *label = button_label(s, LINK_TEXT[s->security_first + i]);
        w7_text(s, cr, label, W7_FONT_BUTTON, r.x + 28, r.y + 5, NULL, -1, -1);
        g_free(label);
    }
    Rect cancel;
    if (find(list, count, "cancel", &cancel)) {
        char *label = button_label(s, W7_IDS_CANCEL);
        generic_button(s, cr, cancel, label, "cancel");
        g_free(label);
    }
}

cairo_surface_t *w7_render(W7Screen *s, int width, int height)
{
    static const double black[3] = {0, 0, 0}, cue[3] = {0x6d / 255.0, 0x6d / 255.0, 0x6d / 255.0};
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    Place *list;
    int count = places(s, width, height, &list);
    Rect r = {0, 0, 0, 0};

    paint(cr, w7_background(s->assets, width, height), 0, 0);
    if (s->message)
        draw_message(s, cr, width, height);
    else if (s->security)
        draw_security(s, cr, list, count);
    else if (s->listing)
        draw_list(s, cr, width, height);
    else {
        /* The user's tile: the picture inside the frame, the name below */
        Rect tile = {0, 0, 0, 0};
        find(list, count, "tile", &tile);
        paint(cr, picture(s->assets, s->picture, PICTURE_SIZE), tile.x + PICTURE_INSET, tile.y + PICTURE_INSET);
        Bitmap *frame = w7_bitmap(s->assets, TILE_FRAME, FALSE);
        if (frame)
            paint(cr, frame->surface, tile.x, tile.y);
        w7_text(s, cr, s->user, W7_FONT_LARGE, -1, tile.y + TILE_SIZE - 1, NULL, width, -1);
        if (s->locked) {
            char *locked = w7_string(s->assets, W7_IDS_LOCKED);
            w7_text(s, cr, locked, W7_FONT_SMALL, -1, tile.y + TILE_SIZE - 1 + LOCKED_Y, NULL, width, -1);
            g_free(locked);
        }
        if (!s->busy) {
            /* The password field, its cue while empty, and the arrow. LogonUI
             * keeps the field's normal look while it has the caret (measured). */
            find(list, count, "password", &r);
            nine_grid(cr, w7_bitmap(s->assets, is(s->hover, "password") ? EDIT_HOT : EDIT_NORMAL, FALSE), r.x, r.y,
                      r.w, r.h, EDIT_BORDER, EDIT_BORDER, EDIT_BORDER, EDIT_BORDER);
            cairo_save(cr);
            cairo_rectangle(cr, r.x + 4, r.y + 2, r.w - 8, r.h - 4);
            cairo_clip(cr);
            int caret_x;
            if (s->password->len) {
                GString *dots = g_string_new(NULL);
                for (glong i = g_utf8_strlen(s->password->str, -1); i > 0; i--)
                    g_string_append(dots, "●");
                caret_x = r.x + 6 + w7_text(s, cr, dots->str, W7_FONT_SMALL, r.x + 6, r.y + 5, black, -1, 0);
                g_string_free(dots, TRUE);
            } else {
                char *cue_text = w7_string(s->assets, W7_IDS_PASSWORD);
                w7_text(s, cr, cue_text, W7_FONT_SMALL, r.x + 6, r.y + 5, cue, -1, 0);
                g_free(cue_text);
                caret_x = r.x + 4;
            }
            if (is(s->focus, "password") && s->caret)
                fill(cr, 0, 0, 0, caret_x, r.y + 5, 1, r.h - 10);
            cairo_restore(cr);
            find(list, count, "submit", &r);
            int state = state_of(s, "submit");
            Bitmap *arrow = w7_bitmap(s->assets, state == PRESSED ? SUBMIT_PRESSED : state == HOT ? SUBMIT_HOT
                                                 : state == FOCUSED ? SUBMIT_FOCUSED : SUBMIT_NORMAL, FALSE);
            if (arrow)
                paint(cr, arrow->surface, r.x, r.y);
            if (find(list, count, "switch", &r)) {
                char *label = button_label(s, W7_IDS_SWITCH_USER);
                generic_button(s, cr, r, label, "switch");
                g_free(label);
            }
        }
    }
    draw_options(s, cr, width, height, list, count);
    g_free(list);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}
