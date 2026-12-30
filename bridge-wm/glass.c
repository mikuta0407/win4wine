/* The desktop composition of the Aero sessions: translucent windows, the blur
 * of what is behind their glass, and the shadows of framed windows.
 *
 *   glass [--no-shadows] [--theme FILE]
 *
 * The supervisor runs it beside the WM (wm.c), which keeps managing the
 * windows. It draws every top-level window from its off-screen pixmap
 * (Composite, manual redirection) onto the overlay window, bottom to top:
 *
 *   - a window of a 32-bit visual, or one with _NET_WM_WINDOW_OPACITY, is
 *     blended over what is below it;
 *   - where such a window has glass, what is below it is blurred first. Wine
 *     (dlls/winex11.drv, X11DRV_SET_GLASS) names the glass in the window's
 *     _WIN4WINE_GLASS property: CARD32 flags, tint, and x, y, width and height
 *     of each rectangle. The first rectangle is not glass but what the glass
 *     frame goes round. Flag 1 says that the window has such a frame, and a
 *     shadow, 2 that it is inactive, 4 maximized, 64 that it is a tool window's,
 *     128 that its glass turns dark with Vista's maximized windows, 256 that it
 *     is blurred where glass is a colour only (Windows 8 and later). The third
 *     byte says how many pixels the frame goes on outside of the window at each
 *     side: a window with thin borders has a frame as wide as all others. What
 *     Wine draws on it above the window is in _WIN4WINE_GLASS_EDGE: width, height
 *     and pixels. _WIN4WINE_GLASS_GLOW is the light round a button of the title
 *     bar that the mouse is on: a part of the theme (below), and the button's
 *     rectangle. The tint is a premultiplied ARGB colour drawn over the blur;
 *   - on tinted glass lie the lights that Windows' own compositor draws: the
 *     streaks, one picture for the whole screen, and those in a window's upper
 *     corners; and the edges of the frame. The pictures come from FILE, the
 *     theme of the user's Windows (aero.msstyles), class DWMWindow.
 *
 * On a window go the live pictures of other windows that it asked for (dwmapi's
 * thumbnails, such as the previews of Windows 7's taskbar): _WIN4WINE_THUMBNAILS,
 * twelve CARD32 for each: the window's _WIN4WINE_HWND, or else an X window; the
 * rectangle here, and in the other window (empty: all of it); the opacity, and
 * whether the latter is one in the client area (_WIN4WINE_CLIENT). A minimized
 * window is shown as it was last seen: its pixmap is kept.
 *
 * _WIN4WINE_COMPOSITION of the root window has seven CARD32. The first, when 0,
 * switches the glass off, as with Windows 7 Basic: a window with _WIN4WINE_GLASS
 * is then drawn opaque and without shadow, whatever its alpha says. The others
 * are the user's window colour, for the tints 1 and 2: active and inactive; and
 * the opaque one of maximized windows on Vista, else 0. Three more, unless 0,
 * say how Windows 7 mixes its glass (see read_mix).
 *
 * Only what changed is drawn again, and each picture goes to the screen as the
 * monitor starts a new one (Present): as many a second as the monitor shows,
 * none of them torn. Without that extension it is one each FRAME_MS. The blur halves the picture BLUR_STEPS
 * times and doubles it as often, both with the server's bilinear filter, which
 * graphics drivers accelerate, unlike a convolution.
 *
 * It exits with status 1 where the extensions are missing or another
 * compositor runs; the session then goes on without glass.
 *
 * bridge-wm/build.sh builds it into .local/bridge/glass. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/Xcomposite.h>
#include <X11/extensions/Xdamage.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#ifdef HAVE_XPRESENT
#include <X11/extensions/Xpresent.h>
#endif

#include <gdk-pixbuf/gdk-pixbuf.h>

#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { BLUR_STEPS = 3, BLUR_REACH = 24, SHADOW = 16, SHADOW_DOWN = 4, FRAME_MS = 15 };
enum { SHOWN_MS = 250 };             /* a monitor that is off may never show a picture */
enum { GLASS_SHADOW = 1, GLASS_INACTIVE = 2, GLASS_MAXIMIZED = 4, GLASS_CLEAR = 16, GLASS_SMALL = 64, GLASS_TRANSITION = 128, GLASS_BLUR = 256 };

/* Thumb.native: the screen beneath the window (a magnifier's lens), PART in the root window's
 * coordinates; CLIENT then says how to show it */
enum { THUMB_SCREEN = 1, LENS_INVERTED = 1, LENS_POINTER = 2 };
enum { THUMB_CLIENT = 1, THUMB_FRAMED = 2, THUMB_OVER = 4 };

typedef struct { uint32_t source, native; XRectangle to, part; uint32_t opacity, client; } Thumb;

typedef struct Win {
    struct Win *below;               /* the next one down */
    Window id;
    XWindowAttributes a;
    Damage damage;
    Pixmap pixmap;
    Picture picture;
    XserverRegion shape;             /* on the screen, or None until asked for */
    double opacity;
    int argb, shaped, seen;          /* seen: something was drawn since it was mapped */
    uint32_t flags, tint;
    int user;                        /* the tint is the user's: 1, or 2 when inactive */
    XRectangle *glass;
    int glass_count;
    XRectangle inside;               /* what the frame goes round */
    Picture edge;                    /* what Wine draws on a frame above its window */
    int edge_width, edge_height;
    unsigned long glow;              /* the light round a title bar button: a part of the theme, or 0 */
    XRectangle glow_at;              /* the button */
    int plain;                       /* its alpha is only for glass */
    int dark;                        /* its glass is Vista's dark colour now */
    uint32_t hwnd;                   /* Wine's handle of it */
    int cloaked;                     /* not to be drawn, but its picture is for others */
    XRectangle client;               /* its client area, empty where Wine did not say */
    Thumb *thumbs;                   /* pictures of other windows on it */
    int thumb_count;
    int lens;                        /* one of them is the screen beneath it, enlarged */
    int said, move;                  /* a transition: what Wine said last, and the one that is shown */
    XRectangle button;               /* the window's on the taskbar, or empty */
    double began;                    /* the transition */
    XRectangle drawn;                /* what it covered last */
    Window native;                   /* the Linux window that W is the frame of */
    Window ghost;                    /* not a window: the picture of one that is gone, for its transition */
    int no_peek;                     /* Aero Peek leaves it as it is */
    int hidden;                      /* it is one of those that Aero Peek turns to glass now */
    double sheet;                    /* how far it is: 0 as always, 1 only a sheet of glass */
    double sheet_from, sheet_began, sheet_lasts;
    int peeked;                      /* a minimized window that Aero Peek shows */
    double peeked_at;                /* ... or did until then */
} Win;

/* _WIN4WINE_TRANSITION (Wine's winex11.drv): one of these and the window's button */
enum { MOVE_NONE, MOVE_OPEN, MOVE_MINIMIZE, MOVE_RESTORE, MOVE_CLOSE, MOVE_WAIT };

static Display *dpy;
static Window root, overlay;
static int screen, width, height, shadows = 1, composition = 1;
static uint32_t user_tint[2] = {0x6b304d69, 0x35182634}, dark_tint;   /* dark_tint: 0 where there is none */
static Win *top;
static Picture layer;                /* a window in a transition, before it is turned and faded */
static Picture behind;               /* what a blur reads: BUFFER, also while LAYER takes its place */
static Picture target, buffer;       /* TARGET: the overlay window, or with Present MAGNIFIED */
static Pixmap buffer_pixmap, magnified;
static int present_op;               /* the Present extension, or 0 */
static uint32_t shown_serial;        /* the last picture that went to the screen */
static int pending;                  /* it is not on it yet: BUFFER must stay as it is */
static double sent;                  /* since then */
static XserverRegion dirty;
static int blends;                   /* XRender has the blend modes of version 0.11 */
static struct {
    int on;
    XRenderColor keep[2], add[2];    /* active and inactive */
    Picture glow, light;             /* LIGHT: how bright the blurred picture is */
} mix;
static Atom A_OPACITY, A_GLASS, A_ROOT_PIXMAP, A_SETROOT, A_COMPOSITION, A_HWND, A_CLIENT, A_THUMBNAILS, A_EDGE, A_GLOW,
    A_MAGNIFICATION, A_CLOAKED, A_PICTURE, A_TRANSITION, A_NATIVE, A_PEEK, A_NO_PEEK, A_FLIP, A_SNAP;
static Picture background, shadow_corner, shadow_black;
static Pixmap scratch[BLUR_STEPS + 1];
static Picture scratch_picture[BLUR_STEPS + 1];
static int damage_event, shape_event;
static volatile sig_atomic_t quit;

/* A magnifier's view of the whole screen (Windows' Magnify.exe through Wine's user32): the root's
 * _WIN4WINE_MAGNIFICATION, CARD32 scale (65536 for 1), whether colours are inverted, and a window that
 * goes with the magnifier's process. The point under the pointer stays under it, so that clicks
 * arrive where they are seen to. */
static struct {
    double scale;
    int inverted, x, y;              /* X, Y: the pointer */
    Window owner;
    Picture cursor;                  /* while the server's own is hidden */
    unsigned long serial;
    int hot_x, hot_y, w, h, hidden;
} magnifier = {.scale = 1};

/* Aero Peek (Windows 7's Explorer through Wine's dwmapi): the root's _WIN4WINE_PEEK, CARD32 whether it is on
 * (1, and in the next byte what for), the window
 * that is looked at, its X window if it is a Linux program's, the shell's desktop, a second window
 * that is shown, and a window that goes with the process. */
static struct {
    int on;
    uint32_t hwnd, desktop, popup;
    Window native, owner;
    int raised;                      /* the window is drawn above the sheets */
    int key;                         /* it ends when the Windows key is up */
} peek;

/* Flip 3D (Windows Vista's and 7's Win+Tab, from Wine's explorer): the root's _WIN4WINE_FLIP, as wine/glass.h's GLASS_SET_FLIP
 * says. The windows stand on a curve, the front one first, and a camera looks at them from the side. */
enum { FLIPS = 128, FLIP_SEEN = 10, FLIP_FEWEST = 5 };
static struct {
    int phase;                       /* 1 shown, 2 on the way back, 3 the same but over: the windows' order is awaited */
    int count, back;                 /* BACK: the last flip brought the rearmost window to the front */
    unsigned long serial;
    uint32_t desktop;
    Window owner;
    XRectangle work;
    struct { uint32_t hwnd; Window native; } items[FLIPS];
    double began, from, lasts;       /* the way there or back */
    double flipped, flip_lasts;      /* the last flip, or 0 */
    double over;
} flip;

/* Where a dragged window would snap to (win4wine's proxy.c): the root's _WIN4WINE_SNAP, CARD32 whether there is a place,
 * the window, the pointer's x and y, and the place's x, y, width and height. A sheet of glass grows there from the pointer,
 * beneath the window; both that and its fading take a fifth of a second. */
static struct {
    int on;
    uint32_t hwnd;
    int x, y;
    double from[4], to[4], moved;    /* the sheet's edges: left, top, right, bottom */
    double seen, seen_from, faded;
    double rippled;                  /* since then there are rings round the pointer, or 0 */
    XRectangle drawn, rings;
    struct Win *sheet;               /* stands for the window that a sheet otherwise belongs to */
} snap;

/* Parts of the theme's class DWMWindow */
enum { PART_BOTTOM = 1, PART_LEFT = 33, PART_LIGHT = 34, PART_STREAKS = 40, PART_RIGHT = 41, PART_LIGHT_RIGHT = 42,
       PART_TOP_WIN7 = 56, PART_TOP_VISTA = 57, PART_RIPPLE = 69, PART_ONLY_WIN7 = 71, PARTS = 80,
       /* a tool window's edges on Vista; Windows 7's numbers are one lower */
       PART_SMALL_BOTTOM = 45, PART_SMALL_LEFT = 53, PART_SMALL_RIGHT = 54, PART_SMALL_TOP = 55 };
static struct { int x, y, w, h, opacity[4], margin[4]; } parts[PARTS];   /* opacity: active, inactive, the same maximized */
static Picture smaller[2];   /* the layer at half its size and at a quarter */
static Picture atlas, streaks, opacity_mask[101];
static int sheer;                    /* glass is only a colour now, over what W is put on later: Flip 3D's */
static int vista, flat;   /* flat: Windows 8's, a colour without blur and lights */
static enum { MOVES_VISTA, MOVES_80, MOVES_81, MOVES_10 } moves;   /* whose transitions the windows have */

/* The theme's shadows, left, right, above and below an active and an inactive
 * window: the ends of each along the edge are as they are, the middle is stretched */
enum { SIDE_LEFT, SIDE_RIGHT, SIDE_TOP, SIDE_BOTTOM };
static struct { Picture picture; int w, h, first, last; } theme_shadow[2][4];
static int shadow_reach = SHADOW + SHADOW_DOWN;

static void stop(int s) { (void)s; quit = 1; }

/* Windows go away while they are being asked about. */
static int ignore_error(Display *d, XErrorEvent *e) { (void)d; (void)e; return 0; }

static int owner_error;
static int redirect_error(Display *d, XErrorEvent *e) { (void)d; (void)e; owner_error = 1; return 0; }

static XRenderPictFormat *format_of(Visual *visual) { return XRenderFindVisualFormat(dpy, visual); }

static void add_dirty(XserverRegion region)   /* takes REGION */
{
    if (!region) return;
    XFixesUnionRegion(dpy, dirty, dirty, region);
    XFixesDestroyRegion(dpy, region);
}

static void add_dirty_rect(int x, int y, int w, int h)
{
    XRectangle r = {x, y, w, h};
    add_dirty(XFixesCreateRegion(dpy, &r, 1));
}

static int outer_width(const Win *w) { return w->a.width + 2 * w->a.border_width; }
static int outer_height(const Win *w) { return w->a.height + 2 * w->a.border_width; }
static int blended(const Win *w) { return (w->argb && (composition || !w->plain)) || w->opacity < 1 || w->lens || w->move || w->sheet > 0; }
static int visible(const Win *w) { return (((w->a.map_state == IsViewable || w->ghost) && w->seen) || w->peeked) && w->a.class == InputOutput && !w->cloaked; }

/* How far W's frame goes on outside of its window */
static int outset(const Win *w) { return w->flags & GLASS_SHADOW ? w->flags >> 16 & 255 : 0; }

/* What is seen of W. Windows 10's windows have borders at three sides that only
 * take the mouse: nothing is drawn there. Maximized, they and the line around
 * the window lie off the screen and under the taskbar, which shows through. */
static XRectangle seen_part(const Win *w)
{
    int o = outset(w);
    XRectangle r = {w->a.x - o, w->a.y - o, outer_width(w) + 2 * o, outer_height(w) + 2 * o};
    int border = w->flags & GLASS_CLEAR ? w->flags >> 8 & 255 : 0;
    if (border && w->flags & GLASS_MAXIMIZED) border++;
    if (r.width > 2 * border && r.height > border)
        r.x += border, r.width -= 2 * border, r.height -= border;
    return r;
}

/* All that W covers, its shadow too */
static void dirty_window(const Win *w)
{
    int s = (shadows && (w->flags & GLASS_SHADOW) ? shadow_reach : 0) + outset(w);
    add_dirty_rect(w->a.x - s, w->a.y - s, outer_width(w) + 2 * s, outer_height(w) + 2 * s);
}

static XserverRegion shape_of(Win *w)
{
    if (!w->shape) {
        w->shape = XFixesCreateRegionFromWindow(dpy, w->id, WindowRegionBounding);
        XFixesTranslateRegion(dpy, w->shape, w->a.x + w->a.border_width, w->a.y + w->a.border_width);
    }
    return w->shape;
}

static void forget_shape(Win *w)
{
    if (w->shape) XFixesDestroyRegion(dpy, w->shape);
    w->shape = None;
}

static void forget_pixmap(Win *w)
{
    if (w->picture) XRenderFreePicture(dpy, w->picture);
    if (w->pixmap) XFreePixmap(dpy, w->pixmap);
    w->picture = None, w->pixmap = None;
}

static Picture picture_of(Win *w)
{
    if (!w->picture) {
        XRenderPictFormat *format = format_of(w->a.visual);
        XRenderPictureAttributes pa = {.subwindow_mode = IncludeInferiors};
        if (!format) return None;
        w->pixmap = XCompositeNameWindowPixmap(dpy, w->id);
        w->picture = XRenderCreatePicture(dpy, w->pixmap, format, CPSubwindowMode, &pa);
    }
    return w->picture;
}

static unsigned char *property(Window id, Atom name, Atom type, unsigned long *count)
{
    Atom actual;
    int format;
    unsigned long left;
    unsigned char *data = NULL;
    *count = 0;
    if (XGetWindowProperty(dpy, id, name, 0, 1 << 17, False, type, &actual, &format, count, &left, &data) != Success)
        return NULL;
    if (actual != type || format != 32) {
        if (data) XFree(data);
        *count = 0;
        return NULL;
    }
    return data;
}

static void read_opacity(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_OPACITY, XA_CARDINAL, &count);
    w->opacity = count ? (v[0] & 0xffffffff) / (double)0xffffffff : 1;
    if (v) XFree(v);
}

static void read_glass(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_GLASS, XA_CARDINAL, &count);
    free(w->glass);
    w->glass = NULL, w->glass_count = 0, w->flags = w->tint = 0;
    w->plain = count >= 1;
    if (count >= 6 && composition) {
        w->flags = v[0], w->user = v[1] == 1 || v[1] == 2 ? (int)v[1] : 0;
        w->tint = w->user ? user_tint[w->user - 1] : v[1];
        w->inside = (XRectangle){(short)v[2], (short)v[3], (unsigned short)v[4], (unsigned short)v[5]};
        w->glass_count = (count - 6) / 4;
        w->glass = calloc(w->glass_count + 1, sizeof(*w->glass));
        for (int i = 0; w->glass && i < w->glass_count; i++) {
            unsigned long *r = v + 6 + 4 * i;
            w->glass[i] = (XRectangle){(short)r[0], (short)r[1], (unsigned short)r[2], (unsigned short)r[3]};
        }
        if (!w->glass) w->glass_count = 0;
    }
    if (v) XFree(v);
}

static Picture solid(const double c[3], double alpha, int component)
{
    XRenderColor color = {(unsigned short)(c[0] * 0xffff), (unsigned short)(c[1] * 0xffff),
                          (unsigned short)(c[2] * 0xffff), (unsigned short)(alpha * 0xffff)};
    Picture p = XRenderCreateSolidFill(dpy, &color);
    XRenderPictureAttributes a = {.component_alpha = True};
    if (component) XRenderChangePicture(dpy, p, CPComponentAlpha, &a);
    return p;
}

/* Windows 7's glass is, of the blurred picture B: B * blur + L(B) * afterglow *
 * after + colour * own, where L is how bright it is (Rec. 709). An inactive
 * window has two fifths of the colour, and of B that much less is taken away.
 * This agrees within two of 255 levels with ten colours on the reference machine. */
