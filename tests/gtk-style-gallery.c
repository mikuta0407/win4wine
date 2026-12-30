/* The controls of qt-style-items.h as GTK 2 or GTK 3 widgets, for tests/qt_style.py.
 * Usage: gtk-style-gallery OUT.png [menu | file | message | main | tabs | focus | show]
 * Takes the picture from the screen (an X server of its own, such as Xvfb). */
#include <gtk/gtk.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "qt-style-items.h"

#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

enum { PUSH, CHECK, RADIO, EDIT, COMBO, COMBOEDIT, SPIN, GROUP, LABEL, PROGRESS, SCROLL, SLIDER, TABS, LIST, TREE, TABLE, MULTILINE };

static GtkWidget *view(GtkTreeModel *model, int columns, const char *const *titles, bool headers)
{
    GtkWidget *tree = gtk_tree_view_new_with_model(model), *scrolled = gtk_scrolled_window_new(NULL, NULL);
    for (int i = 0; i < columns; i++) {
        GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(titles[i], gtk_cell_renderer_text_new(), "text", i, NULL);
        if (columns > 1) {
            gtk_tree_view_column_set_sizing(c, GTK_TREE_VIEW_COLUMN_FIXED);
            gtk_tree_view_column_set_fixed_width(c, 100);
            gtk_tree_view_column_set_clickable(c, TRUE);
        }
        gtk_tree_view_append_column(GTK_TREE_VIEW(tree), c);
    }
    if (columns > 1)
        gtk_tree_view_append_column(GTK_TREE_VIEW(tree), gtk_tree_view_column_new());
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tree), headers);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled), GTK_SHADOW_IN);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(scrolled), tree);
    return scrolled;
}

static char *mnemonic(const char *text)
{
    char *s = g_strdup(text);
    return g_strdelimit(s, "&", '_');
}

static GtkWidget *add(int kind, const char *text, int flags)
{
    char *label = mnemonic(text);
    GtkWidget *w = NULL;
    switch (kind) {
    case PUSH:
        w = gtk_button_new_with_mnemonic(label);
        gtk_widget_set_can_default(w, TRUE);
        break;
    case CHECK:
        w = gtk_check_button_new_with_mnemonic(label);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), flags & F_CHECKED);
        gtk_toggle_button_set_inconsistent(GTK_TOGGLE_BUTTON(w), flags & F_PARTIAL);
        break;
    case RADIO: {
        GSList *group = NULL;
        if (!(flags & F_CHECKED)) /* one that is off needs another that is on */
            group = gtk_radio_button_get_group(GTK_RADIO_BUTTON(g_object_ref_sink(gtk_radio_button_new(NULL))));
        w = gtk_radio_button_new_with_mnemonic(group, label);
        break;
    }
    case EDIT:
        w = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(w), text);
        gtk_entry_set_width_chars(GTK_ENTRY(w), 4);
        break;
    case COMBO:
        w = gtk_combo_box_text_new();
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w), text);
        gtk_combo_box_set_active(GTK_COMBO_BOX(w), 0);
        break;
    case COMBOEDIT:
        w = gtk_combo_box_text_new_with_entry();
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w), text);
        gtk_combo_box_set_active(GTK_COMBO_BOX(w), 0);
        gtk_entry_set_width_chars(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(w))), 4);
        break;
    case SPIN:
        w = gtk_spin_button_new_with_range(0, 100, 1);
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(w), atoi(text));
        gtk_entry_set_width_chars(GTK_ENTRY(w), 2);
        break;
    case GROUP: w = gtk_frame_new(text); break;
    case LABEL:
        w = gtk_label_new(text);
        gtk_misc_set_alignment(GTK_MISC(w), 0, 0);
        break;
    case PROGRESS:
        w = gtk_progress_bar_new();
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(w), 0.6);
        break;
    case SCROLL: {
        GtkAdjustment *a = GTK_ADJUSTMENT(gtk_adjustment_new(30, 0, 110, 1, 10, 10));
#if GTK_MAJOR_VERSION == 2
        w = flags & F_VERTICAL ? gtk_vscrollbar_new(a) : gtk_hscrollbar_new(a);
#else
        w = gtk_scrollbar_new(flags & F_VERTICAL ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL, a);
#endif
        break;
    }
    case SLIDER:
#if GTK_MAJOR_VERSION == 2
        w = gtk_hscale_new_with_range(0, 10, 1);
#else
        w = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 10, 1);
