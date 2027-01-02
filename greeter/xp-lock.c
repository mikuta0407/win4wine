/* Lock the XP session behind XP's Welcome screen, as Fast User Switching shows it.
 *
 *   xp-lock [--dpi N] [--assets DIR] [--behind] [--grace SECONDS] [--switch] [--standby]
 *
 * The session supervisor runs this (session/screen.c). It covers the screen
 * with a window of its own, which the WM keeps on top (_WIN4WINE_LOCK), holds
 * the keyboard and the pointer, and shows the session's user with the number of
 * programs running. PAM checks the password (/etc/pam.d/win4wine-lock,
 * greeter/install.sh); no Microsoft code sees it.
 *
 * It draws XP's Welcome screen (greeter/welcome.c) from the user's XP files
 * (logonui.exe's bitmaps and strings, the XP fonts), in its one state here:
 * the list with the session's user, without "Turn off computer".
 *
 * With --behind a screen saver is starting: the window goes below the screen
 * saver's as soon as that one is there, takes no input, and comes to the front
 * when the screen saver's window goes. Within --grace seconds of the start that
 * unlocks without a password, as XP's grace period does.
 *
 * With --switch the display manager's logon screen is about to take over (Switch
 * User): the locked screen is black, not this one for a moment before that. It
 * shows itself when that does not come, or at a key or a click later.
 *
 * With --standby it is started ahead of the lock: it loads and draws what it
 * can without the display, then waits on stdin for "start", followed by any
 * of --behind, --grace and --switch, and locks. It holds no X connection while it waits,
 * so nothing wakes it, and it reads the keyboard layout and the screen's size
 * when it locks.
 *
 * Lines on stdin:  yield (a screen saver starts over the locked screen),
 * saver-ended, lock (no grace period any more), switch (as --switch), unlock (the display manager's
 * logon screen let the user back in).  Lines on stdout: locked (it
 * holds the keyboard and the pointer), behind.
 *
 * Exit status: 0 unlocked, 2 it cannot lock on this machine (not set up), any
 * other: it failed while the screen should be locked. One that had waited
 * (--standby) and then fails exits with 1, so that a new one is tried.
 *
 * For tests: --render FILE.png --size WxH --state STATE draws one state into a
 * PNG file and ends (STATE: list, note, one, hover, empty, password, caret, error), with
 * --picture as the user's picture.
 *
 * bridge-wm/build.sh builds it into .local/bridge/xp-lock.
 */
#include <cairo.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "lockpam.h"
#include "textedit.h"
#include "welcome.h"

#define CONFIG "/etc/win4wine/greeter.json"
#define SETTLE_US 300000                      /* a screen saver's window may be away within the grace period */
#define GRAB_FAST_US 100000                   /* between tries to grab, while they hurry */
#define GRAB_SLOW_US 500000
#define GRAB_HURRY_US 2000000
#define CARET_BLINK_US 530000                 /* Windows' default */
#define BLANK_DEAF_US 1500000                 /* keys still held from Win+L, on a black screen */
#define BLANK_US 10000000                     /* for the logon screen to take over */
#define LONGEST 127                           /* characters of a password, as XP's box takes */


static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list args;
    char *text;

    va_start(args, format);
    text = g_strdup_vprintf(format, args);
    va_end(args);
    fprintf(stderr, "xp-lock: %s\n", text);
    g_free(text);
}

static void report(const char *word)
{
    /* When the supervisor is gone the screen stays locked. */
    if (printf("%s\n", word) >= 0)
        fflush(stdout);
}

/* ---- the screen: greeter/welcome.c's, in mode "list" with the session's user alone ------ */

static Assets *assets;
static WelcomeScreen *welcome;

/* The lock's state of it. */
typedef struct {
    char *name, *picture_path;
    gboolean hover, selected, prompt, error, caret;
    GString *password;   /* the screen's own */
} LockScreen;

static LockScreen screen;
static TextEdit password_edit;

/* The state into the Welcome screen, before it is asked or drawn. */
static void sync_screen(void)
{
    WelcomeUser *user = &welcome->users[0];

    welcome->hover = screen.hover ? 0 : -1;
    welcome->selected = screen.selected ? 0 : -1;
    welcome->prompt = screen.prompt;
    welcome->error = screen.error;
    welcome->caret = screen.caret;
    text_edit_selection(&password_edit, welcome->password, &welcome->selected_from, &welcome->selected_to);
    welcome->caret_at = password_edit.at;
    if (screen.picture_path) {   /* given once; one that cannot be read is given up by the screen */
        g_free(user->picture);
        user->picture = screen.picture_path;
        screen.picture_path = NULL;
    }
}

static gboolean item_at(int width, int height, int x, int y)
{
    sync_screen();
    return welcome_item_at(welcome, width, height, x, y) == 0;
}

