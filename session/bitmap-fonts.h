/* Windows' bitmap fonts for Linux applications (session/bitmap-fonts.c). */
#ifndef BITMAP_FONTS_H
#define BITMAP_FONTS_H

#include <glib.h>

/* The .fon files of FONTS as OpenType files in TARGET, those made for DPI where a
 * family has such; the paths of the .fon files they stand for (g_strfreev). */
char **bitmap_fonts(const char *fonts, const char *target, int dpi);

#endif
