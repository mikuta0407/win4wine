/* A LightDM greeter that looks like Windows 2000's logon screen.
 *
 *   win2k-greeter
 *
 * After yuyukkuri's greeter/win2k-greeter.py in PR #14. LightDM and PAM log
 * the user in; this program only draws Windows 2000's msgina dialogs
 * (greeter/w2kdialog.c) from Windows 2000's files that greeter/install.sh
 * copies: the Logon dialog (folded, as msgina shows it; its Options button
 * grows it by the dial-up row and the Shut Down button), with the user name
 * filled in and the password field holding the focus, so logging on is typing
 * the password and pressing Enter. "Press Ctrl-Alt-Delete to begin" comes first
 * only when the configuration asks for it ("ctrl_alt_del": true in
 * /etc/win4wine/win2k-greeter.json; off by default, as on a Windows 2000
 * machine with DisableCAD set). When those files or LightDM's library are
 * missing, it starts the usual greeter instead ("fallback",
 * lightdm-gtk-greeter by default).
 *
 * After a right password msgina's status dialog stays on the root window, so
 * that the session's greeter/w2k-splash.c takes over from it; Shut Down shows
 * its "Windows is shutting down..." line.
 *
 * For tests: --assets DIR and --lang LANG stand for the configuration where
 * there is no /etc/win4wine/win2k-greeter.json (--ctrl-alt-del for its
 * "ctrl_alt_del": true), and WIN4WINE_GREETER_FAKE for LightDM (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/win2k-greeter. */
#define _GNU_SOURCE
#include <glib.h>
#include <string.h>

#include "greeter.h"
#include "w2kdialog.h"
#include "xwin.h"

static W2kScreen *screen;
static W2kAssets *assets;
static gboolean ctrl_alt_del;
static gboolean leaving;   /* the session starts, or the computer shuts down */

static cairo_surface_t *render(void)
{
    return leaving ? NULL : w2k_render(screen, width, height);
}

/* msgina's status dialog with winlogon's line NUMBER (0: none) over the screen. */
static void show_status(guint32 number)
{
    char *line = number ? w2k_winlogon_string(screen->assets, number) : g_strdup("");
    W2kStatus *status = w2k_status_new(screen, line, width, height);
    show_now(status->base);
    w2k_status_free(status);
    g_free(line);
}

static gboolean editing(void)
{
    return screen->page == W2K_LOGON && (screen->focus == W2K_IDC_USERNAME || screen->focus == W2K_IDC_PASSWORD);
}

static gboolean *caret(void)
{
    return editing() && !screen->message && !waiting && !leaving ? &screen->caret : NULL;
}

/* ---- authentication ------------------------------------------------------------------------- */

static void on_complete(void *data)
{
    (void)data;
    if (!waiting)
        return;
    waiting = FALSE;
    screen->authenticating = FALSE;
    screen->pressed = 0;
    if (ldm_is_authenticated()) {
        char *session = session_of(screen->user->str);
        /* The status dialog, to which the session's splash (greeter/w2k-splash.c)
         * adds the line. Another shell's session gets the desktop's colour. */
        if (session && g_str_has_prefix(session, "win2k-shell")) {
            W2kStatus *status = w2k_status_new(screen, "", width, height);
            leave_behind(cairo_surface_reference(status->base));
            w2k_status_free(status);
        } else
            leave_behind(w2k_background(width, height));
        start_session(session);
        g_free(session);
        return;
    }
    /* msgina: "The system could not log you on..." in a message box; the password is cleared. */
    w2k_set_message(screen, w2k_string(screen->assets, W2K_IDS_LOGONTITLE),
                    w2k_string(screen->assets, W2K_IDS_WRONG));
    g_string_truncate(screen->password, 0);
    screen->focus = W2K_IDC_PASSWORD;
    refresh();
    draw();
}

/* ---- input ---------------------------------------------------------------------------------- */

static void power_off(void (*command)(void))
{
    /* winlogon's "Windows is shutting down..." while systemd takes over. */
    show_status(W2K_IDS_STATUS_SHUTDOWN);
    leaving = TRUE;
    command();
}

