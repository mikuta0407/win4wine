/* GTK 2's theme engine "win4wine" (docs/gtk.md): GtkStyle's drawing functions
 * with the shell's look (draw.c). GTK_PATH finds this module and GTK2_RC_FILES
 * the gtkrc that names it; what that file would say of sizes, colors and fonts
 * depends on the shell's settings, and is made here (settings()).
 *
 * Each call comes with a detail ("button", "trough", "tab") and the widget. A
 * control that GTK draws in parts is drawn from the widget's own place.
 * WIN4WINE_GTK_DEBUG=1 prints the calls. */
#include "look.h"
#include <gtk/gtk.h>
#include <string.h>

typedef struct { GtkStyle parent; } Style;
typedef struct { GtkStyleClass parent; } StyleClass;
typedef struct { GtkRcStyle parent; } RcStyle;
typedef struct { GtkRcStyleClass parent; } RcStyleClass;

static GType style_type, rc_style_type;
static GtkStyleClass *parent_class;

/* ---- Helpers ---- */

static bool is(const char *detail, const char *name)
{
    return detail && !strcmp(detail, name);
}

static void note(const char *what, const char *detail, GtkWidget *w, int state, int shadow, int x, int y, int width, int height)
{
    static int debug = -1;
    if (debug < 0)
        debug = g_getenv("WIN4WINE_GTK_DEBUG") != NULL;
    if (debug)
        g_printerr("win4wine-gtk2: %s %s %s state %d shadow %d %d,%d %dx%d\n", what, detail ? detail : "-",
                   w ? G_OBJECT_TYPE_NAME(w) : "-", state, shadow, x, y, width, height);
}

static cairo_t *context(GdkWindow *window, GdkRectangle *area)
{
    cairo_t *cr = gdk_cairo_create(window);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    if (area) {
        gdk_cairo_rectangle(cr, area);
        cairo_clip(cr);
    }
    return cr;
}

static void sizes(GdkWindow *window, gint *width, gint *height)
{
    if (*width < 0 || *height < 0)
        gdk_drawable_get_size(window, *width < 0 ? width : NULL, *height < 0 ? height : NULL);
}

/* W's place, in the coordinates of the window that it draws on */
static Box place(GtkWidget *w)
{
    GtkAllocation a;
    gtk_widget_get_allocation(w, &a);
    return gtk_widget_get_has_window(w) ? box(0, 0, a.width, a.height) : box(a.x, a.y, a.width, a.height);
}

static GtkWidget *above(GtkWidget *w, GType type)
{
    for (GtkWidget *p = w ? gtk_widget_get_parent(w) : NULL; p; p = gtk_widget_get_parent(p))
        if (G_TYPE_CHECK_INSTANCE_TYPE(p, type))
            return p;
    return NULL;
}

static bool rtl(GtkWidget *w)
{
    return w && gtk_widget_get_direction(w) == GTK_TEXT_DIR_RTL;
}

static int state_of(GtkWidget *w, GtkStateType state, GtkShadowType shadow)
{
    int s = state == GTK_STATE_INSENSITIVE ? DISABLED : state == GTK_STATE_PRELIGHT ? HOT : state == GTK_STATE_ACTIVE ? DOWN : 0;
    if (shadow == GTK_SHADOW_IN)
        s |= ON;
    else if (shadow == GTK_SHADOW_ETCHED_IN)
        s |= MIXED;
    if (w && gtk_widget_has_focus(w))
        s |= FOCUS;
    return s;
}

static guint32 rgb(const GdkColor *c)
{
    return (guint32)(c->red >> 8) << 16 | (guint32)(c->green >> 8) << 8 | c->blue >> 8;
}

static GdkColor gdk_color(guint32 c)
{
    return (GdkColor){ 0, (guint16)((c >> 16 & 255) * 257), (guint16)((c >> 8 & 255) * 257), (guint16)((c & 255) * 257) };
}

/* ---- Buttons ---- */

/* A button's state: a toggle that is on, and one that is held down */
static int button_state(GtkWidget *w, GtkStateType state, GtkShadowType shadow)
{
    int s = state_of(w, state, GTK_SHADOW_NONE) & ~DOWN;
    if (!w || !GTK_IS_BUTTON(w))
        return s | (shadow == GTK_SHADOW_IN || state == GTK_STATE_ACTIVE ? DOWN : 0);
    if (GTK_IS_TOGGLE_BUTTON(w) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)))
        s |= ON;
    if (shadow == GTK_SHADOW_IN && (!(s & ON) || (GTK_BUTTON(w)->button_down && GTK_BUTTON(w)->in_button)))
        s |= DOWN;
    if (gtk_widget_has_default(w)) {
        /* Another button with the focus takes the mark over. */
        GtkWidget *top = gtk_widget_get_toplevel(w), *focus = GTK_IS_WINDOW(top) ? gtk_window_get_focus(GTK_WINDOW(top)) : NULL;
        if (!focus || focus == w || !GTK_IS_BUTTON(focus) || GTK_IS_TOGGLE_BUTTON(focus))
            s |= DEFAULT;
    }
    return s;
}

static void redraw_combo(GtkWidget *button)
{
    GtkWidget *combo = above(button, GTK_TYPE_COMBO_BOX);
    if (combo)
        gtk_widget_queue_draw(combo);
}

/* GTK's list would paint the field over with its own color. */
static void clear_text(GtkWidget *w, gpointer data)
{
    gboolean set = FALSE;
    if (GTK_IS_CELL_VIEW(w)) {
        g_object_get(w, "background-set", &set, NULL);
        if (set)
            g_object_set(w, "background-set", FALSE, NULL);
    } else if (GTK_IS_CONTAINER(w)) {
        gtk_container_forall(GTK_CONTAINER(w), clear_text, data);
    }
}

static void find_button(GtkWidget *w, gpointer found)
{
    if (GTK_IS_TOGGLE_BUTTON(w))
        *(GtkWidget **)found = w;
    else if (GTK_IS_CONTAINER(w) && !*(GtkWidget **)found)
        gtk_container_forall(GTK_CONTAINER(w), find_button, found);
}

/* A combo box as one control, whichever of its parts is drawn */
static void combo_box(cairo_t *cr, GtkWidget *combo)
{
    GtkWidget *button = NULL;
    gboolean shown = FALSE;
    const Box b = place(combo);
    gtk_container_forall(GTK_CONTAINER(combo), find_button, &button);
    g_object_get(combo, "popup-shown", &shown, NULL);
    const bool editable = GTK_IS_ENTRY(gtk_bin_get_child(GTK_BIN(combo)));
    clear_text(combo, NULL);
    int state = gtk_widget_is_sensitive(combo) ? 0 : DISABLED, arrow_state = 0;
    Box arrow = box(b.x + b.w - look.scroll - 1, b.y + 1, look.scroll, b.h - 2);
    if (button) {
        /* GTK draws only the button when the pointer or the focus comes to it. */
        if (!g_object_get_data(G_OBJECT(button), "win4wine-combo")) {
            g_object_set_data(G_OBJECT(button), "win4wine-combo", button);
            g_signal_connect(button, "state-changed", G_CALLBACK(redraw_combo), NULL);
            g_signal_connect(button, "notify::has-focus", G_CALLBACK(redraw_combo), NULL);
        }
        arrow = place(button);
        arrow_state = button_state(button, gtk_widget_get_state(button), GTK_BUTTON(button)->depressed ? GTK_SHADOW_IN : GTK_SHADOW_OUT);
        state |= arrow_state & (HOT | FOCUS);
        arrow_state = (arrow_state & ON && !shown ? 0 : arrow_state & (DOWN | HOT)) | state;
    }
    if (shown)
        state |= ON;
    draw_combo(cr, b, arrow, editable, state, arrow_state);
}

/* ---- Boxes ---- */