static void read_mix(const unsigned long *v)
{
    double own = (v[2] & 255) / 100.0, after = (v[2] >> 8 & 255) / 100.0, blur = (v[2] >> 16 & 255) / 100.0;
    double colour[3], glow[3];
    mix.on = 0;
    if (!v[2] || !blends || own > 1 || after > 1 || blur > 1) return;
    mix.on = 1;
    for (int i = 0; i < 3; i++) {
        colour[i] = (v[0] >> (16 - 8 * i) & 255) / 255.0 * own;
        /* the brightness comes smaller, see draw_mix */
        glow[i] = (v[1] >> (16 - 8 * i) & 255) / 255.0 * after * 0.7152 / 0.59;
        if (glow[i] > 1) glow[i] = 1;
    }
    for (int i = 0; i < 2; i++) {
        double part = i ? 0.4 : 1;
        mix.keep[i] = (XRenderColor){0, 0, 0, (unsigned short)((1 - part + part * blur) * 0xffff)};
        mix.add[i] = (XRenderColor){(unsigned short)(colour[0] * part * 0xffff), (unsigned short)(colour[1] * part * 0xffff),
                                    (unsigned short)(colour[2] * part * 0xffff), 0};
    }
    if (mix.glow) XRenderFreePicture(dpy, mix.glow);
    mix.glow = solid(glow, 1, 0);
}

static void read_composition(void)
{
    unsigned long count, *v = (unsigned long *)property(root, A_COMPOSITION, XA_CARDINAL, &count);
    composition = !count || v[0];
    if (count >= 3) user_tint[0] = v[1], user_tint[1] = v[2];
    dark_tint = count >= 4 ? v[3] : 0;
    if (count >= 7) read_mix(v + 4);
    else mix.on = 0;
    if (v) XFree(v);
}

static void read_hwnd(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_HWND, XA_CARDINAL, &count);
    w->hwnd = count ? v[0] : 0;
    if (v) XFree(v);
}

static Picture picture_from(uint32_t *bits, int w, int h);

static void read_edge(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_EDGE, XA_CARDINAL, &count);
    if (w->edge) XRenderFreePicture(dpy, w->edge);
    w->edge = None;
    if (count > 2 && v[0] && v[1] && v[0] <= 16384 && v[1] <= 64 && count == 2 + v[0] * v[1]) {
        uint32_t *bits = malloc((count - 2) * sizeof(*bits));
        for (unsigned long i = 2; bits && i < count; i++) bits[i - 2] = v[i];
        w->edge_width = v[0], w->edge_height = v[1];
        if (bits) w->edge = picture_from(bits, w->edge_width, w->edge_height);
    }
    if (v) XFree(v);
}

static XRectangle rectangle(const unsigned long *v)
{
    return (XRectangle){(short)v[0], (short)v[1], (unsigned short)v[2], (unsigned short)v[3]};
}

static void read_glow(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_GLOW, XA_CARDINAL, &count);
    w->glow = count >= 5 ? v[0] : 0;
    if (w->glow) w->glow_at = rectangle(v + 1);
    if (v) XFree(v);
}

static void read_client(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_CLIENT, XA_CARDINAL, &count);
    w->client = count >= 4 ? rectangle(v) : (XRectangle){0};
    if (v) XFree(v);
}

static void read_cloaked(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_CLOAKED, XA_CARDINAL, &count);
    w->cloaked = count && *v;
    if (v) XFree(v);
}

static void read_no_peek(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_NO_PEEK, XA_CARDINAL, &count);
    w->no_peek = count && *v;
    if (v) XFree(v);
}

/* The last picture of a hidden app, which Wine keeps while its window is unmapped */
static void read_kept_picture(Win *w)
{
    unsigned long count, *v;
    XRenderPictFormat *format = format_of(w->a.visual);
    if (w->a.map_state == IsViewable) return;
    if ((v = (unsigned long *)property(w->id, A_PICTURE, XA_PIXMAP, &count)) && count && *v && format) {
        forget_pixmap(w);
        w->picture = XRenderCreatePicture(dpy, *v, format, 0, NULL);
    }
    if (v) XFree(v);
}

static void read_transition(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_TRANSITION, XA_CARDINAL, &count);
    w->said = count >= 5 && v[0] <= MOVE_CLOSE ? (int)v[0] : MOVE_NONE;
    if (w->said) w->button = rectangle(v + 1);
    if (v) XFree(v);
}

static void read_native(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_NATIVE, XA_WINDOW, &count);
    w->native = v && count ? v[0] : None;
    if (v) XFree(v);
}

/* The frame of a Linux window. The two move as one: the window is drawn with its frame then. */
static Win *frame_of(const Win *w)
{
    Window id = w->ghost ? w->ghost : w->id;
    Win *found = NULL;
    for (Win *f = top; f && id; f = f->below)
        if (f->native == id && f != w && (!found || f->move)) found = f;
    return found;
}

static void read_thumbs(Win *w)
{
    unsigned long count, *v = (unsigned long *)property(w->id, A_THUMBNAILS, XA_CARDINAL, &count);
    free(w->thumbs);
    w->thumb_count = count / 12;
    w->thumbs = w->thumb_count ? calloc(w->thumb_count, sizeof(*w->thumbs)) : NULL;
    if (!w->thumbs) w->thumb_count = 0;
    w->lens = 0;
    for (int i = 0; i < w->thumb_count; i++) {
        unsigned long *t = v + 12 * i;
        w->thumbs[i] = (Thumb){t[0], t[1], rectangle(t + 2), rectangle(t + 6), t[10], t[11]};
        if (t[1] == THUMB_SCREEN) w->lens = 1;
    }
    if (v) XFree(v);
}

static Win *find(Window id)
{
    Win *w = top;
    if (!id) return NULL;
    while (w && w->id != id) w = w->below;
    return w;
}

static Win *source_of(const Thumb *t)
{
    Win *w = top;
    if (t->native == THUMB_SCREEN) return NULL;
    if (t->native) return find(t->native);
    while (w && (!t->source || w->hwnd != t->source)) w = w->below;
    return w;
}

static XRectangle thumb_on_screen(const Win *w, const Thumb *t)
{
    XRectangle r = t->to;
    r.x += w->a.x + w->a.border_width, r.y += w->a.y + w->a.border_width;
    return r;
}

/* The pictures of W on other windows are to be drawn again */
static void dirty_thumbs_of(const Win *w)
{
    for (Win *v = top; v; v = v->below)
        for (int i = 0; visible(v) && i < v->thumb_count; i++)
            if (source_of(&v->thumbs[i]) == w) {
                XRectangle r = thumb_on_screen(v, &v->thumbs[i]);
                add_dirty_rect(r.x, r.y, r.width, r.height);
            }
}

static void put_above(Win *w, Window sibling)   /* W is not in the list */
{
    Win **at = &top;
    if (sibling) while (*at && (*at)->id != sibling) at = &(*at)->below;
    else while (*at) at = &(*at)->below;
    w->below = *at;
    *at = w;
}

static void take_out(Win *w)
{
    for (Win **at = &top; *at; at = &(*at)->below)
        if (*at == w) { *at = w->below; return; }
}

static void add(Window id)
{
    Win *w;
    if (id == overlay || find(id) || !(w = calloc(1, sizeof(*w)))) return;
    w->id = id, w->opacity = 1;
    if (!XGetWindowAttributes(dpy, id, &w->a)) { free(w); return; }
    w->below = top, top = w;
    if (w->a.class != InputOutput) return;
    XRenderPictFormat *format = format_of(w->a.visual);
    w->argb = format && format->type == PictTypeDirect && format->direct.alphaMask;
    XSelectInput(dpy, id, PropertyChangeMask);
    XShapeSelectInput(dpy, id, ShapeNotifyMask);
    w->damage = XDamageCreate(dpy, id, XDamageReportNonEmpty);
    read_opacity(w);
    read_glass(w);
    read_edge(w);
    read_glow(w);
    read_hwnd(w);
    read_client(w);
    read_cloaked(w);
    read_no_peek(w);
    read_transition(w);
    read_native(w);
    read_thumbs(w);
    w->seen = w->a.map_state == IsViewable;
    if (w->seen && !w->a.override_redirect) picture_of(w);
    if (visible(w)) dirty_window(w);
}

static void drop(Win *w, int destroyed)
{
    if (visible(w)) dirty_window(w);
    if (!w->ghost) dirty_thumbs_of(w);
    if (w->move) add_dirty_rect(w->drawn.x, w->drawn.y, w->drawn.width, w->drawn.height);
    take_out(w);
    forget_shape(w);
    forget_pixmap(w);
    if (!destroyed && w->damage) {
        XDamageDestroy(dpy, w->damage);
        XSelectInput(dpy, w->id, 0);
    }
    if (w->edge) XRenderFreePicture(dpy, w->edge);
    free(w->glass);
    free(w->thumbs);
    free(w);
}

/* Transitions: how windows open, close, go to the taskbar and come from there ----
 * As uDWM.dll moves them, whose numbers are the same in Vista and Windows 7: the
 * window is a square of size 1 that is turned round a point of it, then as large as
 * it was, and seen from a distance of 1 in front of its middle. */

static double now(void);

static double lasts(const Win *w)
{
    if (moves == MOVES_10 && w->move != MOVE_WAIT && w->move != MOVE_OPEN) return 175;
    return w->move == MOVE_WAIT ? 250 : w->move == MOVE_CLOSE && !w->button.width ? 166 : 250;
}

/* From 0 to 1 as T does, with these speeds at the start and at the end: the "cubic" of Windows' animation library */
static double cubic(double t, double start, double end)
{
    return start * t * (1 - t) * (1 - t) + t * t * (3 - 2 * t) - end * t * t * (1 - t);
}

/* How far W's transition is, from 0 to 1: at first fast, even, or at first slow */
static double progress(const Win *w)
{
    double t = (now() - w->began) / lasts(w);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    /* The theme says how from Windows 8 on, but uDWM.dll only takes one of four ways from it */
    if (moves == MOVES_10) return cubic(t, 2.5, 0.5);
    if (moves && w->move == MOVE_RESTORE) return cubic(t, 0.5, 2.5);
    if (moves && (w->move == MOVE_OPEN || (w->move == MOVE_MINIMIZE && moves == MOVES_81))) return cubic(t, 2.5, 0.5);
    switch (w->move) {
    case MOVE_OPEN: return sqrt(t);
    case MOVE_RESTORE: return 1 - sqrt(1 - t);
    case MOVE_CLOSE: return t * t;
    }
    return t;
}

/* Windows 10's: W only becomes larger or smaller, round its middle or the upper edge of its taskbar button */
static double transition_10(const Win *w, double to[3][3])
{
    XRectangle r = seen_part(w);
    double p = progress(w), x = r.x + r.width / 2.0, y = r.y + r.height / 2.0, size = 1, opacity = p;
    switch (w->move) {
    case MOVE_OPEN: size = 0.95 + 0.05 * p; break;
    case MOVE_CLOSE: {
        double t = (now() - w->began - 25) / 150;
        size = 1 - 0.05 * p, opacity = 1 - cubic(t < 0 ? 0 : t > 1 ? 1 : t, 2.5, 0.5);
        break;
    }
    case MOVE_MINIMIZE: size = 1 - 0.55 * p, opacity = 1 - p; break;
    case MOVE_RESTORE: size = 0.75 + 0.25 * p; break;
    default: opacity = 1;
    }
    if (w->move == MOVE_MINIMIZE || w->move == MOVE_RESTORE) x = w->button.x + w->button.width / 2.0, y = w->button.y;
    memset(to, 0, 3 * sizeof(*to));
    to[0][0] = to[1][1] = size, to[2][2] = 1;
    to[0][2] = x * (1 - size), to[1][2] = y * (1 - size);
    return opacity;
}

/* Where the points of W on the screen are now, TO their homogeneous places; the result is how much W is seen */
static double transition(const Win *w, double to[3][3])
{
    if (moves == MOVES_10) return transition_10(w, to);
    XRectangle r = seen_part(w);
    double W = r.width, H = r.height, x = r.x, y = r.y, middle_x = x + W / 2, middle_y = y + H / 2;
    double p = progress(w), opacity = 1, turn[3] = {0}, move[3] = {0}, anchor = 0.5, at[3][3];
    switch (w->move) {
    case MOVE_OPEN:
        opacity = p, turn[0] = -5 * (1 - p), move[1] = -0.017 * (1 - p), move[2] = -0.1 * (1 - p);
        break;
    case MOVE_CLOSE:
        opacity = 1 - p, turn[0] = 5 * p, turn[1] = 2 * p, anchor = 1;
        break;
    case MOVE_MINIMIZE:
    case MOVE_RESTORE: {
        double u = w->move == MOVE_RESTORE ? 1 - p : p;
        double small = w->button.width * 0.6, tall = small * H / W;
        opacity = 0.85 * (1 - u), anchor = 1;
        if (moves != MOVES_81) turn[0] = 5 * u, turn[1] = 8 * u, turn[2] = -4 * u;
        x += (w->button.x + small * 0.3 - x) * u, y += (w->button.y - tall - y) * u;
        middle_x += x - r.x, middle_y += y - r.y;   /* one looks along with the window's corner */
        W += (small - W) * u, H += (tall - H) * u;
        break;
    }
    }
    for (int i = 0; i < 3; i++) turn[i] *= M_PI / 180;
    for (int i = 0; i < 3; i++) {
        /* the corners 0, 0 and 1, 0 and 0, 1 */
        double a = i == 1, b = (i == 2) - anchor, c = 0, t;
        t = a * cos(turn[2]) - b * sin(turn[2]), b = a * sin(turn[2]) + b * cos(turn[2]), a = t;
        t = b * cos(turn[0]) - c * sin(turn[0]), c = b * sin(turn[0]) + c * cos(turn[0]), b = t;
        t = a * cos(turn[1]) + c * sin(turn[1]), c = -a * sin(turn[1]) + c * cos(turn[1]), a = t;
        a = (a + move[0]) * W + x, b = (b + anchor + move[1]) * H + y, c += move[2];
        /* Windows has the window a hundredth further away than where it fills its place */
        at[2][i] = 1.01 - c;
        at[0][i] = middle_x * at[2][i] + a - middle_x, at[1][i] = middle_y * at[2][i] + b - middle_y;
    }
    for (int i = 0; i < 3; i++) {
        double across = (at[i][1] - at[i][0]) / r.width, down = (at[i][2] - at[i][0]) / r.height;
        to[i][0] = across, to[i][1] = down, to[i][2] = at[i][0] - across * r.x - down * r.y;
    }
    return opacity;
}

/* The part of the screen that W, turned as TO says, and its shadow cover */
static XRectangle turned(const Win *w, double to[3][3])
{
    XRectangle r = seen_part(w);
    int s = shadows && w->flags & GLASS_SHADOW ? shadow_reach : 0;
    double left = 1e9, up = 1e9, right = -1e9, down = -1e9;
    for (int i = 0; i < 4; i++) {
        double x = i & 1 ? r.x + r.width + s : r.x - s, y = i & 2 ? r.y + r.height + s : r.y - s;
        double z = to[2][0] * x + to[2][1] * y + to[2][2];
        double px = (to[0][0] * x + to[0][1] * y + to[0][2]) / z, py = (to[1][0] * x + to[1][1] * y + to[1][2]) / z;
        left = fmin(left, px), right = fmax(right, px), up = fmin(up, py), down = fmax(down, py);
    }
    left = fmax(left - 1, 0), up = fmax(up - 1, 0), right = fmin(right + 2, width), down = fmin(down + 2, height);
    if (right <= left || down <= up) return (XRectangle){0, 0, 0, 0};
    return (XRectangle){(short)left, (short)up, (unsigned short)(right - left + 1), (unsigned short)(down - up + 1)};
}

/* The rows of ON that show W, turned as TO says, and its shadow, as far as they were on the screen:
 * XRender's own drawing leaves stray points where it is asked for what is beyond a picture's edge */
static XserverRegion turned_rows(const Win *w, double to[3][3], XRectangle on)
{
    XRectangle r = seen_part(w), *rows = calloc(on.height ? on.height : 1, sizeof(*rows));
    int s = shadows && w->flags & GLASS_SHADOW ? shadow_reach : 0, count = 0;
    double left = fmax(r.x - s, 0), up = fmax(r.y - s, 0);
    double right = fmin(r.x + r.width + s, width), down = fmin(r.y + r.height + s, height);
    double px[4], py[4];
    for (int i = 0; i < 4; i++) {
        double x = i == 1 || i == 2 ? right : left, y = i > 1 ? down : up;
        double z = to[2][0] * x + to[2][1] * y + to[2][2];
        px[i] = (to[0][0] * x + to[0][1] * y + to[0][2]) / z, py[i] = (to[1][0] * x + to[1][1] * y + to[1][2]) / z;
    }
    for (int row = 0; rows && row < on.height; row++) {
        double y = on.y + row + 0.5, from = 1e9, until = -1e9;
        for (int i = 0; i < 4; i++) {
            int j = (i + 1) % 4;
            if ((py[i] <= y) == (py[j] <= y)) continue;
            double x = px[i] + (px[j] - px[i]) * (y - py[i]) / (py[j] - py[i]);
            from = fmin(from, x), until = fmax(until, x);
        }
        from = fmax(ceil(from - 0.5), on.x), until = fmin(floor(until - 0.5) + 1, on.x + on.width);
        if (until > from) rows[count++] = (XRectangle){(short)from, (short)(on.y + row), (unsigned short)(until - from), 1};
    }
    XserverRegion region = XFixesCreateRegion(dpy, rows, count);
    free(rows);
    return region;
}

static void start(Win *w, int move)
{
    if (move == MOVE_MINIMIZE && !w->button.width) move = MOVE_CLOSE, w->button.width = 0;
    else if (move == MOVE_RESTORE && (!w->button.width || (w->peeked_at && now() - w->peeked_at < 500))) return;
    else if (move == MOVE_CLOSE) w->button.width = 0;
    w->move = move, w->began = now(), w->drawn = (XRectangle){0, 0, 0, 0};
}

/* A picture of W, which is no longer to be seen, in its place among the windows */
static void leave_ghost(Win *w, int move)
{
    Win *g;
    XRenderPictFormat *format = format_of(w->a.visual);
    XRenderPictureAttributes pa = {.subwindow_mode = IncludeInferiors};
    if (!w->pixmap || !format || w->lens || !(g = calloc(1, sizeof(*g)))) return;
    *g = *w;
    g->ghost = w->id, g->id = None, g->hwnd = 0, g->damage = None, g->pixmap = None;
    g->picture = XRenderCreatePicture(dpy, w->pixmap, format, CPSubwindowMode, &pa);
    g->shape = XFixesCreateRegion(dpy, NULL, 0);
    XFixesCopyRegion(dpy, g->shape, shape_of(w));
    /* W reads these again when it is back */
    w->glass = NULL, w->glass_count = 0, w->edge = None, w->thumbs = NULL, w->thumb_count = 0;
    g->below = w->below, w->below = g;
    start(g, move);
}

static Win *ghost_of(Window id)
{
    Win *g = top;
    while (g && !(id && g->ghost == id)) g = g->below;
    return g;
}

/* G, and what was in the frame that G shows */
static void drop_ghost(Win *g)
{
    Win *inner = ghost_of(g->native);
    if (inner) drop(inner, 1);
    drop(g, 1);
}

