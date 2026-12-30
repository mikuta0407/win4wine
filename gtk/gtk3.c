/* GTK 3's theme engine for gtkthemeengine.h (gtk3-engine.patch; docs/gtk.md):
 * GTK offers each box of its CSS here before it draws it, with the box's place
 * among the others ("window.background/box/button.text-button"). The theme's
 * CSS is made here too, from the shell's settings: it has the sizes, colors and
 * fonts, and nothing to see besides. There is no other theme below it.
 *
 * WIN4WINE_GTK_DEBUG=1 prints the boxes, WIN4WINE_GTK_DEBUG=css the CSS. */
#include "look.h"
#include <gtk/gtk.h>
#include <math.h>
#include <string.h>
#include "gtkthemeengine.h"

#define ALL (GTK_THEME_DREW_BOX | GTK_THEME_DREW_CONTENT)

/* ---- A box and those around it ---- */

typedef struct {
    char *nodes[33]; /* [0] is the box, [1] the one around it */
    int count;
} Path;

static bool is(const Path *p, int n, const char *name)
{
    const gsize length = strlen(name);
    return n < p->count && !strncmp(p->nodes[n], name, length) && (!p->nodes[n][length] || p->nodes[n][length] == '.');
}

static bool has_class(const Path *p, int n, const char *name)
{
    const gsize length = strlen(name);
    for (const char *at = n < p->count ? strchr(p->nodes[n], '.') : NULL; at; at = strchr(at + 1, '.'))
        if (!strncmp(at + 1, name, length) && (!at[1 + length] || at[1 + length] == '.'))
            return true;
    return false;
}

/* The nearest box around it with that name, not further than a window; 0 without one */
static int inside(const Path *p, const char *name)
{
    for (int n = 1; n < p->count; n++) {
        if (is(p, n, name))
            return n;
        if (is(p, n, "window"))
            break;
    }
    return 0;
}

static int state_of(GtkStateFlags f)
{
    return (f & GTK_STATE_FLAG_INSENSITIVE ? DISABLED : 0) | (f & GTK_STATE_FLAG_PRELIGHT ? HOT : 0) | (f & GTK_STATE_FLAG_ACTIVE ? DOWN : 0) |
           (f & GTK_STATE_FLAG_CHECKED ? ON : 0) | (f & GTK_STATE_FLAG_INCONSISTENT ? MIXED : 0) | (f & GTK_STATE_FLAG_FOCUSED ? FOCUS : 0) |
           (f & GTK_STATE_FLAG_BACKDROP ? INACTIVE : 0);
}

static bool rtl(GtkWidget *w)
{
    return w && gtk_widget_get_direction(w) == GTK_TEXT_DIR_RTL;
}

/* The pictures are in the screen's pixels, GTK's lengths in units of SCALE pixels. */
static int scale = 1;

static Box pixels(double x, double y, double w, double h)
{
    const int left = (int)floor(x * scale + 0.5), top = (int)floor(y * scale + 0.5);
    return box(left, top, (int)floor((x + w) * scale + 0.5) - left, (int)floor((y + h) * scale + 0.5) - top);
}

/* W's place on ABOVE's, or its own */
static Box place(GtkWidget *w, GtkWidget *above)
{
    GtkAllocation a, b = { 0, 0, 0, 0 };
    gtk_widget_get_allocation(w, &a);
    if (above)
        gtk_widget_get_allocation(above, &b);
    return above ? pixels(a.x - b.x, a.y - b.y, a.width, a.height) : pixels(0, 0, a.width, a.height);
}

/* An item's arrow, which our margin puts beside the item where the program made its padding smaller */
static Box within(Box b, GtkWidget *w)
{
    if (w) {
        const int width = place(w, NULL).w, edge = px(look.modern ? 3 : 1);
        b.x = MAX(edge, MIN(b.x, width - edge - b.w));
    }
    return b;
}

/* ---- Controls of several boxes ---- */

static int default_state(GtkWidget *w)
{
    if (!w || !gtk_widget_has_default(w))
        return 0;
    /* Another button with the focus takes the mark over. */
    GtkWidget *top = gtk_widget_get_toplevel(w), *focus = GTK_IS_WINDOW(top) ? gtk_window_get_focus(GTK_WINDOW(top)) : NULL;
    return !focus || focus == w || !GTK_IS_BUTTON(focus) || GTK_IS_TOGGLE_BUTTON(focus) ? DEFAULT : 0;
}

static void find_button(GtkWidget *w, gpointer found)
{
    if (GTK_IS_TOGGLE_BUTTON(w))
        *(GtkWidget **)found = w;
    else if (GTK_IS_CONTAINER(w) && !GTK_IS_WINDOW(w) && !*(GtkWidget **)found)
        gtk_container_forall(GTK_CONTAINER(w), find_button, found);
}

static void combo_box(cairo_t *cr, GtkWidget *combo, Box b, int state)
{
    GtkWidget *button = NULL;
    gtk_container_forall(GTK_CONTAINER(combo), find_button, &button);
    const bool editable = gtk_combo_box_get_has_entry(GTK_COMBO_BOX(combo));
    const int border = combo_border(editable), width = MIN(look.scroll, b.w - 2 * border);
    const Box arrow = box(rtl(combo) ? b.x + border : b.x + b.w - border - width, b.y + border, width, b.h - 2 * border);
    int arrow_state = 0;
    if (button) {
        arrow_state = state_of(gtk_widget_get_state_flags(button));
        state = (state & DISABLED) | (arrow_state & (HOT | ON | FOCUS | DISABLED));
        arrow_state = (arrow_state & ON ? 0 : arrow_state & (DOWN | HOT)) | (state & ~FOCUS);
    }
    draw_combo(cr, b, arrow, editable, state, arrow_state);
}

static bool scrolls(GtkWidget *w, GtkAdjustment **a)
{
    *a = w && GTK_IS_RANGE(w) ? gtk_range_get_adjustment(GTK_RANGE(w)) : NULL;
    return *a && gtk_adjustment_get_upper(*a) - gtk_adjustment_get_lower(*a) > gtk_adjustment_get_page_size(*a);
}

static int visible_scrolls(GtkWidget *w)
{
    GtkWidget *h = gtk_scrolled_window_get_hscrollbar(GTK_SCROLLED_WINDOW(w)), *v = gtk_scrolled_window_get_vscrollbar(GTK_SCROLLED_WINDOW(w));
    return (h && gtk_widget_get_mapped(h) ? SCROLLS_H : 0) | (v && gtk_widget_get_mapped(v) ? SCROLLS_V : 0);
}

static guint32 view_color(GtkWidget *w)
{
    return !w || GTK_IS_VIEWPORT(w) ? look.face : look.window;
}

static int header_sort(GtkWidget *button, bool *up)
{
    GtkWidget *view = button ? gtk_widget_get_parent(button) : NULL;
    int sorted = 0;
    if (!view || !GTK_IS_TREE_VIEW(view))
        return 0;
    GList *columns = gtk_tree_view_get_columns(GTK_TREE_VIEW(view));
    for (GList *i = columns; i; i = i->next)
        if (gtk_tree_view_column_get_button(i->data) == button && gtk_tree_view_column_get_sort_indicator(i->data)) {
            sorted = 1;
            *up = gtk_tree_view_column_get_sort_order(i->data) == GTK_SORT_ASCENDING;
        }
    g_list_free(columns);
    return sorted;
}

/* How far up the spin box is that the node is in, or 0. An application's own kind has another name
 * (GimpSpinScale), but the class that our GTK gives them all. */
static int in_spin(const Path *p)
{
    for (int i = 1; i < p->count; i++)
        if (is(p, i, "spinbutton") || has_class(p, i, "spinbutton"))
            return i;
    return 0;
}

/* ---- Applications with a look of their own ---- */

/* GTK applies an application's CSS above ours: GIMP's own dark theme, say. A Windows control under white
 * text cannot be read. So a box that the application paints itself, or whose text would not be seen on a
 * Windows control, is left to its CSS; what that does not have (arrows, thin lines) is drawn in the
 * text's color. */

static guint32 rgb(const GdkRGBA *c)
{
    return (guint32)(c->red * 255 + 0.5) << 16 | (guint32)(c->green * 255 + 0.5) << 8 | (guint32)(c->blue * 255 + 0.5);
}

