/* Draw one state of XP's Welcome screen (greeter/welcome.c) into a PNG file,
 * for tests/greeter_layout.py, which compares it with what XP showed.
 *
 *   welcome-render ASSETS OUT.png WIDTHxHEIGHT DPI STATE
 *
 * STATE is a JSON object: "users" [[name, display, picture or null, note]],
 * "mode" (list, logon, welcome, status), "hover", "selected" (an index or
 * null), "scroll" (pixels), "show" (scroll to the selected account), "password", "prompt", "error" (with "error_title" and "error_text"
 * for another balloon than the wrong password's), "status", "power", "power_hover",
 * "dialog", "dialog_hover", "dialog_pressed", "dialog_focus" (standby, off,
 * restart, cancel or null), "tooltip" [button, x, y], "can_standby", "can_hibernate", "shift", "caret",
 * "fade", "status_string" (winlogon's string of that number as "status"); what is left out is as a new screen has it. With "points" [[x, y]]
 * it also prints the account under each point (-1 for none), and the
 * rectangles of the password box and "Turn off computer".
 *
 * bridge-wm/build.sh builds it into .local/bridge/welcome-render. */
#include "w4w.h"
#include "welcome.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static WelcomeButton button(const Json *state, const char *key, WelcomeButton fallback)
{
    Json *v = json_get(state, key);
    if (!v)
        return fallback;
    const char *name = v->type == J_STRING ? v->string : "";
    return !strcmp(name, "standby") ? BUTTON_STANDBY : !strcmp(name, "off") ? BUTTON_OFF
           : !strcmp(name, "restart") ? BUTTON_RESTART : !strcmp(name, "cancel") ? BUTTON_CANCEL : BUTTON_NONE;
}

static int index_of(const Json *state, const char *key)
{
    Json *v = json_get(state, key);
    return v && v->type == J_NUMBER ? (int)v->number : -1;
}

int main(int argc, char **argv)
{
    char *problem, *cache;
    int width, height;

    if (argc != 6 || sscanf(argv[3], "%dx%d", &width, &height) != 2) {
        fputs("usage: welcome-render ASSETS OUT.png WIDTHxHEIGHT DPI STATE\n", stderr);
        return 2;
    }
    cache = g_strdup_printf("%s.fonts", argv[2]);
    Assets *assets = assets_open(argv[1], cache, &problem);
    Json *state = json_parse(argv[5], NULL);
    if (!assets || !state || state->type != J_OBJECT) {
        fprintf(stderr, "welcome-render: %s\n", assets ? "STATE is no JSON object" : problem);
        return 1;
    }
    WelcomeScreen *s = welcome_screen_new(assets, atoi(argv[4]));
    Json *users = json_get(state, "users");
    for (guint i = 0; users && users->type == J_ARRAY && i < users->items->len; i++) {
        Json *u = users->items->pdata[i];
        Json **f = (Json **)u->items->pdata;
        int index = welcome_add_user(s, f[0]->string, f[1]->type == J_STRING ? f[1]->string : NULL,
                                     f[2]->type == J_STRING ? f[2]->string : NULL);
        welcome_set_note(s, index, u->items->len > 3 && f[3]->type == J_STRING ? f[3]->string : "");
    }
    const char *mode = json_str(state, "mode", "list");
    s->mode = !strcmp(mode, "logon") ? MODE_LOGON : !strcmp(mode, "welcome") ? MODE_WELCOME
              : !strcmp(mode, "status") ? MODE_STATUS : MODE_LIST;
    s->hover = index_of(state, "hover");
    s->selected = index_of(state, "selected");
    s->scroll.offset = MAX(0, index_of(state, "scroll"));
    if (json_truthy(state, "show", FALSE))
        welcome_show_user(s, width, height, s->selected);
    g_string_assign(s->password, json_str(state, "password", ""));
    s->caret_at = (int)g_utf8_strlen(s->password->str, -1);   /* as after typing it */
    s->prompt = json_truthy(state, "prompt", TRUE);
    s->error = json_truthy(state, "error", FALSE);
    s->error_title = json_str(state, "error_title", NULL);
    s->error_text = json_str(state, "error_text", NULL);
    welcome_set_status(s, json_str(state, "status", ""));
    Json *number = json_get(state, "status_string");
    if (number && number->type == J_NUMBER) {
        char *line = assets_string(assets, MODULE_WINLOGON, (int)number->number);
        welcome_set_status(s, line);
        g_free(line);
    }
    s->power = json_truthy(state, "power", TRUE);
    s->power_hover = json_truthy(state, "power_hover", FALSE);
    s->dialog = json_truthy(state, "dialog", FALSE);
    s->dialog_hover = button(state, "dialog_hover", BUTTON_NONE);
    s->dialog_pressed = button(state, "dialog_pressed", BUTTON_NONE);
    s->dialog_focus = button(state, "dialog_focus", BUTTON_OFF);
    s->can_standby = json_truthy(state, "can_standby", FALSE);
    s->can_hibernate = json_truthy(state, "can_hibernate", FALSE);
    s->shift = json_truthy(state, "shift", FALSE);
    s->caret = json_truthy(state, "caret", TRUE);
    Json *tooltip = json_get(state, "tooltip");
    if (tooltip && tooltip->type == J_ARRAY && tooltip->items->len == 3) {
        Json **f = (Json **)tooltip->items->pdata;
        const char *name = f[0]->string;
        s->tooltip = !strcmp(name, "standby") ? BUTTON_STANDBY : !strcmp(name, "off") ? BUTTON_OFF : BUTTON_RESTART;
        s->tooltip_x = (int)f[1]->number;
        s->tooltip_y = (int)f[2]->number;
    }
    Json *fade = json_get(state, "fade");
    cairo_surface_t *surface = welcome_render(s, width, height, fade && fade->type == J_NUMBER ? fade->number : 1.0);
    if (cairo_surface_write_to_png(surface, argv[2]) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "welcome-render: cannot write %s\n", argv[2]);
        return 1;
    }
    Json *points = json_get(state, "points");
    if (points && points->type == J_ARRAY) {
        printf("[");
        for (guint i = 0; i < points->items->len; i++) {
            Json **p = (Json **)((Json *)points->items->pdata[i])->items->pdata;
            printf("%s%d", i ? ", " : "", welcome_item_at(s, width, height, (int)p[0]->number, (int)p[1]->number));
        }
        Rect power = welcome_power_rect(s, width, height), edit = {0}, go = {0};
        if (s->selected >= 0)
            welcome_password_rects(s, width, height, &edit, &go);
        printf("]\n[%d, %d, %d, %d]\n[%d, %d, %d, %d]\n[%d, %d, %d, %d]\n", power.x, power.y, power.w, power.h, edit.x,
               edit.y, edit.w, edit.h, go.x, go.y, go.w, go.h);
        for (WelcomeButton b = BUTTON_NONE; b <= BUTTON_CANCEL; b++) {
            Rect r = welcome_dialog_rect(s, width, height, b);
            printf("[%d, %d, %d, %d]\n", r.x, r.y, r.w, r.h);
        }
    }
    return 0;
}
