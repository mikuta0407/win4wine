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
 * - The bitmaps, icons and check boxes keep their pixels whatever the base
 *   units are; the controls follow the template of the media's language. The
 *   English logon dialog was compared with GUIdebook's screenshot of a genuine
 *   one (guidebookgallery.org, "Login screen", Windows 2000 Professional).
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
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "classic.h"
#include "pixbuf.h"

static const char *const REQUIRED[] = {"system32/msgina.dll", "fonts/tahoma.ttf", "fonts/tahomabd.ttf"};
enum { CAPTION_HEIGHT = 18, FRAME = 3 };   /* SM_CYCAPTION, SM_CXDLGFRAME (classic) */
enum { BAND_LOGON = 93, BAND_SHUTDOWN = 77, STRIP_HEIGHT = 5 };   /* banner + strip, at 96 DPI */
#define MAX_CONTROLS 32

guint8 W2K_DESKTOP[3] = {58, 110, 165};
/* HKEY_USERS\.DEFAULT's Background on XP. */
static const guint8 XP_DESKTOP[3] = {0, 78, 152};
static const guint8 LINK[3] = {0, 0, 255}, XP_LINK[3] = {0, 0, 128};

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

/* The language of msgina's logon dialog: Japanese when it has it, else its
 * first (XP media come in many). */
static guint32 msgina_language(const char *root)
{
    char *path = g_build_filename(root, "system32/msgina.dll", NULL);
    Resources *r = res_open(path);
    guint32 language = 0x409;
    g_free(path);
    if (!r)
        return language;
    GArray *found = res_languages(r, 5 /* RT_DIALOG */);
    if (found->len)
        language = g_array_index(found, guint32, 0);
    for (guint i = 0; i < found->len; i++)
        if (g_array_index(found, guint32, i) == 0x411)
            language = 0x411;
    g_array_free(found, TRUE);
    res_free(r);
    return language;
}

/* The message boxes' icons, from the user's user32.dll if it is there. */
static void message_icons(W2kAssets *a)
{
    char *path = g_build_filename(a->root, "resources/user32.dll", NULL);
    Resources *user32 = res_open(path);
    GdkPixbuf *pixbuf = user32 ? pixbuf_icon(user32, 101, 32) : NULL;   /* IDI_WARNING */
    if (pixbuf) {
        a->warning = pixbuf_surface(pixbuf);
        g_object_unref(pixbuf);
    }
    pixbuf = user32 ? pixbuf_icon(user32, 103, 32) : NULL;   /* IDI_HAND */
    if (pixbuf) {
        a->stop = pixbuf_surface(pixbuf);
        g_object_unref(pixbuf);
    }
    pixbuf = user32 ? pixbuf_icon(user32, 104, 32) : NULL;   /* IDI_ASTERISK */
    if (pixbuf) {
        a->information = pixbuf_surface(pixbuf);
        g_object_unref(pixbuf);
    }
    res_free(user32);
    g_free(path);
}

/* XP's choices in the greeter's configuration, and what they need of its files. */
static void xp_options(W2kAssets *a)
{
    char *config = NULL, *path, *theme = NULL, *problem = NULL;
    if (g_file_get_contents(WELCOME_CONFIG, &config, NULL, NULL)) {
        char *smoothing = json_value(config, "font_smoothing");
        a->smoothing = !g_strcmp0(smoothing, "cleartype") ? CAIRO_ANTIALIAS_SUBPIXEL
                     : !g_strcmp0(smoothing, "standard")  ? CAIRO_ANTIALIAS_GRAY
                                                          : CAIRO_ANTIALIAS_NONE;
        g_free(smoothing);
        theme = json_value(config, "classic_logon_theme");
        a->tracker = g_regex_match_simple("\"shutdown_event_tracker\"\\s*:\\s*true\\s*[,}]", config, 0, 0);
    }
    if (g_strcmp0(theme, "classic")) {
        path = g_build_filename(a->root, "themes/Luna/luna.msstyles", NULL);
        a->luna = luna_open(path, &problem);
        if (!a->luna)
            fprintf(stderr, "w2kdialog: %s\n", problem ? problem : "no Luna theme");
        g_free(problem);
        g_free(path);
    }
    g_free(theme);
    g_free(config);
}

static W2kAssets *open_assets(const char *root, guint32 language, gboolean xp, const char *cache, char **problem)
{
    gboolean japanese = language == 0x411;
    GString *missing = g_string_new(NULL);
    char *path;

    *problem = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(REQUIRED) + (japanese ? 1 : 0); i++) {
        const char *name = i < G_N_ELEMENTS(REQUIRED) ? REQUIRED[i] : "fonts/msgothic.ttc";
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
    a->smoothing = CAIRO_ANTIALIAS_NONE;
    a->root = g_strdup(root);
    a->language = language;
    a->xp = xp;
    if (xp)
        memcpy(W2K_DESKTOP, XP_DESKTOP, sizeof(W2K_DESKTOP));
    a->strings = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    a->icons = g_hash_table_new(g_direct_hash, g_direct_equal);
    path = g_build_filename(root, "system32/msgina.dll", NULL);
    a->msgina = res_open(path);
    g_free(path);
    path = g_build_filename(root, "system32/winlogon.exe", NULL);
    a->winlogon = g_file_test(path, G_FILE_TEST_IS_REGULAR) ? res_open(path) : NULL;
    g_free(path);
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
    /* XP was never measured on a real machine here: ask for what the screens
     * use, so that other files give the Welcome screen rather than a broken one. */
    gboolean complete = TRUE;
    if (xp) {
        static const guint32 controls[] = {W2K_IDOK, W2K_IDCANCEL, W2K_IDC_USERNAME, W2K_IDC_PASSWORD,
                                           W2K_IDC_OPTIONS, W2K_IDC_SHUTDOWN};
        for (gsize i = 0; i < G_N_ELEMENTS(controls); i++)
            complete = complete && res_control(logon, controls[i]);
        static const guint32 dialogs[] = {W2K_IDD_LOCKED, W2K_IDD_UNLOCK, W2K_IDD_SHUTDOWN, W2K_IDD_STATUS};
        for (gsize i = 0; i < G_N_ELEMENTS(dialogs); i++) {
            ResDialog *d = res_dialog(a->msgina, RES_NUMBER(dialogs[i]), a->language);
            complete = complete && d;
            if (d)
                res_dialog_free(d);
        }
    }
    res_dialog_free(logon);
    if (!complete) {
        *problem = g_strdup("system32/msgina.dll lacks a dialog or a control of the classic logon");
        return NULL;
    }
    message_icons(a);
    /* XP's banners have their tagline in the picture. */
    if (xp)
        xp_options(a);
    else
        parse_tagline(a, w2k_string(a, W2K_IDS_TAGLINE));
    return a;
}

W2kAssets *w2k_assets_open(const char *root, const char *lang, const char *cache, char **problem)
{
    return open_assets(root, !g_strcmp0(lang, "ja") ? 0x411 : 0x409, FALSE, cache, problem);
}

W2kAssets *w2k_assets_open_xp(const char *root, const char *cache, char **problem)
{
    return open_assets(root, msgina_language(root), TRUE, cache, problem);
}

/* win4wine's own lines for what the screens cannot be without, should XP's msgina keep them
 * under other numbers than Windows 2000's. */
static const char *xp_default(guint32 number)
{
    switch (number) {
    case W2K_IDS_LOGONTITLE: return "Logon";
    case W2K_IDS_WRONG: return "Wrong user name or password.";
    case W2K_IDS_LOCKED: return "Locked";
    case W2K_IDS_UNLOCK_WRONG: return "Wrong password.";
    case W2K_IDS_LOCKED_BY: case W2K_IDS_LOCKED_BY_FULL:
        return "Someone is logged on, and the screen is locked.";
    case W2K_IDS_OPTIONS_MORE: return "&More >>";
    case W2K_IDS_OPTIONS_LESS: return "&Less <<";
    case W2K_IDS_SHUTDOWN: return "Shut down";
    case W2K_IDS_RESTART: return "Restart";
    case W2K_IDS_SLEEP: return "Stand by";
    case W2K_IDS_HIBERNATE: return "Hibernate";
    default: return NULL;
    }
}

const char *w2k_string(W2kAssets *a, guint32 number)
{
    char *text = g_hash_table_lookup(a->strings, GUINT_TO_POINTER(number));
    if (!text) {
        text = res_string_in(a->msgina, number, a->language);
        if (a->xp && !*text && xp_default(number)) {
            fprintf(stderr, "w2kdialog: msgina has no string %u\n", number);
            g_free(text);
            text = g_strdup(xp_default(number));
        }
        g_hash_table_insert(a->strings, GUINT_TO_POINTER(number), text);
    }
    return text;
}

char *w2k_winlogon_string(W2kAssets *a, guint32 number)
{
    return res_string_in(a->winlogon, number, a->language);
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
    char *marker = prefix ? g_build_filename(prefix, "win2k-shell.json", NULL) : NULL;
    text = NULL;
    if (marker && g_file_get_contents(marker, &text, NULL, NULL)) {
        *root = json_value(text, "assets");
        *lang = json_value(text, "lang");
    }
    g_free(text);
    g_free(marker);
    g_free(prefix);
    if (!*root) {
        g_free(*lang);
        *lang = NULL;
        return FALSE;
    }
    return TRUE;
}

/* Icon NUMBER of msgina at SIZE pixels (its deepest image), or NULL. */
static cairo_surface_t *icon_of(W2kAssets *a, guint32 number, int size)
{
    gpointer key = GUINT_TO_POINTER(number | (guint32)size << 16);
    if (!g_hash_table_contains(a->icons, key)) {
        GdkPixbuf *pixbuf = pixbuf_icon(a->msgina, number, size);
        g_hash_table_insert(a->icons, key, pixbuf ? pixbuf_surface(pixbuf) : NULL);
        if (pixbuf)
            g_object_unref(pixbuf);
    }
    return g_hash_table_lookup(a->icons, key);
}

/* ---- text --------------------------------------------------------------------------------------- */

/* Space the glyphs by the font's hinted widths, as Windows does, not by its
 * outlines' widths rounded: those put uneven gaps inside words. */
static void hinted_widths(PangoLayout *layout)
{
    for (GSList *line = pango_layout_get_lines(layout); line; line = line->next)
        for (GSList *run = ((PangoLayoutLine *)line->data)->runs; run; run = run->next) {
            PangoGlyphItem *item = run->data;
            cairo_scaled_font_t *font =
                pango_cairo_font_get_scaled_font((PangoCairoFont *)item->item->analysis.font);
            for (int i = 0; font && i < item->glyphs->num_glyphs; i++) {
                PangoGlyphInfo *glyph = &item->glyphs->glyphs[i];
                if (glyph->glyph & PANGO_GLYPH_UNKNOWN_FLAG || !glyph->geometry.width)
                    continue;
                cairo_glyph_t one = {glyph->glyph, 0, 0};
                cairo_text_extents_t extents;
                cairo_scaled_font_glyph_extents(font, &one, 1, &extents);
                glyph->geometry.width = (int)(extents.x_advance + 0.5) * PANGO_SCALE;
            }
        }
}

/* Measured on its own, in some places with other rows. */
static gboolean japanese_2000(const W2kScreen *s)
{
    return !s->assets->xp && !strcmp(s->family, "MS UI Gothic");
}

