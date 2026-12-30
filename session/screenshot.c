/*
 * screenshot [--window XID]: Windows' Print Screen for the X11 sessions.
 *
 * Print Screen copies the screen, and Alt+Print Screen the active window, to
 * the clipboard as a picture; nothing else happens on the screen. The WM
 * (bridge-wm/wm.c) runs this program for the key and still passes the key on
 * to the window that has the keyboard, as Windows does.
 *
 * The picture is offered as image/png (Linux programs) and image/bmp, which
 * Wine's clipboard gives Win32 programs as CF_DIB (and CF_BITMAP). This
 * program owns the CLIPBOARD selection until another program takes it, and
 * sends large pictures in parts (INCR) as ICCCM says.
 *
 * In the Wayland sessions labwc runs it (wayland/labwc/rc.xml), with
 * --active for Alt+Print Screen (the active X window: Wine's). Wine and the
 * clipboard are Xwayland's there, but Wayland programs are not on its root
 * window: the picture comes from the compositor (wlr-screencopy, built in
 * when wayland-client is there), each output placed where Xwayland's
 * monitor of the same name is.
 */
#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#ifdef SCREENCOPY
#include <X11/extensions/Xrandr.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "wlr-screencopy-unstable-v1-client-protocol.h"
#endif
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK (256 * 1024)

struct transfer
{
    Window requestor;
    Atom property, type;
    const unsigned char *data;
    size_t size, sent;
    int finished;
    struct transfer *next;
};

static Display *display;
static Atom clipboard, targets, timestamp, incr, png_atom, bmp_atom;
static unsigned char *png, *bmp;
static size_t png_size, bmp_size;
static struct transfer *transfers;

static int ignore_error(Display *d, XErrorEvent *e)
{
    return 0;
}

/* The rectangle of WINDOW on the screen, clipped to the screen. */
static int window_rect(Window window, int *x, int *y, int *width, int *height)
{
    XWindowAttributes a, r;
    Window child;
    if (!XGetWindowAttributes(display, window, &a) ||
        !XGetWindowAttributes(display, DefaultRootWindow(display), &r))
        return 0;
    if (!XTranslateCoordinates(display, window, DefaultRootWindow(display), 0, 0, x, y, &child)) return 0;
    *width = a.width;
    *height = a.height;
    if (*x < 0) { *width += *x; *x = 0; }
    if (*y < 0) { *height += *y; *y = 0; }
    if (*x + *width > r.width) *width = r.width - *x;
    if (*y + *height > r.height) *height = r.height - *y;
    return *width > 0 && *height > 0;
}

static int shift_of(unsigned long mask)
{
    int s = 0;
    if (!mask) return 0;
    while (!(mask & 1)) { mask >>= 1; s++; }
    return s;
}

static unsigned char channel(unsigned long pixel, unsigned long mask)
{
    unsigned long v = (pixel & mask) >> shift_of(mask), max = mask >> shift_of(mask);
    return max ? (unsigned char)(v * 255 / max) : 0;
}

/* RGB rows, top down, of the screen's rectangle. */
static unsigned char *capture(int x, int y, int width, int height)
{
    XImage *image = XGetImage(display, DefaultRootWindow(display), x, y, width, height, AllPlanes, ZPixmap);
    unsigned char *rgb;
    if (!image) return NULL;
    rgb = malloc((size_t)width * height * 3);
    if (rgb)
    {
        for (int row = 0; row < height; row++)
            for (int col = 0; col < width; col++)
            {
                unsigned long p = XGetPixel(image, col, row);
                unsigned char *o = rgb + ((size_t)row * width + col) * 3;
                o[0] = channel(p, image->red_mask);
                o[1] = channel(p, image->green_mask);
                o[2] = channel(p, image->blue_mask);
            }
    }
    XDestroyImage(image);
    return rgb;
}

#ifdef SCREENCOPY
struct output
{
    struct wl_output *output;
    char name[64];
    int32_t x, y;
    int done; /* 1 copied, -1 failed */
    uint32_t format, width, height, stride, flags;
    void *data;
    struct wl_buffer *buffer;
    struct output *next;
};

static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *screencopy;
static struct output *outputs;