static void scroll_bar_part(cairo_t *cr, GtkWidget *w, const char *part, int state, Box r)
{
    GtkAdjustment *a = gtk_range_get_adjustment(GTK_RANGE(w));
    const bool vertical = gtk_orientable_get_orientation(GTK_ORIENTABLE(w)) == GTK_ORIENTATION_VERTICAL;
    const Box all = place(w);
    /* (GTK shows an arrow at its end as disabled, Windows only the whole bar.) */
    const bool off = !gtk_widget_is_sensitive(w) || gtk_adjustment_get_upper(a) - gtk_adjustment_get_lower(a) <= gtk_adjustment_get_page_size(a);
    state &= HOT | DOWN;
    if (off) {
        state = DISABLED;
    } else if (look.modern) {
        gint x, y;
        gtk_widget_get_pointer(w, &x, &y);
        state |= x >= 0 && y >= 0 && x < all.w && y < all.h ? AROUND : 0;
    }
    if (part[0] == 't') { /* trough, trough-upper, trough-lower */
        const bool upper = is(part, "trough-upper");
        draw_scroll_track(cr, r, vertical, !upper, off ? DISABLED : 0);
    } else if (part[0] == 's') { /* slider */
        if (off)
            draw_scroll_track(cr, r, vertical, true, DISABLED);
        else
            draw_scroll_thumb(cr, r, vertical, state);
    } else {
        const bool before = vertical ? r.y < all.y + all.h / 2 : r.x < all.x + all.w / 2;
        draw_scroll_arrow(cr, r, vertical ? (before ? UP : DOWNWARDS) : before ? LEFT : RIGHT, state);
    }
}

static void slider_track(cairo_t *cr, GtkWidget *w, Box r)
{
    const bool vertical = gtk_orientable_get_orientation(GTK_ORIENTABLE(w)) == GTK_ORIENTATION_VERTICAL;
    const int in = look.theme ? px(3) : 0;
    draw_slider_track(cr, vertical ? box(r.x + r.w / 2 - 2, r.y + in, 4, r.h - 2 * in) : box(r.x + in, r.y + r.h / 2 - 2, r.w - 2 * in, 4), vertical);
}

static void draw_box(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                     const gchar *detail, gint x, gint y, gint width, gint height)
{
    note("box", detail, w, state, shadow, x, y, width, height);
    sizes(window, &width, &height);
    cairo_t *cr = context(window, area);
    const Box r = box(x, y, width, height);
    bool done = true;
    GtkWidget *combo;
    if (is(detail, "button")) {
        const int s = button_state(w, state, shadow);
        if ((combo = above(w, GTK_TYPE_COMBO_BOX)))
            combo_box(cr, combo);
        else if (above(w, GTK_TYPE_TREE_VIEW) && !GTK_IS_TOGGLE_BUTTON(w))
            draw_header(cr, r, s, false);
        else if (w && GTK_IS_BUTTON(w) && gtk_button_get_relief(GTK_BUTTON(w)) == GTK_RELIEF_NONE)
            draw_tool_button(cr, r, s);
        else
            draw_button(cr, r, s);
    } else if (is(detail, "buttondefault") || is(detail, "optionmenutab")) {
        ; /* part of the control */
    } else if (is(detail, "optionmenu")) {
        const int in = combo_border(false), s = state_of(w, state, GTK_SHADOW_NONE);
        draw_combo(cr, r, box(rtl(w) ? r.x + in : r.x + r.w - in - look.scroll, r.y + in, look.scroll, r.h - 2 * in), false, s, s);
    } else if (is(detail, "spinbutton") || is(detail, "spinbutton_up") || is(detail, "spinbutton_down")) {
        /* The panel is a window over the end of the field. */
        const Box all = place(w);
        gint pw, ph;
        gdk_drawable_get_size(window, &pw, &ph);
        const int in = spin_border(), half = (ph - 2 * in) / 2, s = state_of(w, gtk_widget_get_state(w), GTK_SHADOW_NONE);
        const Box column = box(rtl(w) ? in : 0, in, pw - in, half);
        if (is(detail, "spinbutton"))
            draw_spin(cr, box(rtl(w) ? 0 : pw - all.w, 0, all.w, ph), s & ~FOCUS);
        else if (is(detail, "spinbutton_up"))
            draw_spin_button(cr, column, true, state_of(NULL, state, GTK_SHADOW_NONE));
        else
            draw_spin_button(cr, box(column.x, ph - in - half, column.w, half), false, state_of(NULL, state, GTK_SHADOW_NONE));
    } else if (w && GTK_IS_SCROLLBAR(w) && detail) {
        scroll_bar_part(cr, w, detail, state_of(NULL, state, GTK_SHADOW_NONE), r);
    } else if (w && GTK_IS_SCALE(w) && detail && g_str_has_prefix(detail, "trough")) {
        if (is(detail, "trough")) /* (the filled part looks the same) */
            slider_track(cr, w, r);
    } else if (w && GTK_IS_PROGRESS_BAR(w) && (is(detail, "trough") || is(detail, "bar"))) {
        /* Drawn into a pixmap of its own size */
        const Box all = GDK_IS_PIXMAP(window) ? box(0, 0, place(w).w, place(w).h) : place(w);
        const GtkProgressBarOrientation o = gtk_progress_bar_get_orientation(GTK_PROGRESS_BAR(w));
        const bool vertical = o == GTK_PROGRESS_BOTTOM_TO_TOP || o == GTK_PROGRESS_TOP_TO_BOTTOM;
        const bool reverse = o == GTK_PROGRESS_TOP_TO_BOTTOM || o == GTK_PROGRESS_RIGHT_TO_LEFT;
        cairo_reset_clip(cr);
        if (is(detail, "trough"))
            draw_progress_track(cr, all, vertical);
        else
            draw_progress(cr, all, vertical, reverse, GTK_PROGRESS(w)->activity_mode ? -1 : gtk_progress_bar_get_fraction(GTK_PROGRESS_BAR(w)),
                          g_get_monotonic_time() / 1000);
    } else if (is(detail, "bar") || is(detail, "entry-progress")) {
        draw_progress(cr, r, false, false, 1, 0);
    } else if (is(detail, "menubar")) {
        const GtkWidget *top = gtk_widget_get_toplevel(w);
        draw_menu_bar(cr, r, GTK_IS_WINDOW(top) && !gtk_window_is_active(GTK_WINDOW(top)) ? INACTIVE : 0);
    } else if (is(detail, "menu")) {
        draw_menu(cr, r);
    } else if (is(detail, "menuitem")) {
        GtkWidget *parent = w ? gtk_widget_get_parent(w) : NULL;
        const int s = w && !gtk_widget_is_sensitive(w) ? DISABLED : 0;
        if (parent && GTK_IS_MENU_BAR(parent)) {
            GtkWidget *menu = GTK_IS_MENU_ITEM(w) ? gtk_menu_item_get_submenu(GTK_MENU_ITEM(w)) : NULL;
            draw_menu_bar_item(cr, place(w), s | (menu && gtk_widget_get_visible(menu) ? DOWN : HOT));
        } else {
            draw_menu_item(cr, w && GTK_IS_MENU_ITEM(w) ? place(w) : r, s | HOT);
        }
    } else if (is(detail, "toolbar") || is(detail, "handlebox_bin") || is(detail, "dockitem") || is(detail, "dockitem_bin")) {
        const bool vertical = w && GTK_IS_TOOLBAR(w) && gtk_orientable_get_orientation(GTK_ORIENTABLE(w)) == GTK_ORIENTATION_VERTICAL;
        draw_tool_bar(cr, r, vertical);
    } else if (is(detail, "notebook")) {
        draw_tab_pane(cr, r);
    } else if (is(detail, "hseparator") || is(detail, "vseparator")) {
        draw_tool_separator(cr, r, is(detail, "hseparator"));
    } else {
        done = false;
    }
    cairo_destroy(cr);
    if (!done)
        parent_class->draw_box(style, window, state, shadow, area, w, detail, x, y, width, height);
}

static void draw_box_gap(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                         const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType side, gint gap, gint gap_width)
{
    note("box_gap", detail, w, state, shadow, x, y, width, height);
    if (!is(detail, "notebook")) {
        parent_class->draw_box_gap(style, window, state, shadow, area, w, detail, x, y, width, height, side, gap, gap_width);
        return;
    }
    /* The selected tab covers the pane's edge. */
    cairo_t *cr = context(window, area);
    const Box r = box(x, y, width, height);
    draw_tab_pane(cr, side == GTK_POS_TOP ? inset(r, 0, -1, 0, 0) : side == GTK_POS_BOTTOM ? inset(r, 0, 0, 0, -1)
                  : side == GTK_POS_LEFT ? inset(r, -1, 0, 0, 0) : inset(r, 0, 0, -1, 0));
    cairo_destroy(cr);
}

