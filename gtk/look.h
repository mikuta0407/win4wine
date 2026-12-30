/* The shell's look for GTK: what the Qt style (qt/) does for Qt, in plain C on
 * cairo and GLib, shared by the engines for GTK 2 (gtk2.c) and GTK 3 (gtk3.c).
 * Everything here is in device pixels. */
#ifndef WIN4WINE_LOOK_H
#define WIN4WINE_LOOK_H

#include <cairo.h>
#include <glib.h>
#include <stdbool.h>

typedef struct { int x, y, w, h; } Box;
typedef struct { int left, right, top, bottom; } Edges;

static inline Box box(int x, int y, int w, int h) { return (Box){ x, y, w, h }; }
static inline Box inset(Box b, int l, int t, int r, int d) { return (Box){ b.x + l, b.y + t, b.w - l - r, b.h - t - d }; }
/* A box of W by H in the middle of B */
static inline Box centered(Box b, int w, int h) { return (Box){ b.x + (b.w - w) / 2, b.y + (b.h - h) / 2, w, h }; }

/* ---- module.c: the resources of a PE file ---- */

typedef struct { const guint8 *data; gsize size; } Bytes;
typedef struct {
    GMappedFile *map;
    Bytes file;
    gsize base;      /* the resource section's place in the file */
    guint32 address; /* and in memory */
} Module;

guint32 u8at(Bytes b, gint64 at); /* 0 outside of B */
guint32 u16at(Bytes b, gint64 at);
guint32 u32at(Bytes b, gint64 at);
bool module_open(Module *m, const char *path);
void module_close(Module *m);
/* A type or a name is a string (in any case), or a number when that is NULL. */
Bytes module_resource(const Module *m, const char *type, int type_number, const char *name, int name_number);
/* An icon (RT_GROUP_ICON) in its deepest image of SIZE pixels, or the next larger or smaller one */
cairo_surface_t *module_icon(const Module *m, int id, int size);
cairo_surface_t *module_bitmap(const Module *m, int id);

/* ---- theme.c: a visual style (.msstyles) ---- */

/* XP's and ReactOS's (format 3, ini text and bitmaps) and Windows Vista's and
 * later ones (format 4, binary properties and PNG images). Classes and
 * properties are in lower case; parts and states are vssym32.h's numbers. */
typedef struct Theme Theme;
Theme *theme_open(const char *file, const char *color, const char *size, int dpi); /* kept until another is opened */
bool theme_modern(const Theme *t); /* format 4 */
bool theme_has(const Theme *t, const char *cls, int part);
int theme_number(const Theme *t, const char *cls, int part, int state, const char *property, int otherwise);
guint32 theme_color(const Theme *t, const char *cls, int part, int state, const char *property, guint32 otherwise);
Edges theme_margins(const Theme *t, const char *cls, int part, int state, const char *property);
/* One state's image, unstretched; { 0, 0 } without one */
Box theme_size(const Theme *t, const char *cls, int part, int state);
void theme_draw(const Theme *t, cairo_t *cr, Box b, const char *cls, int part, int state);

/* ---- look.c: the settings, from the prefix's registry ---- */

typedef struct {
    char family[64];
    int pixels; /* of the em */
    bool bold, italic;
} Font;

typedef struct {
    /* COLOR_* of GetSysColor, as 0xrrggbb */
    guint32 face, light, hilight, shadow, dk_shadow, button_text, gray_text, window, window_text, window_frame,
        highlight, highlight_text, menu, menu_text, scroll_bar, info, info_text, workspace, hot_track,
        active_title, active_title2, title_text, inactive_title, inactive_title2, inactive_title_text, menu_bar, menu_hilight;
    Font message, menu_font, status, caption;
    int dpi;
    int scroll;       /* SM_CXVSCROLL */
    int menu_height;  /* SM_CYMENUSIZE */
    int menu_delay, wheel_lines, double_click, caret_blink;
    int smoothing;    /* of fonts: 0 none, 1 gray, 2 ClearType */
    bool underlines;  /* SPI_GETKEYBOARDCUES */
    bool flat_menus;  /* SPI_GETFLATMENU */
    Theme *theme;     /* the visual style in use; NULL in the classic look */
    bool modern;      /* theme_modern(theme) */
} Look;

extern Look look;
/* Read the settings; whether they are other ones than before. */
bool look_load(void);
/* Call CHANGED when the shell's settings changed (after look_load). */
void look_watch(void (*changed)(void));
/* A length at 96 DPI in the look's DPI */
int px(int length);
/* The registry's Windows path as a Linux one, or NULL */
char *look_unix_path(const char *windows);
/* A folder with an icon theme "win4wine" of the disc's own message box, folder, drive
 * and tool bar pictures over the icons named UNDER, made when it is not there; or NULL. */