/* The next picture of all transitions; whether there are some */
static int move_windows(void)
{
    int moving = 0;
    if (flip.phase) {
        /* the windows' own animations end unseen */
        for (Win *w = top, *below; w; w = below) {
            below = w->below;
            if (!w->move) continue;
            w->move = MOVE_NONE;
            if (w->ghost && below && below == ghost_of(w->native)) below = below->below;
            if (w->ghost) drop_ghost(w);
        }
        return 0;
    }
    for (Win *w = top, *below; w; w = below) {
        below = w->below;
        if (!w->move) continue;
        add_dirty_rect(w->drawn.x, w->drawn.y, w->drawn.width, w->drawn.height);
        Win *frame = w->move == MOVE_WAIT ? frame_of(w) : NULL;
        if (frame && frame->ghost && frame->move) continue;
        if (now() - w->began >= lasts(w) || !visible(w)) {
            w->move = MOVE_NONE;
            if (w->ghost && below && below == ghost_of(w->native)) below = below->below;
            if (w->ghost) drop_ghost(w);
            else if (visible(w)) dirty_window(w);
            continue;
        }
        /* its place, for the blur too, and what it covers now */
        double to[3][3];
        int s = shadow_reach + BLUR_REACH;
        transition(w, to);
        w->drawn = turned(w, to);
        add_dirty_rect(w->a.x - s, w->a.y - s, outer_width(w) + 2 * s, outer_height(w) + 2 * s);
        add_dirty_rect(w->drawn.x, w->drawn.y, w->drawn.width, w->drawn.height);
        moving = 1;
    }
    return moving;
}

/* Aero Peek ---- */

static void read_peek(void)
{
    unsigned long count, *v = (unsigned long *)property(root, A_PEEK, XA_CARDINAL, &count);
    XWindowAttributes a;
    peek.on = count >= 6 && v[0] && composition && XGetWindowAttributes(dpy, v[5], &a);
    peek.owner = peek.on ? v[5] : None;
    if (peek.on) peek.hwnd = v[1], peek.native = v[2], peek.desktop = v[3], peek.popup = v[4];
    peek.key = peek.on && (v[0] >> 8 & 255) == 2;
    if (v) XFree(v);
}

static void end_peek(void)
{
    XDeleteProperty(dpy, root, A_PEEK);
    peek.on = peek.key = 0, peek.owner = None;
}

static int windows_key_down(void)
{
    static const KeySym syms[] = {XK_Super_L, XK_Super_R};
    char keys[32];
    XQueryKeymap(dpy, keys);
    for (int i = 0; i < 2; i++) {
        KeyCode code = XKeysymToKeycode(dpy, syms[i]);
        if (code && keys[code / 8] >> code % 8 & 1) return 1;
    }
    return 0;
}

/* W, or the Linux window that it is the frame of, is looked at */
static int looked_at(const Win *w)
{
    if (!peek.on) return 0;
    if (peek.native && (w->id == peek.native || w->native == peek.native)) return 1;
    return w->hwnd && (w->hwnd == peek.hwnd || w->hwnd == peek.popup);
}

/* W goes with the desktop, or stays above everything as the taskbar does */
static int stays(const Win *w)
{
    return w->no_peek || (w->hwnd && w->hwnd == peek.desktop);
}

static void read_snap(void)
{
    unsigned long count, *v = (unsigned long *)property(root, A_SNAP, XA_CARDINAL, &count);
    int on = count >= 8 && v[0] && composition && v[6] > 24 && v[7] > 24;
    double t = (now() - snap.moved) / 200;
    if (on) {
        double to[4] = {(int)v[4], (int)v[5], (int)v[4] + (double)v[6], (int)v[5] + (double)v[7]};
        int fresh = !snap.on && snap.seen <= 0;
        snap.hwnd = v[1], snap.x = (int)v[2], snap.y = (int)v[3];
        for (int i = 0; i < 4; i++) {
            double at = t >= 1 ? snap.to[i] : snap.from[i] + (snap.to[i] - snap.from[i]) * t;
            snap.from[i] = fresh ? i % 2 ? snap.y : snap.x : at, snap.to[i] = to[i];
        }
        snap.moved = now();
        if (!snap.on) snap.rippled = now();
    }
    if (on != snap.on) snap.on = on, snap.seen_from = snap.seen, snap.faded = now();
    if (v) XFree(v);
}

/* The sheet's next picture; whether there will be another one */
static int move_snap(void)
{
    if (!snap.on && snap.seen <= 0 && !snap.rippled) return 0;
    double t = fmin((now() - snap.moved) / 200, 1), fade = fmin((now() - snap.faded) / (snap.on ? 100 : 200), 1), edge[4];
    double seen = snap.seen_from + (snap.on - snap.seen_from) * fade;
    int s = shadow_reach + 2;
    for (int i = 0; i < 4; i++) edge[i] = snap.from[i] + (snap.to[i] - snap.from[i]) * t;
    XRectangle r = {(short)edge[0], (short)edge[1], (unsigned short)(edge[2] - edge[0]), (unsigned short)(edge[3] - edge[1])};
    if (seen != snap.seen || memcmp(&r, &snap.drawn, sizeof(r))) {
        if (snap.seen > 0) add_dirty_rect(snap.drawn.x - s, snap.drawn.y - s, snap.drawn.width + 2 * s, snap.drawn.height + 2 * s);
        add_dirty_rect(r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s);
        snap.seen = seen, snap.drawn = r;
    }
    if (snap.rippled) {
        add_dirty_rect(snap.rings.x, snap.rings.y, snap.rings.width, snap.rings.height);
        if (now() - snap.rippled >= 200) snap.rippled = 0;
        else {
            snap.rings.width = parts[PART_RIPPLE].w, snap.rings.height = parts[PART_RIPPLE].h / 12;
            snap.rings.x = snap.x - snap.rings.width / 2, snap.rings.y = snap.y - snap.rings.height / 2;
            add_dirty_rect(snap.rings.x, snap.rings.y, snap.rings.width, snap.rings.height);
        }
    }
    return t < 1 || fade < 1 || snap.rippled;
}

/* The next picture of windows that turn to glass or back; whether there are some. All of them take a fifth of a
 * second, but where another window is looked at than before it goes faster. */
static int peek_windows(void)
{
    static int was_on;
    int turning = 0, sheets = 0;
    for (Win *w = top; w; w = w->below) {
        Win *frame = NULL;
        int minimized = w->a.map_state != IsViewable && !w->ghost;
        int hide = peek.on && !looked_at(w) && !stays(w);
        if (hide && w->id && (frame = frame_of(w))) hide = !looked_at(frame) && !stays(frame);
        if (minimized && !w->peeked) {
            if (!peek.on || hide || stays(w) || !w->picture || !(looked_at(w) || (frame = frame_of(w)))) { w->sheet = w->hidden = 0; continue; }
            w->peeked = 1, w->sheet = 1, w->hidden = 1;
        } else if (!minimized) w->peeked = 0;
        if (!peek.on && w->peeked) hide = 1;
        if (hide != w->hidden) {
            w->hidden = hide;
            w->sheet_from = w->sheet, w->sheet_began = now();
            w->sheet_lasts = peek.on == was_on ? 150 : 200;
        }
        double t = (now() - w->sheet_began) / (w->sheet_lasts ? w->sheet_lasts : 1), sheet = w->sheet;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        w->sheet = w->sheet_from + (w->hidden - w->sheet_from) * t;
        if (w->sheet != w->hidden) turning = 1;
        if (w->sheet != sheet) dirty_window(w);
        if (w->peeked) w->peeked_at = now();
        if (w->peeked && w->hidden && w->sheet == 1) w->peeked = 0, w->sheet = w->hidden = 0;
        if (w->sheet > 0) sheets = 1;
    }
    was_on = peek.on;
    /* the window is among the sheets until they are that, else it would jump to the front */
    int raised = peek.on && peek.hwnd && !turning && sheets;
    if (raised != peek.raised) {
        peek.raised = raised;
        for (Win *w = top; w; w = w->below) if (visible(w) && !w->hidden) dirty_window(w);
    }
    return turning;
}

/* Flip 3D ---- */

static double part_of_time(double began, double lasts_)
{
    double t = lasts_ > 0 ? (now() - began) / lasts_ : 1;
    return t < 0 ? 0 : t > 1 ? 1 : t;
}

/* How far the windows are from their places on the screen, 0, to the ones behind each other, 1 */
static double flip_view(void)
{
    double t = part_of_time(flip.began, flip.lasts);
    return flip.phase == 1 ? flip.from + (1 - flip.from) * t : flip.from * (1 - t);
}

static void read_flip(void)
{
    unsigned long count, *v = (unsigned long *)property(root, A_FLIP, XA_CARDINAL, &count);
    XWindowAttributes a;
    int phase = count >= 10 && v[0] <= 2 && composition && !flat && XGetWindowAttributes(dpy, v[5], &a) ? v[0] : 0;
    if (phase && phase != flip.phase) {
        double view = flip.phase ? flip_view() : 0;
        flip.from = view, flip.phase = phase, flip.began = now();
        flip.lasts = 250 * (phase == 1 ? 1 - view : view);
        if (phase == 1) flip.flipped = 0, flip.serial = v[1];
    } else if (!phase && flip.phase && flip.phase != 3) {
        flip.phase = 3, flip.over = now();
        if (flip.lasts > 0) flip.from = 0;
    }
    if (phase) {
        flip.owner = v[5], flip.desktop = v[4];
        flip.work = (XRectangle){(short)v[6], (short)v[7], (unsigned short)(v[8] ? v[8] : 1), (unsigned short)(v[9] ? v[9] : 1)};
        flip.count = 0;
        for (unsigned long i = 10; i + 1 < count && flip.count < FLIPS; i += 2, flip.count++)
            flip.items[flip.count].hwnd = v[i], flip.items[flip.count].native = v[i + 1];
        if (v[1] != flip.serial) flip.serial = v[1], flip.back = v[2], flip.flip_lasts = v[3], flip.flipped = now();
    }
    if (v) XFree(v);
}

/* The window of the frame or the program that stands at PLACE */
static Win *flip_window(int place)
{
    Win *w = NULL;
    if (flip.items[place].native && (w = find(flip.items[place].native))) {
        Win *frame = frame_of(w);
        return frame ? frame : w;
    }
    for (w = top; w && !(w->hwnd && w->hwnd == flip.items[place].hwnd); w = w->below);
    return w;
}

/* Whether the screen is Flip 3D's. After the way back the chosen window has to come to the front first, or else the others
 * would be above it for a moment. */
static int flipping(void)
{
    if (!flip.phase) return 0;
    if (flip.phase == 3) {
        int wait = now() - flip.over < 200;
        if (wait && flip.count && flip.items[0].hwnd != flip.desktop) {
            Win *first = flip_window(0), *other = NULL;
            for (Win *w = top; w && first && w != first && !other; w = w->below)
                for (int i = 1; i < flip.count && !other; i++)
                    if (visible(w) && flip.items[i].hwnd != flip.desktop && flip_window(i) == w) other = w;
            wait = first && (other || first->a.map_state != IsViewable);
        }
        if (!wait) {
            flip.phase = 0;
            for (Win *w = top; w; w = w->below) w->peeked_at = now(), w->move = MOVE_NONE;
        }
    }
    return 1;
}

/* The windows with the one that is looked at in front of the sheets, for as long as they are drawn; the order that they
 * have is the result, for in_order */
static Win **raise_looked_at(void)
{
    Win **was, **now_, *w;
    int count = 0, n = 0;
    if (!peek.raised) return NULL;
    for (w = top; w; w = w->below) count++;
    was = calloc(2 * count + 1, sizeof(*was));
    if (!was) return NULL;
    for (w = top; w; w = w->below) was[n++] = w;
    now_ = was + count + 1, n = 0;
#define LOOKED(w) (looked_at(w) || (frame_of(w) && looked_at(frame_of(w))))
    int first = 0;
    while (first < count && !was[first]->hidden) first++;
    for (int i = 0; i < first; i++) now_[n++] = was[i];
    for (int i = first; i < count; i++) if (LOOKED(was[i])) now_[n++] = was[i];
    for (int i = first; i < count; i++) if (!LOOKED(was[i])) now_[n++] = was[i];
#undef LOOKED
    top = now_[0];
    for (int i = 0; i < count; i++) now_[i]->below = i + 1 < count ? now_[i + 1] : NULL;
    return was;
}

static void in_order(Win **was)
{
    if (!was) return;
    top = was[0];
    for (int i = 0; was[i]; i++) was[i]->below = was[i + 1];
    free(was);
}

static void configure(const XConfigureEvent *e)
{
    Win *w;
    if (e->window == root) return;
    if (!(w = find(e->window))) return;
    int moved = w->a.x != e->x || w->a.y != e->y;
    int sized = w->a.width != e->width || w->a.height != e->height || w->a.border_width != e->border_width;
    Win *old_below = w->below;
    int was = visible(w);
    if (was && (moved || sized)) dirty_window(w);
    take_out(w);
    put_above(w, e->above);
    w->a.x = e->x, w->a.y = e->y, w->a.width = e->width, w->a.height = e->height;
    w->a.border_width = e->border_width;
    /* (an unmapped window has no new pixmap: the kept one stays) */
    if (sized && w->a.map_state == IsViewable) {
        forget_pixmap(w);
        if (was && !w->a.override_redirect) picture_of(w);
    }
    if (moved || sized) forget_shape(w);
    if (was && (moved || sized || w->below != old_below)) dirty_window(w);
}

static void damaged(const XDamageNotifyEvent *e)
{
    Win *w = find(e->drawable);
    if (!w) return;
    if (!w->seen) {
        w->seen = 1;
        XDamageSubtract(dpy, w->damage, None, None);
        if (visible(w)) {
            /* (a frame that the window manager hid is shown by it before Wine knows) */
            if (w->said == MOVE_OPEN || w->said == MOVE_RESTORE) start(w, w->said);
            else if (w->said == MOVE_MINIMIZE) start(w, MOVE_RESTORE);
            dirty_window(w);
            /* asked for now: it cannot be once the window is minimized */
            if (!w->a.override_redirect) picture_of(w);
            dirty_thumbs_of(w);
        } else if (w->cloaked) dirty_thumbs_of(w);
        return;
    }
    if (visible(w) || w->cloaked) dirty_thumbs_of(w);
    XserverRegion parts = XFixesCreateRegion(dpy, NULL, 0);
    XDamageSubtract(dpy, w->damage, None, parts);
    XFixesTranslateRegion(dpy, parts, w->a.x + w->a.border_width, w->a.y + w->a.border_width);
    if (visible(w)) add_dirty(parts);
    else XFixesDestroyRegion(dpy, parts);
}

/* What is under all windows: the root's picture, or black */
static Picture background_picture(void)
{
    if (background) return background;
    XRenderPictureAttributes pa = {.repeat = RepeatNormal};
    Atom names[] = {A_ROOT_PIXMAP, A_SETROOT};
    for (int i = 0; i < 2 && !background; i++) {
        unsigned long count, *v = (unsigned long *)property(root, names[i], XA_PIXMAP, &count);
        if (count && v[0])
            background = XRenderCreatePicture(dpy, v[0], format_of(DefaultVisual(dpy, screen)), CPRepeat, &pa);
        if (v) XFree(v);
    }
    if (!background) {
        XRenderColor black = {0, 0, 0, 0xffff};
        background = XRenderCreateSolidFill(dpy, &black);
    }
    return background;
}

/* A quarter of a soft shadow, SHADOW * 2 on a side, as an alpha mask: the
 * integral of a bell curve along each axis. */
static Picture make_shadow_corner(void)
{
    enum { N = SHADOW * 2 };
    double run[N];
    unsigned char *bits = calloc(N, N);
    for (int i = 0; i < N; i++) run[i] = 0.5 * (1 + erf((i + 0.5 - SHADOW) / (SHADOW * 0.62)));
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) bits[y * N + x] = (unsigned char)(255 * run[x] * run[y] + 0.5);
    XImage *image = XCreateImage(dpy, DefaultVisual(dpy, screen), 8, ZPixmap, 0, (char *)bits, N, N, 8, N);
    Pixmap pixmap = XCreatePixmap(dpy, root, N, N, 8);
    GC gc = XCreateGC(dpy, pixmap, 0, NULL);
    XPutImage(dpy, pixmap, gc, image, 0, 0, 0, 0, N, N);
    XRenderPictureAttributes pa = {.repeat = RepeatPad};
    Picture p = XRenderCreatePicture(dpy, pixmap, XRenderFindStandardFormat(dpy, PictStandardA8), CPRepeat, &pa);
    XFreeGC(dpy, gc);
    XFreePixmap(dpy, pixmap);
    XDestroyImage(image);
    return p;
}

/* A strip of a theme's shadow: SIZE pixels of P from FROM on at X, Y, or, with
 * STRETCH, the one there over SIZE pixels; along the edge that is horizontal or not */
static void draw_shadow_strip(Picture p, int horizontal, int from, int size, int stretch, int x, int y, int thick)
{
    double step = stretch ? 0.5 / size : 1;
    XTransform t = {{{XDoubleToFixed(horizontal ? step : 1), 0, XDoubleToFixed(horizontal ? from : 0)},
                     {0, XDoubleToFixed(horizontal ? 1 : step), XDoubleToFixed(horizontal ? 0 : from)},
                     {0, 0, XDoubleToFixed(1)}}};
    if (size <= 0) return;
    XRenderSetPictureTransform(dpy, p, &t);
    XRenderComposite(dpy, PictOpOver, p, None, buffer, 0, 0, 0, 0, x, y, horizontal ? size : thick,
                     horizontal ? thick : size);
}

/* The shadow of a W x H rectangle at X, Y as Windows' compositor lays its
 * theme's pictures round it: they reach one and a half pixel into the window */
static void draw_theme_shadow(int x, int y, int w, int h, int inactive)
{
    for (int side = 0; side < 4; side++) {
        int across = side == SIDE_TOP || side == SIDE_BOTTOM, W = theme_shadow[inactive][side].w;
        int H = theme_shadow[inactive][side].h, first = theme_shadow[inactive][side].first;
        int last = theme_shadow[inactive][side].last, size = across ? W : H, at, end;
        Picture p = theme_shadow[inactive][side].picture;
        if (!p) continue;
        /* the pictures have been moved by half a pixel, and are a pixel larger */
        if (across) at = x - theme_shadow[inactive][SIDE_LEFT].w + 2, end = x + w + theme_shadow[inactive][SIDE_RIGHT].w - 2;
        else at = y + 1, end = y + h - 2;
        if (end - at < first + last) first = (end - at) / 2, last = end - at - first;
        if (end <= at) continue;
        int px = side == SIDE_LEFT ? x - W + 2 : x + w - 2, py = side == SIDE_TOP ? y - H + 2 : y + h - 2;
        int thick = side == SIDE_TOP ? H - 1 : across ? H : W;   /* the row below is the sides' */
        draw_shadow_strip(p, across, 0, first, 0, across ? at : px, across ? py : at, thick);
        draw_shadow_strip(p, across, size / 2, end - at - first - last, 1, across ? at + first : px,
                          across ? py : at + first, thick);
        draw_shadow_strip(p, across, size - last - !across, last, 0, across ? end - last : px, across ? py : end - last, thick);
    }
}

