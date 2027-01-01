/* Windows 2000's logon screen (msgina's dialogs) drawn with cairo and Pango
 * (w2kdialog.c), for the logon greeter, the lock, the Ctrl+Alt+Del dialog
 * and the status screens of the Windows 2000 shell. After yuyukkuri's
 * greeter/w2kdialog.py in PR #14.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef GREETER_W2KDIALOG_H
#define GREETER_W2KDIALOG_H

#include "textedit.h"
#include <cairo.h>
#include <glib.h>

#include "luna.h"
#include "rleavi.h"
#include "welcome.h"

#define W2K_CONFIG "/etc/win4wine/win2k-greeter.json"

enum {
    /* msgina's dialogs: "Press Ctrl+Alt+Delete", Logon, Windows Security,
     * Computer Locked, Unlock Computer, Shut Down, Log Off, the status dialog. */
    W2K_IDD_WELCOME = 1400, W2K_IDD_LOGON = 1500, W2K_IDD_PASSWORD = 1700, W2K_IDD_SECURITY = 1800, W2K_IDD_LOCKED = 1900,
    W2K_IDD_UNLOCK = 1950, W2K_IDD_SHUTDOWN = 2200, W2K_IDD_LOGOFF = 2250, W2K_IDD_STATUS = 2450,
    W2K_IDOK = 1, W2K_IDCANCEL = 2,
    /* Logon */
    W2K_IDC_SHUTDOWN = 1501, W2K_IDC_USERNAME = 1502, W2K_IDC_PASSWORD = 1503, W2K_IDC_DOMAIN = 1504,
    W2K_IDC_DIALUP = 1505, W2K_IDC_OPTIONS = 1514, W2K_IDC_LEGAL = 2400,
    /* XP's "Logon Help": its text, its animation, the title; the text; the welcome dialog's link to it */
    W2K_IDD_HELP = 109, W2K_IDC_HELP_TEXT = 2411, W2K_IDC_HELP_ANIMATION = 2412, W2K_IDC_HELP_TITLE = 2414,
    W2K_IDR_HELP_ANIMATION = 2413, W2K_IDS_HELP = 8200, W2K_IDC_HELP_LINK = 2410,
    /* Windows Security */
    W2K_IDC_LOCK = 1800, W2K_IDC_LOGOFF = 1801, W2K_IDC_SHUTDOWN_DIALOG = 1802, W2K_IDC_CHANGE_PASSWORD = 1803,
    W2K_IDC_TASK_MANAGER = 1804, W2K_IDC_LOGON_NAME = 1806, W2K_IDC_LOGON_DATE = 1807,
    /* Computer Locked, Unlock Computer */
    W2K_IDC_LOCKED_ICON = 2403, W2K_IDC_LOCKED_MESSAGE = 1902, W2K_IDC_UNLOCK_ICON = 2404,
    W2K_IDC_UNLOCK_MESSAGE = 1952, W2K_IDC_UNLOCK_USERNAME = 1953, W2K_IDC_UNLOCK_PASSWORD = 1954,
    W2K_IDC_UNLOCK_DOMAIN_LABEL = 1957, W2K_IDC_UNLOCK_DOMAIN = 1956, W2K_IDC_UNLOCK_OPTIONS = 2401,
    W2K_IDC_SMARTCARD = 2406,
    /* "Press Ctrl+Alt+Delete": the reader's picture, the keyboard's and the line beside it;
     * XP's groups around these and around Computer Locked's controls, in the same template */
    W2K_IDC_READER = 2407, W2K_IDC_KEYBOARD = 2408, W2K_IDC_CAD = 2409, W2K_IDC_WELCOME_GROUP = 2418,
    W2K_IDC_LOCKED_GROUP = 2419, W2K_IDC_UNLOCK_GROUP = 2421,
    /* Shut Down, the status dialog */
    W2K_IDC_ACTION = 2201, W2K_IDC_DESCRIPTION = 2202, W2K_IDC_STATUS = 2451,
    /* msgina's strings */
    W2K_IDS_LOCKED_BY_FULL = 1500, W2K_IDS_LOGONTITLE = 1501, W2K_IDS_WRONG = 1505, W2K_IDS_LOCKED = 1518,
    W2K_IDS_LOGGED_ON_FULL = 1519, W2K_IDS_LOCKED_BY = 1550, W2K_IDS_LOGGED_ON = 1551,
    W2K_IDS_LOCKED_OTHER = 1552, W2K_IDS_UNLOCK_WRONG = 1553,
    W2K_IDS_OPTIONS_MORE = 1800, W2K_IDS_OPTIONS_LESS = 1801, W2K_IDS_CAD = 1810,
    W2K_IDS_CAD_POINTS = 1820,
    W2K_IDS_SHUTDOWN = 8000, W2K_IDS_SHUTDOWN_DESC = 8001, W2K_IDS_RESTART = 8002, W2K_IDS_RESTART_DESC = 8003,
    W2K_IDS_SLEEP = 8004, W2K_IDS_SLEEP_DESC = 8005, W2K_IDS_HIBERNATE = 8008, W2K_IDS_HIBERNATE_DESC = 8009,
    W2K_IDS_LOGOFF_USER = 8010, W2K_IDS_LOGOFF_DESC = 8011, W2K_IDS_TAGLINE = 8100,
    /* winlogon.exe's status lines */
    W2K_IDS_STATUS_LOADING = 1682, /* XP's */
    W2K_IDS_STATUS_PERSONAL = 1679, W2K_IDS_STATUS_LOGOFF = 1680, W2K_IDS_STATUS_SHUTDOWN = 1684,
    W2K_IDS_STATUS_SAVING = 1687, W2K_IDS_STATUS_STARTING = 1690,
    /* msgina's icons and bitmaps */
    W2K_IDI_LOGOFF = 21, W2K_IDI_SHUTDOWN = 22, W2K_IDI_KEYBOARD = 109, W2K_IDI_LOCK = 115,
    W2K_IDB_SHUTDOWN = 101, W2K_IDB_STRIP = 103, W2K_IDB_LOGON = 107,
};

