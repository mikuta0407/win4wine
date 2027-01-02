/* A LightDM greeter that looks like Windows 7's logon screen.
 *
 *   win7-greeter
 *
 * LightDM and PAM log the user in; this program only draws LogonUI's screen
 * (greeter/w7logon.c) from the Windows 7 files that greeter/install.sh --win7
 * copies: the users to choose from when there are several, the chosen user's
 * tile and password field (with Switch User back to the list), the Ease of
 * Access button, the edition's name and the shutdown button with its menu.
 * When those files or LightDM's library are missing, it starts the usual
 * greeter instead (/etc/win4wine/win7-greeter.json "fallback",
 * lightdm-gtk-greeter by default).
 *
 * For tests: --assets DIR stands for the configuration's files where there is
 * no /etc/win4wine/win7-greeter.json, and WIN4WINE_GREETER_FAKE for LightDM
 * (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/win7-greeter. */
#define _GNU_SOURCE
#include <glib.h>
#include <string.h>

#include "greeter.h"
#include "w7logon.h"
#include "xwin.h"

static W7Screen *screen;
static W7Assets *assets;

static cairo_surface_t *render(void)
{
    return w7_render(screen, width, height);
}

static gboolean *caret(void)
{
    return !strcmp(screen->focus, "password") && !screen->message && !screen->menu ? &screen->caret : NULL;
}

/* ---- authentication ------------------------------------------------------------------------- */

static void on_complete(void *data)
{
    (void)data;
    if (!waiting)
        return;
    waiting = FALSE;
    if (ldm_is_authenticated()) {
        /* The background, which the assets keep too. */
        leave_behind(cairo_surface_reference(w7_background(screen->assets, width, height)));
        char *session = session_of(screen->user);
        if (!start_session(session)) {
            screen->busy = FALSE;
            refresh();
        }
        g_free(session);
        draw();
        return;
    }
    /* LogonUI: "The user name or password is incorrect." with OK, the password cleared. */
    char *text = w7_string(screen->assets, W7_IDS_WRONG);
    screen->busy = FALSE;
    w7_set_message(screen, text);
    g_free(text);
    g_string_truncate(screen->password, 0);
    w7_set(screen->focus, "ok");
    refresh();
    draw();
}

/* ---- input ---------------------------------------------------------------------------------- */

static void open_menu(void)
{
    W7Item items[5];
    int count = 0;
    items[count++] = (W7Item){"restart", w7_string(screen->assets, W7_IDS_RESTART)};
    items[count++] = (W7Item){NULL, g_strdup("")};
    if (ldm_can_suspend())
        items[count++] = (W7Item){"suspend", w7_string(screen->assets, W7_IDS_SLEEP)};
    if (ldm_can_hibernate())
        items[count++] = (W7Item){"hibernate", w7_string(screen->assets, W7_IDS_HIBERNATE)};
    items[count++] = (W7Item){"shutdown", w7_string(screen->assets, W7_IDS_POWER_OFF)};
    w7_set_menu(screen, items, count);
    for (int i = 0; i < count; i++)
        g_free(items[i].text);
}

static void run_action(const char *action)
{
    char *chosen = g_strdup(action);
    w7_set_menu(screen, NULL, 0);
    if (!strcmp(chosen, "restart"))
        ldm_restart();
    else if (!strcmp(chosen, "suspend"))
        ldm_suspend();
    else if (!strcmp(chosen, "hibernate"))
        ldm_hibernate();
    else if (!strcmp(chosen, "shutdown"))
        ldm_shutdown();
    g_free(chosen);
}

static void cancel(void)
{
    if (ldm_in_authentication())
        ldm_cancel();
}

static void activate(const char *target)
{
    W7Screen *s = screen;
    if (g_str_has_prefix(target, "tile:"))
        w7_choose(s, atoi(target + 5));
    else if (!strcmp(target, "tiles"))
        w7_choose(s, s->selected);
    else if (!strcmp(target, "switch")) {
        cancel();
        w7_back_to_list(s);
        w7_show_selected(s, width, height);
    } else if (!strcmp(target, "submit"))
        s->busy = log_on(s->user, s->password);
    else if (!strcmp(target, "ok")) {
        w7_set_message(s, NULL);
        w7_set(s->focus, "password");
    } else if (!strcmp(target, "shutdown"))
        run_action("shutdown");
    else if (!strcmp(target, "more")) {
        if (s->menu)
            w7_set_menu(s, NULL, 0);
        else
            open_menu();
    }
    /* accessibility: Windows 7 opens its Ease of Access options; there are none here */
    refresh();
}

static int pointer_x = -1, pointer_y = -1;

