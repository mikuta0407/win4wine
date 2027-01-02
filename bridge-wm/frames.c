/* Whole pictures on the monitor (no tearing).
 *
 * Without this X draws straight into the picture that the monitor is showing,
 * so the edges of a moving window are out of line between two parts of the
 * screen. This program lets X keep every window's picture (Composite), puts
 * them together in a picture of its own and has the Present extension show it
 * when the monitor starts a new one.
 *
 * It changes nothing else: windows are opaque, as X draws them, but for those
 * that Windows programs draw with an alpha channel (translucent.h). There are
 * no shadows or effects of its own, and it does not announce a compositing
 * manager (_NET_WM_CM_Sn), so that applications draw as without it. Where it
 * does not run, blend.c shows the translucent windows.
 *
 *   frames
 *
 * The supervisor runs it (session.json "tear_free"). It ends with status 3
 * when something the X server has to offer is missing, or another program
 * already keeps the windows' pictures.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xcb/xcb.h>
#include <xcb/composite.h>
#include <xcb/damage.h>
#include <xcb/present.h>
#include <xcb/render.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

#include "translucent.h"

#define UNAVAILABLE 3
#define BUFFERS 3

struct window
{
    xcb_window_t id;
    struct window *below;           /* the list goes from the top to the bottom */
    int x, y, width, height, border;
    xcb_visualid_t visual;
    uint8_t depth;
    bool mapped, damaged;
    bool translucent;               /* blended with what is under it */
    uint16_t opacity;
    xcb_xfixes_region_t part;       /* a translucent window's that is being drawn */
    struct window *above;           /* the next translucent one over it, while drawing */
    xcb_damage_damage_t damage;
    xcb_pixmap_t pixmap;
    xcb_render_picture_t picture;
    xcb_xfixes_region_t region;     /* its shape, on the screen */
};

struct buffer
{
    xcb_pixmap_t pixmap;
    xcb_render_picture_t picture;
    xcb_xfixes_region_t stale;      /* what changed since it was drawn */
    bool busy;                      /* the X server still shows or reads it */
};

static xcb_connection_t *conn;
static xcb_screen_t *screen;
static xcb_window_t overlay;
static struct window *top;
static struct buffer buffers[BUFFERS];
static xcb_xfixes_region_t work, clip;
static const xcb_render_query_pict_formats_reply_t *formats;
static uint8_t damage_event, shape_event, present_opcode;
static int width, height;
static uint32_t serial;
static xcb_atom_t root_pixmap;       /* _XROOTPMAP_ID: names the picture on the root window */
static xcb_render_picture_t behind; /* that picture; XCB_NONE without one */
static xcb_atom_t cover_atom;        /* _WIN4WINE_COVER, on the session's splash (greeter/splash.c) */
static xcb_window_t cover;          /* drawn above all others, whatever is raised over it meanwhile */
static bool waiting;                /* a picture is on its way to the monitor */
static bool dirty;                  /* something changed since the last one */

static xcb_xfixes_region_t new_region(void)
{
    xcb_xfixes_region_t region = xcb_generate_id(conn);
    xcb_xfixes_create_region(conn, region, 0, NULL);
    return region;
}

/* REGION of the screen has to be drawn again, in every buffer. */
static void changed(xcb_xfixes_region_t region)
{
    for (int i = 0; i < BUFFERS; i++)
        xcb_xfixes_union_region(conn, buffers[i].stale, region, buffers[i].stale);
    dirty = true;
}

static void everything_changed(void)
{
    xcb_rectangle_t all = {0, 0, width, height};
    xcb_xfixes_set_region(conn, work, 1, &all);
    changed(work);
}

/* Windows ------------------------------------------------------------------- */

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

/* Just above the window SIBLING; XCB_NONE: at the bottom. */
static void insert_above(struct window *w, xcb_window_t sibling)
{
    struct window **at = place_of(sibling);
    w->below = *at;
    *at = w;
}

static void drop_pixmap(struct window *w)
{
    if (w->picture) xcb_render_free_picture(conn, w->picture);
    if (w->pixmap) xcb_free_pixmap(conn, w->pixmap);
    w->picture = w->pixmap = XCB_NONE;
}