/* The winlogon desktop's colour: the "Windows Standard" scheme's Background,
 * or XP's when the files are XP's. */
extern guint8 W2K_DESKTOP[3];

/* A run of the tagline under the banner ("Built on <B>NT</B> Technology"). */
/* What a message box says it is: its icon and, on XP, its sound. */
typedef enum { W2K_MESSAGE_WARNING, W2K_MESSAGE_INFORMATION, W2K_MESSAGE_STOP } W2kMessage;

typedef struct {
    char *text;
    gboolean bold, italic;
} W2kRun;

/* Windows 2000's files that the screens read (greeter/install.sh copies them). */
typedef struct {
    char *root;
    guint32 language;
    Resources *msgina, *winlogon;   /* winlogon: NULL without it (the status lines) */
    Bitmap *banner_logon, *banner_shutdown, *strip;
    gboolean xp;                    /* Windows XP's msgina.dll: its classic logon */
    /* XP's only: the Luna window frames ("classic_logon_theme", NULL for the
     * classic ones), Shut Down's event tracker ("shutdown_event_tracker") and
     * user32's warning icon. */
    Luna *luna;
    gboolean tracker;
    cairo_antialias_t smoothing;    /* "font_smoothing"; none without it, as XP's logon */
    cairo_surface_t *warning;
    cairo_surface_t *information;   /* and its information icon */
    cairo_surface_t *stop;          /* and its critical stop icon */
    RleAvi *help;                   /* "Logon Help"'s animation, once it was opened */
    W2kRun *tagline;
    int tagline_count;
    /* private */
    GHashTable *strings, *icons;
} W2kAssets;

/* The files in ROOT (w4w extract-win2k's output) in LANG ("ja" or "en"), with
 * fontconfig pointed at Windows 2000's fonts, its file written in CACHE; NULL
 * with *PROBLEM (to be freed) when one is missing. Before any text is drawn. */
W2kAssets *w2k_assets_open(const char *root, const char *lang, const char *cache, char **problem);
/* XP's classic logon from ROOT (w4w extract's output): the same msgina
 * dialogs, in the language of XP's own msgina.dll. */
W2kAssets *w2k_assets_open_xp(const char *root, const char *cache, char **problem);
/* String NUMBER of msgina in the language; "" without it. It stays (never NULL). */
const char *w2k_string(W2kAssets *assets, guint32 number);
/* String NUMBER of winlogon.exe; "" without it (to be freed). */
char *w2k_winlogon_string(W2kAssets *assets, guint32 number);
/* "lang" and "assets" of the Windows 2000 prefix's marker (win2k-shell.json)
 * of the user's session, for the session's own screens without the logon
 * screen's configuration; FALSE without one. */
gboolean w2k_session_assets(char **root, char **lang);

