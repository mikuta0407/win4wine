/* The permission prompt in Windows 2000's look (permission.c has the rest).
 *
 * Windows 2000 has no such dialog (nor credui.dll, whose banner XP's and
 * ReactOS's prompts carry): this is our own layout, drawn by the rules of its
 * msgina dialogs as yuyukkuri measured them for PR #14 (greeter/w2kdialog.c):
 * the classic frame and caption, Shut Down's band (msgina's bitmap 101,
 * 413x72, and the strip 103 stretched across the client) on white, the
 * template's font (MS UI Gothic 9 pt in Japanese, Tahoma 8 pt otherwise,
 * unsmoothed), msgina's dialog width (274 dialog units), sunken fields that
 * show the password as asterisks, and the padlock of Windows 2000's
 * shell32.dll. Where the rows go below the band is inferred: XP's prompt's
 * order and spacing (permission-xp.c). ASSETS is w4w extract-win2k's output.
 *
 * The shells before Windows 2000 have it too: NT 4.0's and 3.51's in the look
 * of their own msgina, 95's, 98's and Me's, which have none, in NT 4.0's
 * (98 and Me with their graduated caption), and those of 3.11, 2.11 and 1.01
 * in NT 3.51's black and white. */
#include "classic.h"
#include "luna.h"
#include "permission.h"
#include "pixbuf.h"

#include <string.h>

#define MSGINA "system32/msgina.dll"
#define SHELL32 "system32/shell32.dll"
#define BANNER 101   /* Shut Down's banner, 413x72 */
#define STRIP 103    /* the strip under it, 413x5 */
#define FRAME 3      /* SM_CXDLGFRAME */
#define CAPTION 18   /* SM_CYCAPTION; the client starts one pixel below it */
#define BAND 77      /* the banner and the strip */
#define NT351_KEYS 3  /* NT 3.51's bitmap of the locked workstation */
#define NT4_KEYS 15  /* NT 4.0's msgina has no banner: its keys, 64x64 */

typedef struct {
    Dialog base;
    int dpi;
    gboolean japanese, nt4, nt351;
    const char *family;
    Rect rects[PR_COUNT];
    int width, height, client;
    Bitmap *banner, *strip;
    cairo_surface_t *icon;
    cairo_font_options_t *options;
} W2kDialog;

static void size(Dialog *dialog, const Prompt *prompt, int *width, int *height)
{
    W2kDialog *w = (W2kDialog *)dialog;
    (void)prompt;
    *width = w->width;
    *height = w->height;
}

static Target target(Dialog *dialog, const Prompt *prompt, int x, int y)
{
    (void)prompt;
    return permission_target(((W2kDialog *)dialog)->rects, x, y);
}

static void text(W2kDialog *w, cairo_t *cr, const char *string, Rect rect, TextBox box)
{
    box.family = w->family;
    box.points = w->japanese ? 9 : 8;
    box.dpi = w->dpi;
    box.loose = TRUE;
    box.options = w->options;
    text_box(cr, string, rect, &box);
}

static gboolean flat;   /* Windows NT 3.51's controls: a black line instead of 3D edges */

static void edge(cairo_t *cr, Rect r, const ClassicEdge *e)
{
    if (flat && e == &CLASSIC_SUNKEN) {
        classic_fill(cr, CLASSIC_TEXT, r.x, r.y, r.w, 1);
        classic_fill(cr, CLASSIC_TEXT, r.x, r.y + r.h - 1, r.w, 1);
        classic_fill(cr, CLASSIC_TEXT, r.x, r.y, 1, r.h);
        classic_fill(cr, CLASSIC_TEXT, r.x + r.w - 1, r.y, 1, r.h);
        return;
    }
    if (flat) {
        classic_nt351_button(cr, r.x, r.y, r.w, r.h, e == &CLASSIC_PUSHED);
        return;
    }
    classic_edge(cr, r.x, r.y, r.w, r.h, e);
}

