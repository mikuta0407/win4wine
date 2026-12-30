/* What the logon screens in this folder share (greeter.c): their start, with
 * the usual greeter where they cannot run, their window, its events and the
 * caret, and what they ask of LightDM.
 * Built into each greeter (bridge-wm/build.sh). */
#ifndef GREETER_GREETER_H
#define GREETER_GREETER_H

#include <cairo.h>
#include <glib.h>

#include "ldm.h"

typedef struct {
    const char *name;          /* the program's */
    const char *summary;       /* for --help */
    const char *config;        /* its JSON file; "assets" and "cursor_theme" are read here */
    const char *unavailable;   /* "the logon screen is not available" */
    const char *cursor_theme;  /* the default one (greeter/cursors.c) */
    gboolean large_cursors;    /* they double above 144 DPI */
    gboolean needs_users;      /* no screen without a list of users */
    const GOptionEntry *options;   /* besides --assets, or NULL */
    /* Read the files in ROOT; FALSE with *PROBLEM. CONFIG is the JSON text, NULL without one. */
    gboolean (*open)(const char *root, const char *config, const char *cache, char **problem);
    /* Make the screen: LightDM answers, and accounts are its users. */
    void (*begin)(void);
    cairo_surface_t *(*render)(void);   /* the screen, width x height; NULL: it stays as it is */
    gboolean *(*caret)(void);           /* the caret that blinks now, or NULL */
    /* A key by its X keysym name, with the character it types (0 for none). */
    void (*key)(const char *name, gunichar character, unsigned int state);
    void (*shift)(gboolean down);       /* a Shift key; or NULL */
    gboolean (*motion)(int x, int y);   /* the pointer moved; whether it is now a hand. Or NULL */
    void (*press)(int x, int y);        /* the left button */
    void (*release)(int x, int y);
    void (*wheel)(int step);            /* -1 up, 1 down; or NULL */
    gboolean (*held)(void);             /* the left button stays down: whether to go on. Or NULL */
    void (*resized)(void);              /* or NULL */
    LdmCallbacks ldm;
} GreeterScreen;

/* Show SCREEN until LightDM ends the program: the rest of main. */
int greeter_run(const GreeterScreen *screen, int argc, char **argv);

extern int width, height;   /* the screen's */
extern const LdmUser *accounts;
extern int account_count;
extern unsigned int pointer_state;   /* the modifier keys at the last press or motion */

void log_line(const char *format, ...) G_GNUC_PRINTF(1, 2);
/* The screen changed: the next draw() shows it (after the events that wait). */
void refresh(void);
void draw(void);
/* SURFACE instead of the screen, at once. */
void show_now(cairo_surface_t *surface);

/* Take a typed character or BackSpace into VALUE; whether a character was added. */
gboolean edit(GString *value, const char *name, gunichar character);

/* For the screens that take the password before they ask LightDM: a check of
 * USER's PASSWORD. */
extern gboolean waiting;   /* LightDM checks it */
/* Start it, unless one runs or USER is empty; whether one runs now. PASSWORD
 * is read when LightDM asks for it. */
gboolean log_on(const char *user, const GString *password);
/* Their LdmCallbacks: the password for LightDM's question, and its messages to the log. */
void answer_prompt(const char *text, gboolean secret, void *data);
void log_message(const char *text, void *data);

/* Whether USER cannot log on because the account has no password yet
 * (session/account-root.c lists these accounts), and what to say then, instead
 * of that the password is wrong. */
gboolean no_password_yet(const char *user);
#define NO_PASSWORD_TITLE(japanese) \
    ((japanese) ? "このアカウントにはまだパスワードがありません。" : "This account has no password yet.")
#define NO_PASSWORD_TEXT(japanese) \
    ((japanese) ? "[ユーザー アカウント] で設定してください。" : "Set one in User Accounts.")

/* The session for USER (to be freed), by the one they last used; or NULL. */
char *session_of(const char *user);
/* Start SESSION; FALSE when LightDM refuses, which is logged. */
gboolean start_session(const char *session);
/* SURFACE (freed here) stays on the root window while the session starts. */
void leave_behind(cairo_surface_t *surface);
/* The computer goes off or restarts: ask LightDM with COMMAND (ldm.h), while this program goes on. It and
 * SURFACE (freed here), which is behind it, stay until the X server ends. If the system refuses, REFUSED is
 * called. */
void stay_until_off(cairo_surface_t *surface, gboolean (*command)(void), void (*refused)(void));

/* COMMAND in this program's place, still LightDM's greeter: this window stays until COMMAND's covers it.
 * Returns when it cannot be run. */
void become(char *const command[]);

#endif
