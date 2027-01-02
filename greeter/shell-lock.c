/* Lock the Windows 7, the ReactOS or the Windows 2000 session behind that shell's own locked screen.
 *
 *   shell-lock --shell win7|reactos|win2k --assets DIR [--lang ja|en] [--grace SECONDS] [--behind] [--switch]
 *   shell-lock --shell win7|reactos|win2k --assets DIR --render OUT.png [--size WxH] [--state STATE]
 *
 * The session supervisor runs it (session/screen.c) as it runs XP's
 * greeter/xp-lock.c, with the same lines on stdin and stdout, when the screen
 * is to be locked; it is not kept waiting (no --standby), so nothing of it
 * stays in memory while the screen is unlocked. Its window covers the screen,
 * the WM keeps it on top (_WIN4WINE_LOCK), and it holds the keyboard and the
 * pointer.
 *
 *   Windows 7 (greeter/w7logon.c, from w4w extract-win7's files): the user's
 *   tile with "Locked", the password field and Switch User, as Win+L shows
 *   them; a user without a password has the small tile instead, and choosing
 *   it unlocks. Switch User shows the display manager's logon screen beside the
 *   session (dm-tool switch-to-greeter), and this one stays locked. With
 *   "ctrl_alt_del": true in the logon screen's configuration,
 *   Ctrl+Alt+Delete is asked for first. The Ease of Access button opens its
 *   window (greeter/w7ease.c).
 *   ReactOS (greeter/rosdialog.c, from w4w extract-reactos's files): msgina's
 *   "Computer Locked", then after Ctrl+Alt+Delete "Unlock Computer" with the
 *   user's name and the password.
 *   Windows 2000 (greeter/w2kdialog.c, from w4w extract-win2k's files): its
 *   msgina's "Computer Locked" and "Unlock Computer" on the winlogon
 *   desktop's colour, in the media's language.
 *
 * PAM checks the password (/etc/pam.d/win4wine-lock, greeter/install.sh), for
 * the session's user only; no Microsoft and no ReactOS code sees it.
 *
 * With --behind a screen saver is starting: the window waits unmapped until
 * the screen saver ends, which within --grace seconds of the start unlocks
 * without a password. Lines on stdin: yield (a screen saver starts over the
 * locked screen), saver-ended, lock (no grace period any more), switch (the
 * logon screen for another user comes next: as --switch, Windows 7's "Please
 * wait..." instead of the locked screen), unlock (the display manager's logon
 * screen let the user back in); on stdout:
 * locked (it holds the keyboard and the pointer), behind. Exit status: 0
 * unlocked, 2 it cannot lock on this machine, any other: it failed.
 *
 * --render draws one STATE (locked, unlock, wrong) into a PNG file, without X.
 *
 * bridge-wm/build.sh builds it into .local/bridge/shell-lock. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "lockpam.h"
#include "rosdialog.h"
#include "w2kdialog.h"
#include "w7ease.h"
#include "w7logon.h"
#include "xwin.h"

#define NAME "win4wine-lock"
#define CARET_BLINK 0.53   /* s, Windows' default */
#define GRAB_RETRY 0.1     /* s between tries to grab */
#define LONGEST 127        /* characters of a password */

static void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_line(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs("shell-lock: ", stderr);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    fflush(stderr);
}

static void report(const char *line)
{
    char *text = g_strdup_printf("%s\n", line);
    if (write(STDOUT_FILENO, text, strlen(text)) < 0) {
        /* The session is gone. */
    }
    g_free(text);
}

static double monotonic(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* A key typed into a field of at most LONGEST characters. */
static void edit(GString *value, const char *name, gunichar character, gboolean ctrl, gboolean alt)
{
    if (!strcmp(name, "BackSpace")) {
        if (value->len)
            g_string_truncate(value, g_utf8_find_prev_char(value->str, value->str + value->len) - value->str);
    } else if (character && printable(character) && !ctrl && !alt && g_utf8_strlen(value->str, -1) < LONGEST)
        g_string_append_unichar(value, character);
}

/* What a key or a click asks for */
typedef enum { NOTHING, CHECK, WRONG, SWITCH } Action;

/* ---- the shells' screens ----------------------------------------------------------------- */

typedef struct Shell Shell;
struct Shell {
    gboolean (*caret_shown)(void);
    void (*set_caret)(gboolean on);
    gboolean (*caret)(void);
    cairo_surface_t *(*render)(int width, int height);
    void (*checking)(gboolean busy);
    void (*wrong)(void);
    void (*reset)(void);
    void (*press)(int width, int height, int x, int y);
    Action (*release)(int width, int height, int x, int y);
    gboolean (*motion)(int width, int height, int x, int y);   /* whether the screen changed */
    Action (*key)(const char *name, gunichar character, gboolean ctrl, gboolean alt, gboolean shift);
    const char *(*secret)(void);
    /* The next frame of what moves while the password is checked; or NULL */
    void (*move)(void);
    /* When (monotonic) the screen wants TICK, INFINITY for never; or both NULL */
    double (*due)(void);
    void (*tick)(int width, int height);
};

static const char *user;
static Display *d;   /* NULL with --render */

/* The user's picture, as Linux keeps it (AccountsService, ~/.face), or NULL. */
static char *user_picture(void)
{
    char *paths[] = {g_build_filename("/var/lib/AccountsService/icons", user, NULL),
                     g_build_filename(g_get_home_dir(), ".face", NULL)};
    char *found = NULL;
    for (int i = 0; i < 2; i++) {
        if (!found && g_file_test(paths[i], G_FILE_TEST_IS_REGULAR))
            found = g_strdup(paths[i]);
        g_free(paths[i]);
    }
    return found;
}

/* Windows 7's locked computer (greeter/w7logon.c). */
static W7Screen *w7;
static W7Ease *w7_ease;          /* the Ease of Access window while it is open */
static gboolean w7_open;         /* the user has no password */
static double w7_tip_at = INFINITY;
static int w7_x, w7_y;           /* the pointer */

/* Whether the user has no password, as passwd says it ("NAME NP ..."). It only
 * chooses the picture: PAM decides, as it does about a password. */
static gboolean without_password(void)
{
    char *argv[] = {"passwd", "-S", (char *)user, NULL}, *text = NULL;
    int status;
    gboolean open = FALSE;
    if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &text, NULL,
                     &status, NULL) && text) {
        char **words = g_strsplit_set(text, " \n", 3);
        open = words[0] && words[1] && !strcmp(words[0], user) && !strcmp(words[1], "NP");
        g_strfreev(words);
    }
    g_free(text);
    return open;
}

