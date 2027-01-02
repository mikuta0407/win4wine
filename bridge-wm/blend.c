/* Translucent windows blended with what is under them, where frames.c does not run.
 *
 * X shows a window with an alpha channel as if it had none: the soft edge and the shadow
 * of a Windows program's window (UpdateLayeredWindow) would be black. Composing the whole
 * screen for them, as frames.c does, is too slow without a graphics card, so this program
 * does it for those windows alone:
 *
 * - X keeps such a window's picture, and does not show it (Composite, manual);
 * - of the windows under it X keeps the pictures too, and shows them as before (automatic);
 * - a "pane", a window of this program's, lies right above it. It has the same place and
 *   shape, lets the mouse through, and shows the picture of all of them put together.
 *
 * It draws only when one of them changes. With no translucent window it does nothing.
 *
 *   blend
 *
 * The supervisor runs it. It ends with status 3 when something the X server has to offer is
 * missing, or another program already keeps the windows' pictures.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/composite.h>
#include <xcb/damage.h>
#include <xcb/render.h>
#include <xcb/shape.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>

#include "translucent.h"

#define UNAVAILABLE 3

struct window
{
    xcb_window_t id;
    struct window *below;           /* the list goes from the top to the bottom */
    int x, y, width, height, border;
    xcb_visualid_t visual;
    uint8_t depth;
    bool mapped;
    bool kept;                      /* X keeps its picture for this program */
    xcb_damage_damage_t damage;     /* and these two are there */
    xcb_render_picture_t picture;
    /* A translucent window's: */
    bool translucent, stale;
    uint16_t opacity;
    xcb_window_t pane;
    xcb_render_picture_t pane_picture;
    /* A pane's: */
    xcb_window_t pane_of;
};

static xcb_connection_t *conn;
static xcb_screen_t *screen;
static struct window *top;
static const xcb_render_query_pict_formats_reply_t *formats;
static uint8_t damage_event, shape_event;
static bool rearranged;             /* windows came, went or moved */

static struct window **place_of(xcb_window_t id)
{
    struct window **w = &top;
    while (*w && (*w)->id != id) w = &(*w)->below;
    return w;
}

static struct window *find(xcb_window_t id)
{
    return *place_of(id);
}

static bool overlap(const struct window *a, const struct window *b)
{
    return a->x < b->x + b->width + 2 * b->border && b->x < a->x + a->width + 2 * a->border &&
           a->y < b->y + b->height + 2 * b->border && b->y < a->y + a->height + 2 * a->border;
}

/* The pictures that X keeps --------------------------------------------------- */

static void keep(struct window *w, uint8_t how)
{
    uint32_t mode = XCB_SUBWINDOW_MODE_INCLUDE_INFERIORS;
    if (w->kept) return;
    w->kept = true;
    xcb_composite_redirect_window(conn, w->id, how);
    w->picture = xcb_generate_id(conn);
    xcb_render_create_picture(conn, w->picture, w->id, visual_format(formats, w->visual), XCB_RENDER_CP_SUBWINDOW_MODE,
                              &mode);
    w->damage = xcb_generate_id(conn);
    xcb_damage_create(conn, w->damage, w->id, XCB_DAMAGE_REPORT_LEVEL_NON_EMPTY);
}

static void let_go(struct window *w, bool destroyed)
{
    if (w->pane)
    {
        xcb_render_free_picture(conn, w->pane_picture);
        xcb_destroy_window(conn, w->pane);
        w->pane = XCB_NONE;
    }
    if (!w->kept) return;
    w->kept = false;
    xcb_render_free_picture(conn, w->picture);
    if (destroyed) return; /* the rest went with it */
    xcb_damage_destroy(conn, w->damage);
    xcb_composite_unredirect_window(conn, w->id,
                                    w->translucent ? XCB_COMPOSITE_REDIRECT_MANUAL : XCB_COMPOSITE_REDIRECT_AUTOMATIC);
}

/* Panes ----------------------------------------------------------------------- */

static void shape_pane(const struct window *w)
{
    xcb_shape_combine(conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, XCB_SHAPE_SK_BOUNDING, w->pane, 0, 0, w->id);
    xcb_shape_rectangles(conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, w->pane, 0, 0, 0,
                         NULL);
}

static void raise_pane(const struct window *w)
{
    uint32_t stack[] = {w->id, XCB_STACK_MODE_ABOVE};
    xcb_configure_window(conn, w->pane, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, stack);
}

