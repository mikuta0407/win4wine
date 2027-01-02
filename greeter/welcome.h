/* XP's Welcome screen drawn with cairo and Pango from the user's XP files
 * (welcome.c): the screen of the logon greeter, of the lock, and of the
 * screens while the session starts and ends.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_WELCOME_H
#define GREETER_WELCOME_H

#include <cairo.h>
#include <glib.h>
#include <pango/pangocairo.h>

#include "res.h"

#define WELCOME_CONFIG "/etc/win4wine/greeter.json"

/* Python's // : floor division. */
int floor_div(int a, int b);

/* ---- bitmaps ---- */

typedef struct {
    int width, height;
    cairo_surface_t *surface;
} Bitmap;

enum { KEY_NONE, KEY_CORNER, KEY_MAGENTA };

/* A DIB (or .bmp file) decoded to a premultiplied ARGB32 surface, or NULL. KEY
 * makes a color transparent (the top-left one, or magenta), ALPHA keeps a
 * 32-bit image's alpha, DIMMED gives the colors of the faded screen. */
Bitmap *bitmap_decode(const guint8 *data, gsize size, int key, gboolean alpha, gboolean dimmed);
void bitmap_free(Bitmap *bitmap);
/* A color as the faded screen behind the shutdown dialog shows it. */
void dim_color(const guint8 in[3], guint8 out[3]);

/* ---- the XP files ---- */

typedef struct {
    char *root, *fonts, *pictures;
    Resources *logonui, *msgina, *winlogon, *luna;   /* luna: NULL without the theme */
    char *face, *bottom_face, *account_face;
    const char *system_face;
    int system_size;
    gboolean english;        /* English XP's files (other languages are set up as English) */
    ResDialog *dialog;       /* msgina's "Turn off computer" */
    GHashTable *bitmaps, *metrics;
} Assets;

enum { MODULE_LOGONUI, MODULE_MSGINA, MODULE_WINLOGON, MODULE_LUNA };

/* The files in ROOT (w4w extract's output) with fontconfig pointed at
 * the XP fonts, its file written in CACHE (NULL: the user's cache); NULL with
 * *PROBLEM (to be freed) when something the screen needs is missing. Before
 * any text is drawn. */
Assets *assets_open(const char *root, const char *cache, char **problem);
/* Never NULL: "" for a string that is not there. */
char *assets_string(const Assets *a, int module, int number);
int assets_int(const Assets *a, int module, int number, int fallback);
Bitmap *assets_bitmap(Assets *a, int module, ResName name, int key, gboolean alpha, gboolean dimmed);
/* A user picture at XP's 48x48: a BMP as it is, other formats scaled; NULL when it cannot be read. */
Bitmap *assets_picture(Assets *a, const char *path, gboolean dimmed);
/* fontconfig's file for the fonts in FONTS, written in DIRECTORY; its path. */
char *welcome_fontconfig(const char *fonts, const char *directory, gboolean english);
/* A string value of KEY in a small JSON object, or NULL. */
char *json_value(const char *text, const char *key);
/* "dpi" of the greeter's configuration (JSON text), 96 by default. */
int config_dpi(const char *config);
/* "classic_logon": true in CONFIG: XP's classic logon in place of the Welcome screen. */
gboolean config_classic_logon(const char *config);
/* The program named INSTALLED beside this one, or else BUILT (both greeters are
 * in /usr/local/libexec under other names than in .local/bridge); to be freed. */
char *sibling_program(const char *installed, const char *built);

/* ---- text, placed and simulated as GDI's DrawText does it ---- */

typedef struct Block Block;

typedef struct {
    gboolean bold, italic, underline, mnemonic;
    const char *family;   /* NULL: the left panel's face */
    int width;            /* where it wraps, and the box it is aligned in; -1: none */
    char align;           /* 'l', 'c', 'r' */
} TextStyle;
#define TEXT_PLAIN ((TextStyle){FALSE, FALSE, FALSE, FALSE, NULL, -1, 'l'})

Block *text_layout(Assets *a, const char *text, int px, TextStyle style);
void text_size(const Block *block, int *width, int *height);
int text_line_height(const Block *block);
void text_draw(cairo_t *cr, const Block *block, int x, int y, const guint8 color[3]);
void text_free(Block *block);
/* Pango's context of the screens' text (96 DPI, hinted metrics). */
PangoContext *text_context(void);

/* ---- drawing ---- */

void draw_fill(cairo_t *cr, const guint8 color[3], int x, int y, int w, int h);
void draw_blit(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, double alpha, gboolean nearest);
/* Stretch B over the rectangle keeping its borders. */
void draw_nine(cairo_t *cr, const Bitmap *b, int x, int y, int w, int h, int left, int top, int right, int bottom);

/* ---- the screen ---- */

typedef struct {
    char *name, *display, *picture;   /* picture: a path, or NULL */
    gboolean password;
    char *note;                        /* a line under the name, as "2 programs running." */
} WelcomeUser;

typedef enum { MODE_LIST, MODE_LOGON, MODE_WELCOME, MODE_STATUS } WelcomeMode;
typedef enum { BUTTON_NONE, BUTTON_STANDBY, BUTTON_OFF, BUTTON_RESTART, BUTTON_CANCEL } WelcomeButton;

typedef struct {
    int x, y, w, h;
} Rect;

/* ---- a vertical scroll bar: the list of accounts when it is higher than its place ---- */

typedef enum { SCROLL_NONE, SCROLL_UP, SCROLL_DOWN, SCROLL_PAGE_UP, SCROLL_PAGE_DOWN, SCROLL_THUMB } ScrollPart;