/* The focus's dots: Windows 2000's leave the corner out (measured). */
static void focus_rect(const W2kScreen *s, cairo_t *cr, int x, int y, int w, int h)
{
    if (s->assets->xp) {
        classic_focus_rect(cr, x, y, w, h);
        return;
    }
    classic_rgb(cr, CLASSIC_TEXT);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i += j && j < h - 1 ? MAX(w - 1, 1) : 1)
            if ((i + j) & 1)
                cairo_rectangle(cr, x + i, y + j, 1, 1);
    cairo_fill(cr);
}

/* TEXT in FAMILY at PX pixels (the dialog font by default), with "&" as classic_layout has it. XP's is
 * smoothed, and hides the underlines until Alt is used. */
static PangoLayout *layout_of(W2kScreen *s, cairo_t *cr, const char *text, gboolean bold, const char *family, int px)
{
    PangoLayout *layout = classic_layout(cr, text, bold, family ? family : s->family, px ? px : s->px);
    if (japanese_2000(s))
        return layout;
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, s->assets->xp ? s->assets->smoothing : CAIRO_ANTIALIAS_NONE);
    if (s->assets->xp && s->assets->smoothing == CAIRO_ANTIALIAS_SUBPIXEL)
        cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_RGB);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_ON);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_FULL);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    pango_layout_context_changed(layout);
    if (s->assets->xp)
        pango_layout_set_attributes(layout, NULL);
    hinted_widths(layout);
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

/* tmHeight of the dialog font at PX pixels (0: its own size): its file's usWinAscent + usWinDescent. */
static int font_height(W2kScreen *s, int px)
{
    px = px ? px : s->px;
    gboolean gothic = !strcmp(s->family, "MS UI Gothic");
    char *path = g_build_filename(s->assets->root, gothic ? "fonts/msgothic.ttc" : "fonts/tahoma.ttf", NULL);
    char *contents = NULL;
    gsize size;
    int height = px;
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
            height = round_even(BE16(os2 + 74) * px / units) + round_even(BE16(os2 + 76) * px / units);
        }
    }
#undef BE16
#undef BE32
    g_free(contents);
    g_free(path);
    return height;
}

typedef struct {
    const guint8 *color;   /* NULL: the text's */
    gboolean bold, center, wrap;
    int width, height;     /* -1: none */
    int px;                /* the font's size; 0: the dialog's */
} Style;
#define STYLE ((Style){NULL, FALSE, FALSE, FALSE, -1, -1, 0})

/* Draw TEXT; its width. */
static int text_at(W2kScreen *s, cairo_t *cr, const char *text, int x, int y, Style style)
{
    PangoLayout *layout = layout_of(s, cr, text, style.bold, NULL, style.px);
    PangoRectangle extent;
    if (style.wrap && style.width > 0) {
        pango_layout_set_width(layout, style.width * PANGO_SCALE);
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
        if (!japanese_2000(s)) {
            /* Lines the font's height apart, as GDI has them (Japanese Windows 2000's keep the rows measured
             * for them); the new layout needs its widths again. */
            pango_layout_line_get_pixel_extents(pango_layout_get_line_readonly(layout, 0), NULL, &extent);
            pango_layout_set_spacing(layout, (font_height(s, style.px) - extent.height) * PANGO_SCALE);
            hinted_widths(layout);
        }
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
        dialog = res_dialog(s->assets->msgina, RES_NUMBER(number), s->assets->language);
        g_hash_table_insert(templates, key, dialog);
    }
    return dialog;
}

static guint32 dialog_number(W2kPage page)
{
    static const guint32 numbers[] = {0, W2K_IDD_WELCOME, W2K_IDD_LOGON, W2K_IDD_SHUTDOWN, W2K_IDD_LOCKED,
                                      W2K_IDD_UNLOCK, W2K_IDD_SECURITY, W2K_IDD_LOGOFF, W2K_IDD_PASSWORD,
                                      W2K_IDD_HELP};
    return numbers[page];
}

static int secret_fields(const ResDialog *t)
{
    int count = 0;
    for (int i = 0; t && i < t->count; i++)
        count += !g_ascii_strcasecmp(t->controls[i].kind, "edit") && (t->controls[i].style & 0x20);   /* ES_PASSWORD */
    return count;
}

/* Change Password is the dialog with three password fields: 1700, or looked for. */
static const ResDialog *password_template(W2kScreen *s)
{
    static guint32 number;
    if (!number) {
        number = W2K_IDD_PASSWORD;
        for (guint32 n = 1000; secret_fields(template_of(s, number)) != 3 && n < 3000; n++)
            number = n;
    }
    const ResDialog *t = template_of(s, number);
    return secret_fields(t) == 3 ? t : NULL;
}

gboolean w2k_has_password_page(W2kScreen *s)
{
    return password_template(s) != NULL;
}

static const ResDialog *page_template(W2kScreen *s)
{
    return s->page == W2K_NONE ? NULL
           : s->page == W2K_PASSWORD ? password_template(s) : template_of(s, dialog_number(s->page));
}

W2kScreen *w2k_screen_new(W2kAssets *assets, const char *user, const char *domain)
{
    W2kScreen *s = g_new0(W2kScreen, 1);
    s->assets = assets;
    s->page = W2K_WELCOME;
    s->user = g_string_new(user ? user : "");
    s->password = g_string_new(NULL);
    for (int i = 0; i < 3; i++)
        s->change[i] = g_string_new(NULL);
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
    s->family = gothic ? "MS UI Gothic" : "Tahoma";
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
        s->base_y = font_height(s, 0);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    }
    return s;
}

/* One of XP's sounds, from the user's files. The greeter has no Wine, so a
 * Linux player plays it: the sound server's, or ALSA's without one. */
static void message_sound(const W2kAssets *assets, const char *name)
{
    char *path = g_build_filename(assets->root, "media", name, NULL);
    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
        char *argv[] = {"/bin/sh", "-c",
                        "paplay \"$1\" || pw-play \"$1\" || aplay -q \"$1\"", "sh", path, NULL};
        g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      NULL, NULL, NULL, NULL);
    }
    g_free(path);
}

static void show_message(W2kScreen *s, const char *title, const char *text, W2kMessage kind)
{
    s->message_moved.w = 0;
    s->drag = 0;
    g_free(s->message_title);
    g_free(s->message);
    s->message_title = text ? g_strdup(title ? title : "") : NULL;
    s->message = g_strdup(text);
    s->message_pressed = FALSE;
    s->message_kind = kind;
    if (text && s->assets->xp)
        message_sound(s->assets, kind == W2K_MESSAGE_STOP ? "Windows XP Critical Stop.wav"
                      : kind == W2K_MESSAGE_INFORMATION   ? "Windows XP Error.wav"
                                                          : "Windows XP Exclamation.wav");
}

void w2k_set_message(W2kScreen *s, const char *title, const char *text)
{
    show_message(s, title, text, W2K_MESSAGE_WARNING);
}

void w2k_set_information(W2kScreen *s, const char *title, const char *text)
{
    show_message(s, title, text, W2K_MESSAGE_INFORMATION);
}

void w2k_set_stop(W2kScreen *s, const char *title, const char *text)
{
    show_message(s, title, text, W2K_MESSAGE_STOP);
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

typedef enum { K_TEXT, K_ICON, K_EDIT, K_BUTTON, K_CHECK, K_COMBO, K_GROUP, K_LINK, K_NOTE, K_ANIMATION } Kind;

typedef struct {
    Kind kind;
    const char *text;
    guint32 icon, id, style;
    Rect r;                 /* from the client area's corner */
    gboolean disabled, wrap, bold;
    int px;                 /* the text's size; 0: the dialog's */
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

static gboolean logon_family(W2kPage page)
{
    return page == W2K_WELCOME || page == W2K_LOGON || page == W2K_LOCKED || page == W2K_UNLOCK;
}

/* Whether PAGE has the higher banner: XP's lock dialogs have the other. */
static gboolean high_banner(W2kScreen *s, W2kPage page)
{
    return s->assets->xp ? page == W2K_WELCOME || page == W2K_LOGON : logon_family(page);
}

static int band_of(W2kScreen *s, W2kPage page)
{
    gboolean logon = logon_family(page);
    if (!logon && page != W2K_SHUTDOWN && page != W2K_SECURITY && page != W2K_PASSWORD)
        return 0;
    /* Windows 2000's banners give 93 and 77; XP's may be of another height. */
    if (s->assets->xp) {
        const Bitmap *banner = high_banner(s, page) ? s->assets->banner_logon : s->assets->banner_shutdown;
        return banner->height + STRIP_HEIGHT;
    }
    return logon ? BAND_LOGON : BAND_SHUTDOWN;
}

static Control *add(Layout *l, Kind kind, const char *text, guint32 id, Rect r, guint32 style)
{
    if (l->count >= MAX_CONTROLS)
        return &l->c[MAX_CONTROLS - 1];
    Control *c = &l->c[l->count++];
    *c = (Control){kind, text ? text : "", 0, id, style, r, FALSE, FALSE, FALSE, 0};
    return c;
}

/* A template control's kind. */
static Kind kind_of(const ResControl *c)
{
    if (!g_ascii_strcasecmp(c->kind, "button")) {
        guint32 type = c->style & 0xf;
        return type == 7 ? K_GROUP : type == 2 || type == 3 || type == 5 || type == 6 ? K_CHECK : K_BUTTON;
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
                  ((s->page == W2K_WELCOME && rc->y == 34) || c->id == W2K_IDC_DESCRIPTION ||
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

/* The line that asks for the keys: its text, its size from a string, in the middle of its place. */
static void cad_line(W2kScreen *s, Control *c)
{
    int points = atoi(w2k_string(s->assets, W2K_IDS_CAD_POINTS));
    c->text = w2k_string(s->assets, W2K_IDS_CAD);
    c->px = points > 0 ? round_even(points * 96 / 72.0 * s->base_y / 13) : 0;
    c->r.y += floor_div(c->r.h - font_height(s, c->px), 2);
}

static void welcome_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    template_controls(s, l, t);
    const ResControl *first = res_control(t, 2407), *keyboard = res_control(t, 2408);
    int left = muldiv(first ? first->x : 7, s->base_x, 4), kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (c.id == 2407)
            continue;   /* the smart-card reader's picture: shown only with a reader */
        if (c.id == 2408) {
            /* The keyboard icon at its 32 pixels, in the first icon static's place. */
            c.icon = W2K_IDI_KEYBOARD;
            c.r = (Rect){left, l->band + muldiv(first ? first->y : 7, s->base_y, 8), 32, 32};
        } else if (c.id == 2409) {
            /* A placeholder that msgina fills with string 1810, beside the icon and centred on it. */
            if (japanese_2000(s)) {
                c.text = w2k_string(s->assets, W2K_IDS_CAD);
                c.r = (Rect){left + 47, l->band + 20, l->client_w - 2 * left - 47, 30};
            } else {
                /* It moves left with the icon. */
                c.r.x -= first && keyboard ? muldiv(keyboard->x, s->base_x, 4) - left : 0;
                cad_line(s, &c);
            }
        }
        l->c[kept++] = c;
    }
    l->count = kept;
}

/* XP's template holds Computer Locked's controls too, in a group above the welcome dialog's own;
 * msgina hides them and both groups, and moves the rest up by the locked group's height. Without a
 * smart-card reader the keyboard and its line move left to the reader's place. All as measured on a
 * screenshot of XP Professional at 96 DPI. */
static void xp_welcome_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    const ResControl *locked = res_control(t, W2K_IDC_LOCKED_GROUP), *reader = res_control(t, W2K_IDC_READER),
                     *keyboard = res_control(t, W2K_IDC_KEYBOARD);
    int lift = locked ? muldiv(locked->y + locked->height, s->base_y, 8) : 0;
    int left = reader && keyboard ? muldiv(keyboard->x, s->base_x, 4) - muldiv(reader->x, s->base_x, 4) : 0;
    template_controls(s, l, t);
    l->client_h -= lift;
    int kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (c.id == W2K_IDC_READER || c.id == W2K_IDC_WELCOME_GROUP || c.r.y < l->band + lift)
            continue;
        c.r.y -= lift;
        if (c.id == W2K_IDC_KEYBOARD)
            c.r.x -= left, c.icon = W2K_IDI_KEYBOARD;
        else if (c.id == W2K_IDC_CAD) {
            c.r.x -= left;
            cad_line(s, &c);
        } else if (c.kind == K_TEXT)
            c.wrap = TRUE;   /* why the keys are asked for: two lines */
        l->c[kept++] = c;
    }
    l->count = kept;
}

static void logon_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    /* The controls keep their template places, moved up by the rows that are not
     * shown. Measured: the legal notice's row is its bottom edge, the domain's
     * and the dial-up's are the control's height and 8 pixels. */
    const ResControl *rc, *dialup = res_control(t, W2K_IDC_DIALUP);
    int up = 0, check_h = dialup ? muldiv(dialup->height, s->base_y, 8) : 0;
    if ((rc = res_control(t, W2K_IDC_LEGAL)))
        up = muldiv(rc->y, s->base_y, 8) + muldiv(rc->height, s->base_y, 8);
    int fields = l->band - up;
    gboolean gothic = !strcmp(s->family, "MS UI Gothic");
    static const guint32 rows[2][2] = {{1506, W2K_IDC_USERNAME}, {1507, W2K_IDC_PASSWORD}};
    for (int i = 0; i < 2; i++) {
        const ResControl *label = res_control(t, rows[i][0]), *field = res_control(t, rows[i][1]);
        if (label) {
            Control *c = add(l, K_TEXT, label->label, rows[i][0],
                             du(s, label->x, label->y, label->width, label->height, fields), 0);
            if (gothic)
                c->r.x++, c->r.y--;   /* measured */
        }
        if (field)
            add(l, K_EDIT, "", rows[i][1], du(s, field->x, field->y, field->width, field->height, fields), 0);
    }
    up += s->base_y + 8 + 8;   /* the domain's closed combo box */
    if (s->expanded && dialup)
        add(l, K_CHECK, dialup->label, W2K_IDC_DIALUP,
            du(s, dialup->x, dialup->y, dialup->width, dialup->height, l->band - up), 0);
    if (!s->expanded)
        up += check_h + (gothic ? 8 : 10);   /* measured */
    l->client_h -= up;
    /* OK, Cancel, Shut Down, Options: the template's row */
    static const guint32 row[4] = {W2K_IDOK, W2K_IDCANCEL, W2K_IDC_SHUTDOWN, W2K_IDC_OPTIONS};
    int slots[4][2] = {{0}};
    Control *buttons[4];
    int count = 0;
    for (int i = 0; i < 4; i++) {
        if (!(rc = res_control(t, row[i])))
            continue;
        slots[i][0] = rc->x, slots[i][1] = rc->width;
        if (row[i] == W2K_IDC_SHUTDOWN && !s->expanded)
            continue;
        Control *button = add(l, K_BUTTON, rc->label, row[i],
                              du(s, rc->x, rc->y, rc->width, rc->height, l->band - up), rc->style);
        if (row[i] == W2K_IDC_OPTIONS)
            button->text = w2k_string(s->assets, s->expanded ? W2K_IDS_OPTIONS_LESS : W2K_IDS_OPTIONS_MORE);
        if (row[i] == W2K_IDCANCEL)
            button->disabled = !s->can_cancel;   /* msgina's logon dialog: Escape is inert too */
        buttons[count++] = button;
    }
    right_slots(s, buttons, count, (const int (*)[2])slots, 4, 0);
}