static void activate(guint32 id)
{
    W2kScreen *s = screen;

    if (s->page == W2K_LOGON) {
        if (id == W2K_IDOK)
            s->authenticating = log_on(s->user->str, s->password);
        else if (id == W2K_IDC_OPTIONS) {
            s->expanded = !s->expanded;
            s->focus = W2K_IDC_OPTIONS;
        } else if (id == W2K_IDC_DIALUP) {
            s->dialup = !s->dialup;
            s->focus = W2K_IDC_DIALUP;
        } else if (id == W2K_IDC_SHUTDOWN && s->expanded) {
            s->page = W2K_SHUTDOWN, s->focus = W2K_IDC_ACTION, s->action = 0;
            w2k_place(s, W2K_SHUTDOWN);
            s->combo_open = FALSE;
        }
        /* Cancel is disabled in msgina's logon dialog. */
    } else if (s->page == W2K_SHUTDOWN) {
        s->combo_open = FALSE;
        if (id == W2K_IDOK) {
            guint32 action = s->actions[s->action][0];
            if (action == W2K_IDS_SHUTDOWN)
                power_off(ldm_shutdown);
            else if (action == W2K_IDS_RESTART)
                power_off(ldm_restart);
            else {
                if (action == W2K_IDS_HIBERNATE)
                    ldm_hibernate();
                else
                    ldm_suspend();
                s->page = W2K_LOGON, s->focus = W2K_IDC_PASSWORD;
            }
        } else if (id == W2K_IDCANCEL) {
            s->page = W2K_LOGON;
            s->focus = s->expanded ? W2K_IDC_SHUTDOWN : s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME;
        }
    }
    refresh();
}

static void press(int x, int y)
{
    W2kScreen *s = screen;
    if (s->message) {
        /* The message box is modal: only its OK button answers the pointer. */
        s->message_pressed = w2k_message_ok_hit(s, width, height, x, y);
        refresh();
        return;
    }
    if (!(s->page == W2K_SHUTDOWN && s->combo_open) && w2k_drag_press(s, width, height, x, y))
        return;
    if (waiting || s->page == W2K_WELCOME)
        return;
    if (s->page == W2K_SHUTDOWN) {
        /* The drop-down takes the press first: on the field it opens or
         * closes, on an item it chooses it, anywhere else it closes. */
        int target = w2k_combo_target(s, width, height, x, y);
        if (s->combo_open) {
            if (target >= 0)
                s->action = target;
            s->combo_open = FALSE;
            refresh();
            return;
        }
        if (target == -2) {
            s->focus = W2K_IDC_ACTION;
            s->combo_open = TRUE;
            s->combo_highlight = s->action;
            refresh();
            return;
        }
    }
    guint32 target = w2k_hit(s, width, height, x, y);
    if (target) {
        s->focus = target;
        if (target != W2K_IDC_USERNAME && target != W2K_IDC_PASSWORD)
            s->pressed = target;
        s->caret = TRUE;
    }
    refresh();
}

static void release(int x, int y)
{
    W2kScreen *s = screen;
    if (w2k_drag_release(s))
        return;
    if (s->message) {
        gboolean held = s->message_pressed;
        s->message_pressed = FALSE;
        if (held && w2k_message_ok_hit(s, width, height, x, y))
            w2k_set_message(s, NULL, NULL);
        refresh();
        return;
    }
    if (!s->pressed)
        return;
    guint32 pressed = s->pressed;
    s->pressed = 0;
    if (w2k_hit(s, width, height, x, y) == pressed)
        activate(pressed);
    refresh();
}

static gboolean motion(int x, int y)
{
    W2kScreen *s = screen;
    if (w2k_drag_motion(s, x, y))
        refresh();
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        int target = w2k_combo_target(s, width, height, x, y);
        if (target >= 0 && target != s->combo_highlight) {
            s->combo_highlight = target;
            refresh();
        }
    }
    return FALSE;
}

static gboolean is_button(guint32 id)
{
    return id == W2K_IDOK || id == W2K_IDCANCEL || id == W2K_IDC_SHUTDOWN || id == W2K_IDC_OPTIONS;
}