static void update_region(struct window *w)
{
    xcb_xfixes_destroy_region(conn, w->region);
    w->region = xcb_generate_id(conn);
    xcb_xfixes_create_region_from_window(conn, w->region, w->id, XCB_SHAPE_SK_BOUNDING);
    /* The shape may be larger than the window, which shows only what is inside. */
    xcb_rectangle_t inside = {-w->border, -w->border, w->width + 2 * w->border, w->height + 2 * w->border};
    xcb_xfixes_set_region(conn, work, 1, &inside);
    xcb_xfixes_intersect_region(conn, w->region, work, w->region);
    xcb_xfixes_translate_region(conn, w->region, w->x + w->border, w->y + w->border);
}

static void map(struct window *w)
{
    if (w->mapped) return;
    w->mapped = true;
    if (!cover && w->width >= width && w->height >= height)
    {
        xcb_get_property_reply_t *r = xcb_get_property_reply(
            conn, xcb_get_property(conn, 0, w->id, cover_atom, XCB_GET_PROPERTY_TYPE_ANY, 0, 1), NULL);
        if (r && r->type != XCB_ATOM_NONE) cover = w->id;
        free(r);
    }
    if ((w->translucent = is_translucent(conn, w->id, w->depth)))
    {
        uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_change_window_attributes(conn, w->id, XCB_CW_EVENT_MASK, &events);
        w->opacity = window_opacity(conn, w->id);
    }
    w->damage = xcb_generate_id(conn);
    xcb_damage_create(conn, w->damage, w->id, XCB_DAMAGE_REPORT_LEVEL_NON_EMPTY);
    w->damaged = false;
    update_region(w);
    changed(w->region);
}

static void unmap(struct window *w, bool destroyed)
{
    if (!w->mapped) return;
    w->mapped = false;
    if (w->id == cover) cover = XCB_NONE;
    changed(w->region);
    drop_pixmap(w);
    if (!destroyed) xcb_damage_destroy(conn, w->damage); /* a destroyed window's went with it */
    w->damage = XCB_NONE;
}

static void add(xcb_window_t id)
{
    if (id == overlay || find(id)) return;
    xcb_get_window_attributes_cookie_t ac = xcb_get_window_attributes(conn, id);
    xcb_get_geometry_cookie_t gc = xcb_get_geometry(conn, id);
    xcb_get_window_attributes_reply_t *a = xcb_get_window_attributes_reply(conn, ac, NULL);
    xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(conn, gc, NULL);
    if (a && g && a->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT)
    {
        struct window *w = calloc(1, sizeof(*w));
        if (!w) abort();
        w->id = id;
        w->x = g->x;
        w->y = g->y;
        w->width = g->width;
        w->height = g->height;
        w->border = g->border_width;
        w->visual = a->visual;
        w->depth = g->depth;
        w->region = new_region();
        w->part = new_region();
        xcb_shape_select_input(conn, id, 1);
        w->below = top; /* a new window is on top */
        top = w;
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
    xcb_xfixes_destroy_region(conn, w->region);
    xcb_xfixes_destroy_region(conn, w->part);
    *at = w->below;
    free(w);
}

static void restack(struct window *w, xcb_window_t sibling)
{
    struct window *below = w->below;
    if ((below ? below->id : XCB_NONE) == sibling) return;
    *place_of(w->id) = below;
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
    insert_above(w, sibling);
    if (w->mapped) changed(w->region);
}

static void configure(const xcb_configure_notify_event_t *e)
{
    struct window *w = find(e->window);
    if (!w) return;
    bool resized = e->width != w->width || e->height != w->height || e->border_width != w->border;
    bool moved = e->x != w->x || e->y != w->y;
    if (w->mapped && (moved || resized)) changed(w->region);
    if (w->mapped && moved && !resized) xcb_xfixes_translate_region(conn, w->region, e->x - w->x, e->y - w->y);
    w->x = e->x;
    w->y = e->y;
    w->width = e->width;
    w->height = e->height;
    w->border = e->border_width;
    if (w->mapped && resized)
    {
        drop_pixmap(w); /* X made a new one */
        update_region(w);
    }
    if (w->mapped && (moved || resized)) changed(w->region);
    restack(w, e->above_sibling);
}

/* Pictures ------------------------------------------------------------------- */

/* The picture on the root window: the logon screen's until the session has a window, and
 * the wallpaper when the shell's desktop is gone. X does not give a window's background, so
 * it is the one that _XROOTPMAP_ID names, as for other compositing programs. */
static void read_background(void)
{
    if (behind) xcb_render_free_picture(conn, behind);
    behind = XCB_NONE;
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        conn, xcb_get_property(conn, 0, screen->root, root_pixmap, XCB_ATOM_PIXMAP, 0, 1), NULL);
    if (r && r->format == 32 && xcb_get_property_value_length(r) == 4)
    {
        xcb_pixmap_t pixmap = *(xcb_pixmap_t *)xcb_get_property_value(r);
        /* It may be gone, or not be the screen's */
        xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(conn, xcb_get_geometry(conn, pixmap), NULL);
        if (g && g->depth == screen->root_depth)
        {
            uint32_t repeat = XCB_RENDER_REPEAT_NORMAL;
            behind = xcb_generate_id(conn);
            xcb_render_create_picture(conn, behind, pixmap, visual_format(formats, screen->root_visual),
                                      XCB_RENDER_CP_REPEAT, &repeat);
        }
        free(g);
    }
    free(r);
    everything_changed();
}

