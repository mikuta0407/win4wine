/* ReactOS's logon screen (msgina's dialogs) drawn with cairo and Pango
 * (rosdialog.c), for the logon greeter, the status dialog of the session's start and end
 * (greeter/ros-splash.c) and the lock of the ReactOS shell.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_ROSDIALOG_H
#define GREETER_ROSDIALOG_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

#define ROS_CONFIG "/etc/win4wine/reactos-greeter.json"

enum {
    ROS_IDD_STATUS = 1000, ROS_IDD_WELCOME = 1100, ROS_IDD_LOGON = 1200, ROS_IDD_SHUTDOWN = 1800,
    ROS_IDC_STATUS_MESSAGE = 1001, ROS_IDC_BAR = 1008,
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
    ROS_IDS_SHUTDOWN = 50001, ROS_IDS_RESTART = 50002, ROS_IDS_SLEEP = 50003, ROS_IDS_HIBERNATE = 50004,
    ROS_IDS_SHUTDOWN_DESC = 50006, ROS_IDS_RESTART_DESC = 50007, ROS_IDS_SLEEP_DESC = 50008,
    ROS_IDS_HIBERNATE_DESC = 50009,
    ROS_IDS_LOGONTITLE = 40015, ROS_IDS_WRONG = 40016,
    ROS_IDI_KEYBOARD = 109, ROS_IDI_SHUTDOWN = 22,
    ROS_IDOK = 1, ROS_IDCANCEL = 2,
    /* winlogon.exe's lines for the status dialog */
    ROS_IDS_PERSONAL = 1679, ROS_IDS_SHUTTINGDOWN = 1684, ROS_IDS_SAVING = 1687, ROS_IDS_LOGGINGOFF = 1691,
    ROS_IDS_STARTINGUP = 1690,
    /* msgina moves the status dialog's bar this many pixels each time */
    ROS_BAR_STEP = 7, ROS_BAR_MS = 20,
};

/* ReactOS's files that the logon screen reads (greeter/install.sh copies them). */
typedef struct {
    char *root;
    guint32 language;
    Resources *msgina;
    Resources *winlogon;        /* NULL without it (extracted earlier, or the greeter's own copy) */
    Bitmap *banner, *bar, *wallpaper;
    cairo_surface_t *keyboard, *shutdown, *lock;   /* icons; NULL without one */
} RosAssets;

/* The files in ROOT (w4w extract-reactos's output) in LANG ("en" or "ja"), with
 * fontconfig pointed at ReactOS's fonts, its file written in CACHE; NULL with
 * *PROBLEM (to be freed) when one is missing. Before any text is drawn. */
RosAssets *ros_assets_open(const char *root, const char *lang, const char *cache, char **problem);
/* String NUMBER of msgina in the language; "" without it (never NULL). */
char *ros_string(const RosAssets *assets, guint32 number);
/* The same of winlogon.exe. */
char *ros_winlogon_string(const RosAssets *assets, guint32 number);

typedef enum { ROS_NONE, ROS_WELCOME, ROS_LOGON, ROS_SHUTDOWN, ROS_LOCKED, ROS_UNLOCK, ROS_STATUS } RosPage;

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
    guint32 actions[4][2];      /* the shutdown dialog's: a name's and a description's string */
    int action_count, action;
    char *lock_message;         /* IDS_LOCKMSG for the locked computer's dialogs */
    char *status;               /* the status dialog's line */
    int bar;                    /* how far its bar has moved to the right */
    /* private */
    const char *family;
    int px, base_x, base_y;
    cairo_surface_t *scaled;    /* the wallpaper at the screen's size */
    int scaled_width, scaled_height;
} RosScreen;

RosScreen *ros_screen_new(RosAssets *assets, const char *user, const char *domain);
/* One more action in the shutdown dialog: its name's and its description's string. */
void ros_add_action(RosScreen *screen, guint32 name, guint32 description);
/* A message box over the dialog (copies); NULL takes it away. */
void ros_set_message(RosScreen *screen, const char *title, const char *text);
/* The screen as an RGB24 surface. */
cairo_surface_t *ros_render(RosScreen *screen, int width, int height);
/* The wallpaper alone, left on the root window while the session starts. */
cairo_surface_t *ros_background(RosScreen *screen, int width, int height);
/* The dialog's outer rectangle and its client origin, centred on the screen (DS_CENTER). */
void ros_geometry(RosScreen *screen, int width, int height, Rect *outer, int *client_x, int *client_y);
/* The place of the status dialog's bar on the screen, and the bar alone at X, Y. */
Rect ros_bar(RosScreen *screen, int width, int height);
void ros_draw_bar(RosScreen *screen, cairo_t *cr, int x, int y);
/* The id of the enabled control at the point, or 0. */
guint32 ros_hit(RosScreen *screen, int width, int height, int x, int y);
/* The controls that Tab visits, in order: at most MOST ids into IDS; their number. */
int ros_tab_order(RosScreen *screen, guint32 *ids, int most);

#endif
