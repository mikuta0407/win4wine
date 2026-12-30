/* What the screens of Windows 8, 8.1 and 10 outside the desktop share: the
 * security options (greeter/w7-security.c) and the lock screen
 * (greeter/w8logon.c). As measured on the systems in virtual machines, drawn
 * with the session's own Windows fonts. */
#ifndef GREETER_W8SCREEN_H
#define GREETER_W8SCREEN_H

#include <pango/pangocairo.h>

enum { W8_OPTIONS = 5 };

/* Windows 8's and 10's screens, from the screen's centre, or for the buttons
 * at the bottom from the nearest corner to the middle of the symbol */
typedef struct {
    const char *name;
    double background[3], text[3], symbol_size, pixels;
    int x, y, step, height;          /* the list: the first text's line box */
    const char *symbols, *ease, *power;     /* the symbols' font and characters */
    int ease_x, power_x, bottom;            /* ease_x: from the left when positive */
    const char *light;                      /* the list's font */
    guint32 strings[W8_OPTIONS], shut_down, restart, sleep, cancel;
} W8Look;

/* KIND's (win8, win81 or win10), or NULL. */
const W8Look *w8_look(const char *kind);
/* The session's Windows (vista, win7, win8, win81 or win10) by the marker in its
 * prefix, and the marker's "assets", or NULL. */
char *w8_session(const char **kind);
void w8_source(cairo_t *cr, const double color[3]);
PangoLayout *w8_layout(cairo_t *cr, const char *text, const char *face, double pixels);
/* A symbol with the middle of what is drawn of it at X, Y. */
void w8_symbol(cairo_t *cr, const char *text, const char *face, double pixels, double x, double y);

#endif
