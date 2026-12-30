/* Whole pictures on the monitor (no tearing), with optional Windows 7 Aero glass.
 *
 * Without this X draws straight into the picture that the monitor is showing,
 * so the edges of a moving window are out of line between two parts of the
 * screen. This program lets X keep every window's picture (Composite), puts
 * them together in a picture of its own and has the Present extension show it
 * when the monitor starts a new one.
 *
 * By default it changes nothing else: windows are opaque, as X draws them,
 * there are no shadows or effects, and it does not announce a compositing
 * manager (_NET_WM_CM_Sn), so that applications draw as without it.
 *
 * With --aero [--prefix DIR] (win7-session.json "aero_glass"), it reads each
 * window's DWM glass region published by Wine's dwmapi/winex11/uxtheme
 * (_WIN4WINE_DWM_BLUR and _WIN4WINE_DWM_MARGINS) and live DWM colorization
 * (_WIN4WINE_DWM_COLOR on root or PREFIX/user.reg), applies GPU-accelerated
 * XRender frosted-glass blur, colorization tint, diagonal glass reflection, and
 * soft drop shadows behind those exact glass regions, and composites the
 * window's native 32-bit ARGB pixels directly with OP_OVER (and non-glass
 * opaque client interiors with OP_SRC).
 *
 *   frames [--aero [--ipc DIR] [--prefix DIR]]
 *
 * The supervisor runs it (session.json "tear_free" / "aero_glass"). It ends
 * with status 3 when something the X server has to offer is missing, or
 * another program already keeps the windows' pictures.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/composite.h>
#include <xcb/damage.h>
#include <xcb/present.h>
#include <xcb/render.h>
#include <xcb/shape.h>
#include <xcb/xfixes.h>

#define UNAVAILABLE 3
#define BUFFERS 3

struct window
{
    xcb_window_t id;
    struct window *below;           /* the list goes from the top to the bottom */
    int x, y, width, height, border;
    int sx, sy, sw, sh;             /* screen-space bounding box of shaped region */
    uint8_t depth;
    xcb_visualid_t visual;
    bool mapped, damaged;
    xcb_damage_damage_t damage;
    xcb_pixmap_t pixmap;
    xcb_render_picture_t picture;
    xcb_xfixes_region_t region;     /* its shape, on the screen */
    /* Native Wine DWM glass properties (read from X11 window properties) */
    bool is_layered;
    bool is_desktop;
    bool is_progman;                /* the wallpaper window itself (WorkerW holds icons) */
    bool is_taskbar;
    bool is_startmenu;
    bool is_tasklist;               /* TaskListOverlayWnd / TaskListThumbnailWnd */
    bool is_cabinet;                /* CabinetWClass (Explorer / Control Panel) */
    int blur_enable;                /* 0=off, 1=full window, 2=rect */
    int blur_l, blur_t, blur_r, blur_b;
    bool has_margins;
    int nc_l, nc_r, nc_t, nc_b;
    int ext_l, ext_r, ext_t, ext_b;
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
static bool waiting;                /* a picture is on its way to the monitor */
static bool dirty;                  /* something changed since the last one */

/* Aero glass state (active only with --aero) */
static bool aero_mode;
static const char *prefix_dir;
static int inotify_fd = -1;
static int prefix_watch = -1;
static xcb_window_t active_window = XCB_NONE;

static xcb_atom_t atom_dwm_blur = XCB_NONE;
static xcb_atom_t atom_dwm_margins = XCB_NONE;
static xcb_atom_t atom_dwm_color = XCB_NONE;
static xcb_atom_t atom_layered = XCB_NONE;
static xcb_atom_t atom_class = XCB_NONE;
static xcb_atom_t atom_net_active = XCB_NONE;

/* Live Windows 7 DWM colorization (defaults to Windows 7 Aero Sky #74B8FC) */
static uint8_t dwm_r = 0x74, dwm_g = 0xB8, dwm_b = 0xFC;
static int dwm_balance = 45;
static int dwm_opaque = 0;

/* GPU-accelerated XRender Aero scratch surfaces */
static xcb_render_pictformat_t fmt_argb32 = XCB_NONE;
static xcb_pixmap_t blur_half_pm, blur_qtr_pm, blur_ping_pm, sheen_pm;
static xcb_render_picture_t blur_half_pic, blur_qtr_pic, blur_ping_pic, sheen_pic;

static xcb_atom_t intern_atom(const char *name)
{
    xcb_intern_atom_reply_t *r =
        xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, (uint16_t)strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_NONE;
    free(r);
    return a;
}

static xcb_render_pictformat_t visual_format(xcb_visualid_t visual)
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

static xcb_render_pictformat_t find_argb32_format(void)
{
    xcb_render_pictforminfo_iterator_t it = xcb_render_query_pict_formats_formats_iterator(formats);
    for (; it.rem; xcb_render_pictforminfo_next(&it))
    {
        const xcb_render_pictforminfo_t *f = it.data;
        if (f->type == XCB_RENDER_PICT_TYPE_DIRECT && f->depth == 32 &&
            f->direct.alpha_mask == 0xff && f->direct.red_mask == 0xff &&
            f->direct.green_mask == 0xff && f->direct.blue_mask == 0xff &&
            f->direct.alpha_shift == 24 && f->direct.red_shift == 16 &&
            f->direct.green_shift == 8 && f->direct.blue_shift == 0)
            return f->id;
    }
    return XCB_NONE;
}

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
    xcb_rectangle_t all = {0, 0, (uint16_t)width, (uint16_t)height};
    xcb_xfixes_set_region(conn, work, 1, &all);
    changed(work);
}

/* X11 DWM property reading --------------------------------------------------- */

static void reload_active_window(void)
{
    if (!atom_net_active) return;
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        conn, xcb_get_property(conn, 0, screen->root, atom_net_active, XCB_ATOM_WINDOW, 0, 1), NULL);
    xcb_window_t next = XCB_NONE;
    if (r && r->format == 32 && xcb_get_property_value_length(r) >= 4)
        next = *(const xcb_window_t *)xcb_get_property_value(r);
    free(r);
    if (next != active_window)
    {
        active_window = next;
        everything_changed();
    }
}

