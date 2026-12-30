/* Small single-screen X11 WM and file IPC endpoint for the Win32 shell bridge.
 *
 * Written with libxcb in place of an earlier Python WM (python-xlib), whose
 * every step of a window drag took about 5 ms of an Atom N550's CPU (38% of
 * a core at 60 Hz). tests/wm_steps.py checks its state step by step against
 * the record of the two; tests/wm_integration.py runs it with the proxy.
 *
 *   wm --ipc DIR [--no-composite]
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>
#include <xcb/randr.h>
#ifdef HAVE_XRES
#include <xcb/res.h>
#endif
#ifdef HAVE_XINPUT
#include <xcb/xinput.h>
#endif

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* Keysyms (X11/keysymdef.h) */
#define XK_Tab 0xff09
#define XK_Pause 0xff13
#define XK_Print 0xff61
#define XK_Sys_Req 0xff15
#define XK_Break 0xff6b
#define XK_space 0x20
#define XK_Escape 0xff1b
#define XK_Delete 0xffff
#define XK_Return 0xff0d
#define XK_Left 0xff51
#define XK_Up 0xff52
#define XK_Right 0xff53
#define XK_Down 0xff54
#define XK_F1 0xffbe
#define XK_F4 0xffc1
#define XK_Print 0xff61
#define XK_F24 0xffd5
#define XK_Super_L 0xffeb
#define XK_Super_R 0xffec
#define XK_a 0x61
#define XK_l 0x6c
#define XK_z 0x7a
#define XK_0 0x30
#define XK_9 0x39

/* ICCCM size and WM hints flags */
#define US_POSITION 1
#define P_POSITION 4
#define P_MIN_SIZE 16
#define P_MAX_SIZE 32
#define ICON_PIXMAP_HINT 4
#define ICON_MASK_HINT 32

/* _MOTIF_WM_HINTS: flags and the decorations it can ask for */
#define MWM_HINTS_FUNCTIONS (1L << 0)
#define MWM_HINTS_DECORATIONS (1L << 1)
#define MWM_FUNC_ALL (1L << 0)
#define MWM_FUNC_CLOSE (1L << 5)
#define MWM_DECOR_ALL (1L << 0)
#define MWM_DECOR_BORDER (1L << 1)
#define MWM_DECOR_TITLE (1L << 3)

#define REVERT_TO_POINTER_ROOT 1
#define NOTIFY_NORMAL 0
#define NOTIFY_POINTER 5
#define NOTIFY_POINTER_ROOT 6
#define NOTIFY_DETAIL_NONE 7

/* Keys besides letters, digits and F1-F24 that XP's hotkeys use with the Windows key. */
static const struct { uint32_t keysym; int vk; } virtual_keys[] = {
    {XK_Tab, 0x09}, {XK_Pause, 0x13}, {XK_Break, 0x13}, {XK_space, 0x20}, {XK_Escape, 0x1b}, {XK_Return, 0x0d},
    {XK_Left, 0x25}, {XK_Up, 0x26}, {XK_Right, 0x27}, {XK_Down, 0x28},
};

/* The keyboard's volume keys (XF86AudioRaiseVolume, XF86AudioLowerVolume,
 * XF86AudioMute) change the default sink, as XP's set its master volume,
 * through PipeWire (wpctl) or PulseAudio (pactl) like xptray's volume flyout. */
#define VOLUME_STEP "3"
#define VOLUME_TOP "97" /* 100 - VOLUME_STEP */
static const struct { uint32_t keysym; const char *script; } volume_keys[] = {
    {0x1008ff13, "if command -v wpctl >/dev/null; then wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ " VOLUME_STEP "%+; "
                 "else v=$(pactl get-sink-volume @DEFAULT_SINK@ | awk '/Volume/{gsub(\"%\",\"\",$5); print $5; exit}'); "
                 "if [ \"${v:-0}\" -ge " VOLUME_TOP " ]; then pactl set-sink-volume @DEFAULT_SINK@ 100%; "
                 "else pactl set-sink-volume @DEFAULT_SINK@ +" VOLUME_STEP "%; fi; fi"},
    {0x1008ff11, "if command -v wpctl >/dev/null; then wpctl set-volume @DEFAULT_AUDIO_SINK@ " VOLUME_STEP "%-; "
                 "else pactl set-sink-volume @DEFAULT_SINK@ -" VOLUME_STEP "%; fi"},
    {0x1008ff12, "if command -v wpctl >/dev/null; then wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle; "
                 "else pactl set-sink-mute @DEFAULT_SINK@ toggle; fi"},
};
/* The brightness keys (XF86MonBrightnessUp, XF86MonBrightnessDown,
 * XF86MonBrightnessCycle), which most laptops leave to the system: the program
 * "brightness" beside this one (session/brightness.c). */
static const struct { uint32_t keysym; const char *argument; } brightness_keys[] = {
    {0x1008ff02, "up"}, {0x1008ff03, "down"}, {0x1008ff07, "cycle"},
};

enum kind { KIND_NORMAL, KIND_POPUP, KIND_PROXY, KIND_DESKTOP, KIND_DOCK };

#define FOLLOWED 32

struct icon_data
{
    uint8_t *data;
    size_t size;
};

struct client
{
    xcb_window_t id;
    enum kind kind;
    int hidden, framed, icon_dirty, placed, moving, redirected;
    int activated;    /* it has been the active window since it was last shown */
    int frame_state; /* a proxy frame's WM_STATE as the WM shows it (frame_state()) */
    int frame_withdrawn; /* Wine withdrew the frame; its map request is awaited */
    /* A frame whose client the WM hid or showed: until when (ms) Wine may still
     * report that the proxy did the same to the frame (expect_echo()) */
    int64_t minimize_echo, restore_echo;
    unsigned int map_sequence; /* the request that last showed a client */
    int show_desktop; /* XP's WorkerW holding the desktop's icons */
    int band; /* the rank of Windows 8's window band, 0: the desktop's */
    int behind; /* Windows 7's WorkerW with a new wallpaper (2) or the icons over it (1) */
    int topmost, state_fullscreen; /* _NET_WM_STATE_ABOVE and _FULLSCREEN, as restack last read them */
    int has_restore, restore[4];
    /* A native client in EWMH full screen, and its rectangle without it */
    int fullscreen, fullscreen_restore[4];
    int has_size, size[2];
    int geometry[5]; /* x, y, width, height, border width */
    int has_extents, extents[4]; /* left, right, top, bottom */
    uint32_t hwnd;
    int pid; /* a native client's process, 0 without one here; -1: not asked for yet */
    char *title, *wm_class;
    xcb_window_t owner;
    /* Rectangles follow_frame and follow_native applied */
    int followed_set, followed_count, followed[FOLLOWED][4];
    /* The icons last written for it (previous_icons) */
    int has_icons;
    struct icon_data icons[2];
    /* When it was pinged (ms, 0: it answered), whether that is in hung.tsv,
     * how often it was asked to close since, and the proxy's window that
     * stands for it while it hangs ("Programs that do not answer") */
    int64_t pinged;
    int unanswered;
    unsigned closes;
    xcb_window_t ghost;
    int ghost_active; /* the ghost took the place of the active window */
    uint64_t focus_order; /* when it last became the active task (focus_visible) */
    int decorated; /* the application wants a title bar and border (_MOTIF_WM_HINTS) */
};

/* Atoms the WM uses, interned at once at startup. */
#define ATOMS(X_) \
    X_(_NET_SUPPORTING_WM_CHECK) X_(_NET_WM_NAME) X_(UTF8_STRING) X_(_NET_SUPPORTED) X_(_NET_CLIENT_LIST) \
    X_(_NET_CLIENT_LIST_STACKING) X_(_NET_ACTIVE_WINDOW) X_(_NET_WORKAREA) X_(_GTK_WORKAREAS_D0) X_(_NET_NUMBER_OF_DESKTOPS) \
    X_(_NET_CURRENT_DESKTOP) X_(_NET_WM_STATE) X_(_NET_WM_STATE_HIDDEN) X_(_NET_WM_STATE_MAXIMIZED_VERT) \
    X_(_NET_WM_STATE_MAXIMIZED_HORZ) X_(_NET_WM_STATE_ABOVE) X_(_NET_WM_STATE_FULLSCREEN) X_(_NET_WM_STATE_MODAL) X_(_NET_WM_STATE_SKIP_TASKBAR) X_(_NET_WM_WINDOW_TYPE) \
    X_(_NET_WM_WINDOW_TYPE_NORMAL) X_(_NET_WM_WINDOW_TYPE_DESKTOP) X_(_NET_WM_WINDOW_TYPE_DOCK) X_(_NET_WM_ICON) X_(_NET_FRAME_EXTENTS) \
    X_(_NET_CLOSE_WINDOW) X_(_NET_WM_STRUT) X_(_NET_WM_STRUT_PARTIAL) X_(_WIN4WINE_CLASS) X_(_WIN4WINE_HWND) \
    X_(_WIN4WINE_BEHIND) X_(_WIN4WINE_UNDER) X_(_WIN4WINE_BAND) X_(_WIN4WINE_CLOAKED) X_(_WIN4WINE_NATIVE) \
    X_(WM_STATE) X_(WM_PROTOCOLS) X_(WM_TAKE_FOCUS) X_(WM_DELETE_WINDOW) X_(WM_CHANGE_STATE) \
    X_(_MOTIF_WM_HINTS) X_(_NET_WM_PING) X_(_WIN4WINE_LOCK) \
    X_(_NET_WM_USER_TIME) X_(_WIN4WINE_WAKE) X_(_NET_WM_PID) X_(_NET_WM_MOVERESIZE) X_(_GTK_SHOW_WINDOW_MENU)

static struct
{
#define FIELD(name) xcb_atom_t name;
    ATOMS(FIELD)
#undef FIELD
} A;

static xcb_connection_t *conn;
static const xcb_setup_t *setup;
static xcb_screen_t *screen;
static int screen_number;
static xcb_window_t root, support;
/* Room for the file names after it in a PATH_MAX path */
static char ipc[PATH_MAX - 256];
static int redirect;

static struct client **clients;
static int client_count, client_capacity;
static xcb_window_t active;
static uint64_t focus_serial; /* the last value given to a client's focus_order */
static int area[4];
/* With more than one monitor: their rectangles and work areas, and the primary one's index */
#define MONITORS 16
static int area_monitors[MONITORS][4], area_of[MONITORS][4], area_count, area_primary;
static int area_known;
static char *previous_snapshot, *previous_geometry, *previous_classes, *previous_owners, *previous_hung, *previous_pids;

/* self.frames: frame (proxy) window -> native client, in insertion order */
static struct { xcb_window_t frame, native; } *frames;
static int frame_count, frame_capacity;

static xcb_window_t *unmanaged;
static int unmanaged_count, unmanaged_capacity;
static xcb_window_t *overlays; /* override-redirect Windows 7 shell windows kept above the taskbar and Start menu */
static int overlay_count, overlay_capacity;
/* Windows hidden while the ghost of HUNG, one of them, stands for them */
static struct covered { xcb_window_t window, hung; } *covered;
static int covered_count, covered_capacity;
/* The lock screen's override-redirect window (greeter/xp-lock.c), 0 without one */
static xcb_window_t lock_window;
static xcb_window_t lock_top; /* the window keep_lock put on top: it, or a screen saver */

static int cascade_slot;
/* Keyboard */
static xcb_keycode_t min_keycode, max_keycode;
static int keysyms_per_keycode;
static xcb_keysym_t *keymap;
static xcb_keycode_t tab_code, escape_code, f4_code, l_code, delete_code, print_code;

/* Alt with one of these acts on the active window: its system menu, and Windows
 * 2.11's Restore, Move, Size, Minimize and Maximize (the SC_ values). Wine does
 * it for its own windows; for a Linux one the proxy does it with the frame. */
static struct
{
    xcb_keysym_t keysym;
    int command, windows2, keyboard; /* KEYBOARD: arrow keys and so on follow */
    xcb_keycode_t code;
} window_keys[] = {
    {XK_space, 0xf100, 0, 1, 0}, {XK_F1 + 4, 0xf120, 1, 0, 0}, {XK_F1 + 6, 0xf010, 1, 1, 0},
    {XK_F1 + 7, 0xf000, 1, 1, 0}, {XK_F1 + 8, 0xf020, 1, 0, 0}, {XK_F1 + 9, 0xf030, 1, 0, 0},
};
static xcb_keycode_t alt_codes[32], super_codes[2];
static int alt_count, super_count;
static struct { xcb_keycode_t code; const char *script; } volume_codes[ARRAY_SIZE(volume_keys)];
static int volume_count;
static struct { xcb_keycode_t code; const char *argument; } brightness_codes[ARRAY_SIZE(brightness_keys)];
static int brightness_count;

static int shell_keys;
static int shell_combo_active, shell_combo[64], shell_combo_count, shell_combo_locks;
static int switching, switch_value, switch_session;

static int xerror; /* a request with a reply failed */
static volatile sig_atomic_t running = 1;
static int wake_write = -1;

/* ---- Small helpers ------------------------------------------------------ */

static void *xmalloc(size_t size)
{
    void *p = malloc(size ? size : 1);
    if (!p)
    {
        perror("wm");
        exit(1);
    }
    return p;
}

static void *xrealloc(void *p, size_t size)
{
    p = realloc(p, size ? size : 1);
    if (!p)
    {
        perror("wm");
        exit(1);
    }
    return p;
}

#define GROW(array, count, capacity) \
    do { \
        if ((count) >= (capacity)) \
        { \
            (capacity) = (capacity) ? (capacity) * 2 : 16; \
            (array) = xrealloc((array), sizeof(*(array)) * (capacity)); \
        } \
    } while (0)

/* A growing text buffer */
struct text
{
    char *data;
    size_t length, capacity;
};

static void text_add(struct text *t, const char *data, size_t length)
{
    if (t->length + length + 1 > t->capacity)
    {
        t->capacity = (t->length + length + 1) * 2;
        t->data = xrealloc(t->data, t->capacity);
    }
    memcpy(t->data + t->length, data, length);
    t->length += length;
    t->data[t->length] = 0;
}

static void text_printf(struct text *t, const char *format, ...)
{
    char buffer[1024];
    va_list args;
    int n;
    va_start(args, format);
    n = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (n < 0) return;
    if ((size_t)n < sizeof(buffer))
    {
        text_add(t, buffer, n);
        return;
    }
    char *large = xmalloc(n + 1);
    va_start(args, format);
    vsnprintf(large, n + 1, format, args);
    va_end(args);
    text_add(t, large, n);
    free(large);
}

static void ipc_path(char *out, size_t size, const char *name)
{
    snprintf(out, size, "%s/%s", ipc, name);
}

/* Writes DATA to TEMPORARY in the IPC directory and renames it to NAME. */
static void write_ipc(const char *temporary, const char *name, const void *data, size_t size)
{
    char from[PATH_MAX], to[PATH_MAX];
    const char *p = data;
    int fd;
    ipc_path(from, sizeof(from), temporary);
    ipc_path(to, sizeof(to), name);
    fd = open(from, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) return;
    while (size)
    {
        ssize_t n = write(fd, p, size);
        if (n < 0)
        {
            if (errno == EINTR) continue;
            break;
        }
        p += n;
        size -= n;
    }
    close(fd);
    rename(from, to);
}

static void unlink_ipc(const char *name)
{
    char path[PATH_MAX];
    ipc_path(path, sizeof(path), name);
    unlink(path);
}

static int same_text(const char *a, const char *b)
{
    return a && b && !strcmp(a, b);
}

static void replace_text(char **previous, const char *text)
{
    free(*previous);
    *previous = strdup(text);
}

/* Appends code point CP to OUT as UTF-8. */
static void put_utf8(struct text *out, uint32_t cp)
{
    char b[4];
    if (cp < 0x80) b[0] = cp, text_add(out, b, 1);
    else if (cp < 0x800) b[0] = 0xc0 | cp >> 6, b[1] = 0x80 | (cp & 0x3f), text_add(out, b, 2);
    else if (cp < 0x10000)
        b[0] = 0xe0 | cp >> 12, b[1] = 0x80 | (cp >> 6 & 0x3f), b[2] = 0x80 | (cp & 0x3f), text_add(out, b, 3);
    else
        b[0] = 0xf0 | cp >> 18, b[1] = 0x80 | (cp >> 12 & 0x3f), b[2] = 0x80 | (cp >> 6 & 0x3f),
        b[3] = 0x80 | (cp & 0x3f), text_add(out, b, 4);
}

/* The next code point of UTF-8 DATA (Python's decode with errors="replace":
 * an invalid sequence, up to where it stops being valid, gives U+FFFD). */
static uint32_t next_utf8(const uint8_t *data, size_t length, size_t *i)
{
    uint8_t lead = data[*i];
    int need;
    uint32_t cp;
    uint8_t low = 0x80, high = 0xbf;
    (*i)++;
    if (lead < 0x80) return lead;
    if (lead >= 0xc2 && lead <= 0xdf) need = 1, cp = lead & 0x1f;
    else if (lead >= 0xe0 && lead <= 0xef)
    {
        need = 2, cp = lead & 0x0f;
        if (lead == 0xe0) low = 0xa0;
        if (lead == 0xed) high = 0x9f;
    }
    else if (lead >= 0xf0 && lead <= 0xf4)
    {
        need = 3, cp = lead & 0x07;
        if (lead == 0xf0) low = 0x90;
        if (lead == 0xf4) high = 0x8f;
    }
    else return 0xfffd;
    for (int k = 0; k < need; k++)
    {
        if (*i >= length || data[*i] < low || data[*i] > high) return 0xfffd;
        cp = cp << 6 | (data[*i] & 0x3f);
        (*i)++;
        low = 0x80, high = 0xbf;
    }
    return cp;
}

/* Text for a .tsv field: DATA decoded (UTF-8 with replacement, or Latin-1),
 * the characters in REPLACE turned into spaces, at most LIMIT characters. */
static char *field_text(const uint8_t *data, size_t length, int utf8, const char *replace, int limit)
{
    struct text out = {0};
    size_t i = 0;
    int count = 0;
    text_add(&out, "", 0);
    while (i < length && count < limit)
    {
        uint32_t cp = utf8 ? next_utf8(data, length, &i) : data[i++];
        if (!cp) continue;
        if (cp < 0x80 && strchr(replace, (int)cp)) cp = ' ';
        put_utf8(&out, cp);
        count++;
    }
    return out.data;
}

/* ---- X helpers ---------------------------------------------------------- */

/* A reply, or NULL after an error (noted in xerror). */
#define REPLY(name, cookie) ({ \
        xcb_generic_error_t *error_ = NULL; \
        xcb_##name##_reply_t *reply_ = xcb_##name##_reply(conn, cookie, &error_); \
        if (error_) { xerror = 1; free(error_); } \
        reply_; })

static void intern_atoms(void)
{
    static const char *names[] = {
#define NAME(name) #name,
        ATOMS(NAME)
#undef NAME
    };
    xcb_intern_atom_cookie_t cookies[ARRAY_SIZE(names)];
    xcb_atom_t *out = (xcb_atom_t *)&A;
    for (size_t i = 0; i < ARRAY_SIZE(names); i++)
        cookies[i] = xcb_intern_atom(conn, 0, strlen(names[i]), names[i]);
    for (size_t i = 0; i < ARRAY_SIZE(names); i++)
    {
        xcb_intern_atom_reply_t *r = REPLY(intern_atom, cookies[i]);
        out[i] = r ? r->atom : XCB_ATOM_NONE;
        free(r);
    }
}

/* Properties asked for ahead of get_property, which then takes the answer.
 *
 * Each request that waits for its own answer costs a round trip to the X
 * server; asked together, any number of them costs one. */
static struct asked
{
    xcb_window_t window;
    xcb_atom_t atom, type;
    uint32_t length;
    xcb_get_property_cookie_t cookie;
} *asked;
static int asked_count, asked_capacity;

static void ask_property(xcb_window_t w, xcb_atom_t atom, xcb_atom_t type, uint32_t length)
{
    for (int i = 0; i < asked_count; i++)
        if (asked[i].window == w && asked[i].atom == atom && asked[i].type == type && asked[i].length == length) return;
    GROW(asked, asked_count, asked_capacity);
    asked[asked_count++] = (struct asked){w, atom, type, length, xcb_get_property(conn, 0, w, atom, type, 0, length)};
}

/* Drop the answers not taken: those for ATOM of W, which is about to change, or all (W 0). */
static void forget_asked(xcb_window_t w, xcb_atom_t atom)
{
    int kept = 0;
    for (int i = 0; i < asked_count; i++)
        if (!w || (asked[i].window == w && asked[i].atom == atom)) xcb_discard_reply(conn, asked[i].cookie.sequence);
        else asked[kept++] = asked[i];
    asked_count = kept;
}

static xcb_get_property_reply_t *get_property(xcb_window_t w, xcb_atom_t atom, xcb_atom_t type, uint32_t length)
{
    for (int i = 0; i < asked_count; i++)
        if (asked[i].window == w && asked[i].atom == atom && asked[i].type == type && asked[i].length == length)
        {
            xcb_get_property_cookie_t cookie = asked[i].cookie;
            asked[i] = asked[--asked_count];
            return REPLY(get_property, cookie);
        }
    return REPLY(get_property, xcb_get_property(conn, 0, w, atom, type, 0, length));
}

/* Ask ahead for what prop32 and has_atom read. */
static void ask32(xcb_window_t w, xcb_atom_t atom)
{
    ask_property(w, atom, XCB_GET_PROPERTY_TYPE_ANY, 1 << 20);
}

/* A property's 32-bit values (self.prop for format 32); *COUNT is 0 for
 * none or for another format. Free the returned reply. */
static xcb_get_property_reply_t *prop32(xcb_window_t w, xcb_atom_t atom, uint32_t **values, int *count)
{
    xcb_get_property_reply_t *r = get_property(w, atom, XCB_GET_PROPERTY_TYPE_ANY, 1 << 20);
    *values = NULL;
    *count = 0;
    if (r && r->format == 32 && r->type != XCB_ATOM_NONE)
    {
        *values = xcb_get_property_value(r);
        *count = xcb_get_property_value_length(r) / 4;
    }
    return r;
}

/* A Wine window mapped with _NET_WM_USER_TIME 0 is not to be focused
 * (EWMH): Wine sets it when the window does not have the foreground, and
 * asks for the focus (_NET_ACTIVE_WINDOW) once it gets it. A program's
 * first window, shown after the user clicked elsewhere (the Start button)
 * since the program started, does not get the foreground, as on Windows;
 * the focus closed the Start menu. Nor does a window that Show Desktop
 * restores (SW_SHOWNOACTIVATE; Wine withdraws a minimized window that it
 * restores and maps it again): focused, each was raised and activated in
 * the order of the restores, which mixed the windows' order; Wine asks for
 * the focus of the one that was active. */
static int shown_without_focus(const struct client *c)
{
    uint32_t *values;
    int count, zero;
    xcb_get_property_reply_t *r;
    if (!c->hwnd) return 0;
    r = prop32(c->id, A._NET_WM_USER_TIME, &values, &count);
    zero = count == 1 && !values[0];
    free(r);
    return zero;
}

static int has_atom(xcb_window_t w, xcb_atom_t property, xcb_atom_t wanted)
{
    uint32_t *values;
    int count, found = 0;
    xcb_get_property_reply_t *r = prop32(w, property, &values, &count);
    for (int i = 0; i < count; i++) found |= values[i] == wanted;
    free(r);
    return found;
}

static void set_property(xcb_window_t w, xcb_atom_t property, xcb_atom_t type, const uint32_t *data, int count)
{
    forget_asked(w, property);
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, w, property, type, 32, count, data);
}

static void set_one(xcb_window_t w, xcb_atom_t property, xcb_atom_t type, uint32_t value)
{
    set_property(w, property, type, &value, 1);
}

static void configure_stack(xcb_window_t w, uint32_t mode)
{
    xcb_configure_window(conn, w, XCB_CONFIG_WINDOW_STACK_MODE, &mode);
}

/* Sends event E (its own type, maybe shorter than X's 32 bytes) padded to 32 bytes. */
static void send_event(xcb_window_t destination, uint32_t mask, const void *e, size_t size)
{
    char buffer[32] = {0};
    memcpy(buffer, e, size < sizeof(buffer) ? size : sizeof(buffer));
    xcb_send_event(conn, 0, destination, mask, buffer);
}

static void send_client_message(xcb_window_t w, xcb_atom_t type, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3,
                                uint32_t d4)
{
    xcb_client_message_event_t e = {0};
    e.response_type = XCB_CLIENT_MESSAGE;
    e.format = 32;
    e.window = w;
    e.type = type;
    e.data.data32[0] = d0;
    e.data.data32[1] = d1;
    e.data.data32[2] = d2;
    e.data.data32[3] = d3;
    e.data.data32[4] = d4;
    send_event(w, 0, &e, sizeof(e));
}

static void take_focus_message(xcb_window_t w, xcb_timestamp_t time)
{
    send_client_message(w, A.WM_PROTOCOLS, A.WM_TAKE_FOCUS, time, 0, 0, 0);
}

/* Composite's RedirectWindow (1) and UnredirectWindow (3), RedirectAutomatic */
static void composite_request(uint8_t minor, xcb_window_t w)
{
    static xcb_extension_t composite = {"Composite", 0};
    struct
    {
        uint8_t major, minor;
        uint16_t length;
        uint32_t window;
        uint8_t update, pad[3];
    } request = {0, 0, 0, w, 0, {0}};
    xcb_protocol_request_t protocol = {.count = 2, .ext = &composite, .opcode = minor, .isvoid = 1};
    struct iovec parts[4];
    parts[2].iov_base = &request;
    parts[2].iov_len = sizeof(request);
    parts[3].iov_base = NULL;
    parts[3].iov_len = 0;
    xcb_send_request(conn, 0, parts + 2, &protocol);
}

static xcb_get_geometry_reply_t *get_geometry(xcb_window_t w)
{
    return REPLY(get_geometry, xcb_get_geometry(conn, w));
}

/* Children of W, bottom to top; free *CHILDREN_REPLY. */
static int query_tree(xcb_window_t w, xcb_query_tree_reply_t **tree, xcb_window_t **children, xcb_window_t *parent)
{
    *tree = REPLY(query_tree, xcb_query_tree(conn, w));
    if (!*tree) return -1;
    *children = xcb_query_tree_children(*tree);
    if (parent) *parent = (*tree)->parent;
    return xcb_query_tree_children_length(*tree);
}

static xcb_window_t input_focus(void)
{
    xcb_get_input_focus_reply_t *r = REPLY(get_input_focus, xcb_get_input_focus(conn));
    xcb_window_t focus = r ? r->focus : XCB_NONE;
    free(r);
    return focus;
}

static xcb_window_t parent_of(xcb_window_t w)
{
    xcb_query_tree_reply_t *tree;
    xcb_window_t *children, parent = XCB_NONE;
    if (query_tree(w, &tree, &children, &parent) < 0) return XCB_NONE;
    free(tree);
    return parent;
}

/* ---- Keyboard ----------------------------------------------------------- */

static void load_keymap(void)
{
    xcb_get_keyboard_mapping_reply_t *r;
    min_keycode = setup->min_keycode;
    max_keycode = setup->max_keycode;
    r = REPLY(get_keyboard_mapping, xcb_get_keyboard_mapping(conn, min_keycode, max_keycode - min_keycode + 1));
    if (!r) return;
    keysyms_per_keycode = r->keysyms_per_keycode;
    int count = xcb_get_keyboard_mapping_keysyms_length(r);
    keymap = xmalloc(sizeof(*keymap) * count);
    memcpy(keymap, xcb_get_keyboard_mapping_keysyms(r), sizeof(*keymap) * count);
    free(r);
}

static xcb_keysym_t keycode_to_keysym(xcb_keycode_t code, int index)
{
    if (!keymap || code < min_keycode || code > max_keycode || index >= keysyms_per_keycode) return 0;
    return keymap[(code - min_keycode) * keysyms_per_keycode + index];
}