/* The static left of FIELD in the template: its label. */
static const ResControl *label_beside(const ResDialog *t, const ResControl *field)
{
    const ResControl *best = NULL;
    for (int i = 0; i < t->count; i++) {
        const ResControl *c = &t->controls[i];
        if (g_ascii_strcasecmp(c->kind, "static") || c->label_is_number || !*c->label || c->x >= field->x ||
            ABS(c->y - field->y) > 8)
            continue;
        if (!best || ABS(c->y - field->y) < ABS(best->y - field->y))
            best = c;
    }
    return best;
}

enum { XP_DOMAIN_ROW = 18, XP_DIALUP_ROW = 16 };   /* dialog units, measured */

/* XP's logon dialog, as measured on a stand-alone XP Professional: the template without what such a computer
 * has no use for (Unlock Computer's controls, the legal notice, the domain, the dial-up connection), whose
 * rows' heights it loses. open_assets has checked for the fields and the buttons. */
static void xp_logon_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    const ResControl *user = res_control(t, W2K_IDC_USERNAME), *password = res_control(t, W2K_IDC_PASSWORD),
                     *legal = res_control(t, W2K_IDC_LEGAL),
                     *group = res_control(t, W2K_IDC_UNLOCK_GROUP);
    int above = legal && group ? muldiv(group->height, s->base_y, 8) + muldiv(legal->height, s->base_y, 8)
                               : muldiv(user->y - 12, s->base_y, 8);
    int below = muldiv(XP_DOMAIN_ROW, s->base_y, 8) + muldiv(XP_DIALUP_ROW, s->base_y, 8);
    const ResControl *fields[2] = {user, password};
    for (int i = 0; i < 2; i++) {
        const ResControl *field = fields[i], *label = label_beside(t, field);
        if (label)
            add(l, K_TEXT, label->label, label->id & 0xffff,
                du(s, label->x, label->y, label->width, label->height, l->band - above), 0);
        add(l, K_EDIT, "", field->id & 0xffff, du(s, field->x, field->y, field->width, field->height, l->band - above),
            field->style);
    }
    static const guint32 numbers[] = {W2K_IDOK, W2K_IDCANCEL, W2K_IDC_SHUTDOWN, W2K_IDC_OPTIONS};
    int right = 0;
    Control *buttons[4];
    int count = 0;
    for (gsize i = 0; i < G_N_ELEMENTS(numbers); i++) {
        const ResControl *rc = res_control(t, numbers[i]);
        right = MAX(right, rc->x + rc->width);
        if (numbers[i] == W2K_IDC_SHUTDOWN && !s->expanded)
            continue;
        buttons[count] = add(l, K_BUTTON, rc->label, numbers[i], du(s, rc->x, rc->y, rc->width, rc->height,
                             l->band - above - below), rc->style);
        if (numbers[i] == W2K_IDC_OPTIONS)
            buttons[count]->text = w2k_string(s->assets, s->expanded ? W2K_IDS_OPTIONS_LESS : W2K_IDS_OPTIONS_MORE);
        if (numbers[i] == W2K_IDCANCEL)
            buttons[count]->disabled = !s->can_cancel;
        count++;
    }
    /* Right-aligned, the template's distance apart. */
    int x = muldiv(right, s->base_x, 4), gap = muldiv(4, s->base_x, 4);
    for (int i = count - 1; i >= 0; i--) {
        x -= buttons[i]->r.w;
        buttons[i]->r.x = x;
        x -= gap;
    }
    l->client_h -= above + below;
}

/* Shut Down's and Unlock Computer's rows: OK, Cancel, Help (or Options). */
static const int ROW[3][2] = {{109, 50}, {163, 50}, {217, 50}};

/* The Shutdown Event Tracker: the group below the choice and what is in it.
 * Shown, its long lines wrap; else it goes, and the buttons move up into its place. */
static void event_tracker(W2kScreen *s, Layout *l)
{
    int top = -1;
    for (int i = 0; i < l->count; i++)
        if (l->c[i].kind == K_GROUP && (top < 0 || l->c[i].r.y < top))
            top = l->c[i].r.y;
    if (top < 0)
        return;
    if (s->assets->tracker) {
        for (int i = 0; i < l->count; i++) {
            Control *c = &l->c[i];
            if (c->r.y > top && c->kind == K_TEXT && c->r.x + c->r.w > l->client_w - 8)
                c->r.w = l->client_w - 16 - c->r.x, c->r.h *= 2, c->wrap = TRUE;
        }
        return;
    }
    int kept = 0, buttons = -1;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        gboolean closing = c.kind == K_BUTTON && (c.id == W2K_IDOK || c.id == W2K_IDCANCEL);
        if (closing)
            buttons = c.r.y;
        if (c.r.y < top || closing)
            l->c[kept++] = c;
    }
    l->count = kept;
    if (buttons <= top)
        return;
    for (int i = 0; i < l->count; i++)
        if (l->c[i].r.y == buttons)
            l->c[i].r.y = top;
    l->client_h -= buttons - top;
}

static void shutdown_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    template_controls(s, l, t);
    if (s->assets->xp)
        event_tracker(s, l);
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
    right_slots(s, buttons, count, ROW, 3, s->assets->xp ? 0 : 1);
    *l = sorted;
}

static void unlock_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    /* Inferred: folded as the logon dialog, without the domain row and Options. */
    const ResControl *password = res_control(t, W2K_IDC_UNLOCK_PASSWORD),
                     *domain = res_control(t, W2K_IDC_UNLOCK_DOMAIN);
    int fold = !password || !domain ? 0 : s->assets->xp ? XP_DOMAIN_ROW : domain->y - password->y;
    template_controls(s, l, t);
    Control *buttons[3];
    int count = 0, kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (c.id == W2K_IDC_UNLOCK_DOMAIN || c.id == W2K_IDC_UNLOCK_DOMAIN_LABEL || c.id == W2K_IDC_UNLOCK_OPTIONS ||
            c.id == W2K_IDC_SMARTCARD)
            continue;
        if (c.id == W2K_IDC_UNLOCK_ICON)
            c.icon = W2K_IDI_LOCK;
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
    right_slots(s, buttons, count, ROW, 3, s->assets->xp ? 0 : 1);
    l->client_h -= muldiv(fold, s->base_y, 8);
}

/* Change Password: the user's name, the computer, and the three passwords, told
 * apart by their order from the top; OK and Cancel. */
static void password_layout(W2kScreen *s, Layout *l, const ResDialog *t)
{
    template_controls(s, l, t);
    int kept = 0;
    for (int i = 0; i < l->count; i++) {
        Control c = l->c[i];
        if (c.kind == K_BUTTON && c.id != W2K_IDOK && c.id != W2K_IDCANCEL)
            continue;
        l->c[kept++] = c;
    }
    l->count = kept;
    /* Stable order from the top: insertion sort. */
    for (int i = 1; i < l->count; i++)
        for (int j = i; j > 0 && l->c[j].r.y < l->c[j - 1].r.y; j--) {
            Control c = l->c[j];
            l->c[j] = l->c[j - 1];
            l->c[j - 1] = c;
        }
    int secrets = 0, others = 0;
    for (int i = 0; i < l->count; i++) {
        Control *c = &l->c[i];
        if (c->kind == K_EDIT && (c->style & 0x20) && secrets < 3)
            c->id = W2K_IDC_OLD_PASSWORD + secrets++;
        else if (c->kind == K_EDIT || c->kind == K_COMBO) {
            if (others++ == 0)
                c->kind = K_EDIT, c->id = W2K_IDC_USERNAME;
            else
                c->id = W2K_IDC_DOMAIN;
            c->disabled = TRUE;
        }
    }
}

