/* Draw one state of Windows 2000's logon screens (greeter/w2kdialog.c) into a
 * PNG file, for tests/win2k_greeter.py.
 *
 *   w2k-render ASSETS LANG OUT.png WIDTHxHEIGHT STATE
 *
 * LANG "xp" takes XP's files, for its classic logon.
 *
 * STATE is a JSON object: "page" (welcome, logon, shutdown, locked, unlock,
 * security, logoff, none, or status with "line" and "phase"), "user",
 * "domain", "password", "focus" and "pressed" (controls' ids), "caret",
 * "typed" (the caret at the end of the field, and nothing selected),
 * "expanded", "dialup", "can_cancel", "authenticating", "message" [title, text] or
 * "message_strings" (the numbers of msgina's strings), "session" (Shut Down's
 * choices in the session), "can_sleep", "can_hibernate", "action",
 * "combo_open", "highlight", "lock_message", "logon_name", "logon_date";
 * "moved" [x, y] (the dialog's way from its first place), "message_moved" [x, y]
 * (the message box's place); "under" (the page that the dialog was opened over), and
 * "under_moved" [x, y] (the way of that one);
 * what is left out is as a new screen has it. It prints, as JSON, the dialog's
 * outer rectangle and client origin, the base units, the controls that Tab
 * visits, the message box's rectangle, and with "points" [[x, y]] the control
 * at each.
 *
 * bridge-wm/build.sh builds it into .local/bridge/w2k-render. */
#include "w2kdialog.h"
#include "w4w.h"

#include <stdio.h>
#include <string.h>

static W2kPage page_of(const char *name)
{
    static const char *const names[] = {"none", "welcome", "logon", "shutdown", "locked", "unlock", "security",
                                        "logoff", "password", "help"};
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++)
        if (!strcmp(name, names[i]))
            return (W2kPage)i;
    return W2K_WELCOME;
}

static void set_text(char **field, const Json *state, const char *key)
{
    if (json_get(state, key)) {
        g_free(*field);
        *field = g_strdup(json_str(state, key, ""));
    }
}