static gboolean w7_caret_shown(void)
{
    return !strcmp(w7->focus, "password") && !w7->message && !w7->status && !w7->attention && !w7_ease;
}

static void w7_set_caret(gboolean on)
{
    w7->caret = on;
}

static gboolean w7_caret(void)
{
    return w7->caret;
}

static cairo_surface_t *w7_draw(int width, int height)
{
    cairo_surface_t *surface = w7_render(w7, width, height);
    if (w7_ease) {
        cairo_t *cr = cairo_create(surface);
        w7_ease_draw(w7_ease, cr);
        cairo_destroy(cr);
        cairo_surface_flush(surface);
    }
    return surface;
}

static void w7_checking(gboolean busy)
{
    /* "Welcome" while PAM checks the password */
    w7_set_status(w7, busy);
}

static void w7_move(void)
{
    w7->phase++;
}

static void w7_wrong(void)
{
    if (w7->listing) {
        /* There is a password after all. */
        w7_choose(w7, 0);
        return;
    }
    char *text = w7_string(w7->assets, W7_IDS_WRONG);
    w7_set_message(w7, text);
    g_free(text);
    g_string_truncate(w7->password, 0);
    w7_set(w7->focus, "ok");
}

static void w7_reset(void)
{
    w7->listing = w7_open;
    w7_set_status(w7, FALSE);
    w7_set_attention(w7, w7->secure);
    w7_set_tip(w7, "", 0, 0);
    w7_set(w7->pressed, "");
    w7_ease_free(w7_ease);
    w7_ease = NULL;
}

static void w7_press(int width, int height, int x, int y)
{
    char target[16];
    w7_tip_at = INFINITY;
    w7_set_tip(w7, "", 0, 0);
    if (w7_ease) {
        w7_ease_press(w7_ease, x, y);
        return;
    }
    w7_hit(w7, width, height, x, y, target);
    if (g_str_has_prefix(target, "tile:")) {
        w7_set(w7->focus, "tiles");
        w7_set(w7->pressed, target);
    } else if (*target) {
        w7_set(w7->focus, strcmp(target, "tile") ? target : "password");
        if (strcmp(target, "password"))
            w7_set(w7->pressed, target);
    }
}

static void w7_ease_answer(EaseAnswer answer)
{
    if (d && (answer == EASE_OK || answer == EASE_APPLY))
        xwin_set_key_help(d, w7_ease_key_help(w7_ease));
    if (answer == EASE_OK || answer == EASE_CANCEL) {
        w7_ease_free(w7_ease);
        w7_ease = NULL;
    }
}

static int width, height;

static Action w7_activate(const char *target)
{
    if (!strcmp(target, "submit") || !strcmp(target, "tiles") || g_str_has_prefix(target, "tile:"))
        return CHECK;   /* from the small tile with the empty password */
    if (!strcmp(target, "ok")) {
        w7_set_message(w7, NULL);
        w7_set(w7->focus, "password");
    } else if (!strcmp(target, "switch")) {
        g_string_truncate(w7->password, 0);
        return SWITCH;
    } else if (!strcmp(target, "cancel"))
        w7_reset();
    else if (!strcmp(target, "accessibility")) {
        char *problem = NULL;
        w7_ease = w7_ease_open(w7, width, height, d ? xwin_key_help(d) : 0, &problem);
        if (!w7_ease)
            log_line("no Ease of Access window: %s", problem);
        g_free(problem);
    }
    return NOTHING;
}

static Action w7_release(int width, int height, int x, int y)
{
    char pressed[16], target[16];
    if (w7_ease) {
        w7_ease_answer(w7_ease_release(w7_ease, x, y));
        return NOTHING;
    }
    w7_set(pressed, w7->pressed);
    w7_set(w7->pressed, "");
    w7_hit(w7, width, height, x, y, target);
    return *pressed && !strcmp(target, pressed) ? w7_activate(pressed) : NOTHING;
}

static gboolean w7_motion(int width, int height, int x, int y)
{
    char hover[16];
    w7_x = x, w7_y = y;
    if (w7_ease)
        return w7_ease_motion(w7_ease, x, y);
    w7_hit(w7, width, height, x, y, hover);
    gboolean changed = strcmp(hover, w7->hover) != 0;
    w7_set(w7->hover, hover);
    if (changed) {
        w7_set_tip(w7, "", 0, 0);
        w7_tip_at = monotonic() + W7_TIP_MS / 1000.0;
    }
    return changed;
}