static void layout(W2kScreen *s, Layout *l)
{
    memset(l, 0, sizeof(*l));
    const ResDialog *t = page_template(s);
    if (!t)
        return;
    l->band = band_of(s, s->page);
    l->client_w = muldiv(t->width, s->base_x, 4);
    l->client_h = l->band + muldiv(t->height, s->base_y, 8);
    switch (s->page) {
    case W2K_WELCOME:
        if (s->assets->xp)
            xp_welcome_layout(s, l, t);
        else
            welcome_layout(s, l, t);
        break;
    case W2K_LOGON:
        if (s->assets->xp)
            xp_logon_layout(s, l, t);
        else
            logon_layout(s, l, t);
        break;
    case W2K_SHUTDOWN:
        shutdown_layout(s, l, t);
        break;
    case W2K_UNLOCK:
        unlock_layout(s, l, t);
        break;
    case W2K_PASSWORD:
        password_layout(s, l, t);
        break;
    case W2K_HELP:
        template_controls(s, l, t);
        for (int i = 0; i < l->count; i++) {
            Control *c = &l->c[i];
            if (c->id == W2K_IDC_HELP_TEXT)
                c->kind = K_NOTE, c->text = w2k_string(s->assets, W2K_IDS_HELP);
            else if (c->id == W2K_IDC_HELP_ANIMATION)
                c->kind = K_ANIMATION;
            else if (c->kind == K_TEXT)   /* the title and the keys' names (measured) */
                c->bold = TRUE, c->px = muldiv(13, s->base_y, 13);
        }
        break;
    default:
        template_controls(s, l, t);
        for (int i = 0; i < l->count; i++) {
            Control *c = &l->c[i];
            if (c->id == W2K_IDC_LOCKED_ICON)
                c->icon = W2K_IDI_LOCK;
            else if (c->id == W2K_IDC_LOCKED_MESSAGE)
                c->text = s->lock_message;
            else if (c->id == W2K_IDC_LOGON_NAME)
                c->text = s->logon_name;
            else if (c->id == W2K_IDC_LOGON_DATE)
                c->text = s->logon_date;
        }
    }
    /* Without Ctrl+Alt+Delete, unlocking has nowhere to cancel to. */
    if (s->no_cancel && s->page == W2K_UNLOCK)
        for (int i = 0; i < l->count; i++)
            if (l->c[i].id == W2K_IDCANCEL)
                l->c[i].disabled = TRUE;
    if (s->authenticating)
        for (int i = 0; i < l->count; i++)
            l->c[i].disabled = TRUE;
}

/* From the frame's inside to the client area: the caption, and Luna's is XP's 26 pixels. */
static int caption_of(W2kScreen *s)
{
    return s->assets->luna ? 26 : CAPTION_HEIGHT + 1;
}

/* msgina places its logon dialog before it takes away the rows that are not shown: their height, as measured,
 * with the dialog's OUTER_H now. On XP those that this computer has no use for count too, and the unlock
 * dialog's; on Windows 2000 the logon dialog stays at the same top with and without Options. */
static int hidden_rows(W2kScreen *s, int outer_h)
{
    if (s->page != W2K_LOGON && (s->page != W2K_UNLOCK || !s->assets->xp))
        return 0;
    if (s->page == W2K_UNLOCK)
        return muldiv(30, s->base_y, 13);
    Layout l;
    gboolean expanded = s->expanded;
    s->expanded = TRUE;
    layout(s, &l);
    s->expanded = expanded;
    int hidden = l.client_h + 2 * FRAME + caption_of(s) - outer_h;
    return s->assets->xp ? hidden + muldiv(74, s->base_y, 13) : hidden;
}

/* Where the dialog was dragged to; w: whether it was. */
static Rect *moved_of(W2kScreen *s)
{
    static Rect none;
    none = (Rect){0, 0, 0, 0};
    return s->under != W2K_NONE ? &s->over_moved : s->moved_page == s->page ? &s->moved : &none;
}

void w2k_turn_to(W2kScreen *s, W2kPage page, guint32 focus)
{
    /* The logon dialog stays where the welcome dialog was dragged to; every other one opens at its own place. */
    if (s->page == W2K_WELCOME && page == W2K_LOGON && s->moved_page == W2K_WELCOME)
        s->moved_page = W2K_LOGON;
    else
        s->moved.w = 0;
    s->from = s->page;
    s->page = page, s->under = W2K_NONE;
    s->pressed = s->hot = 0;
    w2k_set_focus(s, focus);
}

void w2k_open_over(W2kScreen *s, W2kPage page, guint32 focus)
{
    s->over_moved.w = 0;
    s->under = s->page;
    s->page = page;
    s->pressed = s->hot = 0;
    w2k_set_focus(s, focus);
}

void w2k_close_over(W2kScreen *s, guint32 focus)
{
    s->page = s->under, s->under = W2K_NONE;
    s->pressed = s->hot = 0;
    w2k_set_focus(s, focus);
}

void w2k_geometry(W2kScreen *s, int width, int height, Rect *outer, int *client_x, int *client_y)
{
    Layout l;
    layout(s, &l);
    int outer_w = l.client_w + 2 * FRAME, outer_h = l.client_h + 2 * FRAME + caption_of(s);
    /* A winlogon dialog sits one third down the free space. */
    int x = floor_div(width - outer_w, 2), y = MAX(0, floor_div(height - outer_h - hidden_rows(s, outer_h), 3));
    const Rect *moved = moved_of(s);
    if (moved->w)
        x = moved->x, y = moved->y;
    else if (s->page == W2K_HELP || (s->page == W2K_LOGON && s->from == W2K_WELCOME)) {
        /* The logon dialog comes where the welcome dialog was; the help beside that (measured). */
        W2kPage page = s->page, under = s->under;
        Rect welcome;
        s->page = W2K_WELCOME, s->under = W2K_NONE;
        w2k_geometry(s, width, height, &welcome, NULL, NULL);
        s->page = page, s->under = under;
        x = welcome.x + (page == W2K_HELP ? muldiv(70, s->base_x, 6) : 0);
        y = welcome.y + (page == W2K_HELP ? muldiv(20, s->base_y, 13) : 0);
    }
    if (outer)
        *outer = (Rect){x, y, outer_w, outer_h};
    if (client_x)
        *client_x = x + FRAME;
    if (client_y)
        *client_y = y + FRAME + caption_of(s);
}

/* Whether a window at R is held by its title bar at the point. Measured: of a classic window the frame round
 * the caption does not count, of Luna's it does. */
static gboolean on_caption(W2kScreen *s, Rect r, int x, int y)
{
    int frame = s->assets->luna ? 0 : FRAME;
    return r.x + frame <= x && x < r.x + r.w - frame && r.y + frame <= y && y < r.y + FRAME + caption_of(s);
}

static gboolean focusable(const Control *c)
{
    return !c->disabled && (c->kind == K_EDIT || c->kind == K_BUTTON || c->kind == K_COMBO || c->kind == K_CHECK ||
                            c->id == W2K_IDC_HELP_LINK);
}

/* Shut Down and Log Off; not Change Password (seen on XP SP3). */
static gboolean has_close(const W2kScreen *s)
{
    return s->page == W2K_SHUTDOWN || s->page == W2K_HELP || s->page == W2K_LOGOFF;
}

static Rect close_rect(W2kScreen *s, Rect outer)
{
    return s->assets->luna ? (Rect){outer.x + outer.w - FRAME - 23, outer.y + 5, 21, 21}
                           : (Rect){outer.x + outer.w - FRAME - 18, outer.y + FRAME + 2, 16, 14};
}

guint32 w2k_hit(W2kScreen *s, int width, int height, int px, int py)
{
    Layout l;
    Rect outer;
    int cx, cy;
    layout(s, &l);
    w2k_geometry(s, width, height, &outer, &cx, &cy);
    Rect x = close_rect(s, outer);
    if (has_close(s) && x.x <= px && px < x.x + x.w && x.y <= py && py < x.y + x.h)
        return W2K_IDCANCEL;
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
        if (focusable(&l.c[i]))
            ids[count++] = l.c[i].id;
    return count;
}

gboolean w2k_open_help(W2kScreen *s)
{
    gsize size;
    if (!template_of(s, W2K_IDD_HELP))
        return FALSE;
    if (!s->assets->help) {
        const guint8 *data = res_find_in(s->assets->msgina, RES_TEXT("AVI"), RES_NUMBER(W2K_IDR_HELP_ANIMATION),
                                         s->assets->language, &size);
        s->assets->help = data ? rle_avi_read(data, size) : NULL;
    }
    w2k_open_over(s, W2K_HELP, W2K_IDOK);
    s->help_since = g_get_monotonic_time();
    return TRUE;
}

static int help_frame_ms(const W2kScreen *s)
{
    return s->assets->help ? s->assets->help->frame_ms : 1000;
}

int w2k_help_wait(const W2kScreen *s)
{
    gint64 passed = (g_get_monotonic_time() - s->help_since) / 1000;
    return help_frame_ms(s) - (int)(passed % help_frame_ms(s));
}

int w2k_message_ok_hit(W2kScreen *s, int width, int height, int x, int y);

gboolean w2k_hover(W2kScreen *s, int width, int height, int x, int y)
{
    if (!s->assets->luna)
        return FALSE;   /* the classic scheme lights nothing */
    int over_ok = !s->message ? 0 : w2k_message_ok_hit(s, width, height, x, y);
    guint32 hot = s->message ? 0 : w2k_hit(s, width, height, x, y);
    if (hot == s->hot && over_ok == s->message_hot)
        return FALSE;
    s->hot = hot, s->message_hot = over_ok;
    return TRUE;
}

guint32 w2k_mnemonic(W2kScreen *s, gunichar character)
{
    Layout l;
    layout(s, &l);
    for (int i = 0; i < l.count; i++) {
        const Control *c = &l.c[i];
        const char *amp = strchr(c->text, '&');
        if ((c->kind == K_BUTTON || c->kind == K_CHECK) && !c->disabled && amp && amp[1] && amp[1] != '&' &&
            g_unichar_tolower(g_utf8_get_char(amp + 1)) == g_unichar_tolower(character))
            return c->id;
    }
    return 0;
}

static char *field_text(W2kScreen *s, guint32 id);
static int place_of(PangoLayout *text, int at);
static void message_box(W2kScreen *s, cairo_t *cr, int width, int height, Rect *box, Rect *ok, int *text_h);

/* ---- the text fields, and dragging ---------------------------------------------------------------- */

static GString *field_of(W2kScreen *s, guint32 id)
{
    if (id == W2K_IDC_USERNAME || id == W2K_IDC_UNLOCK_USERNAME)
        return s->user;
    if (id == W2K_IDC_PASSWORD || id == W2K_IDC_UNLOCK_PASSWORD)
        return s->password;
    return id >= W2K_IDC_OLD_PASSWORD && id <= W2K_IDC_CONFIRM_PASSWORD ? s->change[id - W2K_IDC_OLD_PASSWORD] : NULL;
}