static void draw(Dialog *dialog, cairo_t *cr, const Prompt *prompt)
{
    W2kDialog *w = (W2kDialog *)dialog;
    const Rect *r = w->rects;
    int width = w->width, height = w->height, dpi = w->dpi, frame = dpi_px(FRAME, dpi);
    int top = frame + dpi_px(CAPTION, dpi) + 1, band = dpi_px(BAND, dpi), strip = dpi_px(5, dpi);
    const Request *request = prompt->request;
    gboolean busy = prompt->checking != NULL;

    if (w->nt351) {
        /* A black line, a band in the caption's colour, white. */
        classic_fill(cr, CLASSIC_TEXT, 0, 0, width, height);
        classic_fill(cr, CLASSIC_CAPTION, 1, 1, width - 2, height - 2);
        classic_fill(cr, CLASSIC_TEXT, frame, top - 1, width - 2 * frame, 1);
        classic_fill(cr, CLASSIC_WINDOW, frame, top, width - 2 * frame, height - top - frame);
    } else {
        classic_fill(cr, CLASSIC_FACE, 0, 0, width, height);
        edge(cr, (Rect){0, 0, width, height}, &CLASSIC_FRAMED);
    }
    /* The caption: the active title's gradient, in truncated 16.16 steps as measured. */
    int bar = width - 2 * frame;
    for (int i = 0; i < bar; i++) {
        guint8 color[3];
        for (int k = 0; k < 3; k++)
            color[k] = (guint8)(CLASSIC_CAPTION[k] +
                                (int)((((gint64)(CLASSIC_CAPTION_END[k] - CLASSIC_CAPTION[k]) * 65536 / bar) * i) >> 16));
        classic_fill(cr, color, frame + i, frame, 1, dpi_px(CAPTION, dpi));
    }
    text(w, cr, word(TITLE), (Rect){frame + dpi_px(2, dpi), frame, bar - dpi_px(4, dpi), dpi_px(CAPTION, dpi)},
         (TextBox){.bold = !w->japanese, .middle = TRUE, .center = w->nt351, .color = {1, 1, 1}});
    if (w->banner) {
        /* msgina's band: white, the banner at its left, the strip across its foot. */
        classic_fill(cr, CLASSIC_WINDOW, frame, top, w->client, band);
        stretch(cr, w->banner->surface, (Rect){0, 0, w->banner->width, w->banner->height},
                (Rect){frame, top, dpi_px(w->banner->width, dpi), dpi_px(w->banner->height, dpi)}, dpi != 96);
        cairo_save(cr);
        cairo_translate(cr, frame, top + band - strip);
        cairo_scale(cr, (double)w->client / w->strip->width, (double)strip / w->strip->height);
        cairo_set_source_surface(cr, w->strip->surface, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
        cairo_paint(cr);
        cairo_restore(cr);
    }

    if (w->icon) {
        int icon = cairo_image_surface_get_width(w->icon);
        if (w->nt351)
            stretch(cr, w->icon, (Rect){0, 0, icon, cairo_image_surface_get_height(w->icon)},
                    (Rect){r[PR_ICON].x, r[PR_ICON].y, dpi_px(icon, dpi),
                           dpi_px(cairo_image_surface_get_height(w->icon), dpi)}, dpi != 96);
        else
            stretch(cr, w->icon, (Rect){0, 0, icon, icon}, r[PR_ICON], icon != r[PR_ICON].w);
    }
    text(w, cr, word(HEADING), r[PR_HEADING], (TextBox){.bold = TRUE});
    text(w, cr, request->message, r[PR_MESSAGE], (TextBox){.lines = 3});
    text(w, cr, word("Program:"), r[PR_PROGRAM_LABEL], (TextBox){0});
    text(w, cr, word(request->program), r[PR_PROGRAM], (TextBox){0});
    text(w, cr, word("Action:"), r[PR_ACTION_LABEL], (TextBox){0});
    text(w, cr, request->action, r[PR_ACTION], (TextBox){.lines = 2});

    text(w, cr, word("User name:"), r[PR_USER_LABEL], (TextBox){.middle = TRUE});
    Rect user = r[PR_USER], drop = r[PR_DROP];
    classic_fill(cr, CLASSIC_WINDOW, user.x, user.y, user.w, user.h);
    edge(cr, user, &CLASSIC_SUNKEN);
    char *name = plain(prompt_name(prompt), MAX_NAME);
    text(w, cr, name, (Rect){user.x + dpi_px(4, dpi), user.y + dpi_px(2, dpi), drop.x - user.x - dpi_px(6, dpi),
                             user.h - dpi_px(4, dpi)}, (TextBox){.middle = TRUE});
    g_free(name);
    int pushed = prompt->pressed == T_USER && prompt->hover == T_USER && !busy;
    classic_fill(cr, CLASSIC_FACE, drop.x, drop.y, drop.w, drop.h);
    edge(cr, drop, pushed ? &CLASSIC_PUSHED : &CLASSIC_RAISED);
    /* The arrow: a triangle of 7, 5, 3 and 1 pixels. */
    int ax = drop.x + floor_div(drop.w, 2) + pushed, ay = drop.y + floor_div(drop.h, 2) - 1 + pushed;
    classic_rgb(cr, busy ? CLASSIC_GRAY : CLASSIC_TEXT);
    for (int i = 0; i < 4; i++)
        cairo_rectangle(cr, ax - 3 + i, ay - 1 + i, 7 - 2 * i, 1);
    cairo_fill(cr);

    text(w, cr, word("Password:"), r[PR_PASSWORD_LABEL], (TextBox){.middle = TRUE});
    Rect password = r[PR_PASSWORD];
    classic_fill(cr, busy ? CLASSIC_FACE : CLASSIC_WINDOW, password.x, password.y, password.w, password.h);
    edge(cr, password, &CLASSIC_SUNKEN);
    /* An edit with ES_PASSWORD, as msgina's: an asterisk for each character, the caret behind them. */
    int count = (int)g_utf8_strlen(prompt->password->str, -1), shown = 0;
    PangoLayout *probe = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string(w->family);
    pango_font_description_set_absolute_size(font, floor_div((w->japanese ? 9 : 8) * dpi + 36, 72) * PANGO_SCALE);
    pango_layout_set_font_description(probe, font);
    pango_font_description_free(font);
    pango_cairo_context_set_font_options(pango_layout_get_context(probe), w->options);
    pango_layout_set_text(probe, "*", -1);
    int star, line;
    pango_layout_get_pixel_size(probe, &star, &line);
    g_object_unref(probe);
    Rect inside = {password.x + dpi_px(4, dpi), password.y + dpi_px(2, dpi), password.w - dpi_px(8, dpi),
                   password.h - dpi_px(4, dpi)};
    shown = star > 0 ? MIN(count, inside.w / star - 1) : 0;   /* a long one scrolls: its end stays in sight */
    char *stars = g_strnfill((gsize)MAX(shown, 0), '*');
    TextBox masked = {.middle = TRUE};
    if (busy)
        for (int k = 0; k < 3; k++)
            masked.color[k] = CLASSIC_GRAY[k] / 255.0;
    if (shown > 0)
        text(w, cr, stars, inside, masked);
    g_free(stars);
    if (prompt->ready && !busy && prompt->caret)
        classic_fill(cr, CLASSIC_TEXT, inside.x + star * MAX(shown, 0), inside.y + floor_div(inside.h - line, 2), 1,
                     line);
    if (prompt->error && *prompt->error)
        text(w, cr, prompt->error, r[PR_ERROR], (TextBox){.color = {.65, 0, 0}});

    static const struct {
        int rect;
        Target target;
        const char *label;
    } buttons[] = {{PR_OK, T_OK, "OK"}, {PR_CANCEL, T_CANCEL, "Cancel"}};
    for (int i = 0; i < 2; i++) {
        gboolean ok = buttons[i].target == T_OK;
        Rect b = r[buttons[i].rect], inner = b;
        pushed = prompt->hover == buttons[i].target && prompt->pressed == buttons[i].target && !(ok && busy);
        classic_fill(cr, w->nt351 ? CLASSIC_WINDOW : CLASSIC_FACE, b.x, b.y, b.w, b.h);
        if (ok) {
            /* The default button's black line around its edges. */
            classic_rgb(cr, CLASSIC_TEXT);
            cairo_rectangle(cr, b.x + .5, b.y + .5, b.w - 1, b.h - 1);
            cairo_set_line_width(cr, 1);
            cairo_stroke(cr);
            inner = (Rect){b.x + 1, b.y + 1, b.w - 2, b.h - 2};
        }
        edge(cr, inner, pushed ? &CLASSIC_PUSHED : &CLASSIC_RAISED);
        TextBox label = {.center = TRUE};
        if (ok && busy)
            for (int k = 0; k < 3; k++)
                label.color[k] = CLASSIC_GRAY[k] / 255.0;
        text(w, cr, ok ? buttons[i].label : word(buttons[i].label), (Rect){b.x + pushed, b.y + pushed, b.w, b.h},
             label);
    }
}

/* Windows 2000 has no faded screen behind its dialogs: the screen as it is. */
static void fade(Dialog *dialog, guint8 *data, int width, int height)
{
    (void)dialog, (void)data, (void)width, (void)height;
}

static gboolean place(Dialog *dialog, const Prompt *prompt, const char *name, Rect *rect)
{
    (void)prompt;
    return permission_place(((W2kDialog *)dialog)->rects, name, rect);
}

/* The rows at 96 DPI, from the client area's corner: under the band the
 * padlock and the heading 12 pixels down, as in XP's prompt; CLIENT is the
 * client's width, BAND the band's height, ICON the icon's size. */
static void rows(int client, int band, int icon, Rect rects[PR_COUNT], int *height)
{
    int y = band + 12, right = client - 12, value = 108, left = icon ? 24 + icon : 12;
    rects[PR_BANNER] = (Rect){0, 0, client, band};
    rects[PR_ICON] = (Rect){12, y, icon, icon};
    rects[PR_HEADING] = (Rect){left, y, right - left, 15};
    rects[PR_MESSAGE] = (Rect){left, y + 17, right - left, 45};
    y += 66;
    rects[PR_PROGRAM_LABEL] = (Rect){12, y, value - 16, 15};
    rects[PR_PROGRAM] = (Rect){value, y, right - value, 15};
    y += 16;
    rects[PR_ACTION_LABEL] = (Rect){12, y, value - 16, 15};
    rects[PR_ACTION] = (Rect){value, y, right - value, 30};
    y += 35;
    rects[PR_USER_LABEL] = (Rect){12, y, value - 16, 21};
    rects[PR_USER] = (Rect){value, y, right - value, 21};
    rects[PR_DROP] = (Rect){right - 2 - 17, y + 2, 17, 17};
    y += 28;
    rects[PR_PASSWORD_LABEL] = (Rect){12, y, value - 16, 21};
    rects[PR_PASSWORD] = (Rect){value, y, right - value, 21};
    y += 25;
    rects[PR_ERROR] = (Rect){12, y, right - 12, 15};
    y += 21;
    rects[PR_CANCEL] = (Rect){right - 75, y, 75, 23};
    rects[PR_OK] = (Rect){right - 75 - 8 - 75, y, 75, 23};
    *height = y + 23 + 12;
}

Dialog *w2k_permission_dialog(const char *assets, int dpi, gboolean japanese, char **problem)
{
    W2kDialog *w = g_new0(W2kDialog, 1);
    char *msgina = g_build_filename(assets, MSGINA, NULL), *shell32 = g_build_filename(assets, SHELL32, NULL);
    Resources *resources = res_open(msgina);
    gsize size_of;
    const guint8 *data;

    w->base = (Dialog){size, target, draw, fade, {58 / 255.0, 110 / 255.0, 165 / 255.0}, NULL, place};
    w->dpi = dpi;
    w->japanese = japanese;
    if (resources && (data = res_find(resources, RT_BITMAP, BANNER, &size_of)))
        w->banner = bitmap_decode(data, size_of, KEY_NONE, FALSE, FALSE);
    if (resources && (data = res_find(resources, RT_BITMAP, STRIP, &size_of)))
        w->strip = bitmap_decode(data, size_of, KEY_NONE, FALSE, FALSE);
    /* Windows NT 3.51's (w4w extract-nt351): as NT 4.0's, white, with a bitmap. */
    w->nt351 = resources && !w->banner && !res_find(resources, RT_DIALOG, 1650, &size_of) &&
               res_find(resources, RT_DIALOG, 1000, &size_of);
    /* No msgina: Windows 95's, 98's and Me's files (with 98's Tahoma), or 3.11's and older ones'. */
    char *folder = g_build_filename(assets, "drive_c", NULL);
    char *tahoma = g_build_filename(assets, "drive_c/windows/Fonts/tahoma.ttf", NULL);
    gboolean older = !resources, win9x = older && g_file_test(folder, G_FILE_TEST_IS_DIR);
    gboolean graduated = win9x && g_file_test(tahoma, G_FILE_TEST_IS_REGULAR);
    g_free(tahoma);
    g_free(folder);
    w->nt351 |= older && !win9x;
    if (resources && w->nt351 && (data = res_find(resources, RT_BITMAP, NT351_KEYS, &size_of))) {
        Bitmap *locked = bitmap_decode(data, size_of, KEY_NONE, FALSE, FALSE);
        w->icon = locked ? locked->surface : NULL;
    }
    /* Windows NT 4.0's files (w4w extract-nt4): no banner, its colors, Arial for its bitmap MS Sans Serif. */
    flat = w->nt351;
    w->nt4 = w->nt351 || older || (resources && !w->banner && res_find(resources, RT_DIALOG, 1650, &size_of));
    w->family = japanese ? "MS UI Gothic" : w->nt4 ? "Arial" : "Tahoma";
    if (w->nt4) {
        GdkPixbuf *keys = w->nt351 || older ? NULL : pixbuf_icon(resources, NT4_KEYS, 64);
        if (keys) {
            w->icon = pixbuf_surface(keys);
            g_object_unref(keys);
        }
        classic_nt4();
        if (graduated) {
            /* COLOR_GRADIENTACTIVECAPTION of Windows 98 */
            static const guint8 end[3] = {16, 132, 208};
            memcpy(CLASSIC_CAPTION_END, end, 3);
        }
        w->base.preview[0] = 0, w->base.preview[1] = w->base.preview[2] = 128 / 255.0;
    }
    if (resources)
        res_free(resources);
    if (!w->nt4 && (!w->banner || !w->strip)) {
        *problem = g_strdup_printf("%s: no bitmap %d or %d", msgina, BANNER, STRIP);
        g_free(msgina);
        g_free(shell32);
        return NULL;
    }
    g_free(msgina);
    /* msgina's dialogs are 274 dialog units wide: MS UI Gothic's 7 pixels a
     * unit's four, MS Shell Dlg's 6 (greeter/w2kdialog.c). */
    int client = (274 * (japanese ? 7 : 6) + 2) / 4, height, frame = dpi_px(FRAME, dpi);
    int top = frame + dpi_px(CAPTION, dpi) + 1;
    Rect at96[PR_COUNT];
    rows(client, w->nt4 ? 0 : BAND, older ? 0 : w->nt351 ? 36 : w->nt4 ? 64 : 32, at96, &height);
    for (int i = 0; i < PR_COUNT; i++)
        w->rects[i] = (Rect){frame + dpi_px(at96[i].x, dpi), top + dpi_px(at96[i].y, dpi), dpi_px(at96[i].w, dpi),
                             dpi_px(at96[i].h, dpi)};
    w->client = dpi_px(client, dpi);
    w->width = w->client + 2 * frame;
    w->height = top + dpi_px(height, dpi) + frame;
    /* Windows 2000's padlock: shell32.dll's icon at index 47, as XP's. */
    Resources *shell = w->icon ? NULL : res_open(shell32);
    if (shell) {
        int count, icon = w->rects[PR_ICON].w >= 48 ? 48 : 32;
        ResName *names = res_names(shell, RT_GROUP_ICON, &count);
        GdkPixbuf *pixbuf = count > 47 && !names[47].text ? pixbuf_icon(shell, names[47].number, icon) : NULL;
        if (pixbuf) {
            w->icon = pixbuf_surface(pixbuf);
            g_object_unref(pixbuf);
        }
        res_names_free(names, count);
        res_free(shell);
    }
    if (!w->icon && !older)
        permission_log("%s: no padlock; the dialog goes without it", shell32);
    g_free(shell32);
    w->options = cairo_font_options_create();
    cairo_font_options_set_antialias(w->options, CAIRO_ANTIALIAS_NONE);
    cairo_font_options_set_hint_style(w->options, CAIRO_HINT_STYLE_FULL);
    return &w->base;
}