/* A with that PART of B */
static guint32 mixed(guint32 a, guint32 b, double part)
{
    guint32 c = 0;
    for (int shift = 0; shift < 24; shift += 8)
        c |= (guint32)((a >> shift & 255) * (1 - part) + (b >> shift & 255) * part + 0.5) << shift;
    return c;
}

static double brightness(guint32 c)
{
    double sum = 0;
    static const double part[3] = { 0.2126, 0.7152, 0.0722 };
    for (int i = 0; i < 3; i++) {
        const double v = (c >> (16 - 8 * i) & 255) / 255.0;
        sum += part[i] * (v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
    }
    return sum;
}

static bool unreadable(guint32 text, guint32 on)
{
    const double a = brightness(text) + 0.05, b = brightness(on) + 0.05;
    return MAX(a, b) / MIN(a, b) < 1.6;
}

/* The application's CSS gives the box a background that is not one of Windows' */
static bool painted(const GtkThemePart *part)
{
    const guint32 c = rgb(&part->background);
    if (part->picture)
        return true;
    return part->background.alpha > 0.02 &&
           (part->background.alpha < 0.98 || (c != look.face && c != look.window && c != look.menu && c != look.highlight));
}

/* Its text has a color that does not go with a Windows control */
static bool strange_text(const GtkThemePart *part, const Path *p, int state)
{
    const guint32 c = rgb(&part->color);
    if (c == look.gray_text || c == look.window_text || c == look.button_text || (state & DISABLED && c == look.shadow))
        return false;
    if (inside(p, "menubar") == 1 && c == menu_bar_text_color(state & (HOT | DISABLED | INACTIVE)))
        return false;
    if ((inside(p, "menu") || is(p, 0, "modelbutton") || inside(p, "modelbutton")) && c == menu_text_color(state & (HOT | DISABLED)))
        return false;
    return unreadable(c, look.face);
}

static bool painted_button(GtkWidget *combo)
{
    GtkWidget *button = NULL;
    GdkRGBA c;
    gtk_container_forall(GTK_CONTAINER(combo), find_button, &button);
    if (!button)
        return false;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_style_context_get_background_color(gtk_widget_get_style_context(button), gtk_widget_get_state_flags(button), &c);
    G_GNUC_END_IGNORE_DEPRECATIONS
    const GtkThemePart part = { .background = c };
    return painted(&part);
}

static void soft_line(cairo_t *cr, const GtkThemePart *part, Box b)
{
    cairo_set_source_rgba(cr, part->color.red, part->color.green, part->color.blue, 0.25 * part->color.alpha);
    cairo_rectangle(cr, b.x, b.y, b.w, b.h);
    cairo_fill(cr);
}

static void soft_frame(cairo_t *cr, const GtkThemePart *part, Box b)
{
    soft_line(cr, part, box(b.x, b.y, b.w, 1));
    soft_line(cr, part, box(b.x, b.y + b.h - 1, b.w, 1));
    soft_line(cr, part, box(b.x, b.y + 1, 1, b.h - 2));
    soft_line(cr, part, box(b.x + b.w - 1, b.y + 1, 1, b.h - 2));
}

enum { WINDOWS = -1 };

/* What was drawn of such a box, or WINDOWS for one in Windows' look */
static int own_look(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b, int state)
{
    GtkWidget *w = part->widget;
    const guint32 text = rgb(&part->color);
    const bool own = painted(part), strange = strange_text(part, p, state);
    int n;
    bool up = false;
    if (part->kind == GTK_THEME_PART_OUTLINE || part->kind == GTK_THEME_PART_FOCUS || part->kind == GTK_THEME_PART_CHECK ||
        part->kind == GTK_THEME_PART_OPTION)
        return WINDOWS;
    if (is(p, 0, "combobox") && w && GTK_IS_COMBO_BOX(w))
        return own || strange || painted_button(w) ? 0 : WINDOWS;
    if (!own && !strange)
        return WINDOWS;
    if (part->kind == GTK_THEME_PART_EXPANDER) {
        if (!strange)
            return WINDOWS;
        draw_arrow(cr, b, part->state & GTK_STATE_FLAG_CHECKED ? DOWNWARDS : rtl(w) ? LEFT : RIGHT, 0, text);
        return ALL;
    }
    if (part->kind == GTK_THEME_PART_ARROW) {
        const int turn = ((int)floor(part->angle / G_PI_2 + 0.5) % 4 + 4) % 4;
        draw_arrow(cr, b, turn == 0 ? UP : turn == 1 ? RIGHT : turn == 2 ? DOWNWARDS : LEFT, 0, text);
        return ALL;
    }
    if (part->kind != GTK_THEME_PART_BOX)
        return 0;
    if (is(p, 0, "button") && ((n = inside(p, "scrollbar")) || in_spin(p) == 1)) {
        const bool before = has_class(p, 0, "up");
        int direction = before ? UP : DOWNWARDS;
        if (n) {
            if (!own)
                return WINDOWS;
            if (!has_class(p, n, "vertical"))
                direction = before ? LEFT : RIGHT;
        }
        if (own) {
            gdk_cairo_set_source_rgba(cr, &part->background);
            cairo_rectangle(cr, b.x, b.y, b.w, b.h);
            cairo_fill(cr);
        }
        draw_arrow(cr, b, direction, 0, text);
        return ALL;
    }
    if (is(p, 0, "check") || is(p, 0, "radio")) {
        if (!inside(p, "menuitem") && !is(p, 1, "modelbutton"))
            return WINDOWS;
        if (state & (ON | MIXED))
            draw_check(cr, b, is(p, 0, "radio"), state & ~FOCUS);
        return ALL;
    }
    if (is(p, 0, "arrow")) {
        if (inside(p, "combobox"))
            draw_arrow(cr, b, DOWNWARDS, 0, text);
        else if (inside(p, "expander"))
            draw_arrow(cr, b, state & ON ? DOWNWARDS : rtl(w) ? LEFT : RIGHT, 0, text);
        else if (inside(p, "menuitem"))
            draw_arrow(cr, within(b, w), rtl(w) ? LEFT : RIGHT, 0, text);
        else
            return 0;
        return ALL;
    }
    if (is(p, 0, "image")) {
        if (!part->last || !inside(p, "header") || !inside(p, "treeview") || !header_sort(gtk_widget_get_ancestor(w, GTK_TYPE_BUTTON), &up))
            return 0;
        draw_arrow(cr, b, up ? UP : DOWNWARDS, 0, text);
        return ALL;
    }
    if (inside(p, "scrollbar") || inside(p, "scale") || inside(p, "progressbar") || inside(p, "levelbar"))
        return own ? 0 : WINDOWS;
    if (own && is(p, 0, "separator") && inside(p, "menu") == 1) { /* a line, not all of its height */
        gdk_cairo_set_source_rgba(cr, &part->background);
        cairo_rectangle(cr, b.x, b.y + b.h / 2, b.w, 1);
        cairo_fill(cr);
        return GTK_THEME_DREW_BOX;
    }
    if (own)
        return 0;
    if (is(p, 0, "separator")) {
        if (is(p, 1, "paned"))
            return GTK_THEME_DREW_BOX;
        soft_line(cr, part, has_class(p, 0, "horizontal") || inside(p, "menu") == 1 ? box(b.x, b.y + b.h / 2, b.w, 1) : box(b.x + b.w / 2, b.y, 1, b.h));
        return GTK_THEME_DREW_BOX;
    }
    if ((is(p, 0, "border") && is(p, 1, "frame") && !has_class(p, 1, "flat")) ||
        ((is(p, 0, "scrolledwindow") || is(p, 0, "viewport")) && has_class(p, 0, "frame"))) {
        soft_frame(cr, part, b);
        return GTK_THEME_DREW_BOX;
    }
    return 0;
}

/* ---- One box ---- */

static int button(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b, int state)
{
    GtkWidget *w = part->widget;
    int n;
    bool up;
    GtkAdjustment *a;
    if ((n = inside(p, "scrollbar"))) {
        const bool vertical = has_class(p, n, "vertical"), before = has_class(p, 0, "up");
        const bool on = scrolls(w, &a) && gtk_widget_is_sensitive(w);
        /* (GTK disables the one at the end.) */
        draw_scroll_arrow(cr, b, vertical ? (before ? UP : DOWNWARDS) : before ? LEFT : RIGHT,
                          !on ? DISABLED : (state & DISABLED ? 0 : state) | (gtk_widget_get_state_flags(w) & GTK_STATE_FLAG_PRELIGHT ? AROUND : 0));
        return ALL;
    }
    if (in_spin(p) == 1) {
        if (has_class(p, 1, "vertical")) {
            draw_button(cr, b, state);
            draw_arrow(cr, b, has_class(p, 0, "up") ? UP : DOWNWARDS, state, look.button_text);
        } else {
            /* (GTK disables the one at the end.) */
            draw_spin_button(cr, b, has_class(p, 0, "up"), gtk_widget_is_sensitive(w) ? state & ~DISABLED : state);
        }
        return ALL;
    }
    if (has_class(p, 0, "combo") && inside(p, "combobox"))
        return GTK_THEME_DREW_BOX; /* with the combo box */
    if (is(p, 1, "header") && inside(p, "treeview")) {
        draw_header(cr, b, state, header_sort(w, &up));
        return GTK_THEME_DREW_BOX;
    }
    if (has_class(p, 0, "link"))
        return GTK_THEME_DREW_BOX;
    if (is(p, 0, "modelbutton")) {
        draw_menu_item(cr, b, state & (DISABLED | HOT | DOWN));
        return GTK_THEME_DREW_BOX;
    }
    if (has_class(p, 0, "flat") || inside(p, "toolbar") || inside(p, "headerbar") || inside(p, "actionbar") || inside(p, "stackswitcher") ||
        inside(p, "calendar"))
        draw_tool_button(cr, b, state);
    else
        draw_button(cr, b, state | default_state(w));
    return GTK_THEME_DREW_BOX;
}

static int range_box(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b, int state)
{
    GtkWidget *w = part->widget;
    int n;
    GtkAdjustment *a;
    if ((n = inside(p, "scrollbar"))) {
        const bool vertical = has_class(p, n, "vertical"), on = scrolls(w, &a) && w && gtk_widget_is_sensitive(w);
        if (is(p, 0, "trough")) {
            draw_scroll_track(cr, b, vertical, true, on ? 0 : DISABLED);
            return GTK_THEME_DREW_BOX;
        }
        if (!is(p, 0, "slider"))
            return 0;
        if (on)
            draw_scroll_thumb(cr, b, vertical, (state & DOWN ? DOWN : state & HOT) |
                              (gtk_widget_get_state_flags(w) & GTK_STATE_FLAG_PRELIGHT ? AROUND : 0));
        return ALL;
    }
    if ((n = inside(p, "scale"))) {
        if (is(p, 0, "indicator")) {
            fill_box(cr, b, tick_color());
            return ALL;
        }
        const bool vertical = has_class(p, n, "vertical"), after = has_class(p, n, "marks-after"), before = has_class(p, n, "marks-before");
        if (is(p, 0, "trough")) {
            /* The slider's middle goes from end to end, the channel holds all of it. */
            const int out = px(5);
            draw_slider_track(cr, vertical ? box(b.x + b.w / 2 - 2, b.y - out, 4, b.h + 2 * out) : box(b.x - out, b.y + b.h / 2 - 2, b.w + 2 * out, 4),
                              vertical);
            return GTK_THEME_DREW_BOX;
        }
        if (is(p, 0, "slider"))
            draw_slider_thumb(cr, b, vertical, after == before ? 0 : after ? 1 : -1,
                              state | (w && gtk_widget_has_focus(w) ? FOCUS : 0));
        return GTK_THEME_DREW_BOX;
    }
    if ((n = inside(p, "progressbar"))) {
        if (is(p, 0, "trough") && w && GTK_IS_PROGRESS_BAR(w)) {
            const bool vertical = has_class(p, n, "vertical");
            GtkProgressBar *bar = GTK_PROGRESS_BAR(w);
            draw_progress(cr, b, vertical, gtk_progress_bar_get_inverted(bar) != (vertical || rtl(w)),
                          g_object_get_data(G_OBJECT(w), "win4wine-pulse") ? -1 : gtk_progress_bar_get_fraction(bar), g_get_monotonic_time() / 1000);
        } else if (is(p, 0, "progress") && w) {
            /* GTK tells only here whether it is a busy one. */
            const bool pulse = has_class(p, 0, "pulse"), was = g_object_get_data(G_OBJECT(w), "win4wine-pulse") != NULL;
            if (pulse != was) {
                g_object_set_data(G_OBJECT(w), "win4wine-pulse", pulse ? w : NULL);
                gtk_widget_queue_draw(w);
            }
        }
        return GTK_THEME_DREW_BOX;
    }
    if (inside(p, "levelbar")) {
        if (is(p, 0, "trough"))
            draw_progress_track(cr, b, has_class(p, inside(p, "levelbar"), "vertical"));
        else if (is(p, 0, "block") && !has_class(p, 0, "empty"))
            fill_box(cr, inset(b, 1, 2, 1, 2), look.highlight);
        return GTK_THEME_DREW_BOX;
    }
    if (inside(p, "switch") == 1 && is(p, 0, "slider")) {
        draw_button(cr, b, state & (HOT | DISABLED));
        return GTK_THEME_DREW_BOX;
    }
    return 0;
}

static int tab_side(const Path *p, int header)
{
    return has_class(p, header, "bottom") ? BOTTOM_SIDE : has_class(p, header, "left") ? LEFT_SIDE : has_class(p, header, "right") ? RIGHT_SIDE : TOP_SIDE;
}

static int notebook_box(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b, int state)
{
    GtkWidget *w = part->widget;
    const int header = inside(p, "header");
    if (is(p, 0, "tab") && header) {
        const int side = tab_side(p, header);
        draw_tab(cr, b, side, part->first, part->last, (state & (HOT | DISABLED)) | (state & ON ? ON : 0));
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "stack") && w && GTK_IS_NOTEBOOK(w) && gtk_notebook_get_show_border(GTK_NOTEBOOK(w))) {
        const GtkPositionType side = gtk_notebook_get_tab_pos(GTK_NOTEBOOK(w));
        /* The tabs are drawn afterwards, over its edge. */
        const int over = gtk_notebook_get_show_tabs(GTK_NOTEBOOK(w)) ? -1 : 0;
        draw_tab_pane(cr, inset(b, side == GTK_POS_LEFT ? over : 0, side == GTK_POS_TOP ? over : 0, side == GTK_POS_RIGHT ? over : 0,
                                side == GTK_POS_BOTTOM ? over : 0));
        return GTK_THEME_DREW_BOX;
    }
    return 0;
}

