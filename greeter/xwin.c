/* cairo images on X drawables (xwin.h). */
#include "xwin.h"

#include <X11/Xatom.h>
#include <X11/Xutil.h>

void xwin_put_rows(Display *d, Drawable drawable, cairo_surface_t *surface, int top, int bottom)
{
    int screen = DefaultScreen(d), width = cairo_image_surface_get_width(surface);
    int stride = cairo_image_surface_get_stride(surface);
    GC gc = XCreateGC(d, drawable, 0, NULL);

    cairo_surface_flush(surface);
    if (bottom > top) {
        XImage *image = XCreateImage(d, DefaultVisual(d, screen), DefaultDepth(d, screen), ZPixmap, 0,
                                     (char *)cairo_image_surface_get_data(surface) + (size_t)top * stride, width,
                                     bottom - top, 32, stride);
        /* Xlib splits what is larger than a request may be. */
        XPutImage(d, drawable, gc, image, 0, 0, 0, top, width, bottom - top);
        image->data = NULL;
        XDestroyImage(image);
    }
    XFreeGC(d, gc);
}

Pixmap xwin_pixmap(Display *d, cairo_surface_t *surface)
{
    int screen = DefaultScreen(d), width = cairo_image_surface_get_width(surface),
        height = cairo_image_surface_get_height(surface);
    Pixmap pixmap = XCreatePixmap(d, RootWindow(d, screen), width, height, DefaultDepth(d, screen));

    xwin_put_rows(d, pixmap, surface, 0, height);
    return pixmap;
}

void xwin_show(Display *d, Window window, cairo_surface_t *surface)
{
    Pixmap image = xwin_pixmap(d, surface);

    XSetWindowBackgroundPixmap(d, window, image);
    XClearWindow(d, window);
    XFreePixmap(d, image);
    XFlush(d);
}

void xwin_set_root_background(Display *d, cairo_surface_t *surface)
{
    Window root = DefaultRootWindow(d);
    Atom esetroot = XInternAtom(d, "ESETROOT_PMAP_ID", False), xrootpmap = XInternAtom(d, "_XROOTPMAP_ID", False);
    Atom type;
    int format;
    unsigned long count, left;
    unsigned char *previous = NULL;

    if (XGetWindowProperty(d, root, esetroot, 0, 1, False, XA_PIXMAP, &type, &format, &count, &left, &previous) ==
            Success && previous && type == XA_PIXMAP && format == 32 && count == 1)
        XKillClient(d, *(Pixmap *)previous);
    if (previous)
        XFree(previous);
    Pixmap image = xwin_pixmap(d, surface);
    XSetWindowBackgroundPixmap(d, root, image);
    XClearWindow(d, root);
    XChangeProperty(d, root, xrootpmap, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&image, 1);
    XChangeProperty(d, root, esetroot, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&image, 1);
    XSetCloseDownMode(d, RetainPermanent);
    XSync(d, False);
}

Window xwin_cover(Display *d, long event_mask, int *width, int *height)
{
    int screen = DefaultScreen(d);
    XSetWindowAttributes attributes = {.override_redirect = True, .event_mask = event_mask};

    *width = DisplayWidth(d, screen);
    *height = DisplayHeight(d, screen);
    return XCreateWindow(d, RootWindow(d, screen), 0, 0, *width, *height, 0, DefaultDepth(d, screen), InputOutput,
                         DefaultVisual(d, screen), CWOverrideRedirect | CWEventMask, &attributes);
}