static struct window *insert(xcb_window_t id, struct window **at);

static void make_pane(struct window *w)
{
    uint32_t values[] = {XCB_BACK_PIXMAP_NONE, 1};
    w->pane = xcb_generate_id(conn);
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, w->pane, screen->root, w->x, w->y, w->width, w->height, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, screen->root_visual,
                      XCB_CW_BACK_PIXMAP | XCB_CW_OVERRIDE_REDIRECT, values);
    w->pane_picture = xcb_generate_id(conn);
    xcb_render_create_picture(conn, w->pane_picture, w->pane, visual_format(formats, screen->root_visual), 0, NULL);
    shape_pane(w);
    /* In the list at once, on top: its events tell where it goes */
    insert(w->pane, &top)->pane_of = w->id;
    raise_pane(w);
    xcb_map_window(conn, w->pane);
}

/* After windows came, went or moved: which ones are blended, and which are under them. */
static void arrange(void)
{
    struct window *above = NULL;
    rearranged = false;
    for (struct window *w = top; w; above = w, w = w->below)
    {
        if (!w->translucent || !w->mapped) continue;
        w->stale = true;
        if (!w->pane)
        {
            keep(w, XCB_COMPOSITE_REDIRECT_MANUAL);
            make_pane(w);
        }
        else if (!above || above->id != w->pane) raise_pane(w); /* something came between them */
    }
    for (struct window *w = top; w; w = w->below)
    {
        if (w->translucent || w->pane_of) continue;
        bool under = false;
        for (const struct window *t = top; w->mapped && t != w && !under; t = t->below)
            under = t->translucent && t->mapped && overlap(t, w);
        if (under) keep(w, XCB_COMPOSITE_REDIRECT_AUTOMATIC);
        else let_go(w, false);
    }
}

/* All that is under W, from the bottom, and W itself. */
static void draw_under(const struct window *w, const struct window *from, xcb_render_picture_t target)
{
    if (!from) return;
    draw_under(w, from->below, target);
    if (!from->mapped || !from->kept || !overlap(from, w)) return;
    xcb_xfixes_region_t shape = xcb_generate_id(conn);
    int x = from->x + from->border - w->x, y = from->y + from->border - w->y;
    xcb_xfixes_create_region_from_window(conn, shape, from->id, XCB_SHAPE_SK_BOUNDING);
    xcb_xfixes_set_picture_clip_region(conn, target, shape, x, y);
    xcb_xfixes_destroy_region(conn, shape);
    if (from->translucent) blend_over(conn, from->picture, from->opacity, target, x, y, from->width, from->height);
    else
        xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, from->picture, XCB_NONE, target, 0, 0, 0, 0, x, y,
                             from->width, from->height);
}

static void draw(struct window *w)
{
    xcb_pixmap_t pixmap = xcb_generate_id(conn);
    xcb_render_picture_t picture = xcb_generate_id(conn);
    xcb_render_color_t black = {0, 0, 0, 0xffff};
    xcb_rectangle_t all = {0, 0, w->width, w->height};
    w->stale = false;
    xcb_create_pixmap(conn, screen->root_depth, pixmap, screen->root, w->width, w->height);
    xcb_render_create_picture(conn, picture, pixmap, visual_format(formats, screen->root_visual), 0, NULL);
    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_SRC, picture, black, 1, &all);
    draw_under(w, w, picture);
    xcb_xfixes_set_picture_clip_region(conn, picture, XCB_NONE, 0, 0);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, picture, XCB_NONE, w->pane_picture, 0, 0, 0, 0, 0, 0, w->width,
                         w->height);
    xcb_render_free_picture(conn, picture);
    xcb_free_pixmap(conn, pixmap);
}

/* Windows --------------------------------------------------------------------- */

static struct window *insert(xcb_window_t id, struct window **at)
{
    struct window *w = calloc(1, sizeof(*w));
    if (!w) abort();
    w->id = id;
    w->below = *at;
    *at = w;
    return w;
}

static void map(struct window *w)
{
    if (w->mapped) return;
    w->mapped = true;
    if (w->pane_of) return;
    if ((w->translucent = is_translucent(conn, w->id, w->depth)))
    {
        uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_change_window_attributes(conn, w->id, XCB_CW_EVENT_MASK, &events);
        xcb_shape_select_input(conn, w->id, 1);
        w->opacity = window_opacity(conn, w->id);
    }
    rearranged = true;
}

