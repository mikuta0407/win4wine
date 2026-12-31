/* Windows 2000's "Windows Security" dialog, which Ctrl+Alt+Delete opens in
 * the Windows 2000 shell's session. After yuyukkuri's session/win2k-security.py
 * in PR #14.
 *
 *   win2k-security --ipc DIR [--logon-time SECONDS]
 *
 * The WM (bridge-wm/wm.c) runs it for Ctrl+Alt+Delete when the session's shell
 * is Windows 2000's; the other shells' Ctrl+Alt+Delete stays Task Manager.
 * msgina's dialog 1800 (greeter/w2kdialog.c) over the winlogon desktop's
 * colour, with who is logged on and since when (DIR's WM started with the
 * session: its --logon-time). Its buttons:
 *
 *   Lock Computer    the session's lock screen (shell-lock --shell win2k),
 *                    asked for in DIR/lock-request as Win+L does
 *   Log Off...       msgina's "Log Off Windows" (2250), then the session ends
 *   Shut Down...     msgina's Shut Down dialog with the session's choices
 *   Change Password  on XP, msgina's Change Password dialog, which changes the
 *                    Linux password through passwd; else passwd in a terminal
 *   Task Manager     Wine's, as other shells' Ctrl+Alt+Delete
 *   Cancel           back to the desktop
 *
 * Log off, shut down, restart and Task Manager go to the session's proxy
 * (bridge-wm/proxy.c) in DIR/shellkeys.tsv, which ends the session with
 * ExitWindowsEx as the Start menu's commands do. The files are the session
 * prefix's (win2k-shell.json's "assets" and "lang"). For tests: --assets DIR
 * [--lang LANG] stands for them, and --render OUT.png --size WxH [--page
 * security|logoff|shutdown] draws the dialog without a display.
 *
 * --xp --assets DIR is XP's with its Welcome screen turned off (the WM runs it
 * so): XP's msgina over the user's desktop (WINEPREFIX's wallpaper), and Task
 * Manager instead when it has no such dialog.
 *
 * bridge-wm/build.sh builds it into .local/bridge/win2k-security. */
#define _GNU_SOURCE
#include <glib-unix.h>
#include <glib.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "passwd.h"
#include "w2kdialog.h"
#include "wallpaper.h"
#include "xwin.h"

#define NAME "win2k-security"

static W2kScreen *screen;
static Display *d;
static Window window;
static XwinFrame frame;
static int width, height;
static char *ipc;
static GMainLoop *loop;
static gboolean xp;
static gboolean changed_password;   /* the message box says so: OK goes back */

/* DATA into DIR/NAME through a temporary file, as the WM writes there. */
static gboolean write_ipc(const char *name, const char *data)
{
    char *temporary = g_strdup_printf("%s/%s.security", ipc, name), *target = g_build_filename(ipc, name, NULL);
    gboolean done = g_file_set_contents(temporary, data, -1, NULL) && !rename(temporary, target);
    if (!done)
        fprintf(stderr, NAME ": cannot write %s\n", target);
    g_free(temporary);
    g_free(target);
    return done;
}

/* "NUMBER KIND" for the proxy, which acts on a number it has not seen yet:
 * one far from the WM's own count, which starts at 1 with the session. */
static gboolean tell_proxy(const char *kind)
{
    char *line = g_strdup_printf("%u %s\n", (1u << 30) + (unsigned)(g_get_real_time() / 1000 % (1u << 30)), kind);
    gboolean done = write_ipc("shellkeys.tsv", line);
    g_free(line);
    return done;
}

static void change_password(void)
{
    /* The user's terminal with passwd, which asks for the old password first. */
    static const char *const terminals[] = {"x-terminal-emulator", "xterm", "gnome-terminal", "konsole",
                                            "xfce4-terminal"};
    for (gsize i = 0; i < G_N_ELEMENTS(terminals); i++) {
        char *found = g_find_program_in_path(terminals[i]);
        if (!found)
            continue;
        const char *argv[] = {found, "-e", "passwd", NULL};
        g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
        g_free(found);
        return;
    }
    fputs(NAME ": no terminal for passwd\n", stderr);
}

static void leave(void)
{
    if (loop)
        g_main_loop_quit(loop);
}

