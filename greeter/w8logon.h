/* The locked screen of Windows 8, 8.1 and 10: the lock screen's picture with
 * the time and the day, which slides up, and behind it the user's tile and the
 * password (greeter/shell-lock.c shows it). */
#ifndef GREETER_W8LOGON_H
#define GREETER_W8LOGON_H

#include "w7logon.h"
#include "w8screen.h"

typedef struct {
    W7Assets *assets;
    const W8Look *look;
    gboolean ten;
    char *root, *name, *picture;     /* the files; the user's name and picture (or NULL) */
    gboolean hours24;
    GString *password;
    gboolean front;                  /* the picture covers the page behind it */
    gint64 slide;                    /* when it began to move away (g_get_monotonic_time), or 0 */
    gboolean caret, busy, wrong, others;   /* others: the way to another user's logon */
    char hover[16], pressed[16];
    char shown[64];                  /* the time drawn last */
    cairo_surface_t *screen, *back, *tile;
    int width, height;               /* of those */
} W8Screen;

W8Screen *w8_screen_new(W7Assets *assets, const W8Look *look, const char *root, const char *name, const char *picture);
/* Whether the time shown is not that of now any more. */
gboolean w8_clock_changed(const W8Screen *s);
void w8_open(W8Screen *s);             /* the picture slides away */
gboolean w8_sliding(W8Screen *s);
/* The target at a point: "password", "submit", "ok", "others" or "". */
void w8_hit(W8Screen *s, int width, int height, int x, int y, char target[16]);
cairo_surface_t *w8_render(W8Screen *s, int width, int height);

#endif