static void password_rects(int width, int height, Rect *edit, Rect *go)
{
    sync_screen();
    welcome_password_rects(welcome, width, height, edit, go);
}

static cairo_surface_t *render(int width, int height)
{
    sync_screen();
    return welcome_render(welcome, width, height, 1.0);
}

/* ---- setting up -------------------------------------------------------------------------- */

/* The assets and the screen with the session's user alone; FALSE with a message when something is missing. */
static gboolean setup(const char *assets_option, int dpi)
{
    char *config = NULL, *root = NULL, *picture_name = NULL, *problem = NULL, *display;
    struct passwd *entry = getpwuid(getuid());

    if (g_file_get_contents(CONFIG, &config, NULL, NULL) || !assets_option) {
        if (!config) {
            log_line("cannot lock the screen: %s is missing", CONFIG);
            return FALSE;
        }
        root = json_value(config, "assets");
        picture_name = json_value(config, "picture");
    } else {
        root = g_strdup(assets_option);
    }
    g_free(config);
    if (!root) {
        log_line("cannot lock the screen: no assets");
        return FALSE;
    }
    assets = assets_open(root, NULL, &problem);
    if (!assets) {
        log_line("cannot lock the screen: %s", problem);
        g_free(problem);
        return FALSE;
    }
    text_context();
    welcome = welcome_screen_new(assets, dpi);
    welcome->power = FALSE;   /* no "Turn off computer" on the lock screen */

    screen.name = g_strdup(entry ? entry->pw_name : "?");
    {
        char **gecos = g_strsplit(entry && entry->pw_gecos ? entry->pw_gecos : "", ",", 2);
        display = g_strdup(gecos[0] && *gecos[0] ? gecos[0] : screen.name);
        g_strfreev(gecos);
    }
    {
        char *own[] = {g_build_filename("/var/lib/AccountsService/icons", screen.name, NULL),
                       g_build_filename(entry ? entry->pw_dir : g_get_home_dir(), ".face", NULL)};
        for (int i = 0; i < 2; i++) {
            if (!screen.picture_path && g_file_test(own[i], G_FILE_TEST_IS_REGULAR) && !access(own[i], R_OK))
                screen.picture_path = g_strdup(own[i]);
            g_free(own[i]);
        }
        if (!screen.picture_path)
            screen.picture_path = g_build_filename(root, "pictures", picture_name ? picture_name : "beach.bmp", NULL);
    }
    g_free(picture_name);
    welcome_add_user(welcome, screen.name, display, NULL);
    g_free(display);
    g_free(root);
    screen.prompt = TRUE;
    screen.caret = TRUE;
    screen.password = welcome->password;
    return TRUE;
}

static void set_note(int count)
{
    welcome_set_programs(welcome, 0, count);
}

/* The number of programs for the logon screen's note under this user's name:
 * COUNT, or -1 when the session is no longer locked. Failing is harmless. */
static void tell_programs(int count)
{
    char *path = g_strdup_printf(WELCOME_SHARED "/.programs-%s", screen.name), text[16];

    if (count < 0) {
        unlink(path);
    } else {
        int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644);
        int length = snprintf(text, sizeof text, "%d\n", count);
        if (file >= 0) {
            if (fchmod(file, 0644) || write(file, text, length) != length)
                unlink(path);
            close(file);
        }
    }
    g_free(path);
}

/* Draw off screen what the lock screen will show, so that its images and fonts
 * are loaded: the list with the note, then the password box with the balloon. */
static void warm(void)
{
    cairo_surface_t *surface;

    set_note(2);
    surface = render(1024, 600);
    cairo_surface_destroy(surface);
    screen.selected = TRUE;
    screen.error = TRUE;
    surface = render(1024, 600);
    cairo_surface_destroy(surface);
    screen.selected = screen.error = FALSE;
    set_note(0);
}

/* ---- the lock -------------------------------------------------------------------------- */

typedef enum { WAIT, BEHIND, FRONT } State;

static Display *d;
static Window root, window, saver;
static int width, height, depth;
static State state = WAIT;
static gboolean grabbed, hand, dirty = TRUE;
static gint64 grab_at, grab_since, blink_at, settle_at, started;
static double grace;
static gboolean switching;           /* --switch: the next time in front is black */
static gint64 blank_since, blank_check;
static Cursor cursor_default, cursor_pointer, cursor_none;
static Pixmap pixmap;
static GC gc;
static cairo_surface_t *frames[2];   /* the screen with the caret off and on */
static guint8 *shown;               /* what the X server has, row by row */
static int finished[2] = {-1, -1};   /* the PAM thread's pipe */
static pthread_t checker;
static gboolean checking, result;
static char *secret;
static Atom atom_lock, atom_client_list, atom_class, atom_state, atom_skip, atom_type, atom_dock, atom_desktop;
static guint32 (*keysym_to_utf32)(guint32);

