/* Windows 7's Ease of Access window, as its button on the logon and the locked
 * screen opens it (w7ease.h).
 *
 * The texts and the icons come from the user's Utilman.exe and its MUI file,
 * the frame, the buttons and the check boxes from aero.msstyles (aero.c). The
 * layout follows Utilman's own layout file (UIFILE 202: paddings, icons, which
 * string each option shows) and was measured on Windows 7 SP1 in English.
 *
 * Sticky Keys and Filter Keys are the X server's (the keyboard extension's
 * access controls, xwin.c). Narrator, Magnifier, High Contrast and the
 * On-Screen Keyboard are programs of Windows that the logon screen has no
 * counterpart of: they are there, but cannot be chosen. */
#include "w7ease.h"

#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>

#include "aero.h"
#include "pixbuf.h"

/* The window's place and size, its frame, and (from the client area's top left) what is in it */
enum { PLACE = 100, FRAME_SIDE = 8, FRAME_TOP = 30, CLIENT_W = 490, CLIENT_H = 369 };
enum { HEADING_X = 23, HEADING_Y = 9, HELP_Y = 35, ICON_X = 21, ICON_Y = 69, ICON_SIZE = 24, ROW = 45 };
enum { CHECK_X = 48, CHECK_Y = 67, CHECK_SIZE = 13, LABEL_X = 67, LABEL_Y = 60 };
enum { FOOTER_Y = 326, BUTTON_X = 242, BUTTON_Y = 336, BUTTON_W = 76, BUTTON_H = 23, BUTTON_STEP = 81 };
enum { OPTIONS = 6, BUTTONS = 3, FOCUSED_MAX = OPTIONS + BUTTONS };
enum { IDS_TITLE = 300, IDS_HEADING = 1102, IDS_HELP = 1113 };
enum { NOWHERE = -1, OK = OPTIONS, CANCEL, APPLY, CLOSE, TITLE };   /* after the options */

static const struct {
    guint32 text, icon;     /* Utilman's string and icon group */
    unsigned int key_help;  /* 0: nothing here does it */
} OPTION[OPTIONS] = {{1103, 328, 0}, {1136, 327, 0}, {1137, 338, 0}, {1105, 329, 0},
                     {1106, 336, KEY_HELP_STICKY}, {1107, 339, KEY_HELP_FILTER}};
static const guint32 BUTTON_TEXT[BUTTONS] = {1141, 1142, 1143};

struct W7Ease {
    W7Screen *screen;
    Resources *utilman, *strings;
    Aero *aero;
    char *face;
    cairo_surface_t *icons[OPTIONS], *icon;
    int x, y, width, height;            /* the window's place, and the screen's size */
    unsigned int chosen, applied;
    int focus, hover, pressed;
    int drag_x, drag_y;
};

static cairo_surface_t *icon_of(const Resources *resources, guint32 number, int size)
{
    GdkPixbuf *pixbuf = pixbuf_icon(resources, number, size);
    cairo_surface_t *surface = pixbuf ? pixbuf_surface(pixbuf) : NULL;
    if (pixbuf)
        g_object_unref(pixbuf);
    return surface;
}

W7Ease *w7_ease_open(W7Screen *screen, int width, int height, unsigned int key_help, char **problem)
{
    /* Installed, the theme is beside the other files; extracted, in its own folder. */
    char *utilman = w7_file(screen->assets, "Utilman.exe"), *mui = w7_file(screen->assets, "Utilman.exe.mui");
    char *theme = w7_file(screen->assets, "aero.msstyles");
    W7Ease *e = g_new0(W7Ease, 1);

    *problem = NULL;
    if (!theme)
        theme = w7_file(screen->assets, "../themes/Aero/aero.msstyles");
    e->utilman = utilman ? res_open(utilman) : NULL;
    e->strings = mui ? res_open(mui) : NULL;
    if (!e->utilman || !e->strings || !theme)
        *problem = g_strdup_printf("no %s", !e->utilman   ? "Utilman.exe"
                                            : !e->strings ? "Utilman.exe.mui" : "aero.msstyles");
    else
        e->aero = aero_open(theme, problem);
    g_free(utilman);
    g_free(mui);
    g_free(theme);
    if (!e->aero) {
        w7_ease_free(e);
        return NULL;
    }
    e->screen = screen;
    char *font = w7_string(screen->assets, W7_FONT_SMALL);
    e->face = g_strdup(strrchr(font, ';') ? strrchr(font, ';') + 1 : "Segoe UI");
    g_free(font);
    e->icon = icon_of(e->utilman, 1, 16);
    for (int i = 0; i < OPTIONS; i++)
        e->icons[i] = icon_of(e->utilman, OPTION[i].icon, ICON_SIZE);
    e->width = width, e->height = height;
    e->x = MAX(0, MIN(PLACE, width - CLIENT_W - 2 * FRAME_SIDE));
    e->y = MAX(0, MIN(PLACE, height - CLIENT_H - FRAME_TOP - FRAME_SIDE));
    e->chosen = e->applied = key_help;
    e->focus = CANCEL, e->hover = e->pressed = NOWHERE;
    return e;
}

