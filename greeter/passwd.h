/* Change the user's password through the system's passwd, which asks PAM. */
#ifndef WIN4WINE_PASSWD_H
#define WIN4WINE_PASSWD_H
#include <glib.h>

/* TRUE when changed; else *PROBLEM (to be freed) is what passwd said. */
gboolean password_change(const char *old_password, const char *new_password, char **problem);
#endif