static int ignore_errors(Display *display, XErrorEvent *event)
{
    return 0; /* a window that went meanwhile */
}

static void refresh(void)
{
    for (int i = 0; i < 2; i++)
        if (frames[i]) {
            cairo_surface_destroy(frames[i]);
            frames[i] = NULL;
        }
    dirty = TRUE;
}

static cairo_surface_t *black(int w, int h)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t *cr = cairo_create(surface);

    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

/* Draw the screen, and send the X server the rows that changed. */
static void draw_screen(void)
{
    int caret = screen.caret ? 1 : 0, stride, top, bottom;
    guint8 *data;
    XImage *image;

    dirty = FALSE;
    /* A blinking caret goes between two images. */
    if (!frames[caret] && blank_since)
        frames[caret] = black(width, height);
    if (!frames[caret])
        frames[caret] = render(width, height);
    data = cairo_image_surface_get_data(frames[caret]);
    stride = cairo_image_surface_get_stride(frames[caret]);
    if (!pixmap) {
        pixmap = XCreatePixmap(d, root, width, height, depth);
        top = 0, bottom = height;
        g_free(shown);
        shown = g_malloc((gsize)stride * height);
    } else {
        top = -1, bottom = -1;
        for (int y = 0; y < height; y++)
            if (memcmp(data + (gsize)y * stride, shown + (gsize)y * stride, stride)) {
                if (top < 0)
                    top = y;
                bottom = y + 1;
            }
        if (top < 0)
            return;
    }
    image = XCreateImage(d, DefaultVisual(d, DefaultScreen(d)), depth, ZPixmap, 0,
                         (char *)data + (gsize)top * stride, width, bottom - top, 32, stride);
    XPutImage(d, pixmap, gc, image, 0, 0, 0, top, width, bottom - top);
    image->data = NULL;
    XDestroyImage(image);
    memcpy(shown + (gsize)top * stride, data + (gsize)top * stride, (gsize)(bottom - top) * stride);
    /* Set again: the server may have copied the pixmap. */
    XSetWindowBackgroundPixmap(d, window, pixmap);
    XClearArea(d, window, 0, top, width, bottom - top, False);
}

static void resize(int w, int h)
{
    width = w, height = h;
    XResizeWindow(d, window, w, h);
    if (pixmap) {
        XFreePixmap(d, pixmap);
        pixmap = 0;
    }
    refresh();
}

static unsigned char *property(Window w, Atom name, Atom type, unsigned long *count)
{
    Atom actual;
    int format;
    unsigned long after;
    unsigned char *value = NULL;

    *count = 0;
    if (XGetWindowProperty(d, w, name, 0, 4096, False, type, &actual, &format, count, &after, &value) != Success ||
        actual == None) {
        if (value)
            XFree(value);
        *count = 0;
        return NULL;
    }
    return value;
}

static gboolean has_atom(Window w, Atom name, Atom wanted1, Atom wanted2)
{
    unsigned long count;
    Atom *atoms = (Atom *)property(w, name, XA_ATOM, &count);
    gboolean found = FALSE;

    for (unsigned long i = 0; atoms && i < count; i++)
        found |= atoms[i] == wanted1 || (wanted2 && atoms[i] == wanted2);
    if (atoms)
        XFree(atoms);
    return found;
}

/* The WM_CLASS instance name, lower case, or NULL. */
static char *instance(Window w)
{
    XClassHint hint = {NULL, NULL};
    char *name = NULL;

    if (XGetClassHint(d, w, &hint)) {
        name = hint.res_name ? g_ascii_strdown(hint.res_name, -1) : NULL;
        if (hint.res_name)
            XFree(hint.res_name);
        if (hint.res_class)
            XFree(hint.res_class);
    }
    return name;
}

/* The windows that have a button on the taskbar, as far as X tells them apart. */
static int programs(void)
{
    unsigned long count, n;
    Window *clients = (Window *)property(root, atom_client_list, XA_WINDOW, &count);
    int found = 0;

    for (unsigned long i = 0; clients && i < count; i++) {
        Window w = clients[i], owner;
        unsigned char *raw = property(w, atom_class, AnyPropertyType, &n);
        char *class_name = raw ? g_ascii_strdown((char *)raw, n) : g_strdup(""), *names = instance(w);
        gboolean skip = !strcmp(class_name, "shell_traywnd") || !strcmp(class_name, "progman") ||
                        !strcmp(class_name, "workerw") || XGetTransientForHint(d, w, &owner) ||
                        has_atom(w, atom_state, atom_skip, 0) || has_atom(w, atom_type, atom_dock, atom_desktop) ||
                        (names && g_str_has_suffix(names, ".scr"));
        if (raw)
            XFree(raw);
        g_free(class_name);
        g_free(names);
        found += !skip;
    }
    if (clients)
        XFree(clients);
    return found;
}