static void reload_root_dwm_color(void)
{
    if (!atom_dwm_color) return;
    xcb_get_property_reply_t *r = xcb_get_property_reply(
        conn, xcb_get_property(conn, 0, screen->root, atom_dwm_color, XCB_ATOM_CARDINAL, 0, 3), NULL);
    if (r && r->format == 32 && xcb_get_property_value_length(r) >= 12)
    {
        const uint32_t *v = (const uint32_t *)xcb_get_property_value(r);
        dwm_r = (uint8_t)((v[0] >> 16) & 0xff);
        dwm_g = (uint8_t)((v[0] >> 8) & 0xff);
        dwm_b = (uint8_t)(v[0] & 0xff);
        dwm_balance = (int)(v[1] > 100 ? 100 : v[1]);
        dwm_opaque = v[2] ? 1 : 0;
        everything_changed();
    }
    free(r);
}

static void reload_dwm_color_from_reg(void)
{
    if (!prefix_dir) return;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/user.reg", prefix_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    bool in_dwm = false;
    while (fgets(line, sizeof(line), f))
    {
        if (line[0] == '[')
        {
            in_dwm = (strstr(line, "Software\\\\Microsoft\\\\Windows\\\\DWM]") != NULL);
            continue;
        }
        if (!in_dwm) continue;
        unsigned long val = 0;
        if (sscanf(line, "\"ColorizationColor\"=dword:%lx", &val) == 1)
        {
            dwm_r = (uint8_t)((val >> 16) & 0xff);
            dwm_g = (uint8_t)((val >> 8) & 0xff);
            dwm_b = (uint8_t)(val & 0xff);
        }
        else if (sscanf(line, "\"ColorizationColorBalance\"=dword:%lx", &val) == 1)
            dwm_balance = (int)(val > 100 ? 100 : val);
        else if (sscanf(line, "\"ColorizationOpaqueBlend\"=dword:%lx", &val) == 1)
            dwm_opaque = val ? 1 : 0;
    }
    fclose(f);
    everything_changed();
}

static void read_window_props(struct window *w)
{
    if (!aero_mode) return;
    xcb_get_property_cookie_t c_blur = xcb_get_property(conn, 0, w->id, atom_dwm_blur, XCB_ATOM_CARDINAL, 0, 5);
    xcb_get_property_cookie_t c_marg = xcb_get_property(conn, 0, w->id, atom_dwm_margins, XCB_ATOM_CARDINAL, 0, 8);
    xcb_get_property_cookie_t c_lay  = xcb_get_property(conn, 0, w->id, atom_layered, XCB_ATOM_CARDINAL, 0, 1);
    xcb_get_property_cookie_t c_cls  = xcb_get_property(conn, 0, w->id, atom_class, XCB_ATOM_STRING, 0, 64);

    xcb_get_property_reply_t *r_blur = xcb_get_property_reply(conn, c_blur, NULL);
    xcb_get_property_reply_t *r_marg = xcb_get_property_reply(conn, c_marg, NULL);
    xcb_get_property_reply_t *r_lay  = xcb_get_property_reply(conn, c_lay, NULL);
    xcb_get_property_reply_t *r_cls  = xcb_get_property_reply(conn, c_cls, NULL);

    w->blur_enable = 0;
    w->blur_l = w->blur_t = w->blur_r = w->blur_b = 0;
    if (r_blur && r_blur->format == 32 && xcb_get_property_value_length(r_blur) >= 20)
    {
        const int32_t *v = (const int32_t *)xcb_get_property_value(r_blur);
        w->blur_enable = v[0];
        w->blur_l = v[1];
        w->blur_t = v[2];
        w->blur_r = v[3];
        w->blur_b = v[4];
    }

    w->has_margins = false;
    w->nc_l = w->nc_r = w->nc_t = w->nc_b = 0;
    w->ext_l = w->ext_r = w->ext_t = w->ext_b = 0;
    if (r_marg && r_marg->format == 32 && xcb_get_property_value_length(r_marg) >= 32)
    {
        const int32_t *v = (const int32_t *)xcb_get_property_value(r_marg);
        w->nc_l = v[0]; w->nc_r = v[1]; w->nc_t = v[2]; w->nc_b = v[3];
        w->ext_l = v[4]; w->ext_r = v[5]; w->ext_t = v[6]; w->ext_b = v[7];
        w->has_margins = (w->nc_l > 0 || w->nc_r > 0 || w->nc_t > 0 || w->nc_b > 0 ||
                          w->ext_l != 0 || w->ext_r != 0 || w->ext_t != 0 || w->ext_b != 0);
    }

    w->is_layered = (r_lay && r_lay->format == 32 && xcb_get_property_value_length(r_lay) >= 4 &&
                     *(const uint32_t *)xcb_get_property_value(r_lay) != 0);

    w->is_desktop = w->is_taskbar = w->is_startmenu = w->is_progman = w->is_tasklist = w->is_cabinet = false;
    if (r_cls && r_cls->format == 8)
    {
        int len = xcb_get_property_value_length(r_cls);
        char cls[128];
        if (len > (int)sizeof(cls) - 1) len = (int)sizeof(cls) - 1;
        memcpy(cls, xcb_get_property_value(r_cls), (size_t)len);
        cls[len] = 0;
        if (!strcmp(cls, "Progman") || !strcmp(cls, "WorkerW"))
        {
            w->is_desktop = true;
            w->is_progman = !strcmp(cls, "Progman");
        }
        else if (!strcmp(cls, "Shell_TrayWnd")) w->is_taskbar = true;
        else if (!strcmp(cls, "DV2ControlHost")) w->is_startmenu = true;
        else if (!strcmp(cls, "TaskListOverlayWnd") || !strcmp(cls, "TaskListThumbnailWnd"))
            w->is_tasklist = true;
        else if (!strcmp(cls, "CabinetWClass")) w->is_cabinet = true;
    }

    free(r_blur);
    free(r_marg);
    free(r_lay);
    free(r_cls);
}