static void free_buffers(void)
{
    for (int i = 0; i < BUFFERS; i++)
    {
        if (!buffers[i].pixmap) continue;
        xcb_render_free_picture(conn, buffers[i].picture);
        xcb_free_pixmap(conn, buffers[i].pixmap);
        buffers[i].pixmap = XCB_NONE;
    }
}

static void make_buffers(void)
{
    free_buffers();
    for (int i = 0; i < BUFFERS; i++)
    {
        struct buffer *b = &buffers[i];
        b->pixmap = xcb_generate_id(conn);
        xcb_create_pixmap(conn, screen->root_depth, b->pixmap, screen->root, width, height);
        b->picture = xcb_generate_id(conn);
        xcb_render_create_picture(conn, b->picture, b->pixmap, visual_format(formats, screen->root_visual), 0, NULL);
        if (!b->stale) b->stale = new_region();
        b->busy = false;
    }
    waiting = false;
    everything_changed();
}

static void collect_damage(void)
{
    for (struct window *w = top; w; w = w->below)
    {
        if (!w->mapped || !w->damaged) continue;
        w->damaged = false;
        xcb_damage_subtract(conn, w->damage, XCB_NONE, work);
        xcb_xfixes_translate_region(conn, work, w->x + w->border, w->y + w->border);
        changed(work);
    }
}

static void handle(const xcb_generic_event_t *event);

/* A window has a new picture since its size changed. X gives the newest one, which has
 * another size again when the window is being sized: keep X from going on, and take in
 * what has happened until now, so that the picture and the size belong together. */
static bool hold_server(void)
{
    struct window *w = top;
    xcb_generic_event_t *event;
    while (w && (!w->mapped || w->picture)) w = w->below;
    if (!w) return false;
    xcb_grab_server(conn);
    free(xcb_get_input_focus_reply(conn, xcb_get_input_focus(conn), NULL));
    while ((event = xcb_poll_for_event(conn)))
    {
        handle(event);
        free(event);
    }
    return true;
}

static void name_picture(struct window *w)
{
    if (w->picture) return;
    uint32_t mode = XCB_SUBWINDOW_MODE_INCLUDE_INFERIORS;
    w->pixmap = xcb_generate_id(conn);
    xcb_composite_name_window_pixmap(conn, w->id, w->pixmap);
    w->picture = xcb_generate_id(conn);
    xcb_render_create_picture(conn, w->picture, w->pixmap, visual_format(formats, w->visual),
                              XCB_RENDER_CP_SUBWINDOW_MODE, &mode);
}

/* W into B, where nothing opaque above it is; what it covers is done. */
static void draw_window(struct buffer *b, struct window *w)
{
    name_picture(w);
    xcb_xfixes_intersect_region(conn, b->stale, w->region, clip);
    xcb_xfixes_set_picture_clip_region(conn, b->picture, clip, 0, 0);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, w->picture, XCB_NONE, b->picture, 0, 0, 0, 0, w->x, w->y,
                         w->width + 2 * w->border, w->height + 2 * w->border);
    xcb_xfixes_subtract_region(conn, b->stale, w->region, b->stale);
}