static gboolean motion(int x, int y)
{
    W7Screen *s = screen;
    pointer_x = x, pointer_y = y;
    if (s->menu) {
        int hover = w7_menu_hit(s, width, height, x, y);
        if (hover != s->menu_hover) {
            s->menu_hover = hover;
            refresh();
        }
        return FALSE;
    }
    if (s->listing && !s->message) {
        ScrollArea area = w7_scroll_area(s, width, height);
        ScrollPart part = scroll_part_at(&s->scroll, &area, x, y);
        if (scroll_drag(&s->scroll, &area, y) || part != s->scroll.hover) {
            s->scroll.hover = part;
            refresh();
        }
        if (s->scroll.pressed != SCROLL_NONE)
            return FALSE;
    }
    char hover[16];
    w7_hit(s, width, height, x, y, hover);
    if (strcmp(hover, s->hover)) {
        w7_set(s->hover, hover);
        refresh();
    }
    return FALSE;
}

static void press(int x, int y)
{
    W7Screen *s = screen;
    char target[16];
    if (waiting)
        return;
    if (s->menu) {
        int index = w7_menu_hit(s, width, height, x, y);
        if (index >= 0)
            run_action(s->menu[index].action);
        else {
            w7_hit(s, width, height, x, y, target);
            if (strcmp(target, "more"))
                w7_set_menu(s, NULL, 0);
        }
        refresh();
        if (index >= 0 || !s->menu)
            return;
    }
    if (s->listing && !s->message) {
        ScrollArea area = w7_scroll_area(s, width, height);
        if (scroll_press(&s->scroll, &area, x, y)) {
            refresh();
            return;
        }
    }
    w7_hit(s, width, height, x, y, target);
    if (g_str_has_prefix(target, "tile:")) {
        w7_set(s->focus, "tiles");
        s->selected = atoi(target + 5);
        w7_set(s->pressed, target);
    } else if (*target) {
        w7_set(s->focus, strcmp(target, "tile") ? target : "password");
        if (strcmp(target, "password"))
            w7_set(s->pressed, target);
    }
    refresh();
}

static void release(int x, int y)
{
    W7Screen *s = screen;
    char pressed[16], target[16];
    if (s->scroll.pressed != SCROLL_NONE) {
        s->scroll.pressed = SCROLL_NONE;
        refresh();
        return;
    }
    if (!*s->pressed)
        return;
    w7_set(pressed, s->pressed);
    w7_set(s->pressed, "");
    w7_hit(s, width, height, x, y, target);
    if (!strcmp(target, pressed))
        activate(pressed);
    refresh();
}

static gboolean held(void)
{
    ScrollArea area = w7_scroll_area(screen, width, height);
    if (scroll_repeat(&screen->scroll, &area, pointer_x, pointer_y))
        refresh();
    return screen->scroll.pressed != SCROLL_NONE;
}

static void wheel(int step)
{
    if (!screen->listing || screen->message || screen->menu)
        return;
    ScrollArea area = w7_scroll_area(screen, width, height);
    scroll_to(&screen->scroll, &area, screen->scroll.offset + step * SCROLL_WHEEL);
    motion(pointer_x, pointer_y);
    refresh();
}

