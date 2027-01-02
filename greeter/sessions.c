/* The session menu of the logon screens (sessions.h). */
#include "sessions.h"

#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int x, y, w, h;
} Box;

typedef struct {
    char *key, *name;
} Session;

static const SessionStyle *style;
static Session *all;
static int count, scale_dpi;
static gboolean japanese;
static int chosen = -1, current = -1;
static gboolean open_list;
static int hover = -1;          /* in the open list */
static gboolean link_hover;
static Box link_box, list_box;  /* as last drawn */
static int row_height, list_pad;

static int px(int value)
{
    return (value * scale_dpi + 48) / 96;
}

/* "XP Shell (Wine, X11)" -> "XP Shell (X11)": that it is Wine's helps nobody to choose. */
static char *short_name(const char *name)
{
    const char *wine = strstr(name, "(Wine, ");
    return wine ? g_strdup_printf("%.*s(%s", (int)(wine - name), name, wine + strlen("(Wine, ")) : g_strdup(name);
}

static int by_name(const void *a, const void *b)
{
    return g_utf8_collate(((const Session *)a)->name, ((const Session *)b)->name);
}

void sessions_open(const SessionStyle *given, gboolean in_japanese, int dpi, const char *const *sessions)
{
    style = given;
    japanese = in_japanese;
    scale_dpi = dpi;
    for (count = 0; sessions[2 * count]; count++)
        ;
    all = g_new0(Session, count + 1);
    for (int i = 0; i < count; i++)
        all[i] = (Session){g_strdup(sessions[2 * i]), short_name(sessions[2 * i + 1])};
    qsort(all, count, sizeof(*all), by_name);
}

const char *sessions_chosen(void)
{
    return chosen < 0 ? NULL : all[chosen].key;
}

static int shown(void)
{
    return chosen >= 0 ? chosen : current;
}

void sessions_close(void)
{
    open_list = FALSE;
    hover = -1;
}

/* ---- drawing -------------------------------------------------------------------------------- */

static void color(cairo_t *cr, guint32 argb)
{
    cairo_set_source_rgba(cr, (argb >> 16 & 255) / 255., (argb >> 8 & 255) / 255., (argb & 255) / 255.,
                          (argb >> 24) / 255.);
}

static PangoLayout *layout_of(cairo_t *cr, const char *text, gboolean underline, gboolean bold)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string(style->font);
    pango_font_description_set_absolute_size(font, px(11) * PANGO_SCALE);
    if (bold)
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, text, -1);
    if (underline) {
        PangoAttrList *list = pango_attr_list_new();
        pango_attr_list_insert(list, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
        pango_layout_set_attributes(layout, list);
        pango_attr_list_unref(list);
    }
    return layout;
}

/* TEXT at X, Y in ARGB; its width. Without DRAW only the width. */
static int text_at(cairo_t *cr, const char *text, int x, int y, guint32 argb, guint32 shadow, gboolean underline,
                   gboolean bold, gboolean draw, int *height)
{
    PangoLayout *layout = layout_of(cr, text, underline, bold);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (draw && shadow) {
        color(cr, shadow);
        cairo_move_to(cr, x + 1, y + 1);
        pango_cairo_show_layout(cr, layout);
    }
    if (draw) {
        color(cr, argb);
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, layout);
    }
    g_object_unref(layout);
    if (height)
        *height = h;
    return w;
}