static void reset(void)
{
    screen.selected = screen.hover = screen.error = FALSE;
    screen.prompt = FALSE;
    g_string_truncate(screen.password, 0);
    refresh();
}

static void select_user(gboolean on)
{
    screen.selected = on;
    g_string_truncate(screen.password, 0);
    screen.error = FALSE;
    screen.caret = TRUE;
    screen.prompt = on;
    refresh();
}

static void grab(void)
{
    int keyboard, pointer;
    gint64 now;

    grab_at = 0;
    keyboard = XGrabKeyboard(d, window, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    pointer = XGrabPointer(d, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                           GrabModeAsync, None, blank_since ? cursor_none : cursor_default, CurrentTime);
    if (keyboard == GrabSuccess && pointer == GrabSuccess) {
        XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
        hand = FALSE;
        if (!grabbed) {
            grabbed = TRUE;
            report("locked");
        }
        return;
    }
    /* Another program holds one, such as an open menu: it lets go when it
     * notices that it lost the focus. */
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    now = g_get_monotonic_time();
    grab_at = now + (now - grab_since < GRAB_HURRY_US ? GRAB_FAST_US : GRAB_SLOW_US);
}

static void ungrab(void)
{
    XUngrabKeyboard(d, CurrentTime);
    XUngrabPointer(d, CurrentTime);
    grabbed = FALSE;
    grab_at = 0;
}

/* Whether another virtual terminal is on the monitor: the logon screen's. */
static gboolean elsewhere(void)
{
    const char *own = g_getenv("XDG_VTNR");
    char *active = NULL, *mine;
    gboolean other = FALSE;

    if (own && *own && g_file_get_contents("/sys/class/tty/tty0/active", &active, NULL, NULL)) {
        mine = g_strdup_printf("tty%s", own);
        other = strcmp(g_strstrip(active), mine) != 0;
        g_free(mine);
    }
    g_free(active);
    return other;
}

/* The black screen before the logon screen takes over, or the end of it. */
static void blank(gboolean on)
{
    blank_since = on ? g_get_monotonic_time() : 0;
    blank_check = on ? blank_since + BLANK_US : 0;
    if (grabbed)
        XChangeActivePointerGrab(d, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                                 on ? cursor_none : cursor_default, CurrentTime);
    hand = FALSE;
    refresh();
}

static void front(void)
{
    int count = programs();

    state = FRONT;
    blank(switching);
    switching = FALSE;
    saver = 0;
    settle_at = 0;
    /* XP (SP3, one account): each lock shows the password box, ready to type in. */
    select_user(TRUE);
    screen.hover = FALSE;
    set_note(count);
    tell_programs(count);
    draw_screen();
    XMapRaised(d, window);
    XSync(d, False);
    grab_since = g_get_monotonic_time();
    grab();
}

/* Whether W is a screen saver that covers the screen. */
static gboolean saver_window(Window w)
{
    char *names = instance(w);
    XWindowAttributes attributes;
    gboolean yes = names && g_str_has_suffix(names, ".scr") && XGetWindowAttributes(d, w, &attributes) &&
                   attributes.map_state == IsViewable && attributes.width >= width && attributes.height >= height;

    g_free(names);
    return yes;
}

static Window find_saver(void)
{
    Window parent, root_return, *children = NULL, found = 0;
    unsigned int count = 0;

    if (XQueryTree(d, root, &root_return, &parent, &children, &count)) {
        for (int i = (int)count - 1; i >= 0 && !found; i--)
            if (saver_window(children[i]))
                found = children[i];
        if (children)
            XFree(children);
    }
    return found;
}

static void stack_below(Window sibling)
{
    XWindowChanges changes = {.sibling = sibling, .stack_mode = Below};
    XConfigureWindow(d, window, CWSibling | CWStackMode, &changes);
}

/* Wait below the screen saver's window, without the keyboard and the pointer. */
static void behind(Window w)
{
    gboolean first = state != BEHIND;

    if (state == FRONT) {
        ungrab();
        reset();
    }
    state = BEHIND;
    saver = w;
    settle_at = 0;
    stack_below(w);
    if (first) {
        draw_screen();
        XMapWindow(d, window);
        stack_below(w);
        report("behind");
    }
    XSync(d, False);
}

static void unlock(void)
{
    XUnmapWindow(d, window);
    ungrab();
    XSync(d, False);
    tell_programs(-1);
    exit(0);
}

static void saver_gone(void)
{
    if (grace > 0 && (g_get_monotonic_time() - started) / 1e6 < grace)
        unlock();
    front();
}

static void command(const char *word)
{
    if (!strcmp(word, "yield") && state == FRONT) {
        grace = 0;
        ungrab();
        reset();
        state = BEHIND; /* its window raises itself above */
        saver = 0;
        draw_screen();
    } else if (!strcmp(word, "switch") && state == FRONT && !checking) {
        /* Should the user come back to it, it asks for the password as at each lock. */
        select_user(TRUE);
        screen.hover = FALSE;
        blank(TRUE);
    } else if (!strcmp(word, "lock")) {
        grace = 0;
    } else if (!strcmp(word, "saver-ended") && state != FRONT) {
        saver_gone();
    } else if (!strcmp(word, "unlock")) {
        unlock();
    }
}

static void *check_password(void *data)
{
    char byte = '.';

    result = pam_check(screen.name, secret);
    if (write(finished[1], &byte, 1) < 0) {
        /* the main loop notices nothing: it waits */
    }
    return NULL;
}

static void submit(void)
{
    if (!screen.prompt || checking)
        return;
    screen.prompt = screen.error = FALSE;
    g_free(secret);
    secret = g_strdup(screen.password->str);
    checking = TRUE;
    if (pthread_create(&checker, NULL, check_password, NULL)) {
        checking = FALSE;
        result = FALSE;
    }
    refresh();
}

static void checked(void)
{
    char byte;

    if (read(finished[0], &byte, 1) < 0)
        return;
    pthread_join(checker, NULL);
    checking = FALSE;
    if (secret) {
        memset(secret, 0, strlen(secret));
        g_free(secret);
        secret = NULL;
    }
    if (result)
        unlock();
    if (state != FRONT)
        return;
    /* XP: the balloon says the password was wrong; the box is empty again. */
    if (screen.selected) {
        screen.error = screen.prompt = TRUE;
        g_string_truncate(screen.password, 0);
        screen.caret = TRUE;
        refresh();
    }
}

/* The keys of the Welcome screen (as greeter/xp-greeter.c's key), for the lock's one user. */
static void key(const char *name, gunichar character, gboolean ctrl, gboolean shift)
{
    if (screen.selected && screen.prompt) {
        if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter")) {
            submit();
        } else if (!strcmp(name, "Escape")) {
            select_user(FALSE);
        } else {
            gsize before = screen.password->len;
            text_edit_key(&password_edit, screen.password, name, character, ctrl, shift, LONGEST, TRUE);
            if (screen.password->len > before)
                screen.error = FALSE;
        }
        screen.caret = TRUE;
        refresh();
        return;
    }
    if (!strcmp(name, "Up") || !strcmp(name, "Down")) {
        screen.hover = TRUE;
        refresh();
    } else if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "space")) {
        select_user(TRUE);
    } else if (!strcmp(name, "Escape") && screen.selected) {
        select_user(FALSE);
    }
}