/* Whether the tab at R is the first and the last one of those shown */
static void tab_ends(GtkWidget *w, Box r, bool vertical, bool *first, bool *last)
{
    int from = G_MAXINT, to = G_MININT;
    const int start = vertical ? r.y : r.x, length = vertical ? r.h : r.w;
    *first = *last = true;
    for (int i = 0; i < gtk_notebook_get_n_pages(GTK_NOTEBOOK(w)); i++) {
        GtkWidget *label = gtk_notebook_get_tab_label(GTK_NOTEBOOK(w), gtk_notebook_get_nth_page(GTK_NOTEBOOK(w), i));
        if (!label || !gtk_widget_get_mapped(label))
            continue;
        GtkAllocation a;
        gtk_widget_get_allocation(label, &a);
        from = MIN(from, vertical ? a.y : a.x);
        to = MAX(to, vertical ? a.y + a.height : a.x + a.width);
    }
    if (from <= to) {
        *first = start <= from;
        *last = to <= start + length;
    }
}

static void draw_extension(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area,
                           GtkWidget *w, const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType gap)
{
    note("extension", detail, w, state, shadow, x, y, width, height);
    if (!is(detail, "tab") || !w || !GTK_IS_NOTEBOOK(w)) {
        parent_class->draw_extension(style, window, state, shadow, area, w, detail, x, y, width, height, gap);
        return;
    }
    const int side = gap == GTK_POS_BOTTOM ? TOP_SIDE : gap == GTK_POS_TOP ? BOTTOM_SIDE : gap == GTK_POS_RIGHT ? LEFT_SIDE : RIGHT_SIDE;
    /* GTK draws the current tab as NORMAL and the others as ACTIVE, these smaller by the style's thickness. */
    const bool selected = state == GTK_STATE_NORMAL;
    Box r = box(x, y, width, height);
    if (!selected)
        r = side == TOP_SIDE ? inset(r, 0, -style->ythickness, 0, 0) : side == BOTTOM_SIDE ? inset(r, 0, 0, 0, -style->ythickness)
            : side == LEFT_SIDE ? inset(r, -style->xthickness, 0, 0, 0) : inset(r, 0, 0, -style->xthickness, 0);
    bool first, last;
    tab_ends(w, r, side >= LEFT_SIDE, &first, &last);
    if (rtl(w) && side < LEFT_SIDE) {
        const bool other = first;
        first = last;
        last = other;
    }
    if (area) /* it is drawn over its neighbours */
        area = NULL;
    cairo_t *cr = context(window, area);
    draw_tab(cr, r, side, first, last, selected ? ON : 0);
    cairo_destroy(cr);
}

/* ---- Shadows ---- */

static int visible_scrolls(GtkWidget *w)
{
    if (!w || !GTK_IS_SCROLLED_WINDOW(w))
        return 0;
    return (GTK_SCROLLED_WINDOW(w)->hscrollbar_visible ? SCROLLS_H : 0) | (GTK_SCROLLED_WINDOW(w)->vscrollbar_visible ? SCROLLS_V : 0);
}

static bool shadow_box(cairo_t *cr, GtkStyle *style, GtkStateType state, GtkShadowType shadow, GtkWidget *w, const char *detail, Box r)
{
    GtkWidget *combo;
    if (is(detail, "combobox")) {
        combo_box(cr, w);
    } else if ((combo = above(w, GTK_TYPE_COMBO_BOX)) && !GTK_IS_MENU(w) && (is(detail, "entry") || is(detail, "frame"))) {
        ; /* drawn with the combo box */
    } else if (is(detail, "entry")) {
        const int s = state_of(w, w ? gtk_widget_get_state(w) : state, GTK_SHADOW_NONE); /* (GTK says NORMAL) */
        if (w && GTK_IS_SPIN_BUTTON(w))
            draw_spin(cr, r, s);
        else
            draw_field_border(cr, r, s, 0);
    } else if (is(detail, "scrolled_window") || is(detail, "viewport") || is(detail, "text")) {
        GtkWidget *child = w && GTK_IS_BIN(w) ? gtk_bin_get_child(GTK_BIN(w)) : NULL;
        if (shadow == GTK_SHADOW_NONE)
            return true;
        if (child && GTK_IS_TEXT_VIEW(child))
            draw_field_border(cr, r, state_of(child, gtk_widget_get_state(child), GTK_SHADOW_NONE), visible_scrolls(w));
        else if (shadow == GTK_SHADOW_IN)
            draw_view_border(cr, r, child && GTK_IS_TREE_VIEW(child), rgb(child ? &gtk_widget_get_style(child)->base[GTK_STATE_NORMAL] : &style->base[0]));
        else
            draw_group(cr, r, 0);
    } else if (is(detail, "statusbar") || (w && gtk_widget_get_parent(w) && GTK_IS_STATUSBAR(gtk_widget_get_parent(w)))) {
        if (look.theme)
            theme_draw(look.theme, cr, r, "status", 1, 1);
        else
            frame(cr, r, look.shadow, look.hilight);
    } else if (is(detail, "frame") || is(detail, "calendar")) {
        if (shadow == GTK_SHADOW_IN)
            draw_view_border(cr, r, false, rgb(&style->bg[GTK_STATE_NORMAL]));
        else if (shadow == GTK_SHADOW_OUT && !look.theme)
            frame(cr, r, look.hilight, look.shadow);
        else if (shadow != GTK_SHADOW_NONE)
            draw_group(cr, r, state == GTK_STATE_INSENSITIVE ? DISABLED : 0);
    } else if (is(detail, "handle")) {
        return true;
    } else {
        return false;
    }
    return true;
}

static void draw_shadow(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                        const gchar *detail, gint x, gint y, gint width, gint height)
{
    note("shadow", detail, w, state, shadow, x, y, width, height);
    sizes(window, &width, &height);
    cairo_t *cr = context(window, area);
    const bool done = shadow_box(cr, style, state, shadow, w, detail, box(x, y, width, height));
    cairo_destroy(cr);
    if (!done)
        parent_class->draw_shadow(style, window, state, shadow, area, w, detail, x, y, width, height);
}

static void draw_shadow_gap(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                            const gchar *detail, gint x, gint y, gint width, gint height, GtkPositionType side, gint gap, gint gap_width)
{
    note("shadow_gap", detail, w, state, shadow, x, y, width, height);
    sizes(window, &width, &height);
    cairo_t *cr = context(window, area);
    if (side == GTK_POS_TOP) { /* a group box's title: the border is not behind it */
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_rectangle(cr, x, y, width, height);
        cairo_rectangle(cr, x + gap, y, gap_width, MIN(px(8), height));
        cairo_clip(cr);
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
    }
    const bool done = shadow_box(cr, style, state, shadow, w, detail, box(x, y, width, height));
    cairo_destroy(cr);
    if (!done)
        parent_class->draw_shadow_gap(style, window, state, shadow, area, w, detail, x, y, width, height, side, gap, gap_width);
}

/* The dotted lines between a tree's rows, as before Windows Vista. (Not a style property, but one of the view's.) */
static gboolean set_tree_lines(gpointer w)
{
    GtkTreeModel *model = gtk_tree_view_get_model(w);
    if (model && !(gtk_tree_model_get_flags(model) & GTK_TREE_MODEL_LIST_ONLY)) {
        if (gtk_tree_view_get_level_indentation(w) == 0)
            gtk_tree_view_set_level_indentation(w, px(4));
        gtk_tree_view_set_enable_tree_lines(w, !look.modern);
    }
    g_object_unref(w);
    return FALSE;
}

static void tree_lines(GtkWidget *w)
{
    if (g_object_get_data(G_OBJECT(w), "win4wine-tree"))
        return;
    g_object_set_data(G_OBJECT(w), "win4wine-tree", w);
    g_idle_add(set_tree_lines, g_object_ref(w));
}

