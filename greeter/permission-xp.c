/* The permission prompt in XP's look (permission.c has the rest).
 *
 * The dialog is our own layout with the banner of XP's "Enter Network
 * Password" (credui.dll's bitmap 1101), XP's padlock (shell32.dll's icon at
 * index 47), Luna's frame, buttons and fields, and Tahoma. Its title is ours. */
#include "luna.h"
#include "permission.h"

#include <string.h>

#define THEME "themes/Luna/luna.msstyles"
#define CREDUI "credui/credui.dll"
#define SHELL32 "system32/shell32.dll"
#define BANNER 1101   /* credui's bitmap of keys, 320x60 */

/* Rectangles at 96 DPI, from the frame's top left corner. */
static const Rect RECTS[PR_COUNT] = {
    [PR_BANNER] = {3, 30, 320, 60},
    [PR_TITLE] = {8, 6, 310, 19},
    [PR_ICON] = {14, 102, 32, 32},
    [PR_HEADING] = {58, 101, 254, 15},
    [PR_MESSAGE] = {58, 118, 254, 45},   /* a line of Tahoma takes 15 */
    [PR_PROGRAM_LABEL] = {14, 167, 86, 15},
    [PR_PROGRAM] = {104, 167, 208, 15},
    [PR_ACTION_LABEL] = {14, 183, 86, 15},
    [PR_ACTION] = {104, 183, 208, 30},
    [PR_USER_LABEL] = {14, 218, 86, 15},
    [PR_USER] = {104, 214, 202, 21},
    [PR_DROP] = {288, 215, 17, 19},
    [PR_PASSWORD_LABEL] = {14, 246, 86, 15},
    [PR_PASSWORD] = {104, 242, 202, 21},
    [PR_ERROR] = {14, 267, 298, 15},
    [PR_OK] = {154, 288, 75, 23},
    [PR_CANCEL] = {237, 288, 75, 23},
};
#define HEIGHT 325
#define CAPTION 30
#define SIDE 3

void permission_layout(int dpi, int caption, Rect rects[PR_COUNT], int *width, int *height)
{
    int shift = caption - CAPTION;
    for (int i = 0; i < PR_COUNT; i++)
        rects[i] = (Rect){dpi_px(RECTS[i].x, dpi), dpi_px(RECTS[i].y + (i != PR_TITLE ? shift : 0), dpi),
                          dpi_px(RECTS[i].w, dpi), dpi_px(RECTS[i].h, dpi)};
    *width = rects[PR_BANNER].w + 2 * dpi_px(SIDE, dpi);
    *height = dpi_px(HEIGHT + shift, dpi);
}

Target permission_target(const Rect rects[PR_COUNT], int px, int py)
{
    static const struct {
        int rect;
        Target target;
    } places[] = {{PR_OK, T_OK}, {PR_CANCEL, T_CANCEL}, {PR_USER, T_USER}};
    for (gsize i = 0; i < G_N_ELEMENTS(places); i++) {
        Rect r = rects[places[i].rect];
        if (r.x <= px && px < r.x + r.w && r.y <= py && py < r.y + r.h)
            return places[i].target;
    }
    return T_NONE;
}

gboolean permission_place(const Rect rects[PR_COUNT], const char *name, Rect *rect)
{
    static const struct {
        const char *name;
        int rect;
    } places[] = {{"message", PR_MESSAGE}, {"program", PR_PROGRAM}, {"action", PR_ACTION}, {"user", PR_USER},
                  {"password", PR_PASSWORD}, {"error", PR_ERROR}, {"ok", PR_OK}, {"cancel", PR_CANCEL}};
    for (gsize i = 0; i < G_N_ELEMENTS(places); i++)
        if (!strcmp(name, places[i].name)) {
            *rect = rects[places[i].rect];
            return TRUE;
        }
    return FALSE;
}

void permission_fade(guint8 *data, int width, int height)
{
    for (gsize i = 0; i < (gsize)width * height; i++) {
        guint8 *p = data + 4 * i, rgb[3] = {p[2], p[1], p[0]};
        dim_color(rgb, rgb);
        p[2] = rgb[0], p[1] = rgb[1], p[0] = rgb[2];
    }
}

