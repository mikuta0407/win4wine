/* Draw one state of Windows 7's logon screen (greeter/w7logon.c) into a PNG
 * file, for tests/win7_greeter.py.
 *
 *   w7-render ASSETS OUT.png WIDTHxHEIGHT STATE
 *
 * STATE is a JSON object: "users" [[name, picture or null, whether logged on]], "user" and
 * "picture" (the chosen one), "listing", "selected", "scroll" (pixels), "show" (scroll to
 * the selected user), "password", "focus",
 * "hover", "pressed" (targets' names), "caret", "message" (a text, or a number
 * of authui's strings), "busy", "menu" [[action or null, text or a string's
 * number]], "menu_hover", "locked", "secure" and "attention" (Ctrl+Alt+Delete), "caps_lock",
 * "status" (a line instead of all else) with "phase", "tip" [a target's name, x, y],
 * "ease" (the Ease of Access window: {"on": bits, "keys": [names], "points": [[x, y]] to click}), "subpixel";
 * what is left out is as a new screen has it. It prints, as JSON, the rectangles of the targets named in
 * "rects", the target and the menu's item at each of "points" [[x, y]].
 *
 * bridge-wm/build.sh builds it into .local/bridge/w7-render. */
#include "w4w.h"
#include "w7ease.h"
#include "w7logon.h"

#include <stdio.h>
#include <string.h>

static char *text_of(W7Assets *assets, Json *v)
{
    if (v && v->type == J_NUMBER)
        return w7_string(assets, (guint32)v->number);
    return g_strdup(v && v->type == J_STRING ? v->string : "");
}