typedef enum {
    W2K_NONE, W2K_WELCOME, W2K_LOGON, W2K_SHUTDOWN, W2K_LOCKED, W2K_UNLOCK, W2K_SECURITY, W2K_LOGOFF, W2K_PASSWORD,
    W2K_HELP    /* "Logon Help", over the welcome dialog (w2k_open_help) */
} W2kPage;

/* Change Password's three fields, whatever the template calls them. */
enum { W2K_IDC_OLD_PASSWORD = 0x7001, W2K_IDC_NEW_PASSWORD, W2K_IDC_CONFIRM_PASSWORD };

#define W2K_ACTIONS 6

/* A screen's state; w2k_render draws it. */
typedef struct {
    W2kAssets *assets;
    W2kPage page;             /* W2K_NONE: the desktop's colour alone */
    GString *user, *password;
    char *domain;
    guint32 focus;            /* a control's id */
    gboolean caret;
    guint32 pressed;          /* a button's id, or 0 */
    guint32 hot;              /* the control under the pointer, or 0 (Luna lights it) */
    gboolean message_hot;     /* and whether it is over the message box's OK */
    char *message_title, *message;   /* a message box over the dialog; NULL without one */
    W2kMessage message_kind;
    gboolean message_pressed;
    gboolean expanded;        /* the logon dialog's Options */
    gboolean no_cancel;       /* Unlock Computer's Cancel greyed */
    gboolean can_cancel;      /* the logon dialog's Cancel goes back to where it was opened from */
    gboolean dialup;          /* its dial-up check box */
    gboolean authenticating;  /* the password is checked: every control is disabled (not in XP's Unlock Computer) */
    /* Shut Down: the names' and descriptions' strings; the drop-down list */
    guint32 actions[W2K_ACTIONS][2];
    int action_count, action;
    gboolean combo_open;
    int combo_highlight;
    /* The texts msgina sets at run time: who can unlock, who is logged on and since when */
    char *lock_message, *logon_name, *logon_date, *logoff_user;
    GString *change[3];       /* Change Password's old, new and confirmed password */
    cairo_surface_t *desktop; /* behind the dialog; NULL for the desktop's colour */
    /* private */
    const char *family;
    int px, base_x, base_y;
    TextEdit edit;            /* the caret and the selection of the field EDIT_FIELD */
    guint32 edit_field;
    int edit_scroll;
    gint64 clicked;           /* the last click in a field: when, where and the how manieth in a row */
    int click_x, click_y, clicks;
    gint64 help_since;        /* when "Logon Help" opened */
    W2kPage under;            /* the dialog that PAGE was opened from, which shows behind it; W2K_NONE */
    W2kPage from;             /* the dialog that PAGE took the place of (w2k_turn_to) */
    Rect moved;               /* the dialog's place (x, y) once it was dragged, on page MOVED_PAGE */
    W2kPage moved_page;
    Rect over_moved;          /* the same of the dialog over UNDER */
    gboolean inactive;        /* while the one behind is drawn */
    Rect status_moved;        /* the status dialog's */
    Rect message_moved;       /* the message box's; w: whether it was dragged */
    int drag;                 /* 1: the dialog is dragged by its title bar, 2: the message box, 3: the status dialog */
    int drag_x, drag_y;       /* where in it the pointer holds it */
} W2kScreen;

W2kScreen *w2k_screen_new(W2kAssets *assets, const char *user, const char *domain);
/* A message box over the dialog (copies); NULL takes it away. On XP a warning
 * box sounds XP's exclamation, an information box its asterisk, a stop box its
 * critical stop. */
void w2k_set_message(W2kScreen *screen, const char *title, const char *text);
void w2k_set_information(W2kScreen *screen, const char *title, const char *text);
/* XP's (X): its critical stop icon and sound. */
void w2k_set_stop(W2kScreen *screen, const char *title, const char *text);
/* Shut Down's choices: as at the logon screen (shut down, restart, and
 * standby and hibernate when they can be had), or in the session (log off
 * first). Resets the choice. */