/* Aero GPU scratch resources ------------------------------------------------- */

static void free_aero_resources(void)
{
    if (blur_half_pic) xcb_render_free_picture(conn, blur_half_pic);
    if (blur_half_pm) xcb_free_pixmap(conn, blur_half_pm);
    if (blur_qtr_pic) xcb_render_free_picture(conn, blur_qtr_pic);
    if (blur_qtr_pm) xcb_free_pixmap(conn, blur_qtr_pm);
    if (blur_ping_pic) xcb_render_free_picture(conn, blur_ping_pic);
    if (blur_ping_pm) xcb_free_pixmap(conn, blur_ping_pm);
    if (sheen_pic) xcb_render_free_picture(conn, sheen_pic);
    if (sheen_pm) xcb_free_pixmap(conn, sheen_pm);
    blur_half_pic = blur_qtr_pic = blur_ping_pic = sheen_pic = XCB_NONE;
    blur_half_pm = blur_qtr_pm = blur_ping_pm = sheen_pm = XCB_NONE;
}

static void set_bilinear(xcb_render_picture_t pic)
{
    xcb_render_set_picture_filter(conn, pic, 8, "bilinear", 0, NULL);
}

static void set_scale_transform(xcb_render_picture_t pic, double sx, double sy, double tx, double ty)
{
    xcb_render_transform_t m = {
        (xcb_render_fixed_t)(sx * 65536.0), 0, (xcb_render_fixed_t)(tx * 65536.0),
        0, (xcb_render_fixed_t)(sy * 65536.0), (xcb_render_fixed_t)(ty * 65536.0),
        0, 0, 1 << 16,
    };
    xcb_render_set_picture_transform(conn, pic, m);
}

static void upload_argb32(xcb_pixmap_t pm, int w, int h, const uint32_t *px)
{
    xcb_gcontext_t gc = xcb_generate_id(conn);
    xcb_create_gc(conn, gc, pm, 0, NULL);
    int strip = 32;
    for (int y = 0; y < h; y += strip)
    {
        int rows = (y + strip <= h) ? strip : (h - y);
        xcb_put_image(conn, XCB_IMAGE_FORMAT_Z_PIXMAP, pm, gc,
                      (uint16_t)w, (uint16_t)rows, 0, (int16_t)y, 0, 32,
                      (uint32_t)((size_t)w * (size_t)rows * 4),
                      (const uint8_t *)(px + (size_t)y * (size_t)w));
    }
    xcb_free_gc(conn, gc);
}

/* Pre-render wide, soft screen-space Windows 7 Aero diagonal glass reflections. */
static void build_sheen(void)
{
    if (!fmt_argb32 || width <= 0 || height <= 0) return;
    sheen_pm = xcb_generate_id(conn);
    xcb_create_pixmap(conn, 32, sheen_pm, screen->root, (uint16_t)width, (uint16_t)height);
    sheen_pic = xcb_generate_id(conn);
    xcb_render_create_picture(conn, sheen_pic, sheen_pm, fmt_argb32, 0, NULL);

    uint32_t *px = calloc((size_t)width * (size_t)height, sizeof(uint32_t));
    if (!px) return;
    int span = (width > 640 ? width : 640) * 115 / 100;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            int pos = (x * 100 + y * 62) / 100;
            int u = ((pos % span) + span) % span;
            u = (u * 1000) / span;
            int a = 0;
            int d1 = abs(u - 240);
            if (d1 < 110)
            {
                int t = 110 - d1;
                a += (t * t * 22) / (110 * 110);
            }
            int d2 = abs(u - 410);
            if (d2 < 36)
            {
                int t = 36 - d2;
                a += (t * t * 16) / (36 * 36);
            }
            int d3 = abs(u - 740);
            if (d3 < 90)
            {
                int t = 90 - d3;
                a += (t * t * 14) / (90 * 90);
            }
            if (a > 32) a = 32;
            if (a > 0)
            {
                uint32_t c = (uint32_t)a;
                px[(size_t)y * (size_t)width + (size_t)x] = (c << 24) | (c << 16) | (c << 8) | c;
            }
        }
    }
    upload_argb32(sheen_pm, width, height, px);
    free(px);
}