static double w7_due(void)
{
    return w7_tip_at;
}

/* The pointer rested on a button: its tooltip. */
static void w7_tick(int width, int height)
{
    (void)width, (void)height;
    w7_tip_at = INFINITY;
    if (!w7_ease && !w7->status)
        w7_set_tip(w7, w7->hover, w7_x, w7_y);
}

static Action w7_key(const char *name, gunichar character, gboolean ctrl, gboolean alt, gboolean shift)
{
    w7_tip_at = INFINITY;
    w7_set_tip(w7, "", 0, 0);
    if (w7_ease) {
        w7_ease_answer(w7_ease_key(w7_ease, name, shift));
        return NOTHING;
    }
    if (w7->attention && ctrl && alt && is(name, "Delete", "KP_Delete")) {
        w7_set_attention(w7, FALSE);
        return NOTHING;
    }
    if (w7->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            return w7_activate("ok");
        return NOTHING;
    }
    if (is(name, "Tab", "ISO_Left_Tab"))
        w7_tab(w7, !strcmp(name, "ISO_Left_Tab") || shift ? -1 : 1);
    else if (alt && is(name, "w", "W") && (!w7->secure || w7->attention))
        return w7_activate("switch");   /* where that button is */
    else if (is(name, "Return", "KP_Enter")) {
        char focus[16];
        w7_set(focus, w7->focus);
        return w7_activate(is(focus, "password", "submit") ? "submit" : focus);
    } else if (!strcmp(name, "space") && strcmp(w7->focus, "password")) {
        char focus[16];
        w7_set(focus, w7->focus);
        return w7_activate(focus);
    } else if (!strcmp(name, "Escape") && w7->secure && !w7->attention)
        return w7_activate("cancel");
    else if (!strcmp(name, "Escape"))
        g_string_truncate(w7->password, 0);
    else if (!strcmp(w7->focus, "password")) {
        edit(w7->password, name, character, ctrl, alt);
        w7->caret = TRUE;
    }
    return NOTHING;
}

static const char *w7_secret(void)
{
    return w7->password->str;
}

static const Shell WINDOWS7 = {w7_caret_shown, w7_set_caret, w7_caret, w7_draw, w7_checking, w7_wrong,
                               w7_reset, w7_press, w7_release, w7_motion, w7_key, w7_secret, w7_move,
                               w7_due, w7_tick};

/* ReactOS's "Computer Locked" and "Unlock Computer" (greeter/rosdialog.c). */
static RosScreen *ros;

static gboolean ros_caret_shown(void)
{
    return ros->page == ROS_UNLOCK && !ros->message &&
           (ros->focus == ROS_IDC_UNLOCK_USERNAME || ros->focus == ROS_IDC_UNLOCK_PASSWORD);
}

static void ros_set_caret(gboolean on)
{
    ros->caret = on;
}

static gboolean ros_caret(void)
{
    return ros->caret;
}

static cairo_surface_t *ros_draw(int width, int height)
{
    return ros_render(ros, width, height);
}

static void ros_checking(gboolean busy)
{
    (void)busy;
}

static void ros_wrong(void)
{
    char *title = ros_string(ros->assets, ROS_IDS_COMPUTERLOCKED);
    char *text = ros_string(ros->assets, ROS_IDS_LOCKEDWRONGPASSWORD);
    ros_set_message(ros, title, text);
    g_free(title);
    g_free(text);
    g_string_truncate(ros->password, 0);
    ros->focus = ROS_IDC_UNLOCK_PASSWORD;
}

static void ros_reset(void)
{
    ros->page = ROS_LOCKED;
    g_string_truncate(ros->password, 0);
    ros_set_message(ros, NULL, NULL);
    ros->pressed = 0;
    g_string_assign(ros->user, user);
}

static void ros_press(int width, int height, int x, int y)
{
    if (ros->page != ROS_UNLOCK || ros->message)
        return;
    guint32 target = ros_hit(ros, width, height, x, y);
    if (target) {
        ros->focus = target;
        if (target != ROS_IDC_UNLOCK_USERNAME && target != ROS_IDC_UNLOCK_PASSWORD)
            ros->pressed = target;
    }
}

static Action ros_activate(guint32 id)
{
    if (id == ROS_IDOK)
        /* Only the session's user (Windows also lets an administrator log the user off). */
        return !strcmp(ros->user->str, user) ? CHECK : WRONG;
    if (id == ROS_IDCANCEL)
        ros_reset();
    return NOTHING;
}

static Action ros_release(int width, int height, int x, int y)
{
    guint32 pressed = ros->pressed;
    ros->pressed = 0;
    return pressed && ros_hit(ros, width, height, x, y) == pressed ? ros_activate(pressed) : NOTHING;
}

static gboolean ros_motion(int width, int height, int x, int y)
{
    (void)width, (void)height, (void)x, (void)y;
    return FALSE;
}