void w7_ease_free(W7Ease *e)
{
    if (!e)
        return;
    if (e->utilman)
        res_free(e->utilman);
    if (e->strings)
        res_free(e->strings);
    for (int i = 0; i < OPTIONS; i++)
        if (e->icons[i])
            cairo_surface_destroy(e->icons[i]);
    if (e->icon)
        cairo_surface_destroy(e->icon);
    if (e->aero)
        aero_free(e->aero);
    g_free(e->face);
    g_free(e);
}

unsigned int w7_ease_key_help(const W7Ease *e)
{
    return e->chosen;
}

/* ---- the layout ------------------------------------------------------------------------------ */

static gboolean enabled(const W7Ease *e, int target)
{
    if (target < OPTIONS)
        return OPTION[target].key_help != 0;
    return (target != OK && target != APPLY) || e->chosen != e->applied;
}

/* A target's rectangle on the screen. */
static Rect rect_of(const W7Ease *e, int target)
{
    int x = e->x + FRAME_SIDE, y = e->y + FRAME_TOP, width = CLIENT_W + 2 * FRAME_SIDE;
    if (target < OPTIONS)
        return (Rect){x + CHECK_X, y + LABEL_Y + target * ROW, CLIENT_W - CHECK_X - HEADING_X, CHECK_SIZE + 10};
    if (target == CLOSE)
        return (Rect){e->x + width - 41, e->y + 10, 31, 17};
    if (target == TITLE)
        return (Rect){e->x, e->y, width, FRAME_TOP};
    return (Rect){x + BUTTON_X + (target - OK) * BUTTON_STEP, y + BUTTON_Y, BUTTON_W, BUTTON_H};
}

static gboolean inside(Rect r, int x, int y)
{
    return r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h;
}

static int target_at(const W7Ease *e, int x, int y)
{
    for (int target = 0; target <= TITLE; target++)
        if (inside(rect_of(e, target), x, y))
            return enabled(e, target) ? target : NOWHERE;
    return NOWHERE;
}

gboolean w7_ease_rect(const W7Ease *e, const char *name, Rect *rect)
{
    static const char *const names[] = {"ok", "cancel", "apply", "close"};
    if (!strcmp(name, "window")) {
        *rect = (Rect){e->x, e->y, CLIENT_W + 2 * FRAME_SIDE, CLIENT_H + FRAME_TOP + FRAME_SIDE};
        return TRUE;
    }
    if (g_str_has_prefix(name, "option:") && atoi(name + 7) >= 0 && atoi(name + 7) < OPTIONS) {
        *rect = rect_of(e, atoi(name + 7));
        return TRUE;
    }
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++)
        if (!strcmp(name, names[i])) {
            *rect = rect_of(e, OK + (int)i);
            return TRUE;
        }
    return FALSE;
}

/* ---- drawing --------------------------------------------------------------------------------- */

