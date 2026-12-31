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
/* ENV with the variables for Linux applications started in the session. */
char **dpi_environment(char **env, int dpi);
/* The whole factor by which GTK scales its widgets on X11. */
int dpi_gtk_scale(int dpi);
/* ENV with that factor in GTK's variables, for an X server whose XSETTINGS
 * another manager has. Chromium multiplies them with Xft.dpi, so XSETTINGS
 * comes first. */
char **dpi_gtk_environment(char **env, int dpi);
/* The scale of a Wayland output on which applications have the shell's size. */
double dpi_output_scale(int dpi);
/* Set Xft.dpi, Xft.rgba for ClearType, and xterm's copy and paste keys in ROOT's
 * resources (what xrdb -merge does). */
void dpi_set_resources(xcb_connection_t *c, xcb_window_t root, int dpi, bool cleartype);

#endif
