/* The screen that Ctrl+Alt+Delete opens in the sessions of Windows Vista and
 * later: lock, switch user, log off, change a password, Task Manager.
 *
 *   w7-security --ipc DIR
 *
 * The WM (bridge-wm/wm.c) runs it, as it runs greeter/win2k-security.c for
 * Windows 2000. Windows Vista's and 7's is LogonUI's (greeter/w7logon.c), over
 * the logon screen's picture; Windows 8's and 10's are lists on a plain colour,
 * drawn here with Windows' own fonts and texts as measured in a virtual machine.
 *
 *   Lock               DIR/lock-request, as Win+L
 *   Switch user        the same, then the display manager's logon screen
 *   Log off            through the session's proxy, as the Start menu's
 *   Change a password  passwd in a terminal (the password is Linux's)
 *   Task Manager       the shell's
 *   power button       shut down, restart, sleep
 *
 * The buttons for ease of access and (Windows 10) networks are only drawn. The
 * files are the session prefix's (its marker's "assets"). For tests: --assets
 * DIR --shell vista|win7|win8|win81|win10 stand for them, and --render OUT.png
 * --size WxH [--hover TARGET] [--focus TARGET] [--menu] draws without a display.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w7-security. */
#define _GNU_SOURCE
#include <glib-unix.h>
#include <glib.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "w7logon.h"
#include "w8screen.h"
#include "xwin.h"

#define NAME "w7-security"
/* What the lock screens need (greeter/install.sh); without it, as where Windows
 * may not lock, Lock and Switch user are left out. */
#ifndef LOCK_PAM
#define LOCK_PAM "/etc/pam.d/win4wine-lock"
#endif

enum { LOCK, SWITCH_USER, LOGOFF, CHANGE, TASK_MANAGER, OPTIONS };

enum { BACK_X = -152, BACK_Y = -184, BACK_SIZE = 41 };                  /* Windows 8's arrow, its middle */
enum { CANCEL_Y = 80, CANCEL_W = 120, CANCEL_H = 32, NETWORK_X = -152 };  /* Windows 10's button and symbol */
enum { MENU_W = 160, MENU_ROW = 40, MENU_PAD = 5, MENU_GAP = 28 };
static const char *const POWER[] = {"suspend", "shutdown", "reboot"};

static W7Assets *assets;
static W7Screen *screen;      /* Vista's and 7's */
static const W8Look *flat;      /* or the later ones' */
static char hover[16], focus[16], pressed[16];
static gboolean menu, keyboard;
static int menu_hover = -1;
static int first;             /* the first option there is */
static Display *d;
static Window window;
static XwinFrame frame;
static int width, height;
static char *ipc;
static GMainLoop *loop;

/* ---- what the buttons do --------------------------------------------------------------------- */

static void write_ipc(const char *name, const char *data)
{
    char *temporary = g_strdup_printf("%s/%s.security", ipc, name), *target = g_build_filename(ipc, name, NULL);
    if (!g_file_set_contents(temporary, data, -1, NULL) || rename(temporary, target))
        fprintf(stderr, NAME ": cannot write %s\n", target);
    g_free(temporary);
    g_free(target);
}

/* "NUMBER KIND" for the proxy, with a number far from the WM's own count (as greeter/win2k-security.c). */
static void tell_proxy(const char *kind)
{
    char *line = g_strdup_printf("%u %s\n", (1u << 30) + (unsigned)(g_get_real_time() / 1000 % (1u << 30)), kind);
    write_ipc("shellkeys.tsv", line);
    g_free(line);
}

static void run(const char *const *argv)
{
    GError *error = NULL;
    if (!g_spawn_async(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, &error)) {
        fprintf(stderr, NAME ": %s\n", error->message);
        g_error_free(error);
    }
}

static void change_password(void)
{
    static const char *const terminals[] = {"x-terminal-emulator", "xterm", "qterminal", "gnome-terminal", "konsole",
                                            "xfce4-terminal"};
    for (gsize i = 0; i < G_N_ELEMENTS(terminals); i++) {
        char *found = g_find_program_in_path(terminals[i]);
        if (found) {
            run((const char *const[]){found, "-e", "passwd", NULL});
            g_free(found);
            return;
        }
    }
    fputs(NAME ": no terminal for passwd\n", stderr);
}