void w2k_set_actions(W2kScreen *screen, gboolean session, gboolean can_sleep, gboolean can_hibernate);
/* The screen as an RGB24 surface. */
cairo_surface_t *w2k_render(W2kScreen *screen, int width, int height);
/* The desktop's colour alone. */
cairo_surface_t *w2k_background(int width, int height);
/* The dialog's outer rectangle and its client origin on a screen of WIDTH x HEIGHT. */
void w2k_geometry(W2kScreen *screen, int width, int height, Rect *outer, int *client_x, int *client_y);
/* The id of the enabled control at the point, or 0. */
guint32 w2k_hit(W2kScreen *screen, int width, int height, int x, int y);
/* The controls that Tab visits, in order: at most MOST ids into IDS; their number. */
/* Whether msgina has a Change Password dialog that the screen can show. */
gboolean w2k_has_password_page(W2kScreen *screen);
int w2k_tab_order(W2kScreen *screen, guint32 *ids, int most);
/* The pointer is at x, y; whether what is lit changed. */
gboolean w2k_hover(W2kScreen *screen, int width, int height, int x, int y);
/* The button whose mnemonic (the letter after "&") is CHARACTER, or 0. */
guint32 w2k_mnemonic(W2kScreen *screen, gunichar character);
/* "Logon Help" over the welcome dialog, if msgina has it; the milliseconds until its animation's next
 * picture. */
gboolean w2k_open_help(W2kScreen *screen);
int w2k_help_wait(const W2kScreen *screen);
/* PAGE in the dialog's place; or over it, which then shows behind as an inactive window; and back. */
void w2k_turn_to(W2kScreen *screen, W2kPage page, guint32 focus);
void w2k_open_over(W2kScreen *screen, W2kPage page, guint32 focus);
void w2k_close_over(W2kScreen *screen, guint32 focus);
/* The text field with the focus, or NULL. */
GString *w2k_field(W2kScreen *screen);
/* The focus on control ID as the keyboard gives it: a field's text is selected. */
void w2k_set_focus(W2kScreen *screen, guint32 id);
/* A key for the field with the focus; whether it was the field's. */
gboolean w2k_edit_key(W2kScreen *screen, const char *name, gunichar character, gboolean ctrl, gboolean shift);
/* The pointer's left button and its moves, for what every page does alike: a field's caret and selection,
 * and dragging the dialog, or the message box over it, by its title bar. Whether it was for that. */
gboolean w2k_pointer_press(W2kScreen *screen, int width, int height, int x, int y, gboolean shift);
gboolean w2k_pointer_move(W2kScreen *screen, int width, int height, int x, int y);
gboolean w2k_pointer_release(W2kScreen *screen);
/* What of the message box the point is on: 1 its OK button, 2 XP's close button, 0 neither. */
int w2k_message_ok_hit(W2kScreen *screen, int width, int height, int x, int y);
Rect w2k_message_rect(W2kScreen *screen, int width, int height);   /* its outer rectangle */
/* What a point hits of Shut Down's choice: -1 nothing, -2 the field, or an
 * item of the open list. */
int w2k_combo_target(W2kScreen *screen, int width, int height, int x, int y);

/* msgina's status dialog ("Please wait...") with LINE, on the desktop's colour
 * or SCREEN's desktop, one third down the screen; STRIP_Y is where its moving strip is, STRIP its
 * picture (to be destroyed). */
typedef struct {
    cairo_surface_t *base, *strip;
    Rect place;               /* the strip's rectangle on the screen */
    Rect outer;               /* the dialog's */
} W2kStatus;

W2kStatus *w2k_status_new(W2kScreen *screen, const char *line, int width, int height);
/* SCREEN with its page, whose strip moves in the same way. */
W2kStatus *w2k_status_of_page(W2kScreen *screen, int width, int height);
void w2k_status_free(W2kStatus *status);
/* The pointer's left button on STATUS: whether it holds the title bar. Then, as the pointer moves: whether
 * the dialog goes with it, to be made anew. w2k_pointer_release ends it. */
gboolean w2k_status_press(W2kScreen *screen, const W2kStatus *status, int x, int y);
gboolean w2k_status_move(W2kScreen *screen, int x, int y);
/* The next one is at X, Y, and GRIP_X, GRIP_Y in it is where the pointer holds it. */
void w2k_status_place(W2kScreen *screen, int x, int y, int grip_x, int grip_y);
/* The strip moved by PHASE pixels (it wraps around) at X, Y of CR. */
void w2k_status_wave(W2kStatus *status, cairo_t *cr, int x, int y, int phase);
/* msgina moves the strip 5 pixels every 20 ms (measured on XP SP3 and Windows 2000 SP4). */
enum { W2K_STATUS_FRAME_MS = 20, W2K_STATUS_STEP = 5 };
/* winlogon's line between the password and the desktop (to be freed): XP's "Loading your personal
 * settings...", Windows 2000's "Applying your personal settings..." (as seen on each). */
char *w2k_logon_line(W2kAssets *assets);
/* The phase at this moment. By the computer's clock, so that the strip goes on where the next program
 * (greeter/last-picture.c too) takes over. */
int w2k_status_now(const W2kStatus *status);

#endif