/* Draws what changed into a free buffer and shows it. */
static void show(void)
{
    struct buffer *b = NULL;
    bool held = hold_server();
    for (int i = 0; i < BUFFERS && !b; i++)
        if (!buffers[i].busy) b = &buffers[i];
    if (!b) /* again at the next IdleNotify */
    {
        if (held) xcb_ungrab_server(conn);
        return;
    }
    collect_damage();
    /* From the top to the bottom, the splash before all. A translucent window only takes
     * note of where it shows: it waits for what is under it. */
    struct window *splash = cover ? find(cover) : NULL, *translucent = NULL;
    if (splash) draw_window(b, splash);
    for (struct window *w = top; w; w = w->below)
    {
        if (!w->mapped || w == splash) continue;
        if (!w->translucent)
        {
            draw_window(b, w);
            continue;
        }
        name_picture(w);
        xcb_xfixes_intersect_region(conn, b->stale, w->region, w->part);
        w->above = translucent;
        translucent = w;
    }
    /* Where no window is */
    xcb_render_color_t black = {0, 0, 0, 0xffff};
    xcb_rectangle_t all = {0, 0, width, height};
    xcb_xfixes_set_picture_clip_region(conn, b->picture, b->stale, 0, 0);
    if (behind)
        xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, behind, XCB_NONE, b->picture, 0, 0, 0, 0, 0, 0, width,
                             height);
    else
        xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_SRC, b->picture, black, 1, &all);
    for (; translucent; translucent = translucent->above) /* from the bottom */
    {
        struct window *w = translucent;
        xcb_xfixes_set_picture_clip_region(conn, b->picture, w->part, 0, 0);
        blend_over(conn, w->picture, w->opacity, b->picture, w->x, w->y, w->width + 2 * w->border,
                   w->height + 2 * w->border);
    }
    xcb_xfixes_set_region(conn, b->stale, 0, NULL);
    xcb_present_pixmap(conn, overlay, b->pixmap, ++serial, XCB_NONE, XCB_NONE, 0, 0, XCB_NONE, XCB_NONE, XCB_NONE,
                       XCB_PRESENT_OPTION_NONE, 0, 0, 0, 0, NULL);
    if (held) xcb_ungrab_server(conn);
    b->busy = true;
    waiting = true;
    dirty = false;
}

/* Events --------------------------------------------------------------------- */

static void present_event(const xcb_ge_generic_event_t *e)
{
    if (e->event_type == XCB_PRESENT_COMPLETE_NOTIFY)
    {
        const xcb_present_complete_notify_event_t *c = (const void *)e;
        if (c->kind == XCB_PRESENT_COMPLETE_KIND_PIXMAP && c->serial == serial) waiting = false;
    }
    else if (e->event_type == XCB_PRESENT_IDLE_NOTIFY)
    {
        const xcb_present_idle_notify_event_t *i = (const void *)e;
        for (int n = 0; n < BUFFERS; n++)
            if (buffers[n].pixmap == i->pixmap) buffers[n].busy = false;
    }
}

static void handle(const xcb_generic_event_t *event)
{
    uint8_t type = event->response_type & 0x7f;
    struct window *w;
    if (type == damage_event + XCB_DAMAGE_NOTIFY)
    {
        const xcb_damage_notify_event_t *e = (const void *)event;
        if ((w = find(e->drawable)) && w->mapped && w->damage == e->damage) w->damaged = dirty = true;
        return;
    }
    if (type == shape_event + XCB_SHAPE_NOTIFY)
    {
        const xcb_shape_notify_event_t *e = (const void *)event;
        if (e->shape_kind != XCB_SHAPE_SK_BOUNDING || !(w = find(e->affected_window)) || !w->mapped) return;
        changed(w->region);
        update_region(w);
        changed(w->region);
        return;
    }
    switch (type)
    {
    case XCB_GE_GENERIC:
        if (((const xcb_ge_generic_event_t *)event)->extension == present_opcode) present_event((const void *)event);
        break;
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
        if (e->window == screen->root && e->atom == root_pixmap) read_background();
        else if (is_opacity_change(e) && (w = find(e->window)) && w->mapped)
        {
            w->opacity = window_opacity(conn, w->id);
            changed(w->region);
        }
        break;
    }
    case XCB_CONFIGURE_NOTIFY:
    {
        const xcb_configure_notify_event_t *e = (const void *)event;
        if (e->window != screen->root)
            configure(e);
        else if (e->width != width || e->height != height)
        {
            uint32_t size[] = {e->width, e->height};
            width = e->width;
            height = e->height;
            xcb_configure_window(conn, overlay, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, size);
            make_buffers();
        }
        break;
    }
    }
}

/* Start ---------------------------------------------------------------------- */

static int unavailable(const char *what)
{
    fprintf(stderr, "frames: %s\n", what);
    return UNAVAILABLE;
}