static void keyboard(XKeyEvent *event)
{
    KeySym keysym = NoSymbol;
    unsigned int modifiers;
    const char *name;
    gunichar code = 0;

    if (!XkbLookupKeySym(d, event->keycode, event->state, &modifiers, &keysym) || keysym == NoSymbol || checking)
        return;
    if (keysym_to_utf32)
        code = keysym_to_utf32(keysym);
    else if ((keysym >= 0x20 && keysym <= 0x7e) || (keysym >= 0xa0 && keysym <= 0xff))
        code = keysym;
    else if (keysym >= 0x1000100 && keysym <= 0x110ffff)
        code = keysym - 0x1000000;
    if (event->state & (ControlMask | Mod1Mask | Mod4Mask))
        code = 0; /* Win+L's own L, Alt and Ctrl combinations type nothing (AltGr is Mod5) */
    name = XKeysymToString(keysym);
    if (event->state & (Mod1Mask | Mod4Mask) && !(event->state & ControlMask))
        name = NULL;
    key(name ? name : "", code, (event->state & ControlMask) != 0, (event->state & ShiftMask) != 0);
}

/* What is under the pointer: 1 the user, 2 the go button, 0 nothing. */
static int target(int x, int y)
{
    if (screen.selected && screen.prompt) {
        Rect edit, go;
        password_rects(width, height, &edit, &go);
        if (go.x <= x && x < go.x + go.w && go.y <= y && y < go.y + go.h)
            return 2;
    }
    return item_at(width, height, x, y) ? 1 : 0;
}

static int pressed = -1;

/* The password box was pressed, if X, Y is in it. */
static void press_password(const XButtonEvent *e)
{
    static Time last;
    static int last_x, last_y, clicks;
    Rect box, go;
    int x = e->x_root, y = e->y_root;

    if (!screen.selected || !screen.prompt)
        return;
    password_rects(width, height, &box, &go);
    if (x < box.x || x >= box.x + box.w || y < box.y || y >= box.y + box.h)
        return;
    /* Windows' double click: half a second, 4 pixels. */
    clicks = e->time - last < 500 && ABS(x - last_x) <= 2 && ABS(y - last_y) <= 2 ? clicks + 1 : 1;
    last = e->time, last_x = x, last_y = y;
    text_edit_press(&password_edit, screen.password, welcome_password_at(welcome, width, height, x),
                    (e->state & ShiftMask) != 0, clicks, TRUE);
    screen.caret = TRUE;
    refresh();
}