static void draw_flat_box(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                          const gchar *detail, gint x, gint y, gint width, gint height)
{
    note("flat_box", detail, w, state, shadow, x, y, width, height);
    if (is(detail, "checkbutton") || is(detail, "expander"))
        return; /* no light behind them */
    if (is(detail, "tooltip")) {
        sizes(window, &width, &height);
        cairo_t *cr = context(window, area);
        draw_tooltip(cr, box(x, y, width, height));
        cairo_destroy(cr);
        return;
    }
    if (detail && g_str_has_prefix(detail, "cell_") && w && GTK_IS_TREE_VIEW(w)) {
        /* The rows and the sorted column have no color of their own. */
        cairo_t *cr = context(window, area);
        sizes(window, &width, &height);
        fill(cr, x, y, width, height, rgb(&style->base[state]));
        cairo_destroy(cr);
        tree_lines(w);
        return;
    }
    parent_class->draw_flat_box(style, window, state, shadow, area, w, detail, x, y, width, height);
}

/* ---- Marks ---- */

static void mark(GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w, Box r, bool radio)
{
    int s = state_of(NULL, state, shadow);
    if (w && GTK_IS_CHECK_MENU_ITEM(w)) {
        /* In the column that every item leaves free (GtkCheckMenuItem::indicator-size is 0) */
        const Box all = place(w);
        cairo_t *cr = context(window, NULL);
        s = (s & (ON | MIXED)) | (gtk_widget_is_sensitive(w) ? 0 : DISABLED) | (state == GTK_STATE_PRELIGHT ? HOT : 0);
        draw_menu_mark(cr, rtl(w) ? box(all.x + all.w - menu_gutter(), all.y, menu_gutter(), all.h) : box(all.x, all.y, menu_gutter(), all.h), radio, s);
        cairo_destroy(cr);
        return;
    }
    if (w && GTK_IS_BUTTON(w)) {
        /* From the control's edge, as Windows has it */
        const int side = check_size(radio);
        const Box all = place(w);
        s = (s & (ON | MIXED | HOT | DISABLED)) | (GTK_BUTTON(w)->button_down && GTK_BUTTON(w)->in_button ? DOWN : 0);
        const int border = (int)gtk_container_get_border_width(GTK_CONTAINER(w));
        r = box(rtl(w) ? all.x + all.w - border - side : all.x + border, all.y + (all.h - side) / 2, side, side);
        area = NULL;
    }
    cairo_t *cr = context(window, area);
    draw_check(cr, r, radio, s);
    cairo_destroy(cr);
}

static void draw_check_(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                        const gchar *detail, gint x, gint y, gint width, gint height)
{
    (void)style;
    note("check", detail, w, state, shadow, x, y, width, height);
    mark(window, state, shadow, area, w, box(x, y, width, height), w && GTK_IS_RADIO_BUTTON(w));
}

/* The arrow of an option menu, which is part of the control drawn above */
static void draw_tab_mark(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                          const gchar *detail, gint x, gint y, gint width, gint height)
{
    (void)style, (void)window, (void)area;
    note("tab", detail, w, state, shadow, x, y, width, height);
}

static void draw_option_(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                         const gchar *detail, gint x, gint y, gint width, gint height)
{
    (void)style;
    note("option", detail, w, state, shadow, x, y, width, height);
    mark(window, state, shadow, area, w, box(x, y, width, height), true);
}

static void draw_slider_(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                         const gchar *detail, gint x, gint y, gint width, gint height, GtkOrientation orientation)
{
    (void)style;
    note("slider", detail, w, state, shadow, x, y, width, height);
    cairo_t *cr = context(window, area);
    const Box r = box(x, y, width, height);
    if (w && GTK_IS_SCROLLBAR(w)) {
        scroll_bar_part(cr, w, "slider", state_of(NULL, state, GTK_SHADOW_NONE), r);
    } else {
        int length, depth;
        const bool vertical = orientation == GTK_ORIENTATION_VERTICAL;
        /* It points to the marks, as tick() found them. */
        const int marks = w ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "win4wine-marks")) : 0;
        slider_size(vertical, marks == 1 || marks == 2, &length, &depth);
        draw_slider_thumb(cr, vertical ? centered(r, depth, r.h) : centered(r, r.w, depth), vertical, marks == 1 ? 1 : marks == 2 ? -1 : 0,
                          state_of(w, state, GTK_SHADOW_NONE) | (shadow == GTK_SHADOW_IN ? DOWN : 0));
    }
    cairo_destroy(cr);
}

static void draw_arrow_(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                        const gchar *detail, GtkArrowType arrow, gboolean filled, gint x, gint y, gint width, gint height)
{
    (void)style, (void)filled;
    note("arrow", detail, w, state, shadow, x, y, width, height);
    if (arrow == GTK_ARROW_NONE || is(detail, "spinbutton") || (w && GTK_IS_SCROLLBAR(w)) || (above(w, GTK_TYPE_COMBO_BOX) && !above(w, GTK_TYPE_MENU_SHELL)))
        return; /* part of the control */
    const int direction = arrow == GTK_ARROW_UP ? UP : arrow == GTK_ARROW_DOWN ? DOWNWARDS : arrow == GTK_ARROW_LEFT ? LEFT : RIGHT;
    const int s = state_of(NULL, state, GTK_SHADOW_NONE);
    cairo_t *cr = context(window, area);
    if (is(detail, "menuitem")) {
        const Box all = place(w);
        const int room = px(look.modern ? 16 : 10);
        cairo_reset_clip(cr);
        draw_menu_arrow(cr, box(arrow == GTK_ARROW_LEFT ? all.x : all.x + all.w - room, all.y, room, all.h), arrow == GTK_ARROW_LEFT, s);
    } else if (above(w, GTK_TYPE_TREE_VIEW) && (arrow == GTK_ARROW_UP || arrow == GTK_ARROW_DOWN)) {
        /* (GTK points down for a column sorted upwards.) */
        draw_sort_arrow(cr, box(x, y, width, height), arrow == GTK_ARROW_DOWN);
    } else {
        draw_arrow(cr, box(x, y, width, height), direction, s, s & HOT && above(w, GTK_TYPE_MENU_SHELL) ? menu_text_color(s) : look.button_text);
    }
    cairo_destroy(cr);
}

static void draw_expander_(GtkStyle *style, GdkWindow *window, GtkStateType state, GdkRectangle *area, GtkWidget *w, const gchar *detail,
                           gint x, gint y, GtkExpanderStyle expander)
{
    (void)style;
    note("expander", detail, w, state, 0, x, y, 0, 0);
    cairo_t *cr = context(window, area);
    draw_expander(cr, box(x - 8, y - 8, 17, 17), expander == GTK_EXPANDER_EXPANDED || expander == GTK_EXPANDER_SEMI_EXPANDED);
    cairo_destroy(cr);
}

static void draw_focus_(GtkStyle *style, GdkWindow *window, GtkStateType state, GdkRectangle *area, GtkWidget *w, const gchar *detail,
                        gint x, gint y, gint width, gint height)
{
    note("focus", detail, w, state, 0, x, y, width, height);
    sizes(window, &width, &height);
    if (is(detail, "entry") || is(detail, "textview") || above(w, GTK_TYPE_COMBO_BOX) || above(w, GTK_TYPE_TOOLBAR) ||
        (w && GTK_IS_BUTTON(w) && gtk_button_get_relief(GTK_BUTTON(w)) == GTK_RELIEF_NONE))
        return;
    guint32 behind = rgb(&style->bg[GTK_STATE_NORMAL]);
    Box r = box(x, y, width, height);
    if (is(detail, "button")) {
        const int in = look.theme ? 3 : 4;
        r = inset(place(w), in, in, in, in);
    } else if (detail && g_str_has_prefix(detail, "treeview")) {
        behind = rgb(&style->base[state]);
        cairo_t *cr = context(window, area);
        /* A row's cells are asked for one by one. */
        const bool from = !strstr(detail, "right") && !strstr(detail, "middle"), to = !strstr(detail, "left") && !strstr(detail, "middle");
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_clip(cr);
        draw_focus(cr, box(from ? r.x : r.x - 2, r.y, r.w + (from ? 0 : 2) + (to ? 0 : 2), r.h), behind);
        cairo_destroy(cr);
        return;
    }
    cairo_t *cr = context(window, area);
    draw_focus(cr, r, behind);
    cairo_destroy(cr);
}

/* ---- Lines ---- */

