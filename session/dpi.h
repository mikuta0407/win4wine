/* The shell's DPI (LogPixels) and font smoothing, and the matching settings
 * for Linux applications (session/dpi.c). */
#ifndef DPI_H
#define DPI_H

#include <glib.h>
#include <stdbool.h>
#include <xcb/xcb.h>

#define DPI_DEFAULT 96

/* LogPixels as Wine reads it: the user's, then the hardware profile's, else
 * 96; MACHINE_FIRST (the XP and Windows 2000 shells, whose Display
 * Properties change only the machine's) the hardware profile's first. */
int dpi_prefix(const char *prefix, bool machine_first);
/* Whether XP's font smoothing is ClearType (Display Properties, Effects) in the prefix. */
bool dpi_prefix_cleartype(const char *prefix);
/* XP's SM_CXCURSOR: 32 up to 144 DPI, 64 above (measured at 144 and 168 DPI). */
int dpi_cursor_size(int dpi);
/* ENV with the variables for Linux applications started in the session. On
 * Wayland, applications take each output's scale from the compositor. */
char **dpi_environment(char **env, int dpi, bool wayland);
/* Set Xft.dpi, Xft.rgba for ClearType, and xterm's copy and paste keys in ROOT's
 * resources (what xrdb -merge does). */
void dpi_set_resources(xcb_connection_t *c, xcb_window_t root, int dpi, bool cleartype);

#endif