/* The shadow of a W x H rectangle at X, Y: without a theme's pictures in four
 * mirrored quarters */
static void draw_shadow(const Win *win, int x, int y, int w, int h)
{
    int half_w = w / 2, half_h = h / 2;
    if (win->flags & GLASS_MAXIMIZED) return;
    if (theme_shadow[0][SIDE_TOP].picture) {
        draw_theme_shadow(x, y, w, h, !!(win->flags & GLASS_INACTIVE));
        return;
    }
    y += SHADOW_DOWN;
    for (int i = 0; i < 4; i++) {
        int right = i & 1, down = i & 2;
        int part_w = (right ? w - half_w : half_w) + SHADOW, part_h = (down ? h - half_h : half_h) + SHADOW;
        int px = right ? x + half_w : x - SHADOW, py = down ? y + half_h : y - SHADOW;
        XTransform t = {{{XDoubleToFixed(right ? -1 : 1), 0, XDoubleToFixed(right ? part_w : 0)},
                         {0, XDoubleToFixed(down ? -1 : 1), XDoubleToFixed(down ? part_h : 0)},
                         {0, 0, XDoubleToFixed(1)}}};
        XRenderSetPictureTransform(dpy, shadow_corner, &t);
        XRenderComposite(dpy, PictOpOver, shadow_black, shadow_corner, buffer, 0, 0, 0, 0, px, py, part_w, part_h);
    }
}