/* python-xlib's keysym_to_keycode: the lowest keycode in the first column that has it. */
static xcb_keycode_t keysym_to_keycode(xcb_keysym_t keysym)
{
    for (int index = 0; index < keysyms_per_keycode; index++)
        for (int code = min_keycode; code <= max_keycode; code++)
            if (keycode_to_keysym(code, index) == keysym) return code;
    return 0;
}

static int is_super(xcb_keycode_t code)
{
    for (int i = 0; i < super_count; i++)
        if (super_codes[i] == code) return 1;
    return 0;
}

static int is_alt(xcb_keycode_t code)
{
    for (int i = 0; i < alt_count; i++)
        if (alt_codes[i] == code) return 1;
    return 0;
}

static const char *volume_script(xcb_keycode_t code)
{
    for (int i = 0; i < volume_count; i++)
        if (volume_codes[i].code == code) return volume_codes[i].script;
    return NULL;
}

static const char *brightness_argument(xcb_keycode_t code)
{
    for (int i = 0; i < brightness_count; i++)
        if (brightness_codes[i].code == code) return brightness_codes[i].argument;
    return NULL;
}

static void grab_key(xcb_keycode_t key, uint16_t modifiers, uint8_t keyboard_mode)
{
    xcb_grab_key(conn, 1, root, modifiers, key, XCB_GRAB_MODE_ASYNC, keyboard_mode);
}

/* ---- Clients ------------------------------------------------------------ */

static struct client *find_client(xcb_window_t id)
{
    for (int i = 0; i < client_count; i++)
        if (clients[i]->id == id) return clients[i];
    return NULL;
}

static int frame_index(xcb_window_t frame)
{
    for (int i = 0; i < frame_count; i++)
        if (frames[i].frame == frame) return i;
    return -1;
}

static int is_frame(xcb_window_t frame)
{
    return frame_index(frame) >= 0;
}

/* frames.get(FRAME), or 0 */
static xcb_window_t frame_native(xcb_window_t frame)
{
    int i = frame_index(frame);
    return i >= 0 ? frames[i].native : XCB_NONE;
}

/* The first frame whose native client is NATIVE, or 0 */
static xcb_window_t native_frame(xcb_window_t native)
{
    for (int i = 0; i < frame_count; i++)
        if (frames[i].native == native) return frames[i].frame;
    return XCB_NONE;
}

static int in_list(const xcb_window_t *list, int count, xcb_window_t w)
{
    for (int i = 0; i < count; i++)
        if (list[i] == w) return 1;
    return 0;
}

static void list_remove(xcb_window_t *list, int *count, xcb_window_t w)
{
    for (int i = 0; i < *count; i++)
        if (list[i] == w)
        {
            memmove(list + i, list + i + 1, sizeof(*list) * (*count - i - 1));
            (*count)--;
            return;
        }
}

static void unmanaged_add(xcb_window_t w)
{
    if (in_list(unmanaged, unmanaged_count, w)) return;
    GROW(unmanaged, unmanaged_count, unmanaged_capacity);
    unmanaged[unmanaged_count++] = w;
}

static void free_icons(struct client *c)
{
    for (int i = 0; i < 2; i++)
    {
        free(c->icons[i].data);
        c->icons[i].data = NULL;
        c->icons[i].size = 0;
    }
    c->has_icons = 0;
}

static void free_client(struct client *c)
{
    free(c->title);
    free(c->wm_class);
    free_icons(c);
    free(c);
}

/* The Windows NT 3.51 and Windows for Workgroups 3.11 sessions, whose shell is Program Manager */
static int program_manager_shell(void)
{
    static int shell = -1;
    if (shell < 0)
    {
        const char *version = getenv("WIN4WINE_SHELL_VERSION");
        shell = version && (!strcmp(version, "nt351") || !strcmp(version, "wfw311") || !strcmp(version, "win211") || !strcmp(version, "win101"));
    }
    return shell;
}

/* *SHOW_DESKTOP: whether W is the window of XP's Show Desktop, an ordinary
 * window to stack, but the desktop to the user. */
static enum kind window_kind(xcb_window_t w, int *show_desktop)
{
    xcb_get_property_reply_t *r = get_property(w, A._WIN4WINE_CLASS, XCB_GET_PROPERTY_TYPE_ANY, 1 << 16);
    char cls[256] = "";
    uint32_t *types;
    int type_count, is_desktop = 0, is_dock = 0;
    if (r && r->type != XCB_ATOM_NONE && r->format == 8)
    {
        int length = xcb_get_property_value_length(r);
        const char *value = xcb_get_property_value(r);
        int start = 0, end = length;
        /* .strip('\0').lower() */
        while (start < end && !value[start]) start++;
        while (end > start && !value[end - 1]) end--;
        if (end - start >= (int)sizeof(cls)) end = start + sizeof(cls) - 1;
        for (int i = start; i < end; i++)
            cls[i - start] = value[i] >= 'A' && value[i] <= 'Z' ? value[i] + 32 : value[i];
        cls[end - start] = 0;
    }
    free(r);
    r = prop32(w, A._NET_WM_WINDOW_TYPE, &types, &type_count);
    for (int i = 0; i < type_count; i++)
    {
        is_desktop |= types[i] == A._NET_WM_WINDOW_TYPE_DESKTOP;
        is_dock |= types[i] == A._NET_WM_WINDOW_TYPE_DOCK;
    }
    free(r);
    if (!strcmp(cls, "dv2controlhost")) return KIND_POPUP;
    if (!strcmp(cls, "win4wineproxy")) return KIND_PROXY;
    /* A top-level WorkerW is not the desktop: XP's Show Desktop moves the
     * desktop's icons into one and raises it over the minimized windows,
     * just below the taskbar (measured on the reference XP machine). */
    *show_desktop = !strcmp(cls, "workerw");
    /* Windows NT 3.51's Program Manager, an ordinary window, has the class
     * of the later shells' desktop; that session's is nt351-shell.exe's. */
    if (!strcmp(cls, program_manager_shell() ? "win4winedesktop" : "progman") || is_desktop) return KIND_DESKTOP;
    /* (Windows 8 and later have a taskbar on the other monitors too) */
    if (!strcmp(cls, "shell_traywnd") || !strcmp(cls, "shell_secondarytraywnd") || is_dock) return KIND_DOCK;
    return KIND_NORMAL;
}

/* A taskbar that takes room of the screen: not the one of a monitor that
 * is gone, which Windows 8.1's Explorer leaves at a size of 1x1. */
static int takes_room(const struct client *c)
{
    return c->kind == KIND_DOCK && !c->hidden && (c->geometry[2] > 1 || c->geometry[3] > 1);
}

/* Windows 7's Explorer shows a new wallpaper in WorkerW windows behind all
 * others (Wine's winex11.drv says which): these are the desktop. */
static void update_kind(struct client *c)
{
    c->kind = window_kind(c->id, &c->show_desktop);
    c->behind = 0;
    if (c->show_desktop)
    {
        uint32_t *values;
        int count;
        xcb_get_property_reply_t *r = prop32(c->id, A._WIN4WINE_BEHIND, &values, &count);
        if (count) c->behind = values[0];
        free(r);
    }
    if (c->behind)
    {
        c->show_desktop = 0;
        c->kind = KIND_DESKTOP;
    }
}

static void update_redirect(struct client *c)
{
    /* Frames only while they move (frame_moves) */
    int wanted = redirect && ((c->kind == KIND_PROXY && c->moving) || (c->hwnd && c->kind != KIND_PROXY));
    if (wanted != c->redirected)
    {
        c->redirected = wanted;
        composite_request(wanted ? 1 : 3, c->id);
    }
}

static xcb_get_property_reply_t *normal_hints(xcb_window_t w, const uint32_t **hints);
static int monitor_of(const int r[4], int out[4]);

/* Whether window W gets a title bar and border. Applications ask for none
 * through _MOTIF_WM_HINTS: games, splash screens and popups, which are left
 * bare, but also those that draw a title bar of their own (Electron's, as Steam
 * and Claude). Such a window had no border to size it by and nothing of Windows
 * about it: an ordinary window that can be sized gets its frame all the same. */
static int wants_decorations(const struct client *c)
{
    const int *geometry = c->geometry;
    xcb_window_t w = c->id;
    int monitor[4];
    const uint32_t *hints;
    uint32_t *values;
    int count, decorated = 1;
    xcb_get_property_reply_t *r = prop32(w, A._MOTIF_WM_HINTS, &values, &count);
    if (r && count >= 3 && values[0] & MWM_HINTS_DECORATIONS)
        decorated = (values[2] & (MWM_DECOR_ALL | MWM_DECOR_BORDER | MWM_DECOR_TITLE)) != 0;
    free(r);
    if (decorated || c->hwnd) return decorated;
    monitor_of(geometry, monitor);
    r = prop32(w, A._NET_WM_WINDOW_TYPE, &values, &count);
    free(r);
    if ((count > 0 && !has_atom(w, A._NET_WM_WINDOW_TYPE, A._NET_WM_WINDOW_TYPE_NORMAL)) ||
        has_atom(w, A._NET_WM_STATE, A._NET_WM_STATE_SKIP_TASKBAR) ||
        has_atom(w, A._NET_WM_STATE, A._NET_WM_STATE_ABOVE)) return 0;
    r = get_property(w, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
    decorated = !r || xcb_get_property_value_length(r) < 4 || !*(uint32_t *)xcb_get_property_value(r);
    free(r);
    r = normal_hints(w, &hints);
    /* the same smallest and largest size: it cannot be sized */
    if (hints && (hints[0] & (P_MIN_SIZE | P_MAX_SIZE)) == (P_MIN_SIZE | P_MAX_SIZE) &&
        hints[5] >= hints[7] && hints[6] >= hints[8]) decorated = 0;
    free(r);
    /* a game that fills the monitor without asking for full screen */
    if (geometry[0] == monitor[0] && geometry[1] == monitor[1] &&
        geometry[2] >= monitor[2] && geometry[3] >= monitor[3]) decorated = 0;
    return decorated;
}

/* Cache the client properties that every bridge pass reads.
 *
 * Right after a native window moves, the X server is busy repainting
 * what it uncovered, and each round trip waits behind that work. The
 * caches follow PropertyNotify; geometry follows ConfigureNotify. ATOM 0
 * refreshes them all. */
static void refresh(struct client *c, xcb_atom_t atom)
{
    xcb_get_property_reply_t *r;
    if (!atom || atom == A._WIN4WINE_HWND)
    {
        r = get_property(c->id, A._WIN4WINE_HWND, XCB_GET_PROPERTY_TYPE_ANY, 1 << 16);
        c->hwnd = 0;
        if (r && r->type != XCB_ATOM_NONE && xcb_get_property_value_length(r) > 0)
        {
            const void *value = xcb_get_property_value(r);
            if (r->format == 32) c->hwnd = *(const uint32_t *)value;
            else if (r->format == 16) c->hwnd = *(const uint16_t *)value;
            else c->hwnd = *(const uint8_t *)value;
        }
        free(r);
    }
    if (!atom || atom == A._NET_WM_NAME || atom == XCB_ATOM_WM_NAME)
    {
        char *title = NULL;
        r = get_property(c->id, A._NET_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY, 1 << 20);
        if (r && r->type != XCB_ATOM_NONE && xcb_get_property_value_length(r) > 0)
            title = field_text(xcb_get_property_value(r), xcb_get_property_value_length(r), 1, "\t\n\r", 500);
        free(r);
        if (!title)
        {
            /* get_wm_name(): WM_NAME of type STRING, as Latin-1 */
            r = get_property(c->id, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 1 << 20);
            if (r && r->type == XCB_ATOM_STRING && r->format == 8)
                title = field_text(xcb_get_property_value(r), xcb_get_property_value_length(r), 0, "\t\n\r", 500);
            free(r);
        }
        free(c->title);
        c->title = title ? title : strdup("");
    }
    if (!atom || atom == XCB_ATOM_WM_CLASS)
    {
        /* The application's class: Windows 7's taskbar groups a Linux
         * application's windows by it (classes.tsv, proxy). */
        char *cls = NULL;
        r = get_property(c->id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 1 << 16);
        if (r && r->type == XCB_ATOM_STRING && r->format == 8)
        {
            const uint8_t *value = xcb_get_property_value(r);
            int length = xcb_get_property_value_length(r);
            const uint8_t *nul = memchr(value, 0, length);
            if (nul)
            {
                const uint8_t *second = nul + 1, *end = memchr(second, 0, value + length - second);
                cls = field_text(second, (end ? end : value + length) - second, 0, "\t\n", 100);
            }
        }
        free(r);
        free(c->wm_class);
        c->pid = -1;
        c->wm_class = cls ? cls : strdup("");
    }
    if (!atom || atom == XCB_ATOM_WM_TRANSIENT_FOR)
    {
        r = get_property(c->id, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
        c->owner = r && r->format == 32 && xcb_get_property_value_length(r) >= 4 ?
                   *(uint32_t *)xcb_get_property_value(r) : XCB_NONE;
        free(r);
        /* A Windows dialog of a Linux window (its file dialog) is owned by the window's frame in Win32. */
        if (frame_native(c->owner)) c->owner = frame_native(c->owner);
    }
    if (!atom || atom == A._MOTIF_WM_HINTS || (atom == XCB_ATOM_WM_NORMAL_HINTS && !c->decorated))
        c->decorated = wants_decorations(c);
}

/* Configure values in X's order: x, y, width, height, border width, sibling, stack mode */
struct values
{
    uint16_t mask;
    int32_t v[7];
};

static void set_value(struct values *values, uint16_t bit, int32_t value)
{
    int index = __builtin_ctz(bit);
    values->mask |= bit;
    values->v[index] = value;
}

static int has_value(const struct values *values, uint16_t bit)
{
    return values->mask & bit;
}

static int32_t value_or(const struct values *values, uint16_t bit, int32_t fallback)
{
    return has_value(values, bit) ? values->v[__builtin_ctz(bit)] : fallback;
}

static void configure_window(xcb_window_t w, const struct values *values)
{
    uint32_t list[7];
    int n = 0;
    for (int i = 0; i < 7; i++)
        if (values->mask & 1 << i) list[n++] = values->v[i];
    xcb_configure_window(conn, w, values->mask, list);
}

static void configure_notify(struct client *c)
{
    /* ICCCM: report root coordinates even when a move/stack request did not
     * generate a size change for the client. Native clients stay root children. */
    xcb_configure_notify_event_t e = {0};
    e.response_type = XCB_CONFIGURE_NOTIFY;
    e.event = c->id;
    e.window = c->id;
    e.above_sibling = XCB_NONE;
    e.x = c->geometry[0];
    e.y = c->geometry[1];
    e.width = c->geometry[2];
    e.height = c->geometry[3];
    e.border_width = c->geometry[4];
    e.override_redirect = 0;
    send_event(c->id, XCB_EVENT_MASK_STRUCTURE_NOTIFY, &e, sizeof(e));
}

/* Configure a client and tell it its new root geometry (ICCCM). */
static void configure(struct client *c, const struct values *values)
{
    configure_window(c->id, values);
    for (int i = 0; i < 5; i++)
        if (values->mask & 1 << i) c->geometry[i] = values->v[i];
    configure_notify(c);
}

static void configure_rect(struct client *c, int x, int y, int width, int height)
{
    struct values values = {0};
    set_value(&values, XCB_CONFIG_WINDOW_X, x);
    set_value(&values, XCB_CONFIG_WINDOW_Y, y);
    set_value(&values, XCB_CONFIG_WINDOW_WIDTH, width);
    set_value(&values, XCB_CONFIG_WINDOW_HEIGHT, height);
    configure(c, &values);
}

/* The monitor that rectangle R (x, y, width, height) overlaps most, or the
 * one nearest to it, in OUT; the whole screen without RandR 1.5's monitors.
 * A monitor set with xrandr --setmonitor counts as one. */
static int monitor_of(const int r[4], int out[4])
{
    const xcb_query_extension_reply_t *randr = xcb_get_extension_data(conn, &xcb_randr_id);
    xcb_randr_get_monitors_reply_t *monitors = NULL;
    long best = -1, nearest = -1;
    if (randr && randr->present)
        monitors = xcb_randr_get_monitors_reply(conn, xcb_randr_get_monitors(conn, root, 1), NULL);
    if (monitors)
    {
        xcb_randr_monitor_info_iterator_t it = xcb_randr_get_monitors_monitors_iterator(monitors);
        for (; it.rem; xcb_randr_monitor_info_next(&it))
        {
            const xcb_randr_monitor_info_t *m = it.data;
            long w = (long)(r[0] + r[2] < m->x + m->width ? r[0] + r[2] : m->x + m->width) -
                     (r[0] > m->x ? r[0] : m->x);
            long h = (long)(r[1] + r[3] < m->y + m->height ? r[1] + r[3] : m->y + m->height) -
                     (r[1] > m->y ? r[1] : m->y);
            long cx = r[0] + r[2] / 2, cy = r[1] + r[3] / 2;
            long dx = cx < m->x ? m->x - cx : cx >= m->x + m->width ? cx - (m->x + m->width - 1) : 0;
            long dy = cy < m->y ? m->y - cy : cy >= m->y + m->height ? cy - (m->y + m->height - 1) : 0;
            long overlap = w > 0 && h > 0 ? w * h : 0, distance = dx * dx + dy * dy;
            if (overlap > best || (overlap == 0 && best <= 0 && (nearest < 0 || distance < nearest)))
            {
                if (overlap == 0) nearest = distance;
                best = overlap;
                out[0] = m->x, out[1] = m->y, out[2] = m->width, out[3] = m->height;
            }
        }
        free(monitors);
        if (best >= 0) return 1;
    }
    {
        xcb_get_geometry_reply_t *g = get_geometry(root);
        if (!g) return 0;
        out[0] = 0, out[1] = 0, out[2] = g->width, out[3] = g->height;
        free(g);
        return 1;
    }
}

static int monitors_now[MONITORS][4], monitors_count;
static xcb_atom_t monitor_names[MONITORS];
static int64_t now_ms(void);
/* Just after the monitors moved, the frames of Linux windows are where Wine
 * had them or on their way (Windows' 0,0 is the primary monitor's corner, so
 * that every coordinate changes with it): the frames follow their windows then,
 * not the other way round. */
#define SETTLE 2500
static int64_t settle_until;
static uint8_t randr_event; /* RandR's first event; 0: not present */

static long overlap(const int a[4], const int b[4])
{
    long w = (a[0] + a[2] < b[0] + b[2] ? a[0] + a[2] : b[0] + b[2]) - (a[0] > b[0] ? a[0] : b[0]);
    long h = (a[1] + a[3] < b[1] + b[3] ? a[1] + a[3] : b[1] + b[3]) - (a[1] > b[1] ? a[1] : b[1]);
    return w > 0 && h > 0 ? w * h : 0;
}

/* Rectangle R of a window with these frame borders, from monitor FROM to TO:
 * at the same place on it, scaled with the monitor's size as on Windows, with
 * the frame inside where it fits. */
static void change_monitor(int r[4], const int from[4], const int to[4], const int extents[4])
{
    for (int k = 0; k < 2; k++)
    {
        int first = to[k] + extents[k * 2], last = to[k] + to[2 + k] - extents[k * 2 + 1] - r[2 + k];
        int place = to[k] + (r[k] - from[k]) * to[2 + k] / from[2 + k];
        if (place > last) place = last;
        r[k] = place > first ? place : first;
    }
}

/* The monitors changed: as on Windows, Linux windows go with their monitor when
 * it moves, and those on one that is gone go to the nearest that is there; X
 * leaves them where they were. Wine moves its own (win32u). One that was on no monitor stays. */
static void rescue_windows(void)
{
    int before[MONITORS][4], count = monitors_count;
    xcb_atom_t names[MONITORS];
    xcb_randr_get_monitors_reply_t *monitors;
    if (!randr_event) return;
    memcpy(before, monitors_now, sizeof(before));
    memcpy(names, monitor_names, sizeof(names));
    monitors = xcb_randr_get_monitors_reply(conn, xcb_randr_get_monitors(conn, root, 1), NULL);
    if (!monitors) return;
    /* (None while the outputs are being set: the next change tells.) */
    if (!xcb_randr_get_monitors_monitors_length(monitors))
    {
        free(monitors);
        return;
    }
    monitors_count = 0;
    for (xcb_randr_monitor_info_iterator_t it = xcb_randr_get_monitors_monitors_iterator(monitors);
         it.rem && monitors_count < MONITORS; xcb_randr_monitor_info_next(&it))
    {
        int *m = monitors_now[monitors_count];
        monitor_names[monitors_count++] = it.data->name;
        m[0] = it.data->x, m[1] = it.data->y, m[2] = it.data->width, m[3] = it.data->height;
    }
    free(monitors);
    if (count == monitors_count && !memcmp(before, monitors_now, count * sizeof(before[0])) &&
        !memcmp(names, monitor_names, count * sizeof(names[0]))) return;
    if (count) settle_until = now_ms() + SETTLE;
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        static const int none[4];
        const int *extents = c->has_extents ? c->extents : none;
        int from = -1, same = -1, shown = 0, to[4], g[4];
        long most = 0;
        /* (a full screen window's place without it; fit_fullscreen follows) */
        int *place = c->fullscreen ? c->fullscreen_restore : c->geometry;
        if (c->kind != KIND_NORMAL || c->hwnd) continue;
        memcpy(g, place, sizeof(g));
        for (int k = 0; k < count; k++)
            if (overlap(g, before[k]) > most) most = overlap(g, before[k]), from = k;
        for (int k = 0; from >= 0 && k < monitors_count; k++) if (monitor_names[k] == names[from]) same = k;
        for (int k = 0; k < monitors_count; k++) shown |= overlap(g, monitors_now[k]) > 0;
        if (from < 0) continue;
        if (same >= 0 && memcmp(before[from], monitors_now[same], sizeof(to)))
            memcpy(to, monitors_now[same], sizeof(to));
        else if (shown || !monitor_of(g, to)) continue;
        change_monitor(g, before[from], to, extents);
        if (c->has_restore) change_monitor(c->restore, before[from], to, extents);
        if (c->fullscreen) memcpy(place, g, sizeof(g));
        else configure_rect(c, g[0], g[1], g[2], g[3]);
    }
}

/* The work area of the monitor that shows most of R, or is the nearest to it;
 * without R (a window that has no place yet), of the primary one. */
static void area_at(const int *r, int out[4])
{
    int found = area_primary, m[4];
    memcpy(out, area, sizeof(area));
    if (area_count < 2) return;
    if (r && monitor_of(r, m))
        for (int i = 0; i < area_count; i++)
            if (!memcmp(area_monitors[i], m, sizeof(m))) found = i;
    memcpy(out, area_of[found], sizeof(area));
}

/* The work area native client C is maximized in: that of the monitor it was
 * on before, as on Windows. */
static void area_for(const struct client *c, int out[4])
{
    area_at(c->has_restore ? c->restore : c->fullscreen ? c->fullscreen_restore : c->geometry, out);
}

/* Cover the monitor native client C was on before full screen, without a
 * border (on Windows, a full screen window covers its own monitor only). */
static void fit_fullscreen(struct client *c)
{
    struct values values = {0};
    int area[4];
    if (!monitor_of(c->fullscreen ? c->fullscreen_restore : c->geometry, area)) return;
    set_value(&values, XCB_CONFIG_WINDOW_X, area[0]);
    set_value(&values, XCB_CONFIG_WINDOW_Y, area[1]);
    set_value(&values, XCB_CONFIG_WINDOW_WIDTH, area[2]);
    set_value(&values, XCB_CONFIG_WINDOW_HEIGHT, area[3]);
    set_value(&values, XCB_CONFIG_WINDOW_BORDER_WIDTH, 0);
    if (memcmp(c->geometry, values.v, sizeof(c->geometry))) configure(c, &values);
}

/* _NET_FRAME_EXTENTS of native client C: none in full screen, where nothing of
 * the frame is seen. Firefox takes them for the place of its page: a video in
 * full screen was laid out larger than the screen by the frame, and the pointer
 * was as far from where the page saw it. */
static void tell_extents(struct client *c)
{
    static const int none[4];
    if (c->has_extents)
        set_property(c->id, A._NET_FRAME_EXTENTS, XCB_ATOM_CARDINAL,
                     (const uint32_t *)(c->fullscreen ? none : c->extents), 4);
}

/* Put native client C in full screen or take it out (Wine sizes its own).
 *
 * Its frame stays where it was, under the client: geometry.tsv gives the
 * proxy the rectangle without full screen, so the taskbar button and the
 * frame are kept and the client returns into the frame afterwards. */
static void set_fullscreen(struct client *c, int on)
{
    if (c->kind != KIND_NORMAL || c->hwnd || !on == !c->fullscreen) return;
    if (on)
    {
        memcpy(c->fullscreen_restore, c->geometry, sizeof(c->fullscreen_restore));
        c->fullscreen = 1;
        tell_extents(c);
        fit_fullscreen(c);
    }
    else
    {
        c->fullscreen = 0;
        tell_extents(c);
        configure_rect(c, c->fullscreen_restore[0], c->fullscreen_restore[1], c->fullscreen_restore[2],
                       c->fullscreen_restore[3]);
    }
}

static void add_followed(struct client *c, const int rect[4])
{
    if (!c->followed_set) c->followed_count = 0;
    c->followed_set = 1;
    if (c->followed_count == FOLLOWED)
    {
        memmove(c->followed, c->followed + 1, sizeof(c->followed[0]) * (FOLLOWED - 1));
        c->followed_count--;
    }
    memcpy(c->followed[c->followed_count++], rect, sizeof(c->followed[0]));
}

static int was_followed(const struct client *c, const int rect[4])
{
    if (!c->followed_set) return 0;
    for (int i = 0; i < c->followed_count; i++)
        if (!memcmp(c->followed[i], rect, sizeof(c->followed[0]))) return 1;
    return 0;
}

/* Wine keeps its own window surfaces. Native clients (notably xterm on
 * the VM's VGA path) can retain stale pixels after resize/activation.
 * Ask exposed descendants to repaint without clearing their contents or
 * injecting input. A terminal's drawing window is a child of its client. */
static void redraw_native(xcb_window_t w)
{
    struct client *c = find_client(w);
    xcb_window_t *pending;
    int count = 0, capacity = 64;
    if (!c || c->hwnd) return;
    pending = xmalloc(sizeof(*pending) * capacity);
    pending[count++] = w;
    for (int step = 0; step < 2048 && count; step++)
    {
        xcb_window_t child = pending[--count];
        xcb_get_window_attributes_reply_t *attributes =
            REPLY(get_window_attributes, xcb_get_window_attributes(conn, child));
        int viewable = attributes && attributes->map_state == XCB_MAP_STATE_VIEWABLE;
        free(attributes);
        if (!viewable) continue;
        xcb_get_geometry_reply_t *g = get_geometry(child);
        if (!g) continue;
        xcb_expose_event_t e = {0};
        e.response_type = XCB_EXPOSE;
        e.window = child;
        e.width = g->width;
        e.height = g->height;
        free(g);
        send_event(child, XCB_EVENT_MASK_EXPOSURE, &e, sizeof(e));
        xcb_query_tree_reply_t *tree;
        xcb_window_t *children;
        int n = query_tree(child, &tree, &children, NULL);
        for (int i = 0; i < n; i++)
        {
            GROW(pending, count, capacity);
            pending[count++] = children[i];
        }
        if (n >= 0) free(tree);
    }
    free(pending);
}

static void set_active(xcb_window_t w)
{
    struct client *c = find_client(w);
    active = w;
    /* For focus_visible: the window used before the active one, not the
     * newest one, gets the keyboard when the active one goes. */
    if (c) c->focus_order = ++focus_serial;
    set_one(root, A._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, w);
}

/* Give the XP desktop or taskbar the keyboard, as a click does on XP.
 *
 * It is no application task, so no client stays active. TIME is that of
 * the user's event: Wine ignores WM_TAKE_FOCUS older than the foreground
 * window's own focus, and the keyboard only reaches a window that Wine
 * made active. */
static void focus_shell(xcb_window_t w, xcb_timestamp_t time)
{
    if (has_atom(w, A.WM_PROTOCOLS, A.WM_TAKE_FOCUS)) take_focus_message(w, time);
    xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, w, time);
    if (active) set_active(0);
}