static void arrow(cairo_t *cr, int x, int y, guint32 argb)
{
    color(cr, argb);
    cairo_move_to(cr, x, y);
    cairo_rel_line_to(cr, px(7), 0);
    cairo_rel_line_to(cr, -px(7) / 2., px(4));
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void draw_list(cairo_t *cr, int width, int line)
{
    int widest = 0, mark = px(16);
    for (int i = 0; i < count; i++)
        widest = MAX(widest, text_at(cr, all[i].name, 0, 0, 0, 0, FALSE, TRUE, FALSE, NULL));
    row_height = line + px(6);
    list_pad = px(3);
    list_box.w = MAX(widest + mark + px(14), link_box.w);
    list_box.h = count * row_height + 2 * list_pad;
    list_box.x = MAX(0, MIN(link_box.x, width - px(8) - list_box.w));
    list_box.y = link_box.y + link_box.h + px(2);

    color(cr, 0x40000000);
    cairo_rectangle(cr, list_box.x + px(2), list_box.y + px(2), list_box.w, list_box.h);
    cairo_fill(cr);
    color(cr, style->edge);
    cairo_rectangle(cr, list_box.x, list_box.y, list_box.w, list_box.h);
    cairo_fill(cr);
    color(cr, style->face);
    cairo_rectangle(cr, list_box.x + 1, list_box.y + 1, list_box.w - 2, list_box.h - 2);
    cairo_fill(cr);
    for (int i = 0; i < count; i++) {
        int y = list_box.y + list_pad + i * row_height;
        gboolean hot = i == hover, now = i == shown();
        guint32 text = hot ? style->hot_text : style->item;
        if (hot) {
            color(cr, style->hot);
            cairo_rectangle(cr, list_box.x + 1, y, list_box.w - 2, row_height);
            cairo_fill(cr);
        }
        if (now) {
            int side = px(4);
            color(cr, text);
            cairo_rectangle(cr, list_box.x + px(7), y + (row_height - side) / 2, side, side);
            cairo_fill(cr);
        }
        text_at(cr, all[i].name, list_box.x + mark, y + px(3), text, 0, style->underline && hot, now, TRUE, NULL);
    }
}

void sessions_draw(cairo_surface_t *surface, int width, const char *without)
{
    current = -1;
    for (int i = 0; i < count; i++)
        if (!g_strcmp0(all[i].key, without))
            current = i;
    if (count < 2)
        return;
    cairo_t *cr = cairo_create(surface);
    const char *label = japanese ? "セッション: " : "Session: ";
    const char *name = shown() < 0 ? (japanese ? "既定" : "Default") : all[shown()].name;
    int line, pad = px(4);
    int label_w = text_at(cr, label, 0, 0, 0, 0, FALSE, FALSE, FALSE, &line);
    int name_w = text_at(cr, name, 0, 0, 0, 0, TRUE, FALSE, FALSE, NULL);
    link_box.w = label_w + name_w + px(13) + 2 * pad;
    link_box.h = line + 2 * pad;
    link_box.x = MAX(0, width - px(8) - link_box.w);
    link_box.y = px(8);
    int x = link_box.x + pad, y = link_box.y + pad;
    text_at(cr, label, x, y, style->text, style->shadow, FALSE, FALSE, TRUE, NULL);
    text_at(cr, name, x + label_w, y, style->text, style->shadow, style->underline || link_hover || open_list, FALSE,
            TRUE, NULL);
    arrow(cr, x + label_w + name_w + px(6), y + line / 2 - px(1), style->text);
    if (open_list)
        draw_list(cr, width, line);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
}

/* ---- events --------------------------------------------------------------------------------- */

static gboolean in(const Box *box, int x, int y)
{
    return x >= box->x && x < box->x + box->w && y >= box->y && y < box->y + box->h;
}

static int row_at(int x, int y)
{
    if (!open_list || !in(&list_box, x, y))
        return -1;
    int row = y - list_box.y - list_pad;
    return row >= 0 && row / row_height < count ? row / row_height : -1;
}

gboolean sessions_motion(int x, int y, gboolean *changed)
{
    if (count < 2)
        return FALSE;
    gboolean link_before = link_hover;
    int before = hover;
    link_hover = in(&link_box, x, y);
    if (open_list && in(&list_box, x, y))
        hover = row_at(x, y);
    if (link_hover != link_before || hover != before)
        *changed = TRUE;
    return link_hover || (open_list && in(&list_box, x, y));
}

static void show_list(void)
{
    open_list = TRUE;
    hover = shown();
}

gboolean sessions_press(int x, int y)
{
    if (count < 2)
        return FALSE;
    if (open_list) {
        /* A click anywhere closes it, and does nothing else. */
        int row = row_at(x, y);
        if (row < 0 && in(&list_box, x, y))
            return TRUE;
        if (row >= 0)
            chosen = row;
        sessions_close();
        return TRUE;
    }
    if (!in(&link_box, x, y))
        return FALSE;
    show_list();
    hover = -1;
    return TRUE;
}

gboolean sessions_key(const char *name)
{
    if (count < 2)
        return FALSE;
    if (!strcmp(name, "F9")) {
        if (open_list)
            sessions_close();
        else
            show_list();
        return TRUE;
    }
    if (!open_list)
        return FALSE;
    if (!strcmp(name, "Down") || !strcmp(name, "KP_Down"))
        hover = (hover + 1) % count;
    else if (!strcmp(name, "Up") || !strcmp(name, "KP_Up"))
        hover = hover <= 0 ? count - 1 : hover - 1;
    else if (!strcmp(name, "Home"))
        hover = 0;
    else if (!strcmp(name, "End"))
        hover = count - 1;
    else if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "space")) {
        if (hover >= 0)
            chosen = hover;
        sessions_close();
    } else if (!strcmp(name, "Escape") || !strcmp(name, "Tab"))
        sessions_close();
    return TRUE;
}