static gboolean secret_field(guint32 id)
{
    return id != W2K_IDC_USERNAME && id != W2K_IDC_UNLOCK_USERNAME;
}

GString *w2k_field(W2kScreen *s)
{
    gboolean fields = s->page == W2K_LOGON || s->page == W2K_UNLOCK || s->page == W2K_PASSWORD;
    return fields && !s->authenticating ? field_of(s, s->focus) : NULL;
}

/* The caret and the selection are those of the field with the focus: one that got it otherwise
 * than by a click has all its text selected. */
static void own_edit(W2kScreen *s)
{
    GString *text = field_of(s, s->focus);
    if (s->edit_field == s->focus || !text)
        return;
    s->edit_field = s->focus;
    s->edit_scroll = 0;
    text_edit_forget(&s->edit);
    text_edit_select_all(&s->edit, text);
}

void w2k_set_focus(W2kScreen *s, guint32 id)
{
    s->focus = id;
    s->edit_field = 0;
    s->caret = TRUE;
    own_edit(s);
}

gboolean w2k_edit_key(W2kScreen *s, const char *name, gunichar character, gboolean ctrl, gboolean shift)
{
    GString *text = w2k_field(s);
    if (!text)
        return FALSE;
    own_edit(s);
    s->caret = TRUE;
    return text_edit_key(&s->edit, text, name, character, ctrl, shift, 127, secret_field(s->focus));
}

/* From a field's border to its text (measured for both fonts of Windows 2000). */
static int text_inset(W2kScreen *s)
{
    return s->assets->xp || strcmp(s->family, "MS UI Gothic") ? 6 : 4;
}

/* The character of the field with the focus that the point is before: the nearest gap. */
static int character_at(W2kScreen *s, int width, int height, int px)
{
    Layout l;
    int cx, cy, at = 0;
    layout(s, &l);
    w2k_geometry(s, width, height, NULL, &cx, &cy);
    for (int i = 0; i < l.count; i++)
        if (l.c[i].id == s->focus)
            px -= cx + l.c[i].r.x + text_inset(s) - s->edit_scroll;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
    cairo_t *cr = cairo_create(surface);
    char *value = field_text(s, s->focus);
    PangoLayout *text = layout_of(s, cr, value, FALSE, NULL, 0);
    int n = (int)g_utf8_strlen(pango_layout_get_text(text), -1);
    while (at < n && (place_of(text, at) + place_of(text, at + 1)) / 2 < px)
        at++;
    g_object_unref(text);
    g_free(value);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return at;
}

/* The message box's outer rectangle. */
Rect w2k_message_rect(W2kScreen *s, int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
    cairo_t *cr = cairo_create(surface);
    Rect box, ok;
    int text_h;
    message_box(s, cr, width, height, &box, &ok, &text_h);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return box;
}

gboolean w2k_pointer_press(W2kScreen *s, int width, int height, int x, int y, gboolean shift)
{
    Rect outer;
    if (s->page == W2K_NONE)
        return FALSE;
    if (s->message)
        outer = w2k_message_rect(s, width, height);
    else
        w2k_geometry(s, width, height, &outer, NULL, NULL);
    /* Shut Down stays where it is, on Windows 2000 and XP (measured). */
    if ((s->message || s->page != W2K_SHUTDOWN) && on_caption(s, outer, x, y) &&
        !(s->message ? (guint32)w2k_message_ok_hit(s, width, height, x, y) : w2k_hit(s, width, height, x, y))) {
        s->drag = s->message ? 2 : 1;
        s->drag_x = x - outer.x, s->drag_y = y - outer.y;
        return TRUE;
    }
    guint32 target = s->message ? 0 : w2k_hit(s, width, height, x, y);
    if (!target || !field_of(s, target))
        return FALSE;
    /* Windows' double click: half a second, 4 pixels. */
    gint64 now = g_get_monotonic_time();
    gboolean again = s->focus == target && now - s->clicked < 500000 && ABS(x - s->click_x) <= 2 &&
                     ABS(y - s->click_y) <= 2;
    s->clicks = again ? s->clicks + 1 : 1;
    s->clicked = now, s->click_x = x, s->click_y = y;
    if (s->focus != target) {
        w2k_set_focus(s, target);
        shift = FALSE;
    }
    own_edit(s);
    text_edit_press(&s->edit, field_of(s, target), character_at(s, width, height, x), shift, s->clicks,
                    secret_field(target));
    s->caret = TRUE;
    return TRUE;
}

gboolean w2k_pointer_move(W2kScreen *s, int width, int height, int x, int y)
{
    if (s->drag) {
        Rect to = {x - s->drag_x, y - s->drag_y, 1, 1};
        if (s->drag == 2 && s->message)
            s->message_moved = to;
        else if (s->drag == 1 && s->under != W2K_NONE)
            s->over_moved = to;
        else if (s->drag == 1)
            s->moved = to, s->moved_page = s->page;
        return TRUE;
    }
    if (!s->edit.held || !w2k_field(s))
        return FALSE;
    text_edit_move(&s->edit, w2k_field(s), character_at(s, width, height, x));
    s->caret = TRUE;
    return TRUE;
}

