/* Windows 7's Ease of Access window on the logon and the locked screen
 * (w7ease.c). Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_W7EASE_H
#define GREETER_W7EASE_H

#include <cairo.h>
#include <glib.h>

#include "w7logon.h"
#include "xwin.h"

typedef struct W7Ease W7Ease;

/* The window over SCREEN, KEY_HELP on already; NULL with *PROBLEM (to be freed) without its files. */
W7Ease *w7_ease_open(W7Screen *screen, int width, int height, unsigned int key_help, char **problem);
void w7_ease_free(W7Ease *ease);
void w7_ease_draw(W7Ease *ease, cairo_t *cr);
/* The options chosen now, for when they are applied. */
unsigned int w7_ease_key_help(const W7Ease *ease);

/* What a key or a click asked for */
typedef enum { EASE_NOTHING, EASE_APPLY, EASE_OK, EASE_CANCEL } EaseAnswer;
/* Whether the window changed. */
gboolean w7_ease_motion(W7Ease *ease, int x, int y);
void w7_ease_press(W7Ease *ease, int x, int y);
EaseAnswer w7_ease_release(W7Ease *ease, int x, int y);
/* A key by its X keysym name. */
EaseAnswer w7_ease_key(W7Ease *ease, const char *name, gboolean shift);
/* The rectangle of "window", "option:N", "ok", "cancel", "apply" or "close" on the screen. */
gboolean w7_ease_rect(const W7Ease *ease, const char *name, Rect *rect);

#endif