static void make_aero_resources(void)
{
    if (!aero_mode) return;
    free_aero_resources();
    int hw = (width + 1) / 2, hh = (height + 1) / 2;
    int qw = (hw + 1) / 2, qh = (hh + 1) / 2;
    if (hw < 1) hw = 1;
    if (hh < 1) hh = 1;
    if (qw < 1) qw = 1;
    if (qh < 1) qh = 1;
    xcb_render_pictformat_t root_fmt = visual_format(screen->root_visual);
    uint32_t repeat_pad = XCB_RENDER_REPEAT_PAD;

    blur_half_pm = xcb_generate_id(conn);
    xcb_create_pixmap(conn, screen->root_depth, blur_half_pm, screen->root, (uint16_t)hw, (uint16_t)hh);
    blur_half_pic = xcb_generate_id(conn);
    xcb_render_create_picture(conn, blur_half_pic, blur_half_pm, root_fmt, XCB_RENDER_CP_REPEAT, &repeat_pad);
    set_bilinear(blur_half_pic);

    blur_qtr_pm = xcb_generate_id(conn);
    xcb_create_pixmap(conn, screen->root_depth, blur_qtr_pm, screen->root, (uint16_t)qw, (uint16_t)qh);
    blur_qtr_pic = xcb_generate_id(conn);
    xcb_render_create_picture(conn, blur_qtr_pic, blur_qtr_pm, root_fmt, XCB_RENDER_CP_REPEAT, &repeat_pad);
    set_bilinear(blur_qtr_pic);

    blur_ping_pm = xcb_generate_id(conn);
    xcb_create_pixmap(conn, screen->root_depth, blur_ping_pm, screen->root, (uint16_t)qw, (uint16_t)qh);
    blur_ping_pic = xcb_generate_id(conn);
    xcb_render_create_picture(conn, blur_ping_pic, blur_ping_pm, root_fmt, XCB_RENDER_CP_REPEAT, &repeat_pad);
    set_bilinear(blur_ping_pic);

    build_sheen();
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
    xcb_rectangle_t inside = {(int16_t)(-w->border), (int16_t)(-w->border),
                              (uint16_t)(w->width + 2 * w->border), (uint16_t)(w->height + 2 * w->border)};
    xcb_xfixes_set_region(conn, work, 1, &inside);
    xcb_xfixes_intersect_region(conn, w->region, work, w->region);
    xcb_xfixes_translate_region(conn, w->region, (int16_t)(w->x + w->border), (int16_t)(w->y + w->border));
    w->sx = w->x;
    w->sy = w->y;
    w->sw = w->width + 2 * w->border;
    w->sh = w->height + 2 * w->border;
    if (aero_mode)
    {
        xcb_xfixes_fetch_region_reply_t *fr =
            xcb_xfixes_fetch_region_reply(conn, xcb_xfixes_fetch_region(conn, w->region), NULL);
        if (fr)
        {
            if (fr->extents.width > 0 && fr->extents.height > 0)
            {
                w->sx = fr->extents.x;
                w->sy = fr->extents.y;
                w->sw = fr->extents.width;
                w->sh = fr->extents.height;
            }
            free(fr);
        }
    }
}

static void map(struct window *w)
{
    if (w->mapped) return;
    w->mapped = true;
    w->damage = xcb_generate_id(conn);
    xcb_damage_create(conn, w->damage, w->id, XCB_DAMAGE_REPORT_LEVEL_NON_EMPTY);
    w->damaged = false;
    read_window_props(w);
    update_region(w);
    changed(w->region);
}

static void unmap(struct window *w, bool destroyed)
{
    if (!w->mapped) return;
    w->mapped = false;
    changed(w->region);
    drop_pixmap(w);
    if (!destroyed) xcb_damage_destroy(conn, w->damage);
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
        w->depth = g->depth;
        w->visual = a->visual;
        w->region = new_region();
        xcb_shape_select_input(conn, id, 1);
        if (aero_mode)
        {
            uint32_t ev = XCB_EVENT_MASK_PROPERTY_CHANGE;
            xcb_change_window_attributes(conn, id, XCB_CW_EVENT_MASK, &ev);
            read_window_props(w);
        }
        w->below = top;
        top = w;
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
    if (w->mapped && moved && !resized)
    {
        int dx = e->x - w->x, dy = e->y - w->y;
        xcb_xfixes_translate_region(conn, w->region, (int16_t)dx, (int16_t)dy);
        w->sx += dx;
        w->sy += dy;
    }
    w->x = e->x;
    w->y = e->y;
    w->width = e->width;
    w->height = e->height;
    w->border = e->border_width;
    if (w->mapped && resized)
    {
        drop_pixmap(w);
        update_region(w);
    }
    if (w->mapped && (moved || resized)) changed(w->region);
    restack(w, e->above_sibling);
}

/* Pictures ------------------------------------------------------------------- */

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
        xcb_create_pixmap(conn, screen->root_depth, b->pixmap, screen->root, (uint16_t)width, (uint16_t)height);
        b->picture = xcb_generate_id(conn);
        uint32_t pad = XCB_RENDER_REPEAT_PAD;
        xcb_render_create_picture(conn, b->picture, b->pixmap, visual_format(screen->root_visual),
                                  aero_mode ? XCB_RENDER_CP_REPEAT : 0, aero_mode ? &pad : NULL);
        if (aero_mode) set_bilinear(b->picture);
        if (!b->stale) b->stale = new_region();
        b->busy = false;
    }
    make_aero_resources();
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
        xcb_xfixes_translate_region(conn, work, (int16_t)(w->x + w->border), (int16_t)(w->y + w->border));
        changed(work);
    }
}

static void handle(const xcb_generic_event_t *event);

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

static void ensure_picture(struct window *w)
{
    if (w->picture) return;
    uint32_t mode = XCB_SUBWINDOW_MODE_INCLUDE_INFERIORS;
    w->pixmap = xcb_generate_id(conn);
    xcb_composite_name_window_pixmap(conn, w->id, w->pixmap);
    w->picture = xcb_generate_id(conn);
    xcb_render_create_picture(conn, w->picture, w->pixmap, visual_format(w->visual),
                              XCB_RENDER_CP_SUBWINDOW_MODE, &mode);
}

/* Aero Glass GPU rendering --------------------------------------------------- */

static void draw_shadow(xcb_render_picture_t dst, int x, int y, int w, int h)
{
    if (w >= width && h >= height - 48) return;
    /* Smooth 10-ring feathered drop shadow (avoids visible boxy steps) */
    static const struct { int pad; int dy; uint16_t a; } rings[] = {
        {13, 4, 0x0280}, {11, 4, 0x0380}, {9, 3, 0x0480}, {8, 3, 0x0580},
        {7, 2, 0x0680},  {6, 2, 0x0780},  {5, 2, 0x0880}, {4, 1, 0x0980},
        {3, 1, 0x0a80},  {2, 1, 0x0b80},
    };
    xcb_xfixes_set_picture_clip_region(conn, dst, XCB_NONE, 0, 0);
    for (size_t i = 0; i < sizeof(rings) / sizeof(rings[0]); i++)
    {
        xcb_render_color_t c = {0, 0, 0, rings[i].a};
        xcb_rectangle_t r = {
            (int16_t)(x - rings[i].pad), (int16_t)(y - rings[i].pad + rings[i].dy),
            (uint16_t)(w + 2 * rings[i].pad), (uint16_t)(h + 2 * rings[i].pad),
        };
        xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, dst, c, 1, &r);
    }
}