typedef struct {
    Dialog base;
    int dpi;
    Rect rects[PR_COUNT];
    int width, height, side, caption;
    Luna *luna;
    Bitmap *banner;
    cairo_surface_t *icon;
} XpDialog;

static void size(Dialog *dialog, const Prompt *prompt, int *width, int *height)
{
    XpDialog *x = (XpDialog *)dialog;
    (void)prompt;
    *width = x->width;
    *height = x->height;
}

static Target target(Dialog *dialog, const Prompt *prompt, int px, int py)
{
    (void)prompt;
    return permission_target(((XpDialog *)dialog)->rects, px, py);
}

/* STRING in the rectangle: Tahoma, or Japanese XP's MS UI Gothic 9 points. */
static void text(XpDialog *x, cairo_t *cr, const char *string, Rect rect, TextBox box)
{
    if (!box.family)
        box.family = "Tahoma";
    if (!box.points)
        box.points = 8;
    if (!strcmp(session_language(), "ja")) {
        box.family = "MS UI Gothic";
        box.points = 9;
    }
    box.dpi = x->dpi;
    box.loose = TRUE;
    text_box(cr, string, rect, &box);
}

static void field(XpDialog *x, cairo_t *cr, Rect rect, const char *section, const char *fill_section)
{
    double fill[3], border[3];
    luna_color(x->luna, fill_section, "FillColor", fill);
    luna_color(x->luna, section, "BorderColor", border);
    cairo_set_source_rgb(cr, fill[0], fill[1], fill[2]);
    cairo_rectangle(cr, rect.x, rect.y, rect.w, rect.h);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, border[0], border[1], border[2]);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, rect.x + .5, rect.y + .5, rect.w - 1, rect.h - 1);
    cairo_stroke(cr);
}

static void draw(Dialog *dialog, cairo_t *cr, const Prompt *prompt)
{
    XpDialog *x = (XpDialog *)dialog;
    Luna *luna = x->luna;
    const Rect *r = x->rects;
    int width = x->width, height = x->height, side = x->side, caption = x->caption, dpi = x->dpi;
    double color[3];
    const Request *request = prompt->request;
    gboolean busy = prompt->checking != NULL;

    luna_color(luna, "globals", "EdgeFillColor", color);
    cairo_set_source_rgb(cr, color[0], color[1], color[2]);
    cairo_rectangle(cr, side, caption, width - 2 * side, height - caption - side);
    cairo_fill(cr);
    luna_part(luna, cr, "Window.Caption", 0, (Rect){0, 0, width, caption}, dpi);
    luna_part(luna, cr, "Window.FrameLeft", 0, (Rect){0, caption, side, height - caption - side}, dpi);
    luna_part(luna, cr, "Window.FrameRight", 0, (Rect){width - side, caption, side, height - caption - side}, dpi);
    luna_part(luna, cr, "Window.FrameBottom", 0, (Rect){0, height - side, width, side}, dpi);
    TextBox title = {.family = "Trebuchet MS", .points = 10, .bold = TRUE, .color = {1, 1, 1}, .shadow = TRUE};
    luna_color(luna, "Window", "TextShadowColor", title.shadow_color);
    text(x, cr, word(TITLE), r[PR_TITLE], title);
    stretch(cr, x->banner->surface, (Rect){0, 0, x->banner->width, x->banner->height}, r[PR_BANNER], dpi != 96);

    if (x->icon) {
        int icon = cairo_image_surface_get_width(x->icon);
        stretch(cr, x->icon, (Rect){0, 0, icon, icon}, r[PR_ICON], icon != r[PR_ICON].w);
    }
    text(x, cr, word(HEADING), r[PR_HEADING], (TextBox){.bold = TRUE});
    text(x, cr, request->message, r[PR_MESSAGE], (TextBox){.lines = 3});
    text(x, cr, word("Program:"), r[PR_PROGRAM_LABEL], (TextBox){0});
    text(x, cr, word(request->program), r[PR_PROGRAM], (TextBox){0});
    text(x, cr, word("Action:"), r[PR_ACTION_LABEL], (TextBox){0});
    text(x, cr, request->action, r[PR_ACTION], (TextBox){.lines = 2});

    text(x, cr, word("User name:"), r[PR_USER_LABEL], (TextBox){0});
    field(x, cr, r[PR_USER], "Combobox", "Combobox");
    char *name = plain(prompt_name(prompt), MAX_NAME);
    Rect user = r[PR_USER];
    text(x, cr, name, (Rect){user.x + dpi_px(5, dpi), user.y + dpi_px(3, dpi), user.w - dpi_px(26, dpi), dpi_px(15, dpi)},
         (TextBox){0});
    g_free(name);
    int state = busy ? 3 : prompt->pressed == T_USER && prompt->hover == T_USER ? 2 : prompt->hover == T_USER ? 1 : 0;
    luna_part(luna, cr, "Combobox.DropDownButton", state, r[PR_DROP], dpi);
    luna_glyph(luna, cr, "Combobox.DropDownButton", state, r[PR_DROP], dpi);

    text(x, cr, word("Password:"), r[PR_PASSWORD_LABEL], (TextBox){0});
    field(x, cr, r[PR_PASSWORD], "edit", busy ? "edit.edittext(Disabled)" : "edit");
    password_dots(cr, prompt, r[PR_PASSWORD], dpi);
    if (prompt->error && *prompt->error)
        text(x, cr, prompt->error, r[PR_ERROR], (TextBox){.color = {.65, 0, 0}});

    static const struct {
        int rect;
        Target target;
        const char *label;
    } buttons[] = {{PR_OK, T_OK, "OK"}, {PR_CANCEL, T_CANCEL, "Cancel"}};
    for (int i = 0; i < 2; i++) {
        /* button.bmp: normal, hot, pressed, disabled, the default button. */
        gboolean ok = buttons[i].target == T_OK;
        if (ok && busy)
            state = 3;
        else if (prompt->hover == buttons[i].target)
            state = prompt->pressed == buttons[i].target ? 2 : 1;
        else
            state = ok ? 4 : 0;
        luna_part(luna, cr, "button.pushbutton", state, r[buttons[i].rect], dpi);
        TextBox label = {.center = TRUE};
        if (state == 3)
            luna_color(luna, "button.pushbutton(disabled)", "TextColor", label.color);
        text(x, cr, ok ? buttons[i].label : word(buttons[i].label), r[buttons[i].rect], label);
    }
}

