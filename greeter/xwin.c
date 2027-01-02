/* cairo images on X drawables (xwin.h). */
#include "xwin.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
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

int xwin_ignore_error(Display *d, XErrorEvent *event)
{
    (void)d;
    (void)event;
    return 0;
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
            Success && previous && type == XA_PIXMAP && format == 32 && count == 1) {
        /* Its owner's resources, unless they are gone already (not an error then). */
        XSync(d, False);
        int (*handler)(Display *, XErrorEvent *) = XSetErrorHandler(xwin_ignore_error);
        XKillClient(d, *(Pixmap *)previous);
        XSync(d, False);
        XSetErrorHandler(handler);
    }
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

void xwin_frame_reset(Display *d, XwinFrame *frame)
{
    if (frame->pixmap)
        XFreePixmap(d, frame->pixmap);
    free(frame->shown);
    memset(frame, 0, sizeof(*frame));
}

void xwin_present(Display *d, Window window, XwinFrame *frame, cairo_surface_t *surface)
{
    int width = cairo_image_surface_get_width(surface), height = cairo_image_surface_get_height(surface);
    int stride = cairo_image_surface_get_stride(surface), top = 0, bottom = height;
    const unsigned char *data;

    cairo_surface_flush(surface);
    data = cairo_image_surface_get_data(surface);
    if (frame->pixmap && (frame->width != width || frame->height != height || frame->stride != stride))
        xwin_frame_reset(d, frame);
    if (!frame->pixmap) {
        frame->pixmap = XCreatePixmap(d, DefaultRootWindow(d), width, height, DefaultDepth(d, DefaultScreen(d)));
        frame->shown = malloc((size_t)stride * height);
        frame->width = width, frame->height = height, frame->stride = stride;
    } else {
        top = bottom = -1;
        for (int y = 0; y < height; y++)
            if (memcmp(data + (size_t)y * stride, frame->shown + (size_t)y * stride, stride)) {
                if (top < 0)
                    top = y;
                bottom = y + 1;
            }
        if (top < 0)
            return;
    }
    xwin_put_rows(d, frame->pixmap, surface, top, bottom);
    memcpy(frame->shown + (size_t)top * stride, data + (size_t)top * stride, (size_t)(bottom - top) * stride);
    /* Set again: the server may have copied the pixmap. */
    XSetWindowBackgroundPixmap(d, window, frame->pixmap);
    XClearArea(d, window, 0, top, width, bottom - top, False);
    XFlush(d);
}

static unsigned int (*keysym_to_utf32)(unsigned int);

Display *xwin_open(void)
{
    int major = XkbMajorVersion, minor = XkbMinorVersion;
    void *xkb = dlopen("libxkbcommon.so.0", RTLD_NOW);

    if (xkb)
        keysym_to_utf32 = (unsigned int (*)(unsigned int))dlsym(xkb, "xkb_keysym_to_utf32");
    if (!XkbLibraryVersion(&major, &minor))
        return NULL;
    return XkbOpenDisplay(NULL, NULL, NULL, &major, &minor, NULL);
}

const char *xwin_key(Display *d, XKeyEvent *event, unsigned int *character)
{
    KeySym keysym = NoSymbol;
    unsigned int modifiers, code = 0;
    const char *name;

    *character = 0;
    if (!XkbLookupKeySym(d, event->keycode, event->state, &modifiers, &keysym) || keysym == NoSymbol)
        return "";
    if (keysym_to_utf32)
        code = keysym_to_utf32(keysym);
    else if ((keysym >= 0x20 && keysym <= 0x7e) || (keysym >= 0xa0 && keysym <= 0xff))
        code = keysym;
    else if (keysym >= 0x1000100 && keysym <= 0x110ffff)
        code = keysym - 0x1000000;
    if (event->state & (ControlMask | Mod1Mask | Mod4Mask))
        code = 0;   /* AltGr is Mod5 */
    *character = code;
    name = XKeysymToString(keysym);
    return name ? name : "";
}