/* session/settings.c beside this program: the system's sleep, as the Start menu's */
static void suspend(void)
{
    char *self = g_file_read_link("/proc/self/exe", NULL), *folder = self ? g_path_get_dirname(self) : NULL;
    char *settings = folder ? g_build_filename(folder, "settings", NULL) : NULL;
    if (settings)
        run((const char *const[]){settings, "sleep", "suspend", NULL});
    g_free(settings);
    g_free(folder);
    g_free(self);
}

static void power(const char *action)
{
    if (!strcmp(action, "suspend"))
        suspend();
    else
        tell_proxy(action);
    g_main_loop_quit(loop);
}

static void show_menu(gboolean show)
{
    menu = show;
    menu_hover = -1;
    if (!screen)
        return;
    W7Item items[2];
    if (show) {
        items[0] = (W7Item){"reboot", w7_string(assets, W7_IDS_RESTART)};
        items[1] = (W7Item){"suspend", w7_string(assets, W7_IDS_SLEEP)};
        w7_set_menu(screen, items, 2);
        g_free(items[0].text);
        g_free(items[1].text);
    } else
        w7_set_menu(screen, NULL, 0);
}

static void activate(const char *target)
{
    if (g_str_has_prefix(target, "option:"))
        switch (atoi(target + 7)) {
        case LOCK: write_ipc("lock-request", "lock\n"); break;
        case SWITCH_USER: write_ipc("lock-request", "switch\n"); break;
        case LOGOFF: tell_proxy("logoff"); break;
        case CHANGE: change_password(); break;
        case TASK_MANAGER: tell_proxy("task-manager"); break;
        }
    else if (!strcmp(target, "shutdown")) {
        power("shutdown");
        return;
    } else if (!strcmp(target, "more")) {
        show_menu(!menu);
        return;
    } else if (strcmp(target, "cancel"))
        return;
    g_main_loop_quit(loop);
}

/* ---- Windows 8's and 10's screens ------------------------------------------------------------ */

static char *text_of(guint32 number)
{
    return w7_string(assets, number);
}

/* Every target; FALSE when there is none of this number. */
static gboolean flat_target(int i, char name[16], Rect *r)
{
    int cx = width / 2, cy = height / 2;
    gboolean ten = !strcmp(flat->name, "win10");
    if (i < OPTIONS) {
        g_snprintf(name, 16, "option:%d", i);
        *r = (Rect){cx + flat->x, cy + flat->y + (i - first) * flat->step, 300, flat->height};
        return TRUE;
    }
    if (i == OPTIONS) {
        g_strlcpy(name, "cancel", 16);
        *r = ten ? (Rect){cx + flat->x, cy + CANCEL_Y, CANCEL_W, CANCEL_H}
                 : (Rect){cx + BACK_X - BACK_SIZE / 2, cy + BACK_Y - BACK_SIZE / 2, BACK_SIZE, BACK_SIZE};
        return TRUE;
    }
    if (i == OPTIONS + 1) {
        g_strlcpy(name, "more", 16);
        *r = (Rect){width + flat->power_x - 24, height + flat->bottom - 24, 48, 48};
        return TRUE;
    }
    return FALSE;
}

static Rect flat_menu(void)
{
    int h = MENU_ROW * (int)G_N_ELEMENTS(POWER) + 2 * MENU_PAD;
    return (Rect){MIN(width + flat->power_x - MENU_W / 2, width - MENU_W - 6), height + flat->bottom - MENU_GAP - h, MENU_W, h};
}

