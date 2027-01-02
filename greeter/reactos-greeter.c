/* A LightDM greeter that looks like ReactOS's logon screen.
 *
 *   reactos-greeter
 *
 * LightDM and PAM log the user in; this program only draws ReactOS's msgina
 * dialogs (greeter/rosdialog.c) from ReactOS's files that greeter/install.sh
 * copies: "Press Ctrl-Alt-Delete to begin", then the Logon dialog (user name,
 * password, Shut Down). When those files or LightDM's library are missing, it
 * starts the usual greeter instead (/etc/win4wine/reactos-greeter.json
 * "fallback", lightdm-gtk-greeter by default).
 *
 * For tests: --assets DIR and --lang LANG stand for the configuration where
 * there is no /etc/win4wine/reactos-greeter.json (--no-ctrl-alt-del for its
 * "ctrl_alt_del": false), and WIN4WINE_GREETER_FAKE for LightDM
 * (greeter/ldm.c).
 *
 * bridge-wm/build.sh builds it into .local/bridge/reactos-greeter. */
#define _GNU_SOURCE
#include <glib.h>
#include <string.h>

#include "greeter.h"
#include "rosdialog.h"
#include "xwin.h"

static RosScreen *screen;
static RosAssets *assets;
static gboolean ctrl_alt_del = TRUE;

static cairo_surface_t *render(void)
{
    return ros_render(screen, width, height);
}

static gboolean *caret(void)
{
    return screen->page == ROS_LOGON && (screen->focus == ROS_IDC_USERNAME || screen->focus == ROS_IDC_PASSWORD) &&
           !screen->message ? &screen->caret : NULL;
}

/* ---- authentication ------------------------------------------------------------------------- */

static void on_complete(void *data)
{
    (void)data;
    if (!waiting)
        return;
    waiting = FALSE;
    if (ldm_is_authenticated()) {
        /* The wallpaper. */
        leave_behind(ros_background(screen, width, height));
        char *session = session_of(screen->user->str);
        start_session(session);
        g_free(session);
        return;
    }
    /* msgina: "The system could not log you on..." in a message box; the password is cleared. */
    char *title = ros_string(screen->assets, ROS_IDS_LOGONTITLE), *text = ros_string(screen->assets, ROS_IDS_WRONG);
    ros_set_message(screen, title, text);
    g_free(title);
    g_free(text);
    g_string_truncate(screen->password, 0);
    screen->focus = ROS_IDC_PASSWORD;
    refresh();
    draw();
}

/* ---- input ---------------------------------------------------------------------------------- */

static void activate(guint32 id)
{
    RosScreen *s = screen;

    if (s->page == ROS_LOGON) {
        if (id == ROS_IDOK)
            log_on(s->user->str, s->password);
        else if (id == ROS_IDCANCEL) {
            g_string_truncate(s->password, 0);
            s->page = ctrl_alt_del ? ROS_WELCOME : ROS_LOGON;
            s->focus = s->user->len ? ROS_IDC_PASSWORD : ROS_IDC_USERNAME;
        } else if (id == ROS_IDC_SHUTDOWN)
            s->page = ROS_SHUTDOWN, s->focus = ROS_IDC_ACTION, s->action = 0;
    } else if (s->page == ROS_SHUTDOWN) {
        if (id == ROS_IDOK) {
            guint32 action = s->actions[s->action][0];
            if (action == ROS_IDS_SHUTDOWN)
                ldm_shutdown();
            else if (action == ROS_IDS_RESTART)
                ldm_restart();
            else {
                if (action == ROS_IDS_HIBERNATE)
                    ldm_hibernate();
                else
                    ldm_suspend();
                s->page = ROS_LOGON, s->focus = ROS_IDC_PASSWORD;
            }
        } else if (id == ROS_IDCANCEL)
            s->page = ROS_LOGON, s->focus = ROS_IDC_SHUTDOWN;
    }
    refresh();
}

static void press(int x, int y)
{
    RosScreen *s = screen;
    if (s->message || waiting || s->page == ROS_WELCOME)
        return;
    guint32 target = ros_hit(s, width, height, x, y);
    if (target) {
        s->focus = target;
        if (target != ROS_IDC_USERNAME && target != ROS_IDC_PASSWORD && target != ROS_IDC_DOMAIN &&
            target != ROS_IDC_ACTION)
            s->pressed = target;
    }
    refresh();
}

static void release(int x, int y)
{
    RosScreen *s = screen;
    if (!s->pressed)
        return;
    guint32 pressed = s->pressed;
    s->pressed = 0;
    if (ros_hit(s, width, height, x, y) == pressed)
        activate(pressed);
    refresh();
}

