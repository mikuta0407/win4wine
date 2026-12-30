/* The session's screen savers, lock screen and permission prompt
 * (session/screen.c); the supervisor owns one. */
#ifndef SCREEN_H
#define SCREEN_H

#include "w4w.h"

typedef struct {
    char *saver;     /* the .scr as a Windows path, "" for none */
    int timeout;     /* seconds idle before it starts, 0 for never */
    bool secure;     /* "On resume, password protect" */
} SaverSettings;

typedef struct {
    int video;       /* seconds idle before the monitor goes off, 0 for never */
    int sleep;       /* seconds idle before ACTION, 0 for never */
    const char *action; /* "suspend" or "hibernate" */
} Power;

typedef struct {
    const char *prefix, *ipc, *logs;
    char **env;
    char **saver_command;   /* runs a Windows program (the session's Wine) */
    char **idle_command, **lock_command, **logind_command, **agent_command; /* NULL: left out */
    int dpms;
    bool standby;
    bool win7;
    int batteries;          /* -1: as the machine says; 0/1 for tests */
    char **switch_sound_command;    /* run at a switch to another user; NULL for none */
    char **return_sound_command;    /* and when the switched-from session is unlocked */
    const char *logon_config;       /* XP's logon options, watched; NULL for none */
    bool lock_switches;             /* a lock (Win+L) goes to the logon screen, as Switch User */
    bool no_switch;                 /* Fast User Switching is off: Switch User only locks */
    const char *power_supply; /* NULL: /sys/class/power_supply; another for tests */
} ScreenConfig;

typedef struct Screen Screen;

SaverSettings screen_settings(const char *prefix);
void saver_settings_clear(SaverSettings *s);
/* The active scheme's times; false when the prefix has none. */
bool screen_power(const char *prefix, int batteries, bool win7, Power *out);
char *screen_program(const char *prefix, const char *path);
bool on_batteries(void);

/* The polkit agent's command with its permission prompt for SHELL (NULL for
 * XP, "reactos", "win7"), or NULL when a file is missing (said on stderr).
 * LOCK_REQUEST: the lock screen's request file, NULL without a lock screen. */
char **screen_agent_command(const char *agent, const char *helper, const char *assets, const char *shell, int dpi,
                            const char *lock_request);
/* Windows 7's or ReactOS's lock screen (PROGRAM, greeter/shell-lock.c), or
 * NULL when its shell's file is missing. */
char **screen_shell_lock_command(const char *program, const char *shell, const char *assets, const char *lang,
                                 int dpi);

/* The configuration's strings are copied. */
Screen *screen_new(const ScreenConfig *config);
void screen_start(Screen *s);
/* Its pipes, for the supervisor's poll. */
void screen_fds(Screen *s, GArray *fds);
/* Its processes; whether one has ended since it was handled. */
bool screen_processes(Screen *s, GPtrArray *procs);
void screen_handle(Screen *s);
/* Whether the logon options were written since the last call. */
bool screen_logon_changed(Screen *s);
/* The lock screen from the next lock on, and whether users may be switched. */
void screen_set_logon(Screen *s, char **lock_command, bool standby, bool no_switch);
void screen_stop_saving(Screen *s);
/* End everything with HALT (the supervisor's, which ends process groups). */
void screen_close(Screen *s, void (*halt)(Proc **procs, int count));
void screen_free(Screen *s);

/* For tests/screen_guard.py (through ctypes) */
int screen_test_fds(Screen *s, int *fds, int size);
/* The pid of "idle", "lock", "standby", "agent" or "saver", 0 for none. */
int screen_test_pid(Screen *s, const char *which);
/* screen_close, ending each process alone. */
void screen_test_close(Screen *s);
/* What a uevent of a power supply does. */
void screen_test_power_changed(Screen *s);

#endif
