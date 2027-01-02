/* A LightDM greeter that looks like Windows 7's logon screen.
 *
 *   win7-greeter
 *
 * LightDM and PAM log the user in; this program only draws LogonUI's screen
 * (greeter/w7logon.c) from the Windows 7 files that greeter/install.sh --win7
 * copies: the users to choose from when there are several, the chosen user's
 * tile and password field (with Switch User back to the list), the Ease of
 * Access button and its window (greeter/w7ease.c), the edition's name and the
 * shutdown button with its menu. A user without a password is logged on when
 * chosen. With "ctrl_alt_del": true in the configuration, Ctrl+Alt+Delete is
 * asked for first.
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
#include "w7ease.h"
#include "w7logon.h"
#include "xwin.h"

#define ASK_MS 1000   /* how long the screen waits for PAM after a user was chosen */

static W7Screen *screen;
static W7Assets *assets;

static W7Ease *ease;           /* the Ease of Access window while it is open */
static gboolean secure;
static guint moving, resting;  /* the timers of the wait animation and of a tooltip */

/* A chosen user's authentication starts at once: PAM logs one without a
 * password on, and asks for another's password. */
static gboolean asking;        /* PAM has not said which yet: the screen stays as it was */
static gboolean asked;         /* it waits for the password */
static gboolean by_user;       /* the user was chosen, and not only shown at the start */
static guint patience;         /* ... but not for longer than this timer */

static cairo_surface_t *render(void)
{
    if (asking)
        return NULL;
    cairo_surface_t *surface = w7_render(screen, width, height);
    if (ease) {
        cairo_t *cr = cairo_create(surface);
        w7_ease_draw(ease, cr);
        cairo_destroy(cr);
        cairo_surface_flush(surface);
    }
    return surface;
}

static gboolean *caret(void)
{
    return !strcmp(screen->focus, "password") && !screen->message && !screen->menu && !screen->status &&
                   !screen->attention && !ease ? &screen->caret : NULL;
}

/* ---- authentication ------------------------------------------------------------------------- */

static gboolean move(gpointer unused)
{
    (void)unused;
    screen->phase++;
    refresh();
    draw();
    return G_SOURCE_CONTINUE;
}

/* "Welcome", from the password or the choice until the session's own screen; or back. */
static void welcome(gboolean shown)
{
    w7_set_status(screen, shown);
    if (moving)
        g_source_remove(moving);
    moving = screen->status ? g_timeout_add(W7_WAIT_MS, move, NULL) : 0;
    refresh();
}

/* PAM answered (or takes too long): the screen changes again. */
static void answered(void)
{
    asking = FALSE;
    if (patience)
        g_source_remove(patience);
    patience = 0;
    refresh();
}

static gboolean impatient(gpointer unused)
{
    (void)unused;
    patience = 0;
    answered();
    draw();
    return G_SOURCE_REMOVE;
}

static void cancel(void)
{
    asked = FALSE;
    answered();
    if (ldm_in_authentication())
        ldm_cancel();
}

/* Find out whether the screen's user has a password. */
static void ask(gboolean chosen)
{
    cancel();
    asking = TRUE;
    by_user = chosen;
    patience = g_timeout_add(ASK_MS, impatient, NULL);
    ldm_authenticate(screen->user);
}

static void on_prompt(const char *text, gboolean secret, void *data)
{
    if (waiting || !secret) {
        answer_prompt(text, secret, data);
        answered();
    } else {
        asked = TRUE;
        answered();
    }
    draw();
}

static void log_in(void)
{
    welcome(TRUE);
    /* It stays on the screen until the session draws its own. */
    leave_behind(w7_render(screen, width, height));
    xwin_restore_key_help(greeter_display());
    char *session = session_of(screen->user);
    if (!start_session(session))
        welcome(FALSE);
    g_free(session);
}

