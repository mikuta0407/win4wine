/* The controls, in the classic look or with the theme, as the Qt style draws
 * them (qt/style.cpp and qt/themed.cpp, measured on the real controls). */
#include "look.h"
#include <string.h>

/* A theme's button states */
enum { T_NORMAL = 1, T_HOT, T_PRESSED, T_DISABLED };

static int step_of(int state)
{
    return state & DISABLED ? T_DISABLED : state & DOWN ? T_PRESSED : state & HOT ? T_HOT : T_NORMAL;
}

/* ---- Strokes ---- */

static void color(cairo_t *cr, guint32 c)
{
    cairo_set_source_rgb(cr, (c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0);
}

void fill(cairo_t *cr, int x, int y, int w, int h, guint32 c)
{
    if (w <= 0 || h <= 0)
        return;
    color(cr, c);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

void fill_box(cairo_t *cr, Box b, guint32 c)
{
    fill(cr, b.x, b.y, b.w, b.h, c);
}

void frame(cairo_t *cr, Box b, guint32 top_left, guint32 bottom_right)
{
    if (b.w < 1 || b.h < 1)
        return;
    fill(cr, b.x, b.y, b.w - 1, 1, top_left);
    fill(cr, b.x, b.y, 1, b.h - 1, top_left);
    fill(cr, b.x, b.y + b.h - 1, b.w, 1, bottom_right);
    fill(cr, b.x + b.w - 1, b.y, 1, b.h, bottom_right);
}

enum { RAISED, RAISED_SOFT, SUNKEN, SUNKEN_SOFT, ETCHED };

static void edge(cairo_t *cr, Box b, int kind)
{
    const Box inner = inset(b, 1, 1, 1, 1);
    switch (kind) {
    case RAISED: frame(cr, b, look.light, look.dk_shadow); frame(cr, inner, look.hilight, look.shadow); break;
    case RAISED_SOFT: frame(cr, b, look.hilight, look.dk_shadow); frame(cr, inner, look.light, look.shadow); break;
    case SUNKEN: frame(cr, b, look.shadow, look.hilight); frame(cr, inner, look.dk_shadow, look.light); break;
    case SUNKEN_SOFT: frame(cr, b, look.dk_shadow, look.hilight); frame(cr, inner, look.shadow, look.light); break;
    case ETCHED: frame(cr, b, look.shadow, look.hilight); frame(cr, inner, look.hilight, look.shadow); break;
    }
}

/* GDI's dithered brush: every other pixel */
static void dither(cairo_t *cr, Box b, guint32 even, guint32 odd)
{
    if (b.w <= 0 || b.h <= 0)
        return;
    guint32 pixels[4] = { even | 0xff000000u, odd | 0xff000000u, odd | 0xff000000u, even | 0xff000000u };
    cairo_surface_t *s = cairo_image_surface_create_for_data((unsigned char *)pixels, CAIRO_FORMAT_RGB24, 2, 2, 8);
    cairo_pattern_t *p = cairo_pattern_create_for_surface(s);
    cairo_pattern_set_extend(p, CAIRO_EXTEND_REPEAT);
    cairo_pattern_set_filter(p, CAIRO_FILTER_NEAREST);
    cairo_save(cr);
    cairo_set_source(cr, p);
    cairo_rectangle(cr, b.x, b.y, b.w, b.h);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_pattern_destroy(p);
    /* The drawing may be recorded with the surface still in it. */
    cairo_surface_finish(s);
    cairo_surface_destroy(s);
}

static const char *const check_mark[] = { "......#", ".....##", "#...###", "##.###.", "#####..", ".###...", "..#....", NULL };
static const char *const menu_check[] = { ".....#", "#...##", "##.###", "#####.", ".###..", "..#...", NULL };
static const char *const menu_dot[] = { ".##.", "####", "####", ".##.", NULL };
/* s: shadow, D: dark shadow, L: light, W: highlight, f: the inside */
static const char *const radio_ring[] = {
    "....ssss....", "..ssDDDDss..", ".ssDffffDLW.", ".sDffffffLW.", "sDffffffffLW", "sDffffffffLW",
    "sDffffffffLW", "sDffffffffLW", ".sDffffffLW.", ".WWLffffLWW.", "..WWLLLLWW..", "....WWWW....",
};

/* At other DPIs, whole multiples keep the shapes sharp. */
static int multiple(void)
{
    return MAX(1, look.dpi / 96);
}

static void glyph(cairo_t *cr, int x, int y, const char *const *rows, guint32 c)
{
    const int scale = multiple();
    for (int j = 0; rows[j]; j++)
        for (int i = 0; rows[j][i]; i++)
            if (rows[j][i] == '#')
                fill(cr, x + i * scale, y + j * scale, scale, scale, c);
}

static void triangle(cairo_t *cr, Box b, int direction, guint32 c)
{
    const int side = MIN(b.w, b.h), rows = side >= 12 ? side / 4 : side >= 7 ? 3 : 2, big = side >= 12;
    const int middle_x = b.x + (b.w - 1) / 2, middle_y = b.y + (b.h - 1) / 2;
    const int over_x = (b.w - rows) / 2, over_y = (b.h - rows) / 2;
    for (int i = 0; i < rows; i++)
        switch (direction) {
        case UP: fill(cr, middle_x - i, b.y + over_y - big + i, 2 * i + 1, 1, c); break;
        case DOWNWARDS: fill(cr, middle_x - i, b.y + over_y + rows - 1 - i, 2 * i + 1, 1, c); break;
        case LEFT: fill(cr, b.x + over_x - big + i, middle_y - i, 1, 2 * i + 1, c); break;
        case RIGHT: fill(cr, b.x + over_x + rows - 1 - i, middle_y - i, 1, 2 * i + 1, c); break;
        }
}

void draw_arrow(cairo_t *cr, Box b, int direction, int state, guint32 c)
{
    if (state & DISABLED && !look.theme) {
        triangle(cr, inset(b, 1, 1, -1, -1), direction, look.hilight);
        c = look.shadow;
    } else if (state & DISABLED) {
        c = look.gray_text;
    }
    triangle(cr, b, direction, c);
}

/* DFC_SCROLL */
static void arrow_button(cairo_t *cr, Box b, int direction, int state)
{
    fill_box(cr, b, look.face);
    if (state & DOWN && !(state & DISABLED)) {
        frame(cr, b, look.shadow, look.shadow);
        draw_arrow(cr, inset(b, 1, 1, -1, -1), direction, state, look.button_text);
    } else {
        edge(cr, b, state & DISABLED ? RAISED_SOFT : RAISED);
        draw_arrow(cr, b, direction, state, look.button_text);
    }
}

/* DrawFocusRect inverts every other pixel. */
void draw_focus(cairo_t *cr, Box b, guint32 background)
{
    if (b.w < 2 || b.h < 2)
        return;
    color(cr, ~background & 0xffffff);
    for (int x = 0; x < b.w; x++) {
        if (!(x & 1))
            cairo_rectangle(cr, b.x + x, b.y, 1, 1);
        if (!((x + b.h - 1) & 1))
            cairo_rectangle(cr, b.x + x, b.y + b.h - 1, 1, 1);
    }
    for (int y = 1; y < b.h - 1; y++) {
        if (!(y & 1))
            cairo_rectangle(cr, b.x, b.y + y, 1, 1);
        if (!((y + b.w - 1) & 1))
            cairo_rectangle(cr, b.x + b.w - 1, b.y + y, 1, 1);
    }
    cairo_fill(cr);
}

/* ---- Buttons ---- */

void draw_button(cairo_t *cr, Box b, int state)
{
    if (look.theme) {
        theme_draw(look.theme, cr, b, "button", 1, state & DISABLED ? T_DISABLED : state & (DOWN | ON) ? T_PRESSED
                   : state & HOT ? T_HOT : state & (DEFAULT | FOCUS) ? 5 : T_NORMAL);
        return;
    }
    fill_box(cr, b, look.face);
    if (state & (DEFAULT | FOCUS) && !(state & (DOWN | DISABLED))) {
        frame(cr, b, look.window_frame, look.window_frame);
        b = inset(b, 1, 1, 1, 1);
    }
    if (state & ON && !(state & DOWN))
        dither(cr, b, look.hilight, look.face);
    edge(cr, b, state & (DOWN | ON) ? SUNKEN_SOFT : RAISED_SOFT);
}

void draw_tool_button(cairo_t *cr, Box b, int state)
{
    if (look.theme) {
        const int s = step_of(state);
        theme_draw(look.theme, cr, b, "toolbar", 1, state & ON && s < T_PRESSED ? (s == T_HOT ? 6 : 5) : s);
        return;
    }
    if (state & ON && !(state & (DOWN | HOT)))
        dither(cr, b, look.hilight, look.face);
    if (state & (ON | DOWN))
        frame(cr, b, look.shadow, look.hilight);
    else if (state & HOT && !(state & DISABLED))
        frame(cr, b, look.hilight, look.shadow);
}

int check_size(bool radio)
{
    return look.theme ? MAX(9, theme_size(look.theme, "button", radio ? 2 : 3, 1).w) : px(13);
}

void draw_check(cairo_t *cr, Box b, bool radio, int state)
{
    const int side = check_size(radio), scale = multiple();
    b = centered(b, side, side);
    if (look.theme) {
        theme_draw(look.theme, cr, b, "button", radio ? 2 : 3, step_of(state) + (state & MIXED && !radio ? 8 : state & (ON | MIXED) ? 4 : 0));
        return;
    }
    const guint32 inside = state & (DISABLED | DOWN) ? look.face : look.window;
    if (radio) {
        const int x = b.x + (b.w - 11 * scale) / 2, y = b.y + (b.h - 11 * scale) / 2;
        for (int j = 0; j < 12; j++)
            for (int i = 0; i < 12; i++) {
                const char c = radio_ring[j][i];
                if (c != '.')
                    fill(cr, x + i * scale, y + j * scale, scale, scale, c == 's' ? look.shadow : c == 'D' ? look.dk_shadow
                         : c == 'L' ? look.light : c == 'W' ? look.hilight : inside);
            }
        if (state & (ON | MIXED))
            glyph(cr, x + 4 * scale, y + 4 * scale, menu_dot, state & (DISABLED | MIXED) ? look.shadow : look.window_text);
        return;
    }
    if (state & MIXED && !(state & DISABLED))
        dither(cr, inset(b, 2, 2, 2, 2), look.hilight, look.face);
    else
        fill_box(cr, inset(b, 2, 2, 2, 2), inside);
    edge(cr, b, SUNKEN);
    if (state & (ON | MIXED))
        glyph(cr, b.x + (b.w - 7 * scale) / 2, b.y + (b.h - 7 * scale) / 2, check_mark,
              state & (DISABLED | MIXED) ? look.shadow : look.window_text);
}

/* ---- Fields and lists ---- */

/* An edit control's border, two pixels wide; the inside is not touched. */
void draw_field_border(cairo_t *cr, Box b, int state, int scrolls)
{
    if (!look.theme) {
        edge(cr, b, SUNKEN);
        return;
    }
    const Theme *t = look.theme;
    if (theme_has(t, "edit", 6)) {
        /* EP_EDITBORDER_NOSCROLL, _HSCROLL, _VSCROLL, _HVSCROLL */
        const int s = state & DISABLED ? T_DISABLED : state & FOCUS ? 3 : state & HOT ? T_HOT : T_NORMAL;
        const Box in = inset(b, 2, 2, 2, 2);
        cairo_save(cr);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_rectangle(cr, b.x, b.y, b.w, b.h);
        if (in.w > 0 && in.h > 0)
            cairo_rectangle(cr, in.x, in.y, in.w, in.h);
        cairo_clip(cr);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
        theme_draw(t, cr, b, "edit", 6 + scrolls, s);
        cairo_restore(cr);
        return;
    }
    const int s = state & DISABLED ? T_DISABLED : T_NORMAL;
    const guint32 line = theme_color(t, "edit", 1, s, "bordercolor", look.shadow);
    frame(cr, b, line, line);
    if (s == T_DISABLED) {
        const guint32 ring = theme_color(t, "edit", 1, s, "fillcolor", look.face);
        frame(cr, inset(b, 1, 1, 1, 1), ring, ring);
    }
}

void draw_field(cairo_t *cr, Box b, int state, int scrolls)
{
    fill_box(cr, inset(b, 1, 1, 1, 1), state & DISABLED ? look.face : look.window);
    draw_field_border(cr, b, state, scrolls);
}

void draw_view_border(cairo_t *cr, Box b, bool tree, guint32 inside)
{
    if (!look.theme) {
        edge(cr, b, SUNKEN);
        return;
    }
    const guint32 line = theme_color(look.theme, tree ? "treeview" : "listbox", 0, 0, "bordercolor", look.shadow);
    frame(cr, b, line, line);
    frame(cr, inset(b, 1, 1, 1, 1), inside, inside);
}

int combo_border(bool editable)
{
    return !look.theme ? 2 : look.modern && editable ? 2 : 1;
}

void draw_combo(cairo_t *cr, Box b, Box arrow, bool editable, int state, int arrow_state)
{
    const Theme *t = look.theme;
    if (!t) {
        const Box in = inset(b, 2, 2, 2, 2);
        edge(cr, b, SUNKEN);
        fill_box(cr, in, state & DISABLED ? look.face : look.window);
        if (!editable && state & FOCUS && !(state & (DISABLED | DOWN | ON))) {
            const bool left = arrow.x < b.x + b.w / 2;
            const Box field = left ? box(arrow.x + arrow.w + 1, in.y + 1, in.x + in.w - arrow.x - arrow.w - 2, in.h - 2)
                                   : box(in.x + 1, in.y + 1, arrow.x - in.x - 2, in.h - 2);
            fill_box(cr, field, look.highlight);
            draw_focus(cr, field, look.highlight);
        }
        arrow_button(cr, arrow, DOWNWARDS, arrow_state);
        return;
    }
    const int s = step_of(state | (state & ON ? DOWN : 0) | arrow_state);
    if (theme_has(t, "combobox", 5) && !editable) {
        /* One button with an arrow on it */
        theme_draw(t, cr, b, "combobox", 5, s);
        theme_draw(t, cr, arrow, "combobox", 6, state & DISABLED ? T_DISABLED : T_NORMAL);
        if (state & FOCUS && !(state & (DISABLED | ON)))
            draw_focus(cr, arrow.x < b.x + b.w / 2 ? box(arrow.x + arrow.w + 3, b.y + 3, b.x + b.w - arrow.x - arrow.w - 6, b.h - 6)
                                                   : box(b.x + 3, b.y + 3, arrow.x - b.x - 6, b.h - 6), look.face);
        return;
    }
    fill_box(cr, b, theme_color(t, "combobox", 0, state & DISABLED ? T_DISABLED : T_NORMAL, "bordercolor", look.shadow));
    fill_box(cr, inset(b, 1, 1, 1, 1), state & DISABLED ? theme_color(t, "combobox", 0, T_DISABLED, "fillcolor", look.face) : look.window);
    if (state & DISABLED) {
        fill_box(cr, box(b.x + 3, b.y + 3, b.w - 7 - arrow.w, b.h - 6), look.face);
    } else if (!editable && state & FOCUS && !(state & ON)) {
        const Box field = arrow.x < b.x + b.w / 2 ? box(arrow.x + arrow.w + 1, b.y + 3, b.x + b.w - arrow.x - arrow.w - 4, b.h - 6)
                                                  : box(b.x + 3, b.y + 3, arrow.x - b.x - 4, b.h - 6);
        fill_box(cr, field, look.highlight);
        draw_focus(cr, field, look.highlight);
    }
    theme_draw(t, cr, arrow, "combobox", 1, editable ? step_of(arrow_state) : s);
}

int spin_width(void)
{
    return px(look.theme ? 15 : 14);
}

int spin_border(void)
{
    return look.theme ? 1 : 2;
}

void draw_spin(cairo_t *cr, Box b, int state)
{
    if (look.theme && look.modern && !(state & DISABLED)) {
        const guint32 line = theme_color(look.theme, "edit", 0, 0, "bordercolor", look.shadow);
        fill_box(cr, inset(b, 1, 1, 1, 1), look.window);
        frame(cr, b, line, line);
        return;
    }
    draw_field(cr, b, state, 0);
}

void draw_spin_button(cairo_t *cr, Box b, bool up, int state)
{
    if (look.theme) {
        theme_draw(look.theme, cr, b, "spin", up ? 1 : 2, step_of(state));
        return;
    }
    /* The buttons are 12 wide, with 2 of the face's color before them. */
    const int gap = px(2);
    fill_box(cr, b, look.face);
    arrow_button(cr, inset(b, gap, 0, 0, 0), up ? UP : DOWNWARDS, state);
}

/* ---- Scroll bars ---- */

void draw_scroll_track(cairo_t *cr, Box b, bool vertical, bool after, int state)
{
    if (look.theme)
        theme_draw(look.theme, cr, b, "scrollbar", (vertical ? 6 : 4) + !after, step_of(state));
    else if (state & DOWN)
        dither(cr, b, ~look.face & 0xffffff, ~look.hilight & 0xffffff);
    else if (look.scroll_bar == look.face)
        dither(cr, b, look.face, look.hilight);
    else
        fill_box(cr, b, look.scroll_bar);
}

void draw_scroll_thumb(cairo_t *cr, Box b, bool vertical, int state)
{
    if (!look.theme) {
        fill_box(cr, b, look.face);
        edge(cr, b, RAISED);
        return;
    }
    const Theme *t = look.theme;
    const int s = step_of(state) == T_NORMAL && look.modern && state & AROUND ? 5 : step_of(state), grip = vertical ? 9 : 8;
    theme_draw(t, cr, b, "scrollbar", vertical ? 3 : 2, s);
    const Box size = theme_size(t, "scrollbar", grip, 1);
    if (theme_has(t, "scrollbar", grip) && size.w + (vertical ? 0 : 4) <= b.w && size.h + (vertical ? 4 : 0) <= b.h)
        theme_draw(t, cr, b, "scrollbar", grip, s);
}

void draw_scroll_arrow(cairo_t *cr, Box b, int direction, int state)
{
    if (!look.theme) {
        arrow_button(cr, b, direction, state);
        return;
    }
    const int s = step_of(state);
    theme_draw(look.theme, cr, b, "scrollbar", 1, s == T_NORMAL && look.modern && state & AROUND ? 17 + direction : s + 4 * direction);
}

/* ---- Sliders ---- */

void slider_size(bool vertical, bool pointed, int *length, int *depth)
{
    const Box b = look.theme ? theme_size(look.theme, "trackbar", vertical ? 8 : 4, 1) : box(0, 0, 0, 0);
    (void)pointed; /* as long and as deep as the plain one, in Windows' own themes too */
    *length = b.w ? (vertical ? b.h : b.w) : px(11) | 1;
    *depth = b.w ? (vertical ? b.w : b.h) : px(21);
}

void draw_slider_track(cairo_t *cr, Box b, bool vertical)
{
    if (look.theme) {
        theme_draw(look.theme, cr, b, "trackbar", vertical ? 2 : 1, 1);
        return;
    }
    fill_box(cr, b, look.face);
    edge(cr, b, SUNKEN);
}

guint32 tick_color(void)
{
    return look.theme ? theme_color(look.theme, "trackbar", 9, 1, "color", look.dk_shadow) : look.dk_shadow;
}

typedef struct { cairo_t *cr; Box b; bool vertical, turned; int depth; } Thumb;

/* (along, across) from the thumb's blunt end */
static Box thumb_part(const Thumb *t, int along, int across, int n, int d)
{
    const int at = t->turned ? t->depth - across - d : across;
    return t->vertical ? box(t->b.x + at, t->b.y + along, d, n) : box(t->b.x + along, t->b.y + at, n, d);
}

void draw_slider_thumb(cairo_t *cr, Box b, bool vertical, int points, int state)
{
    if (look.theme) {
        const int s = state & DISABLED ? 5 : state & DOWN ? T_PRESSED : state & HOT ? T_HOT : state & FOCUS ? 4 : T_NORMAL;
        /* TKP_THUMB, _THUMBBOTTOM, _THUMBTOP, and _THUMBVERT, _THUMBLEFT, _THUMBRIGHT */
        theme_draw(look.theme, cr, b, "trackbar", (vertical ? 6 : 3) + (!points ? 0 : vertical ? (points < 0 ? 1 : 2) : points > 0 ? 1 : 2), s);
        return;
    }
    const int length = vertical ? b.h : b.w, depth = vertical ? b.w : b.h, middle = length / 2, point = points ? middle : 0;
    const Thumb t = { cr, b, vertical, points < 0, depth };
    const bool faint = state & (DISABLED | DOWN);
    const int body = depth - point - 1;
    for (int i = -1; i < MAX(point, 1); i++) {
        const Box part = i < 0 ? thumb_part(&t, 0, 0, length, body)
                         : point ? thumb_part(&t, i + 1, body + i, length - 2 * (i + 1), 1) : thumb_part(&t, 0, body, length, 1);
        if (faint)
            dither(cr, part, look.hilight, look.face);
        else
            fill_box(cr, part, look.face);
    }
    if (!point) {
        edge(cr, b, RAISED_SOFT);
        return;
    }
    fill_box(cr, thumb_part(&t, 0, 0, length - 1, 1), t.turned ? look.dk_shadow : look.hilight);
    if (t.turned)
        fill_box(cr, thumb_part(&t, 1, 1, length - 2, 1), look.shadow);
    fill_box(cr, thumb_part(&t, 0, 0, 1, body), look.hilight);
    fill_box(cr, thumb_part(&t, length - 1, 0, 1, body), look.dk_shadow);
    fill_box(cr, thumb_part(&t, length - 2, 1, 1, body - 1), look.shadow);
    for (int i = 0; i < point; i++) {
        fill_box(cr, thumb_part(&t, i + 1, body + i, 1, 1), look.hilight);
        if (length - 3 - i > i + 1)
            fill_box(cr, thumb_part(&t, length - 3 - i, body + i, 1, 1), look.shadow);
        fill_box(cr, thumb_part(&t, length - 2 - i, body + i, 1, 1), look.dk_shadow);
    }
    fill_box(cr, thumb_part(&t, middle, depth - 1, 1, 1), look.dk_shadow);
}

/* ---- Progress bars ---- */

void draw_progress_track(cairo_t *cr, Box b, bool vertical)
{
    if (look.theme)
        theme_draw(look.theme, cr, b, "progress", (theme_has(look.theme, "progress", 5) ? 11 : 1) + vertical, 1);
    else
        frame(cr, b, look.shadow, look.hilight);
}

/* CLOCK: milliseconds, for the busy one */
void draw_progress(cairo_t *cr, Box b, bool vertical, bool reverse, double fraction, gint64 clock)
{
    const Theme *t = look.theme;
    const bool smooth = t && theme_has(t, "progress", 5);
    draw_progress_track(cr, b, vertical);
    const Box in = smooth ? b : !t ? inset(b, 2, 2, 2, 2) : vertical ? inset(b, 3, 4, 3, 4) : inset(b, 4, 3, 4, 3);
    const int length = vertical ? in.h : in.w, depth = vertical ? in.w : in.h;
    if (length <= 0 || depth <= 0)
        return;
    reverse = reverse != vertical; /* upwards */
#define PART(from, size) (vertical ? box(in.x, in.y + (reverse ? length - (from) - (size) : (from)), depth, (size)) \
                                   : box(in.x + (reverse ? length - (from) - (size) : (from)), in.y, (size), depth))
    const int done = fraction >= 0 ? (int)(MIN(fraction, 1) * length + 0.5) : 0;
    cairo_save(cr);
    cairo_rectangle(cr, in.x, in.y, in.w, in.h);
    cairo_clip(cr);
    if (smooth && fraction >= 0) {
        theme_draw(t, cr, PART(0, done), "progress", 5 + vertical, 1);
    } else if (smooth) {
        /* A light going round */
        const int size = MAX(1, theme_size(t, "progress", vertical ? 10 : 8, 1).w);
        const int at = (int)(clock / 8 % (length + size)) - size;
        theme_draw(t, cr, PART(at, size), "progress", vertical ? 10 : 8, 1);
    } else {
        const int chunk = !t ? MAX(1, depth * 2 / 3) : CLAMP(theme_number(t, "progress", 0, 0, "progresschunksize", 6), 1, 1000);
        const int step = chunk + (!t ? 2 : CLAMP(theme_number(t, "progress", 0, 0, "progressspacesize", 2), 0, 1000));
        const int all = MAX(1, (length + step - 1) / step), count = fraction >= 0 ? (done + step - 1) / step : 5;
        for (int i = 0; i < count; i++) {
            const int at = (fraction >= 0 ? i : (int)((clock / 100 + i) % all)) * step, size = MIN(chunk, length - at);
            if (size <= 0)
                continue;
            if (t)
                theme_draw(t, cr, PART(at, chunk), "progress", 3 + vertical, 1);
            else
                fill_box(cr, PART(at, size), look.highlight);
        }
    }
#undef PART
    cairo_restore(cr);
}

/* ---- Tabs, groups, headers ---- */

void draw_tab(cairo_t *cr, Box b, int side, bool first, bool last, int state)
{
    const bool selected = state & ON, vertical = side >= LEFT_SIDE, far = side == BOTTOM_SIDE || side == RIGHT_SIDE;
    const int length = vertical ? b.h : b.w, depth = vertical ? b.w : b.h;
    /* Drawn for tabs on top, and turned: (along, deep) from the outer corner */
    cairo_save(cr);
    cairo_matrix_t turn;
    if (vertical)
        cairo_matrix_init(&turn, 0, 1, far ? -1 : 1, 0, far ? b.x + b.w : b.x, b.y);
    else
        cairo_matrix_init(&turn, 1, 0, 0, far ? -1 : 1, b.x, far ? b.y + b.h : b.y);
    cairo_transform(cr, &turn);
    if (look.theme) {
        const Box tab = selected ? box(first ? 0 : -2, 0, length + (first ? 0 : 2) + (last ? 0 : 2), depth)
                                 : box(first ? 2 : 0, 2, length - (first ? 2 : 0) - (last ? 3 : 0), depth - 3);
        theme_draw(look.theme, cr, tab, "tab", (selected ? 5 : 1) + (first && last ? 3 : first ? 1 : 0),
                   selected ? 3 : state & DISABLED ? 4 : state & HOT ? 2 : 1);
    } else {
        const int from = selected ? (first ? 0 : -2) : first ? 2 : 0;
        const int to = length - 1 + (selected ? (last ? 0 : 2) : last ? -2 : 0);
        const int top = selected ? 0 : 2, bottom = depth - 1 - !selected;
        fill(cr, from + 1, top + 1, to - from - 1, bottom - top, look.face);
        fill(cr, from, top + 2, 1, bottom - top - 1, look.hilight);
        fill(cr, from + 1, top + 1, 1, 1, look.hilight);
        fill(cr, from + 2, top, to - from - 3, 1, far ? look.dk_shadow : look.hilight);
        if (far)
            fill(cr, from + 2, top + 1, to - from - 3, 1, look.shadow);
        fill(cr, to - 1, top + 1, 1, 1, look.dk_shadow);
        fill(cr, to - 1, top + 2, 1, bottom - top - 1, look.shadow);
        fill(cr, to, top + 2, 1, bottom - top - 1, look.dk_shadow);
    }
    cairo_restore(cr);
}

void draw_tab_pane(cairo_t *cr, Box b)
{
    if (look.theme) {
        theme_draw(look.theme, cr, b, "tab", 9, 1);
        return;
    }
    fill_box(cr, b, look.face);
    edge(cr, b, RAISED_SOFT);
}

void draw_group(cairo_t *cr, Box b, int state)
{
    if (look.theme)
        theme_draw(look.theme, cr, b, "button", 4, state & DISABLED ? 2 : 1);
    else
        edge(cr, b, ETCHED);
}

void draw_header(cairo_t *cr, Box b, int state, bool sorted)
{
    if (look.theme) {
        theme_draw(look.theme, cr, b, "header", 1, (state & DOWN ? 3 : state & HOT && !(state & DISABLED) ? 2 : 1) + (sorted && look.modern ? 3 : 0));
        return;
    }
    fill_box(cr, b, look.face);
    if (state & DOWN)
        frame(cr, b, look.shadow, look.shadow);
    else
        edge(cr, b, RAISED_SOFT);
}

void draw_sort_arrow(cairo_t *cr, Box b, bool up)
{
    if (look.modern) {
        const Box size = theme_size(look.theme, "header", 4, 1);
        theme_draw(look.theme, cr, centered(b, size.w, size.h), "header", 4, up ? 1 : 2);
        return;
    }
    /* Explorer's: a flat gray triangle */
    const int x = b.x + (b.w - 1) / 2, y = b.y + (b.h - 1) / 2 - 2;
    for (int i = 0; i < 4; i++)
        fill(cr, x - i, up ? y + i : y + 3 - i, 2 * i + 1, 1, look.shadow);
}

void draw_expander(cairo_t *cr, Box b, bool open)
{
    if (look.theme) {
        const Box size = theme_size(look.theme, "treeview", 2, 1);
        if (size.w) {
            theme_draw(look.theme, cr, centered(b, size.w, size.h), "treeview", 2, open ? 2 : 1);
            return;
        }
    }
    const int side = px(9) | 1;
    b = centered(b, side, side);
    fill_box(cr, b, look.window);
    frame(cr, b, look.shadow, look.shadow);
    fill(cr, b.x + 2, b.y + side / 2, side - 4, 1, look.window_text);
    if (!open)
        fill(cr, b.x + side / 2, b.y + 2, 1, side - 4, look.window_text);
}

/* ---- Menus ---- */

static bool theme_menus(void)
{
    return look.theme && theme_has(look.theme, "menu", 14);
}

void draw_menu_bar(cairo_t *cr, Box b, int state)
{
    if (look.theme && theme_has(look.theme, "menu", 7))
        theme_draw(look.theme, cr, b, "menu", 7, state & INACTIVE ? 2 : 1);
    else
        fill_box(cr, b, look.theme || look.flat_menus ? look.menu_bar : look.menu);
}

guint32 menu_bar_text_color(int state)
{
    const bool hot = state & (HOT | DOWN);
    if (look.theme && theme_has(look.theme, "menu", 8))
        return theme_color(look.theme, "menu", 8, state & DISABLED ? 4 : !hot ? 1 : state & DOWN ? 3 : 2, "textcolor", look.menu_text);
    return state & DISABLED ? (look.flat_menus ? look.gray_text : look.shadow) : hot && look.flat_menus ? look.highlight_text : look.menu_text;
}

void draw_menu_bar_item(cairo_t *cr, Box b, int state)
{
    const bool hot = state & (HOT | DOWN) && !(state & DISABLED);
    if (look.theme && theme_has(look.theme, "menu", 8)) {
        if (hot)
            theme_draw(look.theme, cr, b, "menu", 8, state & DOWN ? 3 : 2);
    } else if (hot && (look.theme || look.flat_menus)) {
        fill_box(cr, b, look.menu_hilight);
    } else if (hot) {
        frame(cr, b, state & DOWN ? look.shadow : look.hilight, state & DOWN ? look.hilight : look.shadow);
    }
}

void draw_menu(cairo_t *cr, Box b)
{
    fill_box(cr, b, look.menu);
    if (!look.theme) {
        edge(cr, b, RAISED);
        return;
    }
    if (theme_has(look.theme, "menu", 9))
        theme_draw(look.theme, cr, b, "menu", 9, 1);
    if (theme_has(look.theme, "menu", 10))
        theme_draw(look.theme, cr, b, "menu", 10, 1);
    else
        frame(cr, b, look.shadow, look.shadow);
    if (theme_menus()) /* the marks' column, from edge to edge */
        theme_draw(look.theme, cr, box(b.x + 3, b.y + 3, menu_gutter(), b.h - 6), "menu", 13, 1);
}

guint32 menu_text_color(int state)
{
    const bool hot = state & (HOT | DOWN);
    if (theme_menus())
        return theme_color(look.theme, "menu", 14, hot ? (state & DISABLED ? 4 : 2) : state & DISABLED ? 3 : 1, "textcolor",
                           state & DISABLED ? look.gray_text : look.menu_text);
    return state & DISABLED ? (look.flat_menus ? look.gray_text : look.shadow) : hot ? look.highlight_text : look.menu_text;
}

void draw_menu_item(cairo_t *cr, Box b, int state)
{
    const bool hot = state & (HOT | DOWN);
    if (theme_menus())
        theme_draw(look.theme, cr, b, "menu", 14, hot ? (state & DISABLED ? 4 : 2) : state & DISABLED ? 3 : 1);
    else if (hot)
        fill_box(cr, b, look.flat_menus ? look.menu_hilight : look.highlight);
}

/* B is the marks' column. */
void draw_menu_mark(cairo_t *cr, Box b, bool radio, int state)
{
    const guint32 c = menu_text_color(state);
    if (!(state & (ON | MIXED)))
        return;
    if (theme_menus()) {
        const Edges cell = theme_margins(look.theme, "menu", 12, 0, "contentmargins");
        const Box size = theme_size(look.theme, "menu", 11, 1), at = box(b.x + cell.left, b.y, menu_gutter() - cell.left - cell.right, b.h);
        theme_draw(look.theme, cr, at, "menu", 12, state & DISABLED ? 1 : 2);
        theme_draw(look.theme, cr, centered(at, size.w, size.h), "menu", 11, (radio ? 3 : 1) + !!(state & DISABLED));
        return;
    }
    const int scale = multiple(), side = (radio ? 4 : 6) * scale;
    const int x = b.x + (radio ? 5 : 3) * scale, y = b.y + (b.h - side) / 2 + !look.flat_menus;
    if (state & DISABLED && !(state & (HOT | DOWN)) && !look.flat_menus)
        glyph(cr, x + 1, y + 1, radio ? menu_dot : menu_check, look.hilight);
    glyph(cr, x, y, radio ? menu_dot : menu_check, c);
}

void draw_menu_arrow(cairo_t *cr, Box b, bool left, int state)
{
    if (theme_menus()) {
        const Box size = theme_size(look.theme, "menu", 16, 1), at = centered(b, size.w, size.h);
        cairo_save(cr);
        if (left) {
            cairo_translate(cr, 2 * at.x + at.w, 0);
            cairo_scale(cr, -1, 1);
        }
        theme_draw(look.theme, cr, at, "menu", 16, state & DISABLED ? 2 : 1);
        cairo_restore(cr);
        return;
    }
    const int rows = 5 * multiple(), y = b.y + (b.h - 1) / 2, x = b.x + (b.w - rows) / 2;
    const guint32 c = menu_text_color(state);
    for (int i = 0; i < rows; i++)
        fill(cr, left ? x + i : x + rows - 1 - i, y - i, 1, 2 * i + 1, c);
}

int menu_separator_height(void)
{
    if (!theme_menus())
        return look.menu_height / 2;
    const Edges line = theme_margins(look.theme, "menu", 14, 0, "contentmargins");
    return theme_size(look.theme, "menu", 15, 1).h + line.top + line.bottom;
}

void draw_menu_separator(cairo_t *cr, Box b)
{
    if (theme_menus()) {
        const int height = theme_size(look.theme, "menu", 15, 1).h, gutter = menu_gutter();
        theme_draw(look.theme, cr, box(b.x + gutter, b.y + (b.h - height) / 2, b.w - gutter, height), "menu", 15, 1);
    } else if (look.flat_menus) {
        fill(cr, b.x + 1, b.y + b.h / 2 - 1, b.w - 2, 1, look.shadow);
    } else {
        const int y = b.y + (b.h - 1) / 2;
        fill(cr, b.x + 1, y, b.w - 2, 1, look.shadow);
        fill(cr, b.x + 1, y + 1, b.w - 2, 1, look.hilight);
    }
}

int menu_gutter(void)
{
    if (!theme_menus())
        return px(17);
    const Edges mark = theme_margins(look.theme, "menu", 11, 0, "contentmargins"), cell = theme_margins(look.theme, "menu", 12, 0, "contentmargins");
    return theme_size(look.theme, "menu", 11, 1).w + mark.left + mark.right + cell.left + cell.right;
}

int menu_item_height(int line)
{
    if (theme_menus()) {
        const Edges text = theme_margins(look.theme, "menu", 14, 0, "contentmargins"), mark = theme_margins(look.theme, "menu", 11, 0, "contentmargins");
        return MAX(line + text.top + text.bottom, theme_size(look.theme, "menu", 11, 1).h + mark.top + mark.bottom);
    }
    line += px(2);
    return MAX(line, look.flat_menus ? line + px(2) : look.menu_height - 1);
}

/* ---- Tool bars, status bars, tips ---- */

void draw_tooltip(cairo_t *cr, Box b)
{
    if (look.modern) {
        theme_draw(look.theme, cr, b, "tooltip", 1, 1);
        return;
    }
    fill_box(cr, b, look.info);
    frame(cr, b, look.window_frame, look.window_frame);
}

void draw_tool_bar(cairo_t *cr, Box b, bool vertical)
{
    fill_box(cr, b, look.face);
    if (look.theme && !vertical)
        theme_draw(look.theme, cr, b, "rebar", 0, 0);
}

void draw_tool_separator(cairo_t *cr, Box b, bool vertical)
{
    if (look.theme && theme_has(look.theme, "toolbar", vertical ? 6 : 5)) {
        theme_draw(look.theme, cr, b, "toolbar", vertical ? 6 : 5, 1);
    } else if (vertical) {
        const int y = b.y + (b.h - 1) / 2;
        fill(cr, b.x + 2, y, b.w - 4, 1, look.shadow);
        fill(cr, b.x + 2, y + 1, b.w - 4, 1, look.hilight);
    } else {
        const int x = b.x + (b.w - 1) / 2;
        fill(cr, x, b.y + 2, 1, b.h - 4, look.shadow);
        fill(cr, x + 1, b.y + 2, 1, b.h - 4, look.hilight);
    }
}

void draw_grip(cairo_t *cr, Box b, bool vertical)
{
    if (look.theme && theme_has(look.theme, "rebar", vertical ? 2 : 1))
        theme_draw(look.theme, cr, vertical ? inset(b, 2, 1, 2, 1) : inset(b, 1, 2, 1, 2), "rebar", vertical ? 2 : 1, 1);
    else if (vertical)
        frame(cr, box(b.x + 2, b.y + (b.h - 1) / 2 - 1, b.w - 4, 3), look.hilight, look.shadow);
    else
        frame(cr, box(b.x + (b.w - 1) / 2 - 1, b.y + 2, 3, b.h - 4), look.hilight, look.shadow);
}

void draw_status(cairo_t *cr, Box b)
{
    if (look.theme)
        theme_draw(look.theme, cr, b, "status", 0, 0);
}

void draw_size_grip(cairo_t *cr, Box b, bool left)
{
    if (look.theme && theme_has(look.theme, "status", 3)) {
        theme_draw(look.theme, cr, b, "status", 3, left ? 2 : 1);
        return;
    }
    /* Three ridges towards the corner */
    const int size = MIN(MIN(b.w, b.h), px(13));
    for (int d = 0; d < size; d++) {
        if (d % 4 == 0)
            continue;
        for (int i = 0; i <= d; i++)
            fill(cr, left ? b.x + d - i : b.x + b.w - 1 - d + i, b.y + b.h - 1 - i, 1, 1, d % 4 == 3 ? look.hilight : look.shadow);
    }
}