gboolean xwin_caps_lock(Display *d)
{
    XkbStateRec state;
    return XkbGetState(d, XkbUseCoreKbd, &state) == Success && (state.locked_mods & LockMask);
}

/* ---- Sticky Keys and Filter Keys --------------------------------------------------------- */

enum { FILTER_DELAY = 500 };   /* ms, Windows' default for repeated presses */
enum { KEY_HELP_CONTROLS = XkbStickyKeysMask | XkbBounceKeysMask };

/* The server's controls (to be freed), or NULL. */
static XkbDescPtr controls(Display *d)
{
    XkbDescPtr keyboard = XkbGetMap(d, 0, XkbUseCoreKbd);
    if (keyboard && XkbGetControls(d, XkbAllControlsMask, keyboard) != Success) {
        XkbFreeKeyboard(keyboard, 0, True);
        return NULL;
    }
    return keyboard;
}

/* What xwin_set_key_help changed, as it was */
static struct {
    gboolean saved;
    unsigned int enabled;
    unsigned short options, delay;
} before;

static void set_controls(Display *d, unsigned int enabled, unsigned short options, unsigned short delay)
{
    XkbDescPtr keyboard = controls(d);
    if (!keyboard)
        return;
    XkbControlsPtr c = keyboard->ctrls;
    c->enabled_ctrls = (c->enabled_ctrls & ~KEY_HELP_CONTROLS) | enabled;
    c->ax_options = options;
    c->debounce_delay = delay;
    XkbSetControls(d, XkbControlsEnabledMask | KEY_HELP_CONTROLS, keyboard);
    XFlush(d);
    XkbFreeKeyboard(keyboard, 0, True);
}

unsigned int xwin_key_help(Display *d)
{
    XkbDescPtr keyboard = controls(d);
    unsigned int enabled = keyboard ? keyboard->ctrls->enabled_ctrls : 0;
    if (keyboard)
        XkbFreeKeyboard(keyboard, 0, True);
    return (enabled & XkbStickyKeysMask ? KEY_HELP_STICKY : 0) | (enabled & XkbBounceKeysMask ? KEY_HELP_FILTER : 0);
}

void xwin_set_key_help(Display *d, unsigned int help)
{
    XkbDescPtr keyboard = before.saved ? NULL : controls(d);
    if (keyboard) {
        before.enabled = keyboard->ctrls->enabled_ctrls & KEY_HELP_CONTROLS;
        before.options = keyboard->ctrls->ax_options;
        before.delay = keyboard->ctrls->debounce_delay;
        before.saved = TRUE;
        XkbFreeKeyboard(keyboard, 0, True);
    }
    if (before.saved)
        set_controls(d,
                     (help & KEY_HELP_STICKY ? XkbStickyKeysMask : 0) |
                         (help & KEY_HELP_FILTER ? XkbBounceKeysMask : 0),
                     before.options | XkbAX_TwoKeysMask | XkbAX_LatchToLockMask, FILTER_DELAY);
}

void xwin_restore_key_help(Display *d)
{
    if (before.saved)
        set_controls(d, before.enabled, before.options, before.delay);
    before.saved = FALSE;
}

gboolean printable(gunichar c)
{
    GUnicodeType type = g_unichar_type(c);
    return c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
                         type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
                         type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                         type == G_UNICODE_SPACE_SEPARATOR);
}

void xwin_cursors(Display *d, Cursor *arrow, Cursor *hand)
{
    *arrow = XcursorLibraryLoadCursor(d, "default");
    if (!*arrow)
        *arrow = XcursorLibraryLoadCursor(d, "left_ptr");
    *hand = XcursorLibraryLoadCursor(d, "pointer");
    if (!*hand)
        *hand = XcursorLibraryLoadCursor(d, "hand2");
}

char *updating_line(int japanese)
{
    return strdup(japanese ? "更新しています。電源を切らないでください..." : "Updating. Do not turn off your computer...");
}

int has_kana(const char *text)
{
    for (const unsigned char *c = (const unsigned char *)text; *c; c++)
        if (c[0] == 0xe3 && c[1] >= 0x81 && c[1] <= 0x83)
            return 1;
    return 0;
}
