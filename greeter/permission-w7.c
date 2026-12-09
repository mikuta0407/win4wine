/* The permission prompt in Windows 7's look (permission.c has the rest).
 *
 * Windows 7 asks an administrator's password with User Account Control's
 * credential prompt, over its secure desktop: the screen dimmed, a dialog in
 * the Basic frame (no desktop composition there) with a band and a shield, the
 * program, a line of text, the user's tile with the password field, and Yes
 * and No. This is our own dialog in that layout, measured on Windows 7 SP1,
 * with the parts of the user's files: aero.msstyles' frame, buttons and the
 * selected item's background (aero.c), imageres.dll's shield and error icons,
 * authui.dll's frame of a user's picture, and Segoe UI or Meiryo. Its words
 * are ours. The user's picture is the Linux account's (AccountsService), else
 * Windows 7's default. ASSETS is extract/win7.py's output. */
#include "aero.h"
#include "luna.h"
#include "permission.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <math.h>
#include <string.h>

#define THEME "themes/Aero/aero.msstyles"
#define IMAGERES "system32/imageres.dll"
#define AUTHUI "system32/authui.dll"
#define PICTURE "pictures/user.bmp"   /* Windows 7's default user picture */
#define ACCOUNTS "/var/lib/AccountsService/icons"
enum { SHIELD = 78, ERROR_ICON = 98, PROGRAM = 15 };   /* imageres.dll's icon groups (15: a program without an icon) */
enum { FRAME = 12222, FRAME_SIZE = 80, FRAME_INSET = 16, PICTURE_SIZE = 48 };   /* authui: a selected user's picture */
#define DIM (80 / 255.0)   /* the secure desktop: the screen at this brightness */

/* Measured on Windows 7 SP1 at 96 DPI. The Basic frame of a dialog: */
enum { FRAME_SIDE = 7, FRAME_TOP = 30, FRAME_BOTTOM = 7 };
/* The client area, from its top left: */
enum {
    CLIENT_WIDTH = 450, BAND_HEIGHT = 40, HEADING_X = 50, ROW_TOP = 21, ROW_HEIGHT = 20, LABEL_X = 102, VALUE_X = 208,
    VALUE_RIGHT = 438, LINE_GAP = 13, LINE_X = 16, LINE_WIDTH = 418, ERROR_WIDTH = 340, ERROR_HEIGHT = 40,
    WHITE_BELOW_TILE = 17, FOOTER_HEIGHT = 43, ROWS = 2,
};
static const guint8 BAND[2][3] = {{7, 63, 110}, {19, 119, 152}};   /* its left and right */
static const guint8 FOOTER[3] = {240, 240, 240}, FOOTER_LINE[3] = {223, 223, 223}, WHITE_COLOR[3] = {255, 255, 255};

enum { WR_BAND, WR_BAND_ICON, WR_HEADING, WR_PROGRAM_ICON, WR_LABEL0, WR_LABEL1, WR_VALUE0, WR_VALUE1, WR_LINE, WR_MESSAGE,
       WR_TILE, WR_PICTURE, WR_USER, WR_PASSWORD, WR_ERROR_ICON, WR_ERROR, WR_FOOTER, WR_OK, WR_CANCEL, WR_CLOSE,
       WR_CAPTION_ICON, WR_TITLE, WR_COUNT };

/* Where everything is, in pixels at the screen's DPI from the window's top
 * left; an error makes the dialog taller (Windows 7 grows it too). */
typedef struct {
    Rect rects[WR_COUNT], client;
    int width, height, side, caption, bottom;
} Layout;

typedef struct {
    Dialog base;
    char *assets;
    int dpi;
    Layout layouts[2];   /* without and with an error */
    Aero *aero;
    cairo_surface_t *shield_small, *shield, *error_icon, *program_icon;
    Bitmap *frame;
    GHashTable *pictures;
    cairo_font_options_t *options;
} W7Dialog;

