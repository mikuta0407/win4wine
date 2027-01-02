/* What the splash screens in this folder share (splash.c): the command line,
 * the window above the session's, its moving part, and the lines that the
 * session supervisor asks for on stdin. After "stay" SIGTERM does not end it
 * before the X server does (or half a minute later).
 * Built into each splash screen (bridge-wm/build.sh). */
#ifndef GREETER_SPLASH_H
#define GREETER_SPLASH_H

#include <cairo.h>
#include <glib.h>

/* The words on stdin (and of --word), in this order: "logon", "logoff"... */
typedef enum { SPLASH_LOGON, SPLASH_LOGOFF, SPLASH_SAVING, SPLASH_SHUTDOWN, SPLASH_UPDATING } SplashWord;

typedef struct {
    const char *name;              /* the program's */
    const char *summary, *usage;   /* for --help, and the usage line after "logon|logoff [--dpi N]" */
    const GOptionEntry *options;   /* besides the shared ones */
    int frame_ms, step;            /* the time between frames (0: nothing moves), and how far each moves PHASE */
    gint64 (*now)(void);           /* PHASE at this moment, instead of STEP a frame; may be NULL */
    int round;                     /* the frames of a round, PHASE by 1 (--render-moving); 0: PHASE is a place in a strip */
    gboolean keeps_frame;          /* what stays after a log-off has the moving part too */
    /* Read the files; FALSE after a message when there are none. */
    gboolean (*open)(gboolean logoff, int dpi);
    /* The line for a word (to be freed). NULL for SPLASH_UPDATING: win4wine's own, in the log-off line's language. */
    char *(*line)(SplashWord word);
    /* The screen with LINE. */
    cairo_surface_t *(*render)(int width, int height, const char *line);
    /* "saved" on stdin: the user's settings are saved, so the line stays and what is behind it may change
     * (the screen is then rendered again). May be NULL. */
    void (*saved)(void);
    /* The moving part at PHASE, and its place on the screen last rendered. NULL when nothing moves. */
    cairo_surface_t *(*moving)(gint64 phase, int *x, int *y);
    /* The pointer's left button at X, Y: whether something is held; and its moves, while it is: whether the
     * screen is to be rendered again. NULL when nothing can be dragged. */
    gboolean (*press)(int x, int y);
    gboolean (*drag)(int x, int y);
    /* Where the dialog was dragged to on the logon screen (XWIN_DIALOG), before the first render. May be NULL. */
    void (*place)(int x, int y, int grip_x, int grip_y);
    /* What stays on the root window after a logon (not to be freed), or NULL. May be NULL itself. */
    cairo_surface_t *(*desktop)(void);
} Splash;

/* FILE of starting-up.h: the W x H part of BASE at X, Y; with MOVING (or NULL), which goes round in
 * STRIP_W, its frames. The exit status. */
int splash_write_starting_up(const char *file, cairo_surface_t *base, int x, int y, int w, int h,
                             cairo_surface_t *(*moving)(gint64 phase, int *x, int *y), int strip_w, int step);

/* The program: main. */
int splash_run(const Splash *splash, int argc, char **argv);

#endif