static void event(XEvent *e)
{
    if (blank_since && state == FRONT &&
        (e->type == KeyPress || e->type == ButtonPress || e->type == ButtonRelease || e->type == MotionNotify)) {
        /* Someone is at this screen after all. */
        if ((e->type == KeyPress || e->type == ButtonPress) &&
            g_get_monotonic_time() - blank_since > BLANK_DEAF_US)
            blank(FALSE);
        return;
    }
    if (e->type == KeyPress && state == FRONT) {
        keyboard(&e->xkey);
    } else if ((e->type == ButtonPress || e->type == ButtonRelease) && state == FRONT) {
        if (e->xbutton.button != 1 || checking)
            return;
        if (e->type == ButtonPress) {
            pressed = target(e->xbutton.x_root, e->xbutton.y_root);
            press_password(&e->xbutton);
        } else if (password_edit.held) {
            password_edit.held = FALSE;
            pressed = -1;
        } else {
            int now = target(e->xbutton.x_root, e->xbutton.y_root), was = pressed;
            pressed = -1;
            if (now != was) {
                refresh();
                return;
            }
            if (now == 0) {
                if (screen.selected && !item_at(width, height, e->xbutton.x_root, e->xbutton.y_root))
                    select_user(FALSE);
            } else if (now == 1) {
                if (!screen.selected)
                    select_user(TRUE);
            } else {
                submit();
            }
            refresh();
        }
    } else if (e->type == MotionNotify && state == FRONT && password_edit.held && screen.prompt) {
        text_edit_move(&password_edit, screen.password, welcome_password_at(welcome, width, height, e->xmotion.x_root));
        refresh();
    } else if (e->type == MotionNotify && state == FRONT) {
        int now = target(e->xmotion.x_root, e->xmotion.y_root);
        gboolean over = now == 1, is_hand;
        if (over != screen.hover) {
            screen.hover = over;
            refresh();
        }
        is_hand = now != 0 && !(now == 1 && screen.selected);
        if (is_hand != hand && grabbed) {
            hand = is_hand;
            XChangeActivePointerGrab(d, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                                     hand ? cursor_pointer : cursor_default, CurrentTime);
        }
    } else if (e->type == VisibilityNotify && state == FRONT) {
        if (e->xvisibility.state != VisibilityUnobscured)
            XRaiseWindow(d, window);
    } else if (e->type == ConfigureNotify && e->xconfigure.window == root) {
        if (e->xconfigure.width != width || e->xconfigure.height != height)
            resize(e->xconfigure.width, e->xconfigure.height);
    } else if ((e->type == MapNotify || e->type == ConfigureNotify) &&
               (e->type == MapNotify ? e->xmap.window : e->xconfigure.window) != window) {
        Window w = e->type == MapNotify ? e->xmap.window : e->xconfigure.window;
        if (saver != w && saver_window(w))
            behind(w);
    } else if ((e->type == UnmapNotify || e->type == DestroyNotify) &&
               (e->type == UnmapNotify ? e->xunmap.window : e->xdestroywindow.window) == saver && saver) {
        if (grace > 0 && (g_get_monotonic_time() - started) / 1e6 < grace)
            /* Wine may only be mapping it anew: look again shortly. */
            settle_at = g_get_monotonic_time() + SETTLE_US;
        else
            front();
    }
}

