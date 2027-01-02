/* Windows with per-pixel alpha, for the two programs that blend them (frames.c, blend.c). */
#ifndef TRANSLUCENT_H
#define TRANSLUCENT_H

#include <stdbool.h>
#include <stdint.h>
#include <xcb/render.h>
#include <xcb/xcb.h>

/* The picture format of a visual; XCB_NONE: none. */
xcb_render_pictformat_t visual_format(const xcb_render_query_pict_formats_reply_t *formats, xcb_visualid_t visual);

/* Whether W is a window that a Windows program draws with UpdateLayeredWindow. Linux programs
 * with an alpha channel are not: they draw as without a compositing manager, as none is announced. */
bool is_translucent(xcb_connection_t *conn, xcb_window_t w, uint8_t depth);

/* The opacity of the whole window (UpdateLayeredWindow's SourceConstantAlpha), 0 to 0xffff. */
uint16_t window_opacity(xcb_connection_t *conn, xcb_window_t w);

/* Whether E says that it may have changed. */
bool is_opacity_change(const xcb_property_notify_event_t *e);

/* SOURCE over what TARGET has, at X, Y. */
void blend_over(xcb_connection_t *conn, xcb_render_picture_t source, uint16_t opacity, xcb_render_picture_t target,
                int x, int y, int width, int height);

#endif