static void key(const char *name, gunichar character, unsigned int state)
{
    W2kScreen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    /* Alt combinations type nothing; their letter is still the mnemonic. */
    if (!character && alt && name[0] && !name[1])
        character = (unsigned char)name[0];

    if (waiting || leaving)
        return;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape")) {
            w2k_set_message(s, NULL, NULL);
            refresh();
        }
        return;
    }
    if (s->page == W2K_WELCOME) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            s->page = W2K_LOGON;
            s->focus = s->user->len ? W2K_IDC_PASSWORD : W2K_IDC_USERNAME;
            refresh();
        }
        return;
    }
    if (s->page == W2K_SHUTDOWN && s->combo_open) {
        /* The keys work on the open list's highlight, not on the choice. */
        if (is(name, "Up", "Down"))
            s->combo_highlight = CLAMP(s->combo_highlight + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
        else if (is(name, "Return", "KP_Enter")) {
            s->action = s->combo_highlight;
            s->combo_open = FALSE;
        } else if (is(name, "Escape", "Tab") || !strcmp(name, "ISO_Left_Tab"))
            s->combo_open = FALSE;
        refresh();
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
            s->focus = order[((at + step) % count + count) % count];
        s->caret = TRUE;
    } else if (is(name, "Return", "KP_Enter")) {
        /* The focused button, or the default button (OK) when a field or the check box has the focus. */
        activate(is_button(s->focus) ? s->focus : W2K_IDOK);
        return;
    } else if (!strcmp(name, "Escape")) {
        activate(W2K_IDCANCEL);
        return;
    } else if (!strcmp(name, "space") && (is_button(s->focus) || s->focus == W2K_IDC_DIALUP)) {
        activate(s->focus);
        return;
    } else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION &&
               (!strcmp(name, "F4") || (alt && is(name, "Down", "Up")))) {
        s->combo_open = TRUE;
        s->combo_highlight = s->action;
    } else if (s->page == W2K_SHUTDOWN && s->focus == W2K_IDC_ACTION && is(name, "Up", "Down")) {
        s->action = CLAMP(s->action + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
    } else if (alt && character) {
        guint32 id = w2k_mnemonic(s, character);
        if (id) {
            activate(id);
            return;
        }
    } else if (editing()) {
        edit(s->focus == W2K_IDC_USERNAME ? s->user : s->password, name, character);
        s->caret = TRUE;
    }
    refresh();
}

/* ---- the start ------------------------------------------------------------------------------ */

static char *lang_option;

static gboolean open_files(const char *root, const char *config, const char *cache, char **problem)
{
    char *lang = config ? json_value(config, "lang") : lang_option;
    if (config)
        /* "ctrl_alt_del": true (anything but what Python calls false) */
        ctrl_alt_del = g_regex_match_simple("\"ctrl_alt_del\"\\s*:", config, 0, 0) &&
                       !g_regex_match_simple("\"ctrl_alt_del\"\\s*:\\s*(false|null|0(\\.0*)?|\"\"|\\[\\s*\\]|"
                                             "\\{\\s*\\})\\s*[,}]", config, 0, 0);
    assets = w2k_assets_open(root, lang ? lang : "ja", cache, problem);
    return assets != NULL;
}

static void begin(void)
{
    const char *hint = ldm_last_user();
    screen = w2k_screen_new(assets, hint ? hint : account_count ? accounts[0].name : "", g_get_host_name());
    screen->page = ctrl_alt_del ? W2K_WELCOME : W2K_LOGON;
    w2k_set_actions(screen, FALSE, ldm_can_suspend(), ldm_can_hibernate());
}

/* The session menu (sessions.h). */
static const char *user(void)
{
    return waiting || leaving || screen->message || screen->page == W2K_SHUTDOWN ? NULL : screen->user->str;
}

static gboolean japanese(void)
{
    return screen->assets->language == 0x411;
}

static const SessionStyle session_style = {
    .font = "Tahoma, MS UI Gothic, sans-serif", .text = 0xffffffff, .underline = TRUE,
    .face = 0xffffffff, .edge = 0xff808080, .item = 0xff0033cc, .hot = 0xffe8eefa, .hot_text = 0xff0033cc,
};

int main(int argc, char **argv)
{
    static const GOptionEntry options[] = {
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"ctrl-alt-del", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &ctrl_alt_del, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const GreeterScreen win2k = {
        .name = "win2k-greeter", .summary = "A LightDM greeter that looks like Windows 2000's logon screen.",
        .config = W2K_CONFIG, .unavailable = "the logon screen is not available", .cursor_theme = "win4wine-win2k",
        .options = options, .open = open_files, .begin = begin, .render = render, .caret = caret, .key = key,
        .motion = motion, .press = press, .release = release, .ldm = {answer_prompt, log_message, on_complete},
        .sessions = &session_style, .user = user, .japanese = japanese,
    };
    return greeter_run(&win2k, argc, argv);
}