static void go(W2kPage page, guint32 focus)
{
    /* What Windows Security opens shows over it. */
    if (page == W2K_SECURITY && screen->under == W2K_SECURITY)
        w2k_close_over(screen, focus);
    else if (screen->page == W2K_SECURITY && page != W2K_SECURITY)
        w2k_open_over(screen, page, focus);
    else
        w2k_turn_to(screen, page, focus);
    screen->combo_open = FALSE;
}

static void clear_passwords(void)
{
    for (int i = 0; i < 3; i++) {
        memset(screen->change[i]->str, 0, screen->change[i]->len);
        g_string_truncate(screen->change[i], 0);
    }
}

static void draw(void);

static void try_change(void)
{
    W2kScreen *s = screen;
    char *problem = NULL;
    if (strcmp(s->change[1]->str, s->change[2]->str)) {
        w2k_set_message(s, "Change Password",
                        "The two new passwords differ.");
        g_string_truncate(s->change[1], 0);
        g_string_truncate(s->change[2], 0);
        s->focus = W2K_IDC_NEW_PASSWORD;
        return;
    }
    draw();   /* XP greys nothing meanwhile */
    changed_password = password_change(s->change[0]->str, s->change[1]->str, &problem);
    if (changed_password)
        w2k_set_information(s, "Change Password", "The password is changed.");
    else
        w2k_set_message(s, "Change Password", problem);
    g_free(problem);
    clear_passwords();
    s->focus = W2K_IDC_OLD_PASSWORD;
}

static void close_message(void)
{
    w2k_set_message(screen, NULL, NULL);
    if (changed_password)
        go(W2K_SECURITY, W2K_IDC_CHANGE_PASSWORD);
    changed_password = FALSE;
}

static void activate(guint32 id)
{
    W2kScreen *s = screen;
    if (s->page == W2K_SECURITY) {
        switch (id) {
        case W2K_IDC_LOCK:
            write_ipc("lock-request", "lock\n");
            leave();
            break;
        case W2K_IDC_LOGOFF:
            go(W2K_LOGOFF, W2K_IDOK);
            break;
        case W2K_IDC_SHUTDOWN_DIALOG:
            go(W2K_SHUTDOWN, W2K_IDC_ACTION);
            break;
        case W2K_IDC_CHANGE_PASSWORD:
            if (xp && w2k_has_password_page(s)) {
                clear_passwords();
                go(W2K_PASSWORD, W2K_IDC_OLD_PASSWORD);
            } else {
                change_password();
                leave();
            }
            break;
        case W2K_IDC_TASK_MANAGER:
            tell_proxy("task-manager");
            leave();
            break;
        case W2K_IDCANCEL:
            leave();
            break;
        }
    } else if (id == W2K_IDCANCEL) {
        clear_passwords();
        go(W2K_SECURITY, s->page == W2K_LOGOFF ? W2K_IDC_LOGOFF
                         : s->page == W2K_PASSWORD ? W2K_IDC_CHANGE_PASSWORD : W2K_IDC_SHUTDOWN_DIALOG);
    } else if (id == W2K_IDOK && s->page == W2K_PASSWORD)
        try_change();
    else if (id == W2K_IDOK && s->page == W2K_LOGOFF) {
        tell_proxy("logoff");
        leave();
    } else if (id == W2K_IDOK && s->page == W2K_SHUTDOWN) {
        guint32 action = s->actions[s->action][0];
        tell_proxy(action == W2K_IDS_LOGOFF_USER ? "logoff" : action == W2K_IDS_RESTART ? "reboot" : "shutdown");
        leave();
    }
}