static void lay_out(Layout *l, int dpi, gboolean error)
{
#define PX(v) dpi_px((v), dpi)
#define AT(x, y, w, h) ((Rect){left + PX(x), top + PX(y), PX(w), PX(h)})
    Rect *r = l->rects;
    l->side = PX(FRAME_SIDE), l->caption = PX(FRAME_TOP), l->bottom = PX(FRAME_BOTTOM);
    int left = l->side, top = l->caption;
    r[WR_BAND] = AT(0, 0, CLIENT_WIDTH, BAND_HEIGHT);
    r[WR_BAND_ICON] = AT(12, 4, 32, 32);
    r[WR_HEADING] = AT(HEADING_X, 0, CLIENT_WIDTH - HEADING_X - 10, BAND_HEIGHT);
    r[WR_PROGRAM_ICON] = AT(51, BAND_HEIGHT + 20, 32, 32);   /* below the band */
    int y = BAND_HEIGHT + ROW_TOP;   /* the rows below the band; the text 1 higher */
    for (int i = 0; i < ROWS; i++) {
        r[WR_LABEL0 + i] = AT(LABEL_X, y - 1, VALUE_X - LABEL_X - 3, ROW_HEIGHT);
        r[WR_VALUE0 + i] = AT(VALUE_X, y - 1, VALUE_RIGHT - VALUE_X, ROW_HEIGHT);
        y += ROW_HEIGHT;
    }
    int line = y + LINE_GAP;
    r[WR_LINE] = AT(LINE_X, line, LINE_WIDTH, 1);
    r[WR_MESSAGE] = AT(20, line + 12, 412, 40);
    int tile_x = 20, tile_y = line + 59, tile_w = 410, tile_h = 68;
    r[WR_TILE] = AT(tile_x, tile_y, tile_w, tile_h);
    /* The picture's frame from the tile's top left (its glow lies outside). */
    r[WR_PICTURE] = AT(tile_x + 12, tile_y + 9, PICTURE_SIZE, PICTURE_SIZE);
    r[WR_USER] = AT(tile_x + 83, tile_y + 4, tile_w - 83 - 10, 24);
    r[WR_PASSWORD] = AT(tile_x + 82, tile_y + 37, 195, 23);
    int below = tile_y + tile_h;
    r[WR_ERROR_ICON] = AT(tile_x + 29, below + 8, 16, 16);
    r[WR_ERROR] = AT(tile_x + 52, below + 7, ERROR_WIDTH, 36);
    int white = below + WHITE_BELOW_TILE + (error ? ERROR_HEIGHT : 0);
    r[WR_FOOTER] = AT(0, white + 1, CLIENT_WIDTH, FOOTER_HEIGHT);
    r[WR_OK] = AT(272, white + 1 + 8, 75, 26);       /* from the footer's top left */
    r[WR_CANCEL] = AT(353, white + 1 + 8, 87, 26);
    l->client = (Rect){left, top, PX(CLIENT_WIDTH), PX(white + 1 + FOOTER_HEIGHT)};
    l->width = l->client.w + 2 * l->side;
    l->height = l->client.h + l->caption + l->bottom;
    r[WR_CLOSE] = (Rect){l->width + PX(-40), PX(10), PX(31), PX(17)};   /* from the window's top right */
    r[WR_CAPTION_ICON] = (Rect){PX(9), PX(10), PX(16), PX(16)};
    /* The title's rectangle's top left; centred from there. */
    r[WR_TITLE] = (Rect){PX(29), PX(5), r[WR_CLOSE].x - PX(29), l->caption};
#undef AT
#undef PX
}

/* The layout for what PROMPT shows. */
static const Layout *current(W7Dialog *w, const Prompt *prompt)
{
    return &w->layouts[prompt->error && *prompt->error ? 1 : 0];
}