gboolean w2k_pointer_release(W2kScreen *s)
{
    gboolean ours = s->drag || s->edit.held;
    s->drag = 0;
    s->edit.held = FALSE;
    return ours;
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
    /* (list_row is below, with the list's drawing) */
    int item_h = s->assets->xp ? s->base_y + 1 : f.h, lx = cx + f.x, ly = cy + f.y + f.h;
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

/* A colour of the theme, or XP's blue Luna's where the theme does not name it. */
static void theme_rgb(W2kScreen *s, const char *section, const char *key, int r, int g, int b, guint8 out[3])
{
    double rgb[3] = {r / 255.0, g / 255.0, b / 255.0};
    if (s->assets->luna)
        luna_try_color(s->assets->luna, section, key, rgb);
    for (int i = 0; i < 3; i++)
        out[i] = (guint8)(rgb[i] * 255 + 0.5);
}

/* The dialogs' face: Luna's, or the classic scheme's. */
static const guint8 *face_of(W2kScreen *s)
{
    static guint8 themed[3];
    if (!s->assets->luna)
        return CLASSIC_FACE;
    theme_rgb(s, "SysMetrics", "BtnFace", 236, 233, 216, themed);
    return themed;
}

/* The text of what is disabled. */
static const guint8 *gray_text(W2kScreen *s)
{
    static guint8 themed[3];
    if (!s->assets->luna)
        return CLASSIC_SHADOW;
    theme_rgb(s, "SysMetrics", "GrayText", 172, 168, 153, themed);
    return themed;
}

static const guint8 *selection_of(W2kScreen *s)
{
    static const guint8 themed[3] = {49, 106, 197};
    return s->assets->luna ? themed : CLASSIC_SELECTION;
}

static PangoLayout *luna_title(W2kScreen *s, cairo_t *cr, const char *caption)
{
    return layout_of(s, cr, caption, TRUE, "Trebuchet MS", 13);
}

/* XP's window frame from Luna's parts, over the classic dialog's face. */
static void luna_window(W2kScreen *s, cairo_t *cr, int x, int y, int w, int h, const char *caption, gboolean close)
{
    Luna *luna = s->assets->luna;
    int top = FRAME + caption_of(s), side = FRAME;
    classic_fill(cr, face_of(s), x + side, y + top, w - 2 * side, h - top - side);
    luna_part(luna, cr, "Window.Caption", s->inactive ? 1 : 0, (Rect){x, y, w, top}, 96);
    luna_part(luna, cr, "Window.FrameLeft", s->inactive ? 1 : 0, (Rect){x, y + top, side, h - top - side}, 96);
    luna_part(luna, cr, "Window.FrameRight", s->inactive ? 1 : 0, (Rect){x + w - side, y + top, side, h - top - side}, 96);
    luna_part(luna, cr, "Window.FrameBottom", s->inactive ? 1 : 0, (Rect){x, y + h - side, w, side}, 96);
    PangoLayout *layout = luna_title(s, cr, caption);
    PangoRectangle extent;
    pango_layout_get_pixel_extents(layout, NULL, &extent);
    int ty = y + 3 + floor_div(top - 3 - extent.height, 2);
    if (s->inactive) {
        guint8 pale[3];
        theme_rgb(s, "SysMetrics", "InactiveTitleText", 216, 228, 248, pale);
        classic_rgb(cr, pale);
    } else {
        double shadow[3];
        luna_color(luna, "Window", "TextShadowColor", shadow);
        cairo_set_source_rgb(cr, shadow[0], shadow[1], shadow[2]);
        cairo_move_to(cr, x + side + 5, ty + 1);
        pango_cairo_show_layout(cr, layout);
        classic_rgb(cr, CLASSIC_HIGHLIGHT);
    }
    cairo_move_to(cr, x + side + 4, ty);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    if (close) {
        Rect button = close_rect(s, (Rect){x, y, w, h});
        int state = s->inactive ? 4 : s->message ? (s->message_hot == 2 ? 1 : 0) : s->hot == W2K_IDCANCEL ? 1 : 0;
        luna_part(luna, cr, "Window.CloseButton", state, button, 96);
        if (!luna_glyph(luna, cr, "Window.CloseButton", state, button, 96)) {
            /* The theme's cross is not where it is looked for: one like it. */
            classic_rgb(cr, CLASSIC_HIGHLIGHT);
            cairo_set_line_width(cr, 2.2);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_move_to(cr, button.x + 6.5, button.y + 6.5);
            cairo_line_to(cr, button.x + 14.5, button.y + 14.5);
            cairo_move_to(cr, button.x + 14.5, button.y + 6.5);
            cairo_line_to(cr, button.x + 6.5, button.y + 14.5);
            cairo_stroke(cr);
        }
    }
}

/* A classic dialog window: raised frame, active caption, maybe the close button. */
static void window(W2kScreen *s, cairo_t *cr, int x, int y, int w, int h, const char *caption, gboolean close)
{
    if (s->assets->luna) {
        luna_window(s, cr, x, y, w, h, caption, close);
        return;
    }
    classic_fill(cr, CLASSIC_FACE, x, y, w, h);
    classic_edge(cr, x, y, w, h, &CLASSIC_FRAMED);
    int width = w - 2 * FRAME;
    /* The measured caption steps each channel in truncated 16.16 increments. */
    int step[3];
    for (int k = 0; k < 3; k++)
        step[k] = width > 0 ? (int)(((gint64)(CLASSIC_CAPTION_END[k] - CLASSIC_CAPTION[k]) * 65536) / width) : 0;
    /* Windows 2000's inactive caption ends in this grey, with its title in the face's colour (measured). */
    static const guint8 grey[3] = {192, 192, 192};
    const guint8 *inactive_end = s->assets->xp ? CLASSIC_FACE : grey;
    for (int i = 0; i < width; i++) {
        guint8 color[3];
        for (int k = 0; k < 3; k++)
            color[k] = s->inactive ? (guint8)(CLASSIC_SHADOW[k] + (inactive_end[k] - CLASSIC_SHADOW[k]) * i / width)
                       : (guint8)(CLASSIC_CAPTION[k] + (int)(((gint64)step[k] * i) >> 16));
        classic_fill(cr, color, x + FRAME + i, y + FRAME, 1, CAPTION_HEIGHT);
    }
    Style style = STYLE;
    style.color = s->inactive && !s->assets->xp ? CLASSIC_FACE : CLASSIC_HIGHLIGHT;
    style.bold = strcmp(s->family, "MS UI Gothic") != 0, style.height = CAPTION_HEIGHT;
    text_at(s, cr, caption, x + FRAME + 2, y + FRAME, style);
    if (close) {
        int bx = x + w - FRAME - 18, by = y + FRAME + 2, bw = 16, bh = 14;
        classic_fill(cr, CLASSIC_FACE, bx, by, bw, bh);
        classic_edge(cr, bx, by, bw, bh, &CLASSIC_RAISED);
        classic_rgb(cr, CLASSIC_TEXT);
        int thick = s->assets->xp ? 1 : 2;   /* measured on Windows 2000 */
        for (int i = 0; i < 7; i++) {
            cairo_rectangle(cr, bx + 4 + i, by + 3 + i, thick, 1);
            cairo_rectangle(cr, bx + 4 + i, by + 3 + 6 - i, thick, 1);
        }
        cairo_fill(cr);
    }
}

static void draw_tagline(W2kScreen *s, cairo_t *cr, int cx, int cy, int width)
{
    const int left = japanese_2000(s) ? 187 : 186;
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
    PangoLayout *layout = classic_layout(cr, "", FALSE, "Tahoma", s->base_y);
    pango_layout_set_text(layout, all->str, -1);
    pango_layout_set_width(layout, (width - left) * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_attributes(layout, attributes);
    if (!japanese_2000(s))
        hinted_widths(layout);
    classic_rgb(cr, CLASSIC_TEXT);
    cairo_move_to(cr, cx + left, cy + 67);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    pango_attr_list_unref(attributes);
    g_string_free(all, TRUE);
}

/* msgina's strip, stretched to W x H at X, Y. */
static void draw_strip(W2kScreen *s, cairo_t *cr, int x, int y, int w, int h)
{
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, (double)w / s->assets->strip->width, (double)h / s->assets->strip->height);
    cairo_set_source_surface(cr, s->assets->strip->surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
}

/* The banner msgina paints over the dialog: white band, the banner at its left,
 * the tagline on the logon family's, the strip stretched across its foot. */
static void draw_band(W2kScreen *s, cairo_t *cr, int cx, int cy, int client_w, W2kPage page)
{
    int band = band_of(s, page);
    if (!band)
        return;
    gboolean logon = high_banner(s, page);
    Bitmap *banner = logon ? s->assets->banner_logon : s->assets->banner_shutdown;
    int left = 0;
    if (s->assets->xp && client_w > banner->width) {
        /* Japanese XP's dialogs are wider: the banner is in the middle, and its blue at both sides. */
        left = (client_w - banner->width) / 2;
        cairo_surface_flush(banner->surface);
        guint32 corner;
        memcpy(&corner, cairo_image_surface_get_data(banner->surface), sizeof corner);
        const guint8 blue[3] = {corner >> 16 & 255, corner >> 8 & 255, corner & 255};
        classic_fill(cr, blue, cx, cy, client_w, band);
    } else
        classic_fill(cr, CLASSIC_WINDOW, cx, cy, client_w, band);
    /* Clipped: the banner (413 pixels) is wider than the English dialogs (411), and XP's welcome dialog. */
    cairo_set_source_surface(cr, banner->surface, cx + left, cy);
    cairo_rectangle(cr, cx + left, cy, MIN(client_w, banner->width), band);
    cairo_fill(cr);
    if (logon)
        draw_tagline(s, cr, cx, cy, client_w);
    draw_strip(s, cr, cx, cy + band - STRIP_HEIGHT, client_w, STRIP_HEIGHT);
}

/* A white field: sunken, or Luna's one line round it. */
static void field_box(W2kScreen *s, cairo_t *cr, int px, int py, int pw, int ph)
{
    classic_fill(cr, CLASSIC_WINDOW, px, py, pw, ph);
    if (!s->assets->luna) {
        classic_edge(cr, px, py, pw, ph, &CLASSIC_SUNKEN);
        return;
    }
    guint8 line[3];
    theme_rgb(s, "Edit", "BorderColor", 127, 157, 185, line);
    classic_rgb(cr, line);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, px + 0.5, py + 0.5, pw - 1, ph - 1);
    cairo_stroke(cr);
}

/* What field ID shows, with "&" doubled for layout_of. */
static char *field_text(W2kScreen *s, guint32 id)
{
    const GString *text = field_of(s, id);
    GString *out = g_string_new(NULL);
    if (!text) {
        /* A field that this program does not fill, as in Windows 2000's Shut Down. */
    } else if (!secret_field(id)) {
        for (const char *p = text->str; *p; p++) {
            if (*p == '&')
                g_string_append_c(out, '&');
            g_string_append_c(out, *p);
        }
    } else
        /* XP's themed password fields show bullets, the classic ones and Japanese XP's asterisks. */
        for (glong i = g_utf8_strlen(text->str, -1); i > 0; i--)
            g_string_append(out, s->assets->luna && s->assets->language != 0x411 ? "\u25cf" : "*");
    return g_string_free(out, FALSE);
}

/* The left edge of character AT in TEXT, in pixels. */
static int place_of(PangoLayout *text, int at)
{
    const char *plain = pango_layout_get_text(text);
    int n = (int)g_utf8_strlen(plain, -1);
    PangoRectangle r;
    pango_layout_index_to_pos(text, (int)(g_utf8_offset_to_pointer(plain, MIN(at, n)) - plain), &r);
    return PANGO_PIXELS(r.x);
}

static void draw_edit(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = c->r.h;
    field_box(s, cr, px, py, pw, ph);
    /* While the password is checked a field is grey, with grey text (measured on XP and Windows 2000). XP's Change
     * Password shows the name that cannot be changed here in a white one. */
    gboolean gray = c->disabled && s->authenticating;
    if (gray) {
        int line = s->assets->luna ? 1 : 2;
        classic_fill(cr, face_of(s), px + line, py + line, pw - 2 * line, ph - 2 * line);
    }
    char *value = field_text(s, c->id);
    PangoLayout *text = layout_of(s, cr, value, FALSE, NULL, 0);
    /* The text starts below the 2-pixel border (measured: the ink top is the
     * border's inner edge) and scrolls so that the caret shows. */
    int inset = text_inset(s);
    int inner = pw - 2 * inset, end = place_of(text, G_MAXINT), scroll = 0, from = 0, to = 0, caret = 0;
    if (focused && field_of(s, c->id)) {
        const GString *held = field_of(s, c->id);
        own_edit(s);
        if (text_edit_selection(&s->edit, held, &from, &to))
            from = place_of(text, from), to = place_of(text, to);
        else
            from = to = 0;
        caret = place_of(text, s->edit.at);
        s->edit_scroll = MAX(0, MIN(s->edit_scroll, end - inner));
        s->edit_scroll = CLAMP(s->edit_scroll, caret - inner, caret);
        scroll = s->edit_scroll;
    }
    cairo_save(cr);
    cairo_rectangle(cr, px + 2, py + 2, pw - 4, ph - 4);
    cairo_clip(cr);
    /* The caret in the field's middle (a pixel higher with MS UI Gothic). The letters' ink: in the caret's
     * on XP, below the border on Windows 2000. */
    gboolean gothic = !s->assets->xp && !strcmp(s->family, "MS UI Gothic");
    int top = floor_div(ph - s->base_y, 2) - (gothic ? 1 : 0), ink = s->assets->xp ? top - 1 : 2;
    int left = px + inset - scroll;
    classic_rgb(cr, gray ? gray_text(s) : CLASSIC_TEXT);
    cairo_move_to(cr, left, py + ink);
    pango_cairo_show_layout(cr, text);
    if (from < to) {
        classic_fill(cr, selection_of(s), left + from, py + top, to - from, s->base_y);
        cairo_rectangle(cr, left + from, py + top, to - from, s->base_y);
        cairo_clip(cr);
        classic_rgb(cr, CLASSIC_HIGHLIGHT);
        cairo_move_to(cr, left, py + ink);
        pango_cairo_show_layout(cr, text);
    }
    cairo_restore(cr);
    if (focused && s->caret)
        text_edit_caret(cr, left + caret, py + top, s->base_y);
    g_object_unref(text);
    g_free(value);
}

static void draw_combo(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = s->base_y + 8;   /* the selection field's height */
    field_box(s, cr, px, py, pw, ph);
    int arrow = ph - 4, bx = px + pw - 2 - arrow;
    int ax = bx + floor_div(arrow, 2), ay = py + 2 + floor_div(arrow, 2) + 2;
    Luna *luna = s->assets->luna;
    if (luna) {
        Rect button = {px + pw - 18, py + 1, 17, ph - 2};
        int state = c->disabled ? 3 : s->combo_open ? 2 : s->hot == c->id ? 1 : 0;
        luna_part(luna, cr, "Combobox.DropDownButton", state, button, 96);
        if (!luna_glyph(luna, cr, "Combobox.DropDownButton", state, button, 96)) {
            static const guint8 chevron[3] = {77, 97, 133};
            classic_rgb(cr, chevron);
            cairo_set_line_width(cr, 2);
            cairo_move_to(cr, button.x + 5, button.y + button.h / 2 - 1);
            cairo_line_to(cr, button.x + 8.5, button.y + button.h / 2 + 2);
            cairo_line_to(cr, button.x + 12, button.y + button.h / 2 - 1);
            cairo_stroke(cr);
        }
    } else {
        classic_fill(cr, CLASSIC_FACE, bx, py + 2, arrow, arrow);
        classic_edge(cr, bx, py + 2, arrow, arrow, &CLASSIC_RAISED);
        classic_rgb(cr, CLASSIC_TEXT);
        for (int k = 0; k < 4; k++)
            cairo_rectangle(cr, ax - 3 + k, ay - 2 + k, 7 - 2 * k, 1);
        cairo_fill(cr);
    }
    char *value = c->id == W2K_IDC_ACTION ? action_name(s, s->action)
                  : g_strdup(s->assets->xp && c->id != W2K_IDC_DOMAIN ? "" : s->domain);
    int field_w = pw - arrow - 6;
    Style style = STYLE;
    style.height = ph;
    if (focused) {
        classic_fill(cr, selection_of(s), px + 3, py + 3, field_w, ph - 6);
        style.color = CLASSIC_HIGHLIGHT;
        text_at(s, cr, value, px + 4, py, style);
        focus_rect(s, cr, px + 3, py + 3, field_w, ph - 6);
    } else
        text_at(s, cr, value, px + 4, py, style);
    g_free(value);
}

/* A row of the drop-down list: the text's height on XP, as its list boxes have. */
static int list_row(W2kScreen *s, int field_height)
{
    return s->assets->xp ? s->base_y + 1 : field_height;
}

static void draw_combo_list(W2kScreen *s, cairo_t *cr, int cx, int cy)
{
    Rect f;
    if (!combo_field(s, &f))
        return;
    int item_h = list_row(s, f.h), lx = cx + f.x, ly = cy + f.y + f.h, lh = item_h * s->action_count;
    classic_fill(cr, CLASSIC_WINDOW, lx, ly, f.w, lh);
    if (s->assets->xp)
        frame_line(cr, lx, ly, f.w, lh);
    else
        classic_edge(cr, lx, ly, f.w, lh, &CLASSIC_SUNKEN);
    for (int i = 0; i < s->action_count; i++) {
        Style style = STYLE;
        style.height = item_h;
        char *label = action_name(s, i);
        int ry = ly + i * item_h;
        if (i == s->combo_highlight) {
            int inset = s->assets->xp ? 1 : 2;
            classic_fill(cr, selection_of(s), lx + inset, ry + (s->assets->xp ? 0 : 2), f.w - 2 * inset,
                         s->assets->xp ? item_h : item_h - 4);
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
    if (s->assets->luna) {
        /* button.bmp: normal, hot, pressed, disabled, the default button. */
        int state = c->disabled ? 3 : pressed ? 2 : s->hot == c->id ? 1 : is_default || focused ? 4 : 0;
        luna_part(s->assets->luna, cr, "Button.PushButton", state, (Rect){px, py, pw, ph}, 96);
        guint8 gray[3];
        theme_rgb(s, "Button.PushButton(Disabled)", "TextColor", 161, 161, 146, gray);
        Style style = STYLE;
        style.width = pw, style.height = ph, style.center = TRUE;
        style.color = c->disabled ? gray : NULL;
        text_at(s, cr, c->text, px, py - round_even(s->base_y / 12.0), style);
        if (focused)
            focus_rect(s, cr, px + 3, py + 3, pw - 6, ph - 6);
        return;
    }
    /* Windows 2000's default button keeps its black frame when it is disabled (measured). */
    classic_button(cr, px, py, pw, ph, (is_default || focused) && (!c->disabled || !s->assets->xp),
                   pressed ? &CLASSIC_PUSHED : &CLASSIC_RAISED);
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
        focus_rect(s, cr, px + 4, py + 4, pw - 8, ph - 8);
}

static void draw_check(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py, gboolean focused)
{
    int pw = c->r.w, ph = c->r.h, box = 13, by = py + floor_div(ph - box, 2);
    static const guint8 rim[3] = {28, 81, 128}, tick[3] = {33, 161, 33};
    /* Luna's own box: four states unticked, then the same four ticked. */
    int state = (s->dialup ? 4 : 0) + (c->disabled ? 3 : s->pressed == c->id ? 2 : s->hot == c->id ? 1 : 0);
    gboolean themed = s->assets->luna &&
                      luna_part(s->assets->luna, cr, "Button.CheckBox", state, (Rect){px, by, box, box}, 96);
    if (!themed) {
        classic_fill(cr, c->disabled && !s->assets->xp ? CLASSIC_FACE : CLASSIC_WINDOW, px, by, box, box);
        if (s->assets->luna) {
            classic_rgb(cr, rim);
            cairo_set_line_width(cr, 1);
            cairo_rectangle(cr, px + 0.5, by + 0.5, box - 1, box - 1);
            cairo_stroke(cr);
        } else
            classic_edge(cr, px, by, box, box, &CLASSIC_SUNKEN);
        if (s->dialup) {
            classic_rgb(cr, s->assets->luna ? tick : CLASSIC_TEXT);
            for (int i = 0; i < 7; i++) {
                int dy = i < 4 ? i : 6 - i;
                cairo_rectangle(cr, px + 3 + i, by + 5 + dy, 1, 1);
                cairo_rectangle(cr, px + 3 + i, by + 4 + dy, 1, 1);
            }
            cairo_fill(cr);
        }
    }
    gboolean gothic = !strcmp(s->family, "MS UI Gothic");
    int tx = px + box + (gothic ? 2 : 4);   /* measured for both fonts */
    Style style = STYLE;
    style.width = px + pw - tx, style.height = ph;
    if (c->disabled && !s->assets->xp) {
        style.color = CLASSIC_HIGHLIGHT;
        text_at(s, cr, c->text, tx + 1, py + 1 - (gothic ? 1 : 0), style);
    }
    style.color = c->disabled ? CLASSIC_SHADOW : NULL;
    text_at(s, cr, c->text, tx, py - (gothic ? 1 : 0), style);
    if (focused)
        focus_rect(s, cr, tx - 2, py + 1, text_width(s, cr, c->text) + 4, ph - 2);
}

/* XP's group box: a rounded line and the theme's blue title. */
static void luna_group(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py)
{
    double title[3] = {0, 70 / 255.0, 213 / 255.0};
    luna_try_color(s->assets->luna, "Button.GroupBox", "TextColor", title);
    double x = px + 0.5, y = py + 6.5, w = c->r.w - 1, h = c->r.h - 7, r = 4;
    guint8 line[3];
    theme_rgb(s, "Button.GroupBox", "BorderColor", 208, 208, 191, line);
    classic_rgb(cr, line);
    cairo_set_line_width(cr, 1);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
    cairo_arc(cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);
    cairo_stroke(cr);
    classic_fill(cr, face_of(s), px + 7, py, text_width(s, cr, c->text) + 4, 13);
    guint8 color[3] = {(guint8)(title[0] * 255 + 0.5), (guint8)(title[1] * 255 + 0.5), (guint8)(title[2] * 255 + 0.5)};
    Style style = STYLE;
    style.width = c->r.w - 10;
    style.color = color;
    text_at(s, cr, c->text, px + 9, py - 2, style);
}

/* TEXT with a line feed wherever a line would be wider than WIDTH. Pango breaks lines by the outlines' widths
 * and not by hinted_widths(): the text would break elsewhere when it is drawn than when it is measured. */
static char *broken_lines(W2kScreen *s, cairo_t *cr, const char *text, int width)
{
    PangoLayout *layout = layout_of(s, cr, "", FALSE, NULL, 0);
    pango_layout_set_text(layout, text, -1);
    int count;
    const PangoLogAttr *attributes = pango_layout_get_log_attrs_readonly(layout, &count);
    GString *out = g_string_new(NULL);
    const char *start = text, *fits = NULL, *p = text;
    for (int i = 1; i < count; i++) {
        p = g_utf8_next_char(p);
        if (!attributes[i].is_line_break && *p)
            continue;
        char *line = g_strchomp(g_strndup(start, p - start));
        if (fits && text_width(s, cr, line) > width) {
            char *before = g_strchomp(g_strndup(start, fits - start));
            g_string_append_printf(out, "%s\n", before);
            g_free(before);
            start = fits;
        }
        g_free(line);
        fits = p;
        if (attributes[i].is_mandatory_break && *p) {
            g_string_append_len(out, start, p - start);
            start = p, fits = NULL;
        }
    }
    g_string_append(out, start);
    g_object_unref(layout);
    return g_string_free(out, FALSE);
}

/* "Logon Help"'s text: a read-only field of several lines. */
static void draw_note(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py)
{
    Style style = STYLE;
    /* Measured: the text's place, and the widest line that real XP and 2000 leave whole. */
    int left = s->assets->xp ? 2 : 3;
    char *text = broken_lines(s, cr, c->text, c->r.w - 6);
    style.width = c->r.w * 2, style.wrap = TRUE;   /* for the lines' distance: they are broken already */
    cairo_save(cr);
    cairo_rectangle(cr, px, py, c->r.w, c->r.h);
    cairo_clip(cr);
    text_at(s, cr, text, px + left, py - 1, style);
    g_free(text);
    cairo_restore(cr);
}

static void draw_animation(W2kScreen *s, cairo_t *cr, const Control *c, int px, int py)
{
    const RleAvi *a = s->assets->help;
    if (!a)
        return;
    gint64 frame = (g_get_monotonic_time() - s->help_since) / 1000 / a->frame_ms;
    /* ACS_CENTER */
    cairo_set_source_surface(cr, a->frames[frame % a->count], px + floor_div(c->r.w - a->width, 2),
                             py + floor_div(c->r.h - a->height, 2));
    cairo_paint(cr);
}

static void draw_dialog(W2kScreen *s, cairo_t *cr, int width, int height)
{
    Layout l;
    Rect outer;
    int cx, cy;
    const ResDialog *t = page_template(s);
    if (!t)
        return;
    layout(s, &l);
    w2k_geometry(s, width, height, &outer, &cx, &cy);
    window(s, cr, outer.x, outer.y, outer.w, outer.h, t->caption, has_close(s));
    if (s->page == W2K_WELCOME || s->page == W2K_HELP)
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
        gboolean focused = s->focus == c->id && focusable(c) && !s->message && !s->inactive;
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
            style.color = s->assets->xp ? XP_LINK : LINK, style.width = c->r.w;
            if (!japanese_2000(s)) {
                /* The label's leading space is inside the rectangle. XP's dots are every other
                 * pixel of the screen, not counted from its corner; the bottom row has the others. */
                text_at(s, cr, label->str, px, py - round_even(f), style);
                int w = s->inactive ? 0 : text_width(s, cr, label->str), h = s->base_y;
                if (!s->assets->xp)
                    focus_rect(s, cr, px, py, w, h);
                classic_rgb(cr, CLASSIC_TEXT);
                for (int y = 0; s->assets->xp && y < h; y++)
                    for (int x = 0; x < w; x++)
                        if ((!x || !y || x == w - 1 || y == h - 1) && (px + x + py + y + (y == h - 1)) & 1)
                            cairo_rectangle(cr, px + x, py + y, 1, 1);
                cairo_fill(cr);
            } else {
                text_at(s, cr, label->str, px + round_even(2 * f), py, style);
                if (!s->inactive)
                    focus_rect(s, cr, px, py, text_width(s, cr, stripped), round_even(12 * f));
            }
            g_free(stripped);
            g_string_free(label, TRUE);
        } else if (c->kind == K_ICON) {
            /* Measured: Windows 2000's Log Off shows its icon at 48 pixels. */
            int size = !s->assets->xp && s->page == W2K_LOGOFF ? 48 : 32;
            cairo_surface_t *icon = c->icon ? icon_of(s->assets, c->icon, size) : NULL;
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
            /* One pixel higher than Pango puts it; a wrapped one of Japanese Windows 2000 two (measured). */
            py -= c->wrap && japanese_2000(s) ? round_even(2 * f) : round_even(f);
            Style style = STYLE;
            style.width = c->r.w, style.wrap = c->wrap, style.px = c->px, style.bold = c->bold;
            if (c->disabled) {
                style.color = CLASSIC_HIGHLIGHT;
                text_at(s, cr, text, px + 1, py + 1, style);
                style.color = gray_text(s);
            }
            text_at(s, cr, text, px, py, style);
            g_free(described);
        } else if (c->kind == K_EDIT)
            draw_edit(s, cr, c, px, py, focused);
        else if (c->kind == K_COMBO)
            draw_combo(s, cr, c, px, py, focused);
        else if (c->kind == K_CHECK)
            draw_check(s, cr, c, px, py, focused);
        else if (c->kind == K_NOTE)
            draw_note(s, cr, c, px, py);
        else if (c->kind == K_ANIMATION)
            draw_animation(s, cr, c, px, py);
        else if (c->kind == K_GROUP && s->assets->luna) {
            luna_group(s, cr, c, px, py);
        } else if (c->kind == K_GROUP) {
            static const ClassicEdge etched = {{CLASSIC_SHADOW, CLASSIC_HIGHLIGHT}, {CLASSIC_HIGHLIGHT, CLASSIC_SHADOW}};
            classic_edge(cr, px, py + 5, c->r.w, c->r.h - 5, &etched);
            classic_fill(cr, CLASSIC_FACE, px + 6, py, text_width(s, cr, c->text) + 5, 12);
            Style style = STYLE;
            style.width = c->r.w - 10;
            text_at(s, cr, c->text, px + 9, py - 2, style);
        } else if (c->kind == K_BUTTON)
            draw_button(s, cr, c, px, py, focused,
                        (!s->inactive || (c->disabled && !s->assets->xp)) &&
                            ((c->style & 1) || (!any_default && !button_focused && c->id == W2K_IDOK &&
                                                !(s->assets->xp && s->page == W2K_UNLOCK))));
    }
    if (s->page == W2K_SHUTDOWN && s->combo_open)
        draw_combo_list(s, cr, cx, cy);   /* above every other control */
}

/* PX as a whole number of dialog units: a message box is laid out in them. */
static int units_x(W2kScreen *s, int px)
{
    return muldiv(muldiv(px, 4, s->base_x), s->base_x, 4);
}

static int units_y(W2kScreen *s, int px)
{
    return muldiv(muldiv(px, 8, s->base_y), s->base_y, 8);
}

/* The widest line of text in a message box: the box is at most 5/8 of the screen wide. */
static int message_wrap(W2kScreen *s, int width)
{
    return width * 5 / 8 - 2 * FRAME - units_x(s, 62) - 10;
}

/* The message box's frame and its OK button, on a screen of WIDTH x HEIGHT, as measured on XP SP3 at
 * 640x480, 800x600 and 1024x768, and on Windows 2000 at 640x480: at most 5/8 of the screen wide, and lower
 * than the middle because its client area is centred, with half a caption added. */
static void message_box(W2kScreen *s, cairo_t *cr, int width, int height, Rect *box, Rect *ok, int *text_h)
{
    char *text = broken_lines(s, cr, s->message, message_wrap(s, width));
    PangoLayout *probe = layout_of(s, cr, text, FALSE, NULL, 0);
    g_free(text);
    PangoRectangle extent;
    pango_layout_get_pixel_extents(probe, NULL, &extent);
    *text_h = pango_layout_get_line_count(probe) * font_height(s, 0);
    g_object_unref(probe);
    /* The whole title shows, with the close button beside it. */
    PangoRectangle title;
    probe = s->assets->luna ? luna_title(s, cr, s->message_title) : layout_of(s, cr, s->message_title, TRUE, NULL, 0);
    pango_layout_get_pixel_extents(probe, NULL, &title);
    g_object_unref(probe);
    int client_w = units_x(s, MAX(units_x(s, 62) + extent.width + 10, title.width + 36));
    int ok_y = units_y(s, 11 + MAX(*text_h, 32) + 17), client_h = units_y(s, ok_y + 23 + 11);
    int x = units_x(s, floor_div(width - client_w, 2)), y = units_y(s, floor_div(height - client_h + caption_of(s), 2));
    if (s->message_moved.w)
        x = s->message_moved.x, y = s->message_moved.y;
    *box = (Rect){x, y, client_w + 2 * FRAME, client_h + 2 * FRAME + caption_of(s)};
    *ok = (Rect){x + FRAME + units_x(s, floor_div(client_w - 75, 2)), y + FRAME + caption_of(s) + ok_y, 75, 23};
}

int w2k_message_ok_hit(W2kScreen *s, int width, int height, int px, int py)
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
    Rect x = close_rect(s, box);
    if (x.x <= px && px < x.x + x.w && x.y <= py && py < x.y + x.h)
        return 2;
    return ok.x <= px && px < ok.x + ok.w && ok.y <= py && py < ok.y + ok.h;
}