static void key(const char *name, gunichar character, unsigned int state)
{
    W2kScreen *s = screen;
    gboolean alt = state & Mod1Mask;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            close_message();
        return;
    }
    if (!alt && !is(name, "Return", "KP_Enter") && !is(name, "Escape", "Tab") &&
        w2k_edit_key(s, name, character, state & ControlMask, state & ShiftMask))
        return;
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        if (is(name, "Up", "Down"))
            s->combo_highlight = CLAMP(s->combo_highlight + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
        else if (is(name, "Return", "KP_Enter")) {
            s->action = s->combo_highlight;
            s->combo_open = FALSE;
        } else if (is(name, "Escape", "Tab") || !strcmp(name, "ISO_Left_Tab"))
            s->combo_open = FALSE;
        return;
    }
    if (is(name, "Tab", "ISO_Left_Tab")) {
        guint32 order[32];
        int count = w2k_tab_order(s, order, 32), at = 0;
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1;
        for (int i = 0; i < count; i++)
            if (order[i] == s->focus)
                at = i;
        if (count)
            w2k_set_focus(s, order[((at + step) % count + count) % count]);
    } else if (is(name, "Return", "KP_Enter"))
        /* The focused button; the default (OK) from the drop-down and the fields. */
        activate(s->focus == W2K_IDC_ACTION || w2k_field(s) ? W2K_IDOK : s->focus);
    else if (!strcmp(name, "space") && s->focus != W2K_IDC_ACTION)
        activate(s->focus);
    else if (!strcmp(name, "Escape"))
        activate(W2K_IDCANCEL);
    else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION &&
             (!strcmp(name, "F4") || (alt && is(name, "Down", "Up")))) {
        s->combo_open = TRUE;
        s->combo_highlight = s->action;
    } else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION && is(name, "Up", "Down"))
        s->action = CLAMP(s->action + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
    else if (character) {
        /* The buttons' mnemonics, with or without Alt as in a dialog. */
        guint32 id = w2k_mnemonic(s, character);
        if (id)
            activate(id);
    }
}

static void press(int x, int y, gboolean shift)
{
    W2kScreen *s = screen;
    if (w2k_pointer_press(s, width, height, x, y, shift))
        return;
    if (s->message) {
        s->message_pressed = w2k_message_ok_hit(s, width, height, x, y);
        return;
    }
    if (s->page == W2K_SHUTDOWN) {
        int target = w2k_combo_target(s, width, height, x, y);
        if (s->combo_open) {
            if (target >= 0)
                s->action = target;
            s->combo_open = FALSE;
            return;
        }
        if (target == -2) {
            s->focus = W2K_IDC_ACTION;
            s->combo_open = TRUE;
            s->combo_highlight = s->action;
            return;
        }
    }
    guint32 target = w2k_hit(s, width, height, x, y);
    if (target)
        s->focus = s->pressed = target;
}

static void release(int x, int y)
{
    if (w2k_pointer_release(screen))
        return;
    if (screen->message) {
        gboolean held = screen->message_pressed;
        screen->message_pressed = FALSE;
        if (held && w2k_message_ok_hit(screen, width, height, x, y))
            close_message();
        return;
    }
    guint32 pressed = screen->pressed;
    screen->pressed = 0;
    if (pressed && w2k_hit(screen, width, height, x, y) == pressed)
        activate(pressed);
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused);

/* Xlib reads the events that arrive while it sends a picture into its queue, where the connection's being
 * readable no longer tells of them (as in greeter.c). */
static guint drain_source;

static gboolean drain(gpointer unused)
{
    (void)unused;
    drain_source = 0;
    on_x(-1, G_IO_IN, NULL);
    return G_SOURCE_REMOVE;
}

static void draw(void)
{
    cairo_surface_t *surface = w2k_render(screen, width, height);
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
    if (!drain_source && XEventsQueued(d, QueuedAlready))
        drain_source = g_idle_add(drain, NULL);
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused)
{
    (void)fd, (void)unused;
    if (condition & (G_IO_HUP | G_IO_ERR)) {
        leave();
        return G_SOURCE_REMOVE;
    }
    gboolean changed = FALSE;
    while (XPending(d)) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == KeyPress) {
            unsigned int character;
            const char *name = xwin_key(d, &e.xkey, &character);
            if (!character && (e.xkey.state & Mod1Mask) && name[0] && !name[1])
                character = (unsigned char)name[0];
            key(name, character, e.xkey.state);
            changed = TRUE;
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            press(e.xbutton.x, e.xbutton.y, (e.xbutton.state & ShiftMask) != 0);
            changed = TRUE;
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            release(e.xbutton.x, e.xbutton.y);
            changed = TRUE;
        } else if (e.type == MotionNotify) {
            /* Only the last of the motions that wait, up to another event. */
            XEvent next;
            while (XPending(d) && (XPeekEvent(d, &next), next.type == MotionNotify))
                XNextEvent(d, &e);
            if (w2k_pointer_move(screen, width, height, e.xmotion.x, e.xmotion.y) ||
                w2k_hover(screen, width, height, e.xmotion.x, e.xmotion.y))
                changed = TRUE;
            int target = screen->page == W2K_SHUTDOWN && screen->combo_open
                             ? w2k_combo_target(screen, width, height, e.xmotion.x, e.xmotion.y)
                             : -1;
            if (target >= 0 && target != screen->combo_highlight) {
                screen->combo_highlight = target;
                changed = TRUE;
            }
        } else if (e.type == MapNotify && e.xmap.window != window) {
            /* Stay above what the session maps meanwhile, as winlogon's desktop does. */
            XRaiseWindow(d, window);
            XFlush(d);
        }
    }
    if (changed && g_main_loop_is_running(loop))
        draw();
    return G_SOURCE_CONTINUE;
}

