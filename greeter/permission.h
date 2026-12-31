/* The permission prompt (permission.c): what its looks share. Each look
 * (permission-xp.c and the others) draws the dialog and says where its parts
 * are; the prompt's state, the keyboard and the pointer, and polkit's helper
 * are the same for all. */
#ifndef GREETER_PERMISSION_H
#define GREETER_PERMISSION_H

#include <cairo.h>
#include <glib.h>

#include "welcome.h"

/* Characters of polkit's texts that are drawn at most; what does not fit its
 * lines ends in an ellipsis. */
enum { MAX_MESSAGE = 300, MAX_ACTION = 150, MAX_PROGRAM = 60, MAX_NAME = 60, MAX_NOTE = 90 };

/* What the pointer can be on. */
typedef enum { T_NONE, T_OK, T_CANCEL, T_USER, T_CLOSE } Target;

/* What the agent says it wants (session/polkit-agent.c). */
typedef struct {
    char *cookie, *message, *action, *program;
    char **users;
    int user_count;
} Request;

typedef struct Helper Helper;

/* The prompt's state. The window passes on what happens, redraws when
 * `version` or `caret` changed, and ends once `answer` is set. */
typedef struct {
    Request *request;
    int user;
    GString *password;
    char *error;
    char *said;                /* what PAM says during an attempt */
    int attempts;
    Helper *checking;          /* the attempt that runs, or NULL */
    gboolean ready;            /* it holds the keyboard and the pointer */
    Target hover, pressed;
    gboolean caret;
    int version;
    const char *answer;        /* "ok", "cancel" or "failed"; NULL while it asks */
} Prompt;

/* The user's name as it is drawn. */
const char *prompt_name(const Prompt *prompt);

/* A look of the dialog. */
typedef struct Dialog Dialog;
struct Dialog {
    /* The dialog's size for what PROMPT shows (Windows 7's grows for an error). */
    void (*size)(Dialog *dialog, const Prompt *prompt, int *width, int *height);
    /* What is at X, Y from the dialog's corner. */
    Target (*target)(Dialog *dialog, const Prompt *prompt, int x, int y);
    /* The dialog at 0, 0 as PROMPT has it. */
    void (*draw)(Dialog *dialog, cairo_t *cr, const Prompt *prompt);
    /* The screen behind the dialog, of 32 bits per pixel (blue, green, red, unused), in place. */
    void (*fade)(Dialog *dialog, guint8 *data, int width, int height);
    /* The color behind a preview. */
    double preview[3];
    /* A part that could not be drawn (NULL when all were there). */
    const char *(*problem)(Dialog *dialog);
    /* Where the part NAME is ("message", "program", "action", "user", "password", "error", "ok", "cancel",
     * "close"), from the dialog's corner; FALSE when the look has no such part. For the tests. */
    gboolean (*place)(Dialog *dialog, const Prompt *prompt, const char *name, Rect *rect);
};

/* The looks: NULL with *PROBLEM (to be freed) when the files lack something. */
Dialog *xp_dialog(const char *assets, int dpi, char **problem);
Dialog *classic_dialog(const char *assets, int dpi, char **problem);
Dialog *w7_dialog(const char *assets, int dpi, char **problem);
/* Windows 2000's look (permission-w2k.c); JAPANESE: its media's language is Japanese. */
Dialog *w2k_permission_dialog(const char *assets, int dpi, gboolean japanese, char **problem);

/* XP's layout, which ReactOS's look shares (permission-xp.c): the rectangles
 * at DPI from the frame's top left corner. CAPTION is the frame's top down to
 * the banner at 96 DPI: Luna's 30 pixels, or the classic frame's 3 and caption
 * bar's 19. */
enum { PR_BANNER, PR_TITLE, PR_ICON, PR_HEADING, PR_MESSAGE, PR_PROGRAM_LABEL, PR_PROGRAM, PR_ACTION_LABEL, PR_ACTION,
       PR_USER_LABEL, PR_USER, PR_DROP, PR_PASSWORD_LABEL, PR_PASSWORD, PR_ERROR, PR_OK, PR_CANCEL, PR_COUNT };
void permission_layout(int dpi, int caption, Rect rects[PR_COUNT], int *width, int *height);
Target permission_target(const Rect rects[PR_COUNT], int x, int y);
gboolean permission_place(const Rect rects[PR_COUNT], const char *name, Rect *rect);
/* XP's fade behind "Turn off computer", of a picture of 32 bits per pixel. */
void permission_fade(guint8 *data, int width, int height);

/* TEXT as one line of at most LENGTH characters: line breaks, controls and
 * spaces become single spaces; format characters (which change the direction
 * of what follows) and characters without a meaning are left out. To be freed. */
char *plain(const char *text, int length);
/* The dialog's words are ours: in the session's language (Japanese XP's
 * session is Japanese), else in English. */
const char *word(const char *text);
/* The session's language: "ja", "en", ... (static). */
const char *session_language(void);
#define TITLE "Administrator permission"
#define HEADING "Linux needs your permission to continue"
#define WRONG "The password is not correct. Try again."

void permission_log(const char *format, ...) G_GNUC_PRINTF(1, 2);

/* Text in a rectangle, for the looks: STRING as plain text (never markup) on
 * at most LINES lines, ending in an ellipsis where it does not fit. */
typedef struct {
    const char *family;          /* as Pango reads a font description */
    int points, dpi;
    gboolean bold, center, middle;
    int lines;
    double color[3];
    gboolean shadow;
    double shadow_color[3];
    /* The clip around the rectangle: 1 above and 3 more below (XP's), or the rectangle. */
    gboolean loose;
    const cairo_font_options_t *options;   /* NULL: the surface's */
} TextBox;

void text_box(cairo_t *cr, const char *string, Rect rect, const TextBox *box);
/* The classic looks' OK and Cancel (permission-classic.c), their text drawn by the look's LABEL. */
void permission_buttons(Dialog *dialog, cairo_t *cr, const Prompt *prompt, const Rect rects[PR_COUNT],
                        void (*label)(Dialog *, cairo_t *, const char *, Rect, TextBox));
/* A dot for each character of the password, and the caret behind them. */
void password_dots(cairo_t *cr, const Prompt *prompt, Rect rect, int dpi);
/* The padlock of shell32.dll (ASSETS/FILE): the icon at index 47, in SIZE pixels, or NULL. */
cairo_surface_t *padlock(const char *assets, const char *file, int size);

#endif