/* A mark of a slider, from A to B across it: four pixels, near the thumb */
static void tick(cairo_t *cr, GtkWidget *w, bool vertical, int at, int a, int b)
{
    if (!w || !GTK_IS_RANGE(w))
        return;
    const GdkRectangle *range = &GTK_RANGE(w)->range_rect;
    const Box all = place(w);
    const bool after = vertical ? a >= all.x + range->x + range->width / 2 : a >= all.y + range->y + range->height / 2;
    const int marks = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(w), "win4wine-marks"));
    const int size = px(4), from = after ? a + 1 : b - size, side = after ? 1 : 2;
    if (!(marks & side)) { /* the thumb was drawn before */
        g_object_set_data(G_OBJECT(w), "win4wine-marks", GINT_TO_POINTER(marks | side));
        gtk_widget_queue_draw(w);
    }
    if (vertical)
        fill(cr, from, at, size, 1, tick_color());
    else
        fill(cr, at, from, 1, size, tick_color());
}

static void draw_hline(GtkStyle *style, GdkWindow *window, GtkStateType state, GdkRectangle *area, GtkWidget *w, const gchar *detail,
                       gint x1, gint x2, gint y)
{
    (void)style, (void)state;
    cairo_t *cr = context(window, area);
    if (is(detail, "menuitem") && w && GTK_IS_MENU_ITEM(w)) {
        draw_menu_separator(cr, place(w));
    } else if (is(detail, "range-mark")) {
        tick(cr, w, true, y, x1, x2);
    } else {
        fill(cr, x1, y, x2 - x1 + 1, 1, look.shadow);
        if (!look.theme)
            fill(cr, x1, y + 1, x2 - x1 + 1, 1, look.hilight);
    }
    cairo_destroy(cr);
}

static void draw_vline(GtkStyle *style, GdkWindow *window, GtkStateType state, GdkRectangle *area, GtkWidget *w, const gchar *detail,
                       gint y1, gint y2, gint x)
{
    (void)style, (void)state;
    cairo_t *cr = context(window, area);
    if (is(detail, "scale-mark")) {
        tick(cr, w, false, x, y1, y2);
    } else if (is(detail, "toolbar")) {
        draw_tool_separator(cr, box(x - 3, y1, 8, y2 - y1 + 1), false);
    } else {
        fill(cr, x, y1, 1, y2 - y1 + 1, look.shadow);
        if (!look.theme)
            fill(cr, x + 1, y1, 1, y2 - y1 + 1, look.hilight);
    }
    cairo_destroy(cr);
}

static void draw_handle_(GtkStyle *style, GdkWindow *window, GtkStateType state, GtkShadowType shadow, GdkRectangle *area, GtkWidget *w,
                         const gchar *detail, gint x, gint y, gint width, gint height, GtkOrientation orientation)
{
    (void)style, (void)state, (void)shadow, (void)w;
    sizes(window, &width, &height);
    if (is(detail, "paned"))
        return;
    cairo_t *cr = context(window, area);
    draw_tool_bar(cr, box(x, y, width, height), orientation == GTK_ORIENTATION_HORIZONTAL);
    draw_grip(cr, box(x, y, width, height), orientation == GTK_ORIENTATION_HORIZONTAL);
    cairo_destroy(cr);
}

static void draw_resize_grip(GtkStyle *style, GdkWindow *window, GtkStateType state, GdkRectangle *area, GtkWidget *w, const gchar *detail,
                             GdkWindowEdge edge, gint x, gint y, gint width, gint height)
{
    (void)style, (void)state, (void)w, (void)detail;
    const int side = look.scroll;
    const bool left = edge == GDK_WINDOW_EDGE_SOUTH_WEST;
    sizes(window, &width, &height);
    cairo_t *cr = context(window, area);
    draw_size_grip(cr, box(left ? x : x + width - side, y + height - side, side, side), left);
    cairo_destroy(cr);
}

/* ---- Text ---- */

/* Menus have their shortcuts at the left of one column. */
static int shortcut_shift(GtkWidget *w, PangoLayout *layout)
{
    GtkWidget *item = above(w, GTK_TYPE_MENU_ITEM), *menu = item ? gtk_widget_get_parent(item) : NULL;
    int width, widest = 0;
    if (!GTK_IS_ACCEL_LABEL(w) || !menu || !GTK_IS_MENU(menu) || rtl(w) || layout == gtk_label_get_layout(GTK_LABEL(w)))
        return 0;
    GList *items = gtk_container_get_children(GTK_CONTAINER(menu));
    for (GList *i = items; i; i = i->next) {
        GtkWidget *label = gtk_bin_get_child(GTK_BIN(i->data));
        if (label && GTK_IS_ACCEL_LABEL(label) && gtk_widget_get_visible(i->data))
            widest = MAX(widest, GTK_ACCEL_LABEL(label)->accel_string_width);
    }
    g_list_free(items);
    pango_layout_get_pixel_size(layout, &width, NULL);
    /* (The text begins with spaces, which all of them have.) */
    return MAX(0, widest - GTK_ACCEL_LABEL(w)->accel_string_width);
}

static void text(GdkWindow *window, GdkGC *gc, int x, int y, PangoLayout *layout, guint32 color)
{
    const GdkColor c = gdk_color(color);
    gdk_draw_layout_with_colors(window, gc, x, y, layout, &c, NULL);
}

static void draw_layout(GtkStyle *style, GdkWindow *window, GtkStateType state, gboolean use_text, GdkRectangle *area, GtkWidget *w,
                        const gchar *detail, gint x, gint y, PangoLayout *layout)
{
    GdkGC *gc = use_text ? style->text_gc[state] : style->fg_gc[state];
    GtkWidget *item = above(w, GTK_TYPE_MENU_ITEM), *combo, *button = NULL;
    note("layout", detail, w, state, use_text, x, y, 0, 0);
    if (is(detail, "accellabel"))
        x -= shortcut_shift(w, layout);
    if (area)
        gdk_gc_set_clip_rectangle(gc, area);
    if (w && GTK_IS_PROGRESS_BAR(w) && !look.theme) {
        /* The common controls have no text: on a plate, to be read over the blocks */
        int width, height;
        pango_layout_get_pixel_size(layout, &width, &height);
        cairo_t *cr = context(window, area);
        fill(cr, x - px(3), y, width + 2 * px(3), height, look.face);
        cairo_destroy(cr);
        text(window, gc, x, y, layout, look.window_text);
    } else if (item && gtk_widget_get_parent(item)) {
        const bool bar = GTK_IS_MENU_BAR(gtk_widget_get_parent(item));
        const int s = state_of(NULL, state, GTK_SHADOW_NONE);
        if (s & DISABLED && !look.theme && !look.flat_menus)
            text(window, gc, x + 1, y + 1, layout, look.hilight);
        text(window, gc, x, y, layout, bar ? menu_bar_text_color(s) : menu_text_color(s));
    } else if (state == GTK_STATE_INSENSITIVE && !use_text && !look.theme && above(w, GTK_TYPE_BUTTON)) {
        text(window, gc, x + 1, y + 1, layout, look.hilight);
        text(window, gc, x, y, layout, look.shadow);
    } else if (w && GTK_IS_CELL_VIEW(w) && !look.modern && (combo = above(w, GTK_TYPE_COMBO_BOX)) &&
               (gtk_container_forall(GTK_CONTAINER(combo), find_button, &button), button) && gtk_widget_has_focus(button) &&
               !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(button))) {
        text(window, gc, x, y, layout, look.highlight_text);
    } else {
        gdk_draw_layout(window, gc, x, y, layout);
    }
    if (area)
        gdk_gc_set_clip_rectangle(gc, NULL);
}