static void size(Dialog *dialog, const Prompt *prompt, int *width, int *height)
{
    const Layout *l = current((W7Dialog *)dialog, prompt);
    *width = l->width;
    *height = l->height;
}

/* What is at X, Y: Yes, No, the close button or the tile (the user). */
static Target target(Dialog *dialog, const Prompt *prompt, int x, int y)
{
    const Layout *l = current((W7Dialog *)dialog, prompt);
    static const struct {
        int rect;
        Target target;
    } places[] = {{WR_OK, T_OK}, {WR_CANCEL, T_CANCEL}, {WR_CLOSE, T_CLOSE}, {WR_TILE, T_USER}};
    for (gsize i = 0; i < G_N_ELEMENTS(places); i++) {
        Rect r = l->rects[places[i].rect];
        if (r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h)
            return places[i].target;
    }
    return T_NONE;
}

/* The words that Windows 7's dialog has besides the others'. */
static const char *w7word(const char *text)
{
    if (!strcmp(session_language(), "ja")) {
        if (!strcmp(text, "Yes"))
            return "はい";
        if (!strcmp(text, "No"))
            return "いいえ";
        if (!strcmp(text, "Password"))
            return "パスワード";
    }
    return word(text);
}

/* STRING in the rectangle: Segoe UI or Meiryo, with ClearType as Windows 7 draws it. */
static void text(W7Dialog *w, cairo_t *cr, const char *string, Rect rect, TextBox box)
{
    box.family = !strcmp(session_language(), "ja") ? "Meiryo" : "Segoe UI";
    if (!box.points)
        box.points = 9;
    box.dpi = w->dpi;
    box.options = w->options;
    text_box(cr, string, rect, &box);
}

static void paint(cairo_t *cr, cairo_surface_t *surface, Rect rect)
{
    if (surface) {
        cairo_set_source_surface(cr, surface, rect.x, rect.y);
        cairo_paint(cr);
    }
}

static void fill(cairo_t *cr, const guint8 color[3], Rect rect)
{
    cairo_set_source_rgb(cr, color[0] / 255.0, color[1] / 255.0, color[2] / 255.0);
    cairo_rectangle(cr, rect.x, rect.y, rect.w, rect.h);
    cairo_fill(cr);
}

/* Icon group NUMBER of RESOURCES at SIZE pixels (the deepest image of that
 * size, else the nearest one scaled), as a cairo surface; NULL without it. */
static cairo_surface_t *icon_group(Resources *resources, int number, int size)
{
    gsize group_size, data_size;
    const guint8 *group = res_find(resources, RT_GROUP_ICON, number, &group_size), *best = NULL, *data;
    if (!group || group_size < 6)
        return NULL;
    int count = group[4] | group[5] << 8;
    for (int i = 0; i < count && 6 + 14 * (gsize)(i + 1) <= group_size; i++) {
        const guint8 *e = group + 6 + 14 * i;
        if (!best) {
            best = e;
            continue;
        }
        int distance = abs((e[0] ? e[0] : 256) - size), best_distance = abs((best[0] ? best[0] : 256) - size);
        int bits = e[6] | e[7] << 8, best_bits = best[6] | best[7] << 8;
        if (distance < best_distance || (distance == best_distance && bits > best_bits))
            best = e;
    }
    if (!best || !(data = res_find(resources, RT_ICON, best[12] | best[13] << 8, &data_size)))
        return NULL;
    GByteArray *file = g_byte_array_new();
    if (data_size < 4 || memcmp(data, "\x89PNG", 4)) {
        /* An icon file of this one image (an image of 256 is a PNG of its own). */
        guint8 header[22] = {0, 0, 1, 0, 1, 0};
        guint32 length = (guint32)data_size, offset = 22;
        memcpy(header + 6, best, 8);
        memcpy(header + 14, &length, 4);
        memcpy(header + 18, &offset, 4);
        g_byte_array_append(file, header, 22);
    }
    g_byte_array_append(file, data, data_size);
    GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
    GdkPixbuf *pixbuf = NULL;
    cairo_surface_t *surface = NULL;
    if (gdk_pixbuf_loader_write(loader, file->data, file->len, NULL) && gdk_pixbuf_loader_close(loader, NULL))
        pixbuf = gdk_pixbuf_loader_get_pixbuf(loader);
    if (pixbuf) {
        if (gdk_pixbuf_get_width(pixbuf) != size) {
            GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pixbuf, size, size, GDK_INTERP_HYPER);
            surface = pixbuf_surface(scaled);
            g_object_unref(scaled);
        } else
            surface = pixbuf_surface(pixbuf);
    }
    g_object_unref(loader);
    g_byte_array_free(file, TRUE);
    return surface;
}