static Action ros_key(const char *name, gunichar character, gboolean ctrl, gboolean alt, gboolean shift)
{
    if (ros->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            ros_set_message(ros, NULL, NULL);
        return NOTHING;
    }
    if (ros->page == ROS_LOCKED) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            ros->page = ROS_UNLOCK;
            g_string_assign(ros->user, user);
            g_string_truncate(ros->password, 0);
            ros->focus = ROS_IDC_UNLOCK_PASSWORD;
        }
        return NOTHING;
    }
    guint32 order[16];
    int count = ros_tab_order(ros, order, 16);
    if (is(name, "Tab", "ISO_Left_Tab") && count) {
        int step = !strcmp(name, "ISO_Left_Tab") || shift ? -1 : 1, current = 0;
        for (int i = 0; i < count; i++)
            if (order[i] == ros->focus)
                current = i;
        ros->focus = order[((current + step) % count + count) % count];
    } else if (is(name, "Return", "KP_Enter"))
        return ros_activate(ros->focus == ROS_IDCANCEL ? ROS_IDCANCEL : ROS_IDOK);
    else if (!strcmp(name, "Escape"))
        return ros_activate(ROS_IDCANCEL);
    else if (!strcmp(name, "space") && (ros->focus == ROS_IDOK || ros->focus == ROS_IDCANCEL))
        return ros_activate(ros->focus);
    else if (ros->focus == ROS_IDC_UNLOCK_USERNAME || ros->focus == ROS_IDC_UNLOCK_PASSWORD) {
        edit(ros->focus == ROS_IDC_UNLOCK_USERNAME ? ros->user : ros->password, name, character, ctrl, alt);
        ros->caret = TRUE;
    }
    return NOTHING;
}

static const char *ros_secret(void)
{
    return ros->password->str;
}

static const Shell REACTOS = {ros_caret_shown, ros_set_caret, ros_caret, ros_draw, ros_checking, ros_wrong,
                              ros_reset, ros_press, ros_release, ros_motion, ros_key, ros_secret, NULL, NULL, NULL};

/* Windows 2000's "Computer Locked" and "Unlock Computer" (greeter/w2kdialog.c). */
static W2kScreen *w2k;

static gboolean w2k_caret_shown(void)
{
    return w2k->page == W2K_UNLOCK && !w2k->message && !w2k->authenticating &&
           (w2k->focus == W2K_IDC_UNLOCK_USERNAME || w2k->focus == W2K_IDC_UNLOCK_PASSWORD);
}

static void w2k_set_caret(gboolean on)
{
    w2k->caret = on;
}

static gboolean w2k_caret(void)
{
    return w2k->caret;
}

static cairo_surface_t *w2k_draw(int width, int height)
{
    return w2k_render(w2k, width, height);
}

static void w2k_checking(gboolean busy)
{
    w2k->authenticating = busy;
}

static void w2k_wrong(void)
{
    /* Inferred: the locked dialog's caption string over msgina's wrong unlock password. */
    w2k_set_message(w2k, w2k_string(w2k->assets, W2K_IDS_LOCKED), w2k_string(w2k->assets, W2K_IDS_UNLOCK_WRONG));
    g_string_truncate(w2k->password, 0);
    w2k->focus = W2K_IDC_UNLOCK_PASSWORD;
}

static void w2k_reset(void)
{
    w2k->page = W2K_LOCKED;
    w2k_place(w2k, W2K_LOCKED);
    w2k_place(w2k, W2K_UNLOCK);
    g_string_truncate(w2k->password, 0);
    w2k_set_message(w2k, NULL, NULL);
    w2k->pressed = 0;
    w2k->authenticating = FALSE;
    g_string_assign(w2k->user, user);
}

static void w2k_press(int width, int height, int x, int y)
{
    if (w2k->message) {
        w2k->message_pressed = w2k_message_ok_hit(w2k, width, height, x, y);
        return;
    }
    if (w2k_drag_press(w2k, width, height, x, y))
        return;
    if (w2k->page != W2K_UNLOCK)
        return;
    guint32 target = w2k_hit(w2k, width, height, x, y);
    if (target) {
        w2k->focus = target;
        if (target != W2K_IDC_UNLOCK_USERNAME && target != W2K_IDC_UNLOCK_PASSWORD)
            w2k->pressed = target;
    }
}

/* The user's full name (the first field of the password entry's comment), or "". */
static char *full_name(void)
{
    struct passwd *entry = getpwnam(user);
    char *name = g_strdup(entry && entry->pw_gecos ? entry->pw_gecos : "");
    name[strcspn(name, ",")] = 0;
    return name;
}

/* msgina's string NUMBER with its %s filled in: the computer's name, the
 * user's name, and the full name where the string has room for it. */
static char *w2k_locked_by(guint32 number)
{
    const char *format = w2k_string(w2k->assets, number);
    char *full = full_name();
    const char *names[3] = {w2k->domain, user, full};
    GString *out = g_string_new(NULL);
    int used = 0;
    for (const char *p = format; *p; p++)
        if (p[0] == '%' && p[1] == 's' && used < 3) {
            g_string_append(out, names[used++]);
            p++;
        } else
            g_string_append_c(out, *p);
    g_free(full);
    return g_string_free(out, FALSE);
}

static Action w2k_activate(guint32 id)
{
    if (id == W2K_IDOK) {
        if (!strcmp(w2k->user->str, user))
            return CHECK;
        /* Another user: msgina's "This computer is locked. Only USER or an
         * administrator can unlock it." (Windows also lets an administrator
         * log the user off; here only the session's user unlocks.) */
        char *text = w2k_locked_by(W2K_IDS_LOCKED_OTHER);
        w2k_set_message(w2k, w2k_string(w2k->assets, W2K_IDS_LOCKED), text);
        g_free(text);
        g_string_truncate(w2k->password, 0);
    } else if (id == W2K_IDCANCEL)
        w2k_reset();
    return NOTHING;
}

