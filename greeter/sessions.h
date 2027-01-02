/* The session menu of the logon screens (sessions.c): a link in the screen's
 * upper right corner, with the sessions that are installed.
 *
 * Windows has nothing like it; it is win4wine's own, for who cannot log on to
 * one shell, or wants another for once. Without a choice each user gets the
 * session they got before (ldm_session_for), and so they do at the logon after
 * the next: of a choice only X11 or Wayland for the screen's own shell stays.
 * F9 opens the list too, for the arrow keys, Enter and Escape.
 * Without a second session there is no menu.
 * Built into each greeter (bridge-wm/build.sh); greeter.c draws it over the
 * screen and gives it the events first. */
#ifndef GREETER_SESSIONS_H
#define GREETER_SESSIONS_H

#include <cairo.h>
#include <glib.h>

/* Its look, as the screen's own menus have it. Colors are 0xAARRGGBB. */
typedef struct {
    const char *font;               /* a list of families */
    guint32 text, shadow;           /* the link's, on the screen's background; shadow 0 for none */
    guint32 face, edge, item;       /* the list's background, border and sessions */
    guint32 hot, hot_text;          /* the session under the pointer */
    gboolean underline;             /* links as on a page of that time */
} SessionStyle;

/* SESSIONS: their keys, each followed by its name; NULL-terminated, and copied. */
void sessions_open(const SessionStyle *style, gboolean japanese, int dpi, const char *const *sessions);
/* The session that was chosen, or NULL. */
const char *sessions_chosen(void);
/* Draw it on SURFACE, WIDTH wide. CURRENT: the session that starts without a choice. */
void sessions_draw(cairo_surface_t *surface, int width, const char *current);
/* The list is not shown any more. */
void sessions_close(void);

/* Events: whether the menu took them. CHANGED becomes TRUE when it is to be drawn again. */
gboolean sessions_motion(int x, int y, gboolean *changed);   /* then the pointer is a hand */
gboolean sessions_press(int x, int y);
gboolean sessions_key(const char *name);

#endif