static void unmap(struct window *w, bool destroyed)
{
    if (!w->mapped) return;
    let_go(w, destroyed);
    w->mapped = w->translucent = false;
    rearranged = true;
}

static void add(xcb_window_t id)
{
    if (find(id)) return;
    xcb_get_window_attributes_cookie_t ac = xcb_get_window_attributes(conn, id);
    xcb_get_geometry_cookie_t gc = xcb_get_geometry(conn, id);
    xcb_get_window_attributes_reply_t *a = xcb_get_window_attributes_reply(conn, ac, NULL);
    xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(conn, gc, NULL);
    if (a && g && a->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT)
    {
        struct window *w = insert(id, &top); /* a new window is on top */
        w->x = g->x;
        w->y = g->y;
        w->width = g->width;
        w->height = g->height;
        w->border = g->border_width;
        w->visual = a->visual;
        w->depth = g->depth;
        /* Its MapNotify, if any, is still to come or was before this list was made */
        if (a->map_state != XCB_MAP_STATE_UNMAPPED) map(w);
    }
    free(a);
    free(g);
}

static void discard(xcb_window_t id, bool destroyed)
{
    struct window **at = place_of(id), *w = *at;
    if (!w) return;
    unmap(w, destroyed);
    at = place_of(id);
    *at = w->below;
    free(w);
}

static void restack(struct window *w, xcb_window_t sibling)
{
    if ((w->below ? w->below->id : XCB_NONE) == sibling) return;
    *place_of(w->id) = w->below;
    if (sibling != XCB_NONE && !find(sibling))
    {
        /* Above a window that is not in the list (input only): as the server has it */
        xcb_query_tree_reply_t *t = xcb_query_tree_reply(conn, xcb_query_tree(conn, screen->root), NULL);
        xcb_window_t *c = t ? xcb_query_tree_children(t) : NULL;
        int i = t ? xcb_query_tree_children_length(t) - 1 : -1;
        while (i >= 0 && c[i] != sibling) i--;
        while (i >= 0 && !find(c[i])) i--;
        sibling = i >= 0 ? c[i] : XCB_NONE;
        free(t);
    }
    struct window **at = place_of(sibling);
    w->below = *at;
    *at = w;
    rearranged = true;
}

static void configure(const xcb_configure_notify_event_t *e)
{
    struct window *w = find(e->window);
    if (!w) return;
    bool changed = e->x != w->x || e->y != w->y || e->width != w->width || e->height != w->height;
    w->x = e->x;
    w->y = e->y;
    w->width = e->width;
    w->height = e->height;
    w->border = e->border_width;
    if (changed && w->pane)
    {
        uint32_t place[] = {w->x, w->y, w->width, w->height};
        xcb_configure_window(conn, w->pane, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                             XCB_CONFIG_WINDOW_HEIGHT, place);
    }
    if (changed && !w->pane_of) rearranged = true;
    restack(w, e->above_sibling);
}

static void damaged(struct window *w)
{
    xcb_damage_subtract(conn, w->damage, XCB_NONE, XCB_NONE);
    for (struct window *t = top; t; t = t->below)
    {
        if (t->pane && overlap(t, w)) t->stale = true;
        if (t == w) break;
    }
}

/* Events ---------------------------------------------------------------------- */

static void handle(const xcb_generic_event_t *event)
{
    uint8_t type = event->response_type & 0x7f;
    struct window *w;
    if (type == damage_event + XCB_DAMAGE_NOTIFY)
    {
        const xcb_damage_notify_event_t *e = (const void *)event;
        if ((w = find(e->drawable)) && w->kept && w->damage == e->damage) damaged(w);
        return;
    }
    if (type == shape_event + XCB_SHAPE_NOTIFY)
    {
        const xcb_shape_notify_event_t *e = (const void *)event;
        if (e->shape_kind != XCB_SHAPE_SK_BOUNDING || !(w = find(e->affected_window)) || !w->pane) return;
        shape_pane(w);
        w->stale = true;
        return;
    }
    switch (type)
    {
    case XCB_CREATE_NOTIFY:
        add(((const xcb_create_notify_event_t *)event)->window);
        break;
    case XCB_DESTROY_NOTIFY:
        discard(((const xcb_destroy_notify_event_t *)event)->window, true);
        break;
    case XCB_MAP_NOTIFY:
        if ((w = find(((const xcb_map_notify_event_t *)event)->window))) map(w);
        break;
    case XCB_UNMAP_NOTIFY:
        if ((w = find(((const xcb_unmap_notify_event_t *)event)->window))) unmap(w, false);
        break;
    case XCB_REPARENT_NOTIFY:
    {
        const xcb_reparent_notify_event_t *e = (const void *)event;
        discard(e->window, false);
        if (e->parent == screen->root) add(e->window);
        break;
    }
    case XCB_CIRCULATE_NOTIFY:
    {
        const xcb_circulate_notify_event_t *e = (const void *)event;
        if ((w = find(e->window))) restack(w, e->place == XCB_PLACE_ON_TOP && top != w ? top->id : XCB_NONE);
        break;
    }
    case XCB_PROPERTY_NOTIFY:
    {
        const xcb_property_notify_event_t *e = (const void *)event;
        if (!is_opacity_change(e) || !(w = find(e->window)) || !w->pane) break;
        w->opacity = window_opacity(conn, w->id);
        rearranged = true; /* those above it show it too */
        break;
    }
    case XCB_CONFIGURE_NOTIFY:
        configure((const void *)event);
        break;
    }
}