static int menu_box(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b, int state)
{
    GtkWidget *w = part->widget;
    state &= DISABLED | HOT | DOWN | ON | MIXED | INACTIVE;
    if (is(p, 0, "menubar")) {
        draw_menu_bar(cr, b, state);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "menu")) {
        draw_menu(cr, b);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "menuitem") && is(p, 1, "menubar")) {
        GtkWidget *menu = w && GTK_IS_MENU_ITEM(w) ? gtk_menu_item_get_submenu(GTK_MENU_ITEM(w)) : NULL;
        draw_menu_bar_item(cr, b, state | (state & HOT && menu && gtk_widget_get_visible(menu) ? DOWN : 0));
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "menuitem")) {
        draw_menu_item(cr, b, state);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "separator") && inside(p, "menu") == 1) {
        draw_menu_separator(cr, b);
        return GTK_THEME_DREW_BOX;
    }
    if ((is(p, 0, "check") || is(p, 0, "radio")) && w) {
        const Box all = place(w, NULL), at = box(rtl(w) ? all.w - menu_gutter() : 0, 0, menu_gutter(), all.h);
        draw_menu_mark(cr, at, is(p, 0, "radio"), state | state_of(gtk_widget_get_state_flags(w) & (GTK_STATE_FLAG_PRELIGHT | GTK_STATE_FLAG_INSENSITIVE)));
        return ALL;
    }
    if (is(p, 0, "arrow") && inside(p, "menuitem")) {
        draw_menu_arrow(cr, within(b, w), rtl(w), state);
        return ALL;
    }
    return 0;
}