static void key(const char *name, gunichar character, unsigned int state)
{
    W7Screen *s = screen;
    gboolean alt = state & Mod1Mask;

    if (waiting)
        return;
    if (s->menu) {
        int choices[8], count = 0, current = -1;
        for (int i = 0; i < s->menu_count; i++)
            if (s->menu[i].action) {
                if (i == s->menu_hover)
                    current = count;
                choices[count++] = i;
            }
        if (!strcmp(name, "Escape"))
            w7_set_menu(s, NULL, 0);
        else if (is(name, "Up", "Down") && count) {
            int step = !strcmp(name, "Down") ? 1 : -1;
            s->menu_hover = current >= 0 ? choices[((current + step) % count + count) % count]
                                         : choices[step > 0 ? 0 : count - 1];
        } else if ((is(name, "Return", "KP_Enter") || !strcmp(name, "space")) && s->menu_hover >= 0)
            run_action(s->menu[s->menu_hover].action);
        refresh();
        return;
    }
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape"))
            activate("ok");
        return;
    }
    const char *order[8];
    int count = 0;
    if (s->listing)
        order[count++] = "tiles";
    else {
        order[count++] = "password";
        order[count++] = "submit";
        if (s->count > 1)
            order[count++] = "switch";
    }
    order[count++] = "accessibility";
    order[count++] = "shutdown";
    order[count++] = "more";
    gboolean has_switch = !s->listing && s->count > 1;

    if (is(name, "Tab", "ISO_Left_Tab")) {
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1, current = 0;
        for (int i = 0; i < count; i++)
            if (!strcmp(order[i], s->focus))
                current = i;
        w7_set(s->focus, order[((current + step) % count + count) % count]);
    } else if (s->listing && !strcmp(s->focus, "tiles") &&
               (is(name, "Left", "Right") || is(name, "Up", "Down") || is(name, "Home", "End"))) {
        int last = s->count - 1, columns = w7_columns(s, width);
        gboolean rows = s->count > columns;   /* Up and Down go to the next row */
        if (rows && !strcmp(name, "Up"))
            s->selected -= s->selected >= columns ? columns : 0;
        else if (rows && !strcmp(name, "Down"))
            s->selected = s->selected / columns < last / columns ? MIN(last, s->selected + columns) : s->selected;
        else if (is(name, "Left", "Up"))
            s->selected = MAX(0, s->selected - 1);
        else if (is(name, "Right", "Down"))
            s->selected = MIN(last, s->selected + 1);
        else
            s->selected = !strcmp(name, "Home") ? 0 : last;
        w7_show_selected(s, width, height);
    } else if (s->listing && !strcmp(s->focus, "tiles") && (is(name, "Return", "KP_Enter") || !strcmp(name, "space"))) {
        activate("tiles");
        return;
    } else if (has_switch && (!strcmp(name, "Escape") || (alt && is(name, "w", "W")))) {
        /* Esc and Switch User's access key: back to the list, the password dropped */
        activate("switch");
        return;
    } else if (is(name, "Return", "KP_Enter")) {
        activate(is(s->focus, "password", "submit") ? "submit" : s->focus);
        return;
    } else if (!strcmp(name, "space") && strcmp(s->focus, "password")) {
        char focus[16];
        w7_set(focus, s->focus);
        activate(focus);
        return;
    } else if (!strcmp(name, "Escape"))
        g_string_truncate(s->password, 0);
    else if (!strcmp(s->focus, "password")) {
        edit(s->password, name, character);
        s->caret = TRUE;
    }
    refresh();
}

/* ---- the start ------------------------------------------------------------------------------ */

static gboolean open_files(const char *root, const char *config, const char *cache, char **problem)
{
    assets = w7_assets_open(root, cache, problem);
    return assets != NULL;
}

static int by_name(gconstpointer a, gconstpointer b)
{
    char *x = g_utf8_casefold(((const LdmUser *)a)->name, -1), *y = g_utf8_casefold(((const LdmUser *)b)->name, -1);
    int order = strcmp(x, y);
    g_free(x);
    g_free(y);
    return order;
}

static void begin(void)
{
    /* LogonUI lists the users in name order; LightDM's hint (a user to switch
     * to) goes to that user's tile directly. */
    GArray *sorted = g_array_new(FALSE, FALSE, sizeof(LdmUser));
    g_array_append_vals(sorted, accounts, account_count);
    g_array_sort(sorted, by_name);
    W7User *listed = g_new0(W7User, MAX(1, account_count));
    const char *hint = ldm_select_user_hint(), *name = "", *picture = NULL;
    for (int i = 0; i < account_count; i++) {
        const LdmUser *u = &g_array_index(sorted, LdmUser, i);
        listed[i] = (W7User){u->name, u->image};
        if (hint && !strcmp(hint, u->name))
            name = u->name, picture = u->image;
    }
    screen = w7_screen_new(assets, name, picture, listed, account_count);
}

/* The session menu (sessions.h). */
static const char *user(void)
{
    if (waiting || screen->busy || screen->message || screen->menu)
        return NULL;
    return screen->user ? screen->user : "";
}

static gboolean japanese(void)
{
    char *text = w7_string(assets, W7_IDS_WRONG);
    gboolean kana = has_kana(text);
    g_free(text);
    return kana;
}

static const SessionStyle session_style = {
    .font = "Segoe UI, Meiryo, sans-serif", .text = 0xffffffff, .shadow = 0xa0000000,
    .face = 0xfff0f0f0, .edge = 0xff979797, .item = 0xff000000, .hot = 0xffd1e6fb, .hot_text = 0xff000000,
};

int main(int argc, char **argv)
{
    static const GreeterScreen win7 = {
        .name = "win7-greeter", .summary = "A LightDM greeter that looks like Windows 7's logon screen.",
        .config = W7_CONFIG, .unavailable = "the logon screen is not available", .cursor_theme = "win4wine-win7",
        .open = open_files, .begin = begin, .render = render, .caret = caret, .key = key, .motion = motion,
        .press = press, .release = release, .wheel = wheel, .held = held,
        .ldm = {answer_prompt, log_message, on_complete},
        .sessions = &session_style, .user = user, .japanese = japanese,
    };
    return greeter_run(&win7, argc, argv);
}