static Action w2k_release(int width, int height, int x, int y)
{
    if (w2k_drag_release(w2k))
        return NOTHING;
    if (w2k->message) {
        gboolean held = w2k->message_pressed;
        w2k->message_pressed = FALSE;
        if (held && w2k_message_ok_hit(w2k, width, height, x, y))
            w2k_set_message(w2k, NULL, NULL);
        return NOTHING;
    }
    guint32 pressed = w2k->pressed;
    w2k->pressed = 0;
    return pressed && w2k_hit(w2k, width, height, x, y) == pressed ? w2k_activate(pressed) : NOTHING;
}

static gboolean w2k_motion(int width, int height, int x, int y)
{
    (void)width, (void)height;
    return w2k_drag_motion(w2k, x, y);
}

static Action w2k_key(const char *name, gunichar character, gboolean ctrl, gboolean alt, gboolean shift)
{
    if (w2k->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            w2k_set_message(w2k, NULL, NULL);
        return NOTHING;
    }
    if (w2k->page == W2K_LOCKED) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            w2k->page = W2K_UNLOCK;
            g_string_assign(w2k->user, user);
            g_string_truncate(w2k->password, 0);
            w2k->focus = W2K_IDC_UNLOCK_PASSWORD;
        }
        return NOTHING;
    }
    guint32 order[16];
    int count = w2k_tab_order(w2k, order, 16);
    if (is(name, "Tab", "ISO_Left_Tab") && count) {
        int step = !strcmp(name, "ISO_Left_Tab") || shift ? -1 : 1, current = 0;
        for (int i = 0; i < count; i++)
            if (order[i] == w2k->focus)
                current = i;
        w2k->focus = order[((current + step) % count + count) % count];
    } else if (is(name, "Return", "KP_Enter"))
        return w2k_activate(w2k->focus == W2K_IDCANCEL ? W2K_IDCANCEL : W2K_IDOK);
    else if (!strcmp(name, "Escape"))
        return w2k_activate(W2K_IDCANCEL);
    else if (!strcmp(name, "space") && (w2k->focus == W2K_IDOK || w2k->focus == W2K_IDCANCEL))
        return w2k_activate(w2k->focus);
    else if (w2k->focus == W2K_IDC_UNLOCK_USERNAME || w2k->focus == W2K_IDC_UNLOCK_PASSWORD) {
        edit(w2k->focus == W2K_IDC_UNLOCK_USERNAME ? w2k->user : w2k->password, name, character, ctrl, alt);
        w2k->caret = TRUE;
    }
    return NOTHING;
}

static const char *w2k_secret(void)
{
    return w2k->password->str;
}

static const Shell WINDOWS2000 = {w2k_caret_shown, w2k_set_caret, w2k_caret, w2k_draw, w2k_checking, w2k_wrong,
                                  w2k_reset, w2k_press, w2k_release, w2k_motion, w2k_key, w2k_secret,
                                  NULL, NULL, NULL};

/* msgina's IDS_LOCKMSG with the computer's and the user's names for its two %s. */
static char *lock_message(const char *format, const char *domain)
{
    GString *out = g_string_new(NULL);
    const char *names[2] = {domain, user};
    int used = 0;
    for (const char *p = format; *p; p++)
        if (p[0] == '%' && p[1] == 's' && used < 2) {
            g_string_append(out, names[used++]);
            p++;
        } else
            g_string_append_c(out, *p);
    return g_string_free(out, FALSE);
}

/* The shell's screen, with fontconfig pointed at its fonts; NULL with *PROBLEM. */
static const Shell *load(const char *name, const char *assets, const char *lang, const char *config, char **problem)
{
    const char *xdg = g_getenv("XDG_CACHE_HOME");
    char *cache = xdg && *xdg ? g_build_filename(xdg, "win4wine/lock", NULL)
                              : g_build_filename(g_get_home_dir(), ".cache/win4wine/lock", NULL);
    const Shell *shell = NULL;
    if (!strcmp(name, "win7")) {
        W7Assets *a = w7_assets_open(assets, cache, problem);
        if (a) {
            char *picture = user_picture(), *text = NULL;
            w7 = w7_screen_new(a, user, picture, NULL, 0);
            w7->locked = TRUE;
            w7->full = full_name();
            /* As the logon screen's setting, which the lock screen has none of its own for */
            g_file_get_contents(config, &text, NULL, NULL);
            w7->secure = w7_secure(text);
            g_free(text);
            w7_open = without_password();
            w7_reset();
            g_free(picture);
            shell = &WINDOWS7;
        }
    } else if (!strcmp(name, "win2k")) {
        W2kAssets *a = w2k_assets_open(assets, lang, cache, problem);
        if (a) {
            char host[256] = "";
            gethostname(host, sizeof(host) - 1);
            char *dot = strchr(host, '.');
            if (dot)
                *dot = 0;
            char *domain = g_utf8_strup(host, -1);
            w2k = w2k_screen_new(a, user, domain);
            w2k->page = W2K_LOCKED;
            char *full = full_name();
            g_free(w2k->lock_message);
            /* "DOMAIN\\user (Full Name) or an administrator can unlock this computer." */
            w2k->lock_message = w2k_locked_by(*full ? W2K_IDS_LOCKED_BY_FULL : W2K_IDS_LOCKED_BY);
            g_free(full);
            g_free(domain);
            shell = &WINDOWS2000;
        }
    } else {
        RosAssets *a = ros_assets_open(assets, lang, cache, problem);
        if (a) {
            char host[256] = "";
            gethostname(host, sizeof(host) - 1);
            char *dot = strchr(host, '.');
            if (dot)
                *dot = 0;
            char *domain = g_utf8_strup(host, -1);
            ros = ros_screen_new(a, user, domain);
            ros->page = ROS_LOCKED;
            char *format = ros_string(a, ROS_IDS_LOCKMSG);
            ros->lock_message = lock_message(format, domain);
            g_free(format);
            g_free(domain);
            shell = &REACTOS;
        }
    }
    g_free(cache);
    return shell;
}