static cairo_surface_t *flat_render(void)
{
    static const double white[3] = {1, 1, 1}, black[3] = {0, 0, 0}, light[3] = {0.87, 0.87, 0.87};
    gboolean ten = !strcmp(flat->name, "win10");
    const double pixels = flat->pixels;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    char name[16];
    Rect r;

    w8_source(cr, flat->background);
    cairo_paint(cr);
    for (int i = first; flat_target(i, name, &r); i++) {
        gboolean hot = !strcmp(hover, name), chosen = keyboard && !strcmp(focus, name), down = !strcmp(pressed, name);
        if (i < OPTIONS) {
            char *text = text_of(flat->strings[i]);
            PangoLayout *layout = w8_layout(cr, text, flat->light, pixels);
            PangoRectangle logical;
            pango_layout_get_pixel_extents(layout, NULL, &logical);
            w8_source(cr, hot || chosen ? white : flat->text);
            cairo_move_to(cr, r.x, r.y + (r.h - logical.height) / 2);
            pango_cairo_show_layout(cr, layout);
            r.w = logical.width;
            g_object_unref(layout);
            g_free(text);
        } else if (i == OPTIONS && ten) {
            char *text = text_of(flat->cancel);
            cairo_set_source_rgba(cr, 1, 1, 1, down ? 0.4 : hot ? 0.3 : 0.2);
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            cairo_fill(cr);
            PangoLayout *layout = w8_layout(cr, text, flat->light, pixels);
            PangoRectangle logical;
            pango_layout_get_pixel_extents(layout, NULL, &logical);
            w8_source(cr, white);
            cairo_move_to(cr, r.x + (r.w - logical.width) / 2, r.y + (r.h - logical.height) / 2);
            pango_cairo_show_layout(cr, layout);
            g_object_unref(layout);
            g_free(text);
        } else if (i == OPTIONS) {
            /* The arrow in its ring: white, or filled while pressed */
            if (down || hot) {
                cairo_set_source_rgba(cr, 1, 1, 1, down ? 1 : 0.2);
                cairo_arc(cr, r.x + r.w / 2.0, r.y + r.h / 2.0, BACK_SIZE / 2.0 - 1, 0, 2 * G_PI);
                cairo_fill(cr);
            }
            w8_source(cr, down ? flat->background : white);
            w8_symbol(cr, "\xee\x81\xb1", flat->symbols, 57, r.x + r.w / 2.0, r.y + r.h / 2.0);
        } else {
            if (ten && (hot || down || menu)) {
                cairo_set_source_rgba(cr, 1, 1, 1, down || menu ? 0.3 : 0.2);
                cairo_rectangle(cr, r.x, r.y, r.w, r.h);
                cairo_fill(cr);
            }
            w8_source(cr, white);
            w8_symbol(cr, flat->power, flat->symbols, flat->symbol_size, r.x + r.w / 2.0, r.y + r.h / 2.0);
        }
        if (chosen) {
            /* The keyboard's rectangle, as programs of these versions draw it */
            const double dash[] = {1, 1};
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_set_line_width(cr, 1);
            cairo_set_dash(cr, dash, 2, 0);
            cairo_rectangle(cr, r.x - 2.5, r.y - 0.5, r.w + 5, r.h + 1);
            cairo_stroke(cr);
            cairo_set_dash(cr, NULL, 0, 0);
        }
    }
    w8_source(cr, white);
    w8_symbol(cr, flat->ease, flat->symbols, flat->symbol_size, flat->ease_x < 0 ? width + flat->ease_x : flat->ease_x,
           height + flat->bottom);
    if (ten)
        w8_symbol(cr, "\xee\xa0\xb9", flat->symbols, 34.7, width + NETWORK_X, height + flat->bottom);
    if (menu) {
        const guint32 numbers[] = {flat->sleep, flat->shut_down, flat->restart};
        Rect m = flat_menu();
        w8_source(cr, white);
        cairo_rectangle(cr, m.x, m.y, m.w, m.h);
        cairo_fill(cr);
        for (int i = 0; i < (int)G_N_ELEMENTS(POWER); i++) {
            int y = m.y + MENU_PAD + i * MENU_ROW;
            if (menu_hover == i) {
                w8_source(cr, light);
                cairo_rectangle(cr, m.x, y, m.w, MENU_ROW);
                cairo_fill(cr);
            }
            char *text = text_of(numbers[i]);
            PangoLayout *layout = w8_layout(cr, text, "Segoe UI", 11 * 96 / 72.0);
            PangoRectangle logical;
            pango_layout_get_pixel_extents(layout, NULL, &logical);
            w8_source(cr, black);
            cairo_move_to(cr, m.x + 20, y + (MENU_ROW - logical.height) / 2);
            pango_cairo_show_layout(cr, layout);
            g_object_unref(layout);
            g_free(text);
        }
    }
    cairo_destroy(cr);
    return surface;
}

