/* The session user's desktop, as Display Properties has it, for the screens
 * that stand in front of it (XP's Ctrl+Alt+Delete and its lock screen). */
#ifndef WIN4WINE_WALLPAPER_H
#define WIN4WINE_WALLPAPER_H
#include <cairo.h>

/* The desktop of the Wine prefix PREFIX at WIDTH x HEIGHT, from its user.reg:
 * the colour and, where it can be read, the wallpaper. NULL without user.reg. */
cairo_surface_t *wallpaper_desktop(const char *prefix, int width, int height);
#endif
