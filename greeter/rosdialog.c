/* Draw ReactOS's logon screen (msgina's dialogs) with cairo and Pango (rosdialog.h).
 *
 * The dialogs come from ReactOS's msgina.dll at run time: their templates
 * (the controls' text and places, in the chosen language), the banner and its
 * bar. They are drawn as ReactOS draws them with its classic look (no visual
 * style, the "Windows Standard" colors, Tahoma), over ReactOS's wallpaper. */
#include "rosdialog.h"

#include <math.h>
#include <pango/pangocairo.h>
#include <string.h>

#include "classic.h"

static const char *const REQUIRED[] = {"system32/msgina.dll", "wallpaper/Nebula.bmp", "fonts/tahoma.ttf",
                                       "fonts/tahomabd.ttf"};
enum { CAPTION_HEIGHT = 18, FRAME = 3 };   /* SM_CYCAPTION, SM_CXDLGFRAME (classic) */

/* MulDiv: a * b / c rounded half away from zero (dialog units to pixels). */
static int muldiv(int a, int b, int c)
{
    return floor_div(a * b + floor_div(c, 2), c);
}

RosAssets *ros_assets_open(const char *root, const char *lang, const char *cache, char **problem)
{
    GString *missing = g_string_new(NULL);
    char *path, *fonts, *file;
    gsize size;
    const guint8 *data;

    *problem = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(REQUIRED); i++) {
        path = g_build_filename(root, REQUIRED[i], NULL);
        if (!g_file_test(path, G_FILE_TEST_IS_REGULAR))
            g_string_append_printf(missing, "%s%s", missing->len ? ", " : "", REQUIRED[i]);
        g_free(path);
    }
    if (missing->len) {
        *problem = g_strdup_printf("missing %s", missing->str);
        g_string_free(missing, TRUE);
        return NULL;
    }
    g_string_free(missing, TRUE);
    fonts = g_build_filename(root, "fonts", NULL);
    file = welcome_fontconfig(fonts, cache, FALSE);
    g_setenv("FONTCONFIG_FILE", file, TRUE);
    g_free(file);
    g_free(fonts);

    RosAssets *a = g_new0(RosAssets, 1);
    a->root = g_strdup(root);
    a->language = !g_strcmp0(lang, "ja") ? 0x411 : 0x409;
    path = g_build_filename(root, "system32/msgina.dll", NULL);
    a->msgina = res_open(path);
    g_free(path);
    if (a->msgina) {
        if ((data = res_find(a->msgina, RT_BITMAP, 20000, &size)))
            a->banner = bitmap_decode(data, size, KEY_NONE, FALSE, FALSE);
        if ((data = res_find(a->msgina, RT_BITMAP, 20001, &size)))
            a->bar = bitmap_decode(data, size, KEY_NONE, FALSE, FALSE);
    }
    path = g_build_filename(root, "resources/winlogon.exe", NULL);
    a->winlogon = g_file_test(path, G_FILE_TEST_EXISTS) ? res_open(path) : NULL;
    g_free(path);
    char *contents = NULL;
    path = g_build_filename(root, "wallpaper/Nebula.bmp", NULL);
    if (g_file_get_contents(path, &contents, &size, NULL))
        a->wallpaper = bitmap_decode((const guint8 *)contents, size, KEY_NONE, FALSE, FALSE);
    g_free(contents);
    g_free(path);
    if (!a->msgina || !a->banner || !a->bar || !a->wallpaper || !res_dialog(a->msgina, RES_NUMBER(ROS_IDD_LOGON),
                                                                            a->language)) {
        *problem = g_strdup(!a->msgina ? "system32/msgina.dll is no PE file"
                            : !a->wallpaper ? "wallpaper/Nebula.bmp is no bitmap"
                                            : "system32/msgina.dll lacks the logon dialog or its banner");
        return NULL;
    }
    a->keyboard = res_icon(a->msgina, RES_NUMBER(ROS_IDI_KEYBOARD), 32);
    a->shutdown = res_icon(a->msgina, RES_NUMBER(ROS_IDI_SHUTDOWN), 32);
    a->lock = res_icon(a->msgina, RES_NUMBER(ROS_IDI_LOCK), 32);
    return a;
}