/* A message box over the dialog. */
static void draw_message(W2kScreen *s, cairo_t *cr, int width, int height)
{
    Rect box, ok;
    int text_h;
    message_box(s, cr, width, height, &box, &ok, &text_h);
    window(s, cr, box.x, box.y, box.w, box.h, s->message_title, TRUE);
    Style style = STYLE;
    int top = box.y + FRAME + caption_of(s) + units_y(s, 11), left = box.x + FRAME + units_x(s, 11);
    cairo_surface_t *icon = s->message_kind == W2K_MESSAGE_INFORMATION ? s->assets->information
                          : s->message_kind == W2K_MESSAGE_STOP        ? s->assets->stop
                                                                       : NULL;
    if (!icon)
        icon = s->assets->warning;
    if (icon) {
        cairo_set_source_surface(cr, icon, left, top);
        cairo_paint(cr);
    } else {
        /* Without user32.dll: a yellow triangle with its mark. */
        static const guint8 yellow[3] = {255, 204, 0};
        classic_rgb(cr, yellow);
        cairo_move_to(cr, left + 16, top + 1);
        cairo_line_to(cr, left + 31, top + 30);
        cairo_line_to(cr, left + 1, top + 30);
        cairo_close_path(cr);
        cairo_fill(cr);
        classic_fill(cr, CLASSIC_TEXT, left + 14, top + 10, 4, 12);
        classic_fill(cr, CLASSIC_TEXT, left + 14, top + 24, 4, 4);
    }
    /* Beside the icon's middle; Pango's ink is a pixel lower than GDI's. */
    top = box.y + FRAME + caption_of(s) + units_y(s, 11 + MAX(0, floor_div(32 - text_h, 2))) - 1;
    left = box.x + FRAME + units_x(s, 62);
    char *text = broken_lines(s, cr, s->message, message_wrap(s, width));
    style.width = width, style.wrap = TRUE;
    text_at(s, cr, text, left, top, style);
    g_free(text);
    if (s->assets->luna) {
        luna_part(s->assets->luna, cr, "Button.PushButton", s->message_pressed == 1 ? 2 : s->message_hot == 1 ? 1 : 4, ok, 96);
        style = STYLE;
        style.width = ok.w, style.height = ok.h, style.center = TRUE;
        text_at(s, cr, "OK", ok.x, ok.y, style);
        return;
    }
    int shift = s->message_pressed == 1 ? 1 : 0;
    classic_button(cr, ok.x, ok.y, ok.w, ok.h, TRUE, shift ? &CLASSIC_SUNKEN : &CLASSIC_RAISED);
    style = STYLE;
    style.width = ok.w, style.height = ok.h, style.center = TRUE;
    text_at(s, cr, "OK", ok.x + shift, ok.y + shift, style);
    if (!s->assets->xp)   /* XP hides it, like the underlines */
        focus_rect(s, cr, ok.x + 4, ok.y + 4, ok.w - 8, ok.h - 8);
}