/* Utilman's string NUMBER at X, Y (centred in WIDTH when that is positive); its size into SIZE. */
static void text(const W7Ease *e, cairo_t *cr, guint32 number, double points, guint32 color, int x, int y, int width,
                 PangoRectangle *size)
{
    char *string = res_string(e->strings, number);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    cairo_font_options_t *options = cairo_font_options_create();
    PangoRectangle logical;

    /* ClearType, as Windows 7 draws it */
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_SUBPIXEL);
    cairo_font_options_set_subpixel_order(options, CAIRO_SUBPIXEL_ORDER_RGB);
    cairo_font_options_set_hint_style(options, strstr(e->face, "Meiryo") ? CAIRO_HINT_STYLE_SLIGHT
                                                                          : CAIRO_HINT_STYLE_FULL);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    PangoFontDescription *font = pango_font_description_from_string(e->face);
    pango_font_description_set_absolute_size(font, points * 96 / 72 * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, string, -1);
    pango_layout_get_pixel_extents(layout, NULL, &logical);
    if (width > 0)
        x += floor_div(width - logical.width, 2);
    cairo_set_source_rgb(cr, (color >> 16) / 255.0, (color >> 8 & 255) / 255.0, (color & 255) / 255.0);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);
    if (size)
        *size = (PangoRectangle){x, y, logical.width, logical.height};
    g_object_unref(layout);
    g_free(string);
}

static void fill(cairo_t *cr, guint32 color, int x, int y, int width, int height)
{
    cairo_set_source_rgb(cr, (color >> 16) / 255.0, (color >> 8 & 255) / 255.0, (color & 255) / 255.0);
    cairo_rectangle(cr, x, y, width, height);
    cairo_fill(cr);
}

static void paint(cairo_t *cr, cairo_surface_t *surface, int x, int y)
{
    if (surface) {
        cairo_set_source_surface(cr, surface, x, y);
        cairo_paint(cr);
    }
}

/* The dotted rectangle of what has the focus. */
static void focus_rect(cairo_t *cr, Rect r)
{
    for (int i = 0; i < r.w; i += 2) {
        fill(cr, 0, r.x + i, r.y, 1, 1);
        fill(cr, 0, r.x + i, r.y + r.h - 1, 1, 1);
    }
    for (int i = 0; i < r.h; i += 2) {
        fill(cr, 0, r.x, r.y + i, 1, 1);
        fill(cr, 0, r.x + r.w - 1, r.y + i, 1, 1);
    }
}

void w7_ease_draw(W7Ease *e, cairo_t *cr)
{
    enum { DPI = 96, BLACK = 0, GREY = 0x838383 };
    int x = e->x, y = e->y, width = CLIENT_W + 2 * FRAME_SIDE, left = x + FRAME_SIDE, top = y + FRAME_TOP;

    /* The Basic frame of an active window, as no desktop composition runs here. */
    aero_part(e->aero, cr, "Window", 1, 1, (Rect){x, y, width, FRAME_TOP}, DPI);
    aero_part(e->aero, cr, "Window", 7, 1, (Rect){x, top, FRAME_SIDE, CLIENT_H}, DPI);
    aero_part(e->aero, cr, "Window", 8, 1, (Rect){left + CLIENT_W, top, FRAME_SIDE, CLIENT_H}, DPI);
    aero_part(e->aero, cr, "Window", 9, 1, (Rect){x, top + CLIENT_H, width, FRAME_SIDE}, DPI);
    int close = e->pressed == CLOSE && e->hover == CLOSE ? 3 : e->hover == CLOSE ? 2 : 1;
    aero_part(e->aero, cr, "Window", 18, close, rect_of(e, CLOSE), DPI);
    aero_glyph(e->aero, cr, "Window", 18, close, rect_of(e, CLOSE), DPI);
    paint(cr, e->icon, x + 9, y + 10);
    PangoRectangle size;
    text(e, cr, IDS_TITLE, 9, BLACK, x + 30, y + 10, 0, NULL);

    fill(cr, 0xffffff, left, top, CLIENT_W, FOOTER_Y);
    fill(cr, 0xcccccc, left, top + FOOTER_Y, CLIENT_W, 1);
    fill(cr, 0xf0f0f0, left, top + FOOTER_Y + 1, CLIENT_W, CLIENT_H - FOOTER_Y - 1);
    text(e, cr, IDS_HEADING, 12, 0x003399, left + HEADING_X, top + HEADING_Y, 0, NULL);
    text(e, cr, IDS_HELP, 9, BLACK, left + HEADING_X, top + HELP_Y, 0, NULL);
    for (int i = 0; i < OPTIONS; i++) {
        /* CheckBox: unchecked normal, hot, pressed, disabled, then the same checked */
        int state = !enabled(e, i) ? 4 : e->hover != i ? 1 : e->pressed == i ? 3 : 2;
        state += OPTION[i].key_help & e->chosen ? 4 : 0;
        paint(cr, e->icons[i], left + ICON_X, top + ICON_Y + i * ROW);
        aero_glyph(e->aero, cr, "Button", 3, state,
                   (Rect){left + CHECK_X, top + CHECK_Y + i * ROW, CHECK_SIZE, CHECK_SIZE}, DPI);
        text(e, cr, OPTION[i].text, 12, enabled(e, i) ? BLACK : GREY, left + LABEL_X, top + LABEL_Y + i * ROW, 0,
             &size);
        if (e->focus == i)
            focus_rect(cr, (Rect){size.x - 1, size.y, size.width + 2, size.height + 1});
    }
    for (int i = OK; i <= APPLY; i++) {
        /* PushButton: normal, hot, pressed, disabled, defaulted */
        Rect r = rect_of(e, i);
        int state = !enabled(e, i) ? 4 : e->hover == i ? (e->pressed == i ? 3 : 2) : e->focus == i ? 5 : 1;
        aero_part(e->aero, cr, "Button", 1, state, r, DPI);
        text(e, cr, BUTTON_TEXT[i - OK], 9, enabled(e, i) ? BLACK : GREY, r.x, r.y + 4, r.w, NULL);
        if (e->focus == i)
            focus_rect(cr, (Rect){r.x + 3, r.y + 3, r.w - 6, r.h - 6});
    }
}

