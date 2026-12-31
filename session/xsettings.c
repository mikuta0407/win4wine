/* An XSETTINGS manager for the session's cursor theme and GTK's scale.
 *
 * GTK takes its cursor theme from XSETTINGS, then from the user's settings.ini
 * (gtk-cursor-theme-name, which desktops such as KDE Plasma write there), and
 * only then from XCURSOR_THEME. The session owns the XSETTINGS selection with
 * the shell's cursor theme, so that GTK applications show the shell's cursors
 * as the other Linux applications do. Settings it does not name fall back to
 * the X resources (session/supervisor.c), as without a manager.
 *
 * From 192 DPI on it also has the settings with which GNOME scales GTK:
 * Gdk/WindowScalingFactor for the widgets, Xft/DPI for the text of others and
 * Gdk/UnscaledDPI for GTK's own, before the factor. With GDK_SCALE instead,
 * Chromium takes the factor and Xft.dpi, and is four times as large at 192.
 * See https://specifications.freedesktop.org/xsettings-spec/ for the
 * format. */
#include "xsettings.h"

#include <glib.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static xcb_atom_t atom(xcb_connection_t *c, const char *name)
{
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(c, xcb_intern_atom(c, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_NONE;
    free(r);
    return a;
}

static xcb_window_t owner(xcb_connection_t *c, xcb_atom_t selection)
{
    xcb_get_selection_owner_reply_t *r = xcb_get_selection_owner_reply(c, xcb_get_selection_owner(c, selection), NULL);
    xcb_window_t w = r ? r->owner : XCB_NONE;
    free(r);
    return w;
}

static void padded(GByteArray *out, const char *data, size_t length)
{
    static const guint8 zero[4] = { 0 };
    g_byte_array_append(out, (const guint8 *)data, length);
    g_byte_array_append(out, zero, (4 - length % 4) % 4);
}

static void put32(GByteArray *out, uint32_t value)
{
    g_byte_array_append(out, (const guint8 *)&value, 4);
}

static void head(GByteArray *out, guint8 kind, const char *name)
{
    guint8 bytes[2] = { kind, 0 };
    uint16_t length = strlen(name);
    g_byte_array_append(out, bytes, 2);
    g_byte_array_append(out, (const guint8 *)&length, 2);
    padded(out, name, length);
    put32(out, 0); /* serial */
}

static void integer(GByteArray *out, uint32_t *count, const char *name, int value)
{
    head(out, 0, name);
    put32(out, (uint32_t)value);
    ++*count;
}

xcb_window_t xsettings_serve(xcb_connection_t *c, int screen, const char *theme, int size, int scale, int dpi)
{
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(c));
    for (int i = 0; i < screen; i++)
        xcb_screen_next(&it);
    xcb_window_t root = it.data->root;
    char *name = g_strdup_printf("_XSETTINGS_S%d", screen);
    xcb_atom_t selection = atom(c, name);
    g_free(name);
    if (owner(c, selection) != XCB_NONE)
        return XCB_NONE;
    xcb_window_t w = xcb_generate_id(c);
    uint32_t values[] = { 1, XCB_EVENT_MASK_PROPERTY_CHANGE };
    xcb_create_window(c, XCB_COPY_FROM_PARENT, w, root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK, values);
    /* The value, in this machine's byte order, which its first byte names. */
    GByteArray *data = g_byte_array_new();
    uint16_t one = 1;
    guint8 order[4] = { *(guint8 *)&one ? 0 : 1, 0, 0, 0 };
    g_byte_array_append(data, order, 4);
    put32(data, 0);
    guint at = data->len; /* the count, known at the end */
    uint32_t count = 0;
    put32(data, 0);
    if (theme) {
        head(data, 1, "Gtk/CursorThemeName");
        put32(data, strlen(theme));
        padded(data, theme, strlen(theme));
        count++;
        if (size >= 0)
            integer(data, &count, "Gtk/CursorThemeSize", size);
    }
    if (scale > 1) {
        integer(data, &count, "Gdk/WindowScalingFactor", scale);
        integer(data, &count, "Gdk/UnscaledDPI", dpi * 1024 / scale);
        integer(data, &count, "Xft/DPI", dpi * 1024);
    }
    memcpy(data->data + at, &count, sizeof(count));
    xcb_atom_t settings = atom(c, "_XSETTINGS_SETTINGS");
    xcb_change_property(c, XCB_PROP_MODE_REPLACE, w, settings, settings, 8, data->len, data->data);
    g_byte_array_free(data, TRUE);
    xcb_set_selection_owner(c, w, selection, XCB_CURRENT_TIME);
    if (owner(c, selection) != w) {
        xcb_destroy_window(c, w);
        xcb_flush(c);
        return XCB_NONE;
    }
    /* The specification's MANAGER message tells running clients. */
    xcb_client_message_event_t message = { 0 };
    message.response_type = XCB_CLIENT_MESSAGE;
    message.format = 32;
    message.window = root;
    message.type = atom(c, "MANAGER");
    message.data.data32[0] = XCB_CURRENT_TIME;
    message.data.data32[1] = selection;
    message.data.data32[2] = w;
    xcb_send_event(c, 0, root, XCB_EVENT_MASK_STRUCTURE_NOTIFY, (const char *)&message);
    xcb_flush(c);
    return w;
}
