/* Draw Windows 2000's logon screen (msgina's dialogs) with cairo and Pango
 * (w2kdialog.h). After yuyukkuri's greeter/w2kdialog.py in PR #14.
 *
 * The dialogs come from Windows 2000's msgina.dll at run time: their templates
 * (the controls' text and places, in the media's language), the banner bitmaps
 * msgina paints over them and the strings it sets at run time. They are drawn
 * as Windows 2000 draws them with its classic look (no visual style, the
 * "Windows Standard" colors, the template's own font), over the winlogon
 * desktop's colour.
 *
 * The layout follows msgina's own runtime arrangement, which yuyukkuri
 * measured on a genuine Windows 2000 (1920x1080, 96 DPI):
 *
 * - The dialog base units of the templates' font are the ones measured for
 *   MS UI Gothic 9pt, (7, 12); English templates name MS Shell Dlg 8pt, (6, 13).
 * - Each dialog carries a banner band: the logon and welcome dialogs get
 *   bitmap 107 (413x88), a tagline and the 413x5 strip (bitmap 103) stretched
 *   across the client width, 93 pixels in all; Shut Down, Windows Security and
 *   the status dialog get bitmap 101 (413x72) and the strip, 77 in all. The
 *   band's background is white, as is the whole client of the welcome dialog.
 * - The welcome dialog's controls sit below its band at their template
 *   places, with the run-time adjustments msgina makes: the keyboard icon in
 *   the first icon static's place, no smart-card static (it is shown only with
 *   a reader present), and the "Press C-A-D Message" placeholder filled with
 *   string 1810 beside the icon. The tagline uses Tahoma with the formatting
 *   of string 8100.
 * - The logon dialog starts folded: user name and password only, Cancel
 *   disabled. "Options" grows it by the dial-up row (a stand-alone machine
 *   shows no domain row) and the Shut Down button. The fields start under the
 *   band (no legal notice is configured); the visible buttons take the
 *   template row's rightmost places.
 * - Shut Down's controls sit below its band at their template places, its
 *   Help button is not shown, its buttons keep the template row's right edge,
 *   and its caption has the close button.
 *
 * Not measured, and drawn by the same rules (inferred): Computer Locked
 * (1900) and Unlock Computer (1950) get the logon family's band; Unlock
 * Computer is folded as the logon dialog is: no domain row and no Options
 * button on a stand-alone machine, OK and Cancel in the row's rightmost places,
 * the dialog shorter by the domain row. Log Off (2250) has no band, as in
 * yuyukkuri's in-session dialog; Windows Security (1800) has Shut Down's. */
#include "w2kdialog.h"

#include <math.h>
#include <pango/pangocairo.h>
#include <pwd.h>
#include <string.h>
#include <unistd.h>

#include "classic.h"
#include "pixbuf.h"

static const char *const REQUIRED[] = {"system32/msgina.dll", "fonts/tahoma.ttf", "fonts/tahomabd.ttf"};
/* Windows NT 4.0's files (w4w extract-nt4) have the same strings and simpler
 * dialogs: no banner, no Tahoma. Its dialogs and controls by Windows 2000's
 * numbers, under which the rest of this file knows them. */
static const char *const REQUIRED_NT4[] = {"system32/msgina.dll", "fonts/arial.ttf", "fonts/arialbd.ttf"};
enum { NT4_SHUTDOWN = 300, NT4_RESTART = 1202, NT4_POWER_OFF = 1204, NT4_IDI_LOCKED = 19, NT4_IDI_UNLOCK = 20 };
static const struct {
    guint32 dialog, nt4;
    guint32 controls[8][2];   /* NT 4.0's, Windows 2000's */
} NT4_DIALOGS[] = {
    {W2K_IDD_SECURITY, 1650, {{1651, W2K_IDC_LOCK}, {1652, W2K_IDC_LOGOFF}, {1653, W2K_IDC_SHUTDOWN_DIALOG},
                              {1654, W2K_IDC_CHANGE_PASSWORD}, {1655, W2K_IDC_TASK_MANAGER},
                              {1658, W2K_IDC_LOGON_NAME}, {1660, W2K_IDC_LOGON_DATE}}},
    {W2K_IDD_LOCKED, 1750, {{1751, W2K_IDC_LOCKED_ICON}, {1753, W2K_IDC_LOCKED_MESSAGE}}},
    {W2K_IDD_UNLOCK, 1850, {{1851, W2K_IDC_UNLOCK_ICON}, {1853, W2K_IDC_UNLOCK_MESSAGE},
                            {1854, W2K_IDC_UNLOCK_USERNAME}, {1855, W2K_IDC_UNLOCK_PASSWORD},
                            {1860, W2K_IDC_UNLOCK_DOMAIN_LABEL}, {1856, W2K_IDC_UNLOCK_DOMAIN}}},
    {W2K_IDD_LOGOFF, 1203, {{0}}},
    {W2K_IDD_SHUTDOWN, 1200, {{0}}},
/* Windows NT 3.51's (w4w extract-nt351), whose msgina is as NT 4.0's with
 * other numbers: white dialogs in Windows 3.1's frames, and bitmaps where its
 * placeholders (NT351_BITMAP) are. */
}, NT351_DIALOGS[G_N_ELEMENTS(NT4_DIALOGS)] = {
    {W2K_IDD_SECURITY, 1000, {{1007, W2K_IDC_LOCK}, {1004, W2K_IDC_LOGOFF}, {1011, W2K_IDC_SHUTDOWN_DIALOG},
                              {1009, W2K_IDC_CHANGE_PASSWORD}, {1010, W2K_IDC_TASK_MANAGER},
                              {1002, W2K_IDC_LOGON_NAME}, {304, W2K_IDC_LOGON_DATE}}},
    {W2K_IDD_LOCKED, 500, {{102, W2K_IDC_LOCKED_ICON}, {502, W2K_IDC_LOCKED_MESSAGE}}},
    {W2K_IDD_UNLOCK, 700, {{502, W2K_IDC_UNLOCK_MESSAGE}, {205, W2K_IDC_UNLOCK_USERNAME},
                           {207, W2K_IDC_UNLOCK_PASSWORD}, {206, W2K_IDC_UNLOCK_DOMAIN}}},
    {W2K_IDD_LOGOFF, 1203, {{0}}},
    {W2K_IDD_SHUTDOWN, 1200, {{0}}},
};
enum { NT351_BITMAP_LOCKED = 3 };
enum { CAPTION_HEIGHT = 18 };   /* SM_CYCAPTION */
#define FRAME (s->assets->nt351 ? 5 : 3)   /* SM_CXDLGFRAME */
enum { BAND_LOGON = 93, BAND_SHUTDOWN = 77, STRIP_HEIGHT = 5 };   /* banner + strip, at 96 DPI */
#define MAX_CONTROLS 32

guint8 W2K_DESKTOP[3] = {58, 110, 165};
static const guint8 LINK[3] = {0, 0, 255};

/* MulDiv: a * b / c rounded half away from zero (dialog units to pixels). */
static int muldiv(int a, int b, int c)
{
    return floor_div(a * b + floor_div(c, 2), c);
}

/* Python's round(): halves to even. */
static int round_even(double value)
{
    return (int)nearbyint(value);
}

/* ---- the files -------------------------------------------------------------------------------- */

/* The tagline's runs from string 8100's <B> and <I> tags. */
static void parse_tagline(W2kAssets *a, const char *text)
{
    GArray *runs = g_array_new(FALSE, TRUE, sizeof(W2kRun));
    gboolean bold = FALSE, italic = FALSE;
    const char *p = text;
    while (*p) {
        const char *tag = strchr(p, '<');
        while (tag && !(g_ascii_strncasecmp(tag, "<b>", 3) == 0 || g_ascii_strncasecmp(tag, "</b>", 4) == 0 ||
                        g_ascii_strncasecmp(tag, "<i>", 3) == 0 || g_ascii_strncasecmp(tag, "</i>", 4) == 0))
            tag = strchr(tag + 1, '<');
        const char *end = tag ? tag : p + strlen(p);
        if (end > p) {
            W2kRun run = {g_strndup(p, end - p), bold, italic};
            g_array_append_val(runs, run);
        }
        if (!tag)
            break;
        gboolean closing = tag[1] == '/';
        char letter = g_ascii_tolower(tag[closing ? 2 : 1]);
        if (letter == 'b')
            bold = !closing;
        else
            italic = !closing;
        p = tag + (closing ? 4 : 3);
    }
    a->tagline_count = (int)runs->len;
    a->tagline = (W2kRun *)g_array_free(runs, FALSE);
}

static Bitmap *bitmap_of(Resources *r, guint32 number)
{
    gsize size;
    const guint8 *data = res_find(r, RT_BITMAP, number, &size);
    return data ? bitmap_decode(data, size, KEY_NONE, FALSE, FALSE) : NULL;
}