/* GPU-accelerated dual-scale Kawase frosted glass blur + live DWM colorization
 * + subtle screen-space Aero diagonal reflections, clipped to (r INTERSECT win_region). */
static void apply_aero_glass(xcb_render_picture_t dst, xcb_xfixes_region_t win_region,
                             const xcb_rectangle_t *r, bool active, bool dark_depth)
{
    if (!r || r->width == 0 || r->height == 0 || !blur_half_pic || !blur_qtr_pic || !blur_ping_pic)
        return;

    int x1 = r->x < 0 ? 0 : r->x;
    int y1 = r->y < 0 ? 0 : r->y;
    int x2 = (r->x + r->width) > width ? width : (r->x + r->width);
    int y2 = (r->y + r->height) > height ? height : (r->y + r->height);
    if (x2 <= x1 || y2 <= y1) return;

    int sx1 = x1 > 12 ? x1 - 12 : 0, sy1 = y1 > 12 ? y1 - 12 : 0;
    int sx2 = x2 + 12 < width ? x2 + 12 : width;
    int sy2 = y2 + 12 < height ? y2 + 12 : height;

    int hx1 = sx1 / 2, hy1 = sy1 / 2, hw = (sx2 - sx1 + 3) / 2, hh = (sy2 - sy1 + 3) / 2;
    int qx1 = hx1 / 2, qy1 = hy1 / 2, qw = (hw + 3) / 2, qh = (hh + 3) / 2;
    if (hw < 1) hw = 1;
    if (hh < 1) hh = 1;
    if (qw < 1) qw = 1;
    if (qh < 1) qh = 1;

    /* Pass 1: 2x bilinear downsample dst -> blur_half */
    xcb_xfixes_set_picture_clip_region(conn, dst, XCB_NONE, 0, 0);
    set_scale_transform(dst, 2.0, 2.0, 0.0, 0.0);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, dst, XCB_NONE, blur_half_pic,
                         (int16_t)hx1, (int16_t)hy1, 0, 0, (int16_t)hx1, (int16_t)hy1, (uint16_t)hw, (uint16_t)hh);
    set_scale_transform(dst, 1.0, 1.0, 0.0, 0.0);

    /* Pass 2: 2x bilinear downsample blur_half -> blur_qtr (4x total) */
    set_scale_transform(blur_half_pic, 2.0, 2.0, 0.0, 0.0);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, blur_half_pic, XCB_NONE, blur_qtr_pic,
                         (int16_t)qx1, (int16_t)qy1, 0, 0, (int16_t)qx1, (int16_t)qy1, (uint16_t)qw, (uint16_t)qh);
    set_scale_transform(blur_half_pic, 1.0, 1.0, 0.0, 0.0);

    /* Pass 3: Dual-axis Kawase micro-offset ping-pong for frosted glass */
    set_scale_transform(blur_qtr_pic, 1.0, 1.0, 0.60, 0.60);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, blur_qtr_pic, XCB_NONE, blur_ping_pic,
                         (int16_t)qx1, (int16_t)qy1, 0, 0, (int16_t)qx1, (int16_t)qy1, (uint16_t)qw, (uint16_t)qh);
    set_scale_transform(blur_ping_pic, 1.0, 1.0, -0.60, 0.60);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, blur_ping_pic, XCB_NONE, blur_qtr_pic,
                         (int16_t)qx1, (int16_t)qy1, 0, 0, (int16_t)qx1, (int16_t)qy1, (uint16_t)qw, (uint16_t)qh);

    /* Pass 4: Upsample 4x back onto dst clipped strictly to (r INTERSECT win_region) */
    xcb_xfixes_set_region(conn, clip, 1, r);
    if (win_region)
        xcb_xfixes_intersect_region(conn, clip, win_region, clip);
    xcb_xfixes_set_picture_clip_region(conn, dst, clip, 0, 0);
    set_scale_transform(blur_qtr_pic, 0.25, 0.25, 0.0, 0.0);
    xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, blur_qtr_pic, XCB_NONE, dst,
                         (int16_t)x1, (int16_t)y1, 0, 0, (int16_t)x1, (int16_t)y1,
                         (uint16_t)(x2 - x1), (uint16_t)(y2 - y1));
    set_scale_transform(blur_qtr_pic, 1.0, 1.0, 0.0, 0.0);

    /* Pass 5: Subtle dark glass depth on Taskbar / Start Menu for white-text legibility */
    if (dark_depth && !dwm_opaque)
    {
        xcb_render_color_t depth = {0x0400, 0x0800, 0x1000, 0x3800};
        xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, dst, depth, 1, r);
    }

    /* Pass 6: Live Windows 7 DWM Colorization tint (premultiplied) */
    double base_a;
    if (dwm_opaque)
        base_a = active ? 0.86 : 0.68;
    else if (active || dark_depth)
        base_a = 0.22 + (dwm_balance / 100.0) * 0.45;
    else
        base_a = 0.12 + (dwm_balance / 100.0) * 0.22;
    if (base_a > 0.88) base_a = 0.88;
    xcb_render_color_t tint = {
        (uint16_t)((dwm_r * 257.0) * base_a),
        (uint16_t)((dwm_g * 257.0) * base_a),
        (uint16_t)((dwm_b * 257.0) * base_a),
        (uint16_t)(base_a * 65535.0),
    };
    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, dst, tint, 1, r);

    /* Subtle frosted lift on inactive frames */
    if (!active && !dark_depth)
    {
        xcb_render_color_t frost = {0x1c00, 0x2000, 0x2600, 0x2200};
        xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, dst, frost, 1, r);
    }

    /* Pass 7: Screen-space Aero diagonal glass reflection */
    if (sheen_pic)
    {
        xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, sheen_pic, XCB_NONE, dst,
                             (int16_t)x1, (int16_t)y1, 0, 0, (int16_t)x1, (int16_t)y1,
                             (uint16_t)(x2 - x1), (uint16_t)(y2 - y1));
    }
    xcb_xfixes_set_picture_clip_region(conn, dst, XCB_NONE, 0, 0);
}

