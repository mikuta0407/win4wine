#ifndef GREETER_XPCLASSIC_H
#define GREETER_XPCLASSIC_H

#include "welcome.h"

typedef enum {
    XPCLASSIC_USERNAME,
    XPCLASSIC_PASSWORD,
    XPCLASSIC_OK,
    XPCLASSIC_CANCEL,
    XPCLASSIC_SHUTDOWN
} XpClassicFocus;

void xpclassic_draw(Assets *assets, cairo_t *cr, int width, int height, int dpi,
                    const char *username, const char *password,
                    XpClassicFocus focus, gboolean error, gboolean caret);
int xpclassic_control_at(Assets *assets, int width, int height, int dpi, int x, int y);

#endif