W2kAssets *w2k_assets_open(const char *root, const char *lang, const char *cache, char **problem)
{
    gboolean japanese = !g_strcmp0(lang, "ja");
    GString *missing = g_string_new(NULL);
    char *path;

    *problem = NULL;
    /* Windows 2000 is the first with Tahoma. */
    path = g_build_filename(root, "system32/msgina.dll", NULL);
    Resources *gina = res_open(path);
    gsize size;
    gboolean nt351 = gina && res_find(gina, RT_DIALOG, NT351_DIALOGS[0].nt4, &size) &&
                     !res_find(gina, RT_DIALOG, W2K_IDD_SECURITY, &size) &&
                     !res_find(gina, RT_DIALOG, NT4_DIALOGS[0].nt4, &size);
    gboolean nt4 = nt351 || (gina && res_find(gina, RT_DIALOG, NT4_DIALOGS[0].nt4, &size) &&
                             !res_find(gina, RT_DIALOG, W2K_IDD_SECURITY, &size));
    if (gina)
        res_free(gina);
    g_free(path);
    japanese &= !nt4;
    for (gsize i = 0; i < G_N_ELEMENTS(REQUIRED) + (japanese ? 1 : 0); i++) {
        const char *name = i < G_N_ELEMENTS(REQUIRED) ? (nt4 ? REQUIRED_NT4 : REQUIRED)[i] : "fonts/msgothic.ttc";
        path = g_build_filename(root, name, NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR))
            g_string_append_printf(missing, "%s%s", missing->len ? ", " : "", name);
        g_free(path);
    }
    if (missing->len) {
        *problem = g_strdup_printf("missing %s", missing->str);
        g_string_free(missing, TRUE);
        return NULL;
    }
    g_string_free(missing, TRUE);
    char *fonts = g_build_filename(root, "fonts", NULL);
    char *file = welcome_fontconfig(fonts, cache, !japanese);
    g_setenv("FONTCONFIG_FILE", file, TRUE);
    g_free(file);
    g_free(fonts);

    W2kAssets *a = g_new0(W2kAssets, 1);
    a->root = g_strdup(root);
    a->language = japanese ? 0x411 : 0x409;
    a->nt4 = nt4;
    a->nt351 = nt351;
    a->strings = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    a->icons = g_hash_table_new(g_direct_hash, g_direct_equal);
    path = g_build_filename(root, "system32/msgina.dll", NULL);
    a->msgina = res_open(path);
    g_free(path);
    path = g_build_filename(root, "system32/winlogon.exe", NULL);
    a->winlogon = g_file_test(path, G_FILE_TEST_IS_REGULAR) ? res_open(path) : NULL;
    g_free(path);
    if (nt4 && a->msgina) {
        static const guint8 teal[3] = {0, 128, 128};
        memcpy(W2K_DESKTOP, teal, 3);
        classic_nt4();
        return a;
    }
    if (a->msgina) {
        a->banner_logon = bitmap_of(a->msgina, W2K_IDB_LOGON);
        a->banner_shutdown = bitmap_of(a->msgina, W2K_IDB_SHUTDOWN);
        a->strip = bitmap_of(a->msgina, W2K_IDB_STRIP);
    }
    ResDialog *logon = a->msgina ? res_dialog(a->msgina, RES_NUMBER(W2K_IDD_LOGON), a->language) : NULL;
    if (!a->msgina || !a->banner_logon || !a->banner_shutdown || !a->strip || !logon) {
        *problem = g_strdup(!a->msgina ? "system32/msgina.dll is no PE file"
                                       : "system32/msgina.dll lacks the logon dialog or its banners");
        return NULL;
    }
    res_dialog_free(logon);
    parse_tagline(a, w2k_string(a, W2K_IDS_TAGLINE));
    return a;
}

static char *string_of(Resources *r, guint32 language, guint32 number)
{
    gsize size, position = 0;
    const guint8 *block = r ? res_find_in(r, RES_NUMBER(RT_STRING), RES_NUMBER(number / 16 + 1), language, &size)
                            : NULL;
    if (!block)
        return g_strdup("");
    for (guint32 i = 0; i < number % 16; i++) {
        if (position + 2 > size)
            return g_strdup("");
        position += 2 + 2 * (gsize)(block[position] | block[position + 1] << 8);
    }
    if (position + 2 > size)
        return g_strdup("");
    gsize length = 2 * (gsize)(block[position] | block[position + 1] << 8);
    if (position + 2 + length > size)
        return g_strdup("");
    char *text = g_convert((const char *)block + position + 2, length, "UTF-8", "UTF-16LE", NULL, NULL, NULL);
    return text ? text : g_strdup("");
}

const char *w2k_string(W2kAssets *a, guint32 number)
{
    char *text = g_hash_table_lookup(a->strings, GUINT_TO_POINTER(number));
    if (!text) {
        text = string_of(a->msgina, a->language, number);
        g_hash_table_insert(a->strings, GUINT_TO_POINTER(number), text);
    }
    return text;
}

char *w2k_winlogon_string(W2kAssets *a, guint32 number)
{
    return string_of(a->winlogon, a->language, number);
}

gboolean w2k_session_assets(char **root, char **lang)
{
    const char *xdg = g_getenv("XDG_CONFIG_HOME");
    char *config = xdg && *xdg ? g_build_filename(xdg, "win4wine/win2k-session.json", NULL)
                               : g_build_filename(g_get_home_dir(), ".config/win4wine/win2k-session.json", NULL);
    char *text = NULL, *prefix = NULL;
    *root = *lang = NULL;
    /* The session's own prefix first (the supervisor's environment), then the configuration's. */
    if (g_getenv("WINEPREFIX") && *g_getenv("WINEPREFIX"))
        prefix = g_strdup(g_getenv("WINEPREFIX"));
    else if (g_file_get_contents(config, &text, NULL, NULL))
        prefix = json_value(text, "prefix");
    g_free(text);
    g_free(config);
    if (prefix && g_str_has_prefix(prefix, "~/")) {
        char *home = g_build_filename(g_get_home_dir(), prefix + 2, NULL);
        g_free(prefix);
        prefix = home;
    }
    static const char *const markers[] = {"win2k-shell.json", "nt4-shell.json", "nt351-shell.json"};
    for (gsize i = 0; prefix && !*root && i < G_N_ELEMENTS(markers); i++) {
        char *marker = g_build_filename(prefix, markers[i], NULL);
        text = NULL;
        if (g_file_get_contents(marker, &text, NULL, NULL)) {
            *root = json_value(text, "assets");
            *lang = json_value(text, "lang");
        }
        g_free(text);
        g_free(marker);
    }
    g_free(prefix);
    if (!*root) {
        g_free(*lang);
        *lang = NULL;
        return FALSE;
    }
    return TRUE;
}

/* Icon NUMBER of msgina at 32 pixels (its deepest image; NT 4.0's have 64), or NULL. */
static cairo_surface_t *icon_of(W2kAssets *a, guint32 number)
{
    gpointer key = GUINT_TO_POINTER(number);
    if (!g_hash_table_contains(a->icons, key)) {
        GdkPixbuf *pixbuf = pixbuf_icon(a->msgina, number, 32);
        g_hash_table_insert(a->icons, key, pixbuf ? pixbuf_surface(pixbuf) : NULL);
        if (pixbuf)
            g_object_unref(pixbuf);
    }
    return g_hash_table_lookup(a->icons, key);
}

/* Bitmap NUMBER of NT 3.51's msgina, or NULL. */
static cairo_surface_t *picture_of(W2kAssets *a, guint32 number)
{
    gpointer key = GUINT_TO_POINTER(number | 0x10000);
    if (!g_hash_table_contains(a->icons, key)) {
        Bitmap *bitmap = bitmap_of(a->msgina, number);
        g_hash_table_insert(a->icons, key, bitmap ? bitmap->surface : NULL);
    }
    return g_hash_table_lookup(a->icons, key);
}

/* IDI_ASTERISK and its neighbours (NT 4.0's Log Off and Shut Down): user32's
 * icon (NT 3.51's winsrv.dll has them by their own numbers), or NULL. */
static cairo_surface_t *system_icon(W2kAssets *a, guint32 number)
{
    /* OIC_SAMPLE, OIC_HAND, OIC_QUES, OIC_BANG, OIC_NOTE, OIC_WINLOGO: user32's groups 100 to 105 */
    static const guint32 groups[] = {100, 103, 102, 101, 104, 105};
    gpointer key = GUINT_TO_POINTER(number);
    if (number < 32512 || number > 32517)
        return NULL;
    if (!g_hash_table_lookup(a->icons, key)) {
        char *path = g_build_filename(a->root, a->nt351 ? "resources/winsrv.dll" : "resources/user32.dll", NULL);
        Resources *user32 = res_open(path);
        GdkPixbuf *pixbuf = user32 ? pixbuf_icon(user32, a->nt351 ? number : groups[number - 32512], 32) : NULL;
        g_hash_table_insert(a->icons, key, pixbuf ? pixbuf_surface(pixbuf) : NULL);
        if (pixbuf)
            g_object_unref(pixbuf);
        if (user32)
            res_free(user32);
        g_free(path);
    }
    return g_hash_table_lookup(a->icons, key);
}

/* ---- text --------------------------------------------------------------------------------------- */

/* TEXT in FAMILY at PX pixels (the dialog font by default), unsmoothed as
 * Windows 2000 draws it, with the letter after its first "&" underlined. */