int main(int argc, char **argv)
{
    char *problem, *cache;
    int width, height;

    if (argc != 6 || sscanf(argv[4], "%dx%d", &width, &height) != 2) {
        fputs("usage: w2k-render ASSETS LANG OUT.png WIDTHxHEIGHT STATE\n", stderr);
        return 2;
    }
    cache = g_strdup_printf("%s.fonts", argv[3]);
    W2kAssets *assets = !strcmp(argv[2], "xp") ? w2k_assets_open_xp(argv[1], cache, &problem)
                                             : w2k_assets_open(argv[1], argv[2], cache, &problem);
    if (!assets) {
        fprintf(stderr, "w2k-render: %s\n", problem);
        return 1;
    }
    Json *state = json_parse(argv[5], NULL);
    if (!state || state->type != J_OBJECT) {
        fputs("w2k-render: STATE is no JSON object\n", stderr);
        return 2;
    }
    W2kScreen *s = w2k_screen_new(assets, json_str(state, "user", ""), json_str(state, "domain", ""));
    const char *page = json_str(state, "page", "welcome");
    Json *v;
    s->page = page_of(page);
    g_string_assign(s->password, json_str(state, "password", ""));
    w2k_set_actions(s, json_truthy(state, "session", FALSE), json_truthy(state, "can_sleep", FALSE),
                    json_truthy(state, "can_hibernate", FALSE));
    if ((v = json_get(state, "focus")) && v->type == J_NUMBER)
        s->focus = (guint32)v->number;
    if ((v = json_get(state, "pressed")) && v->type == J_NUMBER)
        s->pressed = (guint32)v->number;
    if (json_truthy(state, "typed", FALSE) && w2k_field(s)) {
        w2k_set_focus(s, s->focus);
        text_edit_to_end(&s->edit, w2k_field(s));
    }
    s->caret = json_truthy(state, "caret", TRUE);
    s->expanded = json_truthy(state, "expanded", FALSE);
    s->dialup = json_truthy(state, "dialup", FALSE);
    s->can_cancel = json_truthy(state, "can_cancel", FALSE);
    s->authenticating = json_truthy(state, "authenticating", FALSE);
    s->combo_open = json_truthy(state, "combo_open", FALSE);
    if ((v = json_get(state, "message")) && v->type == J_ARRAY && v->items->len == 2) {
        Json *title = v->items->pdata[0], *text = v->items->pdata[1];
        w2k_set_message(s, title->type == J_STRING ? title->string : "", text->type == J_STRING ? text->string : "");
    }
    if ((v = json_get(state, "message_strings")) && v->type == J_ARRAY && v->items->len == 2)
        w2k_set_message(s, w2k_string(assets, (guint32)((Json *)v->items->pdata[0])->number),
                        w2k_string(assets, (guint32)((Json *)v->items->pdata[1])->number));
    s->message_pressed = json_truthy(state, "message_pressed", FALSE);
    if ((v = json_get(state, "action")) && v->type == J_NUMBER)
        s->action = CLAMP((int)v->number, 0, s->action_count - 1);
    s->combo_highlight = s->action;
    if ((v = json_get(state, "highlight")) && v->type == J_NUMBER)
        s->combo_highlight = CLAMP((int)v->number, 0, s->action_count - 1);
    set_text(&s->lock_message, state, "lock_message");
    set_text(&s->logon_name, state, "logon_name");
    set_text(&s->logon_date, state, "logon_date");
    set_text(&s->logoff_user, state, "logoff_user");

    const char *under = json_str(state, "under", NULL);
    if (under) {
        if ((v = json_get(state, "under_moved")) && v->type == J_ARRAY && v->items->len == 2) {
            W2kPage over = s->page;
            Rect first;
            s->page = page_of(under);
            w2k_geometry(s, width, height, &first, NULL, NULL);
            s->moved = (Rect){first.x + (int)((Json *)v->items->pdata[0])->number,
                              first.y + (int)((Json *)v->items->pdata[1])->number, 1, 1};
            s->moved_page = s->page;
            s->page = over;
        }
        s->under = page_of(under);
    }
    if ((v = json_get(state, "moved")) && v->type == J_ARRAY && v->items->len == 2) {
        Rect first;
        w2k_geometry(s, width, height, &first, NULL, NULL);
        *(under ? &s->over_moved : &s->moved) = (Rect){first.x + (int)((Json *)v->items->pdata[0])->number,
                          first.y + (int)((Json *)v->items->pdata[1])->number, 1, 1};
        if (!under)
            s->moved_page = s->page;
    }
    if ((v = json_get(state, "message_moved")) && v->type == J_ARRAY && v->items->len == 2)
        s->message_moved = (Rect){(int)((Json *)v->items->pdata[0])->number,
                                  (int)((Json *)v->items->pdata[1])->number, 1, 1};

    if (s->page == W2K_HELP) {   /* "frame": its animation's */
        s->page = s->under ? s->under : W2K_WELCOME;
        w2k_open_help(s);
        if (assets->help && (v = json_get(state, "frame")) && v->type == J_NUMBER)
            s->help_since -= (gint64)((v->number + 0.5) * assets->help->frame_ms * 1000);
    }

    cairo_surface_t *surface;
    if (!strcmp(page, "status")) {
        W2kStatus *status = w2k_status_new(s, json_str(state, "line", ""), width, height);
        Json *phase = json_get(state, "phase");
        cairo_t *cr = cairo_create(status->base);
        if (phase && phase->type == J_NUMBER)
            w2k_status_wave(status, cr, status->place.x, status->place.y, (int)phase->number % status->place.w);
        cairo_destroy(cr);
        surface = cairo_surface_reference(status->base);
        printf("{\"strip\": [%d, %d, %d, %d]}\n", status->place.x, status->place.y, status->place.w, status->place.h);
        w2k_status_free(status);
        return cairo_surface_write_to_png(surface, argv[3]) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }
    surface = w2k_render(s, width, height);
    if (cairo_surface_write_to_png(surface, argv[3]) != CAIRO_STATUS_SUCCESS) {
        fprintf(stderr, "w2k-render: cannot write %s\n", argv[3]);
        return 1;
    }
    Rect outer;
    int cx, cy, count;
    guint32 order[32];
    w2k_geometry(s, width, height, &outer, &cx, &cy);
    count = w2k_tab_order(s, order, 32);
    printf("{\"outer\": [%d, %d, %d, %d], \"client\": [%d, %d], \"base\": [%d, %d], \"tab\": [", outer.x, outer.y,
           outer.w, outer.h, cx, cy, s->base_x, s->base_y);
    for (int i = 0; i < count; i++)
        printf("%s%u", i ? ", " : "", order[i]);
    if (s->message) {
        Rect box = w2k_message_rect(s, width, height);
        printf("], \"message\": [%d, %d, %d, %d", box.x, box.y, box.w, box.h);
    }
    printf("], \"hits\": [");
    if ((v = json_get(state, "points")) && v->type == J_ARRAY)
        for (guint i = 0; i < v->items->len; i++) {
            Json *p = v->items->pdata[i];
            if (p->type == J_ARRAY && p->items->len == 2)
                printf("%s%u", i ? ", " : "", w2k_hit(s, width, height, (int)((Json *)p->items->pdata[0])->number,
                                                     (int)((Json *)p->items->pdata[1])->number));
        }
    puts("]}");
    return 0;
}