typedef struct {
    int offset;                  /* the pixels scrolled away above */
    ScrollPart hover, pressed;
    int grip;                    /* SCROLL_THUMB pressed: the pointer below the thumb's top */
} Scroll;

typedef struct {
    Rect bar;                    /* as high as the view; w 0: everything fits */
    int content;                 /* the list's height */
} ScrollArea;

/* Windows' DirectUI: a line is 10 pixels, a page 10 less than the view, and a
 * notch of the wheel 3 lines (measured on XP and Windows 7). */
enum { SCROLL_LINE = 10, SCROLL_WHEEL = 30 };

void scroll_to(Scroll *s, const ScrollArea *a, int offset);
/* Scroll as little as shows the list's pixels from TOP to BOTTOM. */
void scroll_show(Scroll *s, const ScrollArea *a, int top, int bottom);
Rect scroll_thumb(const Scroll *s, const ScrollArea *a);
ScrollPart scroll_part_at(const Scroll *s, const ScrollArea *a, int x, int y);
/* The left button went down at X, Y; whether that was on the bar. While it is
 * held, scroll_drag follows the pointer and scroll_repeat goes on with the
 * arrow or the page; both tell whether the list moved. */
gboolean scroll_press(Scroll *s, const ScrollArea *a, int x, int y);
gboolean scroll_drag(Scroll *s, const ScrollArea *a, int y);
gboolean scroll_repeat(Scroll *s, const ScrollArea *a, int x, int y);

/* The Welcome screen's state. mode: MODE_LIST (choose an account, maybe with
 * the password box of the selected one), MODE_LOGON (Welcome, after a
 * successful password), MODE_WELCOME (the big "welcome" alone, as XP shows
 * while the session starts) or MODE_STATUS (centered logo and one line, for
 * "Logging off..." and the like). */
typedef struct {
    Assets *assets;
    int dpi;
    WelcomeUser *users;
    int count;
    WelcomeMode mode;
    int hover, selected;          /* an account's index, or -1 */
    GString *password;
    gboolean prompt;              /* whether the selected account shows its password box */
    gboolean error;
    const char *error_title, *error_text;   /* the balloon's instead of the wrong password's; or NULL */
    char *status;
    double slide;                 /* MODE_LOGON: 1 at the account's place in the list ... 0 in the middle */
    gboolean power;               /* whether "Turn off computer" is offered */
    gboolean power_hover;
    gboolean dialog;              /* the "Turn off computer" dialog */
    WelcomeButton dialog_hover, dialog_pressed, dialog_focus;
    WelcomeButton tooltip;        /* over the shutdown dialog, at tooltip_x, tooltip_y */
    int tooltip_x, tooltip_y;
    gboolean can_standby, can_hibernate;
    gboolean shift;               /* held down: the dialog offers hibernation instead of standby */
    gboolean caret;
    Scroll scroll;                /* the list of accounts */
    int caret_at, selected_from, selected_to;   /* characters of the password (textedit.h) */
    /* private */
    int password_scroll;
    cairo_surface_t *layers[2];
    int layer_width, layer_height;
} WelcomeScreen;

WelcomeScreen *welcome_screen_new(Assets *assets, int dpi);
/* Adds an account (the strings are copied; DISPLAY and PICTURE may be NULL); its index. */
int welcome_add_user(WelcomeScreen *s, const char *name, const char *display, const char *picture);
/* What the sessions tell the logon screen, which cannot enter a home folder:
 * each user's picture (xp-explorer/helpers/useraccounts.c) under the login name,
 * and the number of programs running in a locked session (xp-lock.c) under
 * ".programs-NAME". Every user may write there: only a file of the account's
 * own counts, and as a picture only a bitmap of the size User Accounts writes. */
#ifndef WELCOME_SHARED
#define WELCOME_SHARED "/var/lib/win4wine/pictures"
#endif
/* The picture that NAME chose in User Accounts there (to be freed), or NULL. */
char *welcome_chosen_picture(const char *name);
/* The note "N programs running." under USER's name; none for 0. */
void welcome_set_programs(WelcomeScreen *s, int user, int count);
void welcome_set_note(WelcomeScreen *s, int user, const char *note);
void welcome_set_status(WelcomeScreen *s, const char *status);
/* Forget the screens kept behind the shutdown dialog (when it opens). */
void welcome_clear_layers(WelcomeScreen *s);

/* Whether BUTTON_STANDBY is "Hibernate" now. */
gboolean welcome_hibernates(const WelcomeScreen *s);
int welcome_px(const WelcomeScreen *s, int value);
int welcome_pt(const WelcomeScreen *s, int points);
/* The account under the pointer, or -1. */
int welcome_item_at(WelcomeScreen *s, int width, int height, int x, int y);
/* The list's scroll bar, and showing the account INDEX. */
ScrollArea welcome_scroll_area(WelcomeScreen *s, int width, int height);
void welcome_show_user(WelcomeScreen *s, int width, int height, int index);
Rect welcome_power_rect(WelcomeScreen *s, int width, int height);
void welcome_password_rects(WelcomeScreen *s, int width, int height, Rect *edit, Rect *go);
/* The character of the password that X is before: the nearest gap. */
int welcome_password_at(WelcomeScreen *s, int width, int height, int x);
/* The shutdown dialog's button (BUTTON_STANDBY... BUTTON_CANCEL) or its frame (BUTTON_NONE). */
Rect welcome_dialog_rect(WelcomeScreen *s, int width, int height, WelcomeButton button);

void welcome_draw(WelcomeScreen *s, cairo_t *cr, int width, int height);
/* The whole screen as an RGB24 surface. While the shutdown dialog fades the
 * screen, FADE runs from 0 to 1. */
cairo_surface_t *welcome_render(WelcomeScreen *s, int width, int height, double fade);

#endif
