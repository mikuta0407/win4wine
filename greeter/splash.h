/* What the splash screens in this folder share (splash.c): the command line,
 * the window above the session's, its moving part, and the lines that the
 * session supervisor asks for on stdin.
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
    gboolean keeps_frame;          /* what stays after a log-off has the moving part too */
    /* Read the files; FALSE after a message when there are none. */
    gboolean (*open)(gboolean logoff, int dpi);
    /* The line for a word (to be freed). NULL for SPLASH_UPDATING: win4wine's own, in the log-off line's language. */
    char *(*line)(SplashWord word);
    /* The screen with LINE. */
    cairo_surface_t *(*render)(int width, int height, const char *line);
    /* The moving part at PHASE, and its place on the screen last rendered. NULL when nothing moves. */
    cairo_surface_t *(*moving)(gint64 phase, int *x, int *y);
} Splash;

/* The program: main. */
int splash_run(const Splash *splash, int argc, char **argv);

#endif
