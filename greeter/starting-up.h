/* XP's and Windows 2000's "Windows is starting up...", and ReactOS's, for greeter/last-picture.c, which draws it
 * without an X server: msgina's dialog, or the Welcome screen as large as the frame buffer. greeter/install.sh has
 * w2k-splash, xp-splash and ros-splash make the files from the user's own files. After the head there are W x H pixels and
 * then each frame's of the dialog's strip, 32 bits each (0x00RRGGBB). */
#ifndef GREETER_STARTING_UP_H
#define GREETER_STARTING_UP_H

#include <stdint.h>

#define STARTING_UP_CLASSIC "/usr/local/share/win4wine/greeter/starting-up-classic"
#define STARTING_UP_WELCOME "/usr/local/share/win4wine/greeter/starting-up-welcome"
#define STARTING_UP_WIN2K "/usr/local/share/win4wine/greeter/starting-up-win2k"
#define STARTING_UP_REACTOS "/usr/local/share/win4wine/greeter/starting-up-reactos"
#define STARTING_UP_MAGIC 0x31555357u /* "WSU1" */

enum { STARTING_UP_MS = 20 }; /* a frame, as in the session (W2K_STATUS_FRAME_MS) */

struct starting_up {
    uint32_t magic, background, w, h, strip_x, strip_y, strip_w, strip_h, frames;
};

#endif