static void output_geometry(void *data, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                            int32_t subpixel, const char *make, const char *model, int32_t transform)
{
    struct output *out = data;
    out->x = x;
    out->y = y;
}
static void output_mode(void *data, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {}
static void output_done(void *data, struct wl_output *o) {}
static void output_scale(void *data, struct wl_output *o, int32_t factor) {}
static void output_name(void *data, struct wl_output *o, const char *name)
{
    struct output *out = data;
    snprintf(out->name, sizeof(out->name), "%s", name);
}
static void output_description(void *data, struct wl_output *o, const char *description) {}
static const struct wl_output_listener output_listener =
{
    output_geometry, output_mode, output_done, output_scale, output_name, output_description,
};

static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    if (!strcmp(interface, wl_shm_interface.name))
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    else if (!strcmp(interface, zwlr_screencopy_manager_v1_interface.name))
        screencopy = wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, version < 3 ? version : 3);
    else if (!strcmp(interface, wl_output_interface.name))
    {
        struct output *out = calloc(1, sizeof(*out));
        if (!out) return;
        out->output = wl_registry_bind(registry, name, &wl_output_interface, version < 4 ? version : 4);
        wl_output_add_listener(out->output, &output_listener, out);
        out->next = outputs;
        outputs = out;
    }
}
static void global_remove(void *data, struct wl_registry *registry, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {global, global_remove};

static void frame_buffer(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format, uint32_t width,
                         uint32_t height, uint32_t stride)
{
    struct output *out = data;
    out->format = format;
    out->width = width;
    out->height = height;
    out->stride = stride;
}
static void frame_flags(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t flags)
{
    ((struct output *)data)->flags = flags;
}
static void frame_ready(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t hi, uint32_t lo, uint32_t ns)
{
    ((struct output *)data)->done = 1;
}
static void frame_failed(void *data, struct zwlr_screencopy_frame_v1 *frame)
{
    ((struct output *)data)->done = -1;
}
static void frame_damage(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {}
static void frame_dmabuf(void *data, struct zwlr_screencopy_frame_v1 *frame, uint32_t format, uint32_t w, uint32_t h) {}

/* The shm buffer the compositor described: copy into it. */
static void frame_buffer_done(void *data, struct zwlr_screencopy_frame_v1 *frame)
{
    struct output *out = data;
    size_t size = (size_t)out->stride * out->height;
    int fd = memfd_create("screenshot", MFD_CLOEXEC);
    if (!out->width || fd < 0 || ftruncate(fd, size) < 0)
    {
        if (fd >= 0) close(fd);
        out->done = -1;
        return;
    }
    out->data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (out->data == MAP_FAILED)
    {
        out->data = NULL;
        close(fd);
        out->done = -1;
        return;
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    out->buffer = wl_shm_pool_create_buffer(pool, 0, out->width, out->height, out->stride, out->format);
    wl_shm_pool_destroy(pool);
    close(fd);
    zwlr_screencopy_frame_v1_copy(frame, out->buffer);
}
static const struct zwlr_screencopy_frame_v1_listener frame_listener =
{
    frame_buffer, frame_flags, frame_ready, frame_failed, frame_damage, frame_dmabuf, frame_buffer_done,
};

/* The screen as X sees it (WIDTH x HEIGHT, Xwayland's root), from the compositor. */
static unsigned char *capture_wayland(int width, int height)
{
    struct wl_display *wl = wl_display_connect(NULL);
    unsigned char *rgb;
    int placed = 0;
    if (!wl) return NULL;
    struct wl_registry *registry = wl_display_get_registry(wl);
    wl_registry_add_listener(registry, &registry_listener, NULL);
    wl_display_roundtrip(wl);
    wl_display_roundtrip(wl); /* the outputs' names */
    if (!shm || !screencopy || !outputs)
    {
        wl_display_disconnect(wl);
        return NULL;
    }
    for (struct output *out = outputs; out; out = out->next)
    {
        struct zwlr_screencopy_frame_v1 *frame = zwlr_screencopy_manager_v1_capture_output(screencopy, 0, out->output);
        zwlr_screencopy_frame_v1_add_listener(frame, &frame_listener, out);
        /* Version 1 and 2 send no buffer_done: the buffer event is the last. */
        if (zwlr_screencopy_manager_v1_get_version(screencopy) < 3)
        {
            wl_display_roundtrip(wl);
            frame_buffer_done(out, frame);
        }
        while (!out->done && wl_display_dispatch(wl) >= 0) ;
    }
    rgb = calloc((size_t)width * height, 3);
    if (rgb)
    {
        int count = 0;
        XRRMonitorInfo *monitors = XRRGetMonitors(display, DefaultRootWindow(display), True, &count);
        int next_x = 0;
        for (struct output *out = outputs; out; out = out->next)
        {
            int ox = next_x, oy = 0;
            if (out->done != 1) continue;
            for (int i = 0; i < count; i++)
            {
                char *name = XGetAtomName(display, monitors[i].name);
                if (name && !strcmp(name, out->name))
                {
                    ox = monitors[i].x;
                    oy = monitors[i].y;
                }
                if (name) XFree(name);
            }
            next_x = ox + out->width;
            for (uint32_t row = 0; row < out->height; row++)
            {
                const unsigned char *in = (unsigned char *)out->data +
                    (size_t)(out->flags & ZWLR_SCREENCOPY_FRAME_V1_FLAGS_Y_INVERT ? out->height - 1 - row : row) * out->stride;
                int y = oy + (int)row;
                if (y < 0 || y >= height) continue;
                for (uint32_t col = 0; col < out->width; col++)
                {
                    int x = ox + (int)col;
                    if (x < 0 || x >= width) continue;
                    unsigned char *o = rgb + ((size_t)y * width + x) * 3;
                    const unsigned char *p = in + col * 4;
                    /* XRGB/ARGB8888 are B, G, R in memory; XBGR/ABGR8888 R, G, B. */
                    int bgr = out->format == WL_SHM_FORMAT_XRGB8888 || out->format == WL_SHM_FORMAT_ARGB8888;
                    o[0] = bgr ? p[2] : p[0];
                    o[1] = p[1];
                    o[2] = bgr ? p[0] : p[2];
                }
            }
            placed++;
        }
        if (monitors) XRRFreeMonitors(monitors);
    }
    for (struct output *out = outputs; out; out = out->next)
        if (out->data) munmap(out->data, (size_t)out->stride * out->height);
    wl_display_disconnect(wl);
    if (!placed)
    {
        free(rgb);
        return NULL;
    }
    return rgb;
}
#endif

static void put16(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; }
static void put32(unsigned char *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* A BMP file: 24 bits, bottom-up rows. */
static unsigned char *make_bmp(const unsigned char *rgb, int width, int height, size_t *size)
{
    size_t stride = ((size_t)width * 3 + 3) & ~(size_t)3, image = stride * height;
    unsigned char *b;
    *size = 14 + 40 + image;
    b = calloc(1, *size);
    if (!b) return NULL;
    b[0] = 'B';
    b[1] = 'M';
    put32(b + 2, *size);
    put32(b + 10, 14 + 40);
    put32(b + 14, 40);
    put32(b + 18, width);
    put32(b + 22, height);
    put16(b + 26, 1);
    put16(b + 28, 24);
    put32(b + 34, image);
    put32(b + 38, 3780); /* 96 DPI */
    put32(b + 42, 3780);
    for (int row = 0; row < height; row++)
    {
        const unsigned char *in = rgb + (size_t)row * width * 3;
        unsigned char *out = b + 54 + (size_t)(height - 1 - row) * stride;
        for (int col = 0; col < width; col++)
        {
            out[col * 3] = in[col * 3 + 2];
            out[col * 3 + 1] = in[col * 3 + 1];
            out[col * 3 + 2] = in[col * 3];
        }
    }
    return b;
}

static void send_notify(XSelectionRequestEvent *req, Atom property)
{
    XEvent n = {0};
    n.xselection.type = SelectionNotify;
    n.xselection.requestor = req->requestor;
    n.xselection.selection = req->selection;
    n.xselection.target = req->target;
    n.xselection.property = property;
    n.xselection.time = req->time;
    XSendEvent(display, req->requestor, False, NoEventMask, &n);
}

/* Write the data, or start an INCR transfer for a large picture. */
static void give(XSelectionRequestEvent *req, Atom property, Atom type, const unsigned char *data, size_t size)
{
    if (size <= CHUNK)
    {
        XChangeProperty(display, req->requestor, property, type, 8, PropModeReplace, data, size);
        return;
    }
    struct transfer *t = calloc(1, sizeof(*t));
    if (!t) return;
    long total = size;
    t->requestor = req->requestor;
    t->property = property;
    t->type = type;
    t->data = data;
    t->size = size;
    t->next = transfers;
    transfers = t;
    XSelectInput(display, req->requestor, PropertyChangeMask);
    XChangeProperty(display, req->requestor, property, incr, 32, PropModeReplace, (unsigned char *)&total, 1);
}

static void request(XSelectionRequestEvent *req, Time owned)
{
    Atom property = req->property ? req->property : req->target;
    if (req->target == targets)
    {
        Atom list[4] = {targets, timestamp, bmp_atom, bmp_atom};
        if (png) list[2] = png_atom;
        XChangeProperty(display, req->requestor, property, XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)list, png ? 4 : 3);
    }
    else if (req->target == timestamp)
    {
        long t = owned;
        XChangeProperty(display, req->requestor, property, XA_INTEGER, 32, PropModeReplace, (unsigned char *)&t, 1);
    }
    else if (req->target == png_atom && png) give(req, property, png_atom, png, png_size);
    else if (req->target == bmp_atom) give(req, property, bmp_atom, bmp, bmp_size);
    else property = None;
    send_notify(req, property);
}

/* The requestor deleted the property: the next part, then an empty one. */
static void property_deleted(XPropertyEvent *e)
{
    for (struct transfer **p = &transfers; *p; p = &(*p)->next)
    {
        struct transfer *t = *p;
        if (t->requestor != e->window || t->property != e->atom) continue;
        size_t n = t->size - t->sent < CHUNK ? t->size - t->sent : CHUNK;
        XChangeProperty(display, t->requestor, t->property, t->type, 8, PropModeReplace, t->data + t->sent, n);
        t->sent += n;
        if (!n)
        {
            *p = t->next;
            free(t);
        }
        return;
    }
}

int main(int argc, char **argv)
{
    Window window = None, owner;
    int x = 0, y = 0, width, height;
    XEvent ev;
    Time owned;
    unsigned char *rgb;
    int lost = 0;

    display = XOpenDisplay(NULL);
    if (!display) return 1;
    XSetErrorHandler(ignore_error);
    if (argc == 3 && !strcmp(argv[1], "--window")) window = strtoul(argv[2], NULL, 0);
    else if (argc == 2 && !strcmp(argv[1], "--active"))
    {
        Atom type, net_active = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
        int format;
        unsigned long count, after;
        unsigned char *value = NULL;
        if (XGetWindowProperty(display, DefaultRootWindow(display), net_active, 0, 1, False, XA_WINDOW, &type,
                               &format, &count, &after, &value) == Success && value && count)
            window = *(Window *)value;
        if (value) XFree(value);
    }

    if (window == None || !window_rect(window, &x, &y, &width, &height))
    {
        x = y = 0;
        width = DisplayWidth(display, DefaultScreen(display));
        height = DisplayHeight(display, DefaultScreen(display));
    }
    rgb = NULL;
#ifdef SCREENCOPY
    if (getenv("WAYLAND_DISPLAY"))
    {
        int screen_width = DisplayWidth(display, DefaultScreen(display));
        int screen_height = DisplayHeight(display, DefaultScreen(display));
        unsigned char *screen = capture_wayland(screen_width, screen_height);
        if (screen)
        {
            rgb = malloc((size_t)width * height * 3);
            for (int row = 0; rgb && row < height; row++)
                memcpy(rgb + (size_t)row * width * 3, screen + ((size_t)(y + row) * screen_width + x) * 3,
                       (size_t)width * 3);
            free(screen);
        }
    }
#endif
    if (!rgb) rgb = capture(x, y, width, height);
    if (!rgb) return 1;

    bmp = make_bmp(rgb, width, height, &bmp_size);
    {
        GdkPixbuf *pixbuf = gdk_pixbuf_new_from_data(rgb, GDK_COLORSPACE_RGB, FALSE, 8, width, height,
                                                     width * 3, NULL, NULL);
        gchar *buffer = NULL;
        gsize size = 0;
        if (pixbuf && gdk_pixbuf_save_to_buffer(pixbuf, &buffer, &size, "png", NULL, NULL))
        {
            png = (unsigned char *)buffer;
            png_size = size;
        }
        if (pixbuf) g_object_unref(pixbuf);
    }
    free(rgb); /* the BMP and the PNG hold the picture now */
    if (!bmp) return 1;

    clipboard = XInternAtom(display, "CLIPBOARD", False);
    targets = XInternAtom(display, "TARGETS", False);
    timestamp = XInternAtom(display, "TIMESTAMP", False);
    incr = XInternAtom(display, "INCR", False);
    png_atom = XInternAtom(display, "image/png", False);
    bmp_atom = XInternAtom(display, "image/bmp", False);

    /* A window of our own owns the selection; a property change gives the time. */
    owner = XCreateSimpleWindow(display, DefaultRootWindow(display), -10, -10, 1, 1, 0, 0, 0);
    XSelectInput(display, owner, PropertyChangeMask);
    XChangeProperty(display, owner, XA_WM_NAME, XA_STRING, 8, PropModeReplace, (unsigned char *)"screenshot", 10);
    do XNextEvent(display, &ev); while (ev.type != PropertyNotify);
    owned = ev.xproperty.time;
    XSetSelectionOwner(display, clipboard, owner, owned);
    if (XGetSelectionOwner(display, clipboard) != owner) return 1;

    /* Serve the picture until another program owns the clipboard and the
     * transfers already started have ended. */
    while (!lost || transfers)
    {
        if (lost && !XPending(display))
        {
            /* A requestor that went away ends its transfer: wait 10 s at most. */
            struct pollfd fd = {ConnectionNumber(display), POLLIN, 0};
            if (poll(&fd, 1, 10000) <= 0) break;
        }
        XNextEvent(display, &ev);
        if (ev.type == SelectionRequest && !lost) request(&ev.xselectionrequest, owned);
        else if (ev.type == SelectionRequest)
        {
            XSelectionRequestEvent *req = &ev.xselectionrequest;
            send_notify(req, None);
        }
        else if (ev.type == SelectionClear) lost = 1;
        else if (ev.type == PropertyNotify && ev.xproperty.state == PropertyDelete) property_deleted(&ev.xproperty);
    }
    XCloseDisplay(display);
    return 0;
}