static void key(const char *name, gunichar character, unsigned int state)
{
    RosScreen *s = screen;
    gboolean ctrl = state & ControlMask, alt = state & Mod1Mask;

    if (waiting)
        return;
    if (s->message) {
        if (is(name, "Return", "KP_Enter") || is(name, "space", "Escape")) {
            ros_set_message(s, NULL, NULL);
            refresh();
        }
        return;
    }
    if (s->page == ROS_WELCOME) {
        if (ctrl && alt && is(name, "Delete", "KP_Delete")) {
            s->page = ROS_LOGON;
            s->focus = s->user->len ? ROS_IDC_PASSWORD : ROS_IDC_USERNAME;
            refresh();
        }
        return;
    }
    gboolean button = s->focus == ROS_IDOK || s->focus == ROS_IDCANCEL || s->focus == ROS_IDC_SHUTDOWN;
    if (is(name, "Tab", "ISO_Left_Tab")) {
        guint32 order[32];
        int count = ros_tab_order(s, order, 32), at = 0;
        int step = !strcmp(name, "ISO_Left_Tab") || (state & ShiftMask) ? -1 : 1;
        for (int i = 0; i < count; i++)
            if (order[i] == s->focus)
                at = i;
        if (count)
            s->focus = order[((at + step) % count + count) % count];
    } else if (is(name, "Return", "KP_Enter")) {
        /* The default button (OK), unless another button has the focus. */
        activate(s->focus == ROS_IDCANCEL || s->focus == ROS_IDC_SHUTDOWN ? s->focus : ROS_IDOK);
        return;
    } else if (!strcmp(name, "Escape")) {
        activate(ROS_IDCANCEL);
        return;
    } else if (!strcmp(name, "space") && button) {
        activate(s->focus);
        return;
    } else if (s->page == ROS_SHUTDOWN && is(name, "Up", "Down") && s->focus == ROS_IDC_ACTION) {
        s->action = CLAMP(s->action + (!strcmp(name, "Down") ? 1 : -1), 0, s->action_count - 1);
    } else if (s->page == ROS_LOGON && alt && is(name, "s", "S")) {
        activate(ROS_IDC_SHUTDOWN);
        return;
    } else if (s->page == ROS_LOGON && (s->focus == ROS_IDC_USERNAME || s->focus == ROS_IDC_PASSWORD)) {
        edit(s->focus == ROS_IDC_USERNAME ? s->user : s->password, name, character);
        s->caret = TRUE;
    }
    refresh();
}

/* ---- the start ------------------------------------------------------------------------------ */

static char *lang_option;
static gboolean no_ctrl_alt_del;

static gboolean open_files(const char *root, const char *config, const char *cache, char **problem)
{
    char *lang = config ? json_value(config, "lang") : lang_option;
    /* "ctrl_alt_del": anything but what Python calls false */
    ctrl_alt_del = config ? !g_regex_match_simple("\"ctrl_alt_del\"\\s*:\\s*(false|null|0(\\.0*)?|\"\"|\\[\\s*\\]|"
                                                  "\\{\\s*\\})\\s*[,}]", config, 0, 0) : !no_ctrl_alt_del;
    assets = ros_assets_open(root, lang ? lang : "en", cache, problem);
    return assets != NULL;
}

static void begin(void)
{
    const char *hint = ldm_last_user();
    screen = ros_screen_new(assets, hint ? hint : account_count ? accounts[0].name : "", g_get_host_name());
    if (!ctrl_alt_del)
        screen->page = ROS_LOGON;
    if (ldm_can_suspend())
        ros_add_action(screen, ROS_IDS_SLEEP, ROS_IDS_SLEEP_DESC);
    if (ldm_can_hibernate())
        ros_add_action(screen, ROS_IDS_HIBERNATE, ROS_IDS_HIBERNATE_DESC);
}

/* The session menu (sessions.h). */
static const char *user(void)
{
    return waiting || screen->message || screen->page == ROS_SHUTDOWN ? NULL : screen->user->str;
}

static gboolean japanese(void)
{
    return screen->assets->language == 0x411;
}

static const SessionStyle session_style = {
    .font = "Tahoma, sans-serif", .text = 0xffffffff, .shadow = 0x80000000,
    .face = 0xffd4d0c8, .edge = 0xff404040, .item = 0xff000000, .hot = 0xff0a246a, .hot_text = 0xffffffff,
};

int main(int argc, char **argv)
{
    static const GOptionEntry options[] = {
        {"lang", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &lang_option, NULL, NULL},
        {"no-ctrl-alt-del", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &no_ctrl_alt_del, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    static const GreeterScreen reactos = {
        .name = "reactos-greeter", .summary = "A LightDM greeter that looks like ReactOS's logon screen.",
        .config = ROS_CONFIG, .unavailable = "the logon screen is not available", .cursor_theme = "win4wine-reactos",
        .options = options, .open = open_files, .begin = begin, .render = render, .caret = caret, .key = key,
        .press = press, .release = release, .ldm = {answer_prompt, log_message, on_complete},
        .sessions = &session_style, .user = user, .japanese = japanese,
    };
    return greeter_run(&reactos, argc, argv);
}