cairo_surface_t *w2k_render(W2kScreen *s, int width, int height)
{
    cairo_surface_t *surface = w2k_background(width, height);
    cairo_t *cr = cairo_create(surface);
    if (s->desktop) {
        cairo_set_source_surface(cr, s->desktop, 0, 0);
        cairo_paint(cr);
    }
    if (s->under != W2K_NONE) {
        W2kPage page = s->page;
        gboolean open = s->combo_open;
        s->page = s->under, s->under = W2K_NONE, s->inactive = TRUE, s->combo_open = FALSE;
        guint32 hot = s->hot, pressed = s->pressed;
        s->hot = s->pressed = 0;
        draw_dialog(s, cr, width, height);
        s->under = s->page, s->page = page, s->inactive = FALSE, s->combo_open = open;
        s->hot = hot, s->pressed = pressed;
    }
    if (s->page != W2K_NONE) {
        s->inactive = s->message != NULL;
        draw_dialog(s, cr, width, height);
        s->inactive = FALSE;
    }
    if (s->message)
        draw_message(s, cr, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

/* ---- the status dialog ---------------------------------------------------------------------------- */

/* STATUS's moving strip: CLIENT_W wide, its foot at BOTTOM. Not copied from the picture, which has only
 * what of the dialog is on the screen. */
static void take_strip(W2kStatus *status, W2kScreen *s, int x, int bottom, int client_w)
{
    status->place = (Rect){x, bottom - STRIP_HEIGHT, client_w, STRIP_HEIGHT};
    status->strip = cairo_image_surface_create(CAIRO_FORMAT_RGB24, client_w, STRIP_HEIGHT);
    cairo_t *cr = cairo_create(status->strip);
    draw_strip(s, cr, 0, 0, client_w, STRIP_HEIGHT);
    cairo_destroy(cr);
    cairo_surface_flush(status->strip);
}

W2kStatus *w2k_status_new(W2kScreen *s, const char *line, int width, int height)
{
    const ResDialog *t = template_of(s, W2K_IDD_STATUS);
    int client_w = t ? muldiv(t->width, s->base_x, 4) : s->assets->banner_shutdown->width;
    int client_h = t ? muldiv(t->height, s->base_y, 8) : 2 * s->base_y;
    int band = band_of(s, W2K_SHUTDOWN), client_y = FRAME + caption_of(s);
    int outer_w = client_w + 2 * FRAME, outer_h = client_h + band + 2 * FRAME + caption_of(s);
    int x = floor_div(width - outer_w, 2), y = MAX(0, floor_div(height - outer_h, 3));
    if (s->status_moved.w)
        x = s->status_moved.x, y = s->status_moved.y;

    W2kStatus *status = g_new0(W2kStatus, 1);
    status->base = w2k_background(width, height);
    cairo_t *cr = cairo_create(status->base);
    if (s->desktop) {
        cairo_set_source_surface(cr, s->desktop, 0, 0);
        cairo_paint(cr);
    }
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

    take_strip(status, s, x + FRAME, y + client_y + band, client_w);
    status->outer = (Rect){x, y, outer_w, outer_h};
    return status;
}

W2kStatus *w2k_status_of_page(W2kScreen *s, int width, int height)
{
    Layout l;
    int x, y;
    layout(s, &l);
    w2k_geometry(s, width, height, NULL, &x, &y);
    W2kStatus *status = g_new0(W2kStatus, 1);
    status->base = w2k_render(s, width, height);
    cairo_surface_flush(status->base);
    take_strip(status, s, x, y + band_of(s, s->page), l.client_w);
    return status;
}

gboolean w2k_status_press(W2kScreen *s, const W2kStatus *status, int x, int y)
{
    Rect r = status->outer;
    if (!on_caption(s, r, x, y))
        return FALSE;
    s->drag = 3;
    s->drag_x = x - r.x, s->drag_y = y - r.y;
    return TRUE;
}

gboolean w2k_status_move(W2kScreen *s, int x, int y)
{
    if (s->drag != 3)
        return FALSE;
    s->status_moved = (Rect){x - s->drag_x, y - s->drag_y, 1, 1};
    return TRUE;
}

void w2k_status_place(W2kScreen *s, int x, int y, int grip_x, int grip_y)
{
    s->status_moved = (Rect){x, y, 1, 1};
    s->drag = 3;
    s->drag_x = grip_x, s->drag_y = grip_y;
}

void w2k_status_free(W2kStatus *status)
{
    if (!status)
        return;
    cairo_surface_destroy(status->base);
    cairo_surface_destroy(status->strip);
    g_free(status);
}

char *w2k_logon_line(W2kAssets *assets)
{
    return w2k_winlogon_string(assets, assets->xp ? W2K_IDS_STATUS_LOADING : W2K_IDS_STATUS_PERSONAL);
}

int w2k_status_now(const W2kStatus *status)
{
    gint64 frames = MAX(1, status->place.w / W2K_STATUS_STEP);
    return (int)(status->place.w * (g_get_monotonic_time() / (1000 * W2K_STATUS_FRAME_MS) % frames) / frames);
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