#endif
        gtk_range_set_value(GTK_RANGE(w), 3);
        gtk_scale_set_draw_value(GTK_SCALE(w), FALSE);
        for (int i = 0; i <= 10; i++)
            gtk_scale_add_mark(GTK_SCALE(w), i, GTK_POS_BOTTOM, NULL);
        break;
    case TABS:
        w = gtk_notebook_new();
        for (const char **name = (const char *[]){ "General", "Sharing", "Security", NULL }; *name; name++)
            gtk_notebook_append_page(GTK_NOTEBOOK(w), gtk_label_new(""), gtk_label_new(*name));
        break;
    case LIST: {
        GtkListStore *s = gtk_list_store_new(1, G_TYPE_STRING);
        for (int i = 1; i <= 20; i++) {
            char name[16];
            g_snprintf(name, sizeof(name), "Item %d", i);
            gtk_list_store_insert_with_values(s, NULL, -1, 0, name, -1);
        }
        w = view(GTK_TREE_MODEL(s), 1, (const char *const[]){ "Name" }, false);
        break;
    }
    case TREE: {
        GtkTreeStore *s = gtk_tree_store_new(1, G_TYPE_STRING);
        GtkTreeIter root, sub;
        gtk_tree_store_insert_with_values(s, &root, NULL, -1, 0, "Desktop", -1);
        gtk_tree_store_insert_with_values(s, &sub, &root, -1, 0, "Documents", -1);
        gtk_tree_store_insert_with_values(s, NULL, &sub, -1, 0, "Letters", -1);
        gtk_tree_store_insert_with_values(s, NULL, &root, -1, 0, "Computer", -1);
        w = view(GTK_TREE_MODEL(s), 1, (const char *const[]){ "Name" }, false);
        GtkTreePath *p = gtk_tree_path_new_first();
        gtk_tree_view_expand_row(GTK_TREE_VIEW(gtk_bin_get_child(GTK_BIN(w))), p, FALSE);
        gtk_tree_path_free(p);
        break;
    }
    case TABLE: {
        GtkListStore *s = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_STRING);
        gtk_list_store_insert_with_values(s, NULL, -1, 0, "second.txt", 1, "2 KB", -1);
        gtk_list_store_insert_with_values(s, NULL, -1, 0, "first.txt", 1, "1 KB", -1);
        w = view(GTK_TREE_MODEL(s), 2, (const char *const[]){ "Name", "Size" }, true);
        break;
    }
    case MULTILINE: {
        GtkWidget *t = gtk_text_view_new();
        gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(t)), text, -1);
        w = gtk_scrolled_window_new(NULL, NULL);
        gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(w), GTK_SHADOW_IN);
        gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(w), GTK_POLICY_ALWAYS, GTK_POLICY_ALWAYS);
        gtk_container_add(GTK_CONTAINER(w), t);
        break;
    }
    }
    g_free(label);
    return w;
}

static GtkAccelGroup *keys;

static GtkWidget *item(GtkWidget *menu, GtkWidget *i, const char *key, bool enabled)
{
    guint k;
    GdkModifierType m;
    if (key) {
        gtk_accelerator_parse(key, &k, &m);
        gtk_widget_add_accelerator(i, "activate", keys, k, m, GTK_ACCEL_VISIBLE);
    }
    gtk_widget_set_sensitive(i, enabled);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), i);
    return i;
}

static GtkWidget *file_menu(void)
{
    GtkWidget *menu = gtk_menu_new(), *i, *sub = gtk_menu_new();
    item(menu, gtk_menu_item_new_with_mnemonic("_New"), "<Control>n", true);
    item(menu, gtk_menu_item_new_with_mnemonic("_Open..."), "<Control>o", true);
    item(menu, gtk_menu_item_new_with_mnemonic("_Save"), "<Control>s", false);
    item(menu, gtk_separator_menu_item_new(), NULL, true);
    i = item(menu, gtk_check_menu_item_new_with_mnemonic("_Word Wrap"), NULL, true);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), TRUE);
    i = item(menu, gtk_check_menu_item_new_with_mnemonic("Checked, disabled"), NULL, false);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), TRUE);
    i = item(menu, gtk_radio_menu_item_new_with_mnemonic(NULL, "Radio"), NULL, true);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), TRUE);
    i = item(menu, gtk_menu_item_new_with_mnemonic("_Recent"), NULL, true);
    item(sub, gtk_menu_item_new_with_mnemonic("One"), NULL, true);
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(i), sub);
    item(menu, gtk_separator_menu_item_new(), NULL, true);
    item(menu, gtk_menu_item_new_with_mnemonic("E_xit"), NULL, true);
    gtk_widget_show_all(menu);
    return menu;
}

