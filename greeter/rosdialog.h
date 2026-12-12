/* ReactOS's logon screen (msgina's dialogs) drawn with cairo and Pango
 * (rosdialog.c), for the logon greeter and the lock of the ReactOS shell.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_ROSDIALOG_H
#define GREETER_ROSDIALOG_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

#define ROS_CONFIG "/etc/win4wine/reactos-greeter.json"

enum {
    ROS_IDD_WELCOME = 1100, ROS_IDD_LOGON = 1200, ROS_IDD_SHUTDOWN = 1800,
    ROS_IDC_USERNAME = 1201, ROS_IDC_PASSWORD = 1202, ROS_IDC_DOMAIN = 1203, ROS_IDC_SHUTDOWN = 1204,
    /* The locked computer: "Computer Locked", and after Ctrl+Alt+Delete "Unlock
     * Computer", whose message msgina sets from IDS_LOCKMSG with the computer's
     * and the user's names; a wrong password's message box (IDS_COMPUTERLOCKED
     * over IDS_LOCKEDWRONGPASSWORD). */
    ROS_IDD_LOCKED = 1400, ROS_IDD_UNLOCK = 1500,
    ROS_IDC_LOCKED_MESSAGE = 1401, ROS_IDC_UNLOCK_MESSAGE = 1501, ROS_IDC_UNLOCK_USERNAME = 1502,
    ROS_IDC_UNLOCK_PASSWORD = 1503,
    ROS_IDS_COMPUTERLOCKED = 40009, ROS_IDS_LOCKEDWRONGPASSWORD = 40010, ROS_IDS_LOCKMSG = 40011,
    ROS_IDI_LOCK = 115,
    ROS_IDC_ACTION = 2001, ROS_IDC_DESCRIPTION = 2002,
    ROS_IDS_SHUTDOWN = 50001, ROS_IDS_RESTART = 50002, ROS_IDS_SLEEP = 50003,
    ROS_IDS_SHUTDOWN_DESC = 50006, ROS_IDS_RESTART_DESC = 50007, ROS_IDS_SLEEP_DESC = 50008,
    ROS_IDS_LOGONTITLE = 40015, ROS_IDS_WRONG = 40016,
    ROS_IDI_KEYBOARD = 109, ROS_IDI_SHUTDOWN = 22,
    ROS_IDOK = 1, ROS_IDCANCEL = 2,
};

/* ReactOS's files that the logon screen reads (greeter/install.sh copies them). */
typedef struct {
    char *root;
    guint32 language;
    Resources *msgina;
    Bitmap *banner, *bar, *wallpaper;
    cairo_surface_t *keyboard, *shutdown, *lock;   /* icons; NULL without one */
} RosAssets;

/* The files in ROOT (w4w extract-reactos's output) in LANG ("en" or "ja"), with
 * fontconfig pointed at ReactOS's fonts, its file written in CACHE; NULL with
 * *PROBLEM (to be freed) when one is missing. Before any text is drawn. */
RosAssets *ros_assets_open(const char *root, const char *lang, const char *cache, char **problem);
/* String NUMBER of msgina in the language; "" without it (never NULL). */
char *ros_string(const RosAssets *assets, guint32 number);

typedef enum { ROS_NONE, ROS_WELCOME, ROS_LOGON, ROS_SHUTDOWN, ROS_LOCKED, ROS_UNLOCK } RosPage;

/* The logon screen's state; ros_render draws it. */
typedef struct {
    RosAssets *assets;
    RosPage page;               /* ROS_NONE: the wallpaper alone */
    GString *user, *password;
    char *domain;
    guint32 focus;              /* a control's id */
    gboolean caret;
    guint32 pressed;            /* a button's id, or 0 */
    char *message_title, *message;   /* a message box over the dialog; NULL without one */
    guint32 actions[3][2];      /* the shutdown dialog's: a name's and a description's string */
    int action_count, action;
    char *lock_message;         /* IDS_LOCKMSG for the locked computer's dialogs */
    /* private */
    const char *family;
    int px, base_x, base_y;
    cairo_surface_t *scaled;    /* the wallpaper at the screen's size */
    int scaled_width, scaled_height;
} RosScreen;

RosScreen *ros_screen_new(RosAssets *assets, const char *user, const char *domain);
/* A message box over the dialog (copies); NULL takes it away. */
void ros_set_message(RosScreen *screen, const char *title, const char *text);
/* The screen as an RGB24 surface. */
cairo_surface_t *ros_render(RosScreen *screen, int width, int height);
/* The wallpaper alone, left on the root window while the session starts. */
cairo_surface_t *ros_background(RosScreen *screen, int width, int height);
/* The dialog's outer rectangle and its client origin, centred on the screen (DS_CENTER). */
void ros_geometry(RosScreen *screen, int width, int height, Rect *outer, int *client_x, int *client_y);
/* The id of the enabled control at the point, or 0. */
guint32 ros_hit(RosScreen *screen, int width, int height, int x, int y);
/* The controls that Tab visits, in order: at most MOST ids into IDS; their number. */
int ros_tab_order(RosScreen *screen, guint32 *ids, int most);

#endif