/* "DOMAIN\\user" logged on, with the full name where there is one; and the logon time. */
static void logged_on(time_t since)
{
    char host[256] = "";
    gethostname(host, sizeof(host) - 1);
    host[strcspn(host, ".")] = 0;
    char *domain = g_utf8_strup(host, -1);
    const char *user = g_get_user_name();
    struct passwd *entry = getpwnam(user);
    char *full = g_strdup(entry && entry->pw_gecos ? entry->pw_gecos : "");
    full[strcspn(full, ",")] = 0;
    /* 1519: "%s is logged on as %s\\%s.", 1551: "You are logged on as %s\\%s." */
    const char *format = w2k_string(screen->assets, *full ? W2K_IDS_LOGGED_ON_FULL : W2K_IDS_LOGGED_ON);
    const char *names[3] = {domain, user, NULL};
    if (*full)
        names[0] = full, names[1] = domain, names[2] = user;
    GString *out = g_string_new(NULL);
    int used = 0;
    for (const char *p = format; *p; p++)
        if (p[0] == '%' && p[1] == 's' && used < 3 && names[used]) {
            g_string_append(out, names[used++]);
            p++;
        } else
            g_string_append_c(out, *p);
    g_free(screen->logon_name);
    screen->logon_name = g_string_free(out, FALSE);
    /* Windows 2000's short date and long time: Japanese yyyy/MM/dd H:mm:ss, English M/d/yyyy h:mm:ss tt. */
    char date[64];
    struct tm local;
    localtime_r(&since, &local);
    strftime(date, sizeof(date), screen->assets->language == 0x411 ? "%Y/%m/%d %-H:%M:%S" : "%-m/%-d/%Y %-I:%M:%S %p",
             &local);
    g_free(screen->logon_date);
    screen->logon_date = g_strdup(date);
    g_free(full);
    g_free(domain);
}