/* ---- the pointer and the keyboard ------------------------------------------------------------ */

static void hit(int x, int y, char target[16])
{
    Rect r;
    char name[16];
    if (screen) {
        w7_hit(screen, width, height, x, y, target);
        return;
    }
    w7_set(target, "");
    for (int i = first; flat_target(i, name, &r); i++)
        if (r.x <= x && x < r.x + r.w && r.y <= y && y < r.y + r.h)
            w7_set(target, name);
}

/* The power menu's item at the point, or -1; its action in *ACTION. */
static int menu_hit(int x, int y, const char **action)
{
    int item = -1;
    if (menu && screen) {
        item = w7_menu_hit(screen, width, height, x, y);
        if (item >= 0)
            *action = screen->menu[item].action;
    } else if (menu) {
        Rect m = flat_menu();
        int row = (y - m.y - MENU_PAD) / MENU_ROW;
        if (m.x <= x && x < m.x + m.w && y >= m.y + MENU_PAD && row < (int)G_N_ELEMENTS(POWER))
            item = row, *action = POWER[row];
    }
    return item;
}

static cairo_surface_t *render(void)
{
    if (!screen)
        return flat_render();
    w7_set(screen->hover, hover);
    w7_set(screen->focus, focus);
    w7_set(screen->pressed, pressed);
    screen->menu_hover = menu_hover;
    return w7_render(screen, width, height);
}

static void draw(void)
{
    cairo_surface_t *surface = render();
    xwin_present(d, window, &frame, surface);
    cairo_surface_destroy(surface);
    XFlush(d);
}

static void key(const char *name, gunichar character, unsigned int state)
{
    static const char *const order[] = {"option:0", "option:1", "option:2", "option:3", "option:4", "cancel",
                                        "shutdown", "more"};
    const char *action = NULL;
    int count = G_N_ELEMENTS(order), at = 0, step = 0, items = screen ? screen->menu_count : (int)G_N_ELEMENTS(POWER);

    if (menu) {
        if (!strcmp(name, "Down") || !strcmp(name, "Tab"))
            menu_hover = (menu_hover + 1) % items;
        else if (!strcmp(name, "Up"))
            menu_hover = (menu_hover <= 0 ? items : menu_hover) - 1;
        else if ((!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "space")) && menu_hover >= 0) {
            action = screen ? screen->menu[menu_hover].action : POWER[menu_hover];
            power(action);
        } else if (!strcmp(name, "Escape"))
            show_menu(FALSE);
        return;
    }
    for (int i = 0; i < count; i++)
        if (!strcmp(order[i], focus))
            at = i;
    if (!strcmp(name, "ISO_Left_Tab") || !strcmp(name, "Up") || (!strcmp(name, "Tab") && (state & ShiftMask)))
        step = -1;
    else if (!strcmp(name, "Tab") || !strcmp(name, "Down"))
        step = 1;
    if (step) {
        /* The first key only shows where the keyboard is on Windows 8 and later */
        if (screen || keyboard)
            do
                at = (at + step + count) % count;
            while (at < first || (flat && !strcmp(order[at], "shutdown")));
        keyboard = TRUE;
        w7_set(focus, order[at]);
    } else if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "space"))
        activate(focus);
    else if (!strcmp(name, "Escape"))
        activate("cancel");
    else if (character && screen) {
        /* The texts' mnemonics */
        static const guint32 numbers[OPTIONS] = {W7_IDS_LOCK, W7_IDS_SWITCH_USER, W7_IDS_LOGOFF, W7_IDS_CHANGE,
                                                 W7_IDS_TASK_MANAGER};
        for (int i = first; i < OPTIONS; i++) {
            char *text = w7_string(assets, numbers[i]), *mark = strchr(text, '&');
            gboolean found = mark && g_unichar_tolower(g_utf8_get_char(mark + 1)) == g_unichar_tolower(character);
            g_free(text);
            if (found) {
                activate(order[i]);
                break;
            }
        }
    }
}