static char *string_of(const Resources *resources, guint32 number, guint32 language)
{
    gsize size, position = 0;
    const guint8 *block = resources ? res_find_in(resources, RES_NUMBER(RT_STRING), RES_NUMBER(number / 16 + 1),
                                                  language, &size) : NULL;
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

char *ros_string(const RosAssets *a, guint32 number)
{
    return string_of(a->msgina, number, a->language);
}

char *ros_winlogon_string(const RosAssets *a, guint32 number)
{
    return string_of(a->winlogon, number, a->language);
}

/* ---- text ---------------------------------------------------------------------------------- */

/* TEXT in the dialog font, with the letter after its first "&" underlined. */
static PangoLayout *layout_of(RosScreen *s, cairo_t *cr, const char *text, gboolean bold)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_NONE);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_FULL);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    PangoFontDescription *font = pango_font_description_from_string(s->family);
    pango_font_description_set_absolute_size(font, s->px * PANGO_SCALE);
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

/* tmHeight of the dialog font: Tahoma's usWinAscent + usWinDescent at its pixel size. */
static int text_height(RosScreen *s)
{
    char *path = g_build_filename(s->assets->root, "fonts/tahoma.ttf", NULL), *contents = NULL;
    gsize size;
    int height = 0;
#define BE16(p) ((guint)(data[p] << 8 | data[(p) + 1]))
#define BE32(p) ((gsize)data[p] << 24 | (gsize)data[(p) + 1] << 16 | (gsize)data[(p) + 2] << 8 | data[(p) + 3])
    if (g_file_get_contents(path, &contents, &size, NULL) && size >= 12) {
        const guint8 *data = (const guint8 *)contents;
        gsize head = 0, os2 = 0;
        for (guint i = 0; i < BE16(4) && 28 + 16 * (gsize)i <= size; i++) {
            const guint8 *tag = data + 12 + 16 * i;
            if (!memcmp(tag, "head", 4))
                head = BE32(20 + 16 * i);
            else if (!memcmp(tag, "OS/2", 4))
                os2 = BE32(20 + 16 * i);
        }
        if (head && os2 && head + 20 <= size && os2 + 78 <= size) {
            double units = BE16(head + 18);
            /* The ascent and the descent are rounded on their own, as GDI does. */
            height = (int)nearbyint(BE16(os2 + 74) * s->px / units) + (int)nearbyint(BE16(os2 + 76) * s->px / units);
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
    int width, height;     /* -1: none; a wrapped text's height is where it ends, with "..." */
} Style;
#define STYLE ((Style){NULL, FALSE, FALSE, FALSE, -1, -1})

/* Draw TEXT; its width. */
static int text_at(RosScreen *s, cairo_t *cr, const char *text, int x, int y, Style style)
{
    PangoLayout *layout = layout_of(s, cr, text, style.bold);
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
    if (style.wrap && style.width > 0 && style.height > 0) {
        /* A static control's lines are the font's height apart (also those with letters
         * of another font, which Pango alone puts further apart), as many as end inside
         * the height and at least one; where there are more, the last of them is the rest
         * of the text on one line, ending with "...". */
        int count = pango_layout_get_line_count(layout), fit = CLAMP(style.height / s->base_y, 1, count);
        int baseline = PANGO_PIXELS(pango_layout_get_baseline(layout));
        for (int i = 0; i < fit; i++) {
            PangoLayoutLine *line = pango_layout_get_line_readonly(layout, i);
            PangoLayout *rest = NULL;
            if (i == fit - 1 && fit < count) {
                char *joined = g_strdup(pango_layout_get_text(layout) + line->start_index);
                rest = pango_layout_copy(layout);
                pango_layout_set_text(rest, g_strdelimit(joined, "\r\n", ' '), -1);
                pango_layout_set_ellipsize(rest, PANGO_ELLIPSIZE_END);
                line = pango_layout_get_line_readonly(rest, 0);
                g_free(joined);
            }
            cairo_move_to(cr, x, y + baseline + i * s->base_y);
            pango_cairo_show_layout_line(cr, line);
            if (rest)
                g_object_unref(rest);
        }
    } else {
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, layout);
    }
    g_object_unref(layout);
    return extent.width;
}

/* ---- the screen ---------------------------------------------------------------------------- */

static const ResDialog *template_of(RosScreen *s, guint32 number)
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

static const ResDialog *current(RosScreen *s)
{
    static const guint32 numbers[] = {0, ROS_IDD_WELCOME, ROS_IDD_LOGON, ROS_IDD_SHUTDOWN, ROS_IDD_LOCKED,
                                      ROS_IDD_UNLOCK, ROS_IDD_STATUS};
    return s->page == ROS_NONE ? NULL : template_of(s, numbers[s->page]);
}

void ros_add_action(RosScreen *s, guint32 name, guint32 description)
{
    g_return_if_fail(s->action_count < (int)G_N_ELEMENTS(s->actions));
    s->actions[s->action_count][0] = name;
    s->actions[s->action_count++][1] = description;
}

RosScreen *ros_screen_new(RosAssets *assets, const char *user, const char *domain)
{
    RosScreen *s = g_new0(RosScreen, 1);
    s->assets = assets;
    s->page = ROS_WELCOME;
    s->user = g_string_new(user ? user : "");
    s->password = g_string_new(NULL);
    s->domain = g_strdup(domain ? domain : "");
    s->focus = s->user->len ? ROS_IDC_PASSWORD : ROS_IDC_USERNAME;
    s->caret = TRUE;
    ros_add_action(s, ROS_IDS_SHUTDOWN, ROS_IDS_SHUTDOWN_DESC);
    ros_add_action(s, ROS_IDS_RESTART, ROS_IDS_RESTART_DESC);
    s->lock_message = g_strdup("");
    s->status = g_strdup("");
    const ResDialog *logon = template_of(s, ROS_IDD_LOGON);
    const char *face = logon ? logon->face : NULL;
    s->family = face && !strcmp(face, "MS UI Gothic") ? "Tahoma, Droid Sans Fallback" : "Tahoma";
    s->px = (int)nearbyint((face ? logon->size : 8) * 96 / 72.0);
    /* GdiGetCharDimensions of the dialog font: the dialog units' base in pixels. */
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 8, 8);
    cairo_t *cr = cairo_create(surface);
    PangoLayout *layout = layout_of(s, cr, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", FALSE);
    PangoRectangle extent;
    pango_layout_get_pixel_extents(layout, NULL, &extent);
    s->base_x = floor_div(floor_div(extent.width, 26) + 1, 2);
    s->base_y = text_height(s);
    g_object_unref(layout);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    return s;
}

void ros_set_message(RosScreen *s, const char *title, const char *text)
{
    g_free(s->message_title);
    g_free(s->message);
    s->message_title = text ? g_strdup(title ? title : "") : NULL;
    s->message = g_strdup(text);
}

/* A control's rectangle in pixels, from the client area's corner. */
static Rect place(RosScreen *s, const ResControl *c)
{
    return (Rect){muldiv(c->x, s->base_x, 4), muldiv(c->y, s->base_y, 8), muldiv(c->width, s->base_x, 4),
                  muldiv(c->height, s->base_y, 8)};
}

static gboolean is_kind(const ResControl *c, const char *kind)
{
    return !g_ascii_strcasecmp(c->kind, kind);
}

/* msgina fits the status dialog to its banner where the font of the template
 * makes it another size (AdjustStatusMessageWindow): the bar just below the
 * banner, the line and the bottom moved by as much. This is that distance. */
static int status_shift(RosScreen *s, const ResDialog *t)
{
    const ResControl *bar = s->page == ROS_STATUS && t ? res_control(t, ROS_IDC_BAR) : NULL;
    return bar ? s->assets->banner->height - place(s, bar).y : 0;
}

void ros_geometry(RosScreen *s, int width, int height, Rect *outer, int *client_x, int *client_y)
{
    const ResDialog *t = current(s);
    int client_w = t ? muldiv(t->width, s->base_x, 4) : 0, client_h = t ? muldiv(t->height, s->base_y, 8) : 0;
    if (s->page == ROS_STATUS)
        client_w = s->assets->banner->width, client_h += status_shift(s, t);
    int outer_w = client_w + 2 * FRAME, outer_h = client_h + 2 * FRAME + CAPTION_HEIGHT + 1;
    /* Measured on ReactOS 0.4.16 at 1024x768: its logon dialogs sit 14 pixels above the centre. */
    int x = floor_div(width - outer_w, 2), y = MAX(0, floor_div(height - outer_h, 2) - 14);
    if (outer)
        *outer = (Rect){x, y, outer_w, outer_h};
    if (client_x)
        *client_x = x + FRAME;
    if (client_y)
        *client_y = y + FRAME + CAPTION_HEIGHT + 1;
}

guint32 ros_hit(RosScreen *s, int width, int height, int px, int py)
{
    const ResDialog *t = current(s);
    int cx, cy;
    if (!t)
        return 0;
    ros_geometry(s, width, height, NULL, &cx, &cy);
    for (int i = 0; i < t->count; i++) {
        const ResControl *c = &t->controls[i];
        Rect r = place(s, c);
        gboolean combo = is_kind(c, "combobox");
        if (combo)
            r.h = s->base_y + 8;   /* the selection field, not the list's height in the template */
        if ((combo || is_kind(c, "edit") || is_kind(c, "button")) && cx + r.x <= px && px < cx + r.x + r.w &&
            cy + r.y <= py && py < cy + r.y + r.h)
            return c->id & 0xffff;
    }
    return 0;
}

int ros_tab_order(RosScreen *s, guint32 *ids, int most)
{
    const ResDialog *t = current(s);
    int count = 0;
    for (int i = 0; t && i < t->count && count < most; i++) {
        const ResControl *c = &t->controls[i];
        if (is_kind(c, "edit") || is_kind(c, "combobox") || is_kind(c, "button"))
            ids[count++] = c->id & 0xffff;
    }
    return count;
}

/* ---- drawing ------------------------------------------------------------------------------- */

/* ReactOS's default: the wallpaper filling the screen, cropped (WallpaperStyle 10).
 * Scaled once for a size of the screen: every key draws the screen again. */
static void wallpaper(RosScreen *s, cairo_t *cr, int width, int height)
{
    if (!s->scaled || s->scaled_width != width || s->scaled_height != height) {
        const Bitmap *image = s->assets->wallpaper;
        double scale = MAX((double)width / image->width, (double)height / image->height);
        if (s->scaled)
            cairo_surface_destroy(s->scaled);
        s->scaled = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
        s->scaled_width = width, s->scaled_height = height;
        cairo_t *own = cairo_create(s->scaled);
        cairo_translate(own, (width - image->width * scale) / 2, (height - image->height * scale) / 2);
        cairo_scale(own, scale, scale);
        cairo_set_source_surface(own, image->surface, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(own), CAIRO_FILTER_GOOD);
        cairo_paint(own);
        cairo_destroy(own);
    }
    cairo_set_source_surface(cr, s->scaled, 0, 0);
    cairo_paint(cr);
}

/* A classic dialog window: raised frame, gradient active caption, bold caption text. */
static void window(RosScreen *s, cairo_t *cr, int x, int y, int w, int h, const char *caption)
{
    classic_fill(cr, CLASSIC_FACE, x, y, w, h);
    classic_edge(cr, x, y, w, h, &CLASSIC_FRAMED);
    cairo_pattern_t *gradient = cairo_pattern_create_linear(x + FRAME, 0, x + w - FRAME, 0);
    cairo_pattern_add_color_stop_rgb(gradient, 0, CLASSIC_CAPTION[0] / 255.0, CLASSIC_CAPTION[1] / 255.0,
                                     CLASSIC_CAPTION[2] / 255.0);
    cairo_pattern_add_color_stop_rgb(gradient, 1, CLASSIC_CAPTION_END[0] / 255.0, CLASSIC_CAPTION_END[1] / 255.0,
                                     CLASSIC_CAPTION_END[2] / 255.0);
    cairo_set_source(cr, gradient);
    cairo_rectangle(cr, x + FRAME, y + FRAME, w - 2 * FRAME, CAPTION_HEIGHT);
    cairo_fill(cr);
    cairo_pattern_destroy(gradient);
    Style style = STYLE;
    style.color = CLASSIC_HIGHLIGHT, style.bold = TRUE, style.height = CAPTION_HEIGHT;
    text_at(s, cr, caption, x + FRAME + 2, y + FRAME, style);
}

static void paint(cairo_t *cr, cairo_surface_t *surface, int x, int y)
{
    cairo_set_source_surface(cr, surface, x, y);
    cairo_paint(cr);
}

/* The bar goes round: what leaves it on the right comes back on the left. */
void ros_draw_bar(RosScreen *s, cairo_t *cr, int x, int y)
{
    const Bitmap *bar = s->assets->bar;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, bar->width, bar->height);
    cairo_clip(cr);
    paint(cr, bar->surface, x + s->bar % bar->width, y);
    paint(cr, bar->surface, x + s->bar % bar->width - bar->width, y);
    cairo_restore(cr);
}