static void fade(Dialog *dialog, guint8 *data, int width, int height)
{
    (void)dialog;
    permission_fade(data, width, height);
}

static gboolean place(Dialog *dialog, const Prompt *prompt, const char *name, Rect *rect)
{
    (void)prompt;
    return permission_place(((XpDialog *)dialog)->rects, name, rect);
}

static const char *problem_of(Dialog *dialog)
{
    return luna_missing(((XpDialog *)dialog)->luna);
}

Dialog *xp_dialog(const char *assets, int dpi, char **problem)
{
    XpDialog *x = g_new0(XpDialog, 1);
    char *theme = g_build_filename(assets, THEME, NULL), *credui = g_build_filename(assets, CREDUI, NULL);
    Resources *resources;
    gsize size_of;
    const guint8 *data;

    x->base = (Dialog){size, target, draw, fade, {58 / 255.0, 110 / 255.0, 165 / 255.0}, problem_of, place};
    x->dpi = dpi;
    permission_layout(dpi, CAPTION, x->rects, &x->width, &x->height);
    x->side = dpi_px(SIDE, dpi);
    x->caption = dpi_px(CAPTION, dpi);
    x->luna = luna_open(theme, problem);
    g_free(theme);
    if (!x->luna)
        return NULL;
    resources = res_open(credui);
    data = resources ? res_find(resources, RT_BITMAP, BANNER, &size_of) : NULL;
    x->banner = data ? bitmap_decode(data, size_of, KEY_NONE, FALSE, FALSE) : NULL;
    if (!x->banner) {
        *problem = g_strdup_printf("%s: no bitmap %d", credui, BANNER);
        g_free(credui);
        return NULL;
    }
    g_free(credui);
    /* 32 pixels at 96 DPI; above that the 48 if XP has it, else the 32 enlarged. */
    if (x->rects[PR_ICON].w >= 48)
        x->icon = padlock(assets, SHELL32, 48);
    if (!x->icon)
        x->icon = padlock(assets, SHELL32, 32);
    if (!x->icon)
        permission_log("%s/%s: no 32-bit padlock; the dialog goes without it", assets, SHELL32);
    return &x->base;
}