static int draw(cairo_t *cr, const GtkThemePart *part, const Path *p, Box b)
{
    GtkWidget *w = part->widget;
    const int state = state_of(part->state);
    int n;
    bool up = false;

    if ((n = own_look(cr, part, p, b, state)) != WINDOWS)
        return n;
    if (part->kind == GTK_THEME_PART_OUTLINE || part->kind == GTK_THEME_PART_FOCUS) {
        if (is(p, 0, "button")) {
            const int in = look.theme ? 3 : 4;
            if (!has_class(p, 0, "flat") && !inside(p, "toolbar") && !inside(p, "headerbar") && !has_class(p, 0, "combo") && !is(p, 1, "header"))
                draw_focus(cr, inset(b, in, in, in, in), look.face);
        } else if ((is(p, 0, "checkbutton") || is(p, 0, "radiobutton")) && w && GTK_IS_BIN(w) && gtk_bin_get_child(GTK_BIN(w))) {
            draw_focus(cr, inset(place(gtk_bin_get_child(GTK_BIN(w)), w), 0, -1, -1, -1), look.face);
        } else if (is(p, 0, "tab")) {
            draw_focus(cr, inset(b, 4, 4, 4, 2), look.face);
        } else if (inside(p, "treeview") || is(p, 0, "treeview") || is(p, 0, "iconview") || is(p, 0, "row")) {
            draw_focus(cr, b, part->state & GTK_STATE_FLAG_SELECTED ? look.highlight : look.window);
        } else if (!is(p, 0, "entry") && !is(p, 0, "textview") && !is(p, 0, "scale") && !is(p, 0, "combobox") && !is(p, 0, "treeview")) {
            draw_focus(cr, b, look.face);
        }
        return ALL;
    }
    if (part->kind == GTK_THEME_PART_CHECK || part->kind == GTK_THEME_PART_OPTION) {
        draw_check(cr, b, part->kind == GTK_THEME_PART_OPTION, state & ~FOCUS);
        return ALL;
    }
    if (part->kind == GTK_THEME_PART_EXPANDER) {
        draw_expander(cr, b, part->state & GTK_STATE_FLAG_CHECKED);
        return ALL;
    }
    if (part->kind == GTK_THEME_PART_ARROW) {
        const int turn = ((int)floor(part->angle / G_PI_2 + 0.5) % 4 + 4) % 4;
        draw_arrow(cr, b, turn == 0 ? UP : turn == 1 ? RIGHT : turn == 2 ? DOWNWARDS : LEFT, state, look.button_text);
        return ALL;
    }
    /* What applications draw themselves with the parts of a button and so on (and tooltips) */
    if (part->kind == GTK_THEME_PART_BACKGROUND || part->kind == GTK_THEME_PART_FRAME) {
        static const char *const names[] = { "button", "entry", "tooltip", "menu", "menuitem", "menubar", "toolbar", "headerbar" };
        for (n = 0; n < (int)G_N_ELEMENTS(names) && !is(p, 0, names[n]); n++)
            ;
        if (n == G_N_ELEMENTS(names))
            return 0;
        if (part->kind == GTK_THEME_PART_FRAME)
            return ALL;
    } else if (part->kind != GTK_THEME_PART_BOX) {
        return 0;
    }

    if (is(p, 0, "button") || is(p, 0, "modelbutton"))
        return button(cr, part, p, b, state);
    if (is(p, 0, "menubar") || is(p, 0, "menu") || is(p, 0, "menuitem") || inside(p, "menuitem") || inside(p, "menu") == 1)
        return menu_box(cr, part, p, b, state);
    if (is(p, 0, "check") || is(p, 0, "radio")) {
        if (is(p, 1, "modelbutton"))
            draw_menu_mark(cr, b, is(p, 0, "radio"), state);
        else
            draw_check(cr, b, is(p, 0, "radio"), state & ~FOCUS);
        return ALL;
    }
    if (is(p, 0, "combobox") && w && GTK_IS_COMBO_BOX(w)) {
        combo_box(cr, w, b, state);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "arrow")) {
        if (inside(p, "combobox"))
            return ALL;
        if (inside(p, "expander")) {
            draw_expander(cr, b, state & ON);
            return ALL;
        }
        return 0;
    }
    if (is(p, 0, "image") && part->last && inside(p, "header") && inside(p, "treeview")) {
        if (header_sort(gtk_widget_get_ancestor(w, GTK_TYPE_BUTTON), &up)) {
            draw_sort_arrow(cr, b, up);
            return ALL;
        }
        return 0;
    }
    if (is(p, 0, "progress") && inside(p, "entry") == 1) {
        /* light: the text goes over it (GIMP's scales with a number in them) */
        fill_box(cr, b, state & DISABLED ? mixed(look.face, look.shadow, 0.15) : mixed(look.window, look.highlight, 0.4));
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "entry")) {
        if (in_spin(p) == 1 || inside(p, "combobox"))
            return GTK_THEME_DREW_BOX;
        if (!has_class(p, 0, "flat"))
            draw_field(cr, b, state, 0);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "spinbutton") || has_class(p, 0, "spinbutton")) {
        if (has_class(p, 0, "vertical"))
            draw_field(cr, b, state, 0);
        else
            draw_spin(cr, b, state);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "switch")) {
        draw_progress_track(cr, b, false);
        if (state & ON)
            fill_box(cr, inset(b, 2, 2, 2, 2), state & DISABLED ? look.shadow : look.highlight);
        return GTK_THEME_DREW_BOX;
    }
    if ((n = range_box(cr, part, p, b, state)) || (n = notebook_box(cr, part, p, b, state)))
        return n;
    if ((is(p, 0, "scrolledwindow") && has_class(p, 0, "frame")) || (is(p, 0, "viewport") && has_class(p, 0, "frame"))) {
        GtkWidget *child = w && GTK_IS_BIN(w) ? gtk_bin_get_child(GTK_BIN(w)) : NULL;
        if (inside(p, "combobox")) /* its list, in a thin frame */
            frame(cr, b, look.window_frame, look.window_frame);
        else if (child && GTK_IS_TEXT_VIEW(child))
            draw_field_border(cr, b, state_of(gtk_widget_get_state_flags(child)), visible_scrolls(w));
        else
            draw_view_border(cr, b, child && GTK_IS_TREE_VIEW(child), view_color(child));
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "border") && is(p, 1, "frame")) {
        if (has_class(p, 1, "flat") || inside(p, "statusbar"))
            return GTK_THEME_DREW_BOX;
        if (w && GTK_IS_FRAME(w) && !gtk_frame_get_label_widget(GTK_FRAME(w)) && gtk_frame_get_shadow_type(GTK_FRAME(w)) == GTK_SHADOW_IN)
            draw_view_border(cr, b, false, look.face);
        else
            draw_group(cr, b, state);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "separator")) {
        const bool horizontal = has_class(p, 0, "horizontal");
        if (is(p, 1, "paned"))
            return GTK_THEME_DREW_BOX;
        if (inside(p, "toolbar") || inside(p, "headerbar"))
            draw_tool_separator(cr, b, horizontal);
        else if (horizontal)
            frame(cr, box(b.x, b.y + b.h / 2 - 1, b.w, 2), look.shadow, look.hilight);
        else
            frame(cr, box(b.x + b.w / 2 - 1, b.y, 2, b.h), look.shadow, look.hilight);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "toolbar") || is(p, 0, "headerbar") || is(p, 0, "actionbar")) {
        const bool vertical = w && GTK_IS_ORIENTABLE(w) && is(p, 0, "toolbar") &&
                              gtk_orientable_get_orientation(GTK_ORIENTABLE(w)) == GTK_ORIENTATION_VERTICAL;
        draw_tool_bar(cr, b, vertical);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "statusbar")) {
        draw_status(cr, b);
        if (look.theme)
            theme_draw(look.theme, cr, inset(b, 0, 2, 0, 0), "status", 1, 1);
        else
            frame(cr, inset(b, 0, 2, 0, 0), look.shadow, look.hilight);
        return GTK_THEME_DREW_BOX;
    }
    if (is(p, 0, "tooltip")) {
        draw_tooltip(cr, b);
        return GTK_THEME_DREW_BOX;
    }
    return 0;
}

G_MODULE_EXPORT int gtk_theme_engine_draw(cairo_t *cr, const GtkThemePart *part, double x, double y, double width, double height)
{
    static int debug = -1;
    if (debug < 0)
        debug = g_strcmp0(g_getenv("WIN4WINE_GTK_DEBUG"), "1") == 0;
    if (debug)
        g_printerr("win4wine-gtk3: %d %s %s state %x %g,%g %gx%g%s%s\n", part->kind, part->path, part->widget ? G_OBJECT_TYPE_NAME(part->widget) : "-",
                   part->state, x, y, width, height, part->first ? " first" : "", part->last ? " last" : "");
    Path p = { .count = 0 };
    char *path = g_strdup(part->path), *slash;
    while (p.count < 32 && (slash = strrchr(path, '/'))) {
        *slash = 0;
        p.nodes[p.count++] = slash + 1;
    }
    p.nodes[p.count++] = path;
    scale = part->widget ? gtk_widget_get_scale_factor(part->widget) : 1;
    if (scale > 1)
        cairo_scale(cr, 1.0 / scale, 1.0 / scale);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    const int drew = draw(cr, part, &p, pixels(x, y, width, height));
    g_free(path);
    return drew;
}

