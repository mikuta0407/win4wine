/* Draw one state of ReactOS's logon screen (greeter/rosdialog.c) into a PNG
 * file, for tests/reactos_greeter.py.
 *
 *   ros-render ASSETS LANG OUT.png WIDTHxHEIGHT STATE
 *
 * STATE is a JSON object: "page" (welcome, logon, shutdown, locked, unlock or
 * none), "user", "domain", "password", "focus" and "pressed" (controls' ids),
 * "caret", "message" [title, text] or "message_strings" (the numbers of
 * msgina's strings), "action", "can_sleep", "can_hibernate", "lock_message" or "lock_names"
 * [computer, user] (msgina's IDS_LOCKMSG with them);
 * what is left out is as a new screen has it. It prints, as JSON, the dialog's
 * outer rectangle and client origin, its caption's length, the banner's width,
 * the controls that Tab visits, and with "points" [[x, y]] the control at each.
 *
 * bridge-wm/build.sh builds it into .local/bridge/ros-render. */
#include "rosdialog.h"
#include "w4w.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *problem, *cache;
    int width, height;

    if (argc != 6 || sscanf(argv[4], "%dx%d", &width, &height) != 2) {
        fputs("usage: ros-render ASSETS LANG OUT.png WIDTHxHEIGHT STATE\n", stderr);
        return 2;
    }
    cache = g_strdup_printf("%s.fonts", argv[3]);
    RosAssets *assets = ros_assets_open(argv[1], argv[2], cache, &problem);
    if (!assets) {
        fprintf(stderr, "ros-render: %s\n", problem);
        return 1;
    }
    Json *state = json_parse(argv[5], NULL);
    if (!state || state->type != J_OBJECT) {
        fputs("ros-render: STATE is no JSON object\n", stderr);
        return 2;
    }
    RosScreen *s = ros_screen_new(assets, json_str(state, "user", ""), json_str(state, "domain", ""));
    const char *page = json_str(state, "page", "welcome");
    Json *v;
    s->page = !strcmp(page, "logon") ? ROS_LOGON : !strcmp(page, "shutdown") ? ROS_SHUTDOWN
              : !strcmp(page, "locked") ? ROS_LOCKED : !strcmp(page, "unlock") ? ROS_UNLOCK
              : !strcmp(page, "none") ? ROS_NONE : ROS_WELCOME;
    g_string_assign(s->password, json_str(state, "password", ""));
    if ((v = json_get(state, "focus")) && v->type == J_NUMBER)
        s->focus = (guint32)v->number;
    if ((v = json_get(state, "pressed")) && v->type == J_NUMBER)
        s->pressed = (guint32)v->number;
    s->caret = json_truthy(state, "caret", TRUE);
    if ((v = json_get(state, "message")) && v->type == J_ARRAY && v->items->len == 2) {
        Json *title = v->items->pdata[0], *text = v->items->pdata[1];
        ros_set_message(s, title->type == J_STRING ? title->string : "", text->type == J_STRING ? text->string : "");
    }
    if ((v = json_get(state, "message_strings")) && v->type == J_ARRAY && v->items->len == 2) {
        char *title = ros_string(assets, (guint32)((Json *)v->items->pdata[0])->number);
        char *text = ros_string(assets, (guint32)((Json *)v->items->pdata[1])->number);
        ros_set_message(s, title, text);
    }
    if (json_truthy(state, "can_sleep", FALSE))
        ros_add_action(s, ROS_IDS_SLEEP, ROS_IDS_SLEEP_DESC);
    if (json_truthy(state, "can_hibernate", FALSE))
        ros_add_action(s, ROS_IDS_HIBERNATE, ROS_IDS_HIBERNATE_DESC);
    if ((v = json_get(state, "action")) && v->type == J_NUMBER)
        s->action = CLAMP((int)v->number, 0, s->action_count - 1);
    if (json_get(state, "lock_message")) {
        g_free(s->lock_message);
        s->lock_message = g_strdup(json_str(state, "lock_message", ""));
    }
    if ((v = json_get(state, "lock_names")) && v->type == J_ARRAY && v->items->len == 2) {
        char *format = ros_string(assets, ROS_IDS_LOCKMSG);
        char **parts = g_strsplit(format, "%s", 3);
        Json *computer = v->items->pdata[0], *user = v->items->pdata[1];
        g_free(s->lock_message);
        s->lock_message = g_strconcat(parts[0], parts[1] ? computer->string : "", parts[1] ? parts[1] : "",
                                      parts[1] && parts[2] ? user->string : "", parts[1] && parts[2] ? parts[2] : "",
                                      NULL);
        g_strfreev(parts);
        g_free(format);
    }

    cairo_surface_t *surface = ros_render(s, width, height);
    if (cairo_surface_write_to_png(surface, argv[3]) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "ros-render: cannot write %s\n", argv[3]);
        return 1;
    }
    Rect outer;
    int cx, cy, count;
    guint32 order[32];
    ros_geometry(s, width, height, &outer, &cx, &cy);
    count = ros_tab_order(s, order, 32);
    printf("{\"outer\": [%d, %d, %d, %d], \"client\": [%d, %d], \"banner\": %d, \"base\": [%d, %d], \"tab\": [",
           outer.x, outer.y, outer.w, outer.h, cx, cy, assets->banner->width, s->base_x, s->base_y);
    for (int i = 0; i < count; i++)
        printf("%s%u", i ? ", " : "", order[i]);
    printf("], \"hits\": [");
    if ((v = json_get(state, "points")) && v->type == J_ARRAY)
        for (guint i = 0; i < v->items->len; i++) {
            Json *p = v->items->pdata[i];
            if (p->type == J_ARRAY && p->items->len == 2)
                printf("%s%u", i ? ", " : "", ros_hit(s, width, height, (int)((Json *)p->items->pdata[0])->number,
                                                     (int)((Json *)p->items->pdata[1])->number));
        }
    puts("]}");
    return 0;
}