/* The client that holds the X keyboard focus, or one of its windows does. */
static xcb_window_t focused_client(void)
{
    xcb_window_t focused = input_focus();
    while (focused > XCB_INPUT_FOCUS_POINTER_ROOT && focused != root)
    {
        if (find_client(focused)) return focused;
        focused = parent_of(focused);
    }
    return XCB_NONE;
}

/* Places among Windows 8's window bands, see band_of() */
enum { BAND_APPS = 2, BAND_DIVIDER = 4 };

/* The native client that has the keyboard rather than Wine, if any. */
static xcb_window_t native_focus(void)
{
    xcb_window_t focused = input_focus();
    while (focused > XCB_INPUT_FOCUS_POINTER_ROOT && focused != root)
    {
        struct client *c = find_client(focused);
        if (c) return c->kind == KIND_NORMAL && !c->hwnd ? focused : XCB_NONE;
        focused = parent_of(focused);
    }
    return XCB_NONE;
}

/* Whether an app of Windows 8 or its splash screen has the keyboard. */
static int app_focus(void)
{
    xcb_window_t focused = input_focus();
    while (focused > XCB_INPUT_FOCUS_POINTER_ROOT && focused != root)
    {
        struct client *c = find_client(focused);
        if (c) return c->kind == KIND_NORMAL && c->band == BAND_APPS;
        focused = parent_of(focused);
    }
    return 0;
}

/* The root's children, bottom to top; *COUNT -1 on error. Free the result. */
static xcb_window_t *stacking(int *count)
{
    xcb_query_tree_reply_t *tree;
    xcb_window_t *children, *copy;
    int n = query_tree(root, &tree, &children, NULL);
    if (n < 0)
    {
        *count = 0;
        return xmalloc(1);
    }
    copy = xmalloc(sizeof(*copy) * n);
    memcpy(copy, children, sizeof(*copy) * n);
    free(tree);
    *count = n;
    return copy;
}

/* Raise again, in their order, the override-redirect windows that were
 * above any of the RAISED windows in BEFORE (a stacking): the All
 * Programs menu over the Start menu that a restack had raised over it. */
static void keep_unmanaged_above(const xcb_window_t *before, int before_count, const xcb_window_t *raised,
                                 int raised_count)
{
    int lowest = -1;
    for (int i = 0; i < before_count; i++)
        if (in_list(raised, raised_count, before[i]))
        {
            lowest = i;
            break;
        }
    if (lowest < 0) return;
    for (int i = lowest + 1; i < before_count; i++)
        if (in_list(unmanaged, unmanaged_count, before[i]) && !in_list(overlays, overlay_count, before[i]))
            configure_stack(before[i], XCB_STACK_MODE_ABOVE);
}

/* Windows 7's Start button over the taskbar and the user picture over the
 * Start menu are unmanaged (override-redirect) windows of their own;
 * raising the taskbar or the menu must not cover them. Each goes right
 * above the window that owns it (WM_TRANSIENT_FOR), not above everything:
 * a full screen window that covers the taskbar covers its Start button too,
 * as on Windows. */
static void raise_overlays(void)
{
    for (int i = 0; i < overlay_count; i++)
        ask_property(overlays[i], XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
    for (int i = 0; i < overlay_count; i++)
    {
        xcb_get_property_reply_t *r = get_property(overlays[i], XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
        xcb_window_t owner = r && r->format == 32 && xcb_get_property_value_length(r) >= 4 ?
                             *(uint32_t *)xcb_get_property_value(r) : XCB_NONE;
        struct client *c = owner ? find_client(owner) : NULL;
        free(r);
        if (c && !c->hidden)
        {
            uint32_t list[2] = {owner, XCB_STACK_MODE_ABOVE};
            xcb_configure_window(conn, overlays[i], XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
        }
        else configure_stack(overlays[i], XCB_STACK_MODE_ABOVE);
    }
}

/* Whether client C is a screen saver's window: its program is a .scr. */
static int is_screen_saver(const struct client *c)
{
    size_t length = strlen(c->wm_class);
    return c->kind == KIND_NORMAL && length > 4 && !strcasecmp(c->wm_class + length - 4, ".scr");
}

/* Keep the lock screen above every window, whatever is mapped or raised,
 * except a screen saver that covers the screen: that one stays above it. */
static void keep_lock(void)
{
    xcb_get_geometry_reply_t *g;
    int covering = 0, count;
    xcb_window_t *children, above = XCB_NONE;
    if (!lock_window || !(g = get_geometry(root))) return;
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (!c->hidden && is_screen_saver(c) && c->geometry[2] >= g->width && c->geometry[3] >= g->height)
            covering = 1;
    }
    free(g);
    lock_top = lock_window;
    if (!covering)
    {
        configure_stack(lock_window, XCB_STACK_MODE_ABOVE);
        return;
    }
    /* All of the screen saver's windows, in the order they have, with the lock
     * screen below them. A window already in its place is not moved. */
    children = stacking(&count);
    for (int i = count - 1; i >= 0; i--)
    {
        struct client *c = find_client(children[i]);
        if (!c || c->hidden || !is_screen_saver(c)) continue;
        if (above)
        {
            uint32_t list[2] = {above, XCB_STACK_MODE_BELOW};
            xcb_configure_window(conn, c->id, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
        }
        else
        {
            lock_top = c->id;
            configure_stack(c->id, XCB_STACK_MODE_ABOVE);
        }
        above = c->id;
    }
    free(children);
    if (above)
    {
        uint32_t list[2] = {above, XCB_STACK_MODE_BELOW};
        xcb_configure_window(conn, lock_window, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
    }
}

static void restack(void);
static unsigned int restacks; /* how often restack ran */
static void workarea(void);
static void focus(xcb_window_t w);
static int band_of(xcb_window_t w);
static void minimize(xcb_window_t w);
static void show_client(struct client *c);
static void update_icons(struct client *c);
static char *read_ipc(const char *name);
static int split(char *text, char **fields, int max);
static int parse_int(const char *text, int base, long long *out);

/* Keep the windows that OWNER owns (WM_TRANSIENT_FOR) above it, as Windows
 * keeps owned windows above their owner: a click on the caption of a window
 * with a modal dialog raised the window over its dialog. */
static void raise_owned(xcb_window_t owner, const xcb_window_t *seen, int seen_count)
{
    xcb_window_t *now_seen = xmalloc(sizeof(*now_seen) * (seen_count + 1)), *order;
    struct client **owned = xmalloc(sizeof(*owned) * (client_count + 1));
    int owned_count = 0, order_count;
    if (seen_count) memcpy(now_seen, seen, sizeof(*seen) * seen_count);
    now_seen[seen_count++] = owner;
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (c->kind == KIND_NORMAL && !c->hidden && c->owner == owner && !in_list(now_seen, seen_count, c->id))
            owned[owned_count++] = c;
    }
    if (!owned_count) goto done;
    {
        xcb_query_tree_reply_t *tree;
        xcb_window_t *children;
        int n = query_tree(root, &tree, &children, NULL);
        if (n < 0) goto done;
        order = xmalloc(sizeof(*order) * (n + 1));
        memcpy(order, children, sizeof(*order) * n);
        order_count = n;
        free(tree);
    }
    /* By stacking position (unknown last), stably */
    {
        int *keys = xmalloc(sizeof(*keys) * owned_count);
        for (int i = 0; i < owned_count; i++)
        {
            keys[i] = order_count;
            for (int k = 0; k < order_count; k++)
                if (order[k] == owned[i]->id)
                {
                    keys[i] = k;
                    break;
                }
        }
        for (int i = 1; i < owned_count; i++)
            for (int k = i; k > 0 && keys[k - 1] > keys[k]; k--)
            {
                int key = keys[k];
                struct client *c = owned[k];
                keys[k] = keys[k - 1], owned[k] = owned[k - 1];
                keys[k - 1] = key, owned[k - 1] = c;
            }
        free(keys);
    }
    free(order);
    {
        /* Recursion may change nothing in clients, but copy the ids to be safe. */
        xcb_window_t *ids = xmalloc(sizeof(*ids) * owned_count);
        for (int i = 0; i < owned_count; i++) ids[i] = owned[i]->id;
        for (int i = 0; i < owned_count; i++)
        {
            configure_stack(ids[i], XCB_STACK_MODE_ABOVE);
            raise_owned(ids[i], now_seen, seen_count);
        }
        free(ids);
    }
done:
    free(owned);
    free(now_seen);
}

static void set_wm_state(xcb_window_t w, uint32_t state)
{
    uint32_t data[2] = {state, 0};
    set_property(w, A.WM_STATE, A.WM_STATE, data, 2);
}

/* A proxy frame's WM_STATE says what the WM does with it: 1 (Normal)
 * while it shows the frame, 3 (Iconic) while it hides it with its
 * minimized client, none before it is ready. Without it, winex11 waited
 * for its map request to be answered for good and held back every later
 * request; meanwhile the frame's thread did not follow _NET_ACTIVE_WINDOW,
 * so a minimized frame stayed Win32's foreground window and took the keys
 * that belonged to the window the WM activated after it.
 *
 * ANSWER writes it even when it has not changed: each request Wine makes
 * for the frame (map, iconify, withdraw) waits for a WM_STATE change. Where
 * the value differs from what Wine asked for, Wine takes the WM's: a write
 * to a withdrawn frame answers Wine's map request too, so none follows. */
static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

#define ECHO_WAIT 2000 /* ms */

/* The WM hid (HIDDEN) or showed the client W. The proxy does the same to its
 * frame in Win32, and Wine reports that to the WM as it reports a frame that
 * a program minimized or restored, whose client is to follow. When the user
 * has restored the window again by then, that late report minimized it once
 * more. One report of each kind is thus taken for the proxy's; if it was a
 * program's after all, the proxy sees that the two differ and sends a command. */
static void expect_echo(xcb_window_t w, int hidden)
{
    for (int i = 0; i < frame_count; i++)
    {
        struct client *frame = frames[i].native == w ? find_client(frames[i].frame) : NULL;
        if (!frame) continue;
        if (hidden) frame->minimize_echo = now_ms() + ECHO_WAIT;
        else frame->restore_echo = now_ms() + ECHO_WAIT;
    }
}

static int is_echo(int64_t *until)
{
    int echo = *until && now_ms() < *until;
    *until = 0;
    return echo;
}

static void frame_state(struct client *frame, int state, int answer)
{
    if (frame->frame_state == state && !answer) return;
    frame->frame_state = state;
    if (!state) return;
    set_wm_state(frame->id, (uint32_t)state);
    frame->frame_withdrawn = 0;
}

/* _NET_WM_STATE without REMOVE (two atoms, 0 for none) and with ADD */
static void edit_net_wm_state(xcb_window_t w, const xcb_atom_t *remove, int remove_count, const xcb_atom_t *add,
                              int add_count)
{
    uint32_t *values;
    int count, n = 0;
    xcb_get_property_reply_t *r = prop32(w, A._NET_WM_STATE, &values, &count);
    uint32_t *states = xmalloc(sizeof(*states) * (count + add_count + 1));
    for (int i = 0; i < count; i++)
    {
        int drop = 0;
        for (int k = 0; k < remove_count; k++) drop |= values[i] == remove[k];
        for (int k = 0; k < n; k++) drop |= states[k] == values[i]; /* a set */
        if (!drop) states[n++] = values[i];
    }
    free(r);
    for (int k = 0; k < add_count; k++)
    {
        int present = 0;
        for (int i = 0; i < n; i++) present |= states[i] == add[k];
        if (!present) states[n++] = add[k];
    }
    set_property(w, A._NET_WM_STATE, XCB_ATOM_ATOM, states, n);
    free(states);
}

/* ---- Programs that do not answer ---------------------------------------- */

/* A Wine thread draws, moves and raises its windows itself, so a thread that
 * hangs leaves them stuck, and with them the mouse if it was dragging one or
 * had a menu open (its grab). As XP does, the proxy then shows a "ghost" in
 * the window's place, which it can move, minimize and close.
 *
 * The WM finds out: it pings a Wine window (_NET_WM_PING, which Wine answers
 * from the thread's message loop) when the user turns to it, so nothing is
 * polled. One that has not answered after PING_WAIT is listed in hung.tsv
 * until it does; the proxy decides when it hangs, as Task Manager does. */
#define PING_WAIT 1000 /* ms */

/* Wine gives each thread an X connection: the windows of one thread. */
static int same_thread(xcb_window_t a, xcb_window_t b)
{
    return (a & ~setup->resource_id_mask) == (b & ~setup->resource_id_mask);
}

static int owned_by(const struct client *c, xcb_window_t owner)
{
    for (int depth = 0; c && depth <= client_count; depth++)
    {
        if (c->id == owner) return 1;
        c = c->owner ? find_client(c->owner) : NULL;
    }
    return 0;
}

/* The client whose ghost hides W, or NULL. */
static struct client *covered_by(xcb_window_t w)
{
    for (int i = 0; i < covered_count; i++)
        if (covered[i].window == w) return find_client(covered[i].hung);
    return NULL;
}

/* "HWND-OF-GHOST HWND" lines of ghosts.tsv: the client that ghost HWND is for. */
static struct client *ghost_target(uint32_t hwnd)
{
    char *text = read_ipc("ghosts.tsv"), *save = NULL;
    struct client *found = NULL;
    for (char *line = text ? strtok_r(text, "\n", &save) : NULL; line && !found; line = strtok_r(NULL, "\n", &save))
    {
        char *fields[2];
        long long ghost, target;
        if (split(line, fields, 2) != 2 || !parse_int(fields[0], 16, &ghost) || !parse_int(fields[1], 16, &target) ||
            ghost != hwnd || !target)
            continue;
        for (int i = 0; i < client_count && !found; i++)
            if (clients[i]->hwnd == target && clients[i]->kind == KIND_NORMAL) found = clients[i];
    }
    free(text);
    return found;
}

static void write_hung(void)
{
    struct text t = {0};
    text_add(&t, "", 0);
    for (int i = 0; i < client_count; i++)
        if (clients[i]->unanswered)
            text_printf(&t, "%x\t%x\t%u\t%d\n", clients[i]->id, clients[i]->hwnd, clients[i]->closes,
                        clients[i]->ghost_active);
    if (previous_hung ? !same_text(t.data, previous_hung) : t.length > 0)
    {
        write_ipc("hung.tmp", "hung.tsv", t.data, t.length);
        replace_text(&previous_hung, t.data);
    }
    free(t.data);
}

static void list_unanswered(struct client *c)
{
    c->unanswered = 1;
    update_icons(c); /* the ghost's: Wine's windows have none in Win32 for other processes */
}

static void send_ping(struct client *c)
{
    if (c->pinged) return;
    c->pinged = now_ms();
    send_client_message(c->id, A.WM_PROTOCOLS, A._NET_WM_PING, XCB_CURRENT_TIME, c->id, 0, 0);
}

/* Ping the Wine window C, or the window that owns it, whose ghost then
 * stands for both. Returns the pinged client, or NULL. */
static struct client *ping(struct client *c)
{
    for (int depth = 0; c && c->owner && depth <= client_count; depth++)
    {
        struct client *owner = find_client(c->owner);
        if (!owner || owner->kind != KIND_NORMAL || owner->hidden || !same_thread(owner->id, c->id)) break;
        c = owner;
    }
    if (!c || c->kind != KIND_NORMAL || c->show_desktop) return NULL;
    /* a Linux program says whether it answers pings */
    if (!c->hwnd && !has_atom(c->id, A.WM_PROTOCOLS, A._NET_WM_PING)) return NULL;
    send_ping(c);
    return c;
}

/* List what has not answered; the time until the next one is due, or -1. */
static int check_pings(void)
{
    int64_t now = 0, next = -1;
    int listed = 0;
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (!c->pinged || c->unanswered) continue;
        if (!now) now = now_ms();
        int64_t left = c->pinged + PING_WAIT - now;
        if (left <= 0)
        {
            list_unanswered(c);
            listed = 1;
        }
        else if (next < 0 || left < next) next = left;
    }
    if (listed) write_hung();
    return (int)next;
}

/* Show HUNG's windows again, where its ghost is now. */
static void end_ghost(struct client *hung)
{
    xcb_window_t ghost_id = hung->ghost, id = hung->id;
    struct client *ghost = find_client(ghost_id);
    int minimized = ghost && ghost->hidden, count = 0, others = 0;
    xcb_window_t *windows = xmalloc(sizeof(*windows) * (covered_count + 1));
    hung->ghost = XCB_NONE;
    hung->ghost_active = 0;
    for (int i = 0; i < covered_count;)
    {
        if (covered[i].hung == id)
        {
            windows[count++] = covered[i].window;
            others |= covered[i].window != id;
            memmove(covered + i, covered + i + 1, sizeof(*covered) * (covered_count - i - 1));
            covered_count--;
        }
        else i++;
    }
    if (minimized && !others)
    {
        minimize(id); /* Wine minimizes it too */
        free(windows);
        return;
    }
    if (ghost && !minimized && memcmp(ghost->geometry, hung->geometry, sizeof(int) * 4))
        configure_rect(hung, ghost->geometry[0], ghost->geometry[1], ghost->geometry[2], ghost->geometry[3]);
    /* Below the ghost, which the proxy removes next: nothing else shows through. */
    if (ghost && !minimized)
    {
        uint32_t list[2] = {ghost_id, XCB_STACK_MODE_BELOW};
        xcb_configure_window(conn, id, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
    }
    for (int i = 0; i < count; i++)
    {
        struct client *c = find_client(windows[i]);
        if (c) show_client(c);
        else xcb_map_window(conn, windows[i]);
    }
    free(windows);
    if (ghost_id == active) focus(id);
    else restack();
}

/* GHOST, the proxy's window, maps: it takes HUNG's place. */
static void begin_ghost(struct client *ghost, struct client *hung)
{
    uint32_t list[2] = {hung->id, XCB_STACK_MODE_ABOVE};
    int was_active = active == ghost->id || owned_by(find_client(active), hung->id), first = covered_count;
    send_ping(hung); /* its answer ends the ghost */
    list_unanswered(hung);
    hung->ghost = ghost->id;
    hung->ghost_active = was_active;
    write_hung();
    ghost->hidden = 0;
    set_wm_state(ghost->id, 1);
    xcb_configure_window(conn, ghost->id, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
    xcb_map_window(conn, ghost->id);
    /* Its own windows: those it owns, and what its thread shows without the
     * WM (menus). A hidden window also loses a grab of the mouse. */
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (c->kind != KIND_NORMAL || c->hidden || !same_thread(c->id, hung->id) || !owned_by(c, hung->id)) continue;
        GROW(covered, covered_count, covered_capacity);
        covered[covered_count].window = c->id;
        covered[covered_count++].hung = hung->id;
        c->hidden = 1;
    }
    for (int i = 0; i < unmanaged_count; i++)
    {
        if (!same_thread(unmanaged[i], hung->id)) continue;
        GROW(covered, covered_count, covered_capacity);
        covered[covered_count].window = unmanaged[i];
        covered[covered_count++].hung = hung->id;
    }
    if (was_active) focus(ghost->id);
    for (int i = first; i < covered_count; i++) xcb_unmap_window(conn, covered[i].window);
}

/* W answered a ping. */
static void answered(xcb_window_t w)
{
    struct client *c = find_client(w);
    if (!c) return;
    c->pinged = 0;
    c->closes = 0;
    if (!c->unanswered) return;
    c->unanswered = 0;
    if (c->ghost) end_ghost(c);
    write_hung();
}

/* W was destroyed: a ghost, or a window that one stands for. */
static void ghost_gone(xcb_window_t w)
{
    for (int i = 0; i < client_count; i++)
        if (clients[i]->ghost && (clients[i]->ghost == w || clients[i]->id == w))
        {
            end_ghost(clients[i]);
            break;
        }
    for (int i = 0; i < covered_count;)
        if (covered[i].window == w)
        {
            memmove(covered + i, covered + i + 1, sizeof(*covered) * (covered_count - i - 1));
            covered_count--;
        }
        else i++;
}

/* The Windows dialog that the Linux window C waits for (the shell's file dialog), or a
 * dialog of that one; or NULL */
static struct client *windows_dialog(const struct client *c)
{
    struct client *found = NULL;
    if (!c || c->hwnd) return NULL;
    for (int depth = 0; depth <= client_count; depth++)
    {
        struct client *next = NULL;
        for (int i = 0; i < client_count && !next; i++)
            if (clients[i]->hwnd && clients[i]->kind == KIND_NORMAL && !clients[i]->hidden &&
                clients[i]->owner == (found ? found->id : c->id)) next = clients[i];
        if (!next) break;
        found = next;
    }
    return found;
}

static void focus(xcb_window_t w)
{
    /* Wine activation targets the proxy's XID; the native client owns X
     * keyboard focus and the single EWMH task identity. */
    if (is_frame(w))
    {
        struct client *native = find_client(frame_native(w));
        if (!native) return;
        w = native->id;
    }
    struct client *c = covered_by(w);
    if (c && c->ghost) w = c->ghost;
    c = find_client(w);
    /* As a click on a window with a modal dialog: both to the top, the keyboard to the dialog */
    if (c && c->kind == KIND_NORMAL && !c->hidden && windows_dialog(c))
    {
        configure_stack(w, XCB_STACK_MODE_ABOVE);
        raise_owned(w, NULL, 0);
        c = windows_dialog(c);
        w = c->id;
    }
    if (c && c->kind == KIND_POPUP)
    {
        /* An XP Start popup needs real X keyboard focus for Wine activation,
         * without becoming the active application task or an Alt+Tab entry. */
        int before_count;
        xcb_window_t *before;
        xcb_map_window(conn, w);
        before = stacking(&before_count);
        configure_stack(w, XCB_STACK_MODE_ABOVE);
        keep_unmanaged_above(before, before_count, &w, 1);
        free(before);
        raise_overlays();
        keep_lock();
        if (has_atom(w, A.WM_PROTOCOLS, A.WM_TAKE_FOCUS)) take_focus_message(w, XCB_CURRENT_TIME);
        xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, w, XCB_CURRENT_TIME);
        return;
    }
    if (c && (c->kind == KIND_DESKTOP || c->kind == KIND_DOCK))
    {
        focus_shell(w, XCB_CURRENT_TIME);
        return;
    }
    if (!c || c->kind != KIND_NORMAL) return;
    ask32(w, A._NET_WM_STATE);
    ask32(w, A.WM_PROTOCOLS);
    if (c->hidden)
    {
        c->activated = 0;
        expect_echo(w, 0);
    }
    show_client(c);
    set_wm_state(w, 1);
    edit_net_wm_state(w, &A._NET_WM_STATE_HIDDEN, 1, NULL, 0);
    /* Wine has already stacked its topmost windows: one that its program put
     * above this one after activating it stays there. A window that has just
     * appeared comes to the top. */
    if (!c->hwnd || !c->activated || !has_atom(w, A._NET_WM_STATE, A._NET_WM_STATE_ABOVE))
    {
        configure_stack(w, XCB_STACK_MODE_ABOVE);
        raise_owned(w, NULL, 0);
    }
    c->activated = 1;
    if (has_atom(w, A.WM_PROTOCOLS, A.WM_TAKE_FOCUS)) take_focus_message(w, XCB_CURRENT_TIME);
    xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, w, XCB_CURRENT_TIME);
    set_active(w);
    ping(c);
    restack();
    redraw_native(w);
}

/* Whether a click in W finds it as focus() would leave it: the active
 * window, with the keyboard, and in front of every window it can be in
 * front of. Only for Wine's windows; when in doubt, no. */
static int focused_in_front(xcb_window_t w)
{
    struct client *c = find_client(w), *up;
    xcb_get_input_focus_cookie_t cookie;
    xcb_get_input_focus_reply_t *r;
    xcb_window_t *order;
    int count, i, result, above_w = 1, above_dock, foreign = 0;
    if (!c || w != active || c->kind != KIND_NORMAL || !c->hwnd || c->hidden || c->show_desktop || covered_by(w)) return 0;
    up = c;
    for (int depth = 0; up && depth <= client_count; depth++)
    {
        ask32(up->id, A._NET_WM_STATE);
        up = up->owner ? find_client(up->owner) : NULL;
    }
    cookie = xcb_get_input_focus(conn);
    order = stacking(&count);
    r = REPLY(get_input_focus, cookie);
    result = r && r->focus == w;
    free(r);
    /* A full screen window is to cover the taskbar: left to restack. */
    up = c;
    for (int depth = 0; up && depth <= client_count; depth++)
    {
        if (has_atom(up->id, A._NET_WM_STATE, A._NET_WM_STATE_FULLSCREEN)) result = 0;
        up = up->owner ? find_client(up->owner) : NULL;
    }
    for (i = 0; i < count; i++)
    {
        struct client *dock = find_client(order[i]);
        if (dock && dock->kind == KIND_DOCK && !dock->hidden) break;
    }
    above_dock = i < count;
    /* From the top: what restack puts above the taskbar, the taskbar, what
     * W owns, W. A window that is hidden counts too, since it may be shown
     * again where it is; focus() puts it below W, so it is met only once. */
    for (i = count - 1; result && i >= 0; i--)
    {
        struct client *other = find_client(order[i]), *owner;
        if (order[i] == w) above_w = 0;
        if (!other)
        {
            if (above_w && !in_list(unmanaged, unmanaged_count, order[i])) result = 0;
        }
        else if (other->kind == KIND_DOCK) above_dock = 0;
        else if (other->kind == KIND_PROXY)
        {
            if (above_w && !is_frame(order[i])) result = 0;
        }
        else if (other->kind == KIND_NORMAL)
        {
            owner = other->owner ? find_client(other->owner) : NULL;
            int raised = !other->hidden && (other->topmost || (owner && owner->topmost));
            if (above_dock && !raised) result = 0;
            /* focus() raises what W owns, even where restack then lowers it. */
            int mine = order[i] != w && !other->hidden && owned_by(other, w);
            if (mine && (!above_w || (raised && foreign))) result = 0;
            foreign |= !mine;
            if (above_w && order[i] != w &&
                (other->hidden || (!owned_by(other, w) && (c->topmost || !raised)))) result = 0;
        }
    }
    free(order);
    return result && !above_w;
}

/* Whether a Wine window is disabled (WS_DISABLED), as the owner of a modal
 * dialog is: winex11 then takes "close" out of _MOTIF_WM_HINTS. */
static int is_disabled(xcb_window_t w)
{
    uint32_t *values;
    int count, disabled;
    xcb_get_property_reply_t *r = prop32(w, A._MOTIF_WM_HINTS, &values, &count);
    disabled = count >= 2 && values[0] & MWM_HINTS_FUNCTIONS && !(values[1] & (MWM_FUNC_ALL | MWM_FUNC_CLOSE));
    free(r);
    return disabled;
}

/* The dialog that keeps W from input: of the shown windows that a disabled
 * Wine window owns, the last active one that is enabled; for a Linux window,
 * its last active modal one. NULL if there is none. */
static struct client *modal_dialog(const struct client *c)
{
    struct client *dialog = NULL;
    if (!c || c->kind != KIND_NORMAL || c->hidden || covered_by(c->id)) return NULL;
    if (c->hwnd && !is_disabled(c->id)) return NULL;
    for (int i = 0; i < client_count; i++)
    {
        struct client *other = clients[i];
        if (other == c || other->kind != KIND_NORMAL || other->hidden || !owned_by(other, c->id)) continue;
        if (dialog && other->focus_order < dialog->focus_order) continue;
        if (c->hwnd ? !is_disabled(other->id) : has_atom(other->id, A._NET_WM_STATE, A._NET_WM_STATE_MODAL))
            dialog = other;
    }
    return dialog;
}

/* The user chose W (a click, a taskbar button). As on Windows, a window with
 * a modal dialog comes to the front with the dialog, which has the keyboard:
 * the window got it, and Esc no longer closed the dialog. */
static void focus_with_dialog(xcb_window_t w)
{
    struct client *c = find_client(is_frame(w) ? frame_native(w) : w), *dialog = modal_dialog(c);
    if (!dialog)
    {
        focus(w);
        return;
    }
    if (focused_in_front(dialog->id))
    {
        ping(dialog);
        return;
    }
    configure_stack(c->id, XCB_STACK_MODE_ABOVE);
    raise_owned(c->id, NULL, 0);
    focus(dialog->id);
}

/* The window that a choice took the keyboard to from the taskbar or the Start
 * menu, and until when the taskbar may not have it back. Explorer closes the
 * menu when it loses the keyboard, and then activates the taskbar: that request
 * came some 10 ms after the click and won over the clicked window. On Windows
 * the clicked window stays active. Anything the user does after the choice
 * ends this. */
#define SHELL_CLOSES 1000
static struct
{
    xcb_window_t window;
    int64_t until;
} left_shell;

static void focus_chosen(xcb_window_t w)
{
    struct client *before = find_client(focused_client());
    focus_with_dialog(w);
    if (!before || (before->kind != KIND_DOCK && before->kind != KIND_POPUP) || !active) return;
    left_shell.window = active;
    left_shell.until = now_ms() + SHELL_CLOSES;
}

/* Whether the taskbar's request for the keyboard comes from the menu that the
 * user has just left. */
static int left_the_shell(const struct client *c)
{
    return c && c->kind == KIND_DOCK && left_shell.until && now_ms() < left_shell.until && active == left_shell.window;
}

/* Focus the uppermost client that is shown, as Windows activates the next
 * window (one that is always on top only when there is no other), or else XP's
 * desktop, or nothing. On the root window no Wine thread gets a key, so
 * the Windows key would open no Start menu until the desktop was clicked
 * (after minimizing or closing the only window). */
static void focus_visible(void)
{
    /* Windows 8's shell may have given the keyboard to a window of its own already, which is not
     * managed: an app that waits over two others to be put on a side, as Start goes. It gives up
     * when another window becomes active. */
    xcb_window_t focused = input_focus();
    if (focused > XCB_INPUT_FOCUS_POINTER_ROOT && focused != root && !find_client(focused) && band_of(focused) > 0)
    {
        set_one(root, A._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, 0);
        return;
    }
    int count;
    xcb_window_t *order = stacking(&count), next = XCB_NONE, above = XCB_NONE;
    for (int i = count - 1; i >= 0 && !next; i--)
    {
        struct client *c = find_client(order[i]);
        if (!c || c->kind != KIND_NORMAL || c->hidden) continue;
        if (!has_atom(c->id, A._NET_WM_STATE, A._NET_WM_STATE_ABOVE)) next = c->id;
        else if (!above) above = c->id;
    }
    free(order);
    if (next || above)
    {
        focus(next ? next : above);
        return;
    }
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_DESKTOP && !clients[i]->behind)
        {
            /* No task is active, but _NET_ACTIVE_WINDOW names the desktop:
             * Win32's foreground follows it (the foreground window's thread
             * in winex11 sets it, past Wine's foreground lock). With 0 the
             * minimized window stayed the foreground window and took the
             * keys. A click on the desktop activates it in Win32 itself. */
            focus_shell(clients[i]->id, XCB_CURRENT_TIME);
            set_one(root, A._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, clients[i]->id);
            return;
        }
    xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, root, XCB_CURRENT_TIME);
    set_one(root, A._NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, 0);
}