/* ---- The CSS ---- */

static GString *css;
static int css_scale = 1;

/* A length of the screen's pixels in CSS's */
static void length(int device)
{
    if (device % css_scale == 0)
        g_string_append_printf(css, "%dpx", device / css_scale);
    else
        g_string_append_printf(css, "%s%d.%02dpx", device < 0 ? "-" : "", ABS(device) / css_scale, ABS(device) % css_scale * 100 / css_scale);
}

/* TEXT with $n for the next length and #c for the next color */
static void put(const char *text, ...)
{
    va_list all;
    va_start(all, text);
    for (const char *c = text; *c; c++) {
        if (c[0] == '$') {
            length(va_arg(all, int));
        } else if (c[0] == '#') {
            g_string_append_printf(css, "#%06x", va_arg(all, guint32) & 0xffffff);
        } else {
            g_string_append_c(css, *c);
        }
    }
    va_end(all);
    g_string_append_c(css, '\n');
}

static void put_font(const char *selector, const Font *f)
{
    g_string_append_printf(css, "%s { font-family: \"%s\"; font-weight: %s; font-style: %s; font-size: ", selector, f->family,
                           f->bold ? "bold" : "normal", f->italic ? "italic" : "normal");
    length(f->pixels);
    g_string_append(css, "; }\n");
}

/* The names of colors that applications' own CSS uses */
static void put_names(void)
{
    const struct { const char *names; guint32 color; } all[] = {
        { "theme_bg_color theme_unfocused_bg_color insensitive_bg_color bg_color dialog_bg_color window_bg_color headerbar_bg_color popover_bg_color", look.face },
        { "theme_fg_color theme_unfocused_fg_color fg_color wm_title window_fg_color headerbar_fg_color dialog_fg_color popover_fg_color", look.window_text },
        { "theme_base_color theme_unfocused_base_color insensitive_base_color base_color content_view_bg text_view_bg view_bg_color card_bg_color", look.window },
        { "theme_text_color theme_unfocused_text_color text_color view_fg_color card_fg_color", look.window_text },
        { "theme_selected_bg_color theme_unfocused_selected_bg_color selected_bg_color accent_color accent_bg_color", look.highlight },
        { "theme_selected_fg_color theme_unfocused_selected_fg_color selected_fg_color accent_fg_color", look.highlight_text },
        { "insensitive_fg_color unfocused_insensitive_color", look.gray_text },
        { "borders unfocused_borders wm_borders_edge", look.shadow }, { "link_color", look.hot_track },
        { "tooltip_bg_color", look.info }, { "tooltip_fg_color", look.info_text },
        { "warning_color warning_bg_color", 0xf57900 }, { "error_color destructive_color error_bg_color", 0xcc0000 },
        { "success_color success_bg_color", 0x33a02c },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(all); i++) {
        char **names = g_strsplit(all[i].names, " ", 0);
        for (char **n = names; *n; n++)
            g_string_append_printf(css, "@define-color %s #%06x;\n", *n, all[i].color);
        g_strfreev(names);
    }
}