static PangoLayout *layout_of(W2kScreen *s, cairo_t *cr, const char *text, gboolean bold, const char *family, int px)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_NONE);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_FULL);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    PangoFontDescription *font = pango_font_description_from_string(family ? family : s->family);
    pango_font_description_set_absolute_size(font, (px ? px : s->px) * PANGO_SCALE);
    if (bold)
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);

    int mnemonic = -1;
    GString *plain = NULL;
    if (strchr(text, '&')) {
        plain = g_string_new(NULL);
        for (const char *p = text; *p;) {
            if (*p == '&' && p[1]) {
                if (p[1] != '&' && mnemonic < 0)
                    mnemonic = (int)plain->len;
                p++;
            }
            const char *next = g_utf8_next_char(p);
            g_string_append_len(plain, p, next - p);
            p = next;
        }
        text = plain->str;
    }
    pango_layout_set_text(layout, text, -1);
    if (mnemonic >= 0) {
        PangoAttrList *attributes = pango_attr_list_new();
        PangoAttribute *underline = pango_attr_underline_new(PANGO_UNDERLINE_SINGLE);
        underline->start_index = (guint)mnemonic;
        underline->end_index = (guint)(g_utf8_next_char(text + mnemonic) - text);
        pango_attr_list_insert(attributes, underline);
        pango_layout_set_attributes(layout, attributes);
        pango_attr_list_unref(attributes);
    }
    if (plain)
        g_string_free(plain, TRUE);
    return layout;
}

static int text_width(W2kScreen *s, cairo_t *cr, const char *text)
{
    PangoLayout *layout = layout_of(s, cr, text, FALSE, NULL, 0);
    PangoRectangle extent;
    pango_layout_get_pixel_extents(layout, NULL, &extent);
    g_object_unref(layout);
    return extent.width;
}

typedef struct {
    const guint8 *color;   /* NULL: the text's */
    gboolean bold, center, wrap;
    int width, height;     /* -1: none */
} Style;
#define STYLE ((Style){NULL, FALSE, FALSE, FALSE, -1, -1})

/* Draw TEXT; its width. */
static int text_at(W2kScreen *s, cairo_t *cr, const char *text, int x, int y, Style style)
{
    PangoLayout *layout = layout_of(s, cr, text, style.bold, NULL, 0);
    PangoRectangle extent;
    if (style.wrap && style.width > 0) {
        pango_layout_set_width(layout, style.width * PANGO_SCALE);
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    }
    pango_layout_get_pixel_extents(layout, NULL, &extent);
    if (style.center && style.width >= 0)
        x += floor_div(style.width - extent.width, 2);
    if (style.height >= 0 && !style.wrap)
        y += floor_div(style.height - extent.height, 2);
    classic_rgb(cr, style.color ? style.color : CLASSIC_TEXT);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return extent.width;
}

/* tmHeight of the dialog font: its file's usWinAscent + usWinDescent at its pixel size. */
static int font_height(W2kScreen *s)
{
    gboolean gothic = !strcmp(s->family, "MS UI Gothic");
    char *path = g_build_filename(s->assets->root, gothic ? "fonts/msgothic.ttc"
                                        : s->assets->nt4 ? "fonts/arial.ttf" : "fonts/tahoma.ttf", NULL);
    char *contents = NULL;
    gsize size;
    int height = s->px;
#define BE16(p) ((guint)(data[p] << 8 | data[(p) + 1]))
#define BE32(p) ((gsize)data[p] << 24 | (gsize)data[(p) + 1] << 16 | (gsize)data[(p) + 2] << 8 | data[(p) + 3])
    if (g_file_get_contents(path, &contents, &size, NULL) && size >= 16) {
        const guint8 *data = (const guint8 *)contents;
        gsize base = !memcmp(data, "ttcf", 4) ? BE32(12) : 0, head = 0, os2 = 0;
        for (guint i = 0; base + 12 <= size && i < BE16(base + 4) && base + 28 + 16 * (gsize)i <= size; i++) {
            const guint8 *tag = data + base + 12 + 16 * i;
            if (!memcmp(tag, "head", 4))
                head = BE32(base + 20 + 16 * i);
            else if (!memcmp(tag, "OS/2", 4))
                os2 = BE32(base + 20 + 16 * i);
        }
        if (head && os2 && head + 20 <= size && os2 + 78 <= size) {
            double units = BE16(head + 18);
            /* The ascent and the descent are rounded on their own, as GDI does. */
            height = round_even(BE16(os2 + 74) * s->px / units) + round_even(BE16(os2 + 76) * s->px / units);
        }
    }
#undef BE16
#undef BE32
    g_free(contents);
    g_free(path);
    return height;
}

/* ---- the screen --------------------------------------------------------------------------------- */

static const ResDialog *template_of(W2kScreen *s, guint32 number)
{
    /* The templates stay: a screen draws the same few again and again. */
    static GHashTable *templates;
    gpointer key = GUINT_TO_POINTER(number ^ (s->assets->language << 16));
    if (!templates)
        templates = g_hash_table_new(g_direct_hash, g_direct_equal);
    ResDialog *dialog = g_hash_table_lookup(templates, key);
    if (!dialog && !g_hash_table_contains(templates, key)) {
        guint32 own = number;
        const guint32 (*controls)[2] = NULL;
        for (gsize i = 0; s->assets->nt4 && i < G_N_ELEMENTS(NT4_DIALOGS); i++)
            if (NT4_DIALOGS[i].dialog == number) {
                own = s->assets->nt351 ? NT351_DIALOGS[i].nt4 : NT4_DIALOGS[i].nt4;
                controls = s->assets->nt351 ? NT351_DIALOGS[i].controls : NT4_DIALOGS[i].controls;
            }
        dialog = res_dialog(s->assets->msgina, RES_NUMBER(own), s->assets->language);
        for (int i = 0; dialog && controls && i < dialog->count; i++)
            for (int k = 0; k < 8 && controls[k][0]; k++)
                if (dialog->controls[i].id == controls[k][0]) {
                    dialog->controls[i].id = controls[k][1];
                    break;
                }
        g_hash_table_insert(templates, key, dialog);
    }
    return dialog;
}

static guint32 dialog_number(W2kPage page)
{
    static const guint32 numbers[] = {0, W2K_IDD_WELCOME, W2K_IDD_LOGON, W2K_IDD_SHUTDOWN, W2K_IDD_LOCKED,
                                      W2K_IDD_UNLOCK, W2K_IDD_SECURITY, W2K_IDD_LOGOFF};
    return numbers[page];
}

W2kScreen *w2k_screen_new(W2kAssets *assets, const char *user, const char *domain)
{
    W2kScreen *s = g_new0(W2kScreen, 1);
    s->assets = assets;
    s->page = W2K_WELCOME;
    s->user = g_string_new(user ? user : "");
    s->password = g_string_new(NULL);
    s->domain = g_strdup(domain ? domain : "");
    s->focus = s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME;
    s->caret = TRUE;
    s->lock_message = g_strdup("");
    s->logon_name = g_strdup("");
    s->logon_date = g_strdup("");
    s->logoff_user = g_strdup(user ? user : "");
    w2k_set_actions(s, FALSE, FALSE, FALSE);
    const ResDialog *logon = template_of(s, W2K_IDD_LOGON);
    const char *face = logon ? logon->face : NULL;
    int points = face ? logon->size : 8;
    gboolean gothic = face && !strcmp(face, "MS UI Gothic") && assets->language == 0x411;
    /* NT 4.0's is MS Sans Serif, a bitmap font that Pango does not draw: its Arial, whose hinting is close. */
    s->family = gothic ? "MS UI Gothic" : assets->nt4 ? "Arial" : "Tahoma";
    s->px = round_even(points * 96 / 72.0);
    /* The dialog base units, measured for the templates' fonts (greeter/welcome.c's). */
    double scale = s->px / (points * 96 / 72.0);
    if (face && !strcmp(face, "MS UI Gothic") && points == 9)
        s->base_x = round_even(7 * scale), s->base_y = round_even(12 * scale);
    else if (face && !strcmp(face, "MS Shell Dlg") && points == 8)
        s->base_x = round_even(6 * scale), s->base_y = round_even(13 * scale);
    else {
        /* GdiGetCharDimensions of another font. */
        cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 8, 8);
        cairo_t *cr = cairo_create(surface);
        int width = text_width(s, cr, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
        s->base_x = floor_div(floor_div(width, 26) + 1, 2);
        s->base_y = font_height(s);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    }
    return s;
}

void w2k_set_message(W2kScreen *s, const char *title, const char *text)
{
    g_free(s->message_title);
    g_free(s->message);
    s->message_title = text ? g_strdup(title ? title : "") : NULL;
    s->message = g_strdup(text);
    s->message_pressed = FALSE;
}

void w2k_set_actions(W2kScreen *s, gboolean session, gboolean can_sleep, gboolean can_hibernate)
{
    int n = 0;
    if (session)
        s->actions[n][0] = W2K_IDS_LOGOFF_USER, s->actions[n++][1] = W2K_IDS_LOGOFF_DESC;
    s->actions[n][0] = W2K_IDS_SHUTDOWN, s->actions[n++][1] = W2K_IDS_SHUTDOWN_DESC;
    s->actions[n][0] = W2K_IDS_RESTART, s->actions[n++][1] = W2K_IDS_RESTART_DESC;
    if (can_sleep)
        s->actions[n][0] = W2K_IDS_SLEEP, s->actions[n++][1] = W2K_IDS_SLEEP_DESC;
    if (can_hibernate)
        s->actions[n][0] = W2K_IDS_HIBERNATE, s->actions[n++][1] = W2K_IDS_HIBERNATE_DESC;
    s->action_count = n;
    s->action = session ? 1 : 0;   /* Windows 2000 offers Shut Down first in the session too */
    s->combo_open = FALSE;
}