/* The lock screen went: the keyboard goes back to the window that had it,
 * the active one, or else XP's desktop, as after unlocking XP. */
static void lock_gone(void)
{
    struct client *c = find_client(active);
    lock_window = XCB_NONE;
    if (!c || c->hidden)
        for (int i = 0; i < client_count; i++)
            if (clients[i]->kind == KIND_DESKTOP && !clients[i]->behind) c = clients[i];
    if (c && !c->hidden) focus(c->id);
    else focus_visible();
}

/* The proxy's "stack ID...": the shown normal clients in Win32's Z order, top
 * first, after windows were restored (Show Desktop's second press restores
 * them one process after another, each mapped and raised as its process got
 * to it). */
static void restack_as(char *ids)
{
    xcb_window_t list[256];
    int count = 0;
    for (char *p = ids, *end; *p && count < 256; p = end)
    {
        unsigned long id = strtoul(p, &end, 16);
        if (end == p) break;
        struct client *c = find_client((xcb_window_t)id);
        if (c && c->kind == KIND_NORMAL && !c->hidden) list[count++] = c->id;
    }
    for (int i = count - 1; i >= 0; i--)
    {
        configure_stack(list[i], XCB_STACK_MODE_ABOVE);
        raise_owned(list[i], NULL, 0);
    }
    if (count) restack();
}

/* Stack the native client W just above its frame, where Wine put the frame. */
static void native_over_frame(xcb_window_t w)
{
    for (int i = 0; i < frame_count; i++)
        if (frames[i].native == w && find_client(frames[i].frame))
        {
            uint32_t list[2] = {frames[i].frame, XCB_STACK_MODE_ABOVE};
            xcb_configure_window(conn, w, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
            return;
        }
}

static void show_client(struct client *c)
{
    c->hidden = 0;
    c->map_sequence = xcb_map_window(conn, c->id).sequence;
}

/* Show the hidden client C again without the focus, where it was in the
 * stacking or where Wine has since put its frame. */
static void unhide(struct client *c)
{
    native_over_frame(c->id);
    show_client(c);
    set_wm_state(c->id, 1);
    edit_net_wm_state(c->id, &A._NET_WM_STATE_HIDDEN, 1, NULL, 0);
    restack();
}

static void minimize(xcb_window_t w)
{
    struct client *c = find_client(w);
    if (!c) return;
    c->hidden = 1;
    xcb_unmap_window(conn, w);
    for (int i = 0; i < frame_count; i++)
        if (frames[i].native == w)
        {
            struct client *frame = find_client(frames[i].frame);
            if (frame)
            {
                xcb_unmap_window(conn, frame->id);
                frame_state(frame, 3, 0);
            }
        }
    set_wm_state(w, 3);
    edit_net_wm_state(w, NULL, 0, &A._NET_WM_STATE_HIDDEN, 1);
    if (active == w)
    {
        active = 0;
        focus_visible();
    }
}

/* The process of a Linux window, as the X server knows it from its connection
 * (_NET_WM_PID is what the program says, inside of a sandbox a number of that). */
static int client_pid(xcb_window_t w)
{
    int pid = 0;
#ifdef HAVE_XRES
    xcb_res_client_id_spec_t spec = {w, XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID};
    xcb_res_query_client_ids_reply_t *r =
        xcb_res_query_client_ids_reply(conn, xcb_res_query_client_ids(conn, 1, &spec), NULL);
    if (!r) return 0;
    xcb_res_client_id_value_iterator_t i = xcb_res_query_client_ids_ids_iterator(r);
    for (; i.rem; xcb_res_client_id_value_next(&i))
        if ((i.data->spec.mask & XCB_RES_CLIENT_ID_MASK_LOCAL_CLIENT_PID) && xcb_res_client_id_value_value_length(i.data))
            pid = xcb_res_client_id_value_value(i.data)[0];
    free(r);
#else
    (void)w;
#endif
    return pid;
}

/* "End Now" for a Linux window: its program ends, whatever it is doing. */
static void kill_client(struct client *c)
{
    int pid = client_pid(c->id);
    fprintf(stderr, "end program: window %x, process %d\n", c->id, pid);
    if (pid > 1 && pid != getpid()) kill(pid, SIGKILL);
    xcb_kill_client(conn, c->id);
}

static void close_window(xcb_window_t w)
{
    if (has_atom(w, A.WM_PROTOCOLS, A.WM_DELETE_WINDOW))
    {
        struct client *c;
        send_client_message(w, A.WM_PROTOCOLS, A.WM_DELETE_WINDOW, XCB_CURRENT_TIME, 0, 0, 0);
        if ((c = ping(find_client(w))))
        {
            c->closes++;
            write_hung();
        }
        /* A Linux window is pinged too, if it answers pings: one that does not
         * is in hung.tsv with HWND 0 until it does, and "End Program" for its
         * frame then says that it does not respond (bridge-wm/hung.c). */
        else if ((c = find_client(w)) && c->kind == KIND_NORMAL && !c->hwnd &&
                 has_atom(w, A.WM_PROTOCOLS, A._NET_WM_PING))
        {
            send_ping(c);
            c->closes++;
            if (c->unanswered) write_hung();
        }
    }
    else xcb_kill_client(conn, w);
}

static void icon_name(char *out, size_t size, xcb_window_t w, int small, const char *suffix)
{
    snprintf(out, size, "icon-%x%s.%s", w, small ? "-small" : "", suffix);
}

/* Windows 8's shell cloaks its list of apps (Win+Tab) for a moment while it
 * prepares its picture. Wine unmaps it meanwhile, but it stays the foreground
 * window: with another window active, the shell would close the list. So the
 * next window gets the focus only when nothing else did within this time. */
#define CLOAKED_FOCUS_DELAY 400
static int64_t cloaked_until;

static int is_cloaked(xcb_window_t w)
{
    uint32_t *values;
    int count;
    free(prop32(w, A._WIN4WINE_CLOAKED, &values, &count));
    return count > 0;
}

/* How long poll() may wait, given WAIT for other reasons. */
static int check_cloaked(int wait)
{
    if (!cloaked_until) return wait;
    int64_t left = cloaked_until - now_ms();
    if (left > 0) return wait < 0 || wait > left ? (int)left : wait;
    cloaked_until = 0;
    if (!active && input_focus() <= XCB_INPUT_FOCUS_POINTER_ROOT) focus_visible();
    return wait;
}

static void unmanage(xcb_window_t window_id)
{
    struct client *c = find_client(window_id);
    int cloaked = c && c->kind == KIND_NORMAL && is_cloaked(window_id);
    unsigned int before = restacks;
    xcb_window_t owner = XCB_NONE;
    char name[64];
    list_remove(unmanaged, &unmanaged_count, window_id);
    if (c)
    {
        if (c->kind == KIND_NORMAL) owner = c->owner;
        for (int i = 0; i < client_count; i++)
            if (clients[i] == c)
            {
                memmove(clients + i, clients + i + 1, sizeof(*clients) * (client_count - i - 1));
                client_count--;
                break;
            }
        free_client(c);
    }
    else
    {
        int known = 0;
        for (int i = 0; i < frame_count; i++) known |= frames[i].frame == window_id || frames[i].native == window_id;
        /* Not a client: Wine destroys short-lived top-level windows (a
         * submenu's toolbar) while the Start menu's cascades change. */
        if (!known) return;
    }
    icon_name(name, sizeof(name), window_id, 0, "argb");
    unlink_ipc(name);
    icon_name(name, sizeof(name), window_id, 1, "argb");
    unlink_ipc(name);
    /* Hide the orphan frame before the proxy destroys its HWND, and reject
     * any activation the proxy has already queued for it. */
    for (int i = 0; i < frame_count;)
    {
        if (frames[i].frame == window_id || frames[i].native == window_id)
        {
            struct client *frame = find_client(frames[i].frame);
            if (frame) xcb_unmap_window(conn, frame->id);
            memmove(frames + i, frames + i + 1, sizeof(*frames) * (frame_count - i - 1));
            frame_count--;
        }
        else i++;
    }
    if (active == window_id)
    {
        /* Focus the next window still shown, not a minimized one (Wine
         * withdraws a minimized window that it restores, and maps it again).
         * After a dialog that is its owner, as on Windows, also when another
         * window was used more recently. */
        active = 0;
        c = find_client(owner);
        if (cloaked) cloaked_until = now_ms() + CLOAKED_FOCUS_DELAY;
        else if (c && c->kind == KIND_NORMAL && !c->hidden) focus_chosen(owner);
        else focus_visible();
    }
    if (restacks == before) restack();
    workarea();
}

/* The Windows 1.0 session (session/shells.c), whose windows are tiles; only
 * those that cannot be sized, and dialogs, are above them. */
static int windows1(void)
{
    static int windows1 = -1;
    if (windows1 < 0)
    {
        const char *version = getenv("WIN4WINE_SHELL_VERSION");
        windows1 = version && !strcmp(version, "win101");
    }
    return windows1;
}

static int fixed_size(struct client *c)
{
    const uint32_t *hints;
    xcb_get_property_reply_t *r = normal_hints(c->id, &hints);
    int result = hints && (hints[0] & P_MIN_SIZE) && (hints[0] & P_MAX_SIZE) && hints[7] && hints[5] == hints[7] &&
                 hints[6] == hints[8];
    free(r);
    return result;
}

/* Windows 8's bands from the lowest to the highest: background, apps, Start, search, edges... (Wine's user32/bands.c) */
static int band_of(xcb_window_t w)
{
    static const uint8_t order[] = {1, 12, 8, 9, 5, 10, 11, 6, 13, 7, 4, 3, 16, 14, 2};
    uint32_t *values;
    int count, band = 0;
    xcb_get_property_reply_t *r = prop32(w, A._WIN4WINE_BAND, &values, &count);
    for (int i = 0; count && i < (int)sizeof(order); i++)
        if (order[i] == values[0]) band = i;
    free(r);
    return band;
}


static void update_band(struct client *c)
{
    c->band = band_of(c->id);
}

/* The empty places next to an app and the bars between apps are unmanaged windows
 * when they are smaller than the screen. They belong over the topmost windows of
 * their band and those below it, such as the taskbar, and under the others. */
static void place_app_background(const xcb_window_t *order, int count, const xcb_window_t *topmost, int topmost_count)
{
    for (int band = BAND_DIVIDER; band > 0; band--)
    {
        uint32_t list[2] = {XCB_NONE, XCB_STACK_MODE_ABOVE};
        for (int i = 0; i < topmost_count; i++)
            if (find_client(topmost[i])->band <= band) list[0] = topmost[i];
        for (int i = count - 1; list[0] && i >= 0; i--)
            if (in_list(unmanaged, unmanaged_count, order[i]) && band_of(order[i]) == band)
                xcb_configure_window(conn, order[i], XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
    }
}

/* An unmanaged window of a higher band that was shown under the windows just raised, such as the
 * icons over the pictures of 8.1's Alt+Tab, belongs over those of its band and the lower ones,
 * or behind the one that Wine names, such as the frame around Windows 10's Start. */
static void place_in_band(const xcb_window_t *order, int count, const xcb_window_t *topmost, int topmost_count)
{
    for (int i = 0; i < count && !in_list(topmost, topmost_count, order[i]); i++)
    {
        uint32_t list[2] = {XCB_NONE, XCB_STACK_MODE_ABOVE};
        int band = in_list(unmanaged, unmanaged_count, order[i]) ? band_of(order[i]) : 0;
        if (band <= BAND_DIVIDER) continue;
        uint32_t *under;
        int named;
        xcb_get_property_reply_t *r = prop32(order[i], A._WIN4WINE_UNDER, &under, &named);
        if (named && in_list(topmost, topmost_count, under[0])) list[0] = under[0], list[1] = XCB_STACK_MODE_BELOW;
        free(r);
        for (int j = 0; j < topmost_count && list[1] == XCB_STACK_MODE_ABOVE; j++)
            if (find_client(topmost[j])->band <= band) list[0] = topmost[j];
        if (list[0])
            xcb_configure_window(conn, order[i], XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
    }
}

/* Write a list of windows on the root, unless it is what the WM wrote last:
 * every GUI thread of Wine wakes up when a property of the root is written. */
static void set_root_list(xcb_atom_t property, const uint32_t *ids, int count)
{
    static struct { xcb_atom_t property; uint32_t *ids; int count; } written[2];
    int i = 0;
    while (i < 1 && written[i].property && written[i].property != property) i++;
    if (written[i].property == property && written[i].count == count &&
        !memcmp(written[i].ids, ids, count * sizeof(*ids)))
        return;
    free(written[i].ids);
    written[i].property = property;
    written[i].count = count;
    written[i].ids = xmalloc((count + 1) * sizeof(*ids));
    memcpy(written[i].ids, ids, count * sizeof(*ids));
    set_property(root, property, XCB_ATOM_WINDOW, ids, count);
}

static void restack(void)
{
    /* Native clients remain root children. The genuine Wine nonclient frame
     * sits immediately below its native client, so Wine draws the XP caption
     * and resize borders while the native pixels cover its unused client area. */
    int before_count, raised_count = 0, topmost_count = 0, n = 0;
    restacks++;
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_NORMAL && !clients[i]->hidden) ask32(clients[i]->id, A._NET_WM_STATE);
    xcb_window_t *before = stacking(&before_count), fullscreen = XCB_NONE;
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        uint32_t *states;
        int count;
        c->topmost = c->state_fullscreen = 0;
        if (c->kind != KIND_NORMAL || c->hidden) continue;
        xcb_get_property_reply_t *r = prop32(c->id, A._NET_WM_STATE, &states, &count);
        for (int k = 0; k < count; k++)
        {
            c->topmost |= states[k] == A._NET_WM_STATE_ABOVE;
            c->state_fullscreen |= states[k] == A._NET_WM_STATE_FULLSCREEN;
        }
        free(r);
        c->topmost |= c->band > 0; /* a band's window may only be marked later */
    }
    xcb_window_t *raised = xmalloc(sizeof(*raised) * (3 * client_count + 1));
    xcb_window_t *topmost = xmalloc(sizeof(*topmost) * (client_count + 1));
    uint32_t *ids;
    /* One step for everyone else: the compositor would show the taskbar over
     * a full screen window for a moment, before that is raised again. */
    xcb_grab_server(conn);
    if (windows1())
        for (int i = 0; i < before_count; i++)
        {
            struct client *c = find_client(before[i]);
            if (!c || c->kind != KIND_NORMAL || c->hidden || (!c->owner && !fixed_size(c))) continue;
            configure_stack(c->id, XCB_STACK_MODE_ABOVE);
            raised[raised_count++] = c->id;
        }
    for (int i = 0; i < frame_count; i++)
    {
        if (find_client(frames[i].frame) && find_client(frames[i].native))
        {
            uint32_t list[2] = {frames[i].native, XCB_STACK_MODE_BELOW};
            xcb_configure_window(conn, frames[i].frame, XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE, list);
        }
    }
    /* the desktop's icons, a new wallpaper, and at the bottom the desktop itself */
    for (int behind = 1; behind <= 3; behind++)
        for (int i = 0; i < client_count; i++)
            if (clients[i]->kind == KIND_DESKTOP && clients[i]->behind == behind % 3)
                configure_stack(clients[i]->id, XCB_STACK_MODE_BELOW);
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_DOCK && !clients[i]->hidden)
        {
            configure_stack(clients[i]->id, XCB_STACK_MODE_ABOVE);
            raised[raised_count++] = clients[i]->id;
        }
    /* The active full screen window covers the taskbar, as on XP, with the
     * windows it owns (a dialog of it may be the active one); topmost
     * windows stay above it. Show Desktop's window is as large as the screen
     * but stays below the taskbar. */
    {
        struct client *c = find_client(active);
        for (int depth = 0; c && c->kind == KIND_NORMAL && !c->hidden && depth <= client_count; depth++)
        {
            if (!c->show_desktop && c->state_fullscreen)
                fullscreen = c->id;
            c = c->owner ? find_client(c->owner) : NULL;
        }
    }
    if (fullscreen)
    {
        configure_stack(fullscreen, XCB_STACK_MODE_ABOVE);
        raised[raised_count++] = fullscreen;
        for (int i = 0; i < client_count; i++)
        {
            struct client *c = clients[i];
            if (c->kind == KIND_NORMAL && !c->hidden && c->owner == fullscreen && c->id != fullscreen)
            {
                configure_stack(c->id, XCB_STACK_MODE_ABOVE);
                raised[raised_count++] = c->id;
            }
        }
    }
    /* Win32 topmost windows (EWMH above), such as XP's dimmed shut down
     * screen, cover the topmost taskbar; keep their transients above them.
     * Among themselves they keep the order they have, which is the one their
     * program asked for: the XP logo screen saver's logo is a topmost window
     * over its topmost black one. */
    for (int i = 0; i < before_count; i++)
    {
        struct client *c = find_client(before[i]);
        if (c && c->topmost)
        {
            int at = topmost_count++;
            for (; at && find_client(topmost[at - 1])->band > c->band; at--) topmost[at] = topmost[at - 1];
            topmost[at] = c->id;
        }
    }
    for (int i = 0; i < topmost_count; i++) configure_stack(topmost[i], XCB_STACK_MODE_ABOVE);
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (c->kind == KIND_NORMAL && !c->hidden && !in_list(topmost, topmost_count, c->id) &&
            in_list(topmost, topmost_count, c->owner))
        {
            configure_stack(c->id, XCB_STACK_MODE_ABOVE);
            raised[raised_count++] = c->id;
        }
    }
    for (int i = 0; i < topmost_count; i++)
        if (!in_list(raised, raised_count, topmost[i])) raised[raised_count++] = topmost[i];
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_POPUP && !clients[i]->hidden)
        {
            configure_stack(clients[i]->id, XCB_STACK_MODE_ABOVE);
            if (!in_list(raised, raised_count, clients[i]->id)) raised[raised_count++] = clients[i]->id;
        }
    keep_unmanaged_above(before, before_count, raised, raised_count);
    place_app_background(before, before_count, topmost, topmost_count);
    if (topmost_count) place_in_band(before, before_count, topmost, topmost_count);
    raise_overlays();
    keep_lock();
    xcb_ungrab_server(conn);
    free(before);
    free(raised);
    free(topmost);
    ids = xmalloc(sizeof(*ids) * (client_count + 1));
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind != KIND_PROXY) ids[n++] = clients[i]->id;
    set_root_list(A._NET_CLIENT_LIST, ids, n);
    {
        int children_count, stack_count = 0;
        xcb_window_t *children = stacking(&children_count);
        uint32_t *stack = xmalloc(sizeof(*stack) * (children_count + 1));
        for (int i = 0; i < children_count; i++)
        {
            xcb_window_t w = children[i], entry;
            if (!in_list(ids, n, w) && !is_frame(w)) continue;
            entry = is_frame(w) ? frame_native(w) : w;
            if (!in_list(stack, stack_count, entry)) stack[stack_count++] = entry;
        }
        set_root_list(A._NET_CLIENT_LIST_STACKING, stack, stack_count);
        free(stack);
        free(children);
    }
    free(ids);
}

/* Each monitor's work area in _GTK_WORKAREAS_D0 (x, y, width, height per
 * monitor), which Wine reads before _NET_WORKAREA: on Windows the taskbar
 * takes room on its own monitor only, while _NET_WORKAREA is one rectangle
 * for the whole screen (the primary monitor's taskbar cut the bottom off a
 * shorter monitor beside it). A dock's struts, or without them the edge of
 * the monitor it lies along, as for _NET_WORKAREA. */
static void monitor_workareas(int gw, int gh)
{
    const xcb_query_extension_reply_t *randr = xcb_get_extension_data(conn, &xcb_randr_id);
    xcb_randr_get_monitors_reply_t *monitors = NULL;
    uint32_t *data = NULL;
    int n = 0;
    area_count = area_primary = 0;
    if (randr && randr->present)
        monitors = xcb_randr_get_monitors_reply(conn, xcb_randr_get_monitors(conn, root, 1), NULL);
    if (!monitors || !(data = calloc(xcb_randr_get_monitors_monitors_length(monitors) * 4 + 4, sizeof(*data))))
    {
        free(monitors);
        xcb_delete_property(conn, root, A._GTK_WORKAREAS_D0);
        return;
    }
    for (xcb_randr_monitor_info_iterator_t it = xcb_randr_get_monitors_monitors_iterator(monitors); it.rem;
         xcb_randr_monitor_info_next(&it))
    {
        const xcb_randr_monitor_info_t *m = it.data;
        int mx = m->x, my = m->y, mw = m->width, mh = m->height;
        int left = 0, top = 0, right = 0, bottom = 0;
        for (int i = 0; i < client_count; i++)
        {
            struct client *c = clients[i];
            uint32_t *strut;
            int count, band[4][4], bands = 0;
            if (!takes_room(c)) continue;
            xcb_get_property_reply_t *r = prop32(c->id, A._NET_WM_STRUT_PARTIAL, &strut, &count);
            if (count < 12)
            {
                free(r);
                r = prop32(c->id, A._NET_WM_STRUT, &strut, &count);
                if (count >= 4) count = 4;
            }
            if (count >= 4)
            {
                /* the bands the struts reserve: left, right, top, bottom */
                int full = count < 12;
                int span[4][2] = {{full ? 0 : (int)strut[4], full ? gh : (int)strut[5] + 1},
                                  {full ? 0 : (int)strut[6], full ? gh : (int)strut[7] + 1},
                                  {full ? 0 : (int)strut[8], full ? gw : (int)strut[9] + 1},
                                  {full ? 0 : (int)strut[10], full ? gw : (int)strut[11] + 1}};
                int rects[4][4] = {{0, span[0][0], (int)strut[0], span[0][1]},
                                   {gw - (int)strut[1], span[1][0], gw, span[1][1]},
                                   {span[2][0], 0, span[2][1], (int)strut[2]},
                                   {span[3][0], gh - (int)strut[3], span[3][1], gh}};
                for (int k = 0; k < 4; k++)
                    if ((int)strut[k] > 0)
                        memcpy(band[bands++], rects[k], sizeof(rects[k]));
            }
            else
            {
                int x = c->geometry[0], y = c->geometry[1], width = c->geometry[2], height = c->geometry[3];
                int rect[4] = {x, y, x + width, y + height};
                /* Windows 2000's taskbar reaches 2 pixels over the edges of its monitor, onto the next one */
                if (x + width / 2 >= mx && x + width / 2 < mx + mw && y + height / 2 >= my && y + height / 2 < my + mh)
                    memcpy(band[bands++], rect, sizeof(rect));
            }
            free(r);
            for (int k = 0; k < bands; k++)
            {
                int x0 = band[k][0] > mx ? band[k][0] : mx, y0 = band[k][1] > my ? band[k][1] : my;
                int x1 = band[k][2] < mx + mw ? band[k][2] : mx + mw, y1 = band[k][3] < my + mh ? band[k][3] : my + mh;
                if (x0 >= x1 || y0 >= y1) continue;
                if (x1 - x0 >= mw / 2)
                {
                    if (y0 - my >= mh / 2) bottom = bottom > my + mh - y0 ? bottom : my + mh - y0;
                    else top = top > y1 - my ? top : y1 - my;
                }
                else if (x0 - mx >= mw / 2) right = right > mx + mw - x0 ? right : mx + mw - x0;
                else left = left > x1 - mx ? left : x1 - mx;
            }
        }
        data[n++] = mx + left;
        data[n++] = my + top;
        data[n++] = mw - left - right > 1 ? mw - left - right : 1;
        data[n++] = mh - top - bottom > 1 ? mh - top - bottom : 1;
        if (area_count < MONITORS)
        {
            int rect[4] = {mx, my, mw, mh};
            memcpy(area_monitors[area_count], rect, sizeof(rect));
            for (int k = 0; k < 4; k++) area_of[area_count][k] = (int)data[n - 4 + k];
            if (m->primary) area_primary = area_count;
            area_count++;
        }
    }
    free(monitors);
    {
        uint32_t *values;
        int count, same;
        xcb_get_property_reply_t *r = prop32(root, A._GTK_WORKAREAS_D0, &values, &count);
        same = count == n && !memcmp(values, data, n * sizeof(*data));
        free(r);
        if (!same)
        {
            if (n) set_property(root, A._GTK_WORKAREAS_D0, XCB_ATOM_CARDINAL, data, n);
            else xcb_delete_property(conn, root, A._GTK_WORKAREAS_D0);
        }
    }
    free(data);
}