Rect ros_bar(RosScreen *s, int width, int height)
{
    int cx, cy;
    ros_geometry(s, width, height, NULL, &cx, &cy);
    return (Rect){cx, cy + s->assets->banner->height, s->assets->bar->width, s->assets->bar->height};
}

static void frame_line(cairo_t *cr, int x, int y, int w, int h)
{
    classic_rgb(cr, CLASSIC_TEXT);
    cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

static void draw_dialog(RosScreen *s, cairo_t *cr, int width, int height)
{
    const ResDialog *t = current(s);
    Rect outer;
    int cx, cy;

    if (!t)
        return;
    ros_geometry(s, width, height, &outer, &cx, &cy);
    window(s, cr, outer.x, outer.y, outer.w, outer.h, t->caption);
    /* As a window's controls, nothing is drawn outside the client area. */
    int client_w = outer.w - 2 * FRAME;
    cairo_save(cr);
    cairo_rectangle(cr, cx, cy, client_w, outer.y + outer.h - FRAME - cy);
    cairo_clip(cr);
    for (int i = 0; i < t->count; i++) {
        const ResControl *c = &t->controls[i];
        Rect r = place(s, c);
        guint32 id = c->id & 0xffff;
        int px = r.x + cx, py = r.y + cy, pw = r.w, ph = r.h;
        gboolean number = c->label_is_number;
        Style style = STYLE;

        if (is_kind(c, "static") && number && c->label_number == 20000)
            paint(cr, s->assets->banner->surface, px, py);
        else if (is_kind(c, "static") && number && c->label_number == 20001)
            /* In CJK templates the bar's place is inside the banner; msgina moves it
             * below the banner (AdjustStatusMessageWindow), here for every dialog. */
            paint(cr, s->assets->bar->surface, px, MAX(py, cy + s->assets->banner->height));
        else if (is_kind(c, "static") && number) {
            cairo_surface_t *icon = c->label_number == ROS_IDI_KEYBOARD ? s->assets->keyboard
                                    : c->label_number == ROS_IDI_SHUTDOWN ? s->assets->shutdown
                                    : c->label_number == ROS_IDI_LOCK ? s->assets->lock : NULL;
            if (icon)
                paint(cr, icon, px, py);
        } else if (s->page == ROS_STATUS && id == ROS_IDC_BAR) {
            Rect bar = ros_bar(s, width, height);
            ros_draw_bar(s, cr, bar.x, bar.y);
        } else if (s->page == ROS_STATUS && id == ROS_IDC_STATUS_MESSAGE) {
            text_at(s, cr, s->status, px, py + status_shift(s, t), style);
        } else if (is_kind(c, "static")) {
            gboolean message = id == ROS_IDC_LOCKED_MESSAGE || id == ROS_IDC_UNLOCK_MESSAGE;
            char *described = id == ROS_IDC_DESCRIPTION ? ros_string(s->assets, s->actions[s->action][1]) : NULL;
            style.width = pw, style.wrap = id == ROS_IDC_DESCRIPTION || message;
            if (message) {
                /* The Japanese templates' field is wider than its dialog, or reaches below
                 * the next controls' top: the lines break inside the dialog, a dialog's
                 * 7-unit margin from its edge, and names too long for the field end with
                 * "..." above the control below. */
                style.width = MIN(pw, client_w - r.x - muldiv(7, s->base_x, 4));
                style.height = ph;
                for (int k = 0; k < t->count; k++) {
                    Rect below = place(s, &t->controls[k]);
                    if (below.y > r.y && below.x < r.x + style.width && below.x + below.w > r.x)
                        style.height = MIN(style.height, below.y - r.y);
                }
            }
            text_at(s, cr, described ? described : message ? s->lock_message : c->label, px, py, style);
            g_free(described);
        } else if (is_kind(c, "edit")) {
            classic_fill(cr, CLASSIC_WINDOW, px, py, pw, ph);
            classic_edge(cr, px, py, pw, ph, &CLASSIC_SUNKEN);
            gboolean user = id == ROS_IDC_USERNAME || id == ROS_IDC_UNLOCK_USERNAME;
            char *stars = g_strnfill((gsize)g_utf8_strlen(s->password->str, -1), '*');
            const char *value = user ? s->user->str : stars;
            /* A single-line edit's text starts below its 2-pixel border and 1-pixel margin,
             * and scrolls so that the caret at its end shows (ES_AUTOHSCROLL). */
            PangoLayout *probe = layout_of(s, cr, value, FALSE);
            PangoRectangle extent;
            pango_layout_get_pixel_extents(probe, NULL, &extent);
            g_object_unref(probe);
            int end = *value ? extent.width : 0, scroll = MAX(0, end - (pw - 8));
            cairo_save(cr);
            cairo_rectangle(cr, px + 2, py + 2, pw - 4, ph - 4);
            cairo_clip(cr);
            if (*value)
                text_at(s, cr, value, px + 4 - scroll, py + 3, style);
            if (s->focus == id && s->caret && !s->message)
                classic_fill(cr, CLASSIC_TEXT, px + 4 - scroll + end, py + 3, 1, s->base_y);
            cairo_restore(cr);
            g_free(stars);
        } else if (is_kind(c, "combobox")) {
            ph = s->base_y + 8;   /* the selection field's height */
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
            char *value = id == ROS_IDC_DOMAIN ? g_strdup(s->domain) : ros_string(s->assets, s->actions[s->action][0]);
            int field_w = pw - arrow - 6;
            style.height = ph;
            cairo_save(cr);   /* a long computer's name stops at the arrow */
            cairo_rectangle(cr, px + 2, py + 2, field_w + 2, ph - 4);
            cairo_clip(cr);
            if (s->focus == id && !s->message) {
                classic_fill(cr, CLASSIC_SELECTION, px + 3, py + 3, field_w, ph - 6);
                style.color = CLASSIC_HIGHLIGHT;
                text_at(s, cr, value, px + 4, py, style);
                classic_focus_rect(cr, px + 3, py + 3, field_w, ph - 6);
            } else
                text_at(s, cr, value, px + 4, py, style);
            cairo_restore(cr);
            g_free(value);
        } else if (is_kind(c, "button")) {
            gboolean is_default = c->style & 1;   /* BS_DEFPUSHBUTTON */
            gboolean pressed = s->pressed == id;
            const ClassicEdge *border = pressed ? &CLASSIC_PUSHED : &CLASSIC_RAISED;
            classic_fill(cr, CLASSIC_FACE, px, py, pw, ph);
            if (is_default || s->focus == id) {
                frame_line(cr, px, py, pw, ph);
                classic_edge(cr, px + 1, py + 1, pw - 2, ph - 2, border);
            } else
                classic_edge(cr, px, py, pw, ph, border);
            int shift = pressed ? 1 : 0;
            style.width = pw, style.height = ph, style.center = TRUE;
            text_at(s, cr, c->label, px + shift, py + shift, style);
            if (s->focus == id && !s->message)
                classic_focus_rect(cr, px + 4, py + 4, pw - 8, ph - 8);
        }
    }
    cairo_restore(cr);
}

/* A message box (MB_ICONERROR style without the icon) over the logon dialog. */
static void draw_message(RosScreen *s, cairo_t *cr, int width, int height)
{
    int w = 70 * s->base_x;
    PangoLayout *probe = layout_of(s, cr, s->message, FALSE);
    PangoRectangle extent;
    pango_layout_set_width(probe, (w - 24) * PANGO_SCALE);
    pango_layout_set_wrap(probe, PANGO_WRAP_WORD_CHAR);
    pango_layout_get_pixel_extents(probe, NULL, &extent);
    g_object_unref(probe);
    int text_h = extent.height;
    int h = 2 * FRAME + CAPTION_HEIGHT + 1 + 12 + text_h + 14 + 23 + 12;
    int x = floor_div(width - w, 2), y = floor_div(height - h, 2);
    window(s, cr, x, y, w, h, s->message_title);
    int top = y + FRAME + CAPTION_HEIGHT + 1 + 12;
    Style style = STYLE;
    style.width = w - 24, style.wrap = TRUE;
    text_at(s, cr, s->message, x + 12, top, style);
    int button_w = 75, button_h = 23;
    int ox = x + floor_div(w - button_w, 2), oy = top + text_h + 14;
    classic_fill(cr, CLASSIC_FACE, ox, oy, button_w, button_h);
    frame_line(cr, ox, oy, button_w, button_h);
    classic_edge(cr, ox + 1, oy + 1, button_w - 2, button_h - 2, &CLASSIC_RAISED);
    style = STYLE;
    style.width = button_w, style.height = button_h, style.center = TRUE;
    text_at(s, cr, "OK", ox, oy, style);
    classic_focus_rect(cr, ox + 4, oy + 4, button_w - 8, button_h - 8);
}

cairo_surface_t *ros_render(RosScreen *s, int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    wallpaper(s, cr, width, height);
    if (s->page != ROS_NONE)
        draw_dialog(s, cr, width, height);
    if (s->message)
        draw_message(s, cr, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

cairo_surface_t *ros_background(RosScreen *s, int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    wallpaper(s, cr, width, height);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}
