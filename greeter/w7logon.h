/* Windows 7's logon screen (LogonUI) drawn with cairo and Pango (w7logon.c),
 * for the logon greeter, the Welcome and log-off screens and the lock of the
 * Windows 7 shell. Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_W7LOGON_H
#define GREETER_W7LOGON_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

#define W7_CONFIG "/etc/win4wine/win7-greeter.json"

enum {
    W7_IDS_PASSWORD = 13001, W7_IDS_WRONG = 11601, W7_IDS_OK = 12125, W7_IDS_SWITCH_USER = 12123,
    W7_IDS_LOCKED = 13019,
    /* The shutdown options' menu: authui's names of the actions */
    W7_IDS_RESTART = 3012, W7_IDS_SLEEP = 3016, W7_IDS_HIBERNATE = 3022, W7_IDS_POWER_OFF = 3008,
    /* authui's fonts */
    W7_FONT_SMALL = 11800, W7_FONT_BUTTON = 11802, W7_FONT_MESSAGE = 11803, W7_FONT_LARGE = 11804,
    W7_BRANDING = 120,          /* basebrd.dll: the edition's name at 96 DPI */
    W7_OPTIONS_HEIGHT = 96,
};

typedef struct W7Assets W7Assets;

/* The files in ROOT: those greeter/install.sh --win7 copies, or w4w extract-win7's
 * output itself (its system32, branding and pictures folders); with
 * fontconfig pointed at their fonts, its file written in CACHE. NULL with
 * *PROBLEM (to be freed) when one is missing. Before any text is drawn. */
W7Assets *w7_assets_open(const char *root, const char *cache, char **problem);
/* String NUMBER of authui's MUI file; "" without it (never NULL). */
char *w7_string(const W7Assets *assets, guint32 number);
/* Whether they are Japanese. */
gboolean w7_japanese(const W7Assets *assets);
/* A file of the screen's files (FOLDER/NAME where they were extracted), or NULL. */
char *w7_file(const W7Assets *assets, const char *name);
/* A bitmap of authui.dll (alpha kept), or of basebrd.dll. */
Bitmap *w7_bitmap(W7Assets *assets, guint32 number, gboolean basebrd);
/* A bitmap of imageres.dll. */
Bitmap *w7_imageres_bitmap(W7Assets *assets, guint32 number);
/* The logon screen's background for the screen's size (imageres.dll's, as LogonUI chooses and scales it). */
cairo_surface_t *w7_background(W7Assets *assets, int width, int height);

typedef struct {
    char *name, *picture;   /* picture: a path, or NULL */
} W7User;

/* A menu's item: an action (NULL for a separator) and its text. */
typedef struct {
    const char *action;
    char *text;
} W7Item;

/* The logon screen's state; w7_render draws it. Targets are names: "tiles"
 * (the list), "tile:N", "tile" (the chosen user's), "password", "submit",
 * "switch", "accessibility", "shutdown", "more", "ok"; "" for none. */
typedef struct {
    W7Assets *assets;
    W7User *users;
    int count;
    char *user, *picture;     /* the chosen user (picture: NULL for Windows 7's default) */
    gboolean listing;         /* the users to choose from */
    int selected;             /* the listed user with the selection */
    Scroll scroll;            /* the list's */
    GString *password;
    char focus[16], hover[16], pressed[16];
    gboolean caret;
    char *message;            /* LogonUI's text after a failed logon, or NULL */
    gboolean busy;
    W7Item *menu;             /* the shutdown options' menu, or NULL */
    int menu_count, menu_hover;   /* menu_hover: an item's index, or -1 */
    gboolean subpixel;
    gboolean locked;          /* the locked computer: Switch User always, no shutdown buttons */
    gboolean no_switch;       /* unless Fast User Switching is off */
} W7Screen;

/* USERS (COUNT of them, copied) to list; with one, or with USER (and its
 * PICTURE) given, that user's tile is shown directly. */
W7Screen *w7_screen_new(W7Assets *assets, const char *user, const char *picture, const W7User *users, int count);
/* Show the listed user INDEX's tile and password field. */
void w7_choose(W7Screen *screen, int index);
/* Switch User: the list again, the user just shown selected. */
void w7_back_to_list(W7Screen *screen);
void w7_set_message(W7Screen *screen, const char *text);
/* The menu's items (copied; an item without an action is a separator), or NULL with COUNT 0. */
void w7_set_menu(W7Screen *screen, const W7Item *items, int count);
void w7_set(char target[16], const char *name);

/* The target at the point, or "" (into TARGET). */
void w7_hit(W7Screen *screen, int width, int height, int x, int y, char target[16]);
/* A target's rectangle; FALSE when the screen has none. */
gboolean w7_rect(W7Screen *screen, int width, int height, const char *name, Rect *rect);
/* The list's scroll bar, its users in a row, and showing the selected one. */
ScrollArea w7_scroll_area(W7Screen *screen, int width, int height);
int w7_columns(const W7Screen *screen, int width);
void w7_show_selected(W7Screen *screen, int width, int height);
/* The menu's item at the point, or -1. */
int w7_menu_hit(W7Screen *screen, int width, int height, int x, int y);
cairo_surface_t *w7_render(W7Screen *screen, int width, int height);
/* TEXT in authui's font NUMBER at X, Y (centred in CENTER_WIDTH when that is
 * not negative), white with its shadow when the font has one (SHADOW: -1 for
 * the font's, 0 none, 1); its width. */
int w7_text(W7Screen *screen, cairo_t *cr, const char *text, guint32 font, int x, int y, const double color[3],
            int center_width, int shadow);
/* TEXT's logical size in font NUMBER. */
void w7_text_size(W7Screen *screen, const char *text, guint32 font, int *width, int *height);

#endif