static char *make_css(void)
{
    const bool classic = !look.theme;
    const int line = text_line(&look.message), menu_line = text_line(&look.menu_font), item = menu_item_height(menu_line);
    const int check = check_size(false), room = combo_border(false), beside = px(look.modern ? 7 : 6);
    const int button_pad = MAX(px(2), (px(23) - line) / 2), field_pad = px(look.modern ? 3 : 1) + 2 - 2 * look.modern, field_end = MAX(field_pad, px(21) - line - field_pad); /* the text at the top, as in EDIT */
    int thumb, depth;
    slider_size(false, false, &thumb, &depth);
    css = g_string_new("/* win4wine */\n");
    put_names();

    /* Windows and text */
    put(".background { background-color: #; color: #; caret-color: #; -gtk-icon-style: regular; }", look.face, look.window_text, look.window_text);
    put_font(".background", &look.message);
    put("* { -GtkWidget-cursor-aspect-ratio: 0.04; outline-style: dotted; outline-width: 1px; }");
    put(".view, textview text, iconview, list, treeview.view { background-color: #; color: #; }", look.window, look.window_text);
    put("textview, textview border { background-color: #; }", look.window);
    put("textview.sourceview border, textview border.left { background-color: #; }", look.face);
    /* (Not just any "*:selected": a container may be, with nothing that shows it.) */
    put("selection, .view:selected, treeview:selected, .cell:selected, treeview.view:selected, iconview:selected, row:selected, flowboxchild:selected, label selection,"
        " entry selection, textview text selection { background-color: #; color: #; }", look.highlight, look.highlight_text);
    put("treeview.view:selected:not(:focus), row:selected:not(:focus) { background-color: #; color: #; }", look.face, look.button_text);
    put("tab, tab:selected, tab label, check:selected, radio:selected { background-color: transparent; color: inherit; }");
    put("label:disabled, *:disabled { color: #; }", look.gray_text);
    if (classic)
        put("button label:disabled, checkbutton label:disabled, radiobutton label:disabled, menuitem label:disabled, button:disabled > label"
            " { color: #; text-shadow: 1px 1px #; }", look.shadow, look.hilight);
    put(".view:disabled, treeview.view:disabled, textview text:disabled { background-color: #; color: #; }", look.face, look.gray_text);
    put("image:disabled, button:disabled image { -gtk-icon-effect: dim; opacity: 0.6; }");
    put("*:link, button.link, label link { color: #; text-decoration-line: underline; } *:visited { color: #; }", look.hot_track, (guint32)0x800080);
    put("placeholder { color: #; }", look.gray_text);
    put("rubberband, .rubberband { background-color: alpha(#, 0.2); border: 1px solid #; }", look.highlight, look.highlight);
    put(".dim-label { opacity: 1; color: #; }", look.gray_text);

    /* Buttons */
    put("button { min-height: $; min-width: $; padding: $ $; }", line, px(16), button_pad, px(6));
    put("button.text-button { min-width: $; }", px(75) - 2 * px(6));
    put("buttonbox button { min-width: $; }", px(75) - 2 * px(6));
    put("button.flat, toolbar button, headerbar button, stackswitcher button, button.image-button { min-width: $; padding: $ $; }", px(16), px(3), px(3));
    put("headerbar button.text-button, button.flat.text-button, stackswitcher button { padding: $ $; min-width: 0; }", px(3), px(6));
    if (classic) {
        put("button:active, button:checked { padding: $ $ $ $; }", button_pad + 1, px(6) - 1, button_pad - 1, px(6) + 1);
        put("button.flat:active, button.flat:checked, toolbar button:active, toolbar button:checked, headerbar button:active, headerbar button:checked,"
            " button.image-button:active, button.image-button:checked { padding: $ $ $ $; }", px(3) + 1, px(3) - 1, px(3) - 1, px(3) + 1);
    }
    put("button.link { padding: 0; min-width: 0; } button.link > label { color: #; text-decoration-line: underline; }", look.hot_track);
    put("button.circular, button.osd { min-width: $; }", px(16));
    put("buttonbox { -GtkButtonBox-child-min-width: 0; -GtkButtonBox-child-min-height: 0; -GtkButtonBox-child-internal-pad-x: 0; -GtkButtonBox-child-internal-pad-y: 0; }");
    put(".dialog-action-area { margin: $; } ", px(9));
    put("checkbutton, radiobutton { padding: $ 0; }", px(1));
    put("check { min-width: $; min-height: $; margin-right: $; }", check, check, px(4));
    put("radio { min-width: $; min-height: $; margin-right: $; }", check_size(true), check_size(true), px(4) - 1 + look.modern);
    put("checkbutton:dir(rtl) check, radiobutton:dir(rtl) radio { margin-right: 0; margin-left: $; }", px(4));
    put("treeview.view check, treeview.view radio { margin: 0; }");
    put("switch { padding: $; min-width: $; } switch slider { min-width: $; min-height: $; } switch image { color: transparent; }", px(2), px(36), px(18), px(15));

    /* Fields */
    put("entry { min-height: $; padding: $ $ $ $; caret-color: #; color: #; }", line, field_pad, px(3) + 3, field_end, px(3) + 3, look.window_text, look.window_text);
    put("entry image.left { padding-right: $; } entry image.right { padding-left: $; } entry:disabled { color: #; }"
        " entry progress { border: 0 solid #; border-bottom-width: $; }", px(3), px(3), look.gray_text, look.highlight, px(2));
    put(".spinbutton { color: #; } .spinbutton.horizontal { padding: 0; }", look.window_text);
    put(".spinbutton.horizontal entry { padding: $ 0 $ $; min-width: $; }", field_pad, field_end, px(3) + 3, px(20));
    put(".spinbutton.vertical entry { padding: $; }", px(3));

    /* Combo boxes, whose lists look like those of list boxes */
    put("combobox { -GtkComboBox-appears-as-list: true; color: #; }", look.window_text);
    put("combobox button.combo, combobox button.combo:active, combobox button.combo:checked { min-height: $; min-width: 0; padding: $ $ $ $; }",
        MAX(line, px(13)), px(2), room, px(2), look.modern ? room + px(1) : px(2)); /* (the text has two more pixels around it) */
    put("combobox arrow, combobox button.combo arrow { min-width: $; min-height: $; color: transparent; }", look.scroll, px(9));
    put("combobox entry { padding-right: $; }", px(2));
    put("combobox box.linked > button.combo:not(:only-child) { padding: 0 $ 0 0; }", combo_border(true));
    if (!look.modern)
        put("combobox button.combo:focus:not(:checked) cellview { color: #; }", look.highlight_text);
    put("combobox cellview { padding: 0; } combobox window.popup scrolledwindow.frame { border: 1px solid #; }", look.window_frame);
    put("combobox window.popup treeview.view:selected, combobox window.popup treeview.view:selected:not(:focus) { background-color: #; color: #; }",
        look.highlight, look.highlight_text);

    /* Scroll bars */
    put("scrollbar { -GtkScrollbar-has-backward-stepper: true; -GtkScrollbar-has-forward-stepper: true;"
        " -GtkScrollbar-has-secondary-backward-stepper: false; -GtkScrollbar-has-secondary-forward-stepper: false; }");
    put("scrollbar button, scrollbar button:active { min-width: $; min-height: $; padding: 0; }", look.scroll, look.scroll);
    put("scrollbar slider { min-width: $; min-height: $; }", look.scroll, look.scroll);
    put("scrollbar.vertical slider { min-height: $; } scrollbar.horizontal slider { min-width: $; }", px(8), px(8));
    put("scrolledwindow { -GtkScrolledWindow-scrollbar-spacing: 0; } scrolledwindow junction { background-color: #; }", look.face);
    put("scrolledwindow.frame, viewport.frame { border: $ solid transparent; }", 2);

    /* Sliders and progress bars */
    put("scale.horizontal { padding: $ $; min-height: $; } scale.vertical { padding: $ $; min-width: $; }", px(2), px(13), depth, px(13), px(2), depth);
    put("scale.horizontal trough { min-height: $; min-width: $; } scale.vertical trough { min-width: $; min-height: $; }", px(4), px(80), px(4), px(80));
    put("scale.horizontal slider { min-width: $; min-height: $; margin: $ 0; } scale.vertical slider { min-width: $; min-height: $; margin: 0 $; }",
        thumb, depth, -(depth - px(4)) / 2, depth, thumb, -(depth - px(4)) / 2);
    put("scale indicator { min-width: 1px; min-height: 1px; }");
    put("scale.horizontal marks.top { margin-bottom: $; } scale.horizontal marks.bottom { margin-top: $; } scale.horizontal indicator { min-height: $; }",
        px(9), px(9), px(4));
    put("scale.vertical marks.top { margin-right: $; } scale.vertical marks.bottom { margin-left: $; } scale.vertical indicator { min-width: $; }",
        px(9), px(9), px(4));
    put("progressbar.horizontal trough { min-height: $; min-width: $; } progressbar.vertical trough { min-width: $; min-height: $; }", px(16), px(100), px(16), px(100));
    put("levelbar trough { padding: 1px; } levelbar.horizontal block { min-height: $; min-width: $; } levelbar.vertical block { min-width: $; min-height: $; }",
        px(12), px(8), px(12), px(8));

    /* Tabs: 21 pixels high, over the pane's edge */
    put("notebook tab { padding: $ $; min-height: $; } notebook header.left tab, notebook header.right tab { padding: $ $; }",
        MAX(px(2), (px(21) - line) / 2), px(6), line, px(4), px(6));
    /* (The first and last one's outer edges are inside, for when they are selected.) */
    put("notebook header.top tab:first-child, notebook header.bottom tab:first-child { padding-left: $; }"
        " notebook header.top tab:last-child, notebook header.bottom tab:last-child { padding-right: $; }", px(6) + 2, px(6) + 2);
    put("notebook tab button, notebook tab button:active { padding: 0; min-width: $; min-height: $; margin-left: $; }", px(14), px(14), px(4));
    put("notebook.frame > stack { padding: $; }", 2);
    put("notebook > header > tabs > arrow { min-width: $; min-height: $; }", px(16), px(16));

    /* Lists */
    put("treeview.view { -GtkTreeView-expander-size: $; -GtkTreeView-horizontal-separator: 4; -GtkTreeView-vertical-separator: 0; -GtkTreeView-allow-rules: false;"
        " -GtkTreeView-grid-line-width: 1; border-left-color: #; border-top-color: #; }", px(11), look.shadow, look.light);
    g_string_truncate(css, css->len);
    put("treeview.view.expander { min-width: $; min-height: $; color: #; }", px(11), px(11), look.window_text);
    put("treeview.view.separator { min-height: 2px; color: #; }", look.shadow);
    put("treeview header button, treeview header button:active { padding: $ $; min-height: $; min-width: 0; font-weight: normal; color: #; }",
        look.modern ? px(4) : px(2), px(6), line, look.button_text);
    put("treeview.view header button image { min-width: $; }", px(9));
    put("treeview.view.progressbar { background-color: #; color: #; } treeview.view.trough { background-color: #; }",
        look.highlight, look.highlight_text, look.face);
    put("row { padding: $; } list separator { min-height: 1px; }", px(2));
    put(".sidebar, placessidebar list, stacksidebar list { background-color: #; }", look.window);
    put("placessidebar row { padding: $ $; min-height: $; } placessidebar row image { padding-right: $; }", 0, px(4), px(17), px(4));
    put("expander arrow { min-width: $; min-height: $; margin-right: $; }", px(11), px(11), px(3));

    /* Menus */
    put_font("menu, menubar, popover.background, .context-menu", &look.menu_font);
    put("menubar { color: #; } menubar > menuitem { padding: $ $; min-height: $; color: #; }", menu_bar_text_color(0),
        MAX(px(2), (MAX(look.menu_height, menu_line + px(4)) - menu_line) / 2), beside, menu_line, menu_bar_text_color(0));
    put("menubar > menuitem:hover, menubar > menuitem:hover label { color: #; } menubar:backdrop > menuitem { color: #; } menubar > menuitem:disabled label { color: #; }",
        menu_bar_text_color(HOT), menu_bar_text_color(INACTIVE), menu_bar_text_color(DISABLED));
    put("menu, .csd.popup menu { padding: $; color: #; background-color: #; -GtkMenu-horizontal-offset: -2; -GtkMenu-vertical-offset: -1; }", px(3), menu_text_color(0), look.menu);
    /* The marks' column is the items' padding and GTK's own column for marks and images
     * ("toggle size"), which can not be all of it: GTK makes the items that high as well.
     * So images are in it too, and marks still have room where a program sets the padding.
     * GTK asks a mark of no menu for the width where a menu has neither; for a combo
     * box's menu, nothing. */
    const int text_at = menu_gutter() + px(look.modern ? 5 : 2), marks = MIN(text_at, menu_line), before = text_at - marks;
    const int image = 16, image_left = before - (menu_gutter() - image) / 2;
    put("menu menuitem { padding: $ $ $ $; min-height: $; min-width: $; color: #; -GtkMenuItem-toggle-spacing: 0; }", (item - menu_line) / 2, px(17),
        item - menu_line - (item - menu_line) / 2, before, menu_line, px(40), menu_text_color(0));
    put("menuitem check, menuitem radio { min-width: $; min-height: 1px; margin: 0; padding: 0; border: none; }", marks);
    put("menu menuitem > image { margin: 0 $ 0 $; }", marks - image + image_left, -image_left);
    g_string_append(css, "#gtk-combobox-popup-menu"); /* put() takes # for a color. */
    put(" menuitem { padding-left: $; }", text_at);
    put("menu menuitem:hover, menu menuitem:hover > label, menu menuitem:hover > box > label { color: #; }", menu_text_color(HOT));
    put("menu menuitem:disabled, menu menuitem label:disabled { color: #; }", menu_text_color(DISABLED));
    if (classic)
        put("menu menuitem:disabled:hover label { text-shadow: none; }");
    put("menu menuitem arrow { min-width: $; min-height: $; margin-right: $; }", px(10), px(10), -px(17) + px(look.modern ? 3 : 1));
    put("menu separator { min-height: $; padding: 0; margin: 0; }", menu_separator_height());
    put("menu menuitem accelerator { color: inherit; margin-left: $; }", px(12));
    put("menu > arrow { min-height: $; min-width: $; background-color: #; }", px(16), px(16), look.menu);
    put("popover.background { background-color: #; border: 1px solid #; padding: $; color: #; }", look.menu, look.shadow, px(3), menu_text_color(0));
    put("modelbutton { padding: $ $ $ $; min-height: $; } modelbutton:hover { color: #; }", (item - menu_line) / 2, px(12), (item - menu_line + 1) / 2, px(12), menu_line,
        menu_text_color(HOT));
    put("modelbutton check, modelbutton radio, modelbutton arrow { min-width: $; min-height: $; margin: 0; }", px(12), px(12));

    /* Bars. A title bar of the application's own is a tool bar below the window's real one. */
    put("toolbar, headerbar, actionbar > revealer > box { padding: $ $; color: #; } headerbar { min-height: $; } headerbar entry, headerbar spinbutton, headerbar combobox { margin: $ 0; }",
        px(2), px(2), look.window_text, px(24), px(1));
    put("toolbar separator, headerbar separator { min-width: $; min-height: $; } separator { min-width: 2px; min-height: 2px; }", px(6), px(6));
    put("headerbar .title { font-weight: normal; } headerbar .subtitle { color: #; }", look.gray_text);
    put("paned > separator { min-width: $; min-height: $; }", px(4), px(4));
    put_font("statusbar", &look.status);
    put("statusbar { padding: $ $ $ $; } searchbar > revealer > box { padding: $; background-color: #; }", px(4), px(3), px(2), px(3), px(3), look.face);
    put("infobar { background-color: #; color: #; } infobar > revealer > box { padding: $; border-bottom: 1px solid #; }", look.info, look.info_text, px(4), look.shadow);
    put_font("tooltip, tooltip.background", &look.status);
    put("tooltip.background { padding: $ $; background-color: transparent; color: #; }", px(look.modern ? 3 : 2), px(look.modern ? 5 : 3),
        look.modern ? theme_color(look.theme, "tooltip", 1, 1, "textcolor", look.info_text) : look.info_text);
    put("frame > label { padding: 0 $; margin-left: $; color: #; }", px(2), px(7) - 1,
        look.theme ? theme_color(look.theme, "button", 4, 1, "textcolor", look.window_text) : look.window_text);
    put("frame > border { border: $ solid transparent; } frame.flat > border { border: 0; }", 2);

    /* Dialogs */
    put("messagedialog .titlebar { min-height: 0; } messagedialog label.title { font-weight: normal; }");
    if (look.modern)
        put("label.win4wine-title { font-size: $; color: #; }", look.message.pixels * 4 / 3, (guint32)0x003399);
    put("calendar { background-color: #; color: #; padding: $; } calendar.header { background-color: #; color: #; border: 0; }"
        " calendar:selected { background-color: #; color: #; } calendar:indeterminate { color: #; }",
        look.window, look.window_text, px(2), look.active_title, look.title_text, look.highlight, look.highlight_text, look.gray_text);
    put("filechooser revealer > .view { background-color: #; color: #; }", look.face, look.window_text);
    put("filechooser .path-bar button.text-button { min-width: 0; }");
    put("stackswitcher button { min-width: $; } colorswatch { border: 1px solid #; } colorswatch overlay { border: 1px solid #; }", px(40), look.shadow, look.window);
    return g_string_free(g_steal_pointer(&css), FALSE);
}