static gboolean on_x(gint fd, GIOCondition condition, gpointer unused)
{
    (void)fd, (void)unused;
    if (condition & (G_IO_HUP | G_IO_ERR)) {
        g_main_loop_quit(loop);
        return G_SOURCE_REMOVE;
    }
    gboolean changed = FALSE;
    while (g_main_loop_is_running(loop) && XPending(d)) {
        XEvent e;
        const char *action = NULL;
        char target[16];
        XNextEvent(d, &e);
        if (e.type == KeyPress) {
            unsigned int character;
            const char *name = xwin_key(d, &e.xkey, &character);
            if (!character && (e.xkey.state & Mod1Mask) && name[0] && !name[1])
                character = (unsigned char)name[0];
            key(name, character, e.xkey.state);
            changed = TRUE;
        } else if (e.type == ButtonPress && e.xbutton.button == 1) {
            hit(e.xbutton.x, e.xbutton.y, target);
            if (menu && menu_hit(e.xbutton.x, e.xbutton.y, &action) < 0 && strcmp(target, "more"))
                show_menu(FALSE);
            if (!action)
                w7_set(pressed, target);
            changed = TRUE;
        } else if (e.type == ButtonRelease && e.xbutton.button == 1) {
            hit(e.xbutton.x, e.xbutton.y, target);
            if (!*pressed && menu && menu_hit(e.xbutton.x, e.xbutton.y, &action) >= 0)
                power(action);
            else if (*pressed && !strcmp(pressed, target))
                activate(target);
            w7_set(pressed, "");
            changed = TRUE;
        } else if (e.type == MotionNotify) {
            int item = menu_hit(e.xmotion.x, e.xmotion.y, &action);
            hit(e.xmotion.x, e.xmotion.y, target);
            if (item >= 0)
                w7_set(target, "");
            if (strcmp(target, hover) || item != menu_hover) {
                w7_set(hover, target);
                menu_hover = item;
                changed = TRUE;
            }
        } else if (e.type == MapNotify && e.xmap.window != window) {
            XRaiseWindow(d, window);
            XFlush(d);
        }
    }
    if (changed && g_main_loop_is_running(loop))
        draw();
    return G_SOURCE_CONTINUE;
}

int main(int argc, char **argv)
{
    char *root = NULL, *render_file = NULL, *render_size = NULL, *problem = NULL, *hover_option = NULL;
    char *focus_option = NULL, *shell_option = NULL;
    const char *kind = "win7";
    gboolean with_menu = FALSE;
    GOptionEntry entries[] = {
        {"ipc", 0, 0, G_OPTION_ARG_FILENAME, &ipc, "the session's IPC directory", "DIR"},
        {"assets", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &root, NULL, NULL},
        {"shell", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &shell_option, NULL, NULL},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"hover", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &hover_option, NULL, NULL},
        {"focus", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &focus_option, NULL, NULL},
        {"menu", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &with_menu, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;
    g_option_context_set_summary(context, "The screen of Ctrl+Alt+Delete in Windows Vista and later.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1 || (!ipc && !render_file)) {
        fprintf(stderr, "%s\nusage: " NAME " --ipc DIR\n", error ? error->message : "");
        return 2;
    }
    if (!root)
        root = w8_session(&kind);
    if (shell_option)
        kind = shell_option;
    /* The lock screen's, which the session has started ahead: the fonts are known then */
    char *cache = g_build_filename(g_get_user_cache_dir(), "win4wine", "lock", NULL);
    if (root)
        assets = w7_assets_open(root, cache, &problem);
    if (!assets) {
        fprintf(stderr, NAME ": %s\n", problem ? problem : "no Windows files (the prefix's marker)");
        return 2;
    }
    flat = w8_look(kind);
    if (!render_file && access(LOCK_PAM, R_OK))
        first = LOGOFF;
    if (!flat) {
        screen = w7_screen_new(assets, g_get_user_name(), NULL, NULL, 0);
        screen->security = TRUE;
        screen->security_first = first;
    }
    w7_set(focus, focus_option ? focus_option : first ? "option:2" : "option:0");
    w7_set(hover, hover_option ? hover_option : "");
    keyboard = focus_option != NULL;

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (with_menu)
            show_menu(TRUE);
        return cairo_surface_write_to_png(render(), render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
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
    /* The keyboard and the pointer are this screen's until it closes; tries for a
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