int main(int argc, char **argv)
{
    char *problem, *cache;
    int width, height;

    if (argc != 5 || sscanf(argv[3], "%dx%d", &width, &height) != 2) {
        fputs("usage: w7-render ASSETS OUT.png WIDTHxHEIGHT STATE\n", stderr);
        return 2;
    }
    cache = g_strdup_printf("%s.fonts", argv[2]);
    W7Assets *assets = w7_assets_open(argv[1], cache, &problem);
    if (!assets) {
        fprintf(stderr, "w7-render: %s\n", problem);
        return 1;
    }
    Json *state = json_parse(argv[4], NULL), *v;
    if (!state || state->type != J_OBJECT) {
        fputs("w7-render: STATE is no JSON object\n", stderr);
        return 2;
    }
    GArray *users = g_array_new(FALSE, TRUE, sizeof(W7User));
    if ((v = json_get(state, "users")) && v->type == J_ARRAY)
        for (guint i = 0; i < v->items->len; i++) {
            Json *u = v->items->pdata[i];
            if (u->type != J_ARRAY || u->items->len < 2)
                continue;
            Json *name = u->items->pdata[0], *picture = u->items->pdata[1];
            W7User user = {name->type == J_STRING ? name->string : "",
                           picture->type == J_STRING ? picture->string : NULL,
                           u->items->len > 2 && ((Json *)u->items->pdata[2])->boolean, NULL};
            g_array_append_val(users, user);
        }
    Json *picture = json_get(state, "picture");
    W7Screen *s = w7_screen_new(assets, json_str(state, "user", ""),
                                picture && picture->type == J_STRING ? picture->string : NULL,
                                (W7User *)users->data, (int)users->len);
    if (json_get(state, "listing"))
        s->listing = json_truthy(state, "listing", FALSE);
    if ((v = json_get(state, "selected")) && v->type == J_NUMBER)
        s->selected = (int)v->number;
    if ((v = json_get(state, "scroll")) && v->type == J_NUMBER)
        s->scroll.offset = (int)v->number;
    if (json_truthy(state, "show", FALSE))
        w7_show_selected(s, width, height);
    g_string_assign(s->password, json_str(state, "password", ""));
    if (json_get(state, "focus"))
        w7_set(s->focus, json_str(state, "focus", ""));
    w7_set(s->hover, json_str(state, "hover", ""));
    w7_set(s->pressed, json_str(state, "pressed", ""));
    s->caret = json_truthy(state, "caret", TRUE);
    s->busy = json_truthy(state, "busy", FALSE);
    s->locked = json_truthy(state, "locked", FALSE);
    s->secure = json_truthy(state, "secure", FALSE);
    if (json_truthy(state, "attention", FALSE))
        w7_set_attention(s, TRUE);
    s->caps_lock = json_truthy(state, "caps_lock", FALSE);
    if (json_get(state, "status"))
        s->status = g_strdup(json_str(state, "status", ""));
    if ((v = json_get(state, "phase")) && v->type == J_NUMBER)
        s->phase = (gint64)v->number;
    if ((v = json_get(state, "tip")) && v->type == J_ARRAY && v->items->len == 3)
        w7_set_tip(s, ((Json *)v->items->pdata[0])->string, (int)((Json *)v->items->pdata[1])->number,
                   (int)((Json *)v->items->pdata[2])->number);
    s->subpixel = json_truthy(state, "subpixel", TRUE);
    if ((v = json_get(state, "message")) && v->type != J_NULL) {
        char *text = text_of(assets, v);
        w7_set_message(s, text);
        g_free(text);
    }
    if ((v = json_get(state, "menu")) && v->type == J_ARRAY) {
        W7Item *items = g_new0(W7Item, v->items->len);
        for (guint i = 0; i < v->items->len; i++) {
            Json *item = v->items->pdata[i];
            if (item->type == J_ARRAY && item->items->len == 2) {
                Json *action = item->items->pdata[0];
                items[i].action = action->type == J_STRING ? action->string : NULL;
                items[i].text = text_of(assets, item->items->pdata[1]);
            }
        }
        w7_set_menu(s, items, (int)v->items->len);
    }
    if ((v = json_get(state, "menu_hover")) && v->type == J_NUMBER)
        s->menu_hover = (int)v->number;

    cairo_surface_t *surface = w7_render(s, width, height);
    W7Ease *ease = NULL;
    Json *ease_state = json_get(state, "ease");
    GString *answers = g_string_new(NULL);
    if (ease_state && ease_state->type == J_OBJECT) {
        v = json_get(ease_state, "on");
        ease = w7_ease_open(s, width, height, v ? (unsigned int)v->number : 0, &problem);
        if (!ease) {
            fprintf(stderr, "w7-render: %s\n", problem);
            return 1;
        }
        if ((v = json_get(ease_state, "points")) && v->type == J_ARRAY)
            for (guint i = 0; i < v->items->len; i++) {
                Json *p = v->items->pdata[i];
                int x = (int)((Json *)p->items->pdata[0])->number, y = (int)((Json *)p->items->pdata[1])->number;
                w7_ease_press(ease, x, y);
                g_string_append_printf(answers, "%s%d", answers->len ? ", " : "", w7_ease_release(ease, x, y));
            }
        if ((v = json_get(ease_state, "keys")) && v->type == J_ARRAY)
            for (guint i = 0; i < v->items->len; i++)
                g_string_append_printf(answers, "%s%d", answers->len ? ", " : "",
                                       w7_ease_key(ease, ((Json *)v->items->pdata[i])->string, FALSE));
        cairo_t *cr = cairo_create(surface);
        w7_ease_draw(ease, cr);
        cairo_destroy(cr);
    }
    if (cairo_surface_write_to_png(surface, argv[2]) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "w7-render: cannot write %s\n", argv[2]);
        return 1;
    }
    printf("{\"rects\": {");
    if ((v = json_get(state, "rects")) && v->type == J_ARRAY)
        for (guint i = 0, n = 0; i < v->items->len; i++) {
            Json *name = v->items->pdata[i];
            Rect r;
            if (name->type == J_STRING && (w7_rect(s, width, height, name->string, &r) ||
                                             (ease && w7_ease_rect(ease, name->string, &r))))
                printf("%s\"%s\": [%d, %d, %d, %d]", n++ ? ", " : "", name->string, r.x, r.y, r.w, r.h);
        }
    printf("}, \"hits\": [");
    if ((v = json_get(state, "points")) && v->type == J_ARRAY)
        for (guint i = 0; i < v->items->len; i++) {
            Json *p = v->items->pdata[i];
            int x = (int)((Json *)p->items->pdata[0])->number, y = (int)((Json *)p->items->pdata[1])->number;
            char target[16];
            w7_hit(s, width, height, x, y, target);
            printf("%s[\"%s\", %d]", i ? ", " : "", target, w7_menu_hit(s, width, height, x, y));
        }
    if (ease)
        printf("], \"ease\": {\"on\": %u, \"answers\": [%s]}}\n", w7_ease_key_help(ease), answers->str);
    else
        puts("]}");
    return 0;
}