/* An action's name: "Log off USER" has the user's name for its %s. */
static char *action_name(W2kScreen *s, int index)
{
    const char *name = w2k_string(s->assets, s->actions[index][0]);
    if (s->actions[index][0] != W2K_IDS_LOGOFF_USER)
        return g_strdup(name);
    GString *out = g_string_new(NULL);
    const char *at = strstr(name, "%s");
    if (at) {
        g_string_append_len(out, name, at - name);
        g_string_append(out, s->logoff_user);
        g_string_append(out, at + 2);
    } else
        g_string_append(out, name);
    return g_string_free(out, FALSE);
}

/* ---- the layout --------------------------------------------------------------------------------- */

typedef enum { K_TEXT, K_ICON, K_EDIT, K_BUTTON, K_CHECK, K_RADIO, K_COMBO, K_GROUP, K_LINK } Kind;

typedef struct {
    Kind kind;
    const char *text;
    guint32 icon, bitmap, id, style;
    Rect r;                 /* from the client area's corner */
    gboolean disabled, wrap;
} Control;

typedef struct {
    int client_w, client_h, band;
    Control c[MAX_CONTROLS];
    int count;
} Layout;

static Rect du(W2kScreen *s, int x, int y, int w, int h, int dy)
{
    return (Rect){muldiv(x, s->base_x, 4), dy + muldiv(y, s->base_y, 8), muldiv(w, s->base_x, 4),
                  muldiv(h, s->base_y, 8)};
}

/* A rectangle of yuyukkuri's measurements (pixels at 96 DPI). */
static Rect measured(W2kScreen *s, int x, int y, int w, int h)
{
    double f = s->base_y / 12.0;
    return (Rect){round_even(x * f), round_even(y * f), round_even(w * f), round_even(h * f)};
}

static int band_of(W2kScreen *s, W2kPage page)
{
    double f = s->base_y / 12.0;
    if (s->assets->nt4)
        return 0;
    if (page == W2K_WELCOME || page == W2K_LOGON || page == W2K_LOCKED || page == W2K_UNLOCK)
        return round_even(BAND_LOGON * f);
    if (page == W2K_SHUTDOWN || page == W2K_SECURITY)
        return round_even(BAND_SHUTDOWN * f);
    return 0;
}

static Control *add(Layout *l, Kind kind, const char *text, guint32 id, Rect r, guint32 style)
{
    if (l->count >= MAX_CONTROLS)
        return &l->c[MAX_CONTROLS - 1];
    Control *c = &l->c[l->count++];
    *c = (Control){kind, text ? text : "", 0, 0, id, style, r, FALSE, FALSE};
    return c;
}

/* A template control's kind. */
static Kind kind_of(const ResControl *c)
{
    if (!g_ascii_strcasecmp(c->kind, "button")) {
        guint32 type = c->style & 0xf;
        return type == 7 ? K_GROUP : type == 4 || type == 9 ? K_RADIO : type == 2 || type == 3 || type == 5 || type == 6 ? K_CHECK : K_BUTTON;
    }
    if (!g_ascii_strcasecmp(c->kind, "edit"))
        return K_EDIT;
    if (!g_ascii_strcasecmp(c->kind, "combobox"))
        return K_COMBO;
    if (!g_ascii_strcasecmp(c->kind, "static"))
        return (c->style & 0x1f) == 3 ? K_ICON : K_TEXT;   /* SS_ICON */
    return K_LINK;   /* "Link Window", the welcome dialog's help link */
}

/* The template's controls at their places below the band (welcome, security, log off, shut down, locked). */
static void template_controls(W2kScreen *s, Layout *l, const ResDialog *t)
{
    for (int i = 0; i < t->count; i++) {
        const ResControl *rc = &t->controls[i];
        Control *c = add(l, kind_of(rc), rc->label, rc->id & 0xffff,
                         du(s, rc->x, rc->y, rc->width, rc->height, l->band), rc->style);
        if (rc->label_is_number)
            c->icon = rc->label_number;
        /* Measured: the welcome dialog's note under the text and Shut Down's
         * description wrap. Inferred: the locked dialogs' statics of more than
         * one line do. */
        c->wrap = c->kind == K_TEXT &&
                  ((s->assets->nt4 && rc->height > 10) ||
                   (s->page == W2K_WELCOME && rc->y == 34) || c->id == W2K_IDC_DESCRIPTION ||
                   ((s->page == W2K_LOCKED || s->page == W2K_UNLOCK) && rc->height > 10));
    }
}

/* The visible buttons take the template row's rightmost places, at their own widths;
 * SLOTS are the row's places (x, width in dialog units), right edges + EXTRA. */
static void right_slots(W2kScreen *s, Control **buttons, int count, const int (*slots)[2], int slot_count, int extra)
{
    for (int i = 0; i < count; i++) {
        const int *slot = slots[slot_count - count + i];
        Rect *r = &buttons[i]->r;
        r->x = muldiv(slot[0] + slot[1], s->base_x, 4) + extra - r->w;
    }
}

static void welcome_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    double f = s->base_y / 12.0;
    template_controls(s, l, t);
    int kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (c.id == 2407)
            continue;   /* the smart-card reader's picture: shown only with a reader */
        if (c.id == 2408) {
            /* The keyboard icon at its 32 pixels, in the first icon static's place. */
            c.icon = W2K_IDI_KEYBOARD;
            c.r = (Rect){round_even(12 * f), l->band + muldiv(7, s->base_y, 8), round_even(32 * f), round_even(32 * f)};
        } else if (c.id == 2409) {
            /* A placeholder that msgina fills with string 1810, beside the icon and centred on it. */
            c.text = w2k_string(s->assets, W2K_IDS_CAD);
            c.r = (Rect){round_even(59 * f), l->band + round_even(20 * f), l->client_w - round_even(71 * f),
                         round_even(30 * f)};
        }
        l->c[kept++] = c;
    }
    l->count = kept;
}

static void logon_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    double f = s->base_y / 12.0;
    l->client_h = round_even((s->expanded ? 219 : 196) * f);
    const ResControl *rc;
#define LABEL(id) ((rc = res_control(t, id)) ? rc->label : "")
    /* The labels' ink centres on the field beside them (measured). */
    add(l, K_TEXT, LABEL(1506), 1506, measured(s, 12, 108, 105, 16), 0);
    add(l, K_EDIT, "", W2K_IDC_USERNAME, measured(s, 123, 106, 284, 18), 0);
    add(l, K_TEXT, LABEL(1507), 1507, measured(s, 12, 133, 105, 16), 0);
    add(l, K_EDIT, "", W2K_IDC_PASSWORD, measured(s, 123, 131, 284, 18), 0);
    if (s->expanded)
        add(l, K_CHECK, LABEL(W2K_IDC_DIALUP), W2K_IDC_DIALUP, measured(s, 98, 156, 340, 18), 0);
#undef LABEL
    /* OK, Cancel, Shut Down, Options in the template's row (dialog units) */
    static const int slots[4][2] = {{37, 54}, {95, 56}, {155, 56}, {215, 56}};
    guint32 wanted[4];
    int count = 0;
    wanted[count++] = W2K_IDOK;
    wanted[count++] = W2K_IDCANCEL;
    if (s->expanded)
        wanted[count++] = W2K_IDC_SHUTDOWN;
    wanted[count++] = W2K_IDC_OPTIONS;
    Control *buttons[4];
    int y = l->client_h - round_even(32 * f), height = muldiv(14, s->base_y, 8);
    for (int i = 0; i < count; i++) {
        rc = res_control(t, wanted[i]);
        const int *slot = slots[4 - count + i];
        int w = muldiv(rc ? rc->width : slot[1], s->base_x, 4);
        buttons[i] = add(l, K_BUTTON, rc ? rc->label : "", wanted[i], (Rect){0, y, w, height}, rc ? rc->style : 0);
        if (wanted[i] == W2K_IDC_OPTIONS)
            buttons[i]->text = w2k_string(s->assets, s->expanded ? W2K_IDS_OPTIONS_LESS : W2K_IDS_OPTIONS_MORE);
        if (wanted[i] == W2K_IDCANCEL)
            buttons[i]->disabled = TRUE;   /* msgina's logon dialog: Escape is inert too */
    }
    right_slots(s, buttons, count, slots, 4, 0);
}

/* Shut Down's and Unlock Computer's rows: OK, Cancel, Help (or Options). */
static const int ROW[3][2] = {{109, 50}, {163, 50}, {217, 50}};

