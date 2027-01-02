/* Windows with per-pixel alpha (translucent.h).
 *
 * Wine gives a window that is drawn with UpdateLayeredWindow a visual with an alpha channel
 * and puts its premultiplied picture there. Its constant alpha is _NET_WM_WINDOW_OPACITY. */
#include "translucent.h"

#include <stdlib.h>
#include <string.h>

static xcb_atom_t atom(xcb_connection_t *conn, const char *name)
{
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, strlen(name), name), NULL);
    xcb_atom_t value = r ? r->atom : XCB_NONE;
    free(r);
    return value;
}

static xcb_atom_t hwnd_atom, opacity_atom;

static void find_atoms(xcb_connection_t *conn)
{
    if (hwnd_atom) return;
    hwnd_atom = atom(conn, "_WIN4WINE_HWND");
    opacity_atom = atom(conn, "_NET_WM_WINDOW_OPACITY");
}

xcb_render_pictformat_t visual_format(const xcb_render_query_pict_formats_reply_t *formats, xcb_visualid_t visual)
{
    xcb_render_pictscreen_iterator_t s = xcb_render_query_pict_formats_screens_iterator(formats);
    for (; s.rem; xcb_render_pictscreen_next(&s))
    {
        xcb_render_pictdepth_iterator_t d = xcb_render_pictscreen_depths_iterator(s.data);
        for (; d.rem; xcb_render_pictdepth_next(&d))
        {
            xcb_render_pictvisual_iterator_t v = xcb_render_pictdepth_visuals_iterator(d.data);
            for (; v.rem; xcb_render_pictvisual_next(&v))
                if (v.data->visual == visual) return v.data->format;
        }
    }
    return XCB_NONE;
}

bool is_translucent(xcb_connection_t *conn, xcb_window_t w, uint8_t depth)
{
    if (depth != 32) return false;
    find_atoms(conn);
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        conn, xcb_get_property(conn, 0, w, hwnd_atom, XCB_GET_PROPERTY_TYPE_ANY, 0, 1), NULL);
    bool found = r && r->type != XCB_ATOM_NONE;
    free(r);
    return found;
}

uint16_t window_opacity(xcb_connection_t *conn, xcb_window_t w)
{
    uint16_t opacity = 0xffff;
    find_atoms(conn);
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(conn, xcb_get_property(conn, 0, w, opacity_atom, XCB_ATOM_CARDINAL, 0, 1), NULL);
    if (r && r->format == 32 && xcb_get_property_value_length(r) == 4)
        opacity = *(uint32_t *)xcb_get_property_value(r) >> 16;
    free(r);
    return opacity;
}

bool is_opacity_change(const xcb_property_notify_event_t *e)
{
    return opacity_atom && e->atom == opacity_atom;
}

void blend_over(xcb_connection_t *conn, xcb_render_picture_t source, uint16_t opacity, xcb_render_picture_t target,
                int x, int y, int width, int height)
{
    xcb_render_picture_t mask = XCB_NONE;
    if (opacity != 0xffff)
    {
        xcb_render_color_t color = {0, 0, 0, opacity};
        mask = xcb_generate_id(conn);
        xcb_render_create_solid_fill(conn, mask, color);
    }
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, source, mask, target, 0, 0, 0, 0, x, y, width, height);
    if (mask) xcb_render_free_picture(conn, mask);
}