/* The picture of the user NAME: the Linux account's, else Windows 7's default; NULL without either. */
static cairo_surface_t *picture(W7Dialog *w, const char *name)
{
    gpointer found;
    if (g_hash_table_lookup_extended(w->pictures, name, NULL, &found))
        return found;
    int side = dpi_px(PICTURE_SIZE, w->dpi);
    char *paths[2] = {g_build_filename(ACCOUNTS, name, NULL), g_build_filename(w->assets, PICTURE, NULL)};
    cairo_surface_t *surface = NULL;
    for (int i = 0; i < 2 && !surface; i++) {
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_file(paths[i], NULL);
        if (pixbuf) {
            GdkPixbuf *scaled = gdk_pixbuf_scale_simple(pixbuf, side, side, GDK_INTERP_HYPER);
            surface = pixbuf_surface(scaled);
            g_object_unref(scaled);
            g_object_unref(pixbuf);
        }
    }
    g_free(paths[0]);
    g_free(paths[1]);
    g_hash_table_insert(w->pictures, g_strdup(name), surface);
    return surface;
}

/* The password field: a grey line with a light one around it, its cue while
 * empty (also with the caret, as Windows 7's), and the dots. */
static void field(W7Dialog *w, cairo_t *cr, const Prompt *prompt, Rect rect)
{
    static const guint8 busy[3] = {240, 240, 240};
    cairo_set_source_rgba(cr, 1, 1, 1, 0.5);
    cairo_rectangle(cr, rect.x - 1, rect.y - 1, rect.w + 2, rect.h + 2);
    cairo_fill(cr);
    fill(cr, prompt->checking ? busy : WHITE_COLOR, rect);
    cairo_set_source_rgb(cr, 0.4, 0.4, 0.4);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, rect.x + .5, rect.y + .5, rect.w - 1, rect.h - 1);
    cairo_stroke(cr);
    if (!prompt->password->len)
        text(w, cr, w7word("Password"), (Rect){rect.x + dpi_px(4, w->dpi), rect.y, rect.w - dpi_px(8, w->dpi), rect.h},
             (TextBox){.color = {0.43, 0.43, 0.43}, .middle = TRUE});
    password_dots(cr, prompt, rect, w->dpi);
}