/* Start ----------------------------------------------------------------------- */

static int unavailable(const char *what)
{
    fprintf(stderr, "blend: %s\n", what);
    return UNAVAILABLE;
}

static const xcb_query_extension_reply_t *extension(xcb_extension_t *id)
{
    const xcb_query_extension_reply_t *r = xcb_get_extension_data(conn, id);
    return r && r->present ? r : NULL;
}

/* Whether another program keeps the pictures of all windows (a compositing manager): X lets
 * only one have a window's alone. */
static bool composed(void)
{
    uint32_t override = 1;
    xcb_window_t w = xcb_generate_id(conn);
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, w, screen->root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT,
                      XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT, &override);
    xcb_generic_error_t *error = xcb_request_check(
        conn, xcb_composite_redirect_window_checked(conn, w, XCB_COMPOSITE_REDIRECT_MANUAL));
    xcb_destroy_window(conn, w);
    free(error);
    return error != NULL;
}

int main(void)
{
    int number;
    conn = xcb_connect(NULL, &number);
    if (xcb_connection_has_error(conn)) return unavailable("cannot connect to the X server");
    xcb_screen_iterator_t s = xcb_setup_roots_iterator(xcb_get_setup(conn));
    while (number--) xcb_screen_next(&s);
    screen = s.data;

    const xcb_query_extension_reply_t *damage = extension(&xcb_damage_id), *shape = extension(&xcb_shape_id);
    if (!damage || !shape || !extension(&xcb_composite_id) || !extension(&xcb_xfixes_id) || !extension(&xcb_render_id))
        return unavailable("the X server lacks Composite, DAMAGE, RENDER, SHAPE or XFIXES");
    damage_event = damage->first_event;
    shape_event = shape->first_event;
    free(xcb_composite_query_version_reply(conn, xcb_composite_query_version(conn, 0, 4), NULL));
    free(xcb_damage_query_version_reply(conn, xcb_damage_query_version(conn, 1, 1), NULL));
    free(xcb_xfixes_query_version_reply(conn, xcb_xfixes_query_version(conn, 5, 0), NULL));
    free(xcb_render_query_version_reply(conn, xcb_render_query_version(conn, 0, 11), NULL));
    formats = xcb_render_query_pict_formats_reply(conn, xcb_render_query_pict_formats(conn), NULL);
    if (!formats || !visual_format(formats, screen->root_visual))
        return unavailable("no picture format for the screen");
    if (composed()) return unavailable("another program already composes the screen");

    /* The windows, and every change from here on */
    uint32_t events = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_grab_server(conn);
    xcb_change_window_attributes(conn, screen->root, XCB_CW_EVENT_MASK, &events);
    xcb_query_tree_reply_t *t = xcb_query_tree_reply(conn, xcb_query_tree(conn, screen->root), NULL);
    for (int i = 0; t && i < xcb_query_tree_children_length(t); i++) add(xcb_query_tree_children(t)[i]);
    free(t);
    xcb_ungrab_server(conn);

    for (;;)
    {
        xcb_generic_event_t *event = xcb_poll_for_event(conn);
        if (!event) /* All that has happened, then one picture of it */
        {
            if (rearranged) arrange();
            for (struct window *w = top; w; w = w->below)
                if (w->pane && w->stale) draw(w);
            xcb_flush(conn);
            if (!(event = xcb_wait_for_event(conn))) break;
        }
        handle(event);
        free(event);
    }
    return 1; /* the X server ended */
}