/* ---- the window ---------------------------------------------------------------------------- */

static const Shell *shell;
static Window root, window;
static Pixmap pixmap;
static gboolean shown, grabbed, reported;
static double started, grace, caret_at;

/* Switch User in Windows 7: no lock page before the logon screen, nor on the
 * way back. "Please wait..." until the logon screen's virtual terminal is on
 * the monitor, then black: what shows for a moment when the user is back, until
 * the session is unlocked. The screen is locked all the time; a key or a click
 * brings the lock page, and so does a switch or an unlock that does not come. */
#define SWITCH_DEAF 1.5      /* seconds: keys and buttons still held from the request */
#define SWITCH_WAIT 15.0     /* for the logon screen to take over */
#define RETURN_WAIT 4.0      /* back here, for the unlock */
#define AWAY_CHECK 0.5
static enum { STAY, LEAVING, AWAY, BACK } switching;
static double switch_at, switch_check;   /* when this state began; when to look next */

static void draw(void)
{
    cairo_surface_t *surface = shell->render(width, height);
    xwin_put_rows(d, pixmap, surface, 0, height);
    cairo_surface_destroy(surface);
    XSetWindowBackgroundPixmap(d, window, pixmap);
    XClearWindow(d, window);
    XFlush(d);
}

static void grab(void)
{
    int keyboard = XGrabKeyboard(d, window, True, GrabModeAsync, GrabModeAsync, CurrentTime);
    int pointer = XGrabPointer(d, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                               GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
    /* Another program may hold one, such as an open menu: it lets go when it
     * notices that it lost the focus. */
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    XFlush(d);
    grabbed = keyboard == GrabSuccess && pointer == GrabSuccess;
    if (grabbed && !reported) {
        reported = TRUE;
        report("locked");
    }
}

static void ungrab(void)
{
    XUngrabKeyboard(d, CurrentTime);
    XUngrabPointer(d, CurrentTime);
    grabbed = FALSE;
}

/* Caps Lock's warning, on Windows 7's screen only; whether it changed. */
static gboolean caps_lock(void)
{
    gboolean on = w7 && xwin_caps_lock(d), changed = w7 && on != w7->caps_lock;
    if (changed)
        w7->caps_lock = on;
    return changed;
}

/* Whether another virtual terminal is on the monitor: the logon screen's. */
static gboolean elsewhere(void)
{
    const char *own = g_getenv("XDG_VTNR");
    char *active = NULL;
    gboolean other = FALSE;
    if (own && *own && g_file_get_contents("/sys/class/tty/tty0/active", &active, NULL, NULL)) {
        char *mine = g_strdup_printf("tty%s", own);
        other = strcmp(g_strstrip(active), mine) != 0;
        g_free(mine);
    }
    g_free(active);
    return other;
}

static void show_black(void)
{
    XSetWindowBackground(d, window, BlackPixel(d, DefaultScreen(d)));
    XClearWindow(d, window);
    XFlush(d);
}

static void switch_to(int state)
{
    switching = state;
    switch_at = monotonic();
    switch_check = switch_at + (state == LEAVING ? W7_WAIT_MS / 1000.0 : AWAY_CHECK);
}

static void switch_begin(void)
{
    if (!w7 || !shown)
        return;
    shell->reset();
    w7_set_wait(w7);
    switch_to(LEAVING);
    draw();
}

static void switch_end(void)
{
    switching = STAY;
    shell->reset();
    caps_lock();
    draw();
}

/* At switch_check. */
static void switch_look(void)
{
    gboolean away = elsewhere();
    double since = monotonic() - switch_at;
    if (away && switching != AWAY) {
        switch_to(AWAY);
        show_black();
    } else if (!away && switching == AWAY)
        switch_to(BACK);
    else if (!away && since > (switching == BACK ? RETURN_WAIT : SWITCH_WAIT))
        switch_end();
    else if (switching == LEAVING) {
        shell->move();
        draw();
        switch_check = monotonic() + W7_WAIT_MS / 1000.0;
    } else
        switch_check = monotonic() + AWAY_CHECK;
}

/* LEAVE: for Switch User, with its picture from the first moment. */
static void front(gboolean leave)
{
    shell->reset();
    caps_lock();
    if (leave && w7) {
        w7_set_wait(w7);
        switch_to(LEAVING);
    }
    draw();
    XMapWindow(d, window);
    XRaiseWindow(d, window);
    shown = TRUE;
    grab();
}

static void behind(void)
{
    switching = STAY;
    ungrab();
    XUnmapWindow(d, window);
    XFlush(d);
    shown = FALSE;
    report("behind");
}

/* The display manager's logon screen beside this session (LightDM). */
static void switch_user(void)
{
    char *tool = g_find_program_in_path("dm-tool");
    if (!tool) {
        log_line("no dm-tool: Switch User does nothing");
        return;
    }
    char *argv[] = {tool, "switch-to-greeter", NULL};
    GError *error = NULL;
    if (!g_spawn_async(NULL, argv, NULL, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL,
                       NULL, &error)) {
        log_line("cannot run dm-tool: %s", error->message);
        g_error_free(error);
    } else
        switch_begin();
    g_free(tool);
}

/* PAM's check in a thread, so that the screen can move meanwhile */
typedef struct {
    char *secret;
    gboolean right;
    gint done;
} Check;

static gpointer checking(gpointer data)
{
    Check *check = data;
    check->right = pam_check(user, check->secret);
    g_atomic_int_set(&check->done, 1);
    return NULL;
}

/* What a key or a click asked for; TRUE when the screen is unlocked. */
static gboolean act(Action action)
{
    if (action == CHECK) {
        shell->checking(TRUE);
        draw();
        Check check = {.secret = g_strdup(shell->secret())};
        if (shell->move) {
            GThread *thread = g_thread_new("pam", checking, &check);
            for (;;) {
                g_usleep(W7_WAIT_MS * 1000);
                if (g_atomic_int_get(&check.done))
                    break;
                shell->move();
                draw();
            }
            g_thread_join(thread);
        } else
            checking(&check);
        memset(check.secret, 0, strlen(check.secret));
        g_free(check.secret);
        if (check.right)
            return TRUE;
        shell->checking(FALSE);
        shell->wrong();
    } else if (action == WRONG)
        shell->wrong();
    else if (action == SWITCH) {
        switch_user();
        if (switching)
            return FALSE;
    }
    draw();
    return FALSE;
}

static int signal_pipe[2];

static void on_signal(int number)
{
    (void)number;
    char byte = 1;
    if (write(signal_pipe[1], &byte, 1) < 0) {
        /* already woken */
    }
}

static int run(gboolean start_behind, gboolean start_switching)
{
    int input = STDIN_FILENO;
    gboolean saver_ended = FALSE;
    GString *buffered = g_string_new(NULL);

    if (start_behind)
        report("behind");
    else
        front(start_switching);
    for (;;) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (!shown)
                continue;
            if (switching && e.type != VisibilityNotify) {
                if ((e.type == KeyPress || e.type == ButtonPress) && monotonic() - switch_at > SWITCH_DEAF)
                    switch_end();
                continue;
            }
            Action action = NOTHING;
            if (e.type == KeyPress) {
                unsigned int character, state = e.xkey.state;
                const char *name = xwin_key(d, &e.xkey, &character);
                action = shell->key(name, character, (state & ControlMask) != 0, (state & Mod1Mask) != 0,
                                    (state & ShiftMask) != 0);
                caps_lock();
                draw();
            } else if (e.type == KeyRelease) {
                if (caps_lock())
                    draw();
            } else if ((e.type == ButtonPress || e.type == ButtonRelease) && e.xbutton.button == 1) {
                if (e.type == ButtonPress)
                    shell->press(width, height, e.xbutton.x_root, e.xbutton.y_root);
                else
                    action = shell->release(width, height, e.xbutton.x_root, e.xbutton.y_root);
                draw();
            } else if (e.type == MotionNotify) {
                /* Only the last of the motions that wait, up to another event. */
                XEvent next;
                while (XPending(d) && (XPeekEvent(d, &next), next.type == MotionNotify))
                    XNextEvent(d, &e);
                if (shell->motion(width, height, e.xmotion.x_root, e.xmotion.y_root))
                    draw();
            } else if (e.type == VisibilityNotify && e.xvisibility.state != VisibilityUnobscured) {
                XRaiseWindow(d, window);
                XFlush(d);
            }
            if (action != NOTHING && act(action))
                return 0;
        }
        double now = monotonic();
        if (switching && now >= switch_check)
            switch_look();
        if (shown && !switching && now >= caret_at) {
            caret_at = now + CARET_BLINK;
            if (shell->caret_shown()) {
                shell->set_caret(!shell->caret());
                draw();
            }
        }
        if (shown && !switching && shell->due && now >= shell->due()) {
            shell->tick(width, height);
            draw();
        }
        double wait = MAX(0.0, (switching ? switch_check
                                : shown && shell->due ? MIN(caret_at, shell->due()) : caret_at) - now);
        if (shown && !grabbed)
            wait = MIN(wait, GRAB_RETRY);
        struct pollfd fds[3] = {{ConnectionNumber(d), POLLIN, 0}, {signal_pipe[0], POLLIN, 0}, {input, POLLIN, 0}};
        int ready = poll(fds, input >= 0 ? 3 : 2, (int)ceil(wait * 1000));
        if (ready < 0 && errno != EINTR)
            return 1;
        if (ready > 0 && (fds[0].revents & (POLLERR | POLLHUP)))
            return 1;   /* the X server is gone */
        if (ready > 0 && (fds[1].revents & POLLIN))
            /* The session ends (or the lock is to be started again: screen.c
             * starts another for a lock screen that ends while locked). */
            return 1;
        if (shown && !grabbed)
            grab();
        if (ready > 0 && input >= 0 && (fds[2].revents & (POLLIN | POLLHUP | POLLERR))) {
            char data[4096];
            ssize_t n = read(input, data, sizeof(data));
            if (n <= 0)
                /* The supervisor is gone; the screen stays locked until it is unlocked. */
                input = -1;
            else
                g_string_append_len(buffered, data, n);
            char *newline;
            while ((newline = memchr(buffered->str, '\n', buffered->len))) {
                char *line = g_strstrip(g_strndup(buffered->str, newline - buffered->str));
                g_string_erase(buffered, 0, newline - buffered->str + 1);
                if (!strcmp(line, "yield") && shown)
                    behind();
                else if (!strcmp(line, "saver-ended") && !shown)
                    saver_ended = TRUE;
                else if (!strcmp(line, "lock")) {
                    grace = 0;
                    if (!shown)
                        front(FALSE);
                } else if (!strcmp(line, "switch") && !switching)
                    switch_begin();
                else if (!strcmp(line, "unlock")) {
                    g_free(line);
                    return 0;
                }
                g_free(line);
            }
            if (saver_ended) {
                saver_ended = FALSE;
                if (monotonic() - started < grace)
                    return 0;
                front(FALSE);
            }
        }
    }
}