G_MODULE_EXPORT char *gtk_theme_engine_css(void)
{
    const char *forced = g_getenv("GDK_SCALE");
    css_scale = CLAMP(forced ? atoi(forced) : 1, 1, 4);
    char *text = make_css();
    if (!g_strcmp0(g_getenv("WIN4WINE_GTK_DEBUG"), "css"))
        g_printerr("%s", text);
    return text;
}

/* ---- The settings ---- */

/* The icon theme that an application asks for first makes the settings while it is made itself, and is only then the
 * default one: another look when windows are shown. */
static void icon_path(void)
{
    GtkIconTheme *t = gtk_icon_theme_get_default();
    const char *icons = look_icons(NULL);
    if (icons && !g_object_get_data(G_OBJECT(t), "win4wine-icons")) {
        g_object_set_data(G_OBJECT(t), "win4wine-icons", t);
        gtk_icon_theme_append_search_path(t, icons);
    }
}

/* The room of a spin box's buttons: our GTK puts one over the other in the room of both, for which an
 * application's own margins between buttons (GIMP's) would not do. So this is above its CSS. */
static void room(void)
{
    static GtkCssProvider *over;
    if (!over) {
        over = gtk_css_provider_new();
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(over), GTK_STYLE_PROVIDER_PRIORITY_USER - 10);
    }
    GString *before = css;
    css = g_string_new(NULL);
    put(".spinbutton.horizontal button.up, .spinbutton.horizontal button.down { padding: 0; min-height: 0; border-width: 0; }");
    put(".spinbutton.horizontal button.up { min-width: $; margin: $ $ 0 0; } .spinbutton.horizontal button.down { min-width: $; margin: 0 $ $ 0; }",
        spin_width() / 2, spin_border(), spin_border(), spin_width() - spin_width() / 2 - spin_border(), spin_border(), spin_border());
    gtk_css_provider_load_from_data(over, css->str, -1, NULL);
    g_string_free(css, TRUE);
    css = before;
}

static void apply(GtkSettings *s)
{
    static char *under;
    if (!under) {
        g_object_get(s, "gtk-icon-theme-name", &under, NULL);
        if (!under || !strcmp(under, "win4wine")) {
            g_free(under);
            under = g_strdup("hicolor");
        }
    }
    if (look_icons(under)) {
        icon_path();
        g_object_set(s, "gtk-icon-theme-name", "win4wine", NULL);
    }
    /* In points, for the applications that read it themselves */
    char points[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(points, sizeof(points), "%.4g", look.message.pixels * 72.0 / look.dpi);
    char *font = g_strdup_printf("%s%s %s", look.message.family, look.message.bold ? " Bold" : "", points);
    g_object_set(s, "gtk-font-name", font, "gtk-double-click-time", look.double_click, "gtk-cursor-blink", look.caret_blink > 0,
                 "gtk-cursor-blink-time", MAX(100, 2 * look.caret_blink), "gtk-xft-antialias", look.smoothing > 0, "gtk-xft-hinting", 1,
                 "gtk-xft-hintstyle", "hintfull", "gtk-xft-rgba", look.smoothing == 2 ? "rgb" : "none", "gtk-enable-animations", FALSE,
                 "gtk-primary-button-warps-slider", FALSE, "gtk-dialogs-use-header", FALSE, "gtk-application-prefer-dark-theme", FALSE, NULL);
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    g_object_set(s, "gtk-alternative-button-order", TRUE, "gtk-auto-mnemonics", !look.underlines, "gtk-menu-images", FALSE, "gtk-button-images", FALSE,
                 "gtk-toolbar-style", GTK_TOOLBAR_ICONS, "gtk-toolbar-icon-size", GTK_ICON_SIZE_SMALL_TOOLBAR, "gtk-menu-popup-delay", look.menu_delay, NULL);
    G_GNUC_END_IGNORE_DEPRECATIONS
    room();
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(s), "gtk-overlay-scrolling"))
        g_object_set(s, "gtk-overlay-scrolling", FALSE, NULL);
    g_free(font);
}