/* A disabled picture: etched in the classic look, gray with a theme */
static GdkPixbuf *render_icon(GtkStyle *style, const GtkIconSource *source, GtkTextDirection direction, GtkStateType state,
                              GtkIconSize size, GtkWidget *w, const gchar *detail)
{
    if (state != GTK_STATE_INSENSITIVE || !gtk_icon_source_get_state_wildcarded(source))
        return parent_class->render_icon(style, source, direction, state == GTK_STATE_PRELIGHT ? GTK_STATE_NORMAL : state, size, w, detail);
    GdkPixbuf *plain = parent_class->render_icon(style, source, direction, GTK_STATE_NORMAL, size, w, detail);
    if (!plain)
        return NULL;
    const int width = gdk_pixbuf_get_width(plain), height = gdk_pixbuf_get_height(plain), n = gdk_pixbuf_get_n_channels(plain);
    GdkPixbuf *out = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
    const guchar *from = gdk_pixbuf_get_pixels(plain);
    guchar *to = gdk_pixbuf_get_pixels(out);
    const int row = gdk_pixbuf_get_rowstride(plain), out_row = gdk_pixbuf_get_rowstride(out);
    gdk_pixbuf_fill(out, 0);
    for (int pass = 0; pass < (look.theme ? 1 : 2); pass++)
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++) {
                const guchar *p = from + y * row + x * n;
                const int alpha = n == 4 ? p[3] : 255, gray = (p[0] * 77 + p[1] * 151 + p[2] * 28) >> 8;
                if (look.theme) {
                    guchar *q = to + y * out_row + x * 4;
                    q[0] = q[1] = q[2] = (guchar)gray;
                    q[3] = (guchar)(alpha / 2);
                } else if (alpha > 127 && gray < 192 && x + 1 - pass < width && y + 1 - pass < height) {
                    guchar *q = to + (y + 1 - pass) * out_row + (x + 1 - pass) * 4;
                    const guint32 c = pass ? look.shadow : look.hilight;
                    q[0] = c >> 16 & 255;
                    q[1] = c >> 8 & 255;
                    q[2] = c & 255;
                    q[3] = 255;
                }
            }
    g_object_unref(plain);
    return out;
}

/* ---- The settings ---- */

static void put_font(GString *s, const char *name, const Font *f)
{
    g_string_append_printf(s, "%s = \"%s%s%s %dpx\"\n", name, f->family, f->bold ? " Bold" : "", f->italic ? " Italic" : "", f->pixels);
}

static void put_color(GString *s, const char *name, const char *states, guint32 color)
{
    static const struct { char key; const char *state; } all[] = {
        { 'n', "NORMAL" }, { 'p', "PRELIGHT" }, { 'a', "ACTIVE" }, { 's', "SELECTED" }, { 'i', "INSENSITIVE" } };
    for (gsize i = 0; i < G_N_ELEMENTS(all); i++)
        if (strchr(states, all[i].key))
            g_string_append_printf(s, "%s[%s] = \"#%06x\"\n", name, all[i].state, color);
}

static void put_thickness(GString *s, int x, int y)
{
    g_string_append_printf(s, "xthickness = %d\nythickness = %d\n", x, y);
}

