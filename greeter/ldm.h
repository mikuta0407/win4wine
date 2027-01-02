/* LightDM for the logon screens in this folder (ldm.c): its greeter library
 * through dlopen, so that no headers are needed to build and the usual greeter
 * can take over where the library is missing.
 * Built into each greeter (bridge-wm/build.sh). */
#ifndef GREETER_LDM_H
#define GREETER_LDM_H

#include <glib.h>

typedef struct {
    char *name, *display, *image, *session;   /* image, session: NULL without one */
} LdmUser;

typedef struct {
    /* LightDM asks: for the password (SECRET), or something else. */
    void (*prompt)(const char *text, gboolean secret, void *data);
    void (*message)(const char *text, void *data);
    /* The authentication ended; ldm_is_authenticated says how. */
    void (*complete)(void *data);
} LdmCallbacks;

/* Connect to the daemon; FALSE with *PROBLEM (to be freed) when the library or
 * the daemon is not there. Until this succeeds the usual greeter can still
 * take over (ldm_fallback). */
gboolean ldm_open(const LdmCallbacks *callbacks, void *data, char **problem);
/* A screen that takes any user's name works without a list of users: called
 * before ldm_open, which otherwise fails when LightDM lists none. */
void ldm_allow_no_users(void);
/* The user to show at first (LightDM's hint), or NULL. */
const char *ldm_select_user_hint(void);
/* The user the classic logon dialogs (Windows 2000's, ReactOS's) show at
 * first: LightDM's hint, or the user who last logged on from this screen, as
 * Windows does; NULL for none. */
const char *ldm_last_user(void);
/* The users LightDM lists (COUNT of them; they stay). */
const LdmUser *ldm_users(int *count);
void ldm_authenticate(const char *user);
gboolean ldm_in_authentication(void);
void ldm_cancel(void);
void ldm_respond(const char *text);
gboolean ldm_is_authenticated(void);
/* The session to start for a user who last used SAVED (may be NULL), as
 * ldm_login_session chooses among the installed ones. */
char *ldm_session_for(const char *saved);
/* The installed sessions for a menu: each key, followed by its name. NULL-terminated, to be freed.
 * "lightdm-xsession" is left out (ldm_login_session says why). */
char **ldm_sessions(void);
/* Start SESSION; FALSE with *PROBLEM when LightDM refuses. On success the
 * daemon ends this program. */
gboolean ldm_start_session(const char *session, char **problem);
gboolean ldm_can_suspend(void);
void ldm_suspend(void);
gboolean ldm_can_hibernate(void);
void ldm_hibernate(void);
void ldm_shutdown(void);
void ldm_restart(void);

/* The session to start for a user: the one they last used (SAVED), or the
 * greeter's own (DEFAULT_SESSION, LightDM's user-session; may be NULL).
 * INSTALLED is a NULL-terminated list. To be freed; NULL for none. */
char *ldm_login_session(const char *saved, char **installed, const char *default_session);

/* Hand the greeter's place to the usual greeter (before talking to LightDM):
 * "fallback" of the JSON file CONFIG, lightdm-gtk-greeter by default. PROGRAM
 * is this greeter's name, for the log. Does not return. */
void ldm_fallback(const char *program, const char *config, const char *reason) G_GNUC_NORETURN;

#endif
