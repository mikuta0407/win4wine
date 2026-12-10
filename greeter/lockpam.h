/* Check the session's user's password with PAM (lockpam.c), for the lock
 * screens (greeter/xp-lock.c, greeter/shell-lock.c): service win4wine-lock
 * (/etc/pam.d/win4wine-lock, greeter/install.sh). libpam is loaded at run time. */
#ifndef GREETER_LOCKPAM_H
#define GREETER_LOCKPAM_H

#include <glib.h>

#define LOCK_SERVICE "win4wine-lock"

/* Whether PASSWORD is USER's. A wrong one takes about two seconds (pam_unix's delay). */
gboolean pam_check(const char *user, const char *password);

/* The same, without the delay after a wrong one when DELAY is FALSE (for the
 * blank-password check of Windows 7's User Accounts, session/account.c). */
gboolean pam_check_delay(const char *user, const char *password, gboolean delay);

#endif
