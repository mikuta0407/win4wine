/* The permission prompt in ReactOS's classic look (permission.c has the rest):
 * no visual style, the "Windows Standard" colors (classic.c), Tahoma, with the
 * banner of keys of ReactOS's credui.dll (Wine's: bitmap 200, 320x60) and the
 * padlock of its shell32.dll, in XP's layout below a classic caption bar.
 * ASSETS is w4w extract-reactos's output. */
#include "classic.h"
#include "luna.h"
#include "permission.h"

#include <string.h>

#define ROS_CREDUI "resources/credui.dll"
#define ROS_SHELL32 "system32/shell32.dll"
#define ROS_BANNER 200
#define CAPTION (3 + 19)   /* the classic frame's 3 and the caption bar's 19 */

typedef struct {
    Dialog base;
    int dpi;
    Rect rects[PR_COUNT];
    int width, height;
    Bitmap *banner;
    cairo_surface_t *icon;
    cairo_font_options_t *options;
} ClassicDialog;

static void size(Dialog *dialog, const Prompt *prompt, int *width, int *height)
{
    ClassicDialog *c = (ClassicDialog *)dialog;
    (void)prompt;
    *width = c->width;
    *height = c->height;
}

static Target target(Dialog *dialog, const Prompt *prompt, int x, int y)
{
    (void)prompt;
    return permission_target(((ClassicDialog *)dialog)->rects, x, y);
}

/* ReactOS draws Tahoma without smoothing (its default); Japanese with the LiveCD's CJK fallback. */
static void text(ClassicDialog *c, cairo_t *cr, const char *string, Rect rect, TextBox box)
{
    gboolean japanese = !strcmp(session_language(), "ja");
    box.family = japanese ? "Tahoma, Droid Sans Fallback" : "Tahoma";
    box.points = 8;
    box.dpi = c->dpi;
    box.loose = TRUE;
    cairo_save(cr);
    cairo_set_font_options(cr, c->options);   /* Pango takes them from the context */
    text_box(cr, string, rect, &box);
    cairo_restore(cr);
}

static void label(Dialog *dialog, cairo_t *cr, const char *string, Rect rect, TextBox box)
{
    text((ClassicDialog *)dialog, cr, string, rect, box);
}

static void edge(cairo_t *cr, Rect r, const ClassicEdge *e)
{
    classic_edge(cr, r.x, r.y, r.w, r.h, e);
}

void permission_buttons(Dialog *dialog, cairo_t *cr, const Prompt *prompt, const Rect rects[PR_COUNT],
                        void (*label)(Dialog *, cairo_t *, const char *, Rect, TextBox))
{
    static const struct {
        int rect;
        Target target;
        const char *label;
    } buttons[] = {{PR_OK, T_OK, "OK"}, {PR_CANCEL, T_CANCEL, "Cancel"}};
    for (int i = 0; i < 2; i++) {
        gboolean ok = buttons[i].target == T_OK;
        Rect b = rects[buttons[i].rect], inner = b;
        int pushed = prompt->hover == buttons[i].target && prompt->pressed == buttons[i].target &&
                     !(ok && prompt->checking);
        classic_fill(cr, CLASSIC_FACE, b.x, b.y, b.w, b.h);
        if (ok) {
            /* The default button's black line around its edges. */
            classic_rgb(cr, CLASSIC_TEXT);
            cairo_rectangle(cr, b.x + .5, b.y + .5, b.w - 1, b.h - 1);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            inner = (Rect){b.x + 1, b.y + 1, b.w - 2, b.h - 2};
        }
        edge(cr, inner, pushed ? &CLASSIC_PUSHED : &CLASSIC_RAISED);
        TextBox box = {.center = TRUE};
        if (ok && prompt->checking)
            for (int k = 0; k < 3; k++)
                box.color[k] = CLASSIC_GRAY[k] / 255.0;
        label(dialog, cr, ok ? buttons[i].label : word(buttons[i].label), (Rect){b.x + pushed, b.y + pushed, b.w, b.h},
              box);
    }
}