static void composite_window_rect(xcb_render_picture_t dst, struct window *w,
                                  const xcb_rectangle_t *r, uint8_t op)
{
    if (r->width == 0 || r->height == 0) return;
    xcb_xfixes_set_region(conn, clip, 1, r);
    xcb_xfixes_intersect_region(conn, clip, w->region, clip);
    xcb_xfixes_set_picture_clip_region(conn, dst, clip, 0, 0);
    xcb_render_composite(conn, op, w->picture, XCB_NONE, dst,
                         (int16_t)(r->x - w->x), (int16_t)(r->y - w->y), 0, 0,
                         r->x, r->y, r->width, r->height);
}

static void show_aero(struct buffer *b)
{
    struct window *stack[512];
    int count = 0;
    for (struct window *w = top; w && count < 512; w = w->below)
        if (w->mapped) stack[count++] = w;

    xcb_render_color_t black = {0, 0, 0, 0xffff};
    xcb_rectangle_t all = {0, 0, (uint16_t)width, (uint16_t)height};
    xcb_xfixes_set_picture_clip_region(conn, b->picture, XCB_NONE, 0, 0);
    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_SRC, b->picture, black, 1, &all);

    /* Pass 0: the wallpaper (Progman) always sits at the very bottom, whatever X's stacking says. */
    for (int i = count - 1; i >= 0; i--)
    {
        struct window *w = stack[i];
        if (!w->is_progman) continue;
        ensure_picture(w);
        xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
        xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, w->picture, XCB_NONE, b->picture,
                             0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y,
                             (uint16_t)(w->width + 2 * w->border), (uint16_t)(w->height + 2 * w->border));
    }

    /* Pass 1: 32-bit ARGB desktop overlay layers (WorkerW) only — skip 24-bit transition
     * WorkerW windows whose unpainted pixels are black and would wipe Progman's wallpaper. */
    for (int i = count - 1; i >= 0; i--)
    {
        struct window *w = stack[i];
        if (!w->is_desktop || w->is_progman || w->depth != 32) continue;
        ensure_picture(w);
        xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
        xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER,
                             w->picture, XCB_NONE, b->picture, 0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y,
                             (uint16_t)(w->width + 2 * w->border), (uint16_t)(w->height + 2 * w->border));
    }

    for (int i = count - 1; i >= 0; i--)
    {
        struct window *w = stack[i];
        if (w->is_desktop) continue;
        ensure_picture(w);
        int fw = w->width + 2 * w->border;
        int fh = w->height + 2 * w->border;
        int sw = (w->sw > 0 && w->sw <= fw) ? w->sw : fw;
        int sh = (w->sh > 0 && w->sh <= fh) ? w->sh : fh;
        bool is_active = (w->id == active_window);
        bool sheet_of_glass = w->has_margins &&
                              (w->ext_l < 0 || w->ext_r < 0 || w->ext_t < 0 || w->ext_b < 0);

        if ((w->blur_enable != 0 || sheet_of_glass) && w->depth == 32)
        {
            bool dark = w->is_taskbar || w->is_startmenu;
            if (!w->is_taskbar)
                draw_shadow(b->picture, w->sx, w->sy, sw, sh);

            if (w->blur_enable == 2 && !sheet_of_glass && w->blur_r > w->blur_l && w->blur_b > w->blur_t)
            {
                /* Partial DWM blur-behind region: opaque OP_SRC outside, blurred + OP_OVER inside */
                xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
                xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, w->picture, XCB_NONE, b->picture,
                                     0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)fh);
                xcb_rectangle_t gr = {
                    (int16_t)(w->x + w->blur_l), (int16_t)(w->y + w->blur_t),
                    (uint16_t)(w->blur_r - w->blur_l), (uint16_t)(w->blur_b - w->blur_t),
                };
                apply_aero_glass(b->picture, w->region, &gr, true, dark);
                composite_window_rect(b->picture, w, &gr, XCB_RENDER_PICT_OP_OVER);
            }
            else
            {
                /* Full-window DWM blur-behind or sheet-of-glass */
                xcb_rectangle_t gr = {(int16_t)w->sx, (int16_t)w->sy, (uint16_t)sw, (uint16_t)sh};
                apply_aero_glass(b->picture, w->region, &gr, true, dark);
                xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
                if (w->is_taskbar && fw > 64 && fh <= 96)
                {
                    /* Composite taskbar content up to the 14px Show Desktop peek button so its
                     * opaque GDI fallback fill does not paint a solid grey block over Aero glass. */
                    int sd_w = 14;
                    xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, w->picture, XCB_NONE, b->picture,
                                         0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y,
                                         (uint16_t)(fw - sd_w), (uint16_t)fh);
                    /* Render authentic translucent Windows 7 Aero Glass Show Desktop peek strip */
                    int sx = w->x + fw - sd_w, sy = w->y;
                    xcb_render_color_t sheen = {0x2400, 0x2c00, 0x3400, 0x2400};
                    xcb_render_color_t dark_l = {0x0000, 0x0000, 0x0000, 0x5800};
                    xcb_render_color_t glow_l = {0x6000, 0x6800, 0x7000, 0x6800};
                    xcb_rectangle_t r_body = {(int16_t)(sx + 1), (int16_t)(sy + 1), (uint16_t)(sd_w - 2), (uint16_t)(fh - 2)};
                    xcb_rectangle_t r_div  = {(int16_t)sx, (int16_t)sy, 1, (uint16_t)fh};
                    xcb_rectangle_t r_hi[3] = {
                        {(int16_t)(sx + 1), (int16_t)(sy + 1), 1, (uint16_t)(fh - 2)},
                        {(int16_t)(sx + 1), (int16_t)(sy + 1), (uint16_t)(sd_w - 2), 1},
                        {(int16_t)(sx + sd_w - 1), (int16_t)(sy + 1), 1, (uint16_t)(fh - 2)},
                    };
                    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, b->picture, sheen, 1, &r_body);
                    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, b->picture, dark_l, 1, &r_div);
                    xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, b->picture, glow_l, 3, r_hi);
                }
                else
                {
                    xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, w->picture, XCB_NONE, b->picture,
                                         0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)fh);
                }
            }
        }
        else if (w->has_margins && w->depth == 32)
        {
            int gl = w->nc_l + (w->ext_l > 0 ? w->ext_l : 0);
            int gr_m = w->nc_r + (w->ext_r > 0 ? w->ext_r : 0);
            int ext_t = w->ext_t > 0 ? w->ext_t : ((w->is_cabinet && fh >= 120) ? 35 : 0);
            int gt = w->nc_t + ext_t;
            int gb = w->nc_b + (w->ext_b > 0 ? w->ext_b : 0);

            draw_shadow(b->picture, w->sx, w->sy, sw, sh);

            if (gl + gr_m >= fw || gt + gb >= fh)
            {
                xcb_rectangle_t gr = {(int16_t)w->sx, (int16_t)w->sy, (uint16_t)sw, (uint16_t)sh};
                apply_aero_glass(b->picture, w->region, &gr, is_active, false);
                xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
                xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, w->picture, XCB_NONE, b->picture,
                                     0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)fh);
            }
            else
            {
                xcb_rectangle_t strips[4];
                int n = 0;
                if (gt > 0)
                    strips[n++] = (xcb_rectangle_t){(int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)gt};
                if (gb > 0)
                    strips[n++] = (xcb_rectangle_t){(int16_t)w->x, (int16_t)(w->y + fh - gb), (uint16_t)fw, (uint16_t)gb};
                int mid_h = fh - gt - gb;
                if (mid_h > 0 && gl > 0)
                    strips[n++] = (xcb_rectangle_t){(int16_t)w->x, (int16_t)(w->y + gt), (uint16_t)gl, (uint16_t)mid_h};
                if (mid_h > 0 && gr_m > 0)
                    strips[n++] = (xcb_rectangle_t){(int16_t)(w->x + fw - gr_m), (int16_t)(w->y + gt), (uint16_t)gr_m, (uint16_t)mid_h};

                for (int s = 0; s < n; s++)
                {
                    apply_aero_glass(b->picture, w->region, &strips[s], is_active, false);
                    composite_window_rect(b->picture, w, &strips[s], XCB_RENDER_PICT_OP_OVER);
                }

                /* Opaque client interior: OP_SRC preserves GDI / 3D rendering untouched */
                xcb_rectangle_t cr = {
                    (int16_t)(w->x + gl), (int16_t)(w->y + gt),
                    (uint16_t)(fw - gl - gr_m), (uint16_t)(fh - gt - gb),
                };
                composite_window_rect(b->picture, w, &cr, XCB_RENDER_PICT_OP_SRC);
            }
        }
        else if (w->is_tasklist)
        {
            if (w->depth != 32) continue; /* skip opaque-black 24-bit TaskListThumbnailWnd backing */
            /* TaskListOverlayWnd: render Aero Glass behind the popup and inset past its
             * opaque-black DWM backing margin so it never draws a black box. */
            int pad = (sw > 36 && sh > 36) ? 10 : 0;
            xcb_rectangle_t gr = {
                (int16_t)(w->sx + pad), (int16_t)(w->sy + pad),
                (uint16_t)(sw - 2 * pad), (uint16_t)(sh - 2 * pad),
            };
            draw_shadow(b->picture, gr.x, gr.y, gr.width, gr.height);
            apply_aero_glass(b->picture, w->region, &gr, true, true);
            composite_window_rect(b->picture, w, &gr, XCB_RENDER_PICT_OP_OVER);
            xcb_xfixes_set_picture_clip_region(conn, b->picture, XCB_NONE, 0, 0);
            xcb_render_color_t rim = {0x9000, 0xa800, 0xc000, 0x9000};
            xcb_rectangle_t bdr[4] = {
                {gr.x, gr.y, gr.width, 1},
                {gr.x, (int16_t)(gr.y + gr.height - 1), gr.width, 1},
                {gr.x, gr.y, 1, gr.height},
                {(int16_t)(gr.x + gr.width - 1), gr.y, 1, gr.height},
            };
            xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_OVER, b->picture, rim, 4, bdr);
        }
        else if (w->is_layered && w->depth == 32)
        {
            /* Native 32-bit ARGB layered window (Start Orb, user picture, tooltips, alpha shadows) */
            xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
            xcb_render_composite(conn, XCB_RENDER_PICT_OP_OVER, w->picture, XCB_NONE, b->picture,
                                 0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)fh);
        }
        else
        {
            /* Plain opaque window (Classic theme, borderless popup, fullscreen game) */
            xcb_xfixes_set_picture_clip_region(conn, b->picture, w->region, 0, 0);
            xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, w->picture, XCB_NONE, b->picture,
                                 0, 0, 0, 0, (int16_t)w->x, (int16_t)w->y, (uint16_t)fw, (uint16_t)fh);
        }
    }
    xcb_xfixes_set_picture_clip_region(conn, b->picture, XCB_NONE, 0, 0);
    xcb_xfixes_set_region(conn, b->stale, 0, NULL);
}