int main(int argc, char **argv)
{
    char *assets_option = NULL, *lang_option = NULL, *render_file = NULL, *render_size = NULL, *page = NULL;
    gint64 since = 0;
    gboolean desktop_only = FALSE;
    GOptionEntry entries[] = {
        {"ipc", 0, 0, G_OPTION_ARG_FILENAME, &ipc, "the session's IPC directory", "DIR"},
        {"logon-time", 0, 0, G_OPTION_ARG_INT64, &since, "when the session started (seconds since 1970)", "SECONDS"},
        {"xp", 0, 0, G_OPTION_ARG_NONE, &xp, "XP's, with the Welcome screen turned off", NULL},
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &assets_option, NULL, NULL},
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"desktop", 0, 0, G_OPTION_ARG_NONE, &desktop_only, "show the wallpaper on the root window and exit", NULL},
        {"page", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &page, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;
    g_option_context_set_summary(context, "Windows 2000's Windows Security dialog (Ctrl+Alt+Delete).");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || (!ipc && !render_file && !desktop_only)) {
        fprintf(stderr, "%s\nusage: " NAME " --ipc DIR [--logon-time SECONDS]\n", error ? error->message : "");
        return 2;
    }

    char *root = NULL, *lang = NULL, *problem = NULL;
    if (assets_option) {
        root = g_strdup(assets_option);
        lang = g_strdup(lang_option);
    } else
        w2k_session_assets(&root, &lang);
    if (desktop_only) {
        Display *display = xwin_open();
        if (!display)
            return 1;
        Screen *whole = DefaultScreenOfDisplay(display);
        cairo_surface_t *desktop = wallpaper_desktop(g_getenv("WINEPREFIX"), WidthOfScreen(whole),
                                                     HeightOfScreen(whole));
        if (desktop)
            xwin_set_root_background(display, desktop);
        XSync(display, False);
        XCloseDisplay(display);
        return desktop ? 0 : 1;
    }
    char *cache = g_build_filename(g_get_user_cache_dir(), "win4wine", "win2k-security", NULL);
    W2kAssets *assets = !root ? NULL
                        : xp ? w2k_assets_open_xp(root, cache, &problem)
                             : w2k_assets_open(root, lang ? lang : "ja", cache, &problem);
    ResDialog *security = assets ? res_dialog(assets->msgina, RES_NUMBER(W2K_IDD_SECURITY), assets->language) : NULL;
    if (!security) {
        fprintf(stderr, NAME ": %s\n", problem ? problem : assets ? "msgina has no security dialog"
                                                                  : "no files (win2k-shell.json, --assets)");
        if (xp && ipc)
            tell_proxy("task-manager");
        return 2;
    }
    res_dialog_free(security);
    screen = w2k_screen_new(assets, g_get_user_name(), NULL);
    /* The session's choices: Log Off first, Shut Down chosen (as Windows 2000 does). */
    w2k_set_actions(screen, TRUE, FALSE, FALSE);
    logged_on(since ? (time_t)since : time(NULL));
    char host[256] = "";
    gethostname(host, sizeof(host) - 1);
    host[strcspn(host, ".")] = 0;
    g_free(screen->domain);
    screen->domain = g_utf8_strup(host, -1);
    go(W2K_SECURITY, W2K_IDC_LOCK);

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (page && !strcmp(page, "logoff"))
            go(W2K_LOGOFF, W2K_IDOK);
        else if (page && !strcmp(page, "shutdown"))
            go(W2K_SHUTDOWN, W2K_IDC_ACTION);
        else if (page && !strcmp(page, "password"))
            go(W2K_PASSWORD, W2K_IDC_OLD_PASSWORD);
        if (xp)
            screen->desktop = wallpaper_desktop(g_getenv("WINEPREFIX"), width, height);
        cairo_surface_t *surface = w2k_render(screen, width, height);
        return cairo_surface_write_to_png(surface, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = xwin_open())) {
        fputs(NAME ": cannot open the display\n", stderr);
        return 1;
    }
    Window previous;
    int revert;
    XGetInputFocus(d, &previous, &revert);
    window = xwin_cover(d, KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask, &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    if (xp)
        screen->desktop = wallpaper_desktop(g_getenv("WINEPREFIX"), width, height);
    XStoreName(d, window, NAME);
    XClassHint hint = {NAME, NAME};
    XSetClassHint(d, window, &hint);
    Cursor arrow, hand;
    xwin_cursors(d, &arrow, &hand);
    XDefineCursor(d, window, arrow);
    loop = g_main_loop_new(NULL, FALSE);
    draw();
    XMapRaised(d, window);
    XSync(d, False);
    /* The keyboard and the pointer are the dialog's until it closes; tries for a
     * second while the key that opened it is still held by someone else. */
    gboolean grabbed = FALSE;
    for (int i = 0; i < 20 && !grabbed; i++) {
        grabbed = XGrabKeyboard(d, window, True, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess;
        if (!grabbed)
            g_usleep(50000);
    }
    if (!grabbed) {
        fputs(NAME ": cannot grab the keyboard\n", stderr);
        return 1;
    }
    XGrabPointer(d, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                 GrabModeAsync, None, None, CurrentTime);
    XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
    XFlush(d);
    g_unix_fd_add(ConnectionNumber(d), G_IO_IN | G_IO_HUP | G_IO_ERR, on_x, NULL);
    g_main_loop_run(loop);
    XUngrabPointer(d, CurrentTime);
    XUngrabKeyboard(d, CurrentTime);
    XDestroyWindow(d, window);
    if (previous != None && previous != PointerRoot)
        XSetInputFocus(d, previous, revert, CurrentTime);
    XSync(d, False);
    XCloseDisplay(d);
    return 0;
}