static void set_scale(Picture p, double scale)
{
    XTransform t = {{{XDoubleToFixed(scale), 0, 0}, {0, XDoubleToFixed(scale), 0}, {0, 0, XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(dpy, p, &t);
}

/* Colour the smallest of the blurred pictures as Windows 7 does. XRender takes
 * 0.3, 0.59 and 0.11 of the colours for the brightness, so that the picture is
 * first multiplied by what makes 0.2126, 0.7152 and 0.0722 of them, with the
 * largest factor 1. */
static void draw_mix(int w, int h, int inactive)
{
    static Picture weights, grey;
    static const double even[3] = {0.5, 0.5, 0.5};
    static const double weight[3] = {0.2126 / 0.3 * 0.59 / 0.7152, 1, 0.0722 / 0.11 * 0.59 / 0.7152};
    Picture small = scratch_picture[BLUR_STEPS];
    XRenderColor add = mix.add[inactive];

    if (!weights) weights = solid(weight, 1, 1), grey = solid(even, 1, 0);
    set_scale(small, 1);
    XRenderComposite(dpy, PictOpSrc, small, weights, mix.light, 0, 0, 0, 0, 0, 0, w, h);
    XRenderComposite(dpy, PictOpHSLColor, grey, None, mix.light, 0, 0, 0, 0, 0, 0, w, h);
    XRenderFillRectangle(dpy, PictOpInReverse, small, &mix.keep[inactive], 0, 0, w, h);
    XRenderComposite(dpy, PictOpAdd, mix.glow, mix.light, small, 0, 0, 0, 0, 0, 0, w, h);
    XRenderFillRectangle(dpy, PictOpAdd, small, &add, 0, 0, w, h);
}

/* Blur the buffer at R, on the screen, within CLIP, and tint it; USER: with the
 * user's window colour, 1, or 2 on an inactive window; PLAIN: only tint it */
static void draw_blur(XRectangle r, XserverRegion clip, uint32_t tint, int user, int plain)
{
    int mixed = user && mix.on;
    if (sheer) {
        /* Windows 7's is weaker than its colour over a blur */
        double alpha = mixed ? 0.6 : 1, light = mixed ? 0.34 : 1;
        if (mixed) tint = user_tint[0];
        XRenderColor c = {(tint >> 16 & 255) * 257 * light, (tint >> 8 & 255) * 257 * light, (tint & 255) * 257 * light, (tint >> 24) * 257 * alpha};
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
        XRenderFillRectangle(dpy, PictOpOver, buffer, &c, r.x, r.y, r.width, r.height);
        return;
    }
    if (plain || tint >> 24 == 255) {
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
        goto colour;
    }
    int left = r.x - BLUR_REACH, up = r.y - BLUR_REACH, right = r.x + r.width + BLUR_REACH;
    int bottom = r.y + r.height + BLUR_REACH, w, h;
    if (left < 0) left = 0;
    if (up < 0) up = 0;
    /* on the coarsest picture's grid, or the blur would swim when a window moves */
    left &= ~((1 << BLUR_STEPS) - 1), up &= ~((1 << BLUR_STEPS) - 1);
    if (right > width) right = width;
    if (bottom > height) bottom = height;
    w = right - left, h = bottom - up;
    if (w <= 0 || h <= 0) return;
    XFixesSetPictureClipRegion(dpy, behind, 0, 0, None);
    set_scale(scratch_picture[0], 1);
    XRenderComposite(dpy, PictOpSrc, behind, None, scratch_picture[0], left, up, 0, 0, 0, 0, w, h);
    /* The last row and column again beyond the edge: the pictures are larger than this part */
    XRenderComposite(dpy, PictOpSrc, behind, None, scratch_picture[0], right - 1, up, 0, 0, w, 0, 1, h);
    XRenderComposite(dpy, PictOpSrc, behind, None, scratch_picture[0], left, bottom - 1, 0, 0, 0, h, w, 1);
    for (int i = 0; i < BLUR_STEPS; i++) {
        set_scale(scratch_picture[i], 2);
        XRenderComposite(dpy, PictOpSrc, scratch_picture[i], None, scratch_picture[i + 1], 0, 0, 0, 0, 0, 0,
                         (w >> (i + 1)) + 1, (h >> (i + 1)) + 1);
    }
    if (mixed) draw_mix((w >> BLUR_STEPS) + 1, (h >> BLUR_STEPS) + 1, user == 2);
    for (int i = BLUR_STEPS; i > 0; i--) {
        set_scale(scratch_picture[i], 0.5);
        if (i > 1)
            XRenderComposite(dpy, PictOpSrc, scratch_picture[i], None, scratch_picture[i - 1], 0, 0, 0, 0, 0, 0,
                             (w >> (i - 1)) + 1, (h >> (i - 1)) + 1);
    }
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
    XRenderComposite(dpy, PictOpSrc, scratch_picture[1], None, buffer, r.x - left, r.y - up, 0, 0, r.x, r.y, r.width,
                     r.height);
colour:
    if (tint >> 24 && !mixed) {
        XRenderColor c = {(tint >> 16 & 255) * 257, (tint >> 8 & 255) * 257, (tint & 255) * 257, (tint >> 24) * 257};
        XRenderFillRectangle(dpy, PictOpOver, buffer, &c, r.x, r.y, r.width, r.height);
    }
}

static int region_empty(XserverRegion region)
{
    int count = 0;
    XRectangle *r = XFixesFetchRegion(dpy, region, &count);
    if (r) XFree(r);
    return !count;
}

static XRectangle glass_on_screen(const Win *w, int i)
{
    XRectangle r = w->glass[i];
    r.x += w->a.x + w->a.border_width, r.y += w->a.y + w->a.border_width;
    return r;
}

/* On Vista maximized windows are dark, and so is the taskbar's glass while one
 * is on its screen: the middle of it is over or beside the taskbar. */
static void find_dark(void)
{
    for (Win *w = top; w; w = w->below) {
        int dark = dark_tint && (w->flags & GLASS_SHADOW) && (w->flags & GLASS_MAXIMIZED);
        if (dark_tint && w->flags & GLASS_TRANSITION && visible(w))
            for (Win *m = top; m && !dark; m = m->below) {
                int x = m->a.x + outer_width(m) / 2 - w->a.x, y = m->a.y + outer_height(m) / 2 - w->a.y;
                dark = m->flags & GLASS_SHADOW && m->flags & GLASS_MAXIMIZED && visible(m) &&
                       ((x >= 0 && x < outer_width(w)) || (y >= 0 && y < outer_height(w)));
            }
        if (dark == w->dark) continue;
        w->dark = dark;
        if (visible(w)) add_dirty_rect(w->a.x, w->a.y, outer_width(w), outer_height(w));
    }
}

/* The colour of W's glass. A dark taskbar has that of the inactive windows,
 * 55% of the window colour where a maximized window has 75%. */
static uint32_t tint_of(const Win *w)
{
    if (!w->dark) return w->tint;
    if (w->flags & GLASS_MAXIMIZED) return dark_tint;
    uint32_t tint = dark_tint & 0xff000000;
    for (int i = 0; i < 24; i += 8) tint |= ((dark_tint >> i & 255) * 55 + 37) / 75 << i;
    return tint;
}

/* Whether W's glass is a blurred picture, not only a colour */
static int blurs(const Win *w)
{
    return w->glass_count && !(flat && !(w->flags & GLASS_BLUR)) && tint_of(w) >> 24 != 255;
}

/* A lens is drawn from what lies beneath it now: with a change there, all of that and the lens */
static void spread_to_lenses(void)
{
    for (Win *w = top; w; w = w->below)
        for (int i = 0; w->lens && visible(w) && i < w->thumb_count; i++) {
            const Thumb *t = &w->thumbs[i];
            if (t->native != THUMB_SCREEN) continue;
            XRectangle both[2] = {thumb_on_screen(w, t), t->part};
            XserverRegion all = XFixesCreateRegion(dpy, both, 2), hit = XFixesCreateRegion(dpy, NULL, 0);
            XFixesIntersectRegion(dpy, hit, all, dirty);
            if (!region_empty(hit)) XFixesUnionRegion(dpy, dirty, dirty, all);
            XFixesDestroyRegion(dpy, all);
            XFixesDestroyRegion(dpy, hit);
        }
}

/* Glass shows a change nearby in all of its blur: draw such glass again whole,
 * and with it all that the blur takes in, which else had the window's own
 * picture from the last time, not what lies beneath. */
static void spread_dirty(void)
{
    spread_to_lenses();
    for (int again = 1, passes = 0; again && passes < 4; passes++) {
        again = 0;
        for (Win *w = top; w; w = w->below) {
            if (!visible(w) || !blended(w) || w->move) continue;
            for (int i = 0; i < w->glass_count; i++) {
                XRectangle r = glass_on_screen(w, i), near = {r.x - BLUR_REACH, r.y - BLUR_REACH,
                                                              r.width + 2 * BLUR_REACH, r.height + 2 * BLUR_REACH};
                XserverRegion hit = XFixesCreateRegion(dpy, &near, 1);
                XserverRegion rest = XFixesCreateRegion(dpy, NULL, 0);
                XFixesIntersectRegion(dpy, hit, hit, dirty);
                XserverRegion all = XFixesCreateRegion(dpy, blurs(w) ? &near : &r, 1);
                XFixesSubtractRegion(dpy, rest, all, dirty);
                if (!region_empty(rest) && !region_empty(hit)) {
                    XFixesUnionRegion(dpy, dirty, dirty, all);
                    again = 1;
                }
                XFixesDestroyRegion(dpy, all);
                XFixesDestroyRegion(dpy, hit);
                XFixesDestroyRegion(dpy, rest);
            }
        }
    }
}

static Picture mask_of(int percent)
{
    if (percent < 0 || percent >= 100) return None;
    if (!opacity_mask[percent]) {
        XRenderColor c = {0, 0, 0, (unsigned short)(percent * 0xffff / 100)};
        opacity_mask[percent] = XRenderCreateSolidFill(dpy, &c);
    }
    return opacity_mask[percent];
}

/* A piece of the atlas, stretched */
static void draw_piece(int u, int v, int uw, int vh, int x, int y, int w, int h, Picture mask)
{
    if (uw <= 0 || vh <= 0 || w <= 0 || h <= 0) return;
    XTransform t = {{{XDoubleToFixed((double)uw / w), 0, XDoubleToFixed(u)},
                     {0, XDoubleToFixed((double)vh / h), XDoubleToFixed(v)}, {0, 0, XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(dpy, atlas, &t);
    XRenderComposite(dpy, PictOpOver, atlas, mask, buffer, 0, 0, 0, 0, x, y, w, h);
}

/* Windows 7's light in the upper left corner of glass, or the same in the upper right one */
static void draw_light(int state, int right, int x, int y, int w, Picture mask)
{
    int pw = parts[PART_LIGHT].w, ph = parts[PART_LIGHT].h / 2, u = parts[PART_LIGHT].x, v = parts[PART_LIGHT].y + state * ph;
    XTransform t = {{{XDoubleToFixed(right ? -1 : 1), 0, XDoubleToFixed(right ? u + pw : u)},
                     {0, XDoubleToFixed(1), XDoubleToFixed(v)}, {0, 0, XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(dpy, atlas, &t);
    XRenderComposite(dpy, PictOpOver, atlas, mask, buffer, 0, 0, 0, 0, right ? x + w - pw : x, y, pw, ph);
}

static void draw_pieces(const int *us, const int *xs, int columns, const int *vs, const int *ys, int rows)
{
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < columns; i++)
            draw_piece(us[i], vs[j], us[i + 1] - us[i], vs[j + 1] - vs[j], xs[i], ys[j], xs[i + 1] - xs[i],
                       ys[j + 1] - ys[j], None);
}

/* An edge of the frame: a part in one of its two states, its margins unstretched.
 * The theme's pictures have their outermost pixels twice, which are not drawn. */
static void draw_edge(int part, int state, int x, int y, int w, int h, int left, int right, int up, int down)
{
    int uw = parts[part].w - 2, vh = parts[part].h / 2, u = parts[part].x + 1, v = parts[part].y + state * vh + 1;
    vh -= 2;
    /* a narrow frame keeps its outer line */
    if (part == PART_RIGHT || part == PART_SMALL_RIGHT - !vista) { if (right > w) right = w; if (left > w - right) left = w - right; }
    else { if (left > w) left = w; if (right > w - left) right = w - left; }
    if (part == PART_BOTTOM) { if (down > h) down = h; if (up > h - down) up = h - down; }
    else { if (up > h) up = h; if (down > h - up) down = h - up; }
    int us[] = {u, u + left, u + uw - right, u + uw}, vs[] = {v, v + up, v + vh - down, v + vh};
    int xs[] = {x, x + left, x + w - right, x + w}, ys[] = {y, y + up, y + h - down, y + h};
    draw_pieces(us, xs, 3, vs, ys, 3);
}

/* The right and the lower edge of a window that has no caption: its frame is a
 * pixel narrower, into which the two lines round what is inside are drawn together. */
static void draw_thin_edges(int state, int x, int y, int w, int h, XRectangle in)
{
    int right = in.x + in.width, bottom = in.y + in.height;
    XRenderSetPictureFilter(dpy, atlas, FilterBilinear, NULL, 0);
    for (int i = 0; i < 2; i++) {
        int part = i ? PART_BOTTOM : PART_RIGHT, uw = parts[part].w - 2, vh = parts[part].h / 2 - 2;
        int u = parts[part].x + 1, v = parts[part].y + state * (vh + 2) + 1;
        if (i) {
            int us[] = {u, u + 9, u + uw - 8, u + uw - 6, u + uw}, vs[] = {v, v + 2, v + vh - 6, v + vh};
            int xs[] = {x, x + 9, x + right, x + right + 1, x + w}, ys[] = {y + bottom, y + bottom + 1, y + bottom + 1, y + h};
            draw_pieces(us, xs, 4, vs, ys, 3);
        } else {
            int us[] = {u, u + 2, u + uw - 6, u + uw}, vs[] = {v, v + vh};
            int xs[] = {x + right, x + right + 1, x + right + 1, x + w}, ys[] = {y + in.y, y + bottom};
            draw_pieces(us, xs, 3, vs, ys, 1);
        }
    }
    XRenderSetPictureFilter(dpy, atlas, FilterNearest, NULL, 0);
}

/* Windows 8's frame: a line round the window and a fainter one round what is
 * inside, as dark as in its theme's pictures. The buttons are Wine's. */
static void draw_flat_frame(Win *w, XserverRegion own)
{
    XRectangle seen = seen_part(w);
    int inactive = !!(w->flags & GLASS_INACTIVE), x = seen.x, y = seen.y, W = seen.width, H = seen.height;
    XRenderColor outer = {0, 0, 0, (inactive ? 0x1a : 0x3c) * 257}, inner = {0, 0, 0, (inactive ? 0x12 : 0x26) * 257};
    XRectangle in = {w->inside.x + outset(w), w->inside.y + outset(w), w->inside.width, w->inside.height};
    /* Windows 10's line is in the window's picture */
    if (!(w->flags & GLASS_SHADOW) || w->flags & GLASS_CLEAR) return;
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
    if (w->flags & GLASS_MAXIMIZED) {
        /* only the line under the title bar is on the screen */
        XRectangle under = {x + in.x, y + in.y - 1, in.width, 1};
        if (in.width && in.y > 2) XRenderFillRectangles(dpy, PictOpOver, buffer, &inner, &under, 1);
        return;
    }
    XRectangle edge[4] = {{x, y, W, 1}, {x, y + H - 1, W, 1}, {x, y + 1, 1, H - 2}, {x + W - 1, y + 1, 1, H - 2}};
    XRenderFillRectangles(dpy, PictOpOver, buffer, &outer, edge, 4);
    if (!in.width || !in.height || in.x < 2 || in.y < 2) return;
    int l = x + in.x - 1, t = y + in.y - 1, iw = in.width + 2, ih = in.height + 2;
    XRectangle line[4] = {{l, t, iw, 1}, {l, t + ih - 1, iw, 1}, {l, t + 1, 1, ih - 2}, {l + iw - 1, t + 1, 1, ih - 2}};
    XRenderFillRectangles(dpy, PictOpOver, buffer, &inner, line, 4);
}

/* The lights on W's glass, then the frame's edges; OWN is W's visible part. */
static void draw_lights(Win *w, XserverRegion own)
{
    int state = w->flags & GLASS_INACTIVE ? 1 : 0, lit = state + (w->flags & GLASS_MAXIMIZED ? 2 : 0), o = outset(w), x = w->a.x - o, y = w->a.y - o;
    int width_ = outer_width(w) + 2 * o, height_ = outer_height(w) + 2 * o;
    XserverRegion glass = XFixesCreateRegion(dpy, w->glass, w->glass_count);
    XFixesTranslateRegion(dpy, glass, w->a.x + w->a.border_width, w->a.y + w->a.border_width);
    XFixesIntersectRegion(dpy, glass, glass, own);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, glass);
    XFixesDestroyRegion(dpy, glass);
    XRenderComposite(dpy, PictOpOver, streaks, mask_of(parts[PART_STREAKS].opacity[lit]), buffer, x, y, 0, 0, x, y,
                     width_, height_);
    if (!(w->flags & GLASS_SHADOW)) return;
    for (int i = 0; i < 2; i++) {
        int part = i && vista ? PART_LIGHT_RIGHT : PART_LIGHT, pw = parts[part].w, ph = parts[part].h / 2;
        if (!vista) draw_light(state, i, x, y, width_, mask_of(parts[part].opacity[lit]));
        else draw_piece(parts[part].x, parts[part].y + state * ph, pw, ph, i ? x + width_ - pw : x, y, pw, ph,
                   mask_of(parts[part].opacity[lit]));
    }
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
    XRectangle in = {w->inside.x + o, w->inside.y + o, w->inside.width, w->inside.height};
    int top_part = vista ? PART_TOP_VISTA : PART_TOP_WIN7, right = in.x + in.width, bottom = in.y + in.height;
    if (!in.width || !in.height) {
        /* glass all over: only the outer edges */
        if (w->flags & (GLASS_MAXIMIZED | GLASS_SMALL) || width_ < 24 || height_ < 24) return;
        in = (XRectangle){5, 5, (unsigned short)(width_ - 10), (unsigned short)(height_ - 10)};
        right = in.x + in.width, bottom = in.y + in.height;
    }
    if (w->flags & GLASS_MAXIMIZED) {
        /* only the two lines above what is inside are on the screen */
        const int u = parts[top_part].x + 1, v = parts[top_part].y + (state + 1) * (parts[top_part].h / 2) - 3;
        if (in.y >= 2 && parts[top_part].w > 20)
            draw_piece(u + 9, v, parts[top_part].w - 20, 2, x + in.x, y + in.y - 2, in.width, 2, None);
        return;
    }
    if (w->flags & GLASS_SMALL) {
        int seven = !vista;
        draw_edge(PART_SMALL_LEFT - seven, state, x, y + in.y, in.x, in.height, 2, 3, 0, 0);
        draw_edge(PART_SMALL_RIGHT - seven, state, x + right, y + in.y, width_ - right, in.height, 3, 2, 0, 0);
        /* both corners' two outer and three inner lines, and what is between them */
        for (int i = 0; i < 2 && in.x >= 5 && width_ - right >= 5; i++) {
            int part = (i ? PART_SMALL_BOTTOM : PART_SMALL_TOP) - seven, w = parts[part].w - 2, h = parts[part].h / 2 - 2;
            int u = parts[part].x + 1, v = parts[part].y + state * (h + 2) + 1, t = i ? y + bottom : y, b = i ? y + height_ : y + in.y;
            int us[] = {u, u + 2, u + 4, u + 7, u + w - 7, u + w - 4, u + w - 2, u + w};
            int xs[] = {x, x + 2, x + in.x - 3, x + in.x, x + right, x + right + 3, x + width_ - 2, x + width_};
            int vs[] = {v, v + (i ? 3 : 2), v + h - (i ? 2 : 3), v + h}, ys[] = {t, t + (i ? 3 : 2), b - (i ? 2 : 3), b};
            draw_pieces(us, xs, 7, vs, ys, 3);
        }
        return;
    }
    draw_edge(top_part, state, x, y, width_, in.y, 9, 9, 5, 2);
    draw_edge(PART_LEFT, state, x, y + in.y, in.x, in.height, 5, 2, 0, 0);
    if (in.x == 7 && in.y == 7 && width_ - right == 7 && height_ - bottom == 7 && width_ > 24 && height_ > 24) {
        draw_thin_edges(state, x, y, width_, height_, in);
        return;
    }
    draw_edge(PART_RIGHT, state, x + right, y + in.y, width_ - right, in.height, 2, 5, 0, 0);
    draw_edge(PART_BOTTOM, state, x, y + bottom, width_, height_ - bottom, 9, 9, 2, 5);
}

/* The light round the title bar button that the mouse is on, over the button's
 * neighbours and the window's edge; 9, 8, 8 and 7 pixels wide on Vista SP2 */
static void draw_glow(const Win *w, XserverRegion clip)
{
    if (!atlas || !w->glow || w->glow >= PARTS || !(w->flags & GLASS_SHADOW)) return;
    int part = w->glow, u = parts[part].x + 1, v = parts[part].y + 1, uw = parts[part].w - 2, vh = parts[part].h - 2;
    int left = parts[part].margin[0], right = parts[part].margin[1], up = parts[part].margin[2], down = parts[part].margin[3];
    int x = w->a.x + w->a.border_width + w->glow_at.x, y = w->a.y + w->a.border_width + w->glow_at.y;
    if (left < 1 || right < 1 || up < 1 || down < 1 || uw < left + right || vh < up + down) return;
    int us[] = {u, u + left - 1, u + uw - right + 1, u + uw}, vs[] = {v, v + up - 1, v + vh - down + 1, v + vh};
    int xs[] = {x - left, x - 1, x + w->glow_at.width + 1, x + w->glow_at.width + right};
    int ys[] = {y - up, y - 1, y + w->glow_at.height + 1, y + w->glow_at.height + down};
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
    draw_pieces(us, xs, 3, vs, ys, 3);
}

static XTransform scaled(double by, double x, double y);

/* The mouse pointer SCALE times as large, with its hot spot at X, Y of TO */
static void draw_pointer(Picture to, double scale, double x, double y)
{
    if (!magnifier.cursor) return;
    XTransform t = scaled(scale, 0, 0);
    XRenderSetPictureTransform(dpy, magnifier.cursor, &t);
    XRenderComposite(dpy, PictOpOver, magnifier.cursor, None, to, 0, 0, 0, 0, (int)(x - magnifier.hot_x * scale),
                     (int)(y - magnifier.hot_y * scale), (unsigned int)(magnifier.w * scale),
                     (unsigned int)(magnifier.h * scale));
}

/* What the buffer has so far, from the windows below W, enlarged on it */
static void draw_lens(const Win *w, const Thumb *t, XserverRegion clip)
{
    static const XRenderColor black = {0, 0, 0, 0xffff}, white = {0xffff, 0xffff, 0xffff, 0xffff};
    XRectangle to = thumb_on_screen(w, t), from = t->part;
    if (from.width > width) from.width = (unsigned short)width;
    if (from.height > height) from.height = (unsigned short)height;
    if (!to.width || !to.height || !from.width || !from.height) return;
    XserverRegion own = XFixesCreateRegion(dpy, &to, 1);
    XFixesIntersectRegion(dpy, own, own, clip);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    XFixesSetPictureClipRegion(dpy, scratch_picture[0], 0, 0, None);
    set_scale(scratch_picture[0], 1);
    XRenderFillRectangle(dpy, PictOpSrc, scratch_picture[0], &black, 0, 0, from.width + 1u, from.height + 1u);
    /* beyond the screen's edges it stays black */
    XRenderComposite(dpy, PictOpOver, buffer, None, scratch_picture[0], from.x, from.y, 0, 0, 0, 0, from.width + 1u,
                     from.height + 1u);
    XTransform m = {{{XDoubleToFixed((double)from.width / to.width), 0, 0},
                     {0, XDoubleToFixed((double)from.height / to.height), 0},
                     {0, 0, XDoubleToFixed(1)}}};
    XRenderSetPictureTransform(dpy, scratch_picture[0], &m);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
    XRenderComposite(dpy, PictOpSrc, scratch_picture[0], None, buffer, 0, 0, 0, 0, to.x, to.y, to.width, to.height);
    if (t->client & LENS_POINTER) {
        double scale = (double)to.width / from.width;
        draw_pointer(buffer, scale, to.x + (magnifier.x - from.x + 0.5) * scale, to.y + (magnifier.y - from.y + 0.5) * scale);
    }
    if (t->client & LENS_INVERTED && blends)
        XRenderFillRectangle(dpy, PictOpDifference, buffer, &white, to.x, to.y, to.width, to.height);
    XFixesDestroyRegion(dpy, own);
}

/* The pictures of other windows on W, within CLIP: halved as often as they are
 * more than twice as large, since the filter only looks at four pixels. */
static void draw_thumbs(Win *w, XserverRegion clip)
{
    for (int i = 0; i < w->thumb_count; i++) {
        const Thumb *t = &w->thumbs[i];
        XRectangle to = thumb_on_screen(w, t);
        if (t->native == THUMB_SCREEN) continue;
        Win *s = source_of(t);
        Picture p = s && (s->picture || visible(s) || (s->cloaked && s->seen)) ? picture_of(s) : None;
        if (t->client & THUMB_FRAMED && to.width > 2 && to.height > 2) {
            XRectangle in = {to.x + 1, to.y + 1, to.width - 2, to.height - 2};
            XserverRegion ring = XFixesCreateRegion(dpy, &to, 1), inner = XFixesCreateRegion(dpy, &in, 1);
            XRenderColor grey = {0x5555, 0x5555, 0x5555, 0xffff};
            XFixesSubtractRegion(dpy, ring, ring, inner);
            XFixesIntersectRegion(dpy, ring, ring, clip);
            XFixesSetPictureClipRegion(dpy, buffer, 0, 0, ring);
            XRenderFillRectangle(dpy, PictOpSrc, buffer, &grey, to.x, to.y, to.width, to.height);
            XFixesDestroyRegion(dpy, ring);
            XFixesDestroyRegion(dpy, inner);
            to = in;
        }
        if (!p || !to.width || !to.height) continue;
        int x = 0, y = 0, sw = outer_width(s), sh = outer_height(s), step = 0;
        if (!t->native && t->client & THUMB_CLIENT && s->client.width && s->client.height)
            x = s->client.x, y = s->client.y, sw = s->client.width, sh = s->client.height;
        if (t->part.width && t->part.height) x += t->part.x, y += t->part.y, sw = t->part.width, sh = t->part.height;
        if (sw > width) sw = width;
        if (sh > height) sh = height;
        /* as large as fits, in the middle */
        int dw = to.width, dh = to.height;
        if (labs((long)dw * sh - (long)dh * sw) < (sw > sh ? sw : sh)) ; /* it fits, but for a part of a pixel */
        else if ((long)dw * sh > (long)dh * sw) dw = (long)dh * sw / sh;
        else dh = (long)dw * sh / sw;
        if (dw < 1 || dh < 1) continue;
        XRectangle r = {to.x + (to.width - dw) / 2, to.y + (to.height - dh) / 2, dw, dh};
        XserverRegion own = XFixesCreateRegion(dpy, &r, 1);
        XFixesIntersectRegion(dpy, own, own, clip);
        XFixesSetPictureClipRegion(dpy, scratch_picture[0], 0, 0, None);
        set_scale(scratch_picture[0], 1);
        if (s->argb) {
            /* behind its glass */
            XRenderColor pale = {0xc800, 0xd800, 0xe800, 0xffff};
            if (t->client & THUMB_OVER) {
                uint32_t c = s->glass_count ? s->tint : 0;
                pale = (XRenderColor){(c >> 16 & 255) * 257, (c >> 8 & 255) * 257, (c & 255) * 257, (c >> 24) * 257};
            }
            /* the wanted part can reach beyond the window: nothing is there */
            int left = x < 0 ? -x : 0, top = y < 0 ? -y : 0;
            int right = outer_width(s) - x, bottom = outer_height(s) - y;
            if (right >= sw) right = sw + 1;
            if (bottom >= sh) bottom = sh + 1;
            if (left || top || right <= sw || bottom <= sh)
                XRenderFillRectangle(dpy, PictOpSrc, scratch_picture[0], &(XRenderColor){0}, 0, 0, sw + 1, sh + 1);
            if (right > left && bottom > top)
                XRenderFillRectangle(dpy, PictOpSrc, scratch_picture[0], &pale, left, top, right - left, bottom - top);
        }
        int op = s->argb && (composition || !s->plain) ? PictOpOver : PictOpSrc;
        XRenderComposite(dpy, op, p, None, scratch_picture[0], x, y, 0, 0, 0, 0, sw, sh);
        XRenderComposite(dpy, op, p, None, scratch_picture[0], x + sw - 1, y, 0, 0, sw, 0, 1, sh);
        XRenderComposite(dpy, op, p, None, scratch_picture[0], x, y + sh - 1, 0, 0, 0, sh, sw, 1);
        double fw = sw, fh = sh;
        for (; step < BLUR_STEPS && fw >= 2 * dw && fh >= 2 * dh; step++, fw /= 2, fh /= 2) {
            set_scale(scratch_picture[step], 2);
            XRenderComposite(dpy, PictOpSrc, scratch_picture[step], None, scratch_picture[step + 1], 0, 0, 0, 0, 0, 0,
                             (int)(fw / 2) + 1, (int)(fh / 2) + 1);
        }
        XTransform m = {{{XDoubleToFixed(fw / dw), 0, 0}, {0, XDoubleToFixed(fh / dh), 0}, {0, 0, XDoubleToFixed(1)}}};
        XRenderSetPictureTransform(dpy, scratch_picture[step], &m);
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
        XRenderComposite(dpy, PictOpOver, scratch_picture[step], mask_of(t->opacity * 100 / 255), buffer, 0, 0, 0, 0,
                         r.x, r.y, dw, dh);
        XFixesDestroyRegion(dpy, own);
    }
}

static void paint_blended(Win *w, XserverRegion clip)
{
    Picture p = picture_of(w), mask = None;
    XRectangle seen = seen_part(w);
    XserverRegion own, frame = None;
    if (outset(w)) frame = XFixesCreateRegion(dpy, &seen, 1);
    else if (w->flags & GLASS_CLEAR) {
        frame = XFixesCreateRegion(dpy, &seen, 1);
        XFixesIntersectRegion(dpy, frame, frame, shape_of(w));
    }
    own = XFixesCreateRegion(dpy, NULL, 0);
    XFixesIntersectRegion(dpy, own, clip, frame ? frame : shape_of(w));
    for (int i = 0; w->lens && i < w->thumb_count; i++) {
        /* first, while the buffer has only what is beneath; the window's own picture goes round it */
        if (w->thumbs[i].native != THUMB_SCREEN) continue;
        XRectangle to = thumb_on_screen(w, &w->thumbs[i]);
        XserverRegion covered = XFixesCreateRegion(dpy, &to, 1);
        draw_lens(w, &w->thumbs[i], own);
        XFixesSubtractRegion(dpy, own, own, covered);
        XFixesDestroyRegion(dpy, covered);
    }
    if (w->flags & GLASS_CLEAR && !(w->flags & GLASS_MAXIMIZED) && seen.width > 2 && seen.height > 2) {
        /* the line round it lies on nothing of the window's */
        XRectangle in = {seen.x + 1, seen.y + 1, seen.width - 2, seen.height - 2};
        XserverRegion white = XFixesCreateRegion(dpy, &in, 1);
        XFixesIntersectRegion(dpy, white, white, own);
        for (int i = 0; i < w->glass_count; i++) draw_blur(glass_on_screen(w, i), white, w->tint, 0, flat);
        XFixesDestroyRegion(dpy, white);
    }
    else for (int i = 0; i < w->glass_count; i++) draw_blur(glass_on_screen(w, i), own, tint_of(w),
                                                                 w->dark ? 0 : w->user, flat && !(w->flags & GLASS_BLUR));
    if (shadows && (w->flags & GLASS_SHADOW)) {
        /* after the blur, which does not show the window's own; and not under it */
        XRectangle all = {0, 0, width, height};
        XserverRegion outside = XFixesCreateRegion(dpy, &all, 1);
        XFixesSubtractRegion(dpy, outside, outside, frame ? frame : shape_of(w));
        XFixesIntersectRegion(dpy, outside, outside, clip);
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, outside);
        draw_shadow(w, seen.x, seen.y, seen.width, seen.height);
        XFixesDestroyRegion(dpy, outside);
    }
    if (frame) XFixesDestroyRegion(dpy, frame);
    if (flat) draw_flat_frame(w, own);
    else if (atlas && w->glass_count && w->tint >> 24) draw_lights(w, own);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
    if (w->opacity < 1) {
        XRenderColor c = {0, 0, 0, (unsigned short)(w->opacity * 0xffff)};
        mask = XRenderCreateSolidFill(dpy, &c);
    }
    if (p) XRenderComposite(dpy, PictOpOver, p, mask, buffer, 0, 0, 0, 0, w->a.x, w->a.y, outer_width(w), outer_height(w));
    if (w->edge && outset(w))
        XRenderComposite(dpy, PictOpOver, w->edge, mask, buffer, 0, 0, 0, 0, w->a.x - outset(w), w->a.y - outset(w),
                         w->edge_width, w->edge_height);
    if (mask) XRenderFreePicture(dpy, mask);
    draw_thumbs(w, own);
    draw_glow(w, clip);
    XFixesDestroyRegion(dpy, own);
}

static void make_layer(void)
{
    if (layer) return;
    Pixmap pixmap = XCreatePixmap(dpy, root, width, height, 32);
    layer = XRenderCreatePicture(dpy, pixmap, XRenderFindStandardFormat(dpy, PictStandardARGB32), 0, NULL);
    XRenderSetPictureFilter(dpy, layer, FilterBilinear, NULL, 0);
    XFreePixmap(dpy, pixmap);
}

/* The shadow of W's sheet of glass R, only outside of it */
static void sheet_shadow(Win *w, XRectangle r, XserverRegion clip)
{
    XRectangle all = {0, 0, (unsigned short)width, (unsigned short)height};
    XserverRegion outside = XFixesCreateRegion(dpy, &all, 1), sheet = XFixesCreateRegion(dpy, &r, 1);
    XFixesSubtractRegion(dpy, outside, outside, sheet);
    XFixesIntersectRegion(dpy, outside, outside, clip);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, outside);
    draw_shadow(w, r.x, r.y, r.width, r.height);
    XFixesDestroyRegion(dpy, outside);
    XFixesDestroyRegion(dpy, sheet);
}

/* The sheet of glass that is there for W: the frame's outer edges, its shadow and the light on it, but neither blur nor colour */
static void draw_sheet(Win *w, XserverRegion clip)
{
    static const int round[] = {5, 3, 2, 1, 1};
    XRectangle r = seen_part(w), rows[11];
    int state = w->flags & GLASS_INACTIVE ? 1 : 0, large = w->flags & GLASS_MAXIMIZED, count = 0, corners = !large && !flat ? 5 : 0;
    if (!(w->flags & (GLASS_SHADOW | GLASS_MAXIMIZED)) || r.width < 24 || r.height < 24) return;
    for (int i = 0; i < corners; i++) {
        rows[count++] = (XRectangle){r.x + round[i], r.y + i, r.width - 2 * round[i], 1};
        rows[count++] = (XRectangle){r.x + round[i], r.y + r.height - 1 - i, r.width - 2 * round[i], 1};
    }
    rows[count++] = (XRectangle){r.x, r.y + corners, r.width, r.height - 2 * corners};
    XserverRegion own = XFixesCreateRegion(dpy, rows, count);
    XFixesIntersectRegion(dpy, own, own, clip);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, own);
    XFixesDestroyRegion(dpy, own);
    if (flat || !atlas) {
        /* Windows 8's: white of a twentieth, a line of three twentieths, and outside of it, but not at the left, a dark one */
        XRenderColor light = {0x0d0d, 0x0d0d, 0x0d0d, 0x0d0d}, line = {0x2666, 0x2666, 0x2666, 0x2666}, dark = {0, 0, 0, 0x1a1a};
        XRectangle edge[4] = {{r.x, r.y, r.width, 1}, {r.x, r.y + r.height - 1, r.width, 1}, {r.x, r.y + 1, 1, r.height - 2},
                              {r.x + r.width - 1, r.y + 1, 1, r.height - 2}};
        XRectangle around[3] = {{r.x, r.y - 1, r.width + 1, 1}, {r.x, r.y + r.height, r.width + 1, 1}, {r.x + r.width, r.y, 1, r.height}};
        if (shadows) line = (XRenderColor){0x1313, 0x1313, 0x1313, 0x2020};   /* Windows 10's, whose sheets have a window's shadow */
        if (shadows && w == snap.sheet) line = (XRenderColor){0x3131, 0x3131, 0x3131, 0x3131};
        XRenderFillRectangle(dpy, PictOpOver, buffer, &light, r.x + 1, r.y + 1, r.width - 2, r.height - 2);
        XRenderFillRectangles(dpy, PictOpOver, buffer, &line, edge, 4);
        if (large) return;
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
        if (!shadows) XRenderFillRectangles(dpy, PictOpOver, buffer, &dark, around, 3);
        else sheet_shadow(w, r, clip);
        return;
    }
    XRenderComposite(dpy, PictOpOver, streaks, mask_of(parts[PART_STREAKS].opacity[state + (large ? 2 : 0)]), buffer,
                     r.x, r.y, 0, 0, r.x, r.y, r.width, r.height);
    if (large) return;
    for (int i = 0; i < 2; i++) draw_light(state, i, r.x, r.y, r.width, mask_of(parts[PART_LIGHT].opacity[state]));
    if (shadows) sheet_shadow(w, r, clip);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
    draw_edge(PART_TOP_WIN7, state, r.x, r.y, r.width, 5, 9, 9, 5, 0);
    draw_edge(PART_LEFT, state, r.x, r.y + 5, 5, r.height - 10, 5, 0, 0, 0);
    draw_edge(PART_RIGHT, state, r.x + r.width - 5, r.y + 5, 5, r.height - 10, 0, 5, 0, 0);
    draw_edge(PART_BOTTOM, state, r.x, r.y + r.height - 5, r.width, 5, 9, 9, 0, 5);
}

/* W while Aero Peek hides it: what is left of it, and its sheet of glass */
static void paint_sheet(Win *w, XserverRegion clip)
{
    static const XRenderColor nothing = {0, 0, 0, 0};
    XRectangle r = seen_part(w), all = {0, 0, (unsigned short)width, (unsigned short)height};
    int s = shadow_reach + 2;
    if (w->sheet >= 1) {
        draw_sheet(w, clip);
        return;
    }
    make_layer();
    XserverRegion whole = XFixesCreateRegion(dpy, &all, 1);
    for (int sheet = 0; sheet < (w->peeked ? 1 : 2); sheet++) {
        XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
        XRenderFillRectangle(dpy, PictOpSrc, layer, &nothing, r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s);
        buffer = layer;
        if (sheet) draw_sheet(w, whole);
        else paint_blended(w, whole);
        buffer = behind;
        XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
        XRenderComposite(dpy, PictOpOver, layer, mask_of((int)((sheet ? w->sheet : 1 - w->sheet) * 100 + 0.5)), buffer,
                         r.x - s, r.y - s, 0, 0, r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s);
    }
    XFixesDestroyRegion(dpy, whole);
}

/* What was drawn on LAYER for W, turned as TO says and faded, on the buffer */
/* The layer's part R in halves or quarters of its size, each pixel the average of those that it stands for: a window that is
 * drawn much smaller would lose its lines and letters otherwise. */
static Picture shrunk_layer(XRectangle r, int halvings)
{
    static const XRenderColor nothing = {0, 0, 0, 0};
    int left = r.x < 0 ? 0 : r.x, up = r.y < 0 ? 0 : r.y, right = r.x + r.width, down = r.y + r.height;
    Picture from = layer;
    if (right > width) right = width;
    if (down > height) down = height;
    if (right <= left || down <= up) return layer;
    for (int i = 0; i < halvings; i++) {
        if (!smaller[i]) {
            Pixmap pixmap = XCreatePixmap(dpy, root, (width >> (i + 1)) + 4, (height >> (i + 1)) + 4, 32);
            smaller[i] = XRenderCreatePicture(dpy, pixmap, XRenderFindStandardFormat(dpy, PictStandardARGB32), 0, NULL);
            XRenderSetPictureFilter(dpy, smaller[i], FilterBilinear, NULL, 0);
            XFreePixmap(dpy, pixmap);
        }
        left /= 2, up /= 2, right = (right + 1) / 2, down = (down + 1) / 2;
        XRenderFillRectangle(dpy, PictOpSrc, smaller[i], &nothing, left - 2, up - 2, right - left + 4, down - up + 4);
        XRenderSetPictureTransform(dpy, from, &(XTransform){{{XDoubleToFixed(2), 0, 0}, {0, XDoubleToFixed(2), 0},
                                                             {0, 0, XDoubleToFixed(1)}}});
        XRenderComposite(dpy, PictOpSrc, from, None, smaller[i], left, up, 0, 0, left, up, right - left, down - up);
        XRenderSetPictureTransform(dpy, from, &(XTransform){{{XDoubleToFixed(1), 0, 0}, {0, XDoubleToFixed(1), 0},
                                                             {0, 0, XDoubleToFixed(1)}}});
        from = smaller[i];
    }
    return from;
}

static void turn_layer(const Win *w, double to[3][3], double opacity, XserverRegion clip)
{
    double back[3][3], largest = 0;
    XRectangle r = seen_part(w);
    XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
    /* XRender asks for the way back. All of it can be multiplied: the more, the finer its fixed point is,
     * as long as what comes out before the division has 16 bits. */
    XRectangle on = turned(w, to);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            int a = (j + 1) % 3, b = (j + 2) % 3, c = (i + 1) % 3, d = (i + 2) % 3;
            back[i][j] = to[a][c] * to[b][d] - to[a][d] * to[b][c];
        }
    for (int i = 0; i < 3; i++)
        for (int corner = 0; corner < 4; corner++)
            largest = fmax(largest, fabs(back[i][0] * (on.x + (corner & 1 ? on.width : 0)) +
                                         back[i][1] * (on.y + (corner & 2 ? on.height : 0)) + back[i][2]));
    for (int i = 0; i < 3; i++) largest = fmax(largest, fabs(back[i][2]));
    if (largest <= 0) return;
    double size = sqrt((double)on.width * on.height / fmax((double)r.width * r.height, 1));
    int halvings = size < 0.35 ? 2 : size < 0.71 ? 1 : 0, s = shadow_reach + 2;
    Picture from = halvings ? shrunk_layer((XRectangle){r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s}, halvings) : layer;
    if (from != layer)
        for (int i = 0; i < 2; i++)
            for (int j = 0; j < 3; j++) back[i][j] /= 1 << halvings;
    XTransform t;
    double sign = back[2][0] * (r.x + r.width / 2) + back[2][1] * (r.y + r.height / 2) + back[2][2] < 0 ? -1 : 1;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) t.matrix[i][j] = XDoubleToFixed(back[i][j] * sign * 32000 / largest);
    XRenderSetPictureTransform(dpy, from, &t);
    XserverRegion rows = turned_rows(w, to, on);
    XFixesIntersectRegion(dpy, rows, rows, clip);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, rows);
    XFixesDestroyRegion(dpy, rows);
    XRenderComposite(dpy, PictOpOver, from, mask_of((int)(opacity * 100 + 0.5)), buffer, on.x, on.y, 0, 0, on.x, on.y,
                     on.width, on.height);
    XRenderSetPictureTransform(dpy, from, &(XTransform){{{XDoubleToFixed(1), 0, 0}, {0, XDoubleToFixed(1), 0},
                                                          {0, 0, XDoubleToFixed(1)}}});
}

static void paint_snap(XserverRegion clip)
{
    static const XRenderColor nothing = {0, 0, 0, 0};
    XRectangle r = snap.drawn, all = {0, 0, (unsigned short)width, (unsigned short)height};
    int s = shadow_reach + 2;
    if (!snap.sheet && !(snap.sheet = calloc(1, sizeof(*snap.sheet)))) return;
    snap.sheet->flags = GLASS_SHADOW;
    snap.sheet->a.x = r.x, snap.sheet->a.y = r.y, snap.sheet->a.width = r.width, snap.sheet->a.height = r.height;
    if (snap.seen >= 1) {
        draw_sheet(snap.sheet, clip);
        return;
    }
    make_layer();
    XserverRegion whole = XFixesCreateRegion(dpy, &all, 1);
    XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
    XRenderFillRectangle(dpy, PictOpSrc, layer, &nothing, r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s);
    buffer = layer;
    draw_sheet(snap.sheet, whole);
    buffer = behind;
    XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
    XRenderComposite(dpy, PictOpOver, layer, mask_of((int)(snap.seen * 100 + 0.5)), buffer, r.x - s, r.y - s, 0, 0, r.x - s, r.y - s,
                     r.width + 2 * s, r.height + 2 * s);
    XFixesDestroyRegion(dpy, whole);
}

/* W in a transition: first as it is, on a picture of its own, then turned and faded on the buffer */
static void paint_moving(Win *w, XserverRegion clip)
{
    static const XRenderColor nothing = {0, 0, 0, 0};
    XRectangle r = seen_part(w), all = {0, 0, (unsigned short)width, (unsigned short)height};
    int s = shadow_reach + 2;
    double to[3][3], opacity = transition(w, to);
    if (w->move == MOVE_WAIT) {
        paint_blended(w, clip);
        return;
    }
    make_layer();
    XserverRegion whole = XFixesCreateRegion(dpy, &all, 1);
    XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
    XRenderFillRectangle(dpy, PictOpSrc, layer, &nothing, r.x - s, r.y - s, r.width + 2 * s, r.height + 2 * s);
    buffer = layer;
    paint_blended(w, whole);
    Win *inner = find(w->native);
    if (!inner || !visible(inner)) inner = ghost_of(w->native);
    if (inner) paint_blended(inner, whole);
    buffer = behind;
    XFixesDestroyRegion(dpy, whole);
    turn_layer(w, to, opacity, clip);
}

/* The place in Flip 3D: AWAY is how many windows stand before this one. TO as for a transition, of the window that is drawn at R
 * and belongs AT its place on the screen. */
static void flip_place(double away, double view, XRectangle r, XRectangle at, double to[3][3])
{
    static const double far_end[3] = {-2, 0.5, -2.25}, middle[3] = {-1.8, 0.55, -1.25}, front[3] = {-1.45, -0.1, -0.3};
    static const double yaw = 0.436332, pitch = 0.0872665, roll = 0.0610865;
    double WW = flip.work.width, WH = flip.work.height, w = at.width / WW, h = at.height / WH, size, p[3];
    double W = r.width / WW, H = r.height / WH, fit = fmax(W, H), t, u;
    int stand = flip.count < FLIP_FEWEST ? FLIP_FEWEST : flip.count > FLIP_SEEN ? FLIP_SEEN : flip.count;
    if (fit > 1) W /= fit, H /= fit;
    fit = fmax(W, H);
    size = 1.7 * fit * (1 - fit) + (1 - fit) * (1 - fit) + 0.75 * fit * fit;
    W *= size, H *= size;
    t = 1 - (away + 0.5) / stand, u = 1 - t;
    for (int i = 0; i < 3; i++) p[i] = far_end[i] * u * u + middle[i] * 2 * t * u + front[i] * t * t;
    /* the lower left corner stands on the curve; from here on it is the upper one */
    p[0] = p[0] * view + ((at.x - flip.work.x) / WW - 0.5) * (1 - view);
    p[1] = (p[1] + H) * view + (0.5 - (at.y - flip.work.y) / WH) * (1 - view);
    p[2] = p[2] * view - away / 10000 * (1 - view);
    W = W * view + w * (1 - view), H = H * view + h * (1 - view);

    double sy = sin(yaw * view / 2), cy = cos(yaw * view / 2), sp = sin(pitch * view / 2), cp = cos(pitch * view / 2);
    double sr = sin(roll * view / 2), cr = cos(roll * view / 2), across = view * 1.15 + 1 - view;
    double a = cy * sp * cr + sy * cp * sr, b = sy * cp * cr - cy * sp * sr, c = cy * cp * sr - sy * sp * cr;
    double d = cy * cp * cr + sy * sp * sr, corner[3][3];
    for (int i = 0; i < 3; i++) {
        double x = p[0] + (i == 1) * W, y = p[1] - (i == 2) * H, z = p[2] + 1;
        double px = x * (1 - 2 * (b * b + c * c)) + y * 2 * (a * b - c * d) + z * 2 * (a * c + b * d) + 1.1 * view;
        double py = x * 2 * (a * b + c * d) + y * (1 - 2 * (a * a + c * c)) + z * 2 * (b * c - a * d) - 0.35 * view;
        double pz = 2 + 0.35 * view - (x * 2 * (a * c - b * d) + y * 2 * (b * c + a * d) + z * (1 - 2 * (a * a + b * b)));
        corner[2][i] = pz;
        corner[0][i] = flip.work.x * pz + (px * 2 / across + pz) / 2 * WW;
        corner[1][i] = flip.work.y * pz + (pz - py * 2 / across) / 2 * WH;
    }
    for (int i = 0; i < 3; i++) {
        double right = (corner[i][1] - corner[i][0]) / r.width, down = (corner[i][2] - corner[i][0]) / r.height;
        to[i][0] = right, to[i][1] = down, to[i][2] = corner[i][0] - right * r.x - down * r.y;
    }
}

static void shift_window(Win *w, int dx, int dy)
{
    if (!w) return;
    XserverRegion shape = shape_of(w);
    w->a.x += dx, w->a.y += dy;
    if (shape && (dx || dy)) XFixesTranslateRegion(dpy, shape, dx, dy);
}

/* One of Flip 3D's windows */
static void paint_flipped(int place, double away, double view, double opacity, XserverRegion clip)
{
    static const XRenderColor nothing = {0, 0, 0, 0};
    XRectangle all = {0, 0, (unsigned short)width, (unsigned short)height};
    Win *w = flip_window(place), *inner = w ? find(w->native) : NULL;
    int desktop = flip.items[place].hwnd == flip.desktop, minimized, dx = 0, dy = 0;
    double to[3][3];
    if (!w || opacity <= 0) return;
    minimized = w->a.map_state != IsViewable;
    if (minimized && !w->picture) return;
    XRectangle r = seen_part(w), at = r;
    if (minimized && w->button.width) {
        double small = w->button.width * 0.6, tall = small * r.height / r.width;
        /* it comes from the taskbar, but the size that it has in the row is its own */
        XRectangle from = {(short)(w->button.x + small * 0.3), (short)(w->button.y - tall), (unsigned short)small, (unsigned short)tall};
        at = from;
    }
    if (minimized) opacity *= view * view;
    else if (desktop) opacity *= view;
    if (!desktop) {
        if (r.x + r.width > width) dx = width - r.x - r.width;
        if (r.y + r.height > height) dy = height - r.y - r.height;
        if (r.x + dx < 0) dx = -r.x;
        if (r.y + dy < 0) dy = -r.y;
    }
    make_layer();
    XserverRegion whole = XFixesCreateRegion(dpy, &all, 1);
    XFixesSetPictureClipRegion(dpy, layer, 0, 0, None);
    XRenderFillRectangle(dpy, PictOpSrc, layer, &nothing, 0, 0, width, height);
    buffer = layer;
    if (desktop) XRenderComposite(dpy, PictOpSrc, background_picture(), None, buffer, r.x, r.y, 0, 0, r.x, r.y, r.width, r.height);
    shift_window(w, dx, dy), shift_window(inner, dx, dy);
    r.x += dx, r.y += dy;
    if (r.width && r.height) {
        flip_place(away, view, r, at, to);
        int kept = shadows;
        shadows = 0, sheer = 1;
        paint_blended(w, whole);
        if (inner && (visible(inner) || inner->picture)) paint_blended(inner, whole);
        sheer = 0, buffer = behind;
        turn_layer(w, to, opacity, clip);
        shadows = kept;
    }
    buffer = behind;
    shift_window(w, -dx, -dy), shift_window(inner, -dx, -dy);
    XFixesDestroyRegion(dpy, whole);
}

/* The whole screen while Flip 3D has it: the desktop and the taskbar, darker, and the windows before them */
static int hidden_by_flip(Win *w)
{
    Win *frame = frame_of(w);
    if (frame) w = frame;
    if (w->no_peek || (w->hwnd && w->hwnd == flip.desktop)) return 0;
    if (w->flags & (GLASS_SHADOW | GLASS_MAXIMIZED)) return 1;
    for (int i = 0; i < flip.count; i++) if (flip_window(i) == w) return 1;
    return 0;
}

static int paint_flip(void)
{
    static Win *lower[512];
    XRectangle all = {0, 0, (unsigned short)width, (unsigned short)height};
    XserverRegion whole = XFixesCreateRegion(dpy, &all, 1);
    double view = flip_view(), flipped = flip.flipped ? part_of_time(flip.flipped, flip.flip_lasts) : 1;
    int count = 0, seen = flip.count < FLIP_SEEN ? flip.count : FLIP_SEEN, many = flip.count > FLIP_SEEN;
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    XRenderComposite(dpy, PictOpSrc, background_picture(), None, buffer, 0, 0, 0, 0, 0, 0, width, height);
    for (Win *w = top; w && count < 512; w = w->below) if (visible(w) && !w->lens && !hidden_by_flip(w)) lower[count++] = w;
    while (count--) paint_blended(lower[count], whole);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    XRenderColor dark = {0, 0, 0, (unsigned short)(view * 0.5 * 0xffff)};
    XRenderFillRectangle(dpy, PictOpOver, buffer, &dark, 0, 0, width, height);

    /* The window that goes round leaves in the first half of a flip, and comes in at the other end in the second one.
     * Of more than ten windows the tenth is half seen. */
    int leaves = -1, comes = -1, half = flipped < 0.5;
    if (flipped < 1) {
        if (flip.back) leaves = many ? FLIP_SEEN : 0, comes = 0;
        else leaves = flip.count - 1, comes = seen - 1;
    }
    if (flipped < 1 && half && flip.back && leaves < flip.count) {
        double away = many ? FLIP_SEEN - 1 + flipped : flip.count - 1 + flipped;
        paint_flipped(leaves, away, view, (1 - 2 * flipped) * (many ? 0.5 * view + 1 - view : 1), whole);
    }
    for (int i = seen - 1; i >= 0; i--) {
        double away = flipped < 1 ? flip.back ? i - (1 - flipped) : i + (1 - flipped) : i, opacity = 1;
        if (i == comes && half) continue;
        if (i == comes) opacity = 2 * flipped - 1;
        if (many) {
            double tenth = 1;
            if (i >= FLIP_SEEN - 1) tenth = flipped < 1 && flip.back ? 1 - flipped / 2 : 0.5;
            else if (i == FLIP_SEEN - 2 && flipped < 1 && !flip.back) tenth = 0.5 + flipped / 2;
            opacity *= tenth * view + 1 - view;
        }
        paint_flipped(i, away, view, opacity, whole);
    }
    if (flipped < 1 && half && !flip.back) paint_flipped(leaves, -flipped, view, 1 - 2 * flipped, whole);
    XFixesDestroyRegion(dpy, whole);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    return view < 1 || flipped < 1;
}


/* Opaque windows from the top down, each clipping those below it; then the
 * blended ones from the bottom up, each within what was not covered above it. */
static int read_magnification(void)
{
    unsigned long count, *v = (unsigned long *)property(root, A_MAGNIFICATION, XA_CARDINAL, &count);
    XWindowAttributes a;
    double scale = 1;
    int inverted = 0;
    magnifier.owner = None;
    if (count >= 3 && XGetWindowAttributes(dpy, v[2], &a)) {
        magnifier.owner = v[2];
        inverted = v[1] != 0 && blends;
        scale = v[0] / 65536.0;
        if (scale < 1) scale = 1;
    }
    if (v) XFree(v);
    int changed = scale != magnifier.scale || inverted != magnifier.inverted;
    magnifier.scale = scale, magnifier.inverted = inverted;
    if ((scale != 1) != magnifier.hidden) {
        magnifier.hidden = scale != 1;
        if (magnifier.hidden) XFixesHideCursor(dpy, root);
        else XFixesShowCursor(dpy, root);
    }
    return changed;
}

/* Whether a picture has the pointer in it */
static int shows_pointer(void)
{
    if (magnifier.scale != 1) return 1;
    for (Win *w = top; w; w = w->below)
        for (int i = 0; w->lens && visible(w) && i < w->thumb_count; i++)
            if (w->thumbs[i].native == THUMB_SCREEN && w->thumbs[i].client & LENS_POINTER) return 1;
    return 0;
}

/* The lenses are to be drawn again, since the pointer moved */
static void dirty_lenses(void)
{
    for (Win *w = top; w; w = w->below)
        for (int i = 0; w->lens && visible(w) && i < w->thumb_count; i++)
            if (w->thumbs[i].native == THUMB_SCREEN && w->thumbs[i].client & LENS_POINTER) {
                XRectangle r = thumb_on_screen(w, &w->thumbs[i]);
                add_dirty_rect(r.x, r.y, r.width, r.height);
            }
}

/* Whether the pointer moved or looks different */
static int follow_pointer(void)
{
    Window r, child;
    int x, y, wx, wy, changed;
    unsigned int buttons;
    if (!shows_pointer() || !XQueryPointer(dpy, root, &r, &child, &x, &y, &wx, &wy, &buttons)) return 0;
    changed = x != magnifier.x || y != magnifier.y;
    magnifier.x = x, magnifier.y = y;
    XFixesCursorImage *image = XFixesGetCursorImage(dpy);
    if (!image) return changed;
    if (image->cursor_serial != magnifier.serial || !magnifier.cursor) {
        size_t count = (size_t)image->width * image->height;
        uint32_t *bits = malloc(count * sizeof(*bits));
        for (size_t i = 0; bits && i < count; i++) bits[i] = image->pixels[i];
        if (magnifier.cursor) XRenderFreePicture(dpy, magnifier.cursor);
        magnifier.cursor = bits && count ? picture_from(bits, image->width, image->height) : None;
        if (magnifier.cursor) XRenderSetPictureFilter(dpy, magnifier.cursor, FilterBilinear, NULL, 0);
        else free(bits);
        magnifier.serial = image->cursor_serial;
        magnifier.hot_x = image->xhot, magnifier.hot_y = image->yhot;
        magnifier.w = image->width, magnifier.h = image->height;
        changed = 1;
    }
    XFree(image);
    return changed;
}

static XTransform scaled(double by, double x, double y)
{
    return (XTransform){{{XDoubleToFixed(1 / by), 0, XDoubleToFixed(x)}, {0, XDoubleToFixed(1 / by), XDoubleToFixed(y)},
                         {0, 0, XDoubleToFixed(1)}}};
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* PIXMAP, or what AREA says of it, to the screen when the monitor starts its next picture */
static void show(Pixmap pixmap, XserverRegion area)
{
#ifdef HAVE_XPRESENT
    /* A copy, no flip: the server is done with the pixmap once the picture is shown */
    XPresentPixmap(dpy, overlay, pixmap, ++shown_serial, None, area, 0, 0, None, None, None, PresentOptionCopy,
                   0, 0, 0, NULL, 0);
    pending = 1, sent = now();
    XFlush(dpy);
#else
    (void)pixmap, (void)area;
#endif
}

/* The finished picture to the screen */
static void present(void)
{
    double scale = magnifier.scale;
    if (present_op && scale == 1 && !magnifier.inverted) {
        show(buffer_pixmap, dirty);
        return;
    }
    if (scale == 1) {
        XFixesSetPictureClipRegion(dpy, target, 0, 0, dirty);
        XRenderComposite(dpy, PictOpSrc, buffer, None, target, 0, 0, 0, 0, 0, 0, width, height);
    } else {
        XTransform t = scaled(scale, (magnifier.x + 0.5) * (1 - 1 / scale), (magnifier.y + 0.5) * (1 - 1 / scale));
        XTransform same = scaled(1, 0, 0);
        XFixesSetPictureClipRegion(dpy, target, 0, 0, None);
        XRenderSetPictureTransform(dpy, buffer, &t);
        XRenderSetPictureFilter(dpy, buffer, FilterBilinear, NULL, 0);
        XRenderComposite(dpy, PictOpSrc, buffer, None, target, 0, 0, 0, 0, 0, 0, width, height);
        XRenderSetPictureTransform(dpy, buffer, &same);
        XRenderSetPictureFilter(dpy, buffer, FilterNearest, NULL, 0);
        draw_pointer(target, scale, magnifier.x, magnifier.y);
    }
    if (magnifier.inverted) {
        static const XRenderColor all = {0xffff, 0xffff, 0xffff, 0xffff};
        XRenderFillRectangle(dpy, PictOpDifference, target, &all, 0, 0, width, height);
    }
    if (present_op) show(magnified, None);
    else XSync(dpy, False);   /* no faster than the server draws */
}

/* Take what opaque W covers from REGION, which is drawn beneath it; but for its
 * edges where there is glass below, whose blur takes in what is under them. */
static void take_covered(XserverRegion region, Win *w)
{
    XserverRegion inner = shape_of(w), moved;
    Win *glass = w->below;
    while (glass && !(visible(glass) && blended(glass) && blurs(glass))) glass = glass->below;
    if (glass) {
        inner = XFixesCreateRegion(dpy, NULL, 0), moved = XFixesCreateRegion(dpy, NULL, 0);
        XFixesCopyRegion(dpy, inner, shape_of(w));
        for (int i = 0; i < 4; i++) {
            XFixesCopyRegion(dpy, moved, shape_of(w));
            XFixesTranslateRegion(dpy, moved, i < 2 ? i ? BLUR_REACH : -BLUR_REACH : 0, i < 2 ? 0 : i > 2 ? BLUR_REACH : -BLUR_REACH);
            XFixesIntersectRegion(dpy, inner, inner, moved);
        }
        XFixesDestroyRegion(dpy, moved);
    }
    XFixesSubtractRegion(dpy, region, region, inner);
    if (glass) XFixesDestroyRegion(dpy, inner);
}

static void paint(void)
{
    enum { MAX = 512 };
    if (flip.phase) {
        paint_flip();
        present();
        XFixesSetRegion(dpy, dirty, NULL, 0);
        return;
    }
    static struct { Win *w; XserverRegion clip; } later[MAX];
    int count = 0;
    XserverRegion left;
    Win **order = raise_looked_at();
    find_dark();
    spread_dirty();
    left = XFixesCreateRegion(dpy, NULL, 0);
    XFixesCopyRegion(dpy, left, dirty);
    for (Win *w = top; w; w = w->below) {
        if (!visible(w) || w->a.x >= width || w->a.y >= height || w->a.x + outer_width(w) <= 0 ||
            w->a.y + outer_height(w) <= 0)
            continue;
        Win *frame = frame_of(w);
        if (frame && (frame->move || (frame->a.map_state == IsViewable && !frame->seen))) continue;
        XserverRegion clip = XFixesCreateRegion(dpy, NULL, 0);
        if (count < MAX) {
            later[count].w = w, later[count].clip = clip;
            XFixesCopyRegion(dpy, clip, left);
            count++;
        }
        if (!blended(w)) take_covered(left, w);
    }
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, left);
    XRenderComposite(dpy, PictOpSrc, background_picture(), None, buffer, 0, 0, 0, 0, 0, 0, width, height);
    while (count--) {
        Win *w = later[count].w;
        XserverRegion clip = later[count].clip;
        if (snap.seen > 0 && w->hwnd && w->hwnd == snap.hwnd) paint_snap(clip);
        if (w->move) paint_moving(w, clip);
        else if (w->sheet > 0) paint_sheet(w, clip);
        else if (blended(w)) paint_blended(w, clip);
        else {
            Picture p = picture_of(w);
            if (shadows && (w->flags & GLASS_SHADOW)) {
                XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
                draw_shadow(w, w->a.x, w->a.y, outer_width(w), outer_height(w));
            }
            XFixesIntersectRegion(dpy, clip, clip, shape_of(w));
            XFixesSetPictureClipRegion(dpy, buffer, 0, 0, clip);
            if (p) XRenderComposite(dpy, PictOpSrc, p, None, buffer, 0, 0, 0, 0, w->a.x, w->a.y, outer_width(w),
                                    outer_height(w));
            draw_thumbs(w, clip);
        }
        XFixesDestroyRegion(dpy, clip);
    }
    XFixesDestroyRegion(dpy, left);
    XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    if (snap.rippled && atlas && parts[PART_RIPPLE].h) {
        XserverRegion rings = XFixesCreateRegion(dpy, NULL, 0);
        XFixesCopyRegion(dpy, rings, dirty);
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, rings);
        XFixesDestroyRegion(dpy, rings);
        int step = (int)((now() - snap.rippled) / 200 * 12), h = parts[PART_RIPPLE].h / 12;
        if (step > 11) step = 11;
        draw_piece(parts[PART_RIPPLE].x, parts[PART_RIPPLE].y + step * h, parts[PART_RIPPLE].w, h, snap.x - parts[PART_RIPPLE].w / 2,
                   snap.y - h / 2, parts[PART_RIPPLE].w, h, None);
        XFixesSetPictureClipRegion(dpy, buffer, 0, 0, None);
    }
    in_order(order);
    present();
    XFixesSetRegion(dpy, dirty, NULL, 0);
}