static void on_complete(void *data)
{
    (void)data;
    if (!waiting) {
        /* No password was asked for (or its time ran out). */
        gboolean open = !asked && ldm_is_authenticated();
        asked = FALSE;
        answered();
        if (open && by_user)
            log_in();
        else if (open) {
            /* Only shown: the small tile, to be chosen. Logging on by itself
             * would bring back the session that was just logged off. */
            w7_back_to_list(screen);
            w7_show_selected(screen, width, height);
        }
        draw();
        return;
    }
    waiting = asked = FALSE;
    if (ldm_is_authenticated()) {
        log_in();
        draw();
        return;
    }
    welcome(FALSE);
    /* LogonUI: "The user name or password is incorrect." with OK, the password cleared. */
    char *text = w7_string(screen->assets, W7_IDS_WRONG);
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

/* Back to "Press CTRL + ALT + DELETE...", or on from it. */
static void attention(gboolean wait)
{
    cancel();
    w7_set_attention(screen, wait);
    if (!wait && !screen->listing)
        ask(FALSE);
}

static void submit(void)
{
    if (asked && ldm_in_authentication()) {
        waiting = TRUE;
        ldm_respond(screen->password->str);
    } else
        log_on(screen->user, screen->password);
    if (waiting)
        welcome(TRUE);
}

static void open_ease(void)
{
    char *problem = NULL;
    ease = w7_ease_open(screen, width, height, xwin_key_help(greeter_display()), &problem);
    if (!ease)
        log_line("no Ease of Access window: %s", problem);
    g_free(problem);
}

static void ease_answer(EaseAnswer answer)
{
    if (answer == EASE_OK || answer == EASE_APPLY)
        xwin_set_key_help(greeter_display(), w7_ease_key_help(ease));
    if (answer == EASE_OK || answer == EASE_CANCEL) {
        w7_ease_free(ease);
        ease = NULL;
    }
    refresh();
}

static void choose(int index)
{
    w7_choose(screen, index);
    ask(TRUE);
}

static void activate(const char *target)
{
    W7Screen *s = screen;
    if (g_str_has_prefix(target, "tile:"))
        choose(atoi(target + 5));
    else if (!strcmp(target, "tiles"))
        choose(s->selected);
    else if (!strcmp(target, "switch")) {
        cancel();
        w7_back_to_list(s);
        w7_show_selected(s, width, height);
    } else if (!strcmp(target, "submit"))
        submit();
    else if (!strcmp(target, "cancel"))
        attention(TRUE);
    else if (!strcmp(target, "accessibility"))
        open_ease();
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
    refresh();
}

static int pointer_x = -1, pointer_y = -1;

static gboolean rested(gpointer unused)
{
    (void)unused;
    resting = 0;
    if (!screen->menu && !screen->status && !ease && w7_set_tip(screen, screen->hover, pointer_x, pointer_y))
        refresh();
    draw();
    return G_SOURCE_REMOVE;
}

/* The pointer is over another target, or a button went down: no tooltip, and with REST a new one soon. */
static void no_tip(gboolean rest)
{
    if (resting)
        g_source_remove(resting);
    resting = rest ? g_timeout_add(W7_TIP_MS, rested, NULL) : 0;
    if (w7_set_tip(screen, "", 0, 0))
        refresh();
}

static gboolean motion(int x, int y)
{
    W7Screen *s = screen;
    pointer_x = x, pointer_y = y;
    if (ease) {
        if (w7_ease_motion(ease, x, y))
            refresh();
        return FALSE;
    }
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
        no_tip(TRUE);
        refresh();
    }
    return FALSE;
}

static void press(int x, int y)
{
    W7Screen *s = screen;
    char target[16];
    if (waiting || asking || s->status)
        return;
    no_tip(FALSE);
    if (ease) {
        w7_ease_press(ease, x, y);
        refresh();
        return;
    }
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
    if (ease) {
        ease_answer(w7_ease_release(ease, x, y));
        return;
    }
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
    if (!screen->listing || screen->message || screen->menu || ease)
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

    if (waiting || s->status)
        return;
    no_tip(FALSE);
    if (ease) {
        ease_answer(w7_ease_key(ease, name, state & ShiftMask));
        return;
    }
    if (s->attention && (state & ControlMask) && alt && is(name, "Delete", "KP_Delete")) {
        attention(FALSE);
        refresh();
        return;
    }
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
    gboolean has_switch = !s->listing && !s->attention && s->count > 1;

    if (is(name, "Tab", "ISO_Left_Tab"))
        w7_tab(s, !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1);
    else if (s->listing && !strcmp(s->focus, "tiles") &&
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
    } else if (s->secure && !s->attention && !strcmp(name, "Escape")) {
        activate("cancel");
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
    secure = w7_secure(config);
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
        listed[i] = (W7User){u->name, u->image, u->logged_in, u->display};
        if (hint && !strcmp(hint, u->name))
            name = u->name, picture = u->image;
    }
    screen = w7_screen_new(assets, name, picture, listed, account_count);
    screen->secure = secure;
    if (secure)
        w7_set_attention(screen, TRUE);
    else if (!screen->listing) {
        ask(FALSE);
        while (asking)   /* so that the first picture is the right one */
            g_main_context_iteration(NULL, TRUE);
    }
}

static void caps_lock(gboolean on)
{
    if (on != screen->caps_lock) {
        screen->caps_lock = on;
        refresh();
    }
}

int main(int argc, char **argv)
{
    static const GreeterScreen win7 = {
        .name = "win7-greeter", .summary = "A LightDM greeter that looks like Windows 7's logon screen.",
        .config = W7_CONFIG, .unavailable = "the logon screen is not available", .cursor_theme = "win4wine-win7",
        .open = open_files, .begin = begin, .render = render, .caret = caret, .key = key,
        .caps_lock = caps_lock, .motion = motion,
        .press = press, .release = release, .wheel = wheel, .held = held,
        .ldm = {on_prompt, log_message, on_complete},
    };
    return greeter_run(&win7, argc, argv);
}
