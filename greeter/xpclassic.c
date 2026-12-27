#include "xpclassic.h"

#include <math.h>
#include <string.h>

#define XP_BLUE       0x5a7edc
#define XP_BLUE_DARK  0x00309c
#define XP_TITLE      0x0a246a
#define XP_FACE       0xd4d0c8
#define XP_WHITE      0xffffff
#define XP_BLACK      0x000000
#define XP_BORDER     0x808080
#define XP_TEXT       0x000000
#define XP_ERROR      0x9b0000

static void color(cairo_t *cr, unsigned int rgb)
{
    cairo_set_source_rgb(cr, ((rgb >> 16) & 255) / 255.0,
                         ((rgb >> 8) & 255) / 255.0, (rgb & 255) / 255.0);
}

static void fill(cairo_t *cr, unsigned int rgb, double x, double y, double w, double h)
{
    color(cr, rgb);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

static void frame(cairo_t *cr, double x, double y, double w, double h,
                  unsigned int light, unsigned int dark)
{
    color(cr, light);
    cairo_move_to(cr, x + w, y);
    cairo_line_to(cr, x, y);
    cairo_line_to(cr, x, y + h);
    cairo_stroke(cr);

    color(cr, dark);
    cairo_move_to(cr, x + w, y + h);
    cairo_line_to(cr, x + w, y);
    cairo_line_to(cr, x, y + h);
    cairo_stroke(cr);
}

static void draw_text(Assets *assets, cairo_t *cr, const char *value,
                     const ResDialog *dialog, int px, double x, double y,
                     double w, double h, unsigned int rgb)
{
    if (!value || !*value)
        return;

    TextStyle style = TEXT_PLAIN;
    style.family = dialog->face;
    Block *block = text_layout(assets, value, px, style);
    if (!block)
        return;

    int tw = 0, th = 0;
    text_size(block, &tw, &th);
    text_draw(cr, block, (int)x, (int)(y + (h - th) / 2), (const guint8[]){
        (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255
    });
    text_free(block);
}

static const char *control_text(Assets *assets, const ResControl *control)
{
    if (control->label_is_number)
        return NULL;
    return control->label;
}

static void draw_control(Assets *assets, cairo_t *cr, const ResDialog *dialog,
                         const ResControl *control, int dpi, int px,
                         double ox, double oy, double scale,
                         const char *username, const char *password,
                         XpClassicFocus focus, gboolean error, gboolean caret)
{
    double x = ox + control->x * scale;
    double y = oy + control->y * scale;
    double w = control->width * scale;
    double h = control->height * scale;
    const char *label = control_text(assets, control);
    char *resource_label = NULL;

    if (control->label_is_number) {
        resource_label = assets_string(assets, MODULE_MSGINA, control->label_number);
        label = resource_label;
    }

    if (!strcmp(control->kind, "Static")) {
        draw_text(assets, cr, label, dialog, px, x, y, w, h, XP_TEXT);
    } else if (!strcmp(control->kind, "Edit")) {
        gboolean user = control->id == 1502;
        gboolean active = user ? focus == XPCLASSIC_USERNAME : focus == XPCLASSIC_PASSWORD;
        fill(cr, XP_WHITE, x, y, w, h);
        frame(cr, x, y, w, h, active ? XP_TITLE : XP_BORDER, XP_WHITE);

        const char *value = user ? username : password;
        char *masked = NULL;
        if (!user && value) {
            gsize length = g_utf8_strlen(value, -1);
            masked = g_strnfill(MIN(length, 127), '*');
            value = masked;
        }
        draw_text(assets, cr, value, dialog, px, x + 4 * scale, y,
                  w - 8 * scale, h, XP_TEXT);
        if (active && caret) {
            TextStyle style = TEXT_PLAIN;
            style.family = dialog->face;
            Block *block = text_layout(assets, value ? value : "", px, style);
            int tw = 0, th = 0;
            if (block) {
                text_size(block, &tw, &th);
                text_free(block);
            }
            color(cr, XP_BLACK);
            cairo_set_line_width(cr, 1);
            cairo_move_to(cr, x + 4 * scale + tw + 1, y + 3 * scale);
            cairo_line_to(cr, x + 4 * scale + tw + 1, y + h - 3 * scale);
            cairo_stroke(cr);
        }
        g_free(masked);
    } else if (!strcmp(control->kind, "Button")) {
        gboolean active = (control->id == 1 && focus == XPCLASSIC_OK) ||
                          (control->id == 2 && focus == XPCLASSIC_CANCEL) ||
                          (control->id == 1501 && focus == XPCLASSIC_SHUTDOWN);
        fill(cr, XP_FACE, x, y, w, h);
        frame(cr, x, y, w, h, XP_WHITE, XP_BORDER);
        if (active) {
            color(cr, XP_TITLE);
            cairo_set_line_width(cr, 1);
            cairo_rectangle(cr, x + 3, y + 3, w - 6, h - 6);
            cairo_stroke(cr);
        }
        draw_text(assets, cr, label, dialog, px, x, y, w, h, XP_TEXT);
    }

    g_free(resource_label);
    (void)dpi;
    (void)error;
}

void xpclassic_draw(Assets *assets, cairo_t *cr, int width, int height, int dpi,
                    const char *username, const char *password,
                    XpClassicFocus focus, gboolean error, gboolean caret)
{
    ResDialog *dialog = assets->logon_dialog;
    if (!dialog)
        return;

    double scale = (double)dpi / 96.0 * 1.5;
    double dw = dialog->width * scale;
    double dh = dialog->height * scale;
    double title = 23.0 * dpi / 96.0;
    double x = floor((width - dw) / 2);
    double y = floor((height - dh - title) / 2);

    cairo_pattern_t *background = cairo_pattern_create_linear(0, 0, width, height);
    cairo_pattern_add_color_stop_rgb(background, 0, 0.35, 0.49, 0.86);
    cairo_pattern_add_color_stop_rgb(background, 1, 0.02, 0.12, 0.48);
    cairo_set_source(cr, background);
    cairo_paint(cr);
    cairo_pattern_destroy(background);

    fill(cr, XP_FACE, x, y, dw, dh + title);
    frame(cr, x, y, dw, dh + title, XP_WHITE, XP_BLACK);

    cairo_pattern_t *caption = cairo_pattern_create_linear(x, y, x + dw, y);
    cairo_pattern_add_color_stop_rgb(caption, 0, 0.04, 0.14, 0.42);
    cairo_pattern_add_color_stop_rgb(caption, 1, 0.16, 0.38, 0.72);
    cairo_rectangle(cr, x + 2, y + 2, dw - 4, title);
    cairo_set_source(cr, caption);
    cairo_fill(cr);
    cairo_pattern_destroy(caption);

    int px = MAX(1, (int)round(dialog->size * dpi / 72.0));
    draw_text(assets, cr, dialog->caption, dialog, px,
              x + 7, y + 2, dw - 14, title - 4, XP_WHITE);

    cairo_save(cr);
    cairo_rectangle(cr, x + 2, y + title, dw - 4, dh - 2);
    cairo_clip(cr);
    for (int i = 0; i < dialog->count; i++)
        draw_control(assets, cr, dialog, &dialog->controls[i], dpi, px,
                     x, y + title, scale, username, password, focus, error, caret);
    cairo_restore(cr);

    if (error) {
        char *message = assets_string(assets, MODULE_MSGINA, 1505);
        draw_text(assets, cr, message ? message : "The password is incorrect.",
                  dialog, px, x + 8, y + title + dh - 20 * scale,
                  dw - 16, 16 * scale, XP_ERROR);
        g_free(message);
    }
}


int xpclassic_control_at(Assets *assets, int width, int height, int dpi, int px, int py)
{
    ResDialog *dialog = assets->logon_dialog;
    if (!dialog)
        return 0;

    double scale = (double)dpi / 96.0 * 1.5;
    double dw = dialog->width * scale;
    double dh = dialog->height * scale;
    double title = 23.0 * dpi / 96.0;
    double ox = floor((width - dw) / 2);
    double oy = floor((height - dh - title) / 2) + title;

    for (int i = 0; i < dialog->count; i++) {
        const ResControl *c = &dialog->controls[i];
        if (strcmp(c->kind, "Edit") && strcmp(c->kind, "Button"))
            continue;

        double x = ox + c->x * scale;
        double y = oy + c->y * scale;
        double w = c->width * scale;
        double h = c->height * scale;

        if (px >= x && px < x + w && py >= y && py < y + h)
            return c->id;
    }
    return 0;
}