/* The gtkrc that goes with the look */
static char *settings(void)
{
    GString *s = g_string_new(NULL);
    int length, depth;
    const int menu_line = text_line(&look.menu_font), item = menu_item_height(menu_line);
    slider_size(false, false, &length, &depth);
    g_string_append(s, "style \"win4wine\"\n{\n");
    put_font(s, "font_name", &look.message);
    put_color(s, "bg", "npi", look.face);
    put_color(s, "bg", "a", look.face);
    put_color(s, "bg", "s", look.highlight);
    put_color(s, "fg", "npa", look.window_text);
    put_color(s, "fg", "s", look.highlight_text);
    put_color(s, "fg", "i", look.gray_text);
    put_color(s, "base", "np", look.window);
    put_color(s, "base", "s", look.highlight);
    put_color(s, "base", "ai", look.face);
    put_color(s, "text", "np", look.window_text);
    put_color(s, "text", "s", look.highlight_text);
    put_color(s, "text", "a", look.button_text);
    put_color(s, "text", "i", look.gray_text);
    put_thickness(s, 2, 2);
    g_string_append_printf(s,
        "GtkWidget::focus-line-width = 1\nGtkWidget::focus-padding = 0\nGtkWidget::interior-focus = 1\n"
        "GtkWidget::link-color = \"#%06x\"\nGtkWidget::visited-link-color = \"#800080\"\nGtkWidget::cursor-aspect-ratio = 0.04\n"
        "GtkWidget::wide-separators = 0\nGtkWidget::new-tooltip-style = 1\n"
        "GtkButton::default-border = { 0, 0, 0, 0 }\nGtkButton::default-outside-border = { 0, 0, 0, 0 }\n"
        "GtkButton::inner-border = { %d, %d, %d, %d }\nGtkButton::child-displacement-x = %d\nGtkButton::child-displacement-y = %d\n"
        "GtkButton::displace-focus = 0\nGtkButton::image-spacing = %d\n"
        "GtkButtonBox::child-min-width = %d\nGtkButtonBox::child-min-height = %d\nGtkButtonBox::child-internal-pad-x = 0\n"
        "GtkButtonBox::child-internal-pad-y = 0\nGtkDialog::button-spacing = %d\nGtkDialog::action-area-border = %d\n"
        "GtkCheckButton::indicator-size = %d\nGtkCheckButton::indicator-spacing = 1\n",
        look.hot_track, px(4), px(4), px(2), px(2), !look.theme, !look.theme, px(4), px(75), px(23), px(6), px(6), check_size(false));
    g_string_append_printf(s,
        "GtkRange::slider-width = %d\nGtkRange::stepper-size = %d\nGtkRange::stepper-spacing = 0\nGtkRange::trough-border = 0\n"
        "GtkRange::trough-side-details = 1\nGtkRange::trough-under-steppers = 0\nGtkRange::arrow-scaling = 1.0\nGtkRange::activate-slider = 1\n"
        "GtkScrollbar::has-backward-stepper = 1\nGtkScrollbar::has-forward-stepper = 1\nGtkScrollbar::has-secondary-backward-stepper = 0\n"
        "GtkScrollbar::has-secondary-forward-stepper = 0\nGtkScrollbar::min-slider-length = %d\n"
        "GtkScrolledWindow::scrollbar-spacing = 0\nGtkScrolledWindow::scrollbars-within-bevel = 1\n",
        look.scroll, look.scroll, px(8));
    g_string_append_printf(s,
        "GtkEntry::inner-border = { 4, 2, %d, %d }\nGtkEntry::honors-transparent-bg-hint = 0\n"
        "GtkComboBox::appears-as-list = 1\nGtkComboBox::arrow-size = %d\nGtkComboBox::shadow-type = GTK_SHADOW_IN\n"
        "GtkOptionMenu::indicator-size = { %d, %d }\nGtkOptionMenu::indicator-spacing = { 2, 2, 1, 1 }\n"
        "GtkMenuBar::internal-padding = 0\nGtkMenuBar::shadow-type = GTK_SHADOW_NONE\n"
        "GtkMenu::horizontal-padding = %d\nGtkMenu::vertical-padding = %d\nGtkMenu::horizontal-offset = -2\nGtkMenu::vertical-offset = -1\n"
        "GtkMenu::double-arrows = 1\nGtkMenuItem::horizontal-padding = 0\nGtkMenuItem::toggle-spacing = 0\n"
        "GtkMenuItem::arrow-spacing = %d\nGtkMenuItem::selected-shadow-type = GTK_SHADOW_NONE\nGtkCheckMenuItem::indicator-size = 0\n",
        px(1), px(3), look.scroll, look.scroll, px(13), 1, 1, px(6));
    g_string_append_printf(s,
        "GtkToolbar::internal-padding = 0\nGtkToolbar::shadow-type = GTK_SHADOW_OUT\nGtkToolbar::space-size = %d\n"
        "GtkToolbar::space-style = GTK_TOOLBAR_SPACE_LINE\nGtkToolbar::button-relief = GTK_RELIEF_NONE\nGtkToolButton::icon-spacing = %d\n"
        "GtkHandleBox::handle-size = %d\nGtkPaned::handle-size = %d\nGtkStatusbar::shadow-type = GTK_SHADOW_IN\n"
        "GtkTreeView::expander-size = %d\nGtkTreeView::vertical-separator = 0\nGtkTreeView::horizontal-separator = 4\n"
        "GtkTreeView::allow-rules = 0\nGtkTreeView::indent-expanders = 1\nGtkTreeView::tree-line-width = 1\n"
        "GtkTreeView::tree-line-pattern = \"\\1\\1\"\nGtkExpander::expander-size = %d\n"
        "GtkNotebook::tab-overlap = 0\nGtkNotebook::tab-curvature = %d\nGtkNotebook::arrow-spacing = 0\n"
        "GtkProgressBar::xspacing = 0\nGtkProgressBar::yspacing = 0\nGtkProgressBar::min-horizontal-bar-height = %d\n"
        "GtkProgressBar::min-vertical-bar-width = %d\nGtkProgressBar::min-horizontal-bar-width = %d\n"
        "engine \"win4wine\" { }\n}\nclass \"GtkWidget\" style \"win4wine\"\n",
        px(8), px(2), px(8), px(4), px(11), px(11), px(2), px(16), px(16), px(150));

    /* A style that differs in a few things, for the widgets that PATTERN matches */
#define PART(name) g_string_append(s, "style \"win4wine-" name "\" = \"win4wine\"\n{\n")
#define FOR(kind, pattern, name) g_string_append(s, kind " \"" pattern "\" style \"win4wine-" name "\"\n")
#define END g_string_append(s, "}\n")
    PART("scale");
    g_string_append_printf(s, "GtkRange::trough-side-details = 0\nGtkRange::slider-width = %d\nGtkScale::slider-length = %d\n", depth, length);
    END;
    FOR("class", "GtkScale", "scale");
    /* GtkSpinButton's column: the arrow, which is as wide as the font is high, and the thickness at both sides */
    const int arrow = MAX(look.message.pixels, 6) / 2 * 2, beside = MAX(2, (spin_width() + spin_border() - arrow + 1) / 2);
    PART("spin");
    put_thickness(s, beside, 2);
    g_string_append_printf(s, "GtkEntry::inner-border = { %d, 0, %d, %d }\n", MAX(0, 6 - beside), px(1), px(3));
    END;
    FOR("class", "GtkSpinButton", "spin");
    PART("radio"); /* a pixel nearer to the label than a check box */
    g_string_append_printf(s, "GtkCheckButton::indicator-size = %d\n", check_size(true) - !look.modern);
    END;
    FOR("class", "GtkRadioButton", "radio");
    if (look.theme) {
        PART("group");
        put_color(s, "fg", "npas", theme_color(look.theme, "button", 4, 1, "textcolor", look.window_text));
        put_color(s, "fg", "i", theme_color(look.theme, "button", 4, 2, "textcolor", look.gray_text));
        END;
        FOR("widget_class", "*<GtkFrame>.<GtkLabel>", "group");
    }
    /* A combo box: its border, then the arrow's button and the frame around the text. */
    const int border = look.theme ? 1 : 2, room = look.theme ? 3 : 0;
    PART("combo");
    put_thickness(s, border, border);
    g_string_append(s, "GtkWidget::focus-line-width = 0\n");
    END;
    FOR("class", "GtkComboBox", "combo");
    PART("combo-frame");
    put_thickness(s, room, look.theme ? 1 : 0);
    END;
    FOR("widget_class", "*<GtkComboBox>.<GtkFrame>", "combo-frame");
    PART("combo-button");
    put_thickness(s, 0, 0);
    g_string_append(s, "GtkWidget::focus-line-width = 0\nGtkButton::inner-border = { 0, 0, 0, 0 }\n");
    END;
    FOR("widget_class", "*<GtkComboBox>.<GtkToggleButton>", "combo-button");
    PART("combo-entry");
    put_thickness(s, 0, 0);
    g_string_append_printf(s, "GtkEntry::inner-border = { 4, 2, %d, %d }\n", px(2) + 1 - border, px(2) + 3 - border);
    END;
    FOR("widget_class", "*<GtkComboBox>.<GtkEntry>", "combo-entry");
    PART("combo-list"); /* a thin black frame */
    put_thickness(s, 1, 1);
    END;
    FOR("widget", "gtk-combobox-popup-window*", "combo-list");

    PART("header");
    g_string_append_printf(s, "GtkWidget::focus-line-width = 0\nGtkButton::inner-border = { %d, %d, 0, 0 }\n"
                           "GtkButton::child-displacement-x = %d\nGtkButton::child-displacement-y = %d\n",
                           px(6), px(2), !look.theme, !look.theme);
    put_thickness(s, 2, look.modern ? px(4) : look.theme ? px(3) : px(2));
    END;
    FOR("widget_class", "*<GtkTreeView>.<GtkButton>", "header");
    PART("tree"); /* rows of the text and the cells' own border */
    g_string_append(s, "GtkWidget::focus-line-width = 0\n");
    END;
    FOR("class", "GtkTreeView", "tree");
    PART("tabs");
    g_string_append(s, "GtkWidget::focus-line-width = 0\n");
    END;
    FOR("class", "GtkNotebook", "tabs");
    PART("tool-button");
    g_string_append(s, "GtkWidget::focus-line-width = 0\nGtkButton::inner-border = { 1, 1, 1, 1 }\n");
    END;
    FOR("widget_class", "*<GtkToolItem>*<GtkButton>", "tool-button");
    PART("tool-bar");
    put_thickness(s, 1, 1);
    END;
    FOR("class", "GtkToolbar", "tool-bar");
    PART("status-frame");
    put_thickness(s, 2, 1);
    END;
    FOR("widget_class", "*<GtkStatusbar>.<GtkFrame>", "status-frame");
    PART("status");
    put_font(s, "font_name", &look.status);
    put_thickness(s, 0, 1);
    END;
    FOR("widget_class", "*<GtkStatusbar>*", "status");

    /* Menus. The marks' column is part of every item, so that GTK keeps none of its own. */
    PART("menu");
    put_font(s, "font_name", &look.menu_font);
    put_color(s, "bg", "npi", look.menu);
    put_color(s, "fg", "na", menu_text_color(0));
    put_color(s, "fg", "p", menu_text_color(HOT));
    put_color(s, "fg", "i", menu_text_color(DISABLED));
    put_color(s, "text", "p", menu_text_color(HOT));
    put_thickness(s, 2, 2);
    END;
    FOR("class", "GtkMenu", "menu");
    g_string_append(s, "style \"win4wine-item\" = \"win4wine-menu\"\n{\n");
    put_thickness(s, MAX(0, menu_gutter() + (look.modern ? theme_number(look.theme, "menu", 9, 0, "bordersize", 4) - 3 : 0)),
                  MAX(0, (item - menu_line) / 2));
    END;
    g_string_append(s, "style \"win4wine-item-text\" = \"win4wine-menu\"\n{\nGtkAccelLabel::accel-padding = 0\n}\n");
    FOR("widget_class", "*<GtkMenu>*", "item-text");
    FOR("widget_class", "*<GtkMenu>.<GtkMenuItem>", "item");
    g_string_append(s, "style \"win4wine-separator\" = \"win4wine-menu\"\n{\n");
    put_thickness(s, 0, (menu_separator_height() + 1) / 4); /* GTK takes it four times */
    END;
    FOR("widget_class", "*<GtkMenu>.<GtkSeparatorMenuItem>", "separator");
    PART("menu-bar");
    put_font(s, "font_name", &look.menu_font);
    put_color(s, "bg", "npai", look.theme || look.flat_menus ? look.menu_bar : look.menu);
    put_color(s, "fg", "na", menu_bar_text_color(0));
    put_color(s, "fg", "p", menu_bar_text_color(HOT));
    put_color(s, "fg", "i", menu_bar_text_color(DISABLED));
    put_thickness(s, 0, 0);
    END;
    FOR("class", "GtkMenuBar", "menu-bar");
    g_string_append(s, "style \"win4wine-bar-item\" = \"win4wine-menu-bar\"\n{\n");
    put_thickness(s, px(look.modern ? 7 : 6), MAX(2, (MAX(look.menu_height, menu_line + 4) - menu_line + 1) / 2));
    END;
    FOR("widget_class", "*<GtkMenuBar>.<GtkMenuItem>*", "bar-item");

    PART("tip");
    put_font(s, "font_name", &look.status);
    put_color(s, "bg", "n", look.info);
    put_color(s, "fg", "n", look.modern ? theme_color(look.theme, "tooltip", 1, 1, "textcolor", look.info_text) : look.info_text);
    put_thickness(s, px(look.modern ? 5 : 3), px(look.modern ? 3 : 2));
    END;
    FOR("widget", "gtk-tooltip*", "tip");
#undef PART
#undef FOR
#undef END
    g_string_append_printf(s, "gtk-button-images = 0\ngtk-menu-images = 0\ngtk-auto-mnemonics = %d\ngtk-enable-mnemonics = 1\n"
                           "gtk-toolbar-style = GTK_TOOLBAR_ICONS\ngtk-toolbar-icon-size = GTK_ICON_SIZE_SMALL_TOOLBAR\n"
                           "gtk-icon-sizes = \"gtk-dialog=%d,%d\"\n"
                           "gtk-alternative-button-order = 1\ngtk-enable-animations = 0\ngtk-can-change-accels = 0\n",
                           !look.underlines, px(32), px(32));
    put_font(s, "gtk-font-name", &look.message);
    return g_string_free(s, FALSE);
}