int main(int argc, char **argv)
{
    char *shell_name = NULL, *assets = NULL, *lang = NULL, *render_file = NULL, *size = NULL, *state = NULL,
         *user_option = NULL, *config = NULL, *problem = NULL;
    int dpi = 96;
    gboolean start_behind = FALSE, start_switching = FALSE;
    GOptionEntry entries[] = {
        {"shell", 0, 0, G_OPTION_ARG_STRING, &shell_name, "win7, reactos or win2k", "SHELL"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets, "the shell's extracted files", "DIR"},
        {"lang", 0, 0, G_OPTION_ARG_STRING, &lang, "ReactOS's or Windows 2000's dialogs' language (ja or en)", "LANG"},
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "not used: the screens are drawn at 96 DPI", "N"},
        {"grace", 0, 0, G_OPTION_ARG_DOUBLE, &grace, "seconds in which the screen saver's end unlocks", "SECONDS"},
        {"behind", 0, 0, G_OPTION_ARG_NONE, &start_behind, "a screen saver is starting", NULL},
        {"switch", 0, 0, G_OPTION_ARG_NONE, &start_switching, "Windows 7: the logon screen comes next", NULL},
        {"render", 0, 0, G_OPTION_ARG_FILENAME, &render_file, "draw STATE into a PNG file", "OUT.png"},
        {"size", 0, 0, G_OPTION_ARG_STRING, &size, "the size to draw (1024x768)", "WxH"},
        {"state", 0, 0, G_OPTION_ARG_STRING, &state, "locked, unlock or wrong", "STATE"},
        {"user", 0, 0, G_OPTION_ARG_FILENAME, &user_option, "the user's name", "NAME"},
        {"config", 0, 0, G_OPTION_ARG_FILENAME, &config, "the logon screen's configuration (" W7_CONFIG ")", "FILE"},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    /* Pango's fallback fonts follow the language, as in the Python version */
    setlocale(LC_CTYPE, "");
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;
    g_option_context_set_summary(context, "Lock the Windows 7, the ReactOS or the Windows 2000 session behind that "
                                          "shell's own locked screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || !shell_name || !assets ||
        (strcmp(shell_name, "win7") && strcmp(shell_name, "reactos") && strcmp(shell_name, "win2k")) ||
        (state && strcmp(state, "locked") && strcmp(state, "unlock") && strcmp(state, "wrong"))) {
        fprintf(stderr, "%s\nusage: shell-lock --shell win7|reactos|win2k --assets DIR [--lang ja|en] "
                        "[--grace SECONDS] [--behind]\n", error ? error->message : "");
        return 2;
    }
    struct passwd *entry = getpwuid(getuid());
    user = user_option ? user_option : entry ? entry->pw_name : "?";

    shell = load(shell_name, assets, lang ? lang : "en", config ? config : W7_CONFIG, &problem);
    if (!shell) {
        log_line("cannot draw the lock screen: %s", problem ? problem : "?");
        return 2;
    }
    if (render_file) {
        int w = 1024, h = 768;
        if (size && sscanf(size, "%dx%d", &w, &h) != 2)
            return 2;
        width = w, height = h;
        if (state && strcmp(state, "locked"))
            shell->key("Delete", 0, TRUE, TRUE, FALSE);
        if (state && !strcmp(state, "wrong"))
            shell->wrong();
        cairo_surface_t *surface = shell->render(w, h);
        return cairo_surface_write_to_png(surface, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }
    char *pam_file = g_build_filename("/etc/pam.d", LOCK_SERVICE, NULL);
    if (!g_file_test(pam_file, G_FILE_TEST_IS_REGULAR)) {
        log_line("%s is missing (greeter/install.sh): no lock screen", pam_file);
        return 2;
    }

    /* Signals end the loop through this pipe, so that the grabs are let go of. */
    if (pipe2(signal_pipe, O_CLOEXEC | O_NONBLOCK))
        return 1;
    struct sigaction action = {.sa_handler = on_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (!(d = XOpenDisplay(NULL))) {
        log_line("cannot open the display");
        return 1;
    }
    XSetErrorHandler(xwin_ignore_error);
    int screen = DefaultScreen(d), depth = DefaultDepth(d, screen);
    root = RootWindow(d, screen);
    width = DisplayWidth(d, screen), height = DisplayHeight(d, screen);
    XSetWindowAttributes attributes = {
        .override_redirect = True, .background_pixel = 0,
        .event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask |
                      VisibilityChangeMask};
    window = XCreateWindow(d, root, 0, 0, width, height, 0, depth, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixel | CWEventMask, &attributes);
    XStoreName(d, window, NAME);
    XClassHint class_hint = {NAME, "Win4wineLock"};
    XSetClassHint(d, window, &class_hint);
    long one = 1;
    XChangeProperty(d, window, XInternAtom(d, "_WIN4WINE_LOCK", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&one, 1);
    pixmap = XCreatePixmap(d, root, width, height, depth);
    started = monotonic();
    caret_at = started + CARET_BLINK;

    int status = run(start_behind, start_switching);
    xwin_restore_key_help(d);
    ungrab();
    XDestroyWindow(d, window);
    XSync(d, False);
    return status;
}