static void run(gboolean start_behind)
{
    int commands = STDIN_FILENO;
    GString *buffer = g_string_new(NULL);

    fcntl(commands, F_SETFL, fcntl(commands, F_GETFL) | O_NONBLOCK);
    if (start_behind) {
        Window w;
        draw_screen(); /* ready to be shown at once */
        if ((w = find_saver()))
            behind(w);
    } else {
        front();
    }
    for (;;) {
        gint64 now, wake = 0;
        struct pollfd fds[3];
        int n = 0, timeout;

        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            event(&e);
        }
        now = g_get_monotonic_time();
        if (grab_at && now >= grab_at)
            grab();
        if (settle_at && now >= settle_at) {
            Window w;
            settle_at = 0;
            if ((w = find_saver()))
                behind(w);
            else
                saver_gone();
        }
        if (blank_check && now >= blank_check) {
            blank_check = 0;
            /* Gone to the logon screen: black until the user is back, which
             * ends this program, or until a key. */
            if (state == FRONT && !elsewhere())
                blank(FALSE);
        }
        /* The caret blinks only while the password box shows. */
        if (state == FRONT && screen.selected && screen.prompt) {
            if (!blink_at) {
                blink_at = now + CARET_BLINK_US;
            } else if (now >= blink_at) {
                blink_at = now + CARET_BLINK_US;
                screen.caret = !screen.caret;
                dirty = TRUE;
            }
        } else {
            blink_at = 0;
        }
        if (dirty && state == FRONT)
            draw_screen();
        XFlush(d);
        if (XPending(d))
            continue;
        {
            gint64 times[] = {grab_at, settle_at, blink_at, blank_check};
            for (int i = 0; i < 4; i++)
                if (times[i] && (!wake || times[i] < wake))
                    wake = times[i];
        }
        fds[n++] = (struct pollfd){ConnectionNumber(d), POLLIN, 0};
        fds[n++] = (struct pollfd){finished[0], POLLIN, 0};
        if (commands >= 0)
            fds[n++] = (struct pollfd){commands, POLLIN, 0};
        timeout = wake ? (int)MAX(0, (wake - g_get_monotonic_time() + 999) / 1000) : -1;
        if (poll(fds, n, timeout) < 0)
            continue;
        if (fds[1].revents & POLLIN)
            checked();
        if (commands >= 0 && fds[2].revents & (POLLIN | POLLHUP)) {
            char chunk[256], *end;
            ssize_t got = read(commands, chunk, sizeof chunk);
            if (got == 0 || (got < 0 && errno != EAGAIN)) {
                /* The supervisor is gone: stay locked, in front. */
                commands = -1;
                if (state != FRONT) {
                    grace = 0;
                    front();
                }
            } else if (got > 0) {
                g_string_append_len(buffer, chunk, got);
                while ((end = memchr(buffer->str, '\n', buffer->len))) {
                    char *word = g_strstrip(g_strndup(buffer->str, end - buffer->str));
                    g_string_erase(buffer, 0, end - buffer->str + 1);
                    command(word);
                    g_free(word);
                }
            }
        }
    }
}

/* The options of the "start" line on stdin, or NULL when stdin ends. Read a
 * byte at a time: what follows it is for run(). */
static char **wait_for_start(void)
{
    GString *line = g_string_new(NULL);

    for (;;) {
        char byte;
        ssize_t got = read(STDIN_FILENO, &byte, 1);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0) {
            g_string_free(line, TRUE);
            return NULL;
        }
        if (byte != '\n') {
            g_string_append_c(line, byte);
            continue;
        }
        {
            char **words = g_strsplit_set(g_strstrip(line->str), " \t", -1);
            if (words[0] && !strcmp(words[0], "start")) {
                g_string_free(line, TRUE);
                return words;
            }
            g_strfreev(words);
        }
        g_string_truncate(line, 0);
    }
}