/* The font smoothing of what is on the screen already; and lists keep a picture of their rows. */
static void smoothing(GtkWidget *w, gpointer data)
{
    PangoContext *c = gtk_widget_get_pango_context(w);
    pango_cairo_context_set_font_options(c, gdk_screen_get_font_options(gtk_widget_get_screen(w)));
    pango_context_changed(c);
    if (GTK_IS_TREE_VIEW(w) && gtk_widget_get_realized(w))
        gdk_window_invalidate_rect(gtk_tree_view_get_bin_window(GTK_TREE_VIEW(w)), NULL, TRUE);
    else
        gtk_widget_queue_draw(w);
    if (GTK_IS_CONTAINER(w))
        gtk_container_forall(GTK_CONTAINER(w), smoothing, data);
}

static void changed(void)
{
    GtkSettings *s = gtk_settings_get_default();
    if (!s)
        return;
    apply(s);
    g_object_notify(G_OBJECT(s), "gtk-theme-name"); /* the CSS again */
    GList *all = gtk_window_list_toplevels();
    g_list_foreach(all, (GFunc)smoothing, NULL);
    g_list_free(all);
}

/* ---- What is neither CSS nor a setting ---- */

static void plain_text(GObject *label, GParamSpec *p, gpointer data)
{
    (void)p, (void)data;
    if (gtk_label_get_attributes(GTK_LABEL(label))) /* GTK's bold ones */
        gtk_label_set_attributes(GTK_LABEL(label), NULL);
}

/* A message box as Windows has them: an icon beside texts that start at the left */
static void message_box(GtkMessageDialog *m)
{
    static const char *const names[] = { [GTK_MESSAGE_INFO] = "dialog-information", [GTK_MESSAGE_WARNING] = "dialog-warning",
                                         [GTK_MESSAGE_QUESTION] = "dialog-question", [GTK_MESSAGE_ERROR] = "dialog-error" };
    const int s = MAX(1, gtk_widget_get_scale_factor(GTK_WIDGET(m)));
    GtkWidget *area = gtk_message_dialog_get_message_area(m), *around = gtk_widget_get_parent(area), *image = NULL, *buttons;
    GtkMessageType type;
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    g_object_get(m, "message-type", &type, "image", &image, NULL);
    if (!image && type < G_N_ELEMENTS(names) && names[type]) {
        GtkWidget *icon = gtk_image_new_from_icon_name(names[type], GTK_ICON_SIZE_DIALOG);
        gtk_image_set_pixel_size(GTK_IMAGE(icon), px(32) / s);
        gtk_widget_show(icon);
        gtk_message_dialog_set_image(m, icon);
    }
    g_clear_object(&image);
    buttons = gtk_dialog_get_action_area(GTK_DIALOG(m));
    G_GNUC_END_IGNORE_DEPRECATIONS
    gtk_button_box_set_layout(GTK_BUTTON_BOX(buttons), look.modern ? GTK_BUTTONBOX_END : GTK_BUTTONBOX_CENTER);
    gtk_box_set_spacing(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(m))), px(6) / s);
    gtk_box_set_spacing(GTK_BOX(area), px(look.modern ? 12 : 6) / s);
    gtk_box_set_spacing(GTK_BOX(around), px(12) / s);
    g_object_set(around, "margin-start", px(12) / s, "margin-end", px(12) / s, "margin-top", px(12) / s, NULL);
    GList *labels = gtk_container_get_children(GTK_CONTAINER(area));
    for (GList *i = labels; i; i = i->next)
        if (GTK_IS_LABEL(i->data)) {
            g_object_set(i->data, "halign", GTK_ALIGN_START, "xalign", 0.0, NULL);
            if (i == labels) {
                if (look.modern && labels->next && gtk_widget_get_visible(labels->next->data))
                    gtk_style_context_add_class(gtk_widget_get_style_context(i->data), "win4wine-title");
                g_signal_connect(i->data, "notify::attributes", G_CALLBACK(plain_text), NULL);
                plain_text(i->data, NULL, NULL);
            }
        }
    g_list_free(labels);
}

static void adjust(GtkWidget *w)
{
    static const char done[] = "win4wine-adjusted";
    if (g_object_get_data(G_OBJECT(w), done))
        return;
    g_object_set_data(G_OBJECT(w), done, w);
    if (GTK_IS_TREE_VIEW(w)) {
        GtkTreeModel *model = gtk_tree_view_get_model(GTK_TREE_VIEW(w));
        if (model && !(gtk_tree_model_get_flags(model) & GTK_TREE_MODEL_LIST_ONLY)) {
            if (gtk_tree_view_get_level_indentation(GTK_TREE_VIEW(w)) == 0)
                gtk_tree_view_set_level_indentation(GTK_TREE_VIEW(w), px(4) / MAX(1, gtk_widget_get_scale_factor(w)));
            gtk_tree_view_set_enable_tree_lines(GTK_TREE_VIEW(w), !look.modern);
        }
    } else if (GTK_IS_TOOLBAR(w)) {
        gboolean chosen;
        g_object_get(w, "icon-size-set", &chosen, NULL);
        if (!chosen)
            gtk_toolbar_set_icon_size(GTK_TOOLBAR(w), GTK_ICON_SIZE_SMALL_TOOLBAR);
    } else if (GTK_IS_TEXT_VIEW(w)) {
        GtkTextView *t = GTK_TEXT_VIEW(w);
        const int s = MAX(1, gtk_widget_get_scale_factor(w));
        if (!gtk_text_view_get_left_margin(t) && !gtk_text_view_get_right_margin(t)) {
            gtk_text_view_set_left_margin(t, px(4) / s);
            gtk_text_view_set_right_margin(t, px(4) / s);
        }
        if (!gtk_text_view_get_top_margin(t))
            gtk_text_view_set_top_margin(t, 1);
    } else if (GTK_IS_STATUSBAR(w)) {
        /* (GTK's own margins) */
        if (gtk_widget_get_margin_top(w) == 6)
            g_object_set(w, "margin-top", 0, "margin-bottom", 0, NULL);
        if (gtk_widget_get_margin_start(w) == 10)
            g_object_set(w, "margin-start", 0, "margin-end", 0, NULL);
        g_object_set(gtk_statusbar_get_message_area(GTK_STATUSBAR(w)), "margin", 0, NULL);
    } else if (GTK_IS_MESSAGE_DIALOG(w)) {
        message_box(GTK_MESSAGE_DIALOG(w));
    }
    if (GTK_IS_WINDOW(w)) {
        if (look.underlines) { /* otherwise once a key is pressed */
            gtk_window_set_mnemonics_visible(GTK_WINDOW(w), TRUE);
            gtk_window_set_focus_visible(GTK_WINDOW(w), TRUE);
        }
        GtkWidget *bar = gtk_window_get_titlebar(GTK_WINDOW(w));
        if (bar && g_str_has_prefix(G_OBJECT_TYPE_NAME(bar), "Hdy")) /* libhandy's bars have buttons of their own. */
            g_object_set(gtk_widget_get_settings(w), "gtk-decoration-layout", ":", NULL);
    }
}

static void adjust_all(GtkWidget *w, gpointer data)
{
    adjust(w);
    if (GTK_IS_CONTAINER(w))
        gtk_container_forall(GTK_CONTAINER(w), adjust_all, data);
}

G_MODULE_EXPORT void gtk_theme_engine_show(GtkWidget *window)
{
    if (GTK_IS_WINDOW(window)) {
        icon_path();
        adjust_all(window, NULL);
    }
}

/* Those that come into a window later */
static gboolean mapped(GSignalInvocationHint *hint, guint count, const GValue *values, gpointer data)
{
    (void)hint, (void)count, (void)data;
    adjust(g_value_get_object(values));
    return TRUE;
}

/* For each display, before the application makes its widgets */
G_MODULE_EXPORT void gtk_theme_engine_settings(GtkSettings *s)
{
    static bool watching;
    apply(s);
    if (watching)
        return;
    watching = true;
    g_type_class_ref(GTK_TYPE_WIDGET);
    g_signal_add_emission_hook(g_signal_lookup("map", GTK_TYPE_WIDGET), 0, mapped, NULL, NULL);
    look_watch(changed);
}

G_MODULE_EXPORT int gtk_theme_engine_init(int abi)
{
    if (abi != GTK_THEME_ENGINE_ABI || gtk_check_version(3, 24, 0))
        return 0;
    look_load();
    text_like_windows();
    return 1;
}