static void draw(Dialog *dialog, cairo_t *cr, const Prompt *prompt)
{
    W7Dialog *w = (W7Dialog *)dialog;
    const Layout *l = current(w, prompt);
    const Rect *r = l->rects;
    Aero *aero = w->aero;
    int width = l->width, height = l->height, side = l->side, caption = l->caption, bottom = l->bottom, dpi = w->dpi;
    const Request *request = prompt->request;
    gboolean busy = prompt->checking != NULL;

    /* The Basic frame of an active window (Window's caption, frame and close button). */
    aero_part(aero, cr, "Window", 1, 1, (Rect){0, 0, width, caption}, dpi);
    aero_part(aero, cr, "Window", 7, 1, (Rect){0, caption, side, height - caption - bottom}, dpi);
    aero_part(aero, cr, "Window", 8, 1, (Rect){width - side, caption, side, height - caption - bottom}, dpi);
    aero_part(aero, cr, "Window", 9, 1, (Rect){0, height - bottom, width, bottom}, dpi);
    /* CloseButton: normal, hot, pressed, disabled */
    int close = prompt->hover == T_CLOSE ? (prompt->pressed == T_CLOSE ? 3 : 2) : 1;
    aero_part(aero, cr, "Window", 18, close, r[WR_CLOSE], dpi);
    aero_glyph(aero, cr, "Window", 18, close, r[WR_CLOSE], dpi);
    paint(cr, w->shield_small, r[WR_CAPTION_ICON]);
    text(w, cr, word(TITLE), r[WR_TITLE], (TextBox){.middle = TRUE});

    fill(cr, WHITE_COLOR, l->client);
    Rect band = r[WR_BAND];
    cairo_pattern_t *gradient = cairo_pattern_create_linear(band.x, 0, band.x + band.w, 0);
    for (int i = 0; i < 2; i++)
        cairo_pattern_add_color_stop_rgb(gradient, i, BAND[i][0] / 255.0, BAND[i][1] / 255.0, BAND[i][2] / 255.0);
    cairo_set_source(cr, gradient);
    cairo_rectangle(cr, band.x, band.y, band.w, band.h);
    cairo_fill(cr);
    cairo_pattern_destroy(gradient);
    paint(cr, w->shield, r[WR_BAND_ICON]);
    text(w, cr, word(HEADING), r[WR_HEADING], (TextBox){.color = {1, 1, 1}, .middle = TRUE});

    paint(cr, w->program_icon, r[WR_PROGRAM_ICON]);
    text(w, cr, word("Program:"), r[WR_LABEL0], (TextBox){0});
    text(w, cr, word(request->program), r[WR_VALUE0], (TextBox){0});
    text(w, cr, word("Action:"), r[WR_LABEL1], (TextBox){0});
    text(w, cr, request->action, r[WR_VALUE1], (TextBox){.bold = TRUE});
    fill(cr, FOOTER_LINE, r[WR_LINE]);
    text(w, cr, request->message, r[WR_MESSAGE], (TextBox){.lines = 2});

    /* The user's tile, selected: the picture in its frame, the name, the password field. */
    aero_part(aero, cr, "Explorer::ListView", 1, 3, r[WR_TILE], dpi);
    paint(cr, picture(w, prompt_name(prompt)), r[WR_PICTURE]);
    stretch(cr, w->frame->surface, (Rect){0, 0, w->frame->width, w->frame->height},
            (Rect){r[WR_PICTURE].x - dpi_px(FRAME_INSET, dpi), r[WR_PICTURE].y - dpi_px(FRAME_INSET, dpi),
                   dpi_px(FRAME_SIZE, dpi), dpi_px(FRAME_SIZE, dpi)}, dpi != 96);
    char *name = plain(prompt_name(prompt), MAX_NAME);
    text(w, cr, name, r[WR_USER], (TextBox){.points = 12});
    g_free(name);
    field(w, cr, prompt, r[WR_PASSWORD]);
    if (prompt->error && *prompt->error) {
        paint(cr, w->error_icon, r[WR_ERROR_ICON]);
        text(w, cr, prompt->error, r[WR_ERROR], (TextBox){.lines = 2});
    }

    Rect footer = r[WR_FOOTER];
    fill(cr, FOOTER_LINE, (Rect){footer.x, footer.y - 1, footer.w, 1});
    fill(cr, FOOTER, footer);
    static const struct {
        int rect;
        Target target;
        const char *label;
    } buttons[] = {{WR_OK, T_OK, "Yes"}, {WR_CANCEL, T_CANCEL, "No"}};
    for (int i = 0; i < 2; i++) {
        /* PushButton: normal, hot, pressed, disabled, defaulted */
        gboolean ok = buttons[i].target == T_OK;
        int state = ok && busy ? 4 : prompt->hover == buttons[i].target ? (prompt->pressed == buttons[i].target ? 3 : 2)
                    : ok ? 5 : 1;
        aero_part(aero, cr, "Button", 1, state, r[buttons[i].rect], dpi);
        TextBox label = {.center = TRUE};
        if (state == 4)
            label.color[0] = label.color[1] = label.color[2] = 0.43;
        text(w, cr, w7word(buttons[i].label), r[buttons[i].rect], label);
    }
}

