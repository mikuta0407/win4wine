/* The session's XSETTINGS manager for its cursor theme (session/xsettings.c). */
#ifndef XSETTINGS_H
#define XSETTINGS_H

#include <xcb/xcb.h>

/* Own the XSETTINGS selection of SCREEN with Gtk/CursorThemeName THEME and,
 * when SIZE >= 0, Gtk/CursorThemeSize SIZE, unless another manager has it.
 * The window it returns (XCB_NONE: none) holds them; it lasts as long as
 * C's connection. */
xcb_window_t xsettings_serve(xcb_connection_t *c, int screen, const char *theme, int size);

#endif