static void draw(Dialog *dialog, cairo_t *cr, const Prompt *prompt)
{
    ClassicDialog *c = (ClassicDialog *)dialog;
    const Rect *r = c->rects;
    int width = c->width, height = c->height, dpi = c->dpi, frame = dpi_px(3, dpi);
    const Request *request = prompt->request;
    gboolean busy = prompt->checking != NULL;

    classic_fill(cr, CLASSIC_FACE, 0, 0, width, height);
    edge(cr, (Rect){0, 0, width, height}, &CLASSIC_FRAMED);
    /* The caption bar: the active title's gradient, its text bold and white. */
    Rect bar = {frame, frame, width - 2 * frame, dpi_px(18, dpi)};
    cairo_pattern_t *gradient = cairo_pattern_create_linear(bar.x, 0, bar.x + bar.w, 0);
    cairo_pattern_add_color_stop_rgb(gradient, 0, CLASSIC_CAPTION[0] / 255.0, CLASSIC_CAPTION[1] / 255.0,
                                     CLASSIC_CAPTION[2] / 255.0);
    cairo_pattern_add_color_stop_rgb(gradient, 1, CLASSIC_CAPTION_END[0] / 255.0, CLASSIC_CAPTION_END[1] / 255.0,
                                     CLASSIC_CAPTION_END[2] / 255.0);
    cairo_set_source(cr, gradient);
    cairo_rectangle(cr, bar.x, bar.y, bar.w, bar.h);
    cairo_fill(cr);
    cairo_pattern_destroy(gradient);
    text(c, cr, word(TITLE), (Rect){bar.x + dpi_px(4, dpi), bar.y + dpi_px(2, dpi), bar.w - dpi_px(8, dpi), dpi_px(15, dpi)},
         (TextBox){.bold = TRUE, .color = {1, 1, 1}});
    stretch(cr, c->banner->surface, (Rect){0, 0, c->banner->width, c->banner->height}, r[PR_BANNER], dpi != 96);

    if (c->icon) {
        int icon = cairo_image_surface_get_width(c->icon);
        stretch(cr, c->icon, (Rect){0, 0, icon, icon}, r[PR_ICON], icon != r[PR_ICON].w);
    }
    text(c, cr, word(HEADING), r[PR_HEADING], (TextBox){.bold = TRUE});
    text(c, cr, request->message, r[PR_MESSAGE], (TextBox){.lines = 3});
    text(c, cr, word("Program:"), r[PR_PROGRAM_LABEL], (TextBox){0});
    text(c, cr, word(request->program), r[PR_PROGRAM], (TextBox){0});
    text(c, cr, word("Action:"), r[PR_ACTION_LABEL], (TextBox){0});
    text(c, cr, request->action, r[PR_ACTION], (TextBox){.lines = 2});

    text(c, cr, word("User name:"), r[PR_USER_LABEL], (TextBox){0});
    Rect user = r[PR_USER], drop = r[PR_DROP];
    classic_fill(cr, CLASSIC_WINDOW, user.x, user.y, user.w, user.h);
    edge(cr, user, &CLASSIC_SUNKEN);
    char *name = plain(prompt_name(prompt), MAX_NAME);
    text(c, cr, name, (Rect){user.x + dpi_px(4, dpi), user.y + dpi_px(3, dpi), user.w - dpi_px(26, dpi), dpi_px(15, dpi)},
         (TextBox){0});
    g_free(name);
    int pushed = prompt->pressed == T_USER && prompt->hover == T_USER && !busy;
    classic_fill(cr, CLASSIC_FACE, drop.x, drop.y, drop.w, drop.h);
    edge(cr, drop, pushed ? &CLASSIC_PUSHED : &CLASSIC_RAISED);
    /* The arrow: a triangle of 7, 5, 3 and 1 pixels. */
    int cx = drop.x + floor_div(drop.w, 2) + pushed, cy = drop.y + floor_div(drop.h, 2) - 1 + pushed;
    classic_rgb(cr, busy ? CLASSIC_GRAY : CLASSIC_TEXT);
    for (int i = 0; i < 4; i++)
        cairo_rectangle(cr, cx - 3 + i, cy - 1 + i, 7 - 2 * i, 1);
    cairo_fill(cr);

    text(c, cr, word("Password:"), r[PR_PASSWORD_LABEL], (TextBox){0});
    Rect password = r[PR_PASSWORD];
    classic_fill(cr, busy ? CLASSIC_FACE : CLASSIC_WINDOW, password.x, password.y, password.w, password.h);
    edge(cr, password, &CLASSIC_SUNKEN);
    password_dots(cr, prompt, password, dpi);
    if (prompt->error && *prompt->error)
        text(c, cr, prompt->error, r[PR_ERROR], (TextBox){.color = {.65, 0, 0}});

    permission_buttons(dialog, cr, prompt, r, label);
}

static void fade(Dialog *dialog, guint8 *data, int width, int height)
{
    (void)dialog;
    permission_fade(data, width, height);
}

static gboolean place(Dialog *dialog, const Prompt *prompt, const char *name, Rect *rect)
{
    (void)prompt;
    return permission_place(((ClassicDialog *)dialog)->rects, name, rect);
}

Dialog *classic_dialog(const char *assets, int dpi, char **problem)
{
    ClassicDialog *c = g_new0(ClassicDialog, 1);
    char *credui = g_build_filename(assets, ROS_CREDUI, NULL);
    Resources *resources = res_open(credui);
    gsize size_of;
    const guint8 *data = resources ? res_find(resources, RT_BITMAP, ROS_BANNER, &size_of) : NULL;

    c->base = (Dialog){size, target, draw, fade, {58 / 255.0, 110 / 255.0, 165 / 255.0}, NULL, place};
    c->dpi = dpi;
    permission_layout(dpi, CAPTION, c->rects, &c->width, &c->height);
    c->banner = data ? bitmap_decode(data, size_of, KEY_NONE, FALSE, FALSE) : NULL;
    if (!c->banner) {
        *problem = g_strdup_printf("%s: no bitmap %d", credui, ROS_BANNER);
        g_free(credui);
        return NULL;
    }
    g_free(credui);
    if (c->rects[PR_ICON].w >= 48)
        c->icon = padlock(assets, ROS_SHELL32, 48);
    if (!c->icon)
        c->icon = padlock(assets, ROS_SHELL32, 32);
    if (!c->icon)
        permission_log("%s/%s: no 32-bit padlock; the dialog goes without it", assets, ROS_SHELL32);
    c->options = cairo_font_options_create();
    cairo_font_options_set_antialias(c->options, CAIRO_ANTIALIAS_NONE);
    cairo_font_options_set_hint_style(c->options, CAIRO_HINT_STYLE_FULL);
    return &c->base;
}