/* Draws what changed into a free buffer and shows it. */
static void show(void)
{
    struct buffer *b = NULL;
    bool held = hold_server();
    for (int i = 0; i < BUFFERS && !b; i++)
        if (!buffers[i].busy) b = &buffers[i];
    if (!b)
    {
        if (held) xcb_ungrab_server(conn);
        return;
    }
    collect_damage();
    if (aero_mode)
    {
        show_aero(b);
    }
    else
    {
        /* Original upstream top-to-bottom zero-overhead path */
        for (struct window *w = top; w; w = w->below)
        {
            if (!w->mapped) continue;
            ensure_picture(w);
            xcb_xfixes_intersect_region(conn, b->stale, w->region, clip);
            xcb_xfixes_set_picture_clip_region(conn, b->picture, clip, 0, 0);
            xcb_render_composite(conn, XCB_RENDER_PICT_OP_SRC, w->picture, XCB_NONE, b->picture, 0, 0, 0, 0,
                                 (int16_t)w->x, (int16_t)w->y,
                                 (uint16_t)(w->width + 2 * w->border), (uint16_t)(w->height + 2 * w->border));
            xcb_xfixes_subtract_region(conn, b->stale, w->region, b->stale);
        }
        xcb_render_color_t black = {0, 0, 0, 0xffff};
        xcb_rectangle_t all = {0, 0, (uint16_t)width, (uint16_t)height};
        xcb_xfixes_set_picture_clip_region(conn, b->picture, b->stale, 0, 0);
        xcb_render_fill_rectangles(conn, XCB_RENDER_PICT_OP_SRC, b->picture, black, 1, &all);
        xcb_xfixes_set_region(conn, b->stale, 0, NULL);
    }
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
    case XCB_PROPERTY_NOTIFY:
    {
        if (!aero_mode) break;
        const xcb_property_notify_event_t *e = (const void *)event;
        if (e->window == screen->root)
        {
            if (e->atom == atom_net_active) reload_active_window();
            else if (e->atom == atom_dwm_color) reload_root_dwm_color();
        }
        else if ((w = find(e->window)) &&
                 (e->atom == atom_dwm_blur || e->atom == atom_dwm_margins ||
                  e->atom == atom_layered || e->atom == atom_class))
        {
            read_window_props(w);
            if (w->mapped) changed(w->region);
        }
        break;
    }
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

static void drain_inotify(void)
{
    if (inotify_fd < 0) return;
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    bool want_dwm = false;
    for (;;)
    {
        ssize_t n = read(inotify_fd, buf, sizeof(buf));
        if (n <= 0) break;
        for (char *p = buf; p < buf + n; )
        {
            struct inotify_event *e = (struct inotify_event *)p;
            if (e->len > 0 && e->wd == prefix_watch && !strcmp(e->name, "user.reg"))
                want_dwm = true;
            p += sizeof(*e) + e->len;
        }
    }
    if (want_dwm) reload_dwm_color_from_reg();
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

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--aero")) aero_mode = true;
        else if (!strcmp(argv[i], "--ipc") && i + 1 < argc) i++;
        else if (!strcmp(argv[i], "--prefix") && i + 1 < argc) prefix_dir = argv[++i];
    }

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
    if (!formats || !visual_format(screen->root_visual)) return unavailable("no picture format for the screen");
    fmt_argb32 = find_argb32_format();

    /* Only one program can do this. */
    xcb_generic_error_t *error = xcb_request_check(conn, xcb_composite_redirect_subwindows_checked(
        conn, screen->root, XCB_COMPOSITE_REDIRECT_MANUAL));
    if (error) return unavailable("another program already composes the screen");
    xcb_composite_get_overlay_window_reply_t *o =
        xcb_composite_get_overlay_window_reply(conn, xcb_composite_get_overlay_window(conn, screen->root), NULL);
    if (!o) return unavailable("no overlay window");
    overlay = o->overlay_win;
    free(o);
    work = new_region();
    clip = new_region();
    xcb_xfixes_set_window_shape_region(conn, overlay, XCB_SHAPE_SK_INPUT, 0, 0, work);
    xcb_present_select_input(conn, xcb_generate_id(conn), overlay,
                             XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY | XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY);

    if (aero_mode)
    {
        atom_dwm_blur = intern_atom("_WIN4WINE_DWM_BLUR");
        atom_dwm_margins = intern_atom("_WIN4WINE_DWM_MARGINS");
        atom_dwm_color = intern_atom("_WIN4WINE_DWM_COLOR");
        atom_layered = intern_atom("_WIN4WINE_LAYERED");
        atom_class = intern_atom("_WIN4WINE_CLASS");
        atom_net_active = intern_atom("_NET_ACTIVE_WINDOW");

        inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (inotify_fd >= 0 && prefix_dir)
            prefix_watch = inotify_add_watch(inotify_fd, prefix_dir, IN_MOVED_TO | IN_CLOSE_WRITE);
        reload_dwm_color_from_reg();
        reload_root_dwm_color();
        reload_active_window();
    }

    uint32_t events = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY | XCB_EVENT_MASK_STRUCTURE_NOTIFY |
                      (aero_mode ? XCB_EVENT_MASK_PROPERTY_CHANGE : 0);
    xcb_grab_server(conn);
    xcb_change_window_attributes(conn, screen->root, XCB_CW_EVENT_MASK, &events);
    xcb_query_tree_reply_t *t = xcb_query_tree_reply(conn, xcb_query_tree(conn, screen->root), NULL);
    make_buffers();
    for (int i = 0; t && i < xcb_query_tree_children_length(t); i++) add(xcb_query_tree_children(t)[i]);
    free(t);
    xcb_ungrab_server(conn);
    xcb_flush(conn);

    int xfd = xcb_get_file_descriptor(conn);
    for (;;)
    {
        xcb_generic_event_t *event = NULL;
        while ((event = xcb_poll_for_event(conn)))
        {
            handle(event);
            free(event);
        }
        if (xcb_connection_has_error(conn)) break;
        if (dirty && !waiting) show();
        xcb_flush(conn);

        struct pollfd fds[2];
        nfds_t nfds = 1;
        fds[0] = (struct pollfd){.fd = xfd, .events = POLLIN};
        if (inotify_fd >= 0)
        {
            fds[1] = (struct pollfd){.fd = inotify_fd, .events = POLLIN};
            nfds = 2;
        }
        int pr = poll(fds, nfds, -1);
        if (pr < 0 && errno != EINTR) break;
        if (nfds == 2 && (fds[1].revents & POLLIN)) drain_inotify();
    }
    return 1;
}