static void make_buffers(void)
{
    XRenderPictFormat *format = format_of(DefaultVisual(dpy, screen));
    XRenderPictureAttributes pa = {.repeat = RepeatPad};
    if (layer) XRenderFreePicture(dpy, layer);
    layer = None;
    for (int i = 0; i < 2; i++) {
        if (smaller[i]) XRenderFreePicture(dpy, smaller[i]);
        smaller[i] = None;
    }
    if (buffer) {
        XRenderFreePicture(dpy, buffer);
        XFreePixmap(dpy, buffer_pixmap);
        for (int i = 0; i <= BLUR_STEPS; i++) {
            XRenderFreePicture(dpy, scratch_picture[i]);
            XFreePixmap(dpy, scratch[i]);
        }
        XRenderFreePicture(dpy, mix.light);
    }
    if (present_op) {
        if (target) {
            XRenderFreePicture(dpy, target);
            XFreePixmap(dpy, magnified);
        }
        magnified = XCreatePixmap(dpy, root, width, height, DefaultDepth(dpy, screen));
        target = XRenderCreatePicture(dpy, magnified, format, 0, NULL);
    }
    buffer_pixmap = XCreatePixmap(dpy, root, width, height, DefaultDepth(dpy, screen));
    behind = buffer = XRenderCreatePicture(dpy, buffer_pixmap, format, 0, NULL);
    for (int i = 0; i <= BLUR_STEPS; i++) {
        scratch[i] = XCreatePixmap(dpy, root, (width >> i) + 2, (height >> i) + 2, DefaultDepth(dpy, screen));
        scratch_picture[i] = XRenderCreatePicture(dpy, scratch[i], format, CPRepeat, &pa);
        XRenderSetPictureFilter(dpy, scratch_picture[i], FilterBilinear, NULL, 0);
    }
    Pixmap light = XCreatePixmap(dpy, root, (width >> BLUR_STEPS) + 2, (height >> BLUR_STEPS) + 2, DefaultDepth(dpy, screen));
    XRenderPictureAttributes each = {.component_alpha = True};
    mix.light = XRenderCreatePicture(dpy, light, format, CPComponentAlpha, &each);
    XFreePixmap(dpy, light);
    if (streaks) {
        /* one picture for the screen */
        XTransform t = {{{XDoubleToFixed((double)parts[PART_STREAKS].w / width), 0, 0},
                         {0, XDoubleToFixed((double)parts[PART_STREAKS].h / height), 0}, {0, 0, XDoubleToFixed(1)}}};
        XRenderSetPictureTransform(dpy, streaks, &t);
    }
    add_dirty_rect(0, 0, width, height);
}