static void workarea(void)
{
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_DOCK && !clients[i]->hidden) ask32(clients[i]->id, A._NET_WM_STRUT_PARTIAL);
    ask32(root, A._NET_WORKAREA);
    xcb_get_geometry_reply_t *g = get_geometry(root);
    int left = 0, top = 0, right = 0, bottom = 0, gw, gh;
    if (!g) return;
    gw = g->width;
    gh = g->height;
    free(g);
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        uint32_t *strut;
        int count;
        if (!takes_room(c)) continue;
        xcb_get_property_reply_t *r = prop32(c->id, A._NET_WM_STRUT_PARTIAL, &strut, &count);
        if (!count)
        {
            free(r);
            r = prop32(c->id, A._NET_WM_STRUT, &strut, &count);
        }
        if (count >= 4)
        {
            left = left > (int)strut[0] ? left : (int)strut[0];
            right = right > (int)strut[1] ? right : (int)strut[1];
            top = top > (int)strut[2] ? top : (int)strut[2];
            bottom = bottom > (int)strut[3] ? bottom : (int)strut[3];
        }
        else
        {
            int x = c->geometry[0], y = c->geometry[1], width = c->geometry[2], height = c->geometry[3];
            /* (on a monitor that does not reach the screen's edge it takes nothing of the others) */
            if (width >= height)
            {
                if (y + height >= gh) bottom = bottom > gh - y ? bottom : gh - y;
                else if (y <= 0) top = top > y + height ? top : y + height;
            }
            else if (x + width >= gw) right = right > gw - x ? right : gw - x;
            else if (x <= 0) left = left > x + width ? left : x + width;
        }
        free(r);
    }
    area[0] = left;
    area[1] = top;
    area[2] = gw - left - right > 1 ? gw - left - right : 1;
    area[3] = gh - top - bottom > 1 ? gh - top - bottom : 1;
    area_known = 1;
    {
        uint32_t *values;
        int count, same;
        xcb_get_property_reply_t *r = prop32(root, A._NET_WORKAREA, &values, &count);
        same = count == 4;
        for (int i = 0; same && i < 4; i++) same = (int)values[i] == area[i];
        free(r);
        if (!same)
        {
            uint32_t data[4] = {area[0], area[1], area[2], area[3]};
            set_property(root, A._NET_WORKAREA, XCB_ATOM_CARDINAL, data, 4);
        }
    }
    monitor_workareas(gw, gh);
}

/* WM_NORMAL_HINTS as python-xlib reads them (exactly 18 values), or NULL */
static xcb_get_property_reply_t *normal_hints(xcb_window_t w, const uint32_t **hints)
{
    xcb_get_property_reply_t *r = get_property(w, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 100);
    if (r && r->format == 32 && xcb_get_property_value_length(r) == 18 * 4)
    {
        *hints = xcb_get_property_value(r);
        return r;
    }
    free(r);
    *hints = NULL;
    return NULL;
}

static int positioned(struct client *c)
{
    const uint32_t *hints;
    xcb_get_property_reply_t *r = normal_hints(c->id, &hints);
    int result;
    if (!hints || !(hints[0] & (US_POSITION | P_POSITION))) result = 0;
    else result = (hints[0] & US_POSITION) || c->geometry[0] || c->geometry[1];
    free(r);
    return result;
}

static int max3(int a, int b, int c)
{
    int m = a > b ? a : b;
    return m > c ? m : c;
}

/* The client's size, shrunk to fit the work area with its frame (not below its minimum size). */
static void fit(struct client *c, int frame_width, int frame_height, int *width, int *height)
{
    const uint32_t *hints;
    xcb_get_property_reply_t *r = normal_hints(c->id, &hints);
    int min_width = 1, min_height = 1, w, h, area[4];
    if (hints && hints[0] & P_MIN_SIZE) min_width = (int32_t)hints[5], min_height = (int32_t)hints[6];
    free(r);
    area_at(positioned(c) ? c->geometry : NULL, area);
    w = max3(area[2] - frame_width, min_width, 1);
    h = max3(area[3] - frame_height, min_height, 1);
    *width = c->geometry[2] < w ? c->geometry[2] : w;
    *height = c->geometry[3] < h ? c->geometry[3] : h;
}

/* Next XP default-window slot, as native client coordinates.
 *
 * XP steps 22px right (96 DPI, scaled here by the frame width) and
 * SM_CYSIZE + SM_CYFRAME down, which is the caption extent minus one,
 * and restarts after a quarter of the work area. */
static void cascade(int left, int top, int *out_x, int *out_y)
{
    /* A window without decorations takes the last frame's steps (XP's at
     * first): its own borders, all 0, would leave it on the window before. */
    static int steps[2] = {4, 30};
    if (top > 1)
    {
        steps[0] = left;
        steps[1] = top;
    }
    int area[4];
    area_at(NULL, area);
    int x = area[0], y = area[1], width = area[2], height = area[3];
    /* Python's round(22 * max(left, 1) / 4): halves to even */
    int numerator = 22 * (steps[0] > 1 ? steps[0] : 1), step_x = numerator / 4, rest = numerator % 4;
    if (rest * 2 > 4 || (rest * 2 == 4 && step_x % 2)) step_x++;
    if (step_x < 1) step_x = 1;
    int step_y = steps[1] - 1 > 1 ? steps[1] - 1 : 1;
    int slot = cascade_slot + 1;
    if (slot * step_x > width / 4 || slot * step_y > height / 4) slot = 1;
    cascade_slot = slot;
    *out_x = x + slot * step_x + left;
    *out_y = y + slot * step_y + top;
}

/* Manage W, a window that is mapped or asks to be, or (ICONIC) one that a WM
 * before this one minimized: it stays hidden until the taskbar restores it. */
static void manage_window(xcb_window_t w, int iconic)
{
    struct client *client = find_client(w);
    int known = client != NULL;
    xcb_get_window_attributes_cookie_t attributes_cookie = xcb_get_window_attributes(conn, w);
    xcb_get_geometry_cookie_t geometry_cookie = {0};
    if (!known) geometry_cookie = xcb_get_geometry(conn, w);
    xcb_get_window_attributes_reply_t *attributes = REPLY(get_window_attributes, attributes_cookie);
    xcb_get_geometry_reply_t *g = known ? NULL : REPLY(get_geometry, geometry_cookie);
    if (!attributes)
    {
        free(g);
        return;
    }
    if (attributes->override_redirect || w == support)
    {
        if (attributes->override_redirect) unmanaged_add(w);
        free(attributes);
        free(g);
        xcb_map_window(conn, w);
        return;
    }
    free(attributes);
    if (!known)
    {
        uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_FOCUS_CHANGE;
        if (!g) return;
        /* First: what changes after the questions below is notified. */
        xcb_change_window_attributes(conn, w, XCB_CW_EVENT_MASK, &mask);
        ask_property(w, A._WIN4WINE_CLASS, XCB_GET_PROPERTY_TYPE_ANY, 1 << 16);
        ask_property(w, A._WIN4WINE_HWND, XCB_GET_PROPERTY_TYPE_ANY, 1 << 16);
        ask_property(w, A._NET_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY, 1 << 20);
        ask_property(w, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 1 << 16);
        ask_property(w, XCB_ATOM_WM_TRANSIENT_FOR, XCB_ATOM_WINDOW, 1);
        ask32(w, A._NET_WM_WINDOW_TYPE);
        ask32(w, A._MOTIF_WM_HINTS);
        ask_property(w, XCB_ATOM_WM_NORMAL_HINTS, XCB_ATOM_WM_SIZE_HINTS, 100);
        ask32(w, A._NET_WM_STATE);
        ask32(w, A._NET_WM_USER_TIME);
        ask32(w, A.WM_PROTOCOLS);
        client = xmalloc(sizeof(*client));
        memset(client, 0, sizeof(*client));
        client->id = w;
        update_kind(client);
        client->icon_dirty = 1;
        client->geometry[0] = g->x;
        client->geometry[1] = g->y;
        client->geometry[2] = g->width;
        client->geometry[3] = g->height;
        client->geometry[4] = g->border_width;
        free(g);
        GROW(clients, client_count, client_capacity);
        clients[client_count++] = client;
        /* Left and right clicks activate a window, as on XP (a right click
         * on the desktop opens its menu, which then needs the keyboard). */
        for (uint8_t button = 1; button <= 3; button += 2)
            xcb_grab_button(conn, 1, w, XCB_EVENT_MASK_BUTTON_PRESS, XCB_GRAB_MODE_SYNC, XCB_GRAB_MODE_ASYNC,
                            XCB_NONE, XCB_NONE, button, 0);
        refresh(client, 0);
    }
    else update_kind(client);
    update_band(client);
    update_redirect(client);
    if (client->kind == KIND_PROXY)
    {
        if (!is_frame(w)) xcb_unmap_window(conn, w);
        else if (client->frame_state)
        {
            /* Wine maps a frame again after withdrawing it (below). From
             * Iconic the frame was restored in Win32 (the taskbar and
             * Alt+Tab restore the frame itself): its client comes back with
             * it, as a frame minimized in Win32 takes its client along, at
             * its place in the stacking. Wine activates the frame when it
             * is to be active (the taskbar, the window that was active
             * before Show Desktop); focused here, every client that Show
             * Desktop restored was raised and activated. */
            struct client *native = find_client(frame_native(w));
            client->frame_withdrawn = 0;
            if (client->frame_state == 3 && !is_echo(&client->restore_echo) && native && native->hidden)
                unhide(native);
            if (native) client->frame_state = native->hidden ? 3 : 1;
            if (client->frame_state == 1) xcb_map_window(conn, w);
            frame_state(client, client->frame_state, 1);
        }
        return;
    }
    if (iconic)
    {
        if (client->kind != KIND_NORMAL)
        {
            /* Only a normal window is minimized; anything else is left alone. */
            unmanage(w);
            return;
        }
        client->hidden = 1;
        set_wm_state(w, 3);
        edit_net_wm_state(w, NULL, 0, &A._NET_WM_STATE_HIDDEN, 1);
        restack();
        workarea();
        return;
    }
    client->hidden = 0;
    if (client->kind == KIND_NORMAL && client->owner && !client->hwnd && !client->placed)
    {
        /* An owned Linux window has no frame; keep it inside the work area
         * (GTK's file chooser asks for a fixed size, larger than small screens),
         * centred on its owner unless it placed itself (GTK 4 does not). */
        int x = client->geometry[0], y = client->geometry[1], width, height;
        struct client *owner = find_client(client->owner);
        client->placed = 1;
        fit(client, 0, 0, &width, &height);
        if (owner && !positioned(client))
        {
            x = owner->geometry[0] + (owner->geometry[2] - width) / 2;
            y = owner->geometry[1] + (owner->geometry[3] - height) / 2;
            /* Python's // floors */
            if ((owner->geometry[2] - width) % 2 && owner->geometry[2] - width < 0) x--;
            if ((owner->geometry[3] - height) % 2 && owner->geometry[3] - height < 0) y--;
        }
        int place[4] = {x, y, width, height}, area[4];
        area_at(place, area);
        int high_x = area[0] + area[2] - width, high_y = area[1] + area[3] - height;
        x = x < high_x ? x : high_x;
        y = y < high_y ? y : high_y;
        x = x > area[0] ? x : area[0];
        y = y > area[1] ? y : area[1];
        if (x != client->geometry[0] || y != client->geometry[1] || width != client->geometry[2] ||
            height != client->geometry[3])
            configure_rect(client, x, y, width, height);
    }
    if (client->hwnd)
    {
        struct client *hung = ghost_target(client->hwnd);
        if (hung && hung != client && (!hung->ghost || hung->ghost == w))
        {
            if (!hung->ghost) begin_ghost(client, hung);
            else focus(w); /* restored */
            restack();
            workarea();
            return;
        }
    }
    /* Mapped in full screen (mpv --fs, SDL games); kept again when it is mapped after a withdrawal */
    if (has_atom(w, A._NET_WM_STATE, A._NET_WM_STATE_FULLSCREEN)) set_fullscreen(client, 1);
    set_wm_state(w, 1);
    xcb_grab_server(conn); /* it appears at its place: restack() ends the grab */
    xcb_map_window(conn, w);
    unsigned int before = restacks;
    if (client->kind == KIND_POPUP || (client->kind == KIND_NORMAL && !shown_without_focus(client))) focus(w);
    if (restacks == before) restack();
    workarea();
}

static void manage(xcb_window_t w)
{
    manage_window(w, 0);
}

/* A Linux window that the WM before this one fitted into its frame (it set
 * _NET_FRAME_EXTENTS): already placed, not cascaded again by sync_frames. */
static void adopt_framed(xcb_window_t w)
{
    struct client *c = find_client(w);
    uint32_t *values;
    int count;
    xcb_get_property_reply_t *r;
    if (!c || c->kind != KIND_NORMAL || c->hwnd) return;
    r = prop32(w, A._NET_FRAME_EXTENTS, &values, &count);
    if (count >= 4)
    {
        c->framed = 1;
        c->placed = 1;
        for (int i = 0; i < 4; i++) c->extents[i] = (int)values[i];
        c->has_extents = 1;
    }
    free(r);
}

/* Whether W's WM_STATE is IconicState (a WM minimized it). */
static int is_iconic(xcb_window_t w)
{
    uint32_t *values;
    int count, iconic;
    xcb_get_property_reply_t *r = prop32(w, A.WM_STATE, &values, &count);
    iconic = count >= 1 && values[0] == 3;
    free(r);
    return iconic;
}

static void maximize(xcb_window_t w, int restore)
{
    struct client *c = find_client(w);
    xcb_atom_t atoms[2] = {A._NET_WM_STATE_MAXIMIZED_VERT, A._NET_WM_STATE_MAXIMIZED_HORZ};
    int x, y, width, height;
    if (!c) return;
    if (c->hwnd)
    {
        /* Wine's owner thread supplies its computed outer rectangle. Only
         * acknowledge EWMH state here; resizing it races restore placement. */
        edit_net_wm_state(w, atoms, 2, atoms, restore ? 0 : 2);
        focus(w);
        return;
    }
    if (c->fullscreen)
    {
        /* Maximized or restored under full screen: the rectangle it leaves
         * full screen for changes (sync_frames fits it to the maximized
         * frame), and the client keeps covering the screen. */
        if (!restore && !c->has_restore)
        {
            memcpy(c->restore, c->fullscreen_restore, sizeof(c->restore));
            c->has_restore = 1;
        }
        else if (restore && c->has_restore)
        {
            memcpy(c->fullscreen_restore, c->restore, sizeof(c->restore));
            c->has_restore = 0;
        }
        edit_net_wm_state(w, atoms, 2, atoms, restore ? 0 : 2);
        focus(w);
        return;
    }
    if (restore && c->has_restore)
    {
        x = c->restore[0], y = c->restore[1], width = c->restore[2], height = c->restore[3];
        c->has_restore = 0;
    }
    else if (!restore)
    {
        xcb_window_t frame_id = native_frame(w);
        struct client *frame = frame_id ? find_client(frame_id) : NULL;
        if (!c->has_restore)
        {
            memcpy(c->restore, c->geometry, sizeof(c->restore));
            c->has_restore = 1;
        }
        int area[4];
        area_for(c, area);
        x = area[0], y = area[1], width = area[2], height = area[3];
        if (frame && c->has_extents)
        {
            /* The proxy maximizes the frame (geometry.tsv says so) and
             * sync_frames fits the client into it once frames.tsv has its
             * maximized borders. Moving the client here first, to a guess
             * from the restored frame, resized the frame twice more. */
            edit_net_wm_state(w, NULL, 0, atoms, 2);
            focus(w);
            return;
        }
        /* Fit the complete Wine border inside the work area, using its
         * measured extents rather than assuming classic or Luna metrics. */
        if (frame)
        {
            xcb_get_geometry_reply_t *outer = get_geometry(frame->id);
            if (!outer) return;
            int left = c->geometry[0] - outer->x, top = c->geometry[1] - outer->y;
            width -= outer->width - c->geometry[2];
            height -= outer->height - c->geometry[3];
            x += left;
            y += top;
            free(outer);
        }
    }
    else
    {
        focus(w);
        return;
    }
    configure_rect(c, x, y, width > 1 ? width : 1, height > 1 ? height : 1);
    edit_net_wm_state(w, atoms, 2, atoms, restore ? 0 : 2);
    focus(w);
}

/* ---- The bridge's files ------------------------------------------------- */

static int bridge_alive(void)
{
    /* The proxy holds a byte-range lock on proxy.lock while it runs;
     * wineserver backs it with a POSIX lock and drops it at process exit. */
    char path[PATH_MAX];
    struct flock lock = {.l_type = F_WRLCK, .l_whence = SEEK_SET, .l_start = 0, .l_len = 1};
    int fd, alive;
    ipc_path(path, sizeof(path), "proxy.lock");
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    alive = fcntl(fd, F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK;
    close(fd);
    return alive;
}

static void write_switch(char state)
{
    char text[64];
    int n = snprintf(text, sizeof(text), "%d %d %c\n", switch_session, switch_value, state);
    write_ipc("switch.tmp", "switch.tsv", text, n);
}

static void write_shell_keys(const char *kind, const int *keys, int count)
{
    struct text t = {0};
    text_printf(&t, "%d %s", ++shell_keys, kind);
    for (int i = 0; i < count; i++) text_printf(&t, " %x", keys[i]);
    text_add(&t, "\n", 1);
    write_ipc("shellkeys.tmp", "shellkeys.tsv", t.data, t.length);
    free(t.data);
}

/* How many keys of the combination were pressed or released, and the last of them */
static int app_combo_keys;
static void write_app_keys(void)
{
    int keys[ARRAY_SIZE(shell_combo) + 1] = {app_combo_keys};
    memcpy(keys + 1, shell_combo, shell_combo_count * sizeof(*shell_combo));
    write_shell_keys("app", keys, shell_combo_count + 1);
}

static void cycle(int reverse)
{
    int count = 0, index = -1;
    xcb_window_t *ids = xmalloc(sizeof(*ids) * (client_count + 1));
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_NORMAL)
        {
            if (clients[i]->id == active) index = count;
            ids[count++] = clients[i]->id;
        }
    if (!count) set_active(0);
    else focus(ids[(((index + (reverse ? -1 : 1)) % count) + count) % count]);
    free(ids);
}

static void end_switch(char state)
{
    write_switch(state);
    xcb_ungrab_keyboard(conn, XCB_CURRENT_TIME);
    switching = 0;
}

/* Alt+Tab: XP's switch window, drawn by the Win32 bridge.
 *
 * The keyboard stays grabbed while Alt is held; Tab and Shift+Tab move
 * the selection, Escape cancels and releasing Alt switches. Without the
 * bridge, cycle through the clients directly. */
static void switch_key(int reverse)
{
    xcb_grab_keyboard_reply_t *grab;
    xcb_query_keymap_reply_t *keys;
    int alt_down = 0;
    if (!bridge_alive())
    {
        cycle(reverse);
        return;
    }
    grab = REPLY(grab_keyboard, xcb_grab_keyboard(conn, 1, root, XCB_CURRENT_TIME, XCB_GRAB_MODE_ASYNC,
                                                  XCB_GRAB_MODE_ASYNC));
    if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS)
    {
        free(grab);
        cycle(reverse);
        return;
    }
    free(grab);
    switch_session++;
    switching = 1;
    switch_value = reverse ? -1 : 1;
    write_switch('o');
    /* Alt may already be up when the grab starts; its release is then lost. */
    keys = REPLY(query_keymap, xcb_query_keymap(conn));
    if (keys)
    {
        for (int i = 0; i < alt_count; i++)
            alt_down |= keys->keys[alt_codes[i] / 8] >> (alt_codes[i] % 8) & 1;
        free(keys);
    }
    if (!alt_down) end_switch('c');
}

static void switch_event(uint8_t type, xcb_keycode_t detail, uint16_t state)
{
    if (type == XCB_KEY_PRESS && detail == tab_code)
    {
        switch_value += state & XCB_MOD_MASK_SHIFT ? -1 : 1;
        write_switch('o');
    }
    else if (type == XCB_KEY_PRESS && detail == escape_code) end_switch('x');
    else if (type == XCB_KEY_RELEASE && is_alt(detail)) end_switch('c');
}

/* Win+L, which XP's Explorer leaves to Windows itself: ask the session to
 * lock the screen (session/screen.c). */
static int is_lock_key(xcb_keycode_t detail, uint16_t state)
{
    return detail == l_code && l_code &&
           !(state & (XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1));
}

static void request_lock(void)
{
    write_ipc("lock-request.tmp", "lock-request", "lock\n", 5);
}

static int keysym_vk(xcb_keysym_t keysym)
{
    for (size_t i = 0; i < ARRAY_SIZE(virtual_keys); i++)
        if (virtual_keys[i].keysym == keysym) return virtual_keys[i].vk;
    if (keysym >= XK_a && keysym <= XK_z) return keysym - 32;
    if (keysym >= XK_0 && keysym <= XK_9) return keysym;
    if (keysym >= XK_F1 && keysym <= XK_F24) return 0x70 + keysym - XK_F1;
    return -1;
}

static void add_app_key(int code)
{
    if (shell_combo_count == ARRAY_SIZE(shell_combo))
    {
        memmove(shell_combo, shell_combo + 1, (shell_combo_count - 1) * sizeof(*shell_combo));
        shell_combo_count--;
    }
    shell_combo[shell_combo_count++] = code;
    app_combo_keys++;
    write_app_keys();
}

/* A key while the Windows key is held over an app: the proxy finds all of the
 * combination so far in the file, those released with 0x100. */
static void app_combo_event(uint8_t type, xcb_keycode_t detail)
{
    static const struct { uint32_t keysym; int vk; } others[] = {
        {0xffe1, 0xa0}, {0xffe2, 0xa1}, {0xffe3, 0xa2}, {0xffe4, 0xa3}, {0xffe9, 0xa4}, {0xffea, 0xa5}, /* modifiers */
        {0xff50, 0x24}, {0xff57, 0x23}, {0xff55, 0x21}, {0xff56, 0x22}, /* Home, End, Page Up, Page Down */
        {'.', 0xbe}, {',', 0xbc}, {'=', 0xbb}, {'-', 0xbd}, {0xffab, 0x6b}, {0xffad, 0x6d},
    };
    xcb_keysym_t keysym = keycode_to_keysym(detail, 0);
    int vk = is_super(detail) ? 0x5b : keysym_vk(keysym);
    for (size_t i = 0; i < ARRAY_SIZE(others) && vk < 0; i++)
        if (others[i].keysym == keysym) vk = others[i].vk;
    /* a key without a number here, too: the Windows key wasn't pressed alone */
    add_app_key((vk < 0 ? 0xff : vk) | (type == XCB_KEY_RELEASE ? 0x100 : 0));
}

/* A Windows key or Ctrl+Esc press, frozen by the WM's synchronous grab.
 *
 * Under a native client, Wine has none of these keys, and a window that
 * Wine has yet to activate would lose them. The WM keeps the keyboard
 * until the Windows key is up (the grab of a key lasts until its release),
 * then the proxy enters the same keys into Wine with SendInput: XP's
 * hotkeys (Win+R, Win+E, ...) and Wine's Start menu keys work as for a
 * Win32 window, with the foreground's right to open the Start menu.
 * Otherwise the key goes on as is. */
static void shell_key(xcb_key_press_event_t *e)
{
    uint8_t mode = XCB_ALLOW_REPLAY_KEYBOARD;
    if (switching)
    {
        /* The switcher's own grab delivers it; Esc there closes the switcher. */
        xcb_allow_events(conn, XCB_ALLOW_ASYNC_KEYBOARD, e->time);
        switch_event(XCB_KEY_PRESS, e->detail, e->state);
        return;
    }
    /* Program Manager has no Start menu keys in Wine: always the Task List */
    if (native_focus() || (program_manager_shell() && e->detail == escape_code))
    {
        mode = XCB_ALLOW_ASYNC_KEYBOARD;
        if (e->detail == escape_code) write_shell_keys("ctrl-escape", NULL, 0);
        else
        {
            shell_combo_active = 1;
            shell_combo_count = 0;
            shell_combo_locks = 0;
        }
    }
    else if (is_super(e->detail) && app_focus())
    {
        /* An app may be busy for seconds, as while it starts: Windows doesn't
         * leave this key to it. The proxy gets each key as it comes. */
        mode = XCB_ALLOW_ASYNC_KEYBOARD;
        shell_combo_active = 2;
        shell_combo_count = 0;
        shell_combo_locks = 0;
        app_combo_event(XCB_KEY_PRESS, e->detail);
    }
    xcb_allow_events(conn, mode, e->time);
}

/* One of window_keys. While the frame has its menu open or is moved with the
 * keyboard, it has the X focus; the proxy gives it back afterwards. */
static int window_key(xcb_key_press_event_t *e)
{
    for (size_t i = 0; i < ARRAY_SIZE(window_keys); i++)
    {
        xcb_window_t frame;
        if (!window_keys[i].code || window_keys[i].code != e->detail || !(e->state & XCB_MOD_MASK_1)) continue;
        if (switching || !native_focus() || !(frame = native_frame(active)))
            xcb_allow_events(conn, XCB_ALLOW_REPLAY_KEYBOARD, e->time);
        else
        {
            xcb_allow_events(conn, XCB_ALLOW_ASYNC_KEYBOARD, e->time);
            if (window_keys[i].keyboard) xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, frame, XCB_CURRENT_TIME);
            write_shell_keys("window", (int[]){window_keys[i].command, window_keys[i].keyboard}, 2);
        }
        return 1;
    }
    return 0;
}

/* A window that draws its own title bar (Electron's, GTK's) asks the WM to
 * move or size it, with the button held on it. Its frame in Wine does that,
 * with Windows' own loop, as if its caption or border had been pressed:
 * snapping, restoring a maximized window and the rest are the same then.
 * The button may be released before Wine has the pointer, which would leave
 * the window stuck to it: the WM looks until it is up. */
#define DRAG_CHECK 100 /* ms */
#define SC_SIZE 0xf000
#define SC_MOVE 0xf010
static int64_t drag_check; /* when to look next, or 0 */

static int button_held(void)
{
    xcb_query_pointer_reply_t *pointer = REPLY(query_pointer, xcb_query_pointer(conn, root));
    int held = pointer && pointer->mask & XCB_BUTTON_MASK_1;
    free(pointer);
    return held;
}

static void move_resize(struct client *c, uint32_t direction)
{
    /* top left, top, top right, right, bottom right, bottom, bottom left, left: as WMSZ_ */
    static const int edges[] = {4, 3, 5, 2, 8, 6, 7, 1};
    enum { MOVE = 8, SIZE_KEYBOARD, MOVE_KEYBOARD, CANCEL };
    xcb_window_t frame;

    if (direction == CANCEL)
    {
        if (drag_check) drag_check = now_ms();
        return;
    }
    if (!c || c->kind != KIND_NORMAL || c->fullscreen || !(frame = native_frame(c->id))) return;
    if (direction == SIZE_KEYBOARD || direction == MOVE_KEYBOARD)
    {
        if (c->id != active) return;
        xcb_set_input_focus(conn, REVERT_TO_POINTER_ROOT, frame, XCB_CURRENT_TIME);
        write_shell_keys("window", (int[]){direction == MOVE_KEYBOARD ? SC_MOVE : SC_SIZE, 1}, 2);
    }
    else if (direction <= MOVE && button_held())
    {
        write_shell_keys("drag", (int[]){c->id, direction == MOVE ? SC_MOVE | 2 : SC_SIZE | edges[direction]}, 2);
        drag_check = now_ms() + DRAG_CHECK;
    }
}