static const xcb_query_extension_reply_t *extension(xcb_extension_t *id)
{
    const xcb_query_extension_reply_t *r = xcb_get_extension_data(conn, id);
    return r && r->present ? r : NULL;
}

int main(void)
{
    int number;
    conn = xcb_connect(NULL, &number);
    if (xcb_connection_has_error(conn)) return unavailable("cannot connect to the X server");
    xcb_screen_iterator_t s = xcb_setup_roots_iterator(xcb_get_setup(conn));
    while (number--) xcb_screen_next(&s);
    screen = s.data;
    width = screen->width_in_pixels;
    height = screen->height_in_pixels;

    const xcb_query_extension_reply_t *damage = extension(&xcb_damage_id), *shape = extension(&xcb_shape_id),
                                      *present = extension(&xcb_present_id);
    if (!damage || !shape || !present || !extension(&xcb_composite_id) || !extension(&xcb_xfixes_id) ||
        !extension(&xcb_render_id))
        return unavailable("the X server lacks Composite, DAMAGE, Present, RENDER, SHAPE or XFIXES");
    damage_event = damage->first_event;
    shape_event = shape->first_event;
    present_opcode = present->major_opcode;
    free(xcb_composite_query_version_reply(conn, xcb_composite_query_version(conn, 0, 4), NULL));
    free(xcb_damage_query_version_reply(conn, xcb_damage_query_version(conn, 1, 1), NULL));
    free(xcb_xfixes_query_version_reply(conn, xcb_xfixes_query_version(conn, 5, 0), NULL));
    free(xcb_present_query_version_reply(conn, xcb_present_query_version(conn, 1, 0), NULL));
    free(xcb_render_query_version_reply(conn, xcb_render_query_version(conn, 0, 11), NULL));
    formats = xcb_render_query_pict_formats_reply(conn, xcb_render_query_pict_formats(conn), NULL);
    if (!formats || !visual_format(formats, screen->root_visual))
        return unavailable("no picture format for the screen");

    /* First: it keeps what the screen shows until there is a picture of this program's.
     * Without it the windows would go for a moment, as the next request takes them off. */
    xcb_composite_get_overlay_window_reply_t *o =
        xcb_composite_get_overlay_window_reply(conn, xcb_composite_get_overlay_window(conn, screen->root), NULL);
    if (!o) return unavailable("no overlay window");
    overlay = o->overlay_win;
    free(o);
    /* Only one program can do this. */
    xcb_generic_error_t *error = xcb_request_check(conn, xcb_composite_redirect_subwindows_checked(
        conn, screen->root, XCB_COMPOSITE_REDIRECT_MANUAL));
    if (error) return unavailable("another program already composes the screen");
    work = new_region();
    clip = new_region();
    /* The mouse goes through the overlay to the windows. */
    xcb_xfixes_set_window_shape_region(conn, overlay, XCB_SHAPE_SK_INPUT, 0, 0, work);
    xcb_present_select_input(conn, xcb_generate_id(conn), overlay,
                             XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);

    /* The windows, and every change from here on */
    uint32_t events =
        XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_intern_atom_reply_t *a =
        xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, strlen("_XROOTPMAP_ID"), "_XROOTPMAP_ID"), NULL);
    if (a) root_pixmap = a->atom;
    free(a);
    a = xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, strlen("_WIN4WINE_COVER"), "_WIN4WINE_COVER"), NULL);
    if (a) cover_atom = a->atom;
    free(a);
    xcb_grab_server(conn);
    xcb_change_window_attributes(conn, screen->root, XCB_CW_EVENT_MASK, &events);
    xcb_query_tree_reply_t *t = xcb_query_tree_reply(conn, xcb_query_tree(conn, screen->root), NULL);
    make_buffers();
    read_background();
    for (int i = 0; t && i < xcb_query_tree_children_length(t); i++) add(xcb_query_tree_children(t)[i]);
    free(t);
    xcb_ungrab_server(conn);
    xcb_flush(conn);

    for (;;)
    {
        xcb_generic_event_t *event = NULL;
        /* All that has happened, then one picture of it */
        if (!(event = xcb_poll_for_event(conn)))
        {
            if (dirty && !waiting) show();
            xcb_flush(conn);
            if (!(event = xcb_wait_for_event(conn))) break;
        }
        handle(event);
        free(event);
    }
    return 1; /* the X server ended */
}