/* The theme file --------------------------------------------------------------- */

typedef struct { const unsigned char *data; size_t size; } Bytes;

/* 32 bits at AT, 0 beyond the end */
static uint32_t at32(Bytes b, size_t at)
{
    if (at > b.size || b.size - at < 4) return 0;
    return b.data[at] | b.data[at + 1] << 8 | b.data[at + 2] << 16 | (uint32_t)b.data[at + 3] << 24;
}

static uint32_t at16(Bytes b, size_t at) { return at < b.size && b.size - at >= 2 ? b.data[at] | b.data[at + 1] << 8 : 0; }

static Bytes part_of(Bytes b, size_t at, size_t size)
{
    if (at > b.size || b.size - at < size) return (Bytes){0};
    return (Bytes){b.data + at, size};
}

static size_t file_offset(Bytes pe, uint32_t address)
{
    size_t header = at32(pe, 60), section = header + 24 + at16(pe, header + 20);
    for (unsigned int i = 0; i < at16(pe, header + 6); i++, section += 40) {
        uint32_t start = at32(pe, section + 12), size = at32(pe, section + 16);
        if (address >= start && address - start < size) return address - start + at32(pe, section + 20);
    }
    return pe.size;
}

static int same_name(Bytes b, size_t at, const char *name)   /* 16-bit characters */
{
    for (; *name; name++, at += 2) if (at16(b, at) != (unsigned char)*name) return 0;
    return 1;
}

/* The resource of TYPE, with number ID or, where that is 0, the first one */
static Bytes resource(Bytes pe, const char *type, uint32_t id)
{
    size_t header = at32(pe, 60), base = file_offset(pe, at32(pe, header + 24 + (at16(pe, header + 24) == 0x20b ? 112 : 96) + 16));
    size_t directory = base;
    for (int level = 0; level < 3; level++) {
        unsigned int count = at16(pe, directory + 12) + at16(pe, directory + 14), i;
        uint32_t next = 0;
        for (i = 0; i < count; i++) {
            uint32_t name = at32(pe, directory + 16 + 8 * i);
            next = at32(pe, directory + 20 + 8 * i);
            if (!level) {
                size_t text = base + (name & 0x7fffffff);
                if (name >> 31 && at16(pe, text) == strlen(type) && same_name(pe, text + 2, type)) break;
            } else if (level == 2 || !id || name == id) break;
        }
        if (i == count) return (Bytes){0};
        directory = base + (next & 0x7fffffff);
        if (!(next >> 31)) return part_of(pe, file_offset(pe, at32(pe, directory)), at32(pe, directory + 4));
    }
    return (Bytes){0};
}

/* BITS, which is freed, as a Picture */
static Picture picture_from(uint32_t *bits, int w, int h)
{
    Pixmap pixmap = XCreatePixmap(dpy, root, w, h, 32);
    XImage *image = XCreateImage(dpy, DefaultVisual(dpy, screen), 32, ZPixmap, 0, (char *)bits, w, h, 32, 0);
    const uint32_t one = 1;
    image->byte_order = *(const char *)&one ? LSBFirst : MSBFirst;
    GC gc = XCreateGC(dpy, pixmap, 0, NULL);
    XPutImage(dpy, pixmap, gc, image, 0, 0, 0, 0, w, h);
    XRenderPictureAttributes pa = {.repeat = RepeatPad};
    Picture p = XRenderCreatePicture(dpy, pixmap, XRenderFindStandardFormat(dpy, PictStandardARGB32), CPRepeat, &pa);
    XFreeGC(dpy, gc);
    XFreePixmap(dpy, pixmap);
    XDestroyImage(image);
    return p;
}

static uint32_t premultiplied(GdkPixbuf *picture, int x, int y)
{
    const unsigned char *p = gdk_pixbuf_read_pixels(picture) + (size_t)y * gdk_pixbuf_get_rowstride(picture) + 4 * x;
    uint32_t a = p[3];
    return a << 24 | (p[0] * a + 127) / 255 << 16 | (p[1] * a + 127) / 255 << 8 | (p[2] * a + 127) / 255;
}

/* A part of the picture as a premultiplied Picture of its own */
static Picture upload(GdkPixbuf *picture, int x, int y, int w, int h)
{
    uint32_t *bits = malloc((size_t)w * h * 4);
    if (!bits) return None;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) bits[j * w + i] = premultiplied(picture, x + i, y + j);
    return picture_from(bits, w, h);
}

/* The theme's shadows. Windows' compositor draws them half a pixel off the
 * screen's, so that each pixel is the mean of four of theirs: so are these,
 * which are a pixel larger. */
static void load_shadows(GdkPixbuf *picture)
{
    static const int numbers[3][4] = {{33, 35, 48, 2}, {35, 43, 58, 2}, {35, 42, 57, 2}};
    const int *side = numbers[flat ? 0 : vista ? 1 : 2];
    for (int i = 0; i < 4; i++) if (!parts[side[i]].w || parts[side[i]].h < 2) return;
    shadow_reach = 0;
    for (int i = 0; i < 8; i++) {
        int part = side[i & 3], state = i >> 2, w = parts[part].w, h = parts[part].h / 2;
        int x0 = parts[part].x, y0 = parts[part].y + state * h, across = (i & 3) >= SIDE_TOP;
        uint32_t *bits = malloc((size_t)(w + 1) * (h + 1) * 4);
        if (!bits) return;
        for (int y = 0; y <= h; y++)
            for (int x = 0; x <= w; x++) {
                int left = x ? x - 1 : 0, right = x < w ? x : w - 1, up = y ? y - 1 : 0, down = y < h ? y : h - 1;
                uint32_t four[] = {premultiplied(picture, x0 + left, y0 + up), premultiplied(picture, x0 + right, y0 + up),
                                   premultiplied(picture, x0 + left, y0 + down), premultiplied(picture, x0 + right, y0 + down)};
                uint32_t mean = 0;
                for (int shift = 0; shift < 32; shift += 8) {
                    unsigned int sum = 2;
                    for (int k = 0; k < 4; k++) sum += four[k] >> shift & 255;
                    mean |= (uint32_t)(sum / 4) << shift;
                }
                bits[y * (w + 1) + x] = mean;
            }
        int first = parts[part].margin[across ? 0 : 2], last = parts[part].margin[across ? 1 : 3];
        int size = across ? w : h;
        if (first < 0 || last < 0 || first + last > size) first = last = size / 2;
        theme_shadow[state][i & 3].picture = picture_from(bits, w + 1, h + 1);
        theme_shadow[state][i & 3].w = w + 1, theme_shadow[state][i & 3].h = h + 1;
        theme_shadow[state][i & 3].first = first, theme_shadow[state][i & 3].last = last;
        if (w > shadow_reach && !across) shadow_reach = w;
        if (h > shadow_reach && across) shadow_reach = h;
    }
}