/* How long poll() may wait, given WAIT for other reasons. */
static int check_drag(int wait)
{
    int64_t now;

    if (!drag_check) return wait;
    if ((now = now_ms()) >= drag_check)
    {
        if (!button_held())
        {
            write_shell_keys("drag-end", NULL, 0);
            drag_check = 0;
            return wait;
        }
        drag_check = now + DRAG_CHECK;
    }
    return wait < 0 || wait > drag_check - now ? drag_check - now : wait;
}

/* A key while the WM holds the keyboard for the Windows key. With Shift
 * (Win+Shift+arrows) it is marked so for the proxy. */
#define SHELL_KEY_SHIFT 0x100
static void shell_combo_event(uint8_t type, xcb_keycode_t detail, uint16_t state)
{
    if (type == XCB_KEY_PRESS && is_lock_key(detail, state))
    {
        shell_combo_locks = 1;
        if (shell_combo_active == 2) add_app_key(0xff);
        request_lock();
    }
    else if (shell_combo_active == 2)
    {
        app_combo_event(type, detail);
        if (type == XCB_KEY_RELEASE && is_super(detail)) shell_combo_active = 0;
    }
    else if (type == XCB_KEY_PRESS && detail == tab_code)
    {
        /* Win+Tab lasts for as long as the Windows key is held: from here on
         * the keys go to Windows as they come, after those until now. */
        int keys[ARRAY_SIZE(shell_combo)], count = shell_combo_count;
        memcpy(keys, shell_combo, count * sizeof(*keys));
        shell_combo_active = 2;
        shell_combo_count = 0;
        add_app_key(0x5b);
        for (int i = 0; i < count; i++)
        {
            if (keys[i] & SHELL_KEY_SHIFT) add_app_key(0xa0);
            add_app_key(keys[i] & 0xff);
            add_app_key((keys[i] & 0xff) | 0x100);
            if (keys[i] & SHELL_KEY_SHIFT) add_app_key(0xa0 | 0x100);
        }
        if (state & XCB_MOD_MASK_SHIFT) add_app_key(0xa0);
        if (state & XCB_MOD_MASK_CONTROL) add_app_key(0xa2);
        app_combo_event(type, detail);
    }
    else if (type == XCB_KEY_PRESS && !is_super(detail))
    {
        int vk = keysym_vk(keycode_to_keysym(detail, 0));
        if (vk >= 0 && state & XCB_MOD_MASK_SHIFT) vk |= SHELL_KEY_SHIFT;
        if (vk >= 0 && shell_combo_count < (int)ARRAY_SIZE(shell_combo)) shell_combo[shell_combo_count++] = vk;
    }
    else if (type == XCB_KEY_RELEASE && is_super(detail))
    {
        /* After Win+L the Windows key alone would open the Start menu. */
        if (!shell_combo_locks) write_shell_keys("windows", shell_combo, shell_combo_count);
        shell_combo_active = 0;
    }
}

/* Run a volume key's command; held keys repeat it. */
static void volume_key(const char *script)
{
    pid_t pid = fork();
    if (pid < 0)
    {
        printf("volume key: %s\n", strerror(errno));
        fflush(stdout);
        return;
    }
    if (!pid)
    {
        int null = open("/dev/null", O_RDWR);
        signal(SIGCHLD, SIG_DFL); /* the WM ignores it; the script's shell must not */
        setsid();
        if (null >= 0)
        {
            dup2(null, 0);
            dup2(null, 1);
            dup2(null, 2);
        }
        execl("/bin/sh", "sh", "-c", script, (char *)NULL);
        _exit(127);
    }
}

/* Change the panel's brightness; a held key repeats it. */
static void brightness_key(const char *argument)
{
    static char program[PATH_MAX];
    if (!program[0])
    {
        ssize_t n = readlink("/proc/self/exe", program, sizeof(program) - 32);
        char *slash = n > 0 ? memrchr(program, '/', n) : NULL;
        if (!slash)
        {
            program[0] = 0;
            return;
        }
        strcpy(slash + 1, "brightness");
    }
    pid_t pid = fork();
    if (pid) return;
    signal(SIGCHLD, SIG_DFL);
    setsid();
    execl(program, program, argument, (char *)NULL);
    _exit(127);
}

/* Print Screen copies the screen to the clipboard, and Alt+Print Screen the
 * active window (a Linux window with its frame), as Windows does: the program
 * "screenshot" beside this one (session/screenshot.c) takes the picture and
 * owns the clipboard. */
static void print_screen(int window)
{
    static char program[PATH_MAX];
    char id[32] = "";
    if (!program[0])
    {
        ssize_t n = readlink("/proc/self/exe", program, sizeof(program) - 32);
        char *slash = n > 0 ? memrchr(program, '/', n) : NULL;
        if (!slash) return;
        strcpy(slash + 1, "screenshot");
    }
    if (window && active)
    {
        xcb_window_t target = active;
        for (int i = 0; i < frame_count; i++)
            if (frames[i].native == active) target = frames[i].frame;
        snprintf(id, sizeof(id), "0x%x", target);
    }
    pid_t pid = fork();
    if (pid < 0) return;
    if (!pid)
    {
        signal(SIGCHLD, SIG_DFL);
        setsid();
        if (id[0]) execl(program, program, "--window", id, (char *)NULL);
        else execl(program, program, (char *)NULL);
        _exit(127);
    }
}

/* Windows 2000's Ctrl+Alt+Del: its "Windows Security" dialog
 * (greeter/win2k-security.c, beside this program), one at a time, in the
 * Windows 2000 shell's session; Windows Vista's and later's screen with the
 * same choices (greeter/w7-security.c); elsewhere Task Manager. The dialog
 * locks, logs off, shuts down and opens Task Manager through the IPC
 * directory itself. Returns 0 when there is no such dialog. */
static time_t started;

static int security_dialog(void)
{
    static pid_t running;
    static char program[PATH_MAX];
    const char *shell = getenv("WIN4WINE_SHELL");
    const int later = shell && (!strcmp(shell, "win7") || !strcmp(shell, "vista"));
    if (!shell || (!later && strcmp(shell, "win2k"))) return 0;
    /* Only Windows 2000 and NT have it; the others of that shell: Task Manager. */
    const char *version = getenv("WIN4WINE_SHELL_VERSION");
    if (!later && version && *version && strncmp(version, "nt", 2)) return 0;
    if (!program[0])
    {
        ssize_t n = readlink("/proc/self/exe", program, sizeof(program) - 32);
        char *slash = n > 0 ? memrchr(program, '/', n) : NULL;
        if (!slash) return 0;
        strcpy(slash + 1, later ? "w7-security" : "win2k-security");
    }
    if (access(program, X_OK)) return 0;
    /* The WM ignores SIGCHLD: an ended dialog is gone at once. */
    if (running > 0 && !kill(running, 0)) return 1;
    char since[32];
    snprintf(since, sizeof(since), "%lld", (long long)started);
    pid_t pid = fork();
    if (pid < 0) return 0;
    if (!pid)
    {
        signal(SIGCHLD, SIG_DFL);
        setsid();
        if (later) execl(program, program, "--ipc", ipc, (char *)NULL);
        else execl(program, program, "--ipc", ipc, "--logon-time", since, (char *)NULL);
        _exit(127);
    }
    running = pid;
    return 1;
}

/* An open menu of a Linux program holds the keyboard, and the grab of the Print
 * Screen key above it does not count then. XInput 2's raw events come to the
 * root window whoever holds it; the grab stays, for no program to get the key too. */
static uint8_t raw_keys; /* XInput's opcode, once the raw events are asked for */

static void select_raw_keys(void)
{
#ifdef HAVE_XINPUT
    const xcb_query_extension_reply_t *input = xcb_get_extension_data(conn, &xcb_input_id);
    xcb_input_xi_query_version_reply_t *version;
    struct
    {
        xcb_input_event_mask_t head;
        uint32_t mask;
    } events = {{XCB_INPUT_DEVICE_ALL_MASTER, 1}, XCB_INPUT_XI_EVENT_MASK_RAW_KEY_PRESS};
    xcb_generic_error_t *error;

    if (!input || !input->present) return;
    /* From 2.1 on a grab does not hold them back. */
    version = REPLY(input_xi_query_version, xcb_input_xi_query_version(conn, 2, 2));
    if (!version || version->major_version < 2 || (version->major_version == 2 && version->minor_version < 1))
    {
        free(version);
        return;
    }
    free(version);
    if ((error = xcb_request_check(conn, xcb_input_xi_select_events_checked(conn, root, 1, &events.head)))) free(error);
    else raw_keys = input->major_opcode;
#endif
}

static void raw_event(const xcb_ge_generic_event_t *ev)
{
#ifdef HAVE_XINPUT
    const xcb_input_raw_key_press_event_t *e = (const void *)ev;
    if (!raw_keys || ev->extension != raw_keys || ev->event_type != XCB_INPUT_RAW_KEY_PRESS) return;
    if (!print_code || e->detail != print_code || e->flags & XCB_INPUT_KEY_EVENT_FLAGS_KEY_REPEAT) return;
    xcb_query_pointer_reply_t *keys = REPLY(query_pointer, xcb_query_pointer(conn, root));
    print_screen(keys && keys->mask & XCB_MOD_MASK_1);
    free(keys);
#else
    (void)ev;
#endif
}

/* Publish native geometry from the cache, without X round trips. */
static void write_geometry(void)
{
    struct text t = {0};
    text_add(&t, "", 0);
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        /* In full screen, where its frame stays: the rectangle without it. */
        const int *g = c->fullscreen ? c->fullscreen_restore : c->geometry;
        int area[4];
        if (c->kind != KIND_NORMAL || c->hwnd) continue;
        area_for(c, area);
        text_printf(&t, "%x %d %d %d %d %d %d %d %d %d%s\n", c->id, g[0], g[1], g[2], g[3], c->has_restore, area[0],
                    area[1], area[2], area[3], windows1() && fixed_size(c) ? " fixed" : "");
    }
    if (!same_text(t.data, previous_geometry))
    {
        write_ipc("geometry.tmp", "geometry.tsv", t.data, t.length);
        replace_text(&previous_geometry, t.data);
    }
    free(t.data);
}

/* ---- Icons -------------------------------------------------------------- */

#define MAX_SIDE 256
#define MAX_WORDS 262144

struct image
{
    int width, height, depth;
    uint32_t *pixels;
};

static void free_image(struct image *image)
{
    free(image->pixels);
    image->pixels = NULL;
}

static int net_icon(xcb_window_t w, int side, struct image *out)
{
    xcb_get_property_reply_t *r = get_property(w, A._NET_WM_ICON, XCB_ATOM_CARDINAL, MAX_WORDS);
    const uint32_t *values;
    long count, offset = 0;
    long best_distance = 0, best_area = 0, best_offset = -1, best_width = 0, best_height = 0;
    if (!r || r->format != 32 || r->bytes_after || r->type == XCB_ATOM_NONE)
    {
        free(r);
        return 0;
    }
    values = xcb_get_property_value(r);
    count = xcb_get_property_value_length(r) / 4;
    while (offset < count)
    {
        uint32_t width, height;
        if (count - offset < 2) goto fail;
        width = values[offset];
        height = values[offset + 1];
        offset += 2;
        if (!width || !height || (uint64_t)width * height > (uint64_t)(count - offset)) goto fail;
        if (width <= MAX_SIDE && height <= MAX_SIDE)
        {
            long distance = labs((long)(width > height ? width : height) - side), size = (long)width * height;
            if (best_offset < 0 || distance < best_distance ||
                (distance == best_distance && (size > best_area || (size == best_area && offset < best_offset))))
            {
                best_distance = distance, best_area = size, best_offset = offset;
                best_width = width, best_height = height;
            }
        }
        offset += (long)width * height;
    }
    if (best_offset < 0) goto fail;
    out->width = best_width;
    out->height = best_height;
    out->depth = 32;
    out->pixels = xmalloc(sizeof(uint32_t) * best_width * best_height);
    memcpy(out->pixels, values + best_offset, sizeof(uint32_t) * best_width * best_height);
    free(r);
    return 1;
fail:
    free(r);
    return 0;
}

static int pixmap_pixels(xcb_pixmap_t pixmap, struct image *out)
{
    xcb_get_geometry_reply_t *g = get_geometry(pixmap);
    const xcb_format_t *format = NULL;
    xcb_get_image_reply_t *image;
    int width, height, depth, bpp, pad, stride;
    const uint8_t *data;
    if (!g) return 0;
    width = g->width, height = g->height, depth = g->depth;
    free(g);
    if (width <= 0 || width > MAX_SIDE || height <= 0 || height > MAX_SIDE) return 0;
    for (xcb_format_iterator_t i = xcb_setup_pixmap_formats_iterator(setup); i.rem; xcb_format_next(&i))
        if (i.data->depth == depth)
        {
            format = i.data;
            break;
        }
    if (!format) return 0;
    bpp = format->bits_per_pixel;
    pad = format->scanline_pad;
    if (bpp != 1 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) return 0;
    stride = ((width * bpp + pad - 1) / pad) * (pad / 8);
    image = REPLY(get_image, xcb_get_image(conn, XCB_IMAGE_FORMAT_Z_PIXMAP, pixmap, 0, 0, width, height, 0xffffffff));
    if (!image) return 0;
    if (xcb_get_image_data_length(image) < stride * height)
    {
        free(image);
        return 0;
    }
    data = xcb_get_image_data(image);
    out->width = width;
    out->height = height;
    out->depth = depth;
    out->pixels = xmalloc(sizeof(uint32_t) * width * height);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            int offset = y * stride + (x * bpp / 8);
            uint32_t pixel = 0;
            if (bpp == 1)
            {
                int shift = setup->bitmap_format_bit_order == XCB_IMAGE_ORDER_LSB_FIRST ? x % 8 : 7 - x % 8;
                pixel = data[offset] >> shift & 1;
            }
            else
            {
                int bytes = bpp / 8;
                for (int k = 0; k < bytes; k++)
                {
                    int index = setup->image_byte_order == XCB_IMAGE_ORDER_LSB_FIRST ? bytes - 1 - k : k;
                    pixel = pixel << 8 | data[offset + index];
                }
            }
            out->pixels[y * width + x] = pixel;
        }
    free(image);
    return 1;
}

/* WM_HINTS as python-xlib reads them (exactly 9 values), or NULL */
static xcb_get_property_reply_t *wm_hints(xcb_window_t w, const uint32_t **hints)
{
    xcb_get_property_reply_t *r = get_property(w, XCB_ATOM_WM_HINTS, XCB_ATOM_WM_HINTS, 100);
    if (r && r->format == 32 && xcb_get_property_value_length(r) == 9 * 4)
    {
        *hints = xcb_get_property_value(r);
        return r;
    }
    free(r);
    *hints = NULL;
    return NULL;
}

static int hints_icon(xcb_window_t w, struct image *out)
{
    const uint32_t *hints;
    xcb_get_property_reply_t *r = wm_hints(w, &hints);
    struct image image = {0}, mask = {0};
    uint32_t icon_mask, flags;
    int ok = 0;
    if (!hints || !(hints[0] & ICON_PIXMAP_HINT))
    {
        free(r);
        return 0;
    }
    flags = hints[0];
    icon_mask = hints[7];
    ok = pixmap_pixels(hints[3], &image);
    free(r);
    if (!ok) return 0;
    if (flags & ICON_MASK_HINT)
    {
        if (!pixmap_pixels(icon_mask, &mask) || mask.width != image.width || mask.height != image.height ||
            mask.depth != 1)
            goto fail;
    }
    int count = image.width * image.height;
    if (image.depth == 1)
    {
        for (int i = 0; i < count; i++) image.pixels[i] = image.pixels[i] ? 0xffffffff : 0xff000000;
    }
    else
    {
        const xcb_visualtype_t *visual = NULL;
        for (xcb_depth_iterator_t d = xcb_screen_allowed_depths_iterator(screen); d.rem; xcb_depth_next(&d))
        {
            if (d.data->depth != image.depth) continue;
            for (xcb_visualtype_iterator_t v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v))
                if (v.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR &&
                    (!visual || (v.data->visual_id == screen->root_visual && visual->visual_id != screen->root_visual)))
                    visual = v.data;
        }
        if (visual)
        {
            const uint32_t masks[3] = {visual->red_mask, visual->green_mask, visual->blue_mask};
            for (int k = 0; k < 3; k++)
                if (!(masks[k] & -masks[k])) goto fail;
            for (int i = 0; i < count; i++)
            {
                uint32_t pixel = image.pixels[i], color = 0xff000000;
                static const int shifts[3] = {16, 8, 0};
                for (int k = 0; k < 3; k++)
                {
                    uint64_t low = masks[k] & -masks[k];
                    color |= (uint32_t)((pixel & masks[k]) / low * 255 / (masks[k] / low)) << shifts[k];
                }
                image.pixels[i] = color;
            }
        }
        else
        {
            /* Indexed pixmaps use the client's colormap (the default when unset). */
            uint32_t unique[256];
            int unique_count = 0;
            for (int i = 0; i < count; i++)
            {
                int found = 0;
                for (int k = 0; k < unique_count && !found; k++) found = unique[k] == image.pixels[i];
                if (found) continue;
                if (unique_count == 256) goto fail;
                unique[unique_count++] = image.pixels[i];
            }
            xcb_get_window_attributes_reply_t *attributes =
                REPLY(get_window_attributes, xcb_get_window_attributes(conn, w));
            if (!attributes) goto fail;
            xcb_colormap_t colormap = attributes->colormap ? attributes->colormap : screen->default_colormap;
            free(attributes);
            xcb_query_colors_reply_t *colors =
                REPLY(query_colors, xcb_query_colors(conn, colormap, unique_count, unique));
            if (!colors || xcb_query_colors_colors_length(colors) < unique_count)
            {
                free(colors);
                goto fail;
            }
            xcb_rgb_t *rgb = xcb_query_colors_colors(colors);
            for (int i = 0; i < count; i++)
                for (int k = 0; k < unique_count; k++)
                    if (unique[k] == image.pixels[i])
                    {
                        image.pixels[i] = 0xff000000 | (uint32_t)(rgb[k].red >> 8) << 16 |
                                          (uint32_t)(rgb[k].green >> 8) << 8 | (rgb[k].blue >> 8);
                        break;
                    }
            free(colors);
        }
    }
    if (mask.pixels)
        for (int i = 0; i < count; i++)
            if (!mask.pixels[i]) image.pixels[i] = 0;
    free_image(&mask);
    *out = image;
    out->depth = 32;
    return 1;
fail:
    free_image(&image);
    free_image(&mask);
    return 0;
}

/* The image fitted in SIDE x SIDE by averaging its pixels (alpha
 * weighted), centred: a caption draws its small icon at that size, and
 * stretching it there would only keep some of the pixels. */
static void shrink(struct image *image, int side)
{
    int width = image->width, height = image->height;
    double scale = (double)side / (width > height ? width : height);
    int w = (int)nearbyint(width * scale), h = (int)nearbyint(height * scale);
    uint32_t *out = calloc(side * side, sizeof(uint32_t));
    if (!out) return;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    int left = (side - w) / 2, top = (side - h) / 2;
    for (int y = 0; y < h; y++)
    {
        int y0 = y * height / h, y1 = (y + 1) * height / h;
        if (y1 < y0 + 1) y1 = y0 + 1;
        for (int x = 0; x < w; x++)
        {
            int x0 = x * width / w, x1 = (x + 1) * width / w;
            uint64_t a = 0, r = 0, g = 0, b = 0;
            if (x1 < x0 + 1) x1 = x0 + 1;
            for (int sy = y0; sy < y1; sy++)
                for (int sx = x0; sx < x1 && sx < width; sx++)
                {
                    uint32_t p = image->pixels[sy * width + sx], alpha = p >> 24;
                    a += alpha;
                    r += (p >> 16 & 0xff) * alpha;
                    g += (p >> 8 & 0xff) * alpha;
                    b += (p & 0xff) * alpha;
                }
            uint64_t count = (uint64_t)(y1 - y0) * (x1 - x0);
            if (a)
                out[(top + y) * side + left + x] = (uint32_t)(a / count) << 24 | (uint32_t)(r / a) << 16 |
                                                   (uint32_t)(g / a) << 8 | (uint32_t)(b / a);
        }
    }
    free(image->pixels);
    image->pixels = out;
    image->width = image->height = side;
}

/* The icon nearest SIDE pixels; a small one (side 16) is shrunk to 16x16
 * when the client has none that small. HINTS caches the WM_HINTS icon
 * between calls for one window (*HINTS_STATE: 0 not read, 1 none, 2 read). */
static struct icon_data payload(xcb_window_t w, int side, struct image *hints, int *hints_state)
{
    struct image image = {0};
    struct icon_data result = {0};
    int have = net_icon(w, side, &image);
    if (!have)
    {
        if (!*hints_state) *hints_state = hints_icon(w, hints) ? 2 : 1;
        if (*hints_state == 2)
        {
            image = *hints;
            image.pixels = xmalloc(sizeof(uint32_t) * hints->width * hints->height);
            memcpy(image.pixels, hints->pixels, sizeof(uint32_t) * hints->width * hints->height);
            have = 1;
        }
    }
    if (!have) return result;
    if (side < 32 && (image.width > side || image.height > side)) shrink(&image, side);
    result.size = 12 + 4 * (size_t)image.width * image.height;
    result.data = xmalloc(result.size);
    memcpy(result.data, "W4I1", 4);
    for (int k = 0; k < 4; k++)
    {
        result.data[4 + k] = (uint32_t)image.width >> 8 * k;
        result.data[8 + k] = (uint32_t)image.height >> 8 * k;
    }
    for (long i = 0; i < (long)image.width * image.height; i++)
        for (int k = 0; k < 4; k++) result.data[12 + 4 * i + k] = image.pixels[i] >> 8 * k;
    free_image(&image);
    return result;
}

static int same_icon(const struct icon_data *a, const struct icon_data *b)
{
    if (!a->data || !b->data) return !a->data && !b->data;
    return a->size == b->size && !memcmp(a->data, b->data, a->size);
}

static void update_icons(struct client *c)
{
    /* The caption's 16x16 icon beside the big one; the proxy reads both when
     * the big file changes, so it goes last. */
    struct image hints = {0};
    int hints_state = 0;
    struct icon_data data[2];
    data[0] = payload(c->id, 16, &hints, &hints_state);
    data[1] = payload(c->id, 32, &hints, &hints_state);
    free_image(&hints);
    if (!c->has_icons || !same_icon(&data[0], &c->icons[0]) || !same_icon(&data[1], &c->icons[1]))
    {
        for (int small = 1; small >= 0; small--)
        {
            char name[64], temporary[64];
            struct icon_data *icon = &data[small ? 0 : 1];
            icon_name(name, sizeof(name), c->id, small, "argb");
            icon_name(temporary, sizeof(temporary), c->id, small, "tmp");
            if (icon->data && data[1].data) write_ipc(temporary, name, icon->data, icon->size);
            else unlink_ipc(name);
        }
        free_icons(c);
        c->icons[0] = data[0];
        c->icons[1] = data[1];
        c->has_icons = 1;
    }
    else
    {
        free(data[0].data);
        free(data[1].data);
    }
}

/* "End Now" in "End Program" for the Linux window C (kill XID PID, from
 * bridge-wm/hung.c): end its process, if that is still the process that
 * pids.tsv gave the proxy. Asked anew, as the number of a process that ended
 * may be another one's by now. Never a Wine window's (the caller), init or
 * this process. */
static void kill_process(struct client *c, const char *expected)
{
    long long wanted;
    uint32_t pid;
    if (!parse_int(expected, 10, &wanted) || wanted <= 1 || wanted > INT32_MAX) return;
    pid = client_pid(c->id);
    if (pid != wanted || (pid_t)pid == getpid() || (pid_t)pid == getppid())
    {
        fprintf(stderr, "wm: kill %x: process %lld is not its process (%u), or is the session's\n", c->id, wanted, pid);
        return;
    }
    fprintf(stderr, "wm: kill %x: process %u\n", c->id, pid);
    if (kill((pid_t)pid, SIGKILL)) perror("wm: kill");
}

static void snapshot(void)
{
    struct text lines = {0}, classes = {0}, owners = {0}, pids = {0};
    xcb_window_t focused = input_focus(), focused_id;
    /* An XP menu can take focus without changing the EWMH active client.
     * Do not keep stealing Win32 foreground from that menu back to a proxy. */
    while (focused > XCB_INPUT_FOCUS_POINTER_ROOT && focused != root && !find_client(focused))
        focused = parent_of(focused);
    focused_id = focused > XCB_INPUT_FOCUS_POINTER_ROOT ? focused : 0;
    text_add(&lines, "", 0);
    text_add(&classes, "", 0);
    text_add(&owners, "", 0);
    text_add(&pids, "", 0);
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i];
        if (c->kind != KIND_NORMAL || c->hwnd) continue;
        /* Owned windows (dialogs) get a frame too, owned by their owner's
         * frame as in XP, so without a taskbar button. */
        if (c->owner) text_printf(&owners, "%x\t%x\n", c->id, c->owner);
        if (c->icon_dirty)
        {
            update_icons(c);
            c->icon_dirty = 0;
        }
        text_printf(&lines, "%x\t%d\t%d\t%d\t%s\n", c->id, c->hidden, c->id == active && c->id == focused_id,
                    c->decorated, c->title);
        text_printf(&classes, "%x\t%s\n", c->id, c->wm_class);
        if (c->pid < 0) c->pid = client_pid(c->id);
        text_printf(&pids, "%x\t%d\n", c->id, c->pid);
    }
    if (!same_text(pids.data, previous_pids))
    {
        write_ipc("pids.tmp", "pids.tsv", pids.data, pids.length);
        replace_text(&previous_pids, pids.data);
    }
    if (!same_text(classes.data, previous_classes))
    {
        write_ipc("classes.tmp", "classes.tsv", classes.data, classes.length);
        replace_text(&previous_classes, classes.data);
    }
    if (!same_text(pids.data, previous_pids))
    {
        write_ipc("pids.tmp", "pids.tsv", pids.data, pids.length);
        replace_text(&previous_pids, pids.data);
    }
    /* Before windows.tsv, which the proxy reads it with. */
    if (!same_text(owners.data, previous_owners))
    {
        write_ipc("owners.tmp", "owners.tsv", owners.data, owners.length);
        replace_text(&previous_owners, owners.data);
    }
    if (!same_text(lines.data, previous_snapshot))
    {
        write_ipc("windows.tmp", "windows.tsv", lines.data, lines.length);
        replace_text(&previous_snapshot, lines.data);
    }
    free(lines.data);
    free(classes.data);
    free(owners.data);
    free(pids.data);
}

/* Python's int(TEXT, BASE) for one whitespace-free field */
static int parse_int(const char *text, int base, long long *out)
{
    char *end;
    if (!*text) return 0;
    errno = 0;
    *out = strtoll(text, &end, base);
    return !errno && !*end;
}

static char *read_ipc(const char *name)
{
    char path[PATH_MAX];
    struct text t = {0};
    char buffer[4096];
    int fd;
    ssize_t n;
    ipc_path(path, sizeof(path), name);
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    text_add(&t, "", 0);
    while ((n = read(fd, buffer, sizeof(buffer))) > 0) text_add(&t, buffer, n);
    close(fd);
    if (n < 0)
    {
        free(t.data);
        return NULL;
    }
    return t.data;
}

/* Splits TEXT into whitespace-separated fields (in place); returns their number. */
static int split(char *text, char **fields, int max)
{
    int n = 0;
    char *save, *field;
    for (field = strtok_r(text, " \t\r\v\f", &save); field; field = strtok_r(NULL, " \t\r\v\f", &save))
        if (n < max) fields[n++] = field;
        else n++;
    return n;
}