static gboolean open_display(void)
{
    XSetWindowAttributes attributes;
    long one = 1;
    XClassHint hint = {"xp-lock", "Win4wineLock"};
    int major = XkbMajorVersion, minor = XkbMinorVersion;
    void *xkb = dlopen("libxkbcommon.so.0", RTLD_NOW);

    if (xkb)
        keysym_to_utf32 = (guint32(*)(guint32))dlsym(xkb, "xkb_keysym_to_utf32");
    if (!XkbLibraryVersion(&major, &minor) || !(d = XkbOpenDisplay(NULL, NULL, NULL, &major, &minor, NULL)))
        return FALSE;
    XSetErrorHandler(ignore_errors);
    root = DefaultRootWindow(d);
    width = DisplayWidth(d, DefaultScreen(d));
    height = DisplayHeight(d, DefaultScreen(d));
    depth = DefaultDepth(d, DefaultScreen(d));
    cursor_default = XcursorLibraryLoadCursor(d, "default");
    if (!cursor_default)
        cursor_default = XcursorLibraryLoadCursor(d, "left_ptr");
    cursor_pointer = XcursorLibraryLoadCursor(d, "pointer");
    if (!cursor_pointer)
        cursor_pointer = XcursorLibraryLoadCursor(d, "hand2");
    {
        static const char nothing[1];
        XColor color = {0};
        Pixmap empty = XCreateBitmapFromData(d, root, nothing, 1, 1);
        cursor_none = XCreatePixmapCursor(d, empty, empty, &color, &color, 0, 0);
        XFreePixmap(d, empty);
    }
    attributes.override_redirect = True;
    attributes.event_mask =
        KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | VisibilityChangeMask;
    attributes.cursor = cursor_default;
    window = XCreateWindow(d, root, 0, 0, width, height, 0, depth, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWEventMask | CWCursor, &attributes);
    XStoreName(d, window, "win4wine-lock");
    XSetClassHint(d, window, &hint);
    atom_lock = XInternAtom(d, "_WIN4WINE_LOCK", False);
    XChangeProperty(d, window, atom_lock, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&one, 1);
    atom_client_list = XInternAtom(d, "_NET_CLIENT_LIST", False);
    atom_class = XInternAtom(d, "_WIN4WINE_CLASS", False);
    atom_state = XInternAtom(d, "_NET_WM_STATE", False);
    atom_skip = XInternAtom(d, "_NET_WM_STATE_SKIP_TASKBAR", False);
    atom_type = XInternAtom(d, "_NET_WM_WINDOW_TYPE", False);
    atom_dock = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DOCK", False);
    atom_desktop = XInternAtom(d, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    XSelectInput(d, root, SubstructureNotifyMask | StructureNotifyMask);
    gc = XCreateGC(d, window, 0, NULL);
    return TRUE;
}

static int render_test(const char *file, const char *size, const char *test_state)
{
    int w, h;
    cairo_surface_t *surface;

    if (!size || sscanf(size, "%dx%d", &w, &h) != 2)
        return 2;
    if (!strcmp(test_state, "note")) {
        set_note(2);
    } else if (!strcmp(test_state, "one")) {
        set_note(1);
    } else if (!strcmp(test_state, "hover")) {
        set_note(3);
        screen.hover = TRUE;
    } else if (!strcmp(test_state, "password") || !strcmp(test_state, "caret")) {
        screen.selected = screen.prompt = TRUE;
        g_string_assign(screen.password, "paß wörd");
        screen.caret = !strcmp(test_state, "caret");
    } else if (!strcmp(test_state, "empty")) {
        screen.selected = screen.prompt = TRUE;
    } else if (!strcmp(test_state, "error")) {
        screen.selected = screen.prompt = screen.error = TRUE;
    }
    surface = render(w, h);
    cairo_surface_write_to_png(surface, file);
    cairo_surface_destroy(surface);
    return 0;
}

int main(int argc, char **argv)
{
    int dpi = 96;
    char *assets_option = NULL, *render_file = NULL, *render_size = NULL, *render_state = NULL, *picture_option = NULL;
    gboolean standby = FALSE, start_behind = FALSE, waited = FALSE;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the XP shell's LogPixels", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets_option,
         "w4w extract's output, without the greeter's configuration", "DIR"},
        {"behind", 0, 0, G_OPTION_ARG_NONE, &start_behind, "below the screen saver that is starting", NULL},
        {"grace", 0, 0, G_OPTION_ARG_DOUBLE, &grace, "seconds in which no password is asked for", "SECONDS"},
        {"switch", 0, 0, G_OPTION_ARG_NONE, &switching, "black: the logon screen is about to take over", NULL},
        {"standby", 0, 0, G_OPTION_ARG_NONE, &standby, "get ready, then wait on stdin for \"start [OPTIONS]\"", NULL},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"state", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_state, NULL, NULL},
        {"picture", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &picture_option, NULL, NULL},
        {NULL}};
    GOptionContext *options = g_option_context_new(NULL);
    GError *error = NULL;
    char *service;

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    g_option_context_add_main_entries(options, entries, NULL);
    if (!g_option_context_parse(options, &argc, &argv, &error)) {
        log_line("%s", error->message);
        return 2;
    }
    if (render_file) {
        if (!setup(assets_option, dpi))
            return 2;
        if (picture_option) {
            g_free(screen.picture_path);
            screen.picture_path = g_strdup(picture_option);
        }
        return render_test(render_file, render_size, render_state ? render_state : "list");
    }
    service = g_build_filename("/etc/pam.d", LOCK_SERVICE, NULL);
    if (!g_file_test(service, G_FILE_TEST_IS_REGULAR)) {
        log_line("cannot lock the screen: %s is missing (greeter/install.sh)", service);
        return 2;
    }
    g_free(service);
    if (!setup(assets_option, dpi))
        return 2;
    started = g_get_monotonic_time();
    if (standby) {
        char **words;
        warm();
        words = wait_for_start();
        if (!words)
            return 0; /* never asked to lock */
        for (char **w = words + 1; *w; w++) {
            if (!strcmp(*w, "--behind"))
                start_behind = TRUE;
            else if (!strcmp(*w, "--switch"))
                switching = TRUE;
            else if (!strcmp(*w, "--grace") && w[1])
                grace = g_ascii_strtod(*++w, NULL);
        }
        g_strfreev(words);
        waited = TRUE;
        started = g_get_monotonic_time(); /* the grace period begins now */
    }
    if (pipe(finished) < 0 || !open_display()) {
        log_line("cannot lock the screen: cannot open the display");
        return waited ? 1 : 2;
    }
    fcntl(finished[0], F_SETFD, FD_CLOEXEC);
    fcntl(finished[1], F_SETFD, FD_CLOEXEC);
    run(start_behind);
    return 0;
}