/* ---- input ----------------------------------------------------------------------------------- */

static EaseAnswer activate(W7Ease *e, int target)
{
    if (target >= 0 && !enabled(e, target))
        return EASE_NOTHING;
    if (target >= 0 && target < OPTIONS)
        e->chosen ^= OPTION[target].key_help;
    else if (target == OK)
        return EASE_OK;
    else if (target == CANCEL || target == CLOSE)
        return EASE_CANCEL;
    else if (target == APPLY) {
        e->applied = e->chosen;
        e->focus = CANCEL;   /* this button is grey now */
        return EASE_APPLY;
    }
    if (!enabled(e, e->focus))
        e->focus = CANCEL;
    return EASE_NOTHING;
}

gboolean w7_ease_motion(W7Ease *e, int x, int y)
{
    if (e->pressed == TITLE) {
        /* Dragged by its title; the title stays on the screen. */
        e->x = CLAMP(x - e->drag_x, -CLIENT_W, e->width - 2 * FRAME_TOP);
        e->y = CLAMP(y - e->drag_y, 0, e->height - FRAME_TOP);
        return TRUE;
    }
    int hover = target_at(e, x, y);
    gboolean changed = hover != e->hover;
    e->hover = hover;
    return changed;
}

void w7_ease_press(W7Ease *e, int x, int y)
{
    e->hover = e->pressed = target_at(e, x, y);
    e->drag_x = x - e->x, e->drag_y = y - e->y;
    if (e->pressed >= 0 && e->pressed <= APPLY)
        e->focus = e->pressed;
}

EaseAnswer w7_ease_release(W7Ease *e, int x, int y)
{
    int pressed = e->pressed;
    e->pressed = NOWHERE;
    e->hover = target_at(e, x, y);
    return pressed >= 0 && e->hover == pressed ? activate(e, pressed) : EASE_NOTHING;
}

EaseAnswer w7_ease_key(W7Ease *e, const char *name, gboolean shift)
{
    gboolean back = !strcmp(name, "ISO_Left_Tab") || (shift && !strcmp(name, "Tab"));
    if (back || !strcmp(name, "Tab")) {
        do
            e->focus = (e->focus + (back ? FOCUSED_MAX - 1 : 1)) % FOCUSED_MAX;
        while (!enabled(e, e->focus));
    } else if (!strcmp(name, "Escape"))
        return EASE_CANCEL;
    else if (!strcmp(name, "space"))
        return activate(e, e->focus);
    else if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter"))
        return activate(e, e->focus < OPTIONS ? OK : e->focus);   /* OK is the default button */
    return EASE_NOTHING;
}