static const char *out;

static gboolean picture(gpointer data)
{
    GdkWindow *root = gdk_get_default_root_window();
#if GTK_MAJOR_VERSION == 2
    gint w, h;
    gdk_drawable_get_size(root, &w, &h);
    GdkPixbuf *p = gdk_pixbuf_get_from_drawable(NULL, root, NULL, 0, 0, 0, 0, w, h);
#else
    GdkPixbuf *p = gdk_pixbuf_get_from_window(root, 0, 0, gdk_window_get_width(root), gdk_window_get_height(root));
#endif
    (void)data;
    gdk_pixbuf_save(p, out, "png", NULL, NULL);
    gtk_main_quit();
    return FALSE;
}

#if GTK_MAJOR_VERSION == 2
static void corner(GtkMenu *menu, gint *x, gint *y, gboolean *push, gpointer data)
{
    (void)menu, (void)data;
    *x = *y = 0;
    *push = FALSE;
}
#endif

static gboolean open_menu(gpointer menu)
{
#if GTK_MAJOR_VERSION == 2
    gtk_menu_popup(menu, NULL, NULL, corner, NULL, 0, 0);
#else
    const GdkRectangle at = { 0, 0, 1, 1 };
    gtk_menu_popup_at_rect(menu, gdk_get_default_root_window(), &at, GDK_GRAVITY_NORTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL);
#endif
    GList *items = gtk_container_get_children(GTK_CONTAINER(menu));
    gtk_menu_shell_select_item(menu, items->next->data);
    return FALSE;
}

static GtkWidget *main_window(void)
{
    GtkWidget *w = gtk_window_new(GTK_WINDOW_TOPLEVEL), *all = gtk_vbox_new(FALSE, 0), *bar = gtk_menu_bar_new(), *tools = gtk_toolbar_new();
    GtkWidget *file = gtk_menu_item_new_with_mnemonic("_File"), *status = gtk_statusbar_new(), *panes = gtk_hpaned_new();
    GtkWidget *side = gtk_notebook_new(), *scale = gtk_vscale_new_with_range(0, 100, 1), *text = gtk_text_view_new(), *box = gtk_vbox_new(FALSE, 6);
    static const char *const icons[] = { GTK_STOCK_NEW, GTK_STOCK_OPEN, GTK_STOCK_SAVE, GTK_STOCK_DELETE };
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(file), file_menu());
    item(bar, file, NULL, true);
    item(bar, gtk_menu_item_new_with_mnemonic("_Edit"), NULL, true);
    item(bar, gtk_menu_item_new_with_mnemonic("_View"), NULL, false);
    for (int i = 0; i < 4; i++) {
        GtkToolItem *t = i == 1 ? gtk_toggle_tool_button_new_from_stock(icons[i]) : gtk_tool_button_new_from_stock(icons[i]);
        if (i == 1)
            gtk_toggle_tool_button_set_active(GTK_TOGGLE_TOOL_BUTTON(t), TRUE);
        gtk_widget_set_sensitive(GTK_WIDGET(t), i != 3);
        gtk_toolbar_insert(GTK_TOOLBAR(tools), t, -1);
    }
    gtk_toolbar_insert(GTK_TOOLBAR(tools), gtk_separator_tool_item_new(), -1);
    GtkToolItem *t = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(t), add(COMBO, "Combo", 0));
    gtk_toolbar_insert(GTK_TOOLBAR(tools), t, -1);
    gtk_range_set_value(GTK_RANGE(scale), 40);
    gtk_notebook_set_tab_pos(GTK_NOTEBOOK(side), GTK_POS_BOTTOM);
    gtk_notebook_append_page(GTK_NOTEBOOK(side), scale, gtk_label_new("One"));
    gtk_notebook_append_page(GTK_NOTEBOOK(side), text, gtk_label_new("Two"));
    gtk_paned_pack1(GTK_PANED(panes), add(TABLE, "", 0), TRUE, TRUE);
    gtk_box_pack_start(GTK_BOX(box), side, TRUE, TRUE, 0);
    GtkWidget *more = gtk_expander_new("Details");
    gtk_expander_set_expanded(GTK_EXPANDER(more), TRUE);
    gtk_container_add(GTK_CONTAINER(more), gtk_label_new("Some more text"));
    gtk_box_pack_start(GTK_BOX(box), more, FALSE, FALSE, 0);
    GtkWidget *link = gtk_link_button_new_with_label("https://example.org/", "A link"), *busy = gtk_progress_bar_new();
    gtk_progress_bar_set_pulse_step(GTK_PROGRESS_BAR(busy), 0.1);
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(busy));
    gtk_box_pack_start(GTK_BOX(box), link, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), busy, FALSE, FALSE, 0);
    gtk_paned_pack2(GTK_PANED(panes), box, FALSE, TRUE);
    gtk_box_pack_start(GTK_BOX(all), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(all), tools, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(all), panes, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(all), status, FALSE, FALSE, 0);
    gtk_statusbar_push(GTK_STATUSBAR(status), 0, "Ready");
    gtk_container_add(GTK_CONTAINER(w), all);
    gtk_window_set_default_size(GTK_WINDOW(w), 640, 420);
    return w;
}