static void shutdown_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    template_controls(s, l, t);
    Control *buttons[3];
    int count = 0, kept = 0;
    for (int i = 0; i < l->count; i++) {
        if (l->c[i].id == 9)
            continue;   /* Help: not in the logon form of the dialog */
        l->c[kept++] = l->c[i];
    }
    l->count = kept;
    /* The buttons last, as drawn and in Tab's order after the choice. */
    Layout sorted = *l;
    sorted.count = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < l->count; i++)
            if ((l->c[i].kind == K_BUTTON) == (pass == 1)) {
                sorted.c[sorted.count++] = l->c[i];
                if (pass == 1 && count < 3)
                    buttons[count++] = &sorted.c[sorted.count - 1];
            }
    /* Measured: one pixel right of the plain template mapping. */
    right_slots(s, buttons, count, ROW, 3, 1);
    *l = sorted;
}

/* NT 4.0's: the icon, the question, one option button for each action. OK
 * and Cancel are in the template twice, as msgina shows two or three options. */
static void nt4_shutdown_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    template_controls(s, l, t);
    int kept = 0;
    for (int i = 0; i < l->count; i++)
        if (l->c[i].id != NT4_POWER_OFF && l->c[i].id != 211 && l->c[i].id != 212)
            l->c[kept++] = l->c[i];
    l->count = kept;
}

static void unlock_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    /* Inferred: folded as the logon dialog, without the domain row and Options. */
    const ResControl *password = res_control(t, W2K_IDC_UNLOCK_PASSWORD),
                     *domain = res_control(t, W2K_IDC_UNLOCK_DOMAIN);
    /* NT 3.51's "From" is between the two others, and stays: with the machine's name. */
    int fold = password && domain && !s->assets->nt351 ? domain->y - password->y : 0;
    template_controls(s, l, t);
    Control *buttons[3];
    int count = 0, kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (s->assets->nt351 && c.id == W2K_IDC_UNLOCK_DOMAIN)
            c.disabled = TRUE;   /* the only choice */
        else if (c.id == W2K_IDC_UNLOCK_DOMAIN || c.id == W2K_IDC_UNLOCK_DOMAIN_LABEL || c.id == W2K_IDC_UNLOCK_OPTIONS ||
            c.id == W2K_IDC_SMARTCARD)
            continue;
        if (c.id == W2K_IDC_UNLOCK_ICON)
            c.icon = s->assets->nt4 ? NT4_IDI_UNLOCK : W2K_IDI_LOCK;
        if (c.id == W2K_IDC_UNLOCK_MESSAGE)
            c.text = s->lock_message;
        if (c.kind == K_BUTTON)
            c.r.y -= muldiv(fold, s->base_y, 8);
        l->c[kept++] = c;
    }
    l->count = kept;
    for (int i = 0; i < l->count; i++)
        if (l->c[i].kind == K_BUTTON && count < 3)
            buttons[count++] = &l->c[i];
    if (!s->assets->nt4)   /* no Options button there: the row is as in the template */
        right_slots(s, buttons, count, ROW, 3, 1);
    l->client_h -= muldiv(fold, s->base_y, 8);
}

static void layout(W2kScreen *s, Layout *l)
{
    memset(l, 0, sizeof(*l));
    const ResDialog *t = s->page == W2K_NONE ? NULL : template_of(s, dialog_number(s->page));
    if (!t)
        return;
    l->band = band_of(s, s->page);
    l->client_w = muldiv(t->width, s->base_x, 4);
    l->client_h = l->band + muldiv(t->height, s->base_y, 8);
    switch (s->page) {
    case W2K_WELCOME:
        welcome_layout(s, l, t);
        break;
    case W2K_LOGON:
        logon_layout(s, l, t);
        break;
    case W2K_SHUTDOWN:
        (s->assets->nt4 ? nt4_shutdown_layout : shutdown_layout)(s, l, t);
        break;
    case W2K_UNLOCK:
        unlock_layout(s, l, t);
        break;
    default:
        template_controls(s, l, t);
        for (int i = 0; i < l->count; i++) {
            Control *c = &l->c[i];
            if (c->id == W2K_IDC_LOCKED_ICON && s->assets->nt351)
                c->kind = K_ICON, c->bitmap = NT351_BITMAP_LOCKED;
            else if (c->id == W2K_IDC_LOCKED_ICON)
                c->icon = s->assets->nt4 ? NT4_IDI_LOCKED : W2K_IDI_LOCK;
            else if (c->id == W2K_IDC_LOCKED_MESSAGE)
                c->text = s->lock_message;
            else if (c->id == W2K_IDC_LOGON_NAME)
                c->text = s->logon_name;
            else if (c->id == W2K_IDC_LOGON_DATE)
                c->text = s->logon_date;
        }
    }
    if (s->authenticating)
        for (int i = 0; i < l->count; i++)
            l->c[i].disabled = TRUE;
}

void w2k_geometry(W2kScreen *s, int width, int height, Rect *outer, int *client_x, int *client_y)
{
    Layout l;
    layout(s, &l);
    int outer_w = l.client_w + 2 * FRAME, outer_h = l.client_h + 2 * FRAME + CAPTION_HEIGHT + 1;
    /* A winlogon dialog sits one third down the free space. */
    int x = floor_div(width - outer_w, 2), y = MAX(0, floor_div(height - outer_h, 3));
    if (outer)
        *outer = (Rect){x, y, outer_w, outer_h};
    if (client_x)
        *client_x = x + FRAME;
    if (client_y)
        *client_y = y + FRAME + CAPTION_HEIGHT + 1;
}

/* Shut Down's option buttons in NT 4.0 stand for Windows 2000's drop-down:
 * the action of the one with ID, or -1. */
static int radio_action(W2kScreen *s, guint32 id)
{
    for (int i = 0; s->page == W2K_SHUTDOWN && s->assets->nt4 && i < s->action_count; i++)
        if (s->actions[i][0] == (id == NT4_SHUTDOWN ? W2K_IDS_SHUTDOWN : id == NT4_RESTART ? W2K_IDS_RESTART : 0))
            return i;
    return -1;
}

gboolean w2k_choose(W2kScreen *s, guint32 id)
{
    int action = radio_action(s, id);
    if (action >= 0)
        s->action = action;
    return action >= 0;
}

static gboolean focusable(const Control *c)
{
    return !c->disabled && (c->kind == K_EDIT || c->kind == K_BUTTON || c->kind == K_COMBO || c->kind == K_CHECK ||
                             c->kind == K_RADIO);
}

guint32 w2k_hit(W2kScreen *s, int width, int height, int px, int py)
{
    Layout l;
    int cx, cy;
    layout(s, &l);
    w2k_geometry(s, width, height, NULL, &cx, &cy);
    for (int i = 0; i < l.count; i++) {
        const Control *c = &l.c[i];
        Rect r = c->r;
        if (c->kind == K_COMBO)
            r.h = s->base_y + 8;   /* the selection field, not the list's height in the template */
        if (focusable(c) && cx + r.x <= px && px < cx + r.x + r.w && cy + r.y <= py && py < cy + r.y + r.h)
            return c->id;
    }
    return 0;
}

int w2k_tab_order(W2kScreen *s, guint32 *ids, int most)
{
    Layout l;
    int count = 0;
    layout(s, &l);
    for (int i = 0; i < l.count && count < most; i++)
        if (l.c[i].kind == K_RADIO ? radio_action(s, l.c[i].id) == s->action : focusable(&l.c[i]))
            ids[count++] = l.c[i].kind == K_RADIO ? W2K_IDC_ACTION : l.c[i].id;
    return count;
}

guint32 w2k_mnemonic(W2kScreen *s, gunichar character)
{
    Layout l;
    layout(s, &l);
    for (int i = 0; i < l.count; i++) {
        const Control *c = &l.c[i];
        const char *amp = strchr(c->text, '&');
        if ((c->kind == K_BUTTON || c->kind == K_CHECK || c->kind == K_RADIO) && !c->disabled && amp && amp[1] && amp[1] != '&' &&
            g_unichar_tolower(g_utf8_get_char(amp + 1)) == g_unichar_tolower(character))
            return c->id;
    }
    return 0;
}

/* The combo's field in client pixels, or FALSE without one. */
static gboolean combo_field(W2kScreen *s, Rect *field)
{
    Layout l;
    layout(s, &l);
    for (int i = 0; i < l.count; i++)
        if (l.c[i].kind == K_COMBO) {
            *field = l.c[i].r;
            field->h = s->base_y + 8;
            return TRUE;
        }
    return FALSE;
}

int w2k_combo_target(W2kScreen *s, int width, int height, int px, int py)
{
    Rect f;
    int cx, cy;
    if (!combo_field(s, &f))
        return -1;
    w2k_geometry(s, width, height, NULL, &cx, &cy);
    int item_h = f.h, lx = cx + f.x, ly = cy + f.y + item_h;
    if (s->combo_open && lx <= px && px < lx + f.w && ly <= py && py < ly + item_h * s->action_count)
        return (py - ly) / item_h;
    if (cx + f.x <= px && px < cx + f.x + f.w && cy + f.y <= py && py < cy + f.y + f.h)
        return -2;
    return -1;
}

/* ---- drawing ------------------------------------------------------------------------------------ */