/* The secure desktop's dimmed screen. */
static void fade(Dialog *dialog, guint8 *data, int width, int height)
{
    guint8 table[256];
    (void)dialog;
    for (int v = 0; v < 256; v++)
        table[v] = (guint8)rint(v * DIM);
    for (gsize i = 0; i < (gsize)4 * width * height; i++)
        data[i] = table[data[i]];
}

static const char *problem_of(Dialog *dialog)
{
    return aero_missing(((W7Dialog *)dialog)->aero);
}

static gboolean place(Dialog *dialog, const Prompt *prompt, const char *name, Rect *rect)
{
    static const struct {
        const char *name;
        int rect;
    } places[] = {{"message", WR_MESSAGE}, {"program", WR_VALUE0}, {"action", WR_VALUE1}, {"user", WR_TILE},
                  {"password", WR_PASSWORD}, {"error", WR_ERROR}, {"ok", WR_OK}, {"cancel", WR_CANCEL},
                  {"close", WR_CLOSE}};
    for (gsize i = 0; i < G_N_ELEMENTS(places); i++)
        if (!strcmp(name, places[i].name)) {
            *rect = current((W7Dialog *)dialog, prompt)->rects[places[i].rect];
            return TRUE;
        }
    return FALSE;
}

Dialog *w7_dialog(const char *assets, int dpi, char **problem)
{
    W7Dialog *w = g_new0(W7Dialog, 1);
    char *theme = g_build_filename(assets, THEME, NULL), *imageres = g_build_filename(assets, IMAGERES, NULL);
    char *authui = g_build_filename(assets, AUTHUI, NULL);
    Resources *resources;
    gsize size_of;
    const guint8 *data;

    w->base = (Dialog){size, target, draw, fade, {0, 0, 0}, problem_of, place};
    w->assets = g_strdup(assets);
    w->dpi = dpi;
    lay_out(&w->layouts[0], dpi, FALSE);
    lay_out(&w->layouts[1], dpi, TRUE);
    w->aero = aero_open(theme, problem);
    g_free(theme);
    if (!w->aero)
        return NULL;
    if (!(resources = res_open(imageres))) {
        *problem = g_strdup_printf("%s is no PE file", imageres);
        return NULL;
    }
    w->shield_small = icon_group(resources, SHIELD, dpi_px(16, dpi));
    w->shield = icon_group(resources, SHIELD, dpi_px(32, dpi));
    w->error_icon = icon_group(resources, ERROR_ICON, dpi_px(16, dpi));
    w->program_icon = icon_group(resources, PROGRAM, dpi_px(32, dpi));
    g_free(imageres);
    resources = res_open(authui);
    data = resources ? res_find(resources, RT_BITMAP, FRAME, &size_of) : NULL;
    w->frame = data ? bitmap_decode(data, size_of, KEY_NONE, TRUE, FALSE) : NULL;
    if (!w->frame) {
        *problem = g_strdup_printf("%s: no bitmap %d", authui, FRAME);
        return NULL;
    }
    g_free(authui);
    w->pictures = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    /* ClearType, as Windows 7 draws it */
    w->options = cairo_font_options_create();
    cairo_font_options_set_antialias(w->options, CAIRO_ANTIALIAS_SUBPIXEL);
    cairo_font_options_set_subpixel_order(w->options, CAIRO_SUBPIXEL_ORDER_RGB);
    cairo_font_options_set_hint_style(w->options, CAIRO_HINT_STYLE_SLIGHT);
    return &w->base;
}