/* As if the pointer held it down */
static void press(GtkWidget *w)
{
#if GTK_MAJOR_VERSION == 2
    GTK_BUTTON(w)->in_button = TRUE;
    gtk_button_pressed(GTK_BUTTON(w));
#else
    gtk_widget_set_state_flags(w, GTK_STATE_FLAG_ACTIVE, FALSE);
#endif
}

int main(int argc, char **argv)
{
    gtk_init(&argc, &argv);
    out = argc > 1 ? argv[1] : "gallery.png";
    const char *mode = argc > 2 ? argv[2] : "";
    GtkWidget *window = NULL, *focus = NULL;
    keys = gtk_accel_group_new();
    if (!strcmp(mode, "menu")) {
        /* (A menu grabs the pointer: a window must be there first.) */
        g_timeout_add(300, open_menu, file_menu());
    } else if (!strcmp(mode, "main")) {
        window = main_window();
    } else if (!strcmp(mode, "message")) {
        window = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_WARNING, GTK_BUTTONS_YES_NO, "The text in the Untitled file has changed.");
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(window), "Do you want to save the changes?");
        gtk_dialog_add_button(GTK_DIALOG(window), GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL);
        gtk_dialog_set_default_response(GTK_DIALOG(window), GTK_RESPONSE_YES);
    } else if (!strcmp(mode, "file")) {
        window = gtk_file_chooser_dialog_new("Open", NULL, GTK_FILE_CHOOSER_ACTION_OPEN, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                             GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(window), "/usr/share");
    } else {
        GtkWidget *fixed = gtk_fixed_new(), *standard = NULL;
        window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_widget_set_size_request(fixed, GALLERY_WIDTH, GALLERY_HEIGHT);
#define ITEM(kind, x, y, w, h, text, flags) { \
            GtkWidget *i = add(kind, text, flags); \
            gtk_widget_set_size_request(i, w, h); \
            gtk_fixed_put(GTK_FIXED(fixed), i, x, y); \
            gtk_widget_set_sensitive(i, !((flags) & F_DISABLED)); \
            if ((flags) & F_PRESSED) g_signal_connect_after(i, "map", G_CALLBACK(press), NULL); \
            if ((flags) & F_DEFAULT) standard = i; \
            if (!focus || ((kind) == COMBO && !((flags) & F_DISABLED))) focus = i; }
        GALLERY_ITEMS
#undef ITEM
        gtk_container_add(GTK_CONTAINER(window), fixed);
        gtk_window_set_default(GTK_WINDOW(window), standard);
        if (strcmp(mode, "focus"))
            focus = NULL;
    }
    if (window) {
        gtk_window_add_accel_group(GTK_WINDOW(window), keys);
        g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
        gtk_window_move(GTK_WINDOW(window), 0, 0);
        gtk_widget_show_all(window);
        if (!strcmp(mode, "") || !strcmp(mode, "focus") || !strcmp(mode, "show"))
            gtk_window_set_focus(GTK_WINDOW(window), NULL);
        if (focus) /* (a combo box's is its button's) */
            gtk_widget_child_focus(focus, GTK_DIR_TAB_FORWARD);
#if GTK_CHECK_VERSION(3, 2, 0)
        gtk_window_set_focus_visible(GTK_WINDOW(window), TRUE);
#endif
    }
    if (strcmp(mode, "show"))
        g_timeout_add(1500, picture, NULL);
    gtk_main();
    return 0;
}