struct frame_line
{
    long long handle, native;
    int has_extents, extents[5];
    int has_ready, ready;
    int has_clip, clip[2];
};

/* frames.tsv: "HWND NATIVE [LEFT RIGHT TOP BOTTOM MAXIMIZED [HIDDEN [CLIP_X CLIP_Y]]]";
 * any bad line voids them all. */
static int read_frames(struct frame_line **out)
{
    char *text = read_ipc("frames.tsv"), *line, *save;
    struct frame_line *lines = NULL;
    int count = 0, capacity = 0;
    *out = NULL;
    if (!text) return 0;
    /* str.splitlines(): \n, \r\n and \r end lines; the last may lack one */
    for (char *p = text; *p; p++)
        if (*p == '\r') *p = p[1] == '\n' ? ' ' : '\n';
    size_t length = strlen(text);
    if (length && text[length - 1] == '\n') text[length - 1] = 0;
    if (!*text) goto done;
    for (line = text;; line = save + 1)
    {
        char *fields[16];
        int n;
        struct frame_line f = {0};
        long long value;
        save = strchr(line, '\n');
        if (save) *save = 0;
        n = split(line, fields, 16);
        if (n < 2 || !parse_int(fields[0], 16, &f.handle) || !parse_int(fields[1], 16, &f.native)) goto bad;
        if (n >= 7)
        {
            for (int k = 0; k < 5; k++)
            {
                if (!parse_int(fields[2 + k], 10, &value)) goto bad;
                f.extents[k] = (int)value;
            }
            f.has_extents = 1;
        }
        if (n >= 8)
        {
            if (!parse_int(fields[7], 10, &value)) goto bad;
            f.has_ready = 1;
            f.ready = !value;
        }
        if (n == 10)
        {
            for (int k = 0; k < 2; k++)
            {
                if (!parse_int(fields[8 + k], 10, &value)) goto bad;
                f.clip[k] = (int)value;
            }
            f.has_clip = 1;
        }
        GROW(lines, count, capacity);
        lines[count++] = f;
        if (!save) break;
    }
done:
    free(text);
    *out = lines;
    return count;
bad:
    free(text);
    free(lines);
    return 0;
}

/* The last line in LINES matching KEY in the given field, as a dict keeps the last */
static const struct frame_line *frame_by_handle(const struct frame_line *lines, int count, uint32_t handle)
{
    const struct frame_line *found = NULL;
    for (int i = 0; i < count; i++)
        if ((uint64_t)lines[i].handle == handle) found = &lines[i];
    return found;
}

static const struct frame_line *frame_by_native(const struct frame_line *lines, int count, xcb_window_t native,
                                                int what)
{
    const struct frame_line *found = NULL;
    for (int i = 0; i < count; i++)
        if ((uint64_t)lines[i].native == native &&
            (what == 0 ? lines[i].has_extents : what == 1 ? lines[i].has_ready : lines[i].has_clip))
            found = &lines[i];
    return found;
}

static void sync_frames(void)
{
    struct frame_line *lines;
    int line_count = read_frames(&lines);
    int new_count = 0, changed;
    struct { xcb_window_t frame, native; } *found = xmalloc(sizeof(*found) * (client_count + 1));
    for (int i = 0; i < client_count; i++)
    {
        struct client *c = clients[i], *native = NULL;
        const struct frame_line *line;
        if (c->kind != KIND_PROXY) continue;
        if (c->hwnd && (line = frame_by_handle(lines, line_count, c->hwnd)))
            native = find_client((xcb_window_t)line->native);
        if (native && native->kind == KIND_NORMAL && !native->hwnd)
        {
            const struct frame_line *metrics = frame_by_native(lines, line_count, native->id, 0);
            const struct frame_line *ready = frame_by_native(lines, line_count, native->id, 1);
            found[new_count].frame = c->id;
            found[new_count++].native = native->id;
            if (metrics)
            {
                int left = metrics->extents[0], right = metrics->extents[1], top = metrics->extents[2];
                int bottom = metrics->extents[3], maximized = metrics->extents[4];
                if (!native->framed)
                {
                    int nx = native->geometry[0], ny = native->geometry[1];
                    int nwidth = native->geometry[2], nheight = native->geometry[3], width, height, x, y, area[4];
                    area_at(native->owner || positioned(native) ? native->geometry : NULL, area);
                    fit(native, left + right, top + bottom, &width, &height);
                    if (width != nwidth || height != nheight)
                    {
                        /* Too large for the work area with its frame:
                         * shrink it, centred, as other window managers do. */
                        int spare_x = area[2] - left - right - width, spare_y = area[3] - top - bottom - height;
                        x = area[0] + left + (spare_x > 0 ? spare_x / 2 : 0);
                        y = area[1] + top + (spare_y > 0 ? spare_y / 2 : 0);
                    }
                    else if (native->owner || positioned(native))
                    {
                        /* Keep an explicit position (a dialog's: centred on
                         * its owner), but keep the first caption visible
                         * above content placed at 0,0. */
                        x = nx > area[0] + left ? nx : area[0] + left;
                        y = ny > area[1] + top ? ny : area[1] + top;
                    }
                    else cascade(left, top, &x, &y);
                    if (native->fullscreen)
                    {
                        /* Mapped in full screen: placed so for when it leaves it. */
                        int placed[4] = {x, y, width, height};
                        memcpy(native->fullscreen_restore, placed, sizeof(placed));
                    }
                    else if (x != nx || y != ny || width != nwidth || height != nheight)
                        configure_rect(native, x, y, width, height);
                    native->framed = 1;
                }
                int extents[4] = {left, right, top, bottom};
                if (!native->has_extents || memcmp(native->extents, extents, sizeof(extents)))
                {
                    memcpy(native->extents, extents, sizeof(extents));
                    native->has_extents = 1;
                    tell_extents(native);
                }
                if (maximized && native->has_restore)
                {
                    const struct frame_line *clip = frame_by_native(lines, line_count, native->id, 2);
                    int bx = clip ? clip->clip[0] : 0, by = clip ? clip->clip[1] : 0;
                    int area[4];
                    area_for(native, area);
                    int wanted[4] = {area[0] + left - bx, area[1] + top - by,
                                     area[2] - left - right + 2 * bx, area[3] - top - bottom + 2 * by};
                    if (wanted[2] < 1) wanted[2] = 1;
                    if (wanted[3] < 1) wanted[3] = 1;
                    if (native->fullscreen) memcpy(native->fullscreen_restore, wanted, sizeof(wanted));
                    else if (memcmp(native->geometry, wanted, sizeof(wanted)))
                        configure_rect(native, wanted[0], wanted[1], wanted[2], wanted[3]);
                }
            }
            if (native->geometry[4])
            {
                struct values values = {0};
                set_value(&values, XCB_CONFIG_WINDOW_BORDER_WIDTH, 0);
                configure(native, &values);
            }
            if (native->hidden || (ready && !ready->ready) || c->frame_withdrawn) xcb_unmap_window(conn, c->id);
            else xcb_map_window(conn, c->id);
            /* (A withdrawn frame's map request is answered by manage_window.) */
            if (!c->frame_withdrawn && native->hidden) frame_state(c, 3, 0);
            else if (!c->frame_withdrawn && (!ready || ready->ready)) frame_state(c, 1, 0);
        }
        else xcb_unmap_window(conn, c->id);
    }
    free(lines);
    /* A dict comparison: the same pairs, in any order */
    changed = new_count != frame_count;
    for (int i = 0; !changed && i < new_count; i++)
        changed = frame_native(found[i].frame) != found[i].native;
    if (changed)
    {
        frame_count = 0;
        for (int i = 0; i < new_count; i++)
        {
            GROW(frames, frame_count, frame_capacity);
            frames[frame_count].frame = found[i].frame;
            frames[frame_count++].native = found[i].native;
            /* the compositor moves the two as one when they open, close or go to the taskbar */
            xcb_change_property(conn, XCB_PROP_MODE_REPLACE, found[i].frame, A._WIN4WINE_NATIVE, XCB_ATOM_WINDOW, 32, 1,
                                &found[i].native);
        }
        restack();
    }
    free(found);
    write_geometry();
}

/* Keep a frame's pixels off screen while it moves, not while it changes size.
 *
 * Its client moves first (follow_frame) and covers the frame's leading
 * edge for a moment; the frame's move then cannot copy that edge, and
 * it stayed black until Wine painted it again, about 5 ms in each step
 * of a drag (wide frames such as Windows 7's showed it). A redirected
 * frame moves from its off-screen image. Redirected, each size change
 * would cost a new image, so a size change ends it; the switch costs
 * one repaint, without black. */
static void frame_moves(struct client *frame, const struct values *values)
{
    int x = frame->geometry[0], y = frame->geometry[1], width = frame->geometry[2], height = frame->geometry[3];
    int resized = value_or(values, XCB_CONFIG_WINDOW_WIDTH, width) != width ||
                  value_or(values, XCB_CONFIG_WINDOW_HEIGHT, height) != height;
    if (resized || value_or(values, XCB_CONFIG_WINDOW_X, x) != x || value_or(values, XCB_CONFIG_WINDOW_Y, y) != y)
    {
        frame->moving = !resized;
        update_redirect(frame);
    }
}

/* Move a native client with its frame, in the same pass.
 *
 * Dragging or sizing a frame moves the Wine window; the proxy then asks
 * for the client's new geometry, one round trip through Wine and the
 * IPC directory later. Meanwhile the frame's empty client area showed
 * beside the client. The client's rectangle follows from the frame's by
 * the measured border extents, so both move in the same flush; the
 * proxy's later commands for these rectangles are then stale. The
 * client moves first: where it already covers the frame's client
 * area, the frame's move exposes nothing that Wine must paint. */
static void follow_frame(xcb_window_t frame_id, const struct values *values)
{
    struct client *native = find_client(frame_native(frame_id)), *frame = find_client(frame_id);
    if (settle_until) return;
    if (!native || !frame || native->hidden || native->has_restore || native->fullscreen || !native->has_extents)
        return;
    int left = native->extents[0], right = native->extents[1], top = native->extents[2], bottom = native->extents[3];
    int x = value_or(values, XCB_CONFIG_WINDOW_X, frame->geometry[0]);
    int y = value_or(values, XCB_CONFIG_WINDOW_Y, frame->geometry[1]);
    int width = value_or(values, XCB_CONFIG_WINDOW_WIDTH, frame->geometry[2]);
    int height = value_or(values, XCB_CONFIG_WINDOW_HEIGHT, frame->geometry[3]);
    if (width <= left + right || height <= top + bottom) return;
    int wanted[4] = {x + left, y + top, width - left - right, height - top - bottom};
    if (memcmp(native->geometry, wanted, sizeof(wanted)))
    {
        configure_rect(native, wanted[0], wanted[1], wanted[2], wanted[3]);
        add_followed(native, wanted);
    }
}

/* Move a frame with its native client, the other way round.
 *
 * A client that moves itself (GTK drags its header bar so without
 * _NET_WM_MOVERESIZE) waited for the proxy to move the frame. Wine
 * takes the frame's new position from the X server as from any WM. */
static void follow_native(xcb_window_t native_id)
{
    struct client *native = find_client(native_id), *frame;
    xcb_window_t frame_id = native_frame(native_id);
    if (!native || !frame_id || !(frame = find_client(frame_id))) return;
    if (native->hidden || native->has_restore || native->fullscreen || !native->has_extents) return;
    int left = native->extents[0], right = native->extents[1], top = native->extents[2], bottom = native->extents[3];
    int wanted[4] = {native->geometry[0] - left, native->geometry[1] - top, native->geometry[2] + left + right,
                     native->geometry[3] + top + bottom};
    if (memcmp(frame->geometry, wanted, sizeof(wanted)))
    {
        configure_rect(frame, wanted[0], wanted[1], wanted[2], wanted[3]);
        add_followed(native, native->geometry);
    }
}

/* Ends the time after a monitor change (settle_until): the frames that are still
 * elsewhere go to their windows. The time to wait at most, WAIT if none runs. */
static int check_settled(int wait)
{
    int64_t left;
    if (!settle_until) return wait;
    if ((left = settle_until - now_ms()) > 0) return wait < 0 || left < wait ? (int)left : wait;
    settle_until = 0;
    for (int i = 0; i < client_count; i++)
        if (clients[i]->kind == KIND_NORMAL && !clients[i]->hwnd) follow_native(clients[i]->id);
    return wait;
}

/* PID-SEQUENCE.cmd: in the order each proxy wrote them (9 before 10). */
struct command_file
{
    char *path;
    long long pid, sequence;
    int index;
};

static int command_order(const void *a, const void *b)
{
    const struct command_file *x = a, *y = b;
    if (x->pid != y->pid) return x->pid < y->pid ? -1 : 1;
    if (x->sequence != y->sequence) return x->sequence < y->sequence ? -1 : 1;
    return x->index - y->index;
}

static int all_digits(const char *s, size_t n)
{
    if (!n) return 0;
    for (size_t i = 0; i < n; i++)
        if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}

static void commands(void)
{
    char pattern[PATH_MAX];
    glob_t found;
    struct command_file *files;
    ipc_path(pattern, sizeof(pattern), "*.cmd");
    if (glob(pattern, GLOB_NOSORT, NULL, &found)) return;
    files = xmalloc(sizeof(*files) * (found.gl_pathc + 1));
    for (size_t i = 0; i < found.gl_pathc; i++)
    {
        const char *name = strrchr(found.gl_pathv[i], '/') ? strrchr(found.gl_pathv[i], '/') + 1 : found.gl_pathv[i];
        size_t stem = strlen(name) - 4;
        const char *dash = memchr(name, '-', stem);
        files[i].path = found.gl_pathv[i];
        files[i].index = i;
        files[i].pid = files[i].sequence = 0;
        if (dash && all_digits(name, dash - name) && all_digits(dash + 1, name + stem - dash - 1))
        {
            files[i].pid = strtoll(name, NULL, 10);
            files[i].sequence = strtoll(dash + 1, NULL, 10);
        }
    }
    qsort(files, found.gl_pathc, sizeof(*files), command_order);
    for (size_t i = 0; i < found.gl_pathc; i++)
    {
        char *text = NULL, *fields[8];
        int fd = open(files[i].path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0)
        {
            struct text t = {0};
            char buffer[512];
            ssize_t n;
            text_add(&t, "", 0);
            while ((n = read(fd, buffer, sizeof(buffer))) > 0) text_add(&t, buffer, n);
            close(fd);
            text = t.data;
        }
        unlink(files[i].path);
        if (!text) continue;
        for (char *p = text; *p; p++)
            if (*p == '\n') *p = ' ';
        if (!strncmp(text, "stack ", 6))
        {
            restack_as(text + 6);
            free(text);
            continue;
        }
        int n = split(text, fields, 8);
        long long value;
        if (n < 2 || !parse_int(fields[1], 16, &value))
        {
            free(text);
            continue;
        }
        const char *op = fields[0];
        struct client *c = find_client((xcb_window_t)value);
        if (value < 0 || value > UINT32_MAX) c = NULL;
        if (!strcmp(op, "switch") && c && c->kind == KIND_NORMAL)
        {
            /* Alt+Tab chose this window, which may also be a Wine one. */
            focus_chosen(c->id);
        }
        else if (c && c->kind == KIND_NORMAL && !c->hwnd)
        {
            if (!strcmp(op, "geometry") && settle_until) {}
            else if (!strcmp(op, "geometry") && n == 6 && !c->fullscreen)
            {
                long long g[4];
                int ok = 1;
                for (int k = 0; k < 4; k++) ok &= parse_int(fields[2 + k], 10, &g[k]);
                if (ok)
                {
                    int wanted[4] = {(int)g[0], (int)g[1], (int)g[2], (int)g[3]};
                    /* Rectangles that follow_frame has already applied
                     * arrive late; a newer one may be in place by then. */
                    if (wanted[2] > 0 && wanted[3] > 0 && memcmp(c->geometry, wanted, sizeof(wanted)) &&
                        !was_followed(c, wanted))
                    {
                        configure_rect(c, wanted[0], wanted[1], wanted[2], wanted[3]);
                        c->followed_set = 0;
                        c->followed_count = 0;
                    }
                }
            }
            else if (!strcmp(op, "restore")) maximize(c->id, 1);
            else if (!strcmp(op, "activate")) focus_chosen(c->id);
            else if (!strcmp(op, "show")) { if (c->hidden) unhide(c); }
            else if (!strcmp(op, "minimize"))
            {
                if (!c->hidden) expect_echo(c->id, 1);
                minimize(c->id);
            }
            else if (!strcmp(op, "close")) close_window(c->id);
            else if (!strcmp(op, "kill") && n == 3) kill_process(c, fields[2]);
            else if (!strcmp(op, "kill")) kill_client(c);
            else if (!strcmp(op, "maximize")) maximize(c->id, 0);
        }
        free(text);
    }
    free(files);
    globfree(&found);
}

/* ---- Events ------------------------------------------------------------- */

/* What the proxy's files may need after event E: 0 nothing, 1 the native
 * geometry only, 2 a whole pass.
 *
 * Each step of a window drag brings a ConfigureRequest and a
 * ConfigureNotify. Only those of native clients, the taskbar and the
 * root change what the proxy reads, and mostly just geometry.tsv; a
 * whole pass for each of them made the WM a large part of a drag. */
static int changes_bridge(xcb_generic_event_t *e)
{
    uint8_t type = e->response_type & 0x7f;
    xcb_window_t window;
    struct client *c;
    if (type == XCB_MOTION_NOTIFY || type == XCB_BUTTON_RELEASE) return 0;
    /* The answer to a ping */
    if (type == XCB_CLIENT_MESSAGE && ((xcb_client_message_event_t *)e)->type == A.WM_PROTOCOLS) return 0;
    /* A native client's request is published at once, from the cache,
     * without waiting for its notify. */
    if (type == XCB_CONFIGURE_REQUEST || type == XCB_CONFIGURE_NOTIFY)
    {
        window = type == XCB_CONFIGURE_REQUEST ? ((xcb_configure_request_event_t *)e)->window
                                               : ((xcb_configure_notify_event_t *)e)->window;
        if (window != root)
        {
            c = find_client(window);
            if (!c || c->kind == KIND_PROXY || (c->hwnd && c->kind != KIND_DOCK)) return 0;
            /* A maximized client is kept fitted to the work area by sync_frames. */
            return c->kind == KIND_NORMAL && !c->has_restore ? 1 : 2;
        }
    }
    if (type == XCB_PROPERTY_NOTIFY)
    {
        /* The proxy's files tell nothing of the root's properties (mostly
         * written here), and of a Wine window only that it is one. Wine
         * writes WM_NORMAL_HINTS at each step of a window drag. */
        xcb_property_notify_event_t *notify = (xcb_property_notify_event_t *)e;
        if (notify->window == root) return 0;
        c = find_client(notify->window);
        if (c && c->hwnd && c->kind == KIND_NORMAL && notify->atom != A._WIN4WINE_HWND &&
            notify->atom != A._WIN4WINE_CLASS && notify->atom != A._NET_WM_WINDOW_TYPE)
            return 0;
    }
    return 2;
}

static void screen_changed(void)
{
    workarea();
    rescue_windows();
    for (int i = 0; i < client_count; i++)
        if (clients[i]->fullscreen) fit_fullscreen(clients[i]);
}

/* Fcitx5 before 5.1.13 (Debian 13 has 5.1.12) can leave an X event in its queue
 * until the next one comes: a Wine program that got the focus asked it for an
 * input context (XCreateIC) and hung until another program talked to it. So
 * shortly after the focus changed it gets a message that means nothing. */
#define WAKE_SOON 150
#define WAKE_AGAIN 1000
static int64_t wake_soon, wake_again;

static void focus_changed(void)
{
    int64_t now = now_ms();
    if (!wake_soon) wake_soon = now + WAKE_SOON;
    wake_again = now + WAKE_AGAIN;
}

/* Sends it when it is due; the time to wait at most, WAIT if nothing is due. */
static int wake_input_method(int wait)
{
    static xcb_atom_t server;
    int64_t now, next;
    if (!wake_again) return wait;
    now = now_ms();
    if ((wake_soon && now >= wake_soon) || now >= wake_again)
    {
        xcb_get_selection_owner_reply_t *reply;
        if (!server)
        {
            static const char name[] = "@server=fcitx";
            xcb_intern_atom_reply_t *atom =
                xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, sizeof(name) - 1, name), NULL);
            if (atom) server = atom->atom;
            free(atom);
        }
        reply = xcb_get_selection_owner_reply(conn, xcb_get_selection_owner(conn, server), NULL);
        if (reply && reply->owner)
        {
            xcb_client_message_event_t event = {.response_type = XCB_CLIENT_MESSAGE, .format = 32,
                                                .window = reply->owner, .type = A._WIN4WINE_WAKE};
            xcb_send_event(conn, 0, reply->owner, 0, (const char *)&event);
        }
        free(reply);
        if (now >= wake_again) wake_again = 0;
        wake_soon = 0;
    }
    if (!(next = wake_soon ? wake_soon : wake_again)) return wait;
    return wait < 0 || next - now < wait ? (int)(next - now) : wait;
}