const char *look_icons(const char *under);

/* ---- text.c: lines as high as Windows' ---- */

void text_like_windows(void); /* once, after look_load */
int text_line(const Font *f);  /* a line's height */

/* ---- draw.c: the controls, classic or with the theme ---- */

enum {
    DISABLED = 1, HOT = 2, DOWN = 4, ON = 8, MIXED = 16, FOCUS = 32, DEFAULT = 64, INACTIVE = 128,
    AROUND = 256, /* the pointer is on another part of the control */
};
enum { UP, DOWNWARDS, LEFT, RIGHT };
enum { TOP_SIDE, BOTTOM_SIDE, LEFT_SIDE, RIGHT_SIDE };
enum { SCROLLS_H = 1, SCROLLS_V = 2 }; /* scroll bars that a field shows */

void fill(cairo_t *cr, int x, int y, int w, int h, guint32 color);
void fill_box(cairo_t *cr, Box b, guint32 color);
void frame(cairo_t *cr, Box b, guint32 top_left, guint32 bottom_right);

void draw_button(cairo_t *cr, Box b, int state);
void draw_tool_button(cairo_t *cr, Box b, int state);            /* flat until touched */
void draw_check(cairo_t *cr, Box b, bool radio, int state);
int check_size(bool radio);
void draw_arrow(cairo_t *cr, Box b, int direction, int state, guint32 color);
void draw_focus(cairo_t *cr, Box b, guint32 background);

void draw_field(cairo_t *cr, Box b, int state, int scrolls);     /* an edit control's border and inside */
void draw_field_border(cairo_t *cr, Box b, int state, int scrolls);
void draw_view_border(cairo_t *cr, Box b, bool tree, guint32 inside); /* a list's */
void draw_combo(cairo_t *cr, Box b, Box arrow, bool editable, int state, int arrow_state);
int combo_border(bool editable);                                 /* around its arrow */
void draw_spin(cairo_t *cr, Box b, int state);                   /* the field */
void draw_spin_button(cairo_t *cr, Box b, bool up, int state);
int spin_width(void);
int spin_border(void);

void draw_scroll_track(cairo_t *cr, Box b, bool vertical, bool after, int state);
void draw_scroll_thumb(cairo_t *cr, Box b, bool vertical, int state);
void draw_scroll_arrow(cairo_t *cr, Box b, int direction, int state);

void draw_slider_track(cairo_t *cr, Box b, bool vertical);       /* 4 pixels deep */
void draw_slider_thumb(cairo_t *cr, Box b, bool vertical, int points, int state); /* POINTS: -1 up or left, 1 down or right */
void slider_size(bool vertical, bool pointed, int *length, int *depth);
guint32 tick_color(void);

void draw_progress(cairo_t *cr, Box b, bool vertical, bool reverse, double fraction, gint64 clock); /* FRACTION < 0: busy */
void draw_progress_track(cairo_t *cr, Box b, bool vertical);

/* B is the tab's place in the row: the selected tab is drawn over its neighbours */
void draw_tab(cairo_t *cr, Box b, int side, bool first, bool last, int state);
void draw_tab_pane(cairo_t *cr, Box b);
void draw_group(cairo_t *cr, Box b, int state);
void draw_header(cairo_t *cr, Box b, int state, bool sorted);
void draw_sort_arrow(cairo_t *cr, Box b, bool up);
void draw_expander(cairo_t *cr, Box b, bool open);               /* a tree's [+] in the middle of B */

void draw_menu_bar(cairo_t *cr, Box b, int state);
void draw_menu_bar_item(cairo_t *cr, Box b, int state);
void draw_menu(cairo_t *cr, Box b);
void draw_menu_item(cairo_t *cr, Box b, int state);              /* DOWN or HOT: selected */
void draw_menu_mark(cairo_t *cr, Box b, bool radio, int state);
void draw_menu_arrow(cairo_t *cr, Box b, bool left, int state);
void draw_menu_separator(cairo_t *cr, Box b);
int menu_gutter(void);                                           /* the marks' column, from the item's edge to its text */
int menu_item_height(int line);                                  /* of a text of LINE pixels */
int menu_separator_height(void);
guint32 menu_text_color(int state);
guint32 menu_bar_text_color(int state);

void draw_tooltip(cairo_t *cr, Box b);
void draw_tool_bar(cairo_t *cr, Box b, bool vertical);
void draw_tool_separator(cairo_t *cr, Box b, bool vertical);     /* between buttons side by side: not VERTICAL */
void draw_grip(cairo_t *cr, Box b, bool vertical);               /* a tool bar's handle */
void draw_status(cairo_t *cr, Box b);
void draw_size_grip(cairo_t *cr, Box b, bool left);

#endif