/* Whose transitions a theme of Windows 8 or later has: by how many steps its "minimize" is made of */
static void read_moves(Bytes pe)
{
    enum { TMT_ANIMATION = 20000, MINIMIZE = 51 };
    Bytes records = resource(pe, "AMAP", 0);
    for (size_t at = 0; at + 56 <= records.size; at += 32 + (((size_t)at32(records, at + 28) + 7) & ~(size_t)7)) {
        if (at32(records, at) != TMT_ANIMATION || at32(records, at + 12) != MINIMIZE) continue;
        uint32_t steps = at32(records, at + 32 + 20);
        moves = steps >= 4 ? MOVES_80 : steps == 3 ? MOVES_81 : MOVES_10;
        return;
    }
}

static int load_theme(const char *path)
{
    enum { TMT_DISKSTREAM = 213, TMT_OPACITY = 2430, TMT_SIZINGMARGINS = 3601, TMT_ATLASRECT = 8002 };
    static const int needed[] = {PART_BOTTOM, PART_LEFT, PART_LIGHT, PART_STREAKS, PART_RIGHT};
    gchar *contents = NULL;
    gsize length = 0;
    if (!g_file_get_contents(path, &contents, &length, NULL)) return 0;
    Bytes pe = {(unsigned char *)contents, length}, classes = resource(pe, "CMAP", 0);
    Bytes records = resource(pe, "VARIANT", 0);
    uint32_t class = 0, stream = 0;
    size_t at = 0;
    int found = 0;
    /* the names of the classes, each ended by a 0 and padded to 8 bytes */
    while (at < classes.size) {
        size_t end = at;
        while (at16(classes, end)) end += 2;
        if (end - at == 18 && same_name(classes, at, "DWMWindow")) { found = 1; break; }
        at = (end + 2 + 7) & ~(size_t)7;
        class++;
    }
    /* property, type, class, part, state, resource, reserved, size; the value */
    for (at = 0; found && at + 32 <= records.size; at += 32 + (((size_t)at32(records, at + 28) + 7) & ~(size_t)7)) {
        uint32_t property = at32(records, at), part = at32(records, at + 12), state = at32(records, at + 16);
        if (at32(records, at + 8) != class || part >= PARTS) continue;
        if (property == TMT_DISKSTREAM && !part) stream = at32(records, at + 20);
        else if (property == TMT_OPACITY && state >= 1 && state <= 4) parts[part].opacity[state - 1] = at32(records, at + 32);
        else if (property == TMT_SIZINGMARGINS && !state)
            for (int i = 0; i < 4; i++) parts[part].margin[i] = at32(records, at + 32 + 4 * i);
        else if (property == TMT_ATLASRECT && !state) {
            parts[part].x = at32(records, at + 32), parts[part].y = at32(records, at + 36);
            parts[part].w = (int)at32(records, at + 40) - parts[part].x;
            parts[part].h = (int)at32(records, at + 44) - parts[part].y;
        }
    }
    Bytes png = stream ? resource(pe, "STREAM", stream) : (Bytes){0};
    GdkPixbuf *picture = NULL;
    if (png.size) {
        GdkPixbufLoader *loader = gdk_pixbuf_loader_new();
        if (gdk_pixbuf_loader_write(loader, png.data, png.size, NULL) && gdk_pixbuf_loader_close(loader, NULL)) {
            if ((picture = gdk_pixbuf_loader_get_pixbuf(loader))) picture = gdk_pixbuf_add_alpha(picture, FALSE, 0, 0, 0);
        } else gdk_pixbuf_loader_close(loader, NULL);
        g_object_unref(loader);
    }
    read_moves(pe);
    g_free(contents);
    if (!picture) return 0;
    int w = gdk_pixbuf_get_width(picture), h = gdk_pixbuf_get_height(picture);
    for (int i = 0; i < PARTS; i++)
        if (parts[i].x < 0 || parts[i].y < 0 || parts[i].w < 0 || parts[i].h < 0 || parts[i].x > w - parts[i].w ||
            parts[i].y > h - parts[i].h)
            memset(&parts[i], 0, sizeof(parts[i]));
    /* Windows 8's part of this number is one of its small Close symbols */
    if (parts[PART_STREAKS].w && parts[PART_STREAKS].w < 64) {
        flat = 1;
        load_shadows(picture);
        g_object_unref(picture);
        return 1;
    }
    vista = !parts[PART_ONLY_WIN7].w;
    load_shadows(picture);
    int good = parts[vista ? PART_TOP_VISTA : PART_TOP_WIN7].w > 0;
    for (size_t i = 0; i < sizeof(needed) / sizeof(*needed); i++) good &= parts[needed[i]].w > 0;
    if (good) {
        atlas = upload(picture, 0, 0, w, h);
        streaks = upload(picture, parts[PART_STREAKS].x, parts[PART_STREAKS].y, parts[PART_STREAKS].w, parts[PART_STREAKS].h);
        if (streaks) XRenderSetPictureFilter(dpy, streaks, FilterBilinear, NULL, 0);
    }
    g_object_unref(picture);
    return atlas && streaks;
}

static void handle(XEvent *e)
{
    Win *w;
    switch (e->type) {
#ifdef HAVE_XPRESENT
    case GenericEvent:
        if (present_op && e->xcookie.extension == present_op && XGetEventData(dpy, &e->xcookie)) {
            const XPresentCompleteNotifyEvent *c = e->xcookie.data;
            if (e->xcookie.evtype == PresentCompleteNotify && c->serial_number == shown_serial) pending = 0;
            XFreeEventData(dpy, &e->xcookie);
        }
        break;
#endif
    case CreateNotify:
        if (e->xcreatewindow.parent == root) add(e->xcreatewindow.window);
        break;
    case DestroyNotify:
        if (magnifier.owner && e->xdestroywindow.window == magnifier.owner) {
            XDeleteProperty(dpy, root, A_MAGNIFICATION);
            if (read_magnification()) add_dirty_rect(0, 0, width, height);
        }
        if (flip.phase && e->xdestroywindow.window == flip.owner) flip.phase = 0, add_dirty_rect(0, 0, width, height);
        if (peek.owner && e->xdestroywindow.window == peek.owner) {
            end_peek();
        }
        if ((w = ghost_of(e->xdestroywindow.window)) && w->move == MOVE_WAIT) start(w, MOVE_CLOSE);
        if ((w = find(e->xdestroywindow.window))) drop(w, 1);
        break;
    case ReparentNotify:
        if (e->xreparent.parent == root) add(e->xreparent.window);
        else if ((w = find(e->xreparent.window))) drop(w, 0);
        break;
    case MapNotify:
        if ((w = find(e->xmap.window))) {
            Win *ghost = ghost_of(w->id);
            if (ghost) drop_ghost(ghost);
            w->a.map_state = IsViewable;
            w->move = MOVE_NONE;
            w->seen = 0;
            forget_pixmap(w);
            forget_shape(w);
            if (w->a.class == InputOutput) {
                read_opacity(w);
                read_glass(w);
                read_edge(w);
                read_glow(w);
                read_cloaked(w);
                read_transition(w);
                if (!w->thumbs) read_thumbs(w);
            }
        }
        break;
    case UnmapNotify:
        if ((w = find(e->xunmap.window))) {
            if (visible(w)) dirty_window(w);
            /* Where Wine did not say what for, the window manager hid it, or its program has ended: soon it is known */
            if (visible(w) && w->said) leave_ghost(w, w->said == MOVE_MINIMIZE || w->said == MOVE_CLOSE ? w->said : MOVE_WAIT);
            else if (visible(w) && frame_of(w)) leave_ghost(w, MOVE_WAIT);
            w->move = MOVE_NONE;
            w->a.map_state = IsUnmapped;
            w->seen = 0;
            /* the picture of a minimized window */
            if (w->a.override_redirect) forget_pixmap(w);
            read_kept_picture(w);
        }
        break;
    case ConfigureNotify:
        if (e->xconfigure.window == root && (e->xconfigure.width != width || e->xconfigure.height != height)) {
            width = e->xconfigure.width, height = e->xconfigure.height;
            make_buffers();
        } else configure(&e->xconfigure);
        break;
    case CirculateNotify:
        if ((w = find(e->xcirculate.window))) {
            take_out(w);
            if (e->xcirculate.place == PlaceOnTop) w->below = top, top = w;
            else put_above(w, None);
            if (visible(w)) dirty_window(w);
        }
        break;
    case PropertyNotify:
        if (e->xproperty.window == root) {
            if (e->xproperty.atom == A_ROOT_PIXMAP || e->xproperty.atom == A_SETROOT) {
                if (background) XRenderFreePicture(dpy, background);
                background = None;
                add_dirty_rect(0, 0, width, height);
            } else if (e->xproperty.atom == A_COMPOSITION) {
                read_composition();
                for (w = top; w; w = w->below) if (w->a.class == InputOutput) read_glass(w);
                add_dirty_rect(0, 0, width, height);
            } else if (e->xproperty.atom == A_PEEK) {
                read_peek();
            } else if (e->xproperty.atom == A_SNAP) {
                read_snap();
            } else if (e->xproperty.atom == A_FLIP) {
                read_flip();
                add_dirty_rect(0, 0, width, height);
            } else if (e->xproperty.atom == A_MAGNIFICATION && read_magnification()) {
                follow_pointer();
                add_dirty_rect(0, 0, width, height);
            }
        } else if ((e->xproperty.atom == A_OPACITY || e->xproperty.atom == A_GLASS || e->xproperty.atom == A_EDGE ||
                    e->xproperty.atom == A_GLOW) &&
                   (w = find(e->xproperty.window))) {
            if (visible(w)) dirty_window(w);
            if (e->xproperty.atom == A_OPACITY) read_opacity(w);
            else if (e->xproperty.atom == A_EDGE) read_edge(w);
            else if (e->xproperty.atom == A_GLOW) read_glow(w);
            else read_glass(w);
            if (visible(w)) dirty_window(w);
        } else if (e->xproperty.atom == A_TRANSITION && (w = find(e->xproperty.window))) {
            Win *ghost = ghost_of(w->id);
            read_transition(w);
            if (ghost && ghost->move == MOVE_WAIT && (w->said == MOVE_MINIMIZE || w->said == MOVE_CLOSE)) {
                ghost->button = w->button;
                start(ghost, w->said);
            }
        } else if (e->xproperty.atom == A_NO_PEEK && (w = find(e->xproperty.window))) {
            read_no_peek(w);
        } else if (e->xproperty.atom == A_NATIVE && (w = find(e->xproperty.window))) {
            read_native(w);
        } else if (e->xproperty.atom == A_CLOAKED && (w = find(e->xproperty.window))) {
            if (visible(w)) dirty_window(w);
            read_cloaked(w);
            if (visible(w)) dirty_window(w);
        } else if (e->xproperty.atom == A_PICTURE && (w = find(e->xproperty.window))) {
            read_kept_picture(w);
            dirty_thumbs_of(w);
        } else if ((e->xproperty.atom == A_HWND || e->xproperty.atom == A_CLIENT || e->xproperty.atom == A_THUMBNAILS) &&
                   (w = find(e->xproperty.window))) {
            if (e->xproperty.atom == A_THUMBNAILS) {
                if (visible(w)) dirty_window(w);
                read_thumbs(w);
                if (visible(w)) dirty_window(w);
            } else {
                if (e->xproperty.atom == A_HWND) read_hwnd(w);
                else read_client(w);
                dirty_thumbs_of(w);
            }
        }
        break;
    default:
        if (e->type == damage_event + XDamageNotify) damaged((XDamageNotifyEvent *)e);
        else if (e->type == shape_event + ShapeNotify && (w = find(((XShapeEvent *)e)->window))) {
            if (visible(w)) dirty_window(w);
            forget_shape(w);
        }
    }
}

int main(int argc, char **argv)
{
    int event, error, major = 0, minor = 4;
    char name[32];
    const char *theme = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--no-shadows")) shadows = 0;
        else if (!strcmp(argv[i], "--theme") && i + 1 < argc) theme = argv[++i];
        else {
            fprintf(stderr, "usage: glass [--no-shadows] [--theme FILE]\n");
            return 2;
        }
    }
    if (!(dpy = XOpenDisplay(NULL))) {
        fprintf(stderr, "glass: cannot open the display\n");
        return 1;
    }
    screen = DefaultScreen(dpy), root = RootWindow(dpy, screen);
    width = DisplayWidth(dpy, screen), height = DisplayHeight(dpy, screen);
    if (!XCompositeQueryExtension(dpy, &event, &error) || !XCompositeQueryVersion(dpy, &major, &minor) ||
        (!major && minor < 3) || !XDamageQueryExtension(dpy, &damage_event, &error) ||
        !XFixesQueryExtension(dpy, &event, &error) || !XRenderQueryExtension(dpy, &event, &error) ||
        !XShapeQueryExtension(dpy, &shape_event, &error)) {
        fprintf(stderr, "glass: the X server lacks Composite, Damage, XFixes, Render or Shape\n");
        return 1;
    }
    major = 2, minor = 0;
    XFixesQueryVersion(dpy, &major, &minor);
    major = 1, minor = 1;
    XDamageQueryVersion(dpy, &major, &minor);
    if (XRenderQueryVersion(dpy, &major, &minor)) blends = major || minor >= 11;
    /* Wine leaves the frames to us: none at all would be worse than Basic ones */
    if (theme && !load_theme(theme)) {
        fprintf(stderr, "glass: no pictures of glass in %s\n", theme);
        return 1;
    }
    snprintf(name, sizeof(name), "_NET_WM_CM_S%d", screen);
    Atom selection = XInternAtom(dpy, name, False);
    XSetErrorHandler(redirect_error);
    XCompositeRedirectSubwindows(dpy, root, CompositeRedirectManual);
    XSync(dpy, False);
    if (owner_error || XGetSelectionOwner(dpy, selection)) {
        fprintf(stderr, "glass: another compositor runs\n");
        return 1;
    }
    XSetErrorHandler(ignore_error);
    Window owner = XCreateSimpleWindow(dpy, root, -1, -1, 1, 1, 0, 0, 0);
    XSetSelectionOwner(dpy, selection, owner, CurrentTime);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);

    A_OPACITY = XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False);
    A_GLASS = XInternAtom(dpy, "_WIN4WINE_GLASS", False);
    A_ROOT_PIXMAP = XInternAtom(dpy, "_XROOTPMAP_ID", False);
    A_SETROOT = XInternAtom(dpy, "_XSETROOT_ID", False);
    A_COMPOSITION = XInternAtom(dpy, "_WIN4WINE_COMPOSITION", False);
    A_HWND = XInternAtom(dpy, "_WIN4WINE_HWND", False);
    A_CLIENT = XInternAtom(dpy, "_WIN4WINE_CLIENT", False);
    A_THUMBNAILS = XInternAtom(dpy, "_WIN4WINE_THUMBNAILS", False);
    A_CLOAKED = XInternAtom(dpy, "_WIN4WINE_CLOAKED", False);
    A_PICTURE = XInternAtom(dpy, "_WIN4WINE_PICTURE", False);
    A_EDGE = XInternAtom(dpy, "_WIN4WINE_GLASS_EDGE", False);
    A_GLOW = XInternAtom(dpy, "_WIN4WINE_GLASS_GLOW", False);
    A_MAGNIFICATION = XInternAtom(dpy, "_WIN4WINE_MAGNIFICATION", False);
    A_TRANSITION = XInternAtom(dpy, "_WIN4WINE_TRANSITION", False);
    A_NATIVE = XInternAtom(dpy, "_WIN4WINE_NATIVE", False);
    A_PEEK = XInternAtom(dpy, "_WIN4WINE_PEEK", False);
    A_FLIP = XInternAtom(dpy, "_WIN4WINE_FLIP", False);
    A_SNAP = XInternAtom(dpy, "_WIN4WINE_SNAP", False);
    A_NO_PEEK = XInternAtom(dpy, "_WIN4WINE_NO_PEEK", False);
    dirty = XFixesCreateRegion(dpy, NULL, 0);
    /* Drawn on, but the pointer goes through it */
    overlay = XCompositeGetOverlayWindow(dpy, root);
    XserverRegion none = XFixesCreateRegion(dpy, NULL, 0);
    XFixesSetWindowShapeRegion(dpy, overlay, ShapeInput, 0, 0, none);
    XFixesDestroyRegion(dpy, none);
#ifdef HAVE_XPRESENT
    int opcode;
    if (XPresentQueryExtension(dpy, &opcode, &event, &error)) {
        present_op = opcode;
        XPresentSelectInput(dpy, overlay, PresentCompleteNotifyMask);
    }
#endif
    if (!present_op) {
        XRenderPictureAttributes pa = {.subwindow_mode = IncludeInferiors};
        target = XRenderCreatePicture(dpy, overlay, format_of(DefaultVisual(dpy, screen)), CPSubwindowMode, &pa);
    }
    XRenderColor black = {0, 0, 0, 0x7000};
    shadow_black = XRenderCreateSolidFill(dpy, &black);
    shadow_corner = make_shadow_corner();
    make_buffers();

    XGrabServer(dpy);
    XSelectInput(dpy, root, SubstructureNotifyMask | StructureNotifyMask | PropertyChangeMask);
    read_composition();
    read_magnification();
    read_peek();
    Window r, parent, *children = NULL;
    unsigned int count = 0;
    XQueryTree(dpy, root, &r, &parent, &children, &count);
    for (unsigned int i = 0; i < count; i++) add(children[i]);
    if (children) XFree(children);
    XUngrabServer(dpy);
    XSync(dpy, False);

    double painted = 0;
    int waiting = 1;   /* something may have to be drawn */
    while (!quit) {
        while (XPending(dpy)) {
            XEvent e;
            int before = pending;
            XNextEvent(dpy, &e);
            handle(&e);
            if (before == pending) waiting = 1;
        }
        if (pending && now() - sent >= SHOWN_MS) pending = 0;
        if (peek.key && !windows_key_down()) end_peek(), waiting = 1;
        double left = pending ? SHOWN_MS - (now() - sent) : present_op ? 0 : FRAME_MS - (now() - painted);
        if (waiting && !pending && left <= 0) {
            int moved = follow_pointer();
            waiting = move_windows();
            waiting |= peek_windows();
            waiting |= move_snap();
            if (flipping()) {
                if (flip.phase == 3 || !flip.phase || flip_view() < 1 || part_of_time(flip.flipped, flip.flip_lasts) < 1) waiting = 1;
                if (waiting || !region_empty(dirty)) add_dirty_rect(0, 0, width, height);
            }
            if (moved) dirty_lenses();
            if (!region_empty(dirty)) paint();
            else if (moved) present();
            else continue;
            painted = now();
            continue;
        }
        struct pollfd fd = {ConnectionNumber(dpy), POLLIN, 0};
        XFlush(dpy);
        int still = shows_pointer() ? present_op ? 5 : FRAME_MS : -1;
        if (peek.key && still < 0) still = 30;
        int ready = poll(&fd, 1, waiting || pending ? (int)left + 1 : still);
        if (ready > 0 && (fd.revents & (POLLHUP | POLLERR))) break;
        if (!ready && !pending && still > 0 && shows_pointer()) waiting = 1;   /* where the pointer is */
    }
    XCompositeReleaseOverlayWindow(dpy, root);
    XCloseDisplay(dpy);
    return 0;
}