static void handle_event(xcb_generic_event_t *ev)
{
    uint8_t type = ev->response_type & 0x7f;
    int send_event = ev->response_type & 0x80;
    /* Monitors can change without the size of the whole screen */
    if (randr_event && type == randr_event + XCB_RANDR_SCREEN_CHANGE_NOTIFY)
    {
        screen_changed();
        return;
    }
    switch (type)
    {
    case XCB_GE_GENERIC:
        raw_event((xcb_ge_generic_event_t *)ev);
        break;
    case XCB_MAP_REQUEST:
        manage(((xcb_map_request_event_t *)ev)->window);
        break;
    case XCB_MAP_NOTIFY:
    {
        xcb_map_notify_event_t *e = (void *)ev;
        struct client *c;
        if (e->override_redirect) unmanaged_add(e->window);
        if (e->override_redirect)
        {
            xcb_get_property_reply_t *r =
                get_property(e->window, A._WIN4WINE_LOCK, XCB_GET_PROPERTY_TYPE_ANY, 1);
            if (r && r->type != XCB_ATOM_NONE) lock_window = e->window;
            free(r);
        }
        keep_lock();
        if (e->override_redirect && !in_list(overlays, overlay_count, e->window))
        {
            xcb_get_property_reply_t *r =
                get_property(e->window, A._WIN4WINE_CLASS, XCB_GET_PROPERTY_TYPE_ANY, 1 << 16);
            char cls[64] = "";
            if (r && r->type != XCB_ATOM_NONE && r->format == 8)
            {
                int length = xcb_get_property_value_length(r), n = 0;
                const char *value = xcb_get_property_value(r);
                while (length && !value[length - 1]) length--;
                int start = 0;
                while (start < length && !value[start]) start++;
                for (int i = start; i < length && n < (int)sizeof(cls) - 1; i++)
                    cls[n++] = value[i] >= 'A' && value[i] <= 'Z' ? value[i] + 32 : value[i];
                cls[n] = 0;
                if (length - start >= (int)sizeof(cls)) cls[0] = 0;
            }
            free(r);
            if (!strcmp(cls, "win4winestartbutton") || !strcmp(cls, "desktop user picture"))
            {
                GROW(overlays, overlay_count, overlay_capacity);
                overlays[overlay_count++] = e->window;
                restack();
            }
        }
        if (e->override_redirect && band_of(e->window) > 0) restack();
        c = find_client(e->window);
        if (c && (c->kind == KIND_POPUP || (c->kind == KIND_NORMAL && active == e->window)))
        {
            /* Wine defers WM_TAKE_FOCUS while waiting for the initial map acknowledgement. */
            if (has_atom(e->window, A.WM_PROTOCOLS, A.WM_TAKE_FOCUS)) take_focus_message(e->window, XCB_CURRENT_TIME);
        }
        break;
    }
    case XCB_CONFIGURE_REQUEST:
    {
        xcb_configure_request_event_t *e = (void *)ev;
        struct values values = {0};
        struct client *c = find_client(e->window);
        int x = e->x, y = e->y;
        if (c && c->kind == KIND_NORMAL && !c->hwnd && c->framed && c->has_extents)
        {
            /* A Linux window in an XP frame keeps its caption on the screen
             * when it moves itself, as when it was placed: Firefox and
             * Mousepad move to a saved 0,0 after they are mapped, which put
             * the frame above the screen. */
            if (x < area[0] + c->extents[0]) x = area[0] + c->extents[0];
            if (y < area[1] + c->extents[2]) y = area[1] + c->extents[2];
        }
        if (e->value_mask & XCB_CONFIG_WINDOW_X) set_value(&values, XCB_CONFIG_WINDOW_X, x);
        if (e->value_mask & XCB_CONFIG_WINDOW_Y) set_value(&values, XCB_CONFIG_WINDOW_Y, y);
        if (e->value_mask & XCB_CONFIG_WINDOW_WIDTH) set_value(&values, XCB_CONFIG_WINDOW_WIDTH, e->width);
        if (e->value_mask & XCB_CONFIG_WINDOW_HEIGHT) set_value(&values, XCB_CONFIG_WINDOW_HEIGHT, e->height);
        if (e->value_mask & XCB_CONFIG_WINDOW_BORDER_WIDTH)
            set_value(&values, XCB_CONFIG_WINDOW_BORDER_WIDTH, e->border_width);
        if (e->value_mask & XCB_CONFIG_WINDOW_SIBLING) set_value(&values, XCB_CONFIG_WINDOW_SIBLING, e->sibling);
        if (e->value_mask & XCB_CONFIG_WINDOW_STACK_MODE)
            set_value(&values, XCB_CONFIG_WINDOW_STACK_MODE, e->stack_mode);
        /* with restack() below one step for everyone else, which ends the grab */
        if (e->value_mask & (XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE)) xcb_grab_server(conn);
        if (c && c->fullscreen)
        {
            /* A client in full screen keeps covering the screen; it is told so. */
            values.mask &= XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE;
            configure(c, &values);
        }
        else if (c)
        {
            int moves = e->value_mask & (XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                                         XCB_CONFIG_WINDOW_HEIGHT);
            if (moves && is_frame(e->window))
            {
                frame_moves(c, &values);
                follow_frame(e->window, &values);
            }
            configure(c, &values);
            if (moves && c->kind == KIND_NORMAL && !c->hwnd) follow_native(e->window);
        }
        else configure_window(e->window, &values);
        if ((e->value_mask & XCB_CONFIG_WINDOW_STACK_MODE) && is_frame(e->window))
        {
            /* Wine raises a frame that comes to the top of Win32's Z order:
             * its client goes with it (restack keeps the frame below it), as
             * Wine's windows do in the order Show Desktop restores them. */
            native_over_frame(frame_native(e->window));
        }
        if (e->value_mask & (XCB_CONFIG_WINDOW_SIBLING | XCB_CONFIG_WINDOW_STACK_MODE)) restack();
        if (c && (c = find_client(e->window)) && c->kind == KIND_DOCK) workarea();
        break;
    }
    case XCB_DESTROY_NOTIFY:
    {
        xcb_destroy_notify_event_t *e = (void *)ev;
        list_remove(overlays, &overlay_count, e->window);
        ghost_gone(e->window);
        if (lock_window && e->window == lock_window) lock_gone();
        unmanage(e->window);
        write_hung();
        break;
    }
    case XCB_UNMAP_NOTIFY:
    {
        xcb_unmap_notify_event_t *e = (void *)ev;
        struct client *c;
        list_remove(unmanaged, &unmanaged_count, e->window);
        if (lock_window && e->window == lock_window) lock_gone();
        c = find_client(e->window);
        /* From before the WM showed the client again: its own unmap, when the
         * user restored the window just after minimizing it. Taken for the
         * client's withdrawal, the window lost its frame and its task. */
        if (c && !send_event && c->kind == KIND_NORMAL && !c->hidden &&
            (int)(ev->full_sequence - c->map_sequence) < 0) break;
        /* A minimized client that withdraws itself sends only the synthetic
         * UnmapNotify (XWithdrawWindow); Wine 11 restores a minimized window
         * this way and maps it again once WM_STATE is gone. */
        int withdrawn = c && c->hidden && send_event && c->kind == KIND_NORMAL;
        /* Wine withdraws a frame (XWithdrawWindow) on its way from Iconic
         * to Normal, or to hide it, and waits for WM_STATE to go. The frame
         * stays unmapped until Wine maps it again: sync_frames leaves it
         * alone meanwhile, since Wine's XMapWindow on a frame that is
         * already mapped makes no map request, which manage_window answers. */
        if (c && c->kind == KIND_PROXY && send_event && c->frame_state)
        {
            xcb_unmap_window(conn, e->window);
            xcb_delete_property(conn, e->window, A.WM_STATE);
            c->frame_withdrawn = 1;
            if (!is_frame(e->window)) c->frame_state = 0;
        }
        if (c && (!c->hidden || withdrawn) && c->kind != KIND_PROXY)
        {
            /* ICCCM withdrawal acknowledgement. Wine waits for PropertyDelete
             * (WithdrawnState) before issuing a subsequent XMapWindow. Keep
             * iconic clients and deliberately hidden proxy frames registered. */
            xcb_delete_property(conn, e->window, A.WM_STATE);
            unmanage(e->window);
            write_hung();
        }
        break;
    }
    case XCB_PROPERTY_NOTIFY:
    {
        xcb_property_notify_event_t *e = (void *)ev;
        struct client *c = find_client(e->window);
        if (!c) break;
        if (e->atom == A._NET_WM_ICON || e->atom == XCB_ATOM_WM_HINTS) c->icon_dirty = 1;
        refresh(c, e->atom ? e->atom : (xcb_atom_t)-1);
        if (e->atom == A._WIN4WINE_CLASS || e->atom == A._NET_WM_WINDOW_TYPE) update_kind(c);
        if (e->atom == A._WIN4WINE_BAND)
        {
            update_band(c);
            restack();
        }
        if (e->atom == A._WIN4WINE_BEHIND)
        {
            update_kind(c);
            if (!c->behind && !c->hidden) configure_stack(c->id, XCB_STACK_MODE_ABOVE);
            restack();
        }
        if (e->atom == A._WIN4WINE_CLASS || e->atom == A._WIN4WINE_HWND) update_redirect(c);
        if (c->kind == KIND_PROXY && !is_frame(e->window)) xcb_unmap_window(conn, e->window);
        if (c->kind == KIND_DOCK || e->atom == A._WIN4WINE_CLASS || e->atom == A._NET_WM_WINDOW_TYPE) workarea();
        break;
    }
    case XCB_BUTTON_PRESS:
    {
        xcb_button_press_event_t *e = (void *)ev;
        struct client *c = find_client(e->event);
        left_shell.until = 0;
        if (c && (c->kind == KIND_DESKTOP || c->kind == KIND_DOCK)) focus_shell(e->event, e->time);
        else if (focused_in_front(e->event)) ping(c);
        else focus_chosen(e->event);
        xcb_allow_events(conn, XCB_ALLOW_REPLAY_POINTER, XCB_CURRENT_TIME);
        break;
    }
    case XCB_KEY_PRESS:
    case XCB_KEY_RELEASE:
    {
        xcb_key_press_event_t *e = (void *)ev;
        const char *script = type == XCB_KEY_PRESS ? volume_script(e->detail) : NULL;
        const char *brightness = type == XCB_KEY_PRESS ? brightness_argument(e->detail) : NULL;
        if (type == XCB_KEY_PRESS) left_shell.until = 0;
        if (script) volume_key(script);
        else if (brightness) brightness_key(brightness);
        else if (print_code && e->detail == print_code)
        {
            if (type == XCB_KEY_PRESS && !raw_keys) print_screen(e->state & XCB_MOD_MASK_1);
        }
        else if (shell_combo_active)
        {
            /* The WM holds the keyboard until the Windows key is released;
             * repeated presses of that key are ignored there. */
            shell_combo_event(type, e->detail, e->state);
        }
        /* Ctrl+Shift+Esc and Ctrl+Alt+Del: Task Manager (the proxy), whatever
         * has the keyboard, as Windows does; nothing in Wine takes them.
         * Windows 2000's, Vista's and later's Ctrl+Alt+Del opens their security
         * options instead. */
        else if (type == XCB_KEY_PRESS && !switching && delete_code && e->detail == delete_code &&
                 (e->state & (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1)) == (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1) &&
                 security_dialog())
            ;
        else if (type == XCB_KEY_PRESS && !switching &&
                 ((e->detail == escape_code &&
                   (e->state & (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_SHIFT)) == (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_SHIFT)) ||
                  (delete_code && e->detail == delete_code &&
                   (e->state & (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1)) == (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1))))
            write_shell_keys("task-manager", NULL, 0);
        else if (type == XCB_KEY_PRESS &&
                 (is_super(e->detail) || (e->detail == escape_code && e->state & XCB_MOD_MASK_CONTROL)))
            shell_key(e);
        else if (type == XCB_KEY_PRESS && e->state & XCB_MOD_MASK_4 && is_lock_key(e->detail, e->state))
        {
            /* Wine gets the key too (and drops it, patch 0239): it saw the
             * Windows key go down, and would open the Start menu for it alone. */
            request_lock();
            xcb_allow_events(conn, XCB_ALLOW_REPLAY_KEYBOARD, e->time);
        }
        else if (type == XCB_KEY_PRESS && window_key(e)) ;
        else if (switching) switch_event(type, e->detail, e->state);
        else if (type == XCB_KEY_PRESS && e->detail == f4_code)
        {
            struct client *shell = find_client(focused_client()), *c = find_client(active);
            if (c && !c->show_desktop) close_window(active);
            /* Nothing but the desktop or the taskbar has the keyboard: XP
             * shows "Turn off computer"; the proxy asks the desktop for it.
             * Closing Show Desktop's window would take the icons with it. */
            else if (c || !shell || shell->kind == KIND_DESKTOP || shell->kind == KIND_DOCK)
                write_shell_keys("alt-f4", NULL, 0);
        }
        else if (type == XCB_KEY_PRESS && e->detail == tab_code) switch_key(e->state & XCB_MOD_MASK_SHIFT);
        break;
    }
    case XCB_FOCUS_OUT:
        focus_changed();
        break;
    case XCB_FOCUS_IN:
    {
        xcb_focus_in_event_t *e = (void *)ev;
        struct client *c = find_client(e->event);
        focus_changed();
        if (e->mode == NOTIFY_NORMAL && e->detail != NOTIFY_POINTER && e->detail != NOTIFY_POINTER_ROOT &&
            e->detail != NOTIFY_DETAIL_NONE && c)
        {
            /* A FocusIn can arrive after the focus has moved on (an Alt+Tab
             * right after a window was focused); it must not take back the
             * active window. Nor is it written again when it already is the
             * active window: winex11 takes a _NET_ACTIVE_WINDOW change after a
             * request it skipped (activating a window that is not mapped yet,
             * such as XP's Log Off dialog over its dimmed screen) as the
             * answer, and makes the other window active again. */
            if (c->kind == KIND_NORMAL && focused_client() == e->event && active != e->event) set_active(e->event);
        }
        break;
    }
    case XCB_CONFIGURE_NOTIFY:
    {
        xcb_configure_notify_event_t *e = (void *)ev;
        struct client *c;
        if (e->window == root)
        {
            screen_changed();
        }
        else if (!send_event && (c = find_client(e->window)))
        {
            c->geometry[0] = e->x;
            c->geometry[1] = e->y;
            c->geometry[2] = e->width;
            c->geometry[3] = e->height;
            c->geometry[4] = e->border_width;
            if (!c->has_size || c->size[0] != e->width || c->size[1] != e->height)
            {
                c->has_size = 1;
                c->size[0] = e->width;
                c->size[1] = e->height;
                if (c->kind == KIND_NORMAL && !c->hidden) redraw_native(e->window);
            }
        }
        /* A window put above the lock screen or the screen saver over it, or
         * a screen saver that now covers the screen. */
        if (lock_window && e->window != lock_window && e->window != root &&
            (e->above_sibling == lock_window || e->above_sibling == lock_top ||
             ((c = find_client(e->window)) && is_screen_saver(c))))
            keep_lock();
        break;
    }
    case XCB_CLIENT_MESSAGE:
    {
        xcb_client_message_event_t *e = (void *)ev;
        const uint32_t *values = e->data.data32;
        struct client *c = find_client(e->window);
        if (e->type == A.WM_PROTOCOLS)
        {
            if (values[0] == A._NET_WM_PING && e->window == root) answered(values[2]);
        }
        else if (e->type == A._NET_ACTIVE_WINDOW)
        {
            struct client *native = c && c->kind == KIND_PROXY ? find_client(frame_native(c->id)) : NULL;
            /* Wine asks for a frame that it has restored; the user minimized
             * the window meanwhile, which the proxy has yet to follow. */
            if (!native || !native->hidden || now_ms() >= c->minimize_echo)
            {
                if (native) focus_chosen(e->window); /* the frame was clicked */
                /* Again, since Wine has made the taskbar its foreground window. */
                else if (left_the_shell(c)) focus(left_shell.window);
                else focus(e->window);
            }
        }
        else if (e->type == A._NET_CLOSE_WINDOW) close_window(e->window);
        else if (e->type == A._NET_WM_MOVERESIZE) move_resize(c, values[2]);
        else if (e->type == A._GTK_SHOW_WINDOW_MENU)
        {
            if (c && c->kind == KIND_NORMAL && native_frame(c->id))
                write_shell_keys("menu", (int[]){c->id, values[1], values[2]}, 3);
        }
        else if (e->type == A.WM_CHANGE_STATE && values[0] == 3)
        {
            if (c && c->kind == KIND_PROXY)
            {
                /* A frame minimized in Win32 (the proxy follows its client,
                 * or a program minimized it): its client goes with it. */
                struct client *native = find_client(frame_native(e->window));
                if (!is_echo(&c->minimize_echo) && native && !native->hidden) minimize(native->id);
                if (is_frame(e->window)) frame_state(c, 3, 1);
            }
            else if (c)
            {
                if (!c->hidden) expect_echo(c->id, 1);
                minimize(e->window);
            }
        }
        else if (e->type == A._NET_WM_STATE && c)
        {
            uint32_t *current;
            int count, n = 0, maximize_change = 0;
            xcb_get_property_reply_t *r = prop32(e->window, A._NET_WM_STATE, &current, &count);
            uint32_t *states = xmalloc(sizeof(*states) * (count + 3));
            for (int i = 0; i < count; i++)
            {
                int dup = 0;
                for (int k = 0; k < n; k++) dup |= states[k] == current[i];
                if (!dup) states[n++] = current[i];
            }
            free(r);
            for (int k = 1; k < 3; k++)
            {
                uint32_t atom = values[k];
                int present = 0, at = -1;
                if (!atom) continue;
                for (int i = 0; i < n; i++)
                    if (states[i] == atom) present = 1, at = i;
                if (values[0] == 1 || (values[0] == 2 && !present))
                {
                    if (!present) states[n++] = atom;
                }
                else if (present)
                {
                    memmove(states + at, states + at + 1, sizeof(*states) * (n - at - 1));
                    n--;
                }
            }
            set_property(e->window, A._NET_WM_STATE, XCB_ATOM_ATOM, states, n);
            if (values[1] == A._NET_WM_STATE_FULLSCREEN || values[2] == A._NET_WM_STATE_FULLSCREEN)
            {
                int fullscreen = 0;
                for (int i = 0; i < n; i++) fullscreen |= states[i] == A._NET_WM_STATE_FULLSCREEN;
                set_fullscreen(c, fullscreen);
                restack();
            }
            if (values[1] == A._NET_WM_STATE_ABOVE || values[2] == A._NET_WM_STATE_ABOVE) restack();
            for (int k = 1; k < 3; k++)
                maximize_change |= values[k] == A._NET_WM_STATE_MAXIMIZED_VERT ||
                                   values[k] == A._NET_WM_STATE_MAXIMIZED_HORZ;
            if (maximize_change && (c = find_client(e->window)))
            {
                int maximized = 0;
                for (int i = 0; i < n; i++)
                    maximized |= states[i] == A._NET_WM_STATE_MAXIMIZED_VERT ||
                                 states[i] == A._NET_WM_STATE_MAXIMIZED_HORZ;
                if (c->kind == KIND_PROXY)
                {
                    struct client *native = find_client(frame_native(e->window));
                    if (native && native->has_restore != maximized) maximize(native->id, !maximized);
                }
                else maximize(e->window, !maximized);
            }
            free(states);
        }
        break;
    }
    }
}

/* ---- Startup and the main loop ------------------------------------------ */

static void fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(1);
}

static void mkdirs(const char *path)
{
    char buffer[PATH_MAX];
    snprintf(buffer, sizeof(buffer), "%s", path);
    for (char *p = buffer + 1; *p; p++)
        if (*p == '/')
        {
            *p = 0;
            mkdir(buffer, 0777);
            *p = '/';
        }
    if (mkdir(buffer, 0700) && errno != EEXIST)
    {
        perror(path);
        exit(1);
    }
}

static void setup_wm(void)
{
    uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
                    XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
    xcb_generic_error_t *error;
    xcb_font_t font;
    xcb_cursor_t cursor;
    intern_atoms();
    error = xcb_request_check(conn, xcb_change_window_attributes_checked(conn, root, XCB_CW_EVENT_MASK, &mask));
    if (error)
    {
        int access = error->error_code == XCB_ACCESS;
        free(error);
        if (access) fail("Another WM already owns this X display");
    }
    if (redirect)
    {
        const xcb_query_extension_reply_t *composite;
        static xcb_extension_t composite_id = {"Composite", 0};
        composite = xcb_get_extension_data(conn, &composite_id);
        redirect = composite && composite->present;
    }
    /* Windows without a cursor of their own, such as the menus of Linux
     * applications while they hold the pointer, show the root's: an
     * arrow, as window managers set, instead of the X server's cross. */
    font = xcb_generate_id(conn);
    xcb_open_font(conn, font, 6, "cursor");
    cursor = xcb_generate_id(conn);
    xcb_create_glyph_cursor(conn, cursor, font, font, 68, 69, 0, 0, 0, 0xffff, 0xffff, 0xffff);
    xcb_change_window_attributes(conn, root, XCB_CW_CURSOR, &cursor);
    xcb_close_font(conn, font);
    support = xcb_generate_id(conn);
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, support, root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_COPY_FROM_PARENT,
                      XCB_COPY_FROM_PARENT, 0, NULL);
    set_one(root, A._NET_SUPPORTING_WM_CHECK, XCB_ATOM_WINDOW, support);
    set_one(support, A._NET_SUPPORTING_WM_CHECK, XCB_ATOM_WINDOW, support);
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, support, A._NET_WM_NAME, A.UTF8_STRING, 8, 8, "win4wine");
    {
        uint32_t supported[] = {
            A._NET_SUPPORTED, A._NET_SUPPORTING_WM_CHECK, A._NET_CLIENT_LIST, A._NET_CLIENT_LIST_STACKING,
            A._NET_ACTIVE_WINDOW, A._NET_WORKAREA, A._NET_NUMBER_OF_DESKTOPS, A._NET_CURRENT_DESKTOP,
            A._NET_WM_STATE, A._NET_WM_STATE_HIDDEN, A._NET_WM_STATE_MAXIMIZED_VERT,
            A._NET_WM_STATE_MAXIMIZED_HORZ, A._NET_WM_STATE_ABOVE, A._NET_WM_STATE_FULLSCREEN, A._NET_WM_WINDOW_TYPE,
            A._NET_WM_WINDOW_TYPE_DESKTOP, A._NET_WM_WINDOW_TYPE_DOCK, A._NET_WM_ICON, A._NET_FRAME_EXTENTS,
            A._NET_CLOSE_WINDOW, A._NET_WM_STRUT, A._NET_WM_STRUT_PARTIAL, A._NET_WM_MOVERESIZE,
            A._GTK_SHOW_WINDOW_MENU,
        };
        set_property(root, A._NET_SUPPORTED, XCB_ATOM_ATOM, supported, ARRAY_SIZE(supported));
    }
    set_one(root, A._NET_NUMBER_OF_DESKTOPS, XCB_ATOM_CARDINAL, 1);
    set_one(root, A._NET_CURRENT_DESKTOP, XCB_ATOM_CARDINAL, 0);
    load_keymap();
    tab_code = keysym_to_keycode(XK_Tab);
    escape_code = keysym_to_keycode(XK_Escape);
    delete_code = keysym_to_keycode(XK_Delete);
    f4_code = keysym_to_keycode(XK_F4);
    l_code = keysym_to_keycode(XK_l);
    /* Alt+Print is SysRq on the same key, in the second column. */
    if (!(print_code = keysym_to_keycode(XK_Print))) print_code = keysym_to_keycode(XK_Sys_Req);
    select_raw_keys();
    {
        xcb_get_modifier_mapping_reply_t *r = REPLY(get_modifier_mapping, xcb_get_modifier_mapping(conn));
        if (r)
        {
            xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(r);
            int per = r->keycodes_per_modifier;
            for (int i = 0; i < per && alt_count < (int)ARRAY_SIZE(alt_codes); i++)
                if (codes[3 * per + i] && !is_alt(codes[3 * per + i])) alt_codes[alt_count++] = codes[3 * per + i];
            free(r);
        }
    }
    static const uint16_t locks[] = {0, XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2, XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2};
    for (size_t i = 0; i < ARRAY_SIZE(locks); i++)
    {
        grab_key(tab_code, XCB_MOD_MASK_1 | locks[i], XCB_GRAB_MODE_ASYNC);
        grab_key(tab_code, XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | locks[i], XCB_GRAB_MODE_ASYNC);
        grab_key(f4_code, XCB_MOD_MASK_1 | locks[i], XCB_GRAB_MODE_ASYNC);
        if (l_code) grab_key(l_code, XCB_MOD_MASK_4 | locks[i], XCB_GRAB_MODE_SYNC);
        for (size_t k = 0; k < ARRAY_SIZE(window_keys); k++)
        {
            const char *version = getenv("WIN4WINE_SHELL_VERSION");
            if (window_keys[k].windows2 && (!version || strcmp(version, "win211"))) continue;
            if ((window_keys[k].code = keysym_to_keycode(window_keys[k].keysym)))
                grab_key(window_keys[k].code, XCB_MOD_MASK_1 | locks[i], XCB_GRAB_MODE_SYNC);
        }
        if (print_code) grab_key(print_code, locks[i], XCB_GRAB_MODE_ASYNC);
        if (print_code) grab_key(print_code, XCB_MOD_MASK_1 | locks[i], XCB_GRAB_MODE_ASYNC);
        /* Task Manager's keys (Ctrl+Alt+Del, Ctrl+Shift+Esc) */
        if (delete_code) grab_key(delete_code, XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | locks[i], XCB_GRAB_MODE_ASYNC);
        grab_key(escape_code, XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_SHIFT | locks[i], XCB_GRAB_MODE_ASYNC);
    }
    /* The Windows key with XP's hotkeys (Win+R, Win+E, ...) and Ctrl+Esc
     * belong to the shell even while a native client has the keyboard; see shell_key. */
    {
        xcb_keycode_t l = keysym_to_keycode(XK_Super_L), r = keysym_to_keycode(XK_Super_R);
        if (l) super_codes[super_count++] = l;
        if (r && r != l) super_codes[super_count++] = r;
    }
    for (int i = 0; i < super_count; i++) grab_key(super_codes[i], XCB_MOD_MASK_ANY, XCB_GRAB_MODE_SYNC);
    for (size_t i = 0; i < ARRAY_SIZE(locks); i++)
        grab_key(escape_code, XCB_MOD_MASK_CONTROL | locks[i], XCB_GRAB_MODE_SYNC);
    /* Print Screen: the screen to the clipboard (screenshot below); the key goes on to Wine. */
    for (size_t i = 0; i < ARRAY_SIZE(volume_keys); i++)
    {
        xcb_keycode_t code = keysym_to_keycode(volume_keys[i].keysym);
        if (!code) continue;
        volume_codes[volume_count].code = code;
        volume_codes[volume_count++].script = volume_keys[i].script;
        grab_key(code, XCB_MOD_MASK_ANY, XCB_GRAB_MODE_ASYNC);
    }
    for (size_t i = 0; i < ARRAY_SIZE(brightness_keys); i++)
    {
        xcb_keycode_t code = keysym_to_keycode(brightness_keys[i].keysym);
        if (!code) continue;
        brightness_codes[brightness_count].code = code;
        brightness_codes[brightness_count++].argument = brightness_keys[i].argument;
        grab_key(code, XCB_MOD_MASK_ANY, XCB_GRAB_MODE_ASYNC);
    }
    /* The work area before any client asks for it */
    {
        xcb_get_geometry_reply_t *g = get_geometry(root);
        if (g)
        {
            area[2] = g->width;
            area[3] = g->height;
            free(g);
        }
    }
    {
        xcb_query_tree_reply_t *tree;
        xcb_window_t *children, *copy;
        int n = query_tree(root, &tree, &children, NULL);
        if (n > 0)
        {
            copy = xmalloc(sizeof(*copy) * n);
            memcpy(copy, children, sizeof(*copy) * n);
            free(tree);
            for (int i = 0; i < n; i++)
            {
                xcb_get_window_attributes_reply_t *a =
                    REPLY(get_window_attributes, xcb_get_window_attributes(conn, copy[i]));
                int viewable = a && a->map_state == XCB_MAP_STATE_VIEWABLE;
                int ordinary = a && !a->override_redirect;
                free(a);
                int show_desktop;
                if (viewable) manage(copy[i]);
                /* Started again in a session: the windows the WM before minimized,
                 * and the proxy's frames that it hid with them (sync_frames
                 * shows a frame again with its window) */
                else if (ordinary && window_kind(copy[i], &show_desktop) == KIND_PROXY) manage(copy[i]);
                else if (ordinary && is_iconic(copy[i])) manage_window(copy[i], 1);
                adopt_framed(copy[i]);
            }
            free(copy);
        }
        else if (n == 0) free(tree);
    }
    workarea();
    {
        const xcb_query_extension_reply_t *randr = xcb_get_extension_data(conn, &xcb_randr_id);
        if (randr && randr->present)
        {
            randr_event = randr->first_event;
            xcb_randr_select_input(conn, root, XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE);
            rescue_windows(); /* notes the monitors there are */
        }
    }
}

static void on_signal(int number)
{
    int saved = errno;
    (void)number;
    running = 0;
    if (wake_write >= 0)
    {
        ssize_t ignored = write(wake_write, "", 1);
        (void)ignored;
    }
    errno = saved;
}

/* Sleep until an X event, a proxy file or a signal arrives.
 *
 * Every change the proxy must see comes from an X event (map, configure,
 * property, focus) or from the proxy's own files, so the bridge state is
 * recomputed only then. Writes happen only when their content changes;
 * the events they cause settle after one more pass. */
static void run(void)
{
    int changes = inotify_init1(IN_NONBLOCK | IN_CLOEXEC), pipe_fds[2], dirty = 2;
    xcb_generic_event_t *next = NULL;
    if (changes < 0 || inotify_add_watch(changes, ipc, IN_CLOSE_WRITE | IN_MOVED_TO) < 0)
    {
        perror("inotify");
        exit(1);
    }
    if (pipe2(pipe_fds, O_NONBLOCK | O_CLOEXEC))
    {
        perror("pipe");
        exit(1);
    }
    wake_write = pipe_fds[1];
    struct sigaction action = {.sa_handler = on_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    while (running)
    {
        xcb_generic_event_t *e;
        while ((e = next ? next : xcb_poll_for_event(conn)))
        {
            next = NULL;
            if (e->response_type)
            {
                xerror = 0;
                handle_event(e);
                forget_asked(0, 0);
                int level = changes_bridge(e);
                if (xerror) level = 2; /* A client may disappear between any two requests. */
                if (level > dirty) dirty = level;
            }
            free(e);
        }
        if (xcb_connection_has_error(conn)) fail("X connection lost");
        {
            char buffer[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
            ssize_t n;
            while ((n = read(changes, buffer, sizeof(buffer))) > 0)
                for (char *p = buffer; p < buffer + n;)
                {
                    struct inotify_event *event = (struct inotify_event *)p;
                    if (event->len)
                    {
                        size_t length = strlen(event->name);
                        if ((length >= 4 && !strcmp(event->name + length - 4, ".cmd")) ||
                            !strcmp(event->name, "frames.tsv"))
                            dirty = 2;
                    }
                    p += sizeof(*event) + event->len;
                }
        }
        if (dirty)
        {
            write_geometry(); /* First: frames follow their clients. */
            if (dirty == 2)
            {
                commands();
                snapshot();
                sync_frames();
            }
            dirty = 0;
        }
        int wait = check_drag(check_settled(wake_input_method(check_cloaked(check_pings()))));
        xcb_flush(conn);
        if ((next = xcb_poll_for_event(conn))) continue; /* Replies to this pass queued more events. */
        if (xcb_connection_has_error(conn)) fail("X connection lost");
        struct pollfd fds[3] = {
            {xcb_get_file_descriptor(conn), POLLIN, 0}, {changes, POLLIN, 0}, {pipe_fds[0], POLLIN, 0}};
        if (poll(fds, 3, wait) < 0 && errno != EINTR)
        {
            perror("poll");
            exit(1);
        }
        if (fds[2].revents)
        {
            char buffer[64];
            while (read(pipe_fds[0], buffer, sizeof(buffer)) > 0) {}
        }
    }
    xcb_disconnect(conn);
}

int main(int argc, char **argv)
{
    const char *ipc_argument = NULL;
    struct stat st;
    char resolved[PATH_MAX];
    redirect = 1;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--ipc") && i + 1 < argc) ipc_argument = argv[++i];
        else if (!strncmp(argv[i], "--ipc=", 6)) ipc_argument = argv[i] + 6;
        else if (!strcmp(argv[i], "--no-composite")) redirect = 0;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help"))
        {
            printf("usage: wm --ipc IPC [--no-composite]\n\n"
                   "Small single-screen X11 WM and file IPC endpoint for the Win32 shell bridge.\n\n"
                   "  --no-composite  leave Wine's windows unredirected\n");
            return 0;
        }
        else
        {
            fprintf(stderr, "usage: wm --ipc IPC [--no-composite]\nwm: unrecognized argument: %s\n", argv[i]);
            return 2;
        }
    }
    started = time(NULL);
    if (!ipc_argument)
    {
        fprintf(stderr, "usage: wm --ipc IPC [--no-composite]\nwm: the following arguments are required: --ipc\n");
        return 2;
    }
    mkdirs(ipc_argument);
    if (!realpath(ipc_argument, resolved))
    {
        perror(ipc_argument);
        return 1;
    }
    if (strlen(resolved) >= sizeof(ipc)) fail("IPC directory path too long");
    snprintf(ipc, sizeof(ipc), "%s", resolved);
    if (stat(ipc, &st) || st.st_uid != getuid() || st.st_mode & 077)
        fail("IPC directory must be owned by this user, mode 0700");
    /* Volume key commands are not waited for. */
    struct sigaction ignore = {.sa_handler = SIG_IGN, .sa_flags = SA_NOCLDWAIT};
    sigaction(SIGCHLD, &ignore, NULL);
    conn = xcb_connect(NULL, &screen_number);
    if (xcb_connection_has_error(conn)) fail("Cannot open the X display");
    setup = xcb_get_setup(conn);
    {
        xcb_screen_iterator_t it = xcb_setup_roots_iterator(setup);
        for (int i = 0; i < screen_number && it.rem; i++) xcb_screen_next(&it);
        screen = it.data;
    }
    root = screen->root;
    setup_wm();
    run();
    return 0;
}