/* GtkSettings that the X server's settings or the user's own files would otherwise set */
static void apply(void)
{
    GtkSettings *s = gtk_settings_get_default();
    if (!s)
        return;
    char *font = g_strdup_printf("%s%s %dpx", look.message.family, look.message.bold ? " Bold" : "", look.message.pixels);
    static char *under;
    if (!under) {
        g_object_get(s, "gtk-icon-theme-name", &under, NULL);
        if (!under || !strcmp(under, "win4wine")) {
            g_free(under);
            under = g_strdup("hicolor");
        }
    }
    const char *icons = look_icons(under);
    if (icons) {
        static bool added;
        if (!added)
            gtk_icon_theme_append_search_path(gtk_icon_theme_get_default(), icons);
        added = true;
        g_object_set(s, "gtk-icon-theme-name", "win4wine", NULL);
    }
    g_object_set(s, "gtk-font-name", font, "gtk-double-click-time", look.double_click, "gtk-cursor-blink", look.caret_blink > 0,
                 "gtk-cursor-blink-time", MAX(100, 2 * look.caret_blink), "gtk-menu-popup-delay", look.menu_delay,
                 "gtk-menu-bar-popup-delay", 0, "gtk-xft-antialias", look.smoothing > 0, "gtk-xft-hinting", 1, "gtk-xft-hintstyle", "hintfull",
                 "gtk-xft-rgba", look.smoothing == 2 ? "rgb" : "none", "gtk-button-images", FALSE, "gtk-menu-images", FALSE,
                 "gtk-toolbar-style", GTK_TOOLBAR_ICONS, "gtk-toolbar-icon-size", GTK_ICON_SIZE_SMALL_TOOLBAR,
                 "gtk-alternative-button-order", TRUE, "gtk-auto-mnemonics", !look.underlines, "gtk-enable-animations", FALSE, NULL);
    g_free(font);
}

static void changed(void)
{
    GtkSettings *s = gtk_settings_get_default();
    char *rc = settings();
    if (s) {
        gtk_rc_reparse_all_for_settings(s, TRUE);
        gtk_rc_parse_string(rc);
        gtk_rc_reset_styles(s);
    }
    g_free(rc);
    apply();
}

/* ---- The module ---- */

/* The settings are there once the first widget is. (Setting them resets the styles, so not while one is made.) */
static gboolean apply_later(gpointer data)
{
    (void)data;
    apply();
    return FALSE;
}

/* Message boxes have one font, and from Windows Vista on a larger blue one for the first line; GTK takes a bold one. */
static void message_font(GtkWidget *w, gpointer done)
{
    if (*(bool *)done)
        return;
    if (GTK_IS_LABEL(w)) {
        GtkRcStyle *own = gtk_widget_get_modifier_style(w);
        if (own->font_desc && look.modern) {
            const GdkColor blue = gdk_color(0x003399);
            PangoFontDescription *d = pango_font_description_new();
            pango_font_description_set_family(d, look.message.family);
            pango_font_description_set_absolute_size(d, look.message.pixels * 4 / 3 * PANGO_SCALE);
            gtk_widget_modify_font(w, d);
            gtk_widget_modify_fg(w, GTK_STATE_NORMAL, &blue);
            pango_font_description_free(d);
        } else if (own->font_desc) {
            gtk_widget_modify_font(w, NULL);
        }
        *(bool *)done = true;
    } else if (GTK_IS_CONTAINER(w)) {
        gtk_container_foreach(GTK_CONTAINER(w), message_font, done);
    }
}

/* (GTK sets it anew with each style.) */
static void message_style(GtkWidget *w)
{
    bool done = false;
    gtk_container_foreach(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(w))), message_font, &done);
}

static gboolean mapped(GSignalInvocationHint *hint, guint count, const GValue *values, gpointer data)
{
    GtkWidget *w = g_value_get_object(values);
    (void)hint, (void)count, (void)data;
    if (GTK_IS_MESSAGE_DIALOG(w) && !g_object_get_data(G_OBJECT(w), "win4wine-message")) {
        g_object_set_data(G_OBJECT(w), "win4wine-message", w);
        g_signal_connect_after(w, "style-set", G_CALLBACK(message_style), NULL);
        message_style(w);
    } else if (GTK_IS_TEXT_VIEW(w) && !gtk_text_view_get_left_margin(GTK_TEXT_VIEW(w)) && !gtk_text_view_get_right_margin(GTK_TEXT_VIEW(w))) {
        gtk_text_view_set_left_margin(GTK_TEXT_VIEW(w), px(4));
        gtk_text_view_set_right_margin(GTK_TEXT_VIEW(w), px(4));
    }
    return TRUE;
}

static void realize(GtkStyle *style)
{
    static bool applied;
    if (!applied) {
        g_idle_add_full(G_PRIORITY_HIGH, apply_later, NULL, NULL);
        g_signal_add_emission_hook(g_signal_lookup("map", GTK_TYPE_WIDGET), 0, mapped, NULL, NULL);
    }
    applied = true;
    parent_class->realize(style);
    for (int i = 0; i < 5; i++) {
        style->light[i] = gdk_color(look.hilight);
        style->dark[i] = gdk_color(look.shadow);
        gdk_colormap_alloc_color(style->colormap, &style->light[i], FALSE, TRUE);
        gdk_colormap_alloc_color(style->colormap, &style->dark[i], FALSE, TRUE);
    }
}

static void style_class_init(gpointer class, gpointer data)
{
    GtkStyleClass *c = class;
    (void)data;
    parent_class = g_type_class_peek_parent(class);
    c->realize = realize;
    c->draw_box = draw_box;
    c->draw_box_gap = draw_box_gap;
    c->draw_extension = draw_extension;
    c->draw_shadow = draw_shadow;
    c->draw_shadow_gap = draw_shadow_gap;
    c->draw_flat_box = draw_flat_box;
    c->draw_check = draw_check_;
    c->draw_option = draw_option_;
    c->draw_tab = draw_tab_mark;
    c->draw_slider = draw_slider_;
    c->draw_arrow = draw_arrow_;
    c->draw_expander = draw_expander_;
    c->draw_focus = draw_focus_;
    c->draw_hline = draw_hline;
    c->draw_vline = draw_vline;
    c->draw_handle = draw_handle_;
    c->draw_resize_grip = draw_resize_grip;
    c->draw_layout = draw_layout;
    c->render_icon = render_icon;
}

static GtkStyle *create_style(GtkRcStyle *rc)
{
    (void)rc;
    return g_object_new(style_type, NULL);
}

static void rc_style_class_init(gpointer class, gpointer data)
{
    (void)data;
    GTK_RC_STYLE_CLASS(class)->create_style = create_style;
}

G_MODULE_EXPORT void theme_init(GTypeModule *module)
{
    static const GTypeInfo style = { .class_size = sizeof(StyleClass), .class_init = style_class_init, .instance_size = sizeof(Style) };
    static const GTypeInfo rc = { .class_size = sizeof(RcStyleClass), .class_init = rc_style_class_init, .instance_size = sizeof(RcStyle) };
    static bool loaded;
    style_type = g_type_module_register_type(module, GTK_TYPE_STYLE, "Win4WineStyle", &style, 0);
    rc_style_type = g_type_module_register_type(module, GTK_TYPE_RC_STYLE, "Win4WineRcStyle", &rc, 0);
    if (loaded)
        return;
    loaded = true;
    g_type_module_use(module); /* stays: its timer and signals do */
    look_load();
    text_like_windows();
    char *text = settings();
    gtk_rc_parse_string(text);
    g_free(text);
    look_watch(changed);
}

G_MODULE_EXPORT void theme_exit(void)
{
}

G_MODULE_EXPORT GtkRcStyle *theme_create_rc_style(void)
{
    return g_object_new(rc_style_type, NULL);
}

G_MODULE_EXPORT const gchar *g_module_check_init(GModule *module)
{
    (void)module;
    return gtk_check_version(GTK_MAJOR_VERSION, GTK_MINOR_VERSION, 0);
}