cairo_surface_t *w2k_background(int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    classic_fill(cr, W2K_DESKTOP, 0, 0, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

static void frame_line(cairo_t *cr, int x, int y, int w, int h)
{
    classic_rgb(cr, CLASSIC_TEXT);
    cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

/* A black line around white: NT 3.51's edits and lists. */
static void nt351_field(cairo_t *cr, int x, int y, int w, int h)
{
    classic_fill(cr, CLASSIC_TEXT, x, y, w, h);
    classic_fill(cr, CLASSIC_WINDOW, x + 1, y + 1, w - 2, h - 2);
}

/* NT 3.51's dialog: a black line, a band in the caption's colour, the system
 * menu's box, a centred title, black under it, and white. */
static void nt351_window(W2kScreen *s, cairo_t *cr, int x, int y, int w, int h, const char *caption)
{
    int cx = x + FRAME, cy = y + FRAME;
    classic_fill(cr, CLASSIC_TEXT, x, y, w, h);
    classic_fill(cr, CLASSIC_CAPTION, x + 1, y + 1, w - 2, h - 2);
    classic_fill(cr, CLASSIC_TEXT, cx, cy + CAPTION_HEIGHT, w - 2 * FRAME, 1);
    classic_fill(cr, CLASSIC_WINDOW, cx, cy + CAPTION_HEIGHT + 1, w - 2 * FRAME,
                 h - 2 * FRAME - CAPTION_HEIGHT - 1);
    classic_fill(cr, CLASSIC_FACE, cx, cy, 18, CAPTION_HEIGHT);
    classic_fill(cr, CLASSIC_TEXT, cx + 18, cy, 1, CAPTION_HEIGHT);
    classic_fill(cr, CLASSIC_SHADOW, cx + 3, cy + 8, 13, 3);
    classic_fill(cr, CLASSIC_TEXT, cx + 2, cy + 7, 13, 3);
    classic_fill(cr, CLASSIC_HIGHLIGHT, cx + 3, cy + 8, 11, 1);
    Style style = STYLE;
    style.color = CLASSIC_HIGHLIGHT, style.bold = style.center = TRUE;
    style.width = w - 2 * FRAME - 19, style.height = CAPTION_HEIGHT;
    text_at(s, cr, caption, cx + 19, cy, style);
}

/* A classic dialog window: raised frame, active caption, maybe the close button. */
static void window(W2kScreen *s, cairo_t *cr, int x, int y, int w, int h, const char *caption, gboolean close)
{
    if (s->assets->nt351) {
        nt351_window(s, cr, x, y, w, h, caption);
        return;
    }
    classic_fill(cr, CLASSIC_FACE, x, y, w, h);
    classic_edge(cr, x, y, w, h, &CLASSIC_FRAMED);
    int width = w - 2 * FRAME;
    /* The measured caption steps each channel in truncated 16.16 increments. */
    int step[3];
    for (int k = 0; k < 3; k++)
        step[k] = width > 0 ? (int)(((gint64)(CLASSIC_CAPTION_END[k] - CLASSIC_CAPTION[k]) * 65536) / width) : 0;
    for (int i = 0; i < width; i++) {
        guint8 color[3];
        for (int k = 0; k < 3; k++)
            color[k] = (guint8)(CLASSIC_CAPTION[k] + (int)(((gint64)step[k] * i) >> 16));
        classic_fill(cr, color, x + FRAME + i, y + FRAME, 1, CAPTION_HEIGHT);
    }
    Style style = STYLE;
    style.color = CLASSIC_HIGHLIGHT, style.bold = strcmp(s->family, "MS UI Gothic") != 0, style.height = CAPTION_HEIGHT;
    text_at(s, cr, caption, x + FRAME + 2, y + FRAME, style);
    if (close) {
        int bx = x + w - FRAME - 18, by = y + FRAME + 2, bw = 16, bh = 14;
        classic_fill(cr, CLASSIC_FACE, bx, by, bw, bh);
        classic_edge(cr, bx, by, bw, bh, &CLASSIC_RAISED);
        classic_rgb(cr, CLASSIC_TEXT);
        for (int i = 0; i < 7; i++) {
            cairo_rectangle(cr, bx + 4 + i, by + 3 + i, 1, 1);
            cairo_rectangle(cr, bx + 4 + i, by + 3 + 6 - i, 1, 1);
        }
        cairo_fill(cr);
    }
}

static void draw_tagline(W2kScreen *s, cairo_t *cr, int cx, int cy, int width)
{
    double f = s->base_y / 12.0;
    int left = round_even(187 * f);
    if (width <= left || !s->assets->tagline_count)
        return;
    GString *all = g_string_new(NULL);
    PangoAttrList *attributes = pango_attr_list_new();
    for (int i = 0; i < s->assets->tagline_count; i++) {
        const W2kRun *run = &s->assets->tagline[i];
        guint start = (guint)all->len;
        g_string_append(all, run->text);
        if (run->bold) {
            PangoAttribute *weight = pango_attr_weight_new(PANGO_WEIGHT_BOLD);
            weight->start_index = start, weight->end_index = (guint)all->len;
            pango_attr_list_insert(attributes, weight);
        }
        if (run->italic) {
            PangoAttribute *italic = pango_attr_style_new(PANGO_STYLE_ITALIC);
            italic->start_index = start, italic->end_index = (guint)all->len;
            pango_attr_list_insert(attributes, italic);
        }
    }
    PangoLayout *layout = layout_of(s, cr, "", FALSE, "Tahoma", round_even(12 * f));
    pango_layout_set_text(layout, all->str, -1);
    pango_layout_set_width(layout, (width - left) * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_attributes(layout, attributes);
    classic_rgb(cr, CLASSIC_TEXT);
    cairo_move_to(cr, cx + left, cy + round_even(67 * f));
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    pango_attr_list_unref(attributes);
    g_string_free(all, TRUE);
}

/* The banner msgina paints over the dialog: white band, the banner at its left,
 * the tagline on the logon family's, the strip stretched across its foot. */
static void draw_band(W2kScreen *s, cairo_t *cr, int cx, int cy, int client_w, W2kPage page)
{
    int band = band_of(s, page);
    if (!band)
        return;
    double f = s->base_y / 12.0;
    gboolean logon = band == round_even(BAND_LOGON * f);
    classic_fill(cr, CLASSIC_WINDOW, cx, cy, client_w, band);
    Bitmap *banner = logon ? s->assets->banner_logon : s->assets->banner_shutdown;
    cairo_set_source_surface(cr, banner->surface, cx, cy);
    cairo_paint(cr);
    if (logon)
        draw_tagline(s, cr, cx, cy, client_w);
    int strip_h = round_even(STRIP_HEIGHT * f);
    cairo_save(cr);
    cairo_translate(cr, cx, cy + band - strip_h);
    cairo_scale(cr, (double)client_w / s->assets->strip->width, (double)strip_h / s->assets->strip->height);
    cairo_set_source_surface(cr, s->assets->strip->surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void draw_edit(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = c->r.h;
    if (s->assets->nt351)
        nt351_field(cr, px, py, pw, ph);
    else {
        classic_fill(cr, CLASSIC_WINDOW, px, py, pw, ph);
        classic_edge(cr, px, py, pw, ph, &CLASSIC_SUNKEN);
    }
    gboolean user = c->id == W2K_IDC_USERNAME || c->id == W2K_IDC_UNLOCK_USERNAME;
    char *stars = g_strnfill((gsize)g_utf8_strlen(s->password->str, -1), '*');
    const char *value = user ? s->user->str : stars;
    /* The text starts below the 2-pixel border (measured: the ink top is the
     * border's inner edge) and scrolls so that the caret at its end shows. */
    int inner = pw - 8, end = *value ? text_width(s, cr, value) : 0, scroll = MAX(0, end - inner);
    cairo_save(cr);
    cairo_rectangle(cr, px + 2, py + 2, pw - 4, ph - 4);
    cairo_clip(cr);
    if (*value)
        text_at(s, cr, value, px + 4 - scroll, py + 2, STYLE);
    if (focused && s->caret)
        classic_fill(cr, CLASSIC_TEXT, px + 4 - scroll + end, py + 2, 1, s->base_y);
    cairo_restore(cr);
    g_free(stars);
}

static void draw_combo(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = s->base_y + 8;   /* the selection field's height */
    if (s->assets->nt351) {
        /* A drop-down list: the field with its button against it. */
        nt351_field(cr, px, py, pw, ph);
        int bx = px + pw - ph;
        classic_nt351_button(cr, bx, py, ph, ph, FALSE);
        classic_fill(cr, CLASSIC_TEXT, bx, py, 1, ph);
        static const char *const arrow[] = {"  ###  ", "  ###  ", "  ###  ", "#######", " ##### ", "  ###  ",
                                            "   #   ", "       ", "#######"};
        for (int y = 0; y < 9; y++)
            for (int x = 0; x < 7; x++)
                if (arrow[y][x] == '#')
                    classic_fill(cr, CLASSIC_TEXT, bx + floor_div(ph - 7, 2) + x, py + floor_div(ph - 9, 2) + y, 1, 1);
        Style style = STYLE;
        style.height = ph;
        text_at(s, cr, s->domain, px + 4, py, style);
        return;
    }
    classic_fill(cr, CLASSIC_WINDOW, px, py, pw, ph);
    classic_edge(cr, px, py, pw, ph, &CLASSIC_SUNKEN);
    int arrow = ph - 4, bx = px + pw - 2 - arrow;
    classic_fill(cr, CLASSIC_FACE, bx, py + 2, arrow, arrow);
    classic_edge(cr, bx, py + 2, arrow, arrow, &CLASSIC_RAISED);
    classic_rgb(cr, CLASSIC_TEXT);
    int ax = bx + floor_div(arrow, 2), ay = py + 2 + floor_div(arrow, 2) + 2;
    for (int k = 0; k < 4; k++)
        cairo_rectangle(cr, ax - 3 + k, ay - 2 + k, 7 - 2 * k, 1);
    cairo_fill(cr);
    char *value = c->id == W2K_IDC_ACTION ? action_name(s, s->action) : g_strdup(s->domain);
    int field_w = pw - arrow - 6;
    Style style = STYLE;
    style.height = ph;
    if (focused) {
        classic_fill(cr, CLASSIC_SELECTION, px + 3, py + 3, field_w, ph - 6);
        style.color = CLASSIC_HIGHLIGHT;
        text_at(s, cr, value, px + 4, py, style);
        classic_focus_rect(cr, px + 3, py + 3, field_w, ph - 6);
    } else
        text_at(s, cr, value, px + 4, py, style);
    g_free(value);
}

static void draw_combo_list(W2kScreen *s, cairo_t *cr, int cx, int cy)
{
    Rect f;
    if (!combo_field(s, &f))
        return;
    int item_h = f.h, lx = cx + f.x, ly = cy + f.y + item_h, lh = item_h * s->action_count;
    classic_fill(cr, CLASSIC_WINDOW, lx, ly, f.w, lh);
    classic_edge(cr, lx, ly, f.w, lh, &CLASSIC_SUNKEN);
    for (int i = 0; i < s->action_count; i++) {
        Style style = STYLE;
        style.height = item_h;
        char *label = action_name(s, i);
        int ry = ly + i * item_h;
        if (i == s->combo_highlight) {
            classic_fill(cr, CLASSIC_SELECTION, lx + 2, ry + 2, f.w - 4, item_h - 4);
            style.color = CLASSIC_HIGHLIGHT;
        }
        text_at(s, cr, label, lx + 4, ry, style);
        g_free(label);
    }
}

static void draw_button(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused,
                        gboolean is_default)
{
    int pw = c->r.w, ph = c->r.h;
    gboolean pressed = s->pressed == c->id && !c->disabled;
    const ClassicEdge *border = pressed ? &CLASSIC_PUSHED : &CLASSIC_RAISED;
    gboolean outlined = (is_default || focused) && !c->disabled;
    if (!s->assets->nt351)
        classic_fill(cr, CLASSIC_FACE, px, py, pw, ph);
    if (s->assets->nt351 && outlined) {
        classic_nt351_button(cr, px, py, pw, ph, FALSE);
        classic_fill(cr, CLASSIC_TEXT, px + 1, py + 1, pw - 2, ph - 2);
        classic_nt351_button(cr, px + 1, py + 1, pw - 2, ph - 2, pressed);
    } else if (s->assets->nt351)
        classic_nt351_button(cr, px, py, pw, ph, pressed);
    else if (outlined) {
        frame_line(cr, px, py, pw, ph);
        classic_edge(cr, px + 1, py + 1, pw - 2, ph - 2, border);
    } else
        classic_edge(cr, px, py, pw, ph, border);
    int shift = pressed ? 1 : 0;
    /* A caption's ink sits one pixel lower in Pango than in GDI centred the same way (measured). */
    int up = round_even(s->base_y / 12.0);
    Style style = STYLE;
    style.width = pw, style.height = ph, style.center = TRUE;
    if (c->disabled) {
        style.color = CLASSIC_HIGHLIGHT;
        text_at(s, cr, c->text, px + 1, py + 1 - up, style);
        style.color = CLASSIC_GRAY;
    }
    text_at(s, cr, c->text, px + shift, py + shift - up, style);
    if (focused)
        classic_focus_rect(cr, px + 4, py + 4, pw - 8, ph - 8);
}

static void draw_check(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = c->r.h, box = round_even(13 * s->base_y / 12.0), by = py + floor_div(ph - box, 2);
    classic_fill(cr, CLASSIC_WINDOW, px, by, box, box);
    classic_edge(cr, px, by, box, box, &CLASSIC_SUNKEN);
    if (s->dialup) {
        classic_rgb(cr, CLASSIC_TEXT);
        for (int i = 0; i < 7; i++) {
            int dy = i < 4 ? i : 6 - i;
            cairo_rectangle(cr, px + 3 + i, by + 5 + dy, 1, 1);
            cairo_rectangle(cr, px + 3 + i, by + 4 + dy, 1, 1);
        }
        cairo_fill(cr);
    }
    int tx = px + box + round_even(2 * s->base_y / 12.0);
    Style style = STYLE;
    style.color = c->disabled ? CLASSIC_SHADOW : NULL, style.width = px + pw - tx, style.height = ph;
    text_at(s, cr, c->text, tx, py - round_even(s->base_y / 12.0), style);
    if (focused)
        classic_focus_rect(cr, tx - 2, py + 1, text_width(s, cr, c->text) + 4, ph - 2);
}

/* An option button: the 12-pixel circle in four arcs, the dot of the chosen one. */
static void draw_radio(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean chosen, gboolean focused)
{
    static const char *const circle[12] = {
        "....gggg....", "..ggddddgg..", ".gddwwwwddw.", ".gdwwwwwwfw.", "gdwwwwwwwwfw", "gdwwwwwwwwfw",
        "gdwwwwwwwwfw", "gdwwwwwwwwfw", ".gdwwwwwwfw.", ".gffwwwwffw.", "..wwffffww..", "....wwww....",
    };
    static const char *const ring[12] = {
        "....####....", "..##wwww##..", ".#wwwwwwww#.", ".#wwwwwwww#.", "#wwwwwwwwww#", "#wwwwwwwwww#",
        "#wwwwwwwwww#", "#wwwwwwwwww#", ".#wwwwwwww#.", ".#wwwwwwww#.", "..##wwww##..", "....####....",
    };
    int by = py + floor_div(c->r.h - 12, 2);
    for (int y = 0; s->assets->nt351 && y < 12; y++)
        for (int x = 0; x < 12; x++)
            if (ring[y][x] != '.')
                classic_fill(cr, ring[y][x] == '#' ? CLASSIC_TEXT : CLASSIC_WINDOW, px + x, by + y, 1, 1);
    for (int y = 0; !s->assets->nt351 && y < 12; y++)
        for (int x = 0; x < 12; x++) {
            char p = circle[y][x];
            if (p != '.')
                classic_fill(cr, p == 'g' ? CLASSIC_SHADOW : p == 'd' ? CLASSIC_DARK : p == 'f' ? CLASSIC_FACE
                                                                                                : CLASSIC_WINDOW,
                             px + x, by + y, 1, 1);
        }
    if (chosen) {
        classic_fill(cr, CLASSIC_TEXT, px + 4, by + 5, 4, 2);
        classic_fill(cr, CLASSIC_TEXT, px + 5, by + 4, 2, 4);
    }
    int tx = px + 16;
    Style style = STYLE;
    style.height = c->r.h;
    int text_w = text_at(s, cr, c->text, tx, py - 1, style);
    if (focused)
        classic_focus_rect(cr, tx - 1, py + 1, text_w + 2, c->r.h - 1);
}

static void draw_dialog(W2kScreen *s, cairo_t *cr, int width, int height)
{
    Layout l;
    Rect outer;
    int cx, cy;
    const ResDialog *t = template_of(s, dialog_number(s->page));
    if (!t)
        return;
    layout(s, &l);
    w2k_geometry(s, width, height, &outer, &cx, &cy);
    window(s, cr, outer.x, outer.y, outer.w, outer.h, t->caption, s->page == W2K_SHUTDOWN);
    if (s->page == W2K_WELCOME)
        classic_fill(cr, CLASSIC_WINDOW, cx, cy, l.client_w, l.client_h);
    draw_band(s, cr, cx, cy, l.client_w, s->page);
    double f = s->base_y / 12.0;
    /* The default button: BS_DEFPUSHBUTTON's; in a template without one the
     * dialog manager's IDOK, while no other button has the focus. */
    gboolean any_default = FALSE, button_focused = FALSE;
    for (int i = 0; i < l.count; i++) {
        any_default |= l.c[i].kind == K_BUTTON && (l.c[i].style & 1);
        button_focused |= l.c[i].kind == K_BUTTON && l.c[i].id == s->focus;
    }
    for (int i = 0; i < l.count; i++) {
        const Control *c = &l.c[i];
        int px = c->r.x + cx, py = c->r.y + cy;
        gboolean focused = s->focus == c->id && focusable(c) && !s->message;
        if (c->id == W2K_IDC_LEGAL)
            continue;   /* the legal notice: none is configured for a Linux logon */
        if (c->kind == K_LINK) {
            /* The welcome dialog's help link, its only focusable control: the
             * dotted rectangle hugs its text. */
            GString *label = g_string_new(c->text);
            for (const char *tag; (tag = strstr(label->str, "<A>")) || (tag = strstr(label->str, "</A>"));)
                g_string_erase(label, tag - label->str, tag[1] == '/' ? 4 : 3);
            char *stripped = g_strstrip(g_strdup(label->str));
            Style style = STYLE;
            style.color = LINK, style.width = c->r.w;
            text_at(s, cr, label->str, px + round_even(2 * f), py, style);
            classic_focus_rect(cr, px, py, text_width(s, cr, stripped), round_even(12 * f));
            g_free(stripped);
            g_string_free(label, TRUE);
        } else if (c->kind == K_ICON) {
            cairo_surface_t *icon = c->bitmap ? picture_of(s->assets, c->bitmap)
                                    : c->icon ? icon_of(s->assets, c->icon) : NULL;
            if (!icon && s->assets->nt4)
                icon = system_icon(s->assets, c->icon);
            if (icon) {
                cairo_set_source_surface(cr, icon, px, py);
                cairo_paint(cr);
            }
        } else if (c->kind == K_TEXT) {
            char *described = c->id == W2K_IDC_DESCRIPTION
                                  ? g_strdup(w2k_string(s->assets, s->actions[s->combo_open ? s->combo_highlight
                                                                                             : s->action][1]))
                                  : NULL;
            const char *text = described ? described : c->text;
            /* A wrapped static's ink starts at its rectangle's top, a single
             * line's one pixel higher than Pango puts it (measured). */
            py -= c->wrap ? round_even(2 * f) : round_even(f);
            Style style = STYLE;
            style.width = c->r.w, style.wrap = c->wrap;
            if (c->disabled) {
                style.color = CLASSIC_HIGHLIGHT;
                text_at(s, cr, text, px + 1, py + 1, style);
                style.color = CLASSIC_SHADOW;
            }
            text_at(s, cr, text, px, py, style);
            g_free(described);
        } else if (c->kind == K_EDIT)
            draw_edit(s, cr, c, px, py, focused);
        else if (c->kind == K_COMBO)
            draw_combo(s, cr, c, px, py, focused);
        else if (c->kind == K_CHECK)
            draw_check(s, cr, c, px, py, focused);
        else if (c->kind == K_RADIO) {
            gboolean chosen = radio_action(s, c->id) == s->action;
            draw_radio(s, cr, c, px, py, chosen, chosen && s->focus == W2K_IDC_ACTION && !s->message);
        }
        else if (c->kind == K_GROUP) {
            static const ClassicEdge etched = {{CLASSIC_SHADOW, CLASSIC_HIGHLIGHT}, {CLASSIC_HIGHLIGHT, CLASSIC_SHADOW}};
            if (s->assets->nt351)
                frame_line(cr, px, py + 5, c->r.w, c->r.h - 5);
            else
                classic_edge(cr, px, py + 5, c->r.w, c->r.h - 5, &etched);
            classic_fill(cr, s->assets->nt351 ? CLASSIC_WINDOW : CLASSIC_FACE, px + 6, py, text_width(s, cr, c->text) + 5, 12);
            Style style = STYLE;
            style.width = c->r.w - 10;
            text_at(s, cr, c->text, px + 9, py - 2, style);
        } else if (c->kind == K_BUTTON)
            draw_button(s, cr, c, px, py, focused,
                        (c->style & 1) || (!any_default && !button_focused && c->id == W2K_IDOK));
    }
    if (s->page == W2K_SHUTDOWN && s->combo_open)
        draw_combo_list(s, cr, cx, cy);   /* above every other control */
}

/* The message box's frame and its OK button, on a screen of WIDTH x HEIGHT. */
static void message_box(W2kScreen *s, cairo_t *cr, int width, int height, Rect *box, Rect *ok, int *text_h)
{
    int w = 70 * s->base_x;
    PangoLayout *probe = layout_of(s, cr, s->message, FALSE, NULL, 0);
    PangoRectangle extent;
    pango_layout_set_width(probe, (w - 24) * PANGO_SCALE);
    pango_layout_set_wrap(probe, PANGO_WRAP_WORD_CHAR);
    pango_layout_get_pixel_extents(probe, NULL, &extent);
    g_object_unref(probe);
    *text_h = extent.height;
    int h = 2 * FRAME + CAPTION_HEIGHT + 1 + 12 + extent.height + 14 + 23 + 12;
    int x = floor_div(width - w, 2), y = floor_div(height - h, 2);
    *box = (Rect){x, y, w, h};
    *ok = (Rect){x + floor_div(w - 75, 2), y + FRAME + CAPTION_HEIGHT + 1 + 12 + extent.height + 14, 75, 23};
}

gboolean w2k_message_ok_hit(W2kScreen *s, int width, int height, int px, int py)
{
    if (!s->message)
        return FALSE;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
    cairo_t *cr = cairo_create(surface);
    Rect box, ok;
    int text_h;
    message_box(s, cr, width, height, &box, &ok, &text_h);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return ok.x <= px && px < ok.x + ok.w && ok.y <= py && py < ok.y + ok.h;
}

/* A message box (MB_ICONERROR style without the icon) over the dialog. */
static void draw_message(W2kScreen *s, cairo_t *cr, int width, int height)
{
    Rect box, ok;
    int text_h;
    message_box(s, cr, width, height, &box, &ok, &text_h);
    window(s, cr, box.x, box.y, box.w, box.h, s->message_title, FALSE);
    Style style = STYLE;
    style.width = box.w - 24, style.wrap = TRUE;
    text_at(s, cr, s->message, box.x + 12, box.y + FRAME + CAPTION_HEIGHT + 1 + 12, style);
    int shift = s->message_pressed ? 1 : 0;
    if (s->assets->nt351) {
        classic_nt351_button(cr, ok.x, ok.y, ok.w, ok.h, FALSE);
        classic_fill(cr, CLASSIC_TEXT, ok.x + 1, ok.y + 1, ok.w - 2, ok.h - 2);
        classic_nt351_button(cr, ok.x + 1, ok.y + 1, ok.w - 2, ok.h - 2, shift);
    } else
        classic_fill(cr, CLASSIC_FACE, ok.x, ok.y, ok.w, ok.h), frame_line(cr, ok.x, ok.y, ok.w, ok.h);
    if (!s->assets->nt351)
        classic_edge(cr, ok.x + 1, ok.y + 1, ok.w - 2, ok.h - 2, shift ? &CLASSIC_SUNKEN : &CLASSIC_RAISED);
    style = STYLE;
    style.width = ok.w, style.height = ok.h, style.center = TRUE;
    text_at(s, cr, "OK", ok.x + shift, ok.y + shift, style);
    classic_focus_rect(cr, ok.x + 4, ok.y + 4, ok.w - 8, ok.h - 8);
}

cairo_surface_t *w2k_render(W2kScreen *s, int width, int height)
{
    cairo_surface_t *surface = w2k_background(width, height);
    cairo_t *cr = cairo_create(surface);
    if (s->page != W2K_NONE)
        draw_dialog(s, cr, width, height);
    if (s->message)
        draw_message(s, cr, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

/* ---- the status dialog ---------------------------------------------------------------------------- */

W2kStatus *w2k_status_new(W2kScreen *s, const char *line, int width, int height)
{
    const ResDialog *t = template_of(s, W2K_IDD_STATUS);
    int client_w = t ? muldiv(t->width, s->base_x, 4) : s->assets->banner_shutdown->width;
    int client_h = t ? muldiv(t->height, s->base_y, 8) : 2 * s->base_y;
    int band = band_of(s, W2K_SHUTDOWN), client_y = FRAME + CAPTION_HEIGHT + 1;
    int outer_w = client_w + 2 * FRAME, outer_h = client_h + band + 2 * FRAME + CAPTION_HEIGHT + 1;
    int x = floor_div(width - outer_w, 2), y = MAX(0, floor_div(height - outer_h, 3));

    W2kStatus *status = g_new0(W2kStatus, 1);
    status->base = w2k_background(width, height);
    cairo_t *cr = cairo_create(status->base);
    cairo_translate(cr, x, y);
    /* Status and Shut Down share the short banner, without the tagline. */
    window(s, cr, 0, 0, outer_w, outer_h, t ? t->caption : "", FALSE);
    draw_band(s, cr, FRAME, client_y, client_w, W2K_SHUTDOWN);
    const ResControl *c = t ? res_control(t, W2K_IDC_STATUS) : NULL;
    if (line && *line)
        text_at(s, cr, line, FRAME + (c ? muldiv(c->x, s->base_x, 4) : 12),
                client_y + band + (c ? muldiv(c->y, s->base_y, 8) : 12), STYLE);
    cairo_destroy(cr);
    cairo_surface_flush(status->base);

    int strip_h = round_even(STRIP_HEIGHT * s->base_y / 12.0);
    status->place = (Rect){x + FRAME, y + client_y + band - strip_h, client_w, strip_h};
    status->strip = cairo_image_surface_create(CAIRO_FORMAT_RGB24, client_w, strip_h);
    cr = cairo_create(status->strip);
    cairo_set_source_surface(cr, status->base, -status->place.x, -status->place.y);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(status->strip);
    return status;
}

void w2k_status_free(W2kStatus *status)
{
    if (!status)
        return;
    cairo_surface_destroy(status->base);
    cairo_surface_destroy(status->strip);
    g_free(status);
}

void w2k_status_wave(W2kStatus *status, cairo_t *cr, int x, int y, int phase)
{
    cairo_save(cr);
    cairo_set_source_surface(cr, status->strip, x + phase, y);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
    cairo_rectangle(cr, x, y, status->place.w, status->place.h);
    cairo_fill(cr);
    cairo_restore(cr);
}
