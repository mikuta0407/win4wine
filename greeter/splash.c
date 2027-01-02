/* What the splash screens share (splash.h). */
#define _GNU_SOURCE /* ppoll */
#include "splash.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>

#include "starting-up.h"
#include "xwin.h"

static const char *const WORDS[] = {"logon", "logoff", "saving", "shutdown", "updating", NULL};

enum { MOVING_FRAMES = 41, STAY_SECONDS = 30 };

static const Splash *splash;
static Display *d;
static Window window;
static int width, height;
static char *line;
static cairo_surface_t *base;   /* the screen without what moves */
static gint64 phase;
static gboolean held;   /* the pointer drags something */
static gboolean ends;   /* the session, not only its start */
static gboolean alone;  /* nothing else may show from here on */
static gboolean blocks; /* no window can be mapped but by this program: the window manager is gone */

static volatile sig_atomic_t terminated;
static gboolean staying;

static void on_terminate(int number)
{
    terminated = 1;
}

/* Render the screen for WORD; FALSE when it is none, or its line is there already. */
static void hide_others(void);

static gboolean set_word(const char *word)
{
    if (!strcmp(word, "stay")) {
        staying = TRUE;
        signal(SIGHUP, SIG_IGN);   /* systemd sends it with SIGTERM */
        return FALSE;
    }
    if (!strcmp(word, "saved")) {
        /* The programs have been asked to end. The compositor and the window manager end next, and while
         * they do, a window that is still open would show for a moment. */
        if (d && ends) {
            alone = TRUE;
            hide_others();
        }
        if (!splash->saved || !line)
            return FALSE;
        splash->saved();
        cairo_surface_destroy(base);
        base = splash->render(width, height, line);
        return TRUE;
    }
    int number = 0;
    while (WORDS[number] && strcmp(WORDS[number], word))
        number++;
    if (!WORDS[number])
        return FALSE;
    char *next = splash->line(number);
    if (!next) {
        char *logoff = splash->line(SPLASH_LOGOFF);
        next = updating_line(has_kana(logoff));
        g_free(logoff);
    }
    if (!g_strcmp0(next, line)) {
        g_free(next);
        return FALSE;
    }
    g_free(line);
    line = next;
    if (base)
        cairo_surface_destroy(base);
    base = splash->render(width, height, line);
    return TRUE;
}

/* The moving part onto the window. */
static void animate(void)
{
    int x, y;
    if (!splash->frame_ms)
        return;
    cairo_surface_t *part = splash->moving(phase, &x, &y);
    Pixmap pixmap = xwin_pixmap(d, part);
    XCopyArea(d, pixmap, window, DefaultGC(d, DefaultScreen(d)), 0, 0, cairo_image_surface_get_width(part),
              cairo_image_surface_get_height(part), x, y);
    XFreePixmap(d, pixmap);
    cairo_surface_destroy(part);
    XFlush(d);
}

/* The moving part onto the picture. */
static void add_moving(void)
{
    int x, y;
    if (!splash->frame_ms)
        return;
    cairo_surface_t *part = splash->moving(phase, &x, &y);
    cairo_t *cr = cairo_create(base);
    cairo_set_source_surface(cr, part, x, y);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(part);
}

static void show(void)
{
    xwin_show(d, window, base);
    animate();
    if (ends && splash->now) {
        int x, y;
        cairo_surface_t *part = splash->moving(phase, &x, &y);
        xwin_note_strip(d, x, y, cairo_image_surface_get_width(part), cairo_image_surface_get_height(part));
        cairo_surface_destroy(part);
    }
}

/* Take what else is still open off the screen: the window of a program that has not
 * ended would show once this one goes, without its frame, until the X server ends. */
static void hide_others(void)
{
    Window root, parent, *windows = NULL;
    unsigned int count = 0;
    XSync(d, False);
    int (*handler)(Display *, XErrorEvent *) = XSetErrorHandler(xwin_ignore_error); /* one may go meanwhile */
    if (XQueryTree(d, DefaultRootWindow(d), &root, &parent, &windows, &count) && windows) {
        for (unsigned int i = 0; i < count; i++)
            if (windows[i] != window)
                XUnmapWindow(d, windows[i]);
        XFree(windows);
    }
    XSync(d, False);
    XSetErrorHandler(handler);
}

static gboolean refused;

static int note_refusal(Display *display, XErrorEvent *event)
{
    (void)display;
    (void)event;
    refused = TRUE;
    return 0;
}

/* Take the window manager's place once it has ended, and map nothing for anyone. */
static void block_others(void)
{
    XSync(d, False);
    refused = FALSE;
    XErrorHandler handler = XSetErrorHandler(note_refusal);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask | SubstructureRedirectMask);
    XSync(d, False);
    XSetErrorHandler(handler);
    blocks = !refused;
    if (blocks)
        hide_others();
}

/* The dialog where the user left it on the logon screen. */
static void take_place(void)
{
    Atom type;
    int format, x, y, root_x, root_y;
    unsigned int buttons = 0;
    unsigned long count, left;
    unsigned char *data = NULL;
    Window root, child;
    if (XGetWindowProperty(d, DefaultRootWindow(d), XInternAtom(d, XWIN_DIALOG, False), 0, 5, True, XA_INTEGER, &type,
                           &format, &count, &left, &data) == Success && data && format == 32 && count == 5) {
        const long *v = (const void *)data;
        splash->place((int)v[0], (int)v[1], (int)v[2], (int)v[3]);
        XQueryPointer(d, DefaultRootWindow(d), &root, &child, &root_x, &root_y, &x, &y, &buttons);
        held = v[4] && (buttons & Button1Mask);
    }
    if (data)
        XFree(data);
}

/* The screen as it is now on the root window, which keeps it after this program. */
static void leave_picture(void)
{
    if (splash->keeps_frame)
        add_moving();
    xwin_set_root_background(d, base);
}

/* The supervisor waits for this program to end, but LightDM ends the X server only some time later:
 * a copy goes on moving what moves until then. */
static void go_on_alone(void)
{
    XSync(d, False);
    if (fork())
        _exit(0);
    setsid();
    signal(SIGHUP, SIG_IGN);
    int null = open("/dev/null", O_RDWR);
    for (int i = 0; null >= 0 && i < 3; i++)
        dup2(null, i);
}

static gboolean write_part(FILE *out, cairo_surface_t *from, int x, int y, int w, int h)
{
    cairo_surface_flush(from);
    int stride = cairo_image_surface_get_stride(from);
    const guchar *data = cairo_image_surface_get_data(from) + (size_t)y * stride + x * 4;
    for (int i = 0; i < h; i++, data += stride)
        for (int j = 0; j < w; j++) {
            guint32 pixel = ((const guint32 *)(const void *)data)[j] & 0xffffff;
            if (fwrite(&pixel, sizeof pixel, 1, out) != 1)
                return FALSE;
        }
    return TRUE;
}

int splash_write_starting_up(const char *file, cairo_surface_t *from, int x, int y, int w, int h,
                             cairo_surface_t *(*moving)(gint64 phase, int *x, int *y), int strip_w, int step)
{
    cairo_surface_flush(from);
    struct starting_up head = {
        .magic = STARTING_UP_MAGIC, .w = w, .h = h,
        .background = *(const guint32 *)(const void *)cairo_image_surface_get_data(from) & 0xffffff,
    };
    if (moving) {
        int strip_x, strip_y;
        cairo_surface_t *part = moving(0, &strip_x, &strip_y);
        head.strip_x = strip_x - x, head.strip_y = strip_y - y;
        head.strip_w = cairo_image_surface_get_width(part), head.strip_h = cairo_image_surface_get_height(part);
        head.frames = MAX(1, strip_w / step);
        cairo_surface_destroy(part);
    }
    FILE *out = fopen(file, "wb");
    gboolean ok = out && fwrite(&head, sizeof head, 1, out) == 1 && write_part(out, from, x, y, w, h);
    for (guint32 i = 0; ok && i < head.frames; i++) {
        int strip_x, strip_y;
        cairo_surface_t *part = moving((gint64)strip_w * i / head.frames, &strip_x, &strip_y);
        ok = write_part(out, part, 0, 0, head.strip_w, head.strip_h);
        cairo_surface_destroy(part);
    }
    if (out && fclose(out))
        ok = FALSE;
    return ok ? 0 : 1;
}

int splash_run(const Splash *given, int argc, char **argv)
{
    int dpi = 96;
    char *render_file = NULL, *render_size = NULL, *render_word = NULL, *render_moving = NULL;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels", "N"},
        {"render", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_file, NULL, NULL},
        {"size", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_size, NULL, NULL},
        {"word", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &render_word, NULL, NULL},
        {"render-moving", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &render_moving, NULL, NULL},
        {"phase", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_INT64, &phase, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    splash = given;
    GOptionContext *context = g_option_context_new("logon|logoff");
    GError *error = NULL;
    g_option_context_set_summary(context, splash->summary);
    g_option_context_add_main_entries(context, entries, NULL);
    g_option_context_add_main_entries(context, splash->options, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 || !is(argv[1], "logon", "logoff")) {
        fprintf(stderr, "%s\nusage: %s logon|logoff [--dpi N]%s\n", error ? error->message : "", splash->name,
                splash->usage);
        return 2;
    }
    gboolean logoff = !strcmp(argv[1], "logoff");
    if (!splash->open(logoff, dpi))
        return 2;   /* the session runs without it */

    if (render_file) {
        if (!render_size || sscanf(render_size, "%dx%d", &width, &height) != 2)
            return 2;
        if (!render_word || !set_word(render_word))
            set_word(argv[1]);
        /* For the boot screen's theme (boot/install.sh): the moving part all the way round, in
         * RENDER_MOVING-00.png and on. Prints its place, or nothing when nothing moves. */
        int count = splash->round ? splash->round : MOVING_FRAMES;
        for (int i = 0; render_moving && splash->frame_ms && i < count; i++) {
            int x, y;
            cairo_surface_t *part = splash->moving(0, &x, &y);
            int w = cairo_image_surface_get_width(part);
            cairo_surface_destroy(part);
            part = splash->moving(splash->round ? i : (gint64)w * i / count, &x, &y);
            char *file = g_strdup_printf("%s-%02d.png", render_moving, i);
            gboolean written = cairo_surface_write_to_png(part, file) == CAIRO_STATUS_SUCCESS;
            cairo_surface_destroy(part);
            g_free(file);
            if (!written)
                return 1;
            if (!i)
                printf("%d %d\n", x, y);
        }
        add_moving();
        return cairo_surface_write_to_png(base, render_file) == CAIRO_STATUS_SUCCESS ? 0 : 1;
    }

    if (!(d = XOpenDisplay(NULL))) {
        fprintf(stderr, "%s: cannot open the display\n", splash->name);
        return 1;
    }
    window = xwin_cover(d, ExposureMask | (splash->press ? ButtonPressMask | ButtonReleaseMask | Button1MotionMask : 0),
                        &width, &height);
    XSelectInput(d, DefaultRootWindow(d), SubstructureNotifyMask);
    ends = logoff;
    if (!logoff && splash->place)
        take_place();
    set_word(argv[1]);
    show();
    /* The supervisor waits for this name before it goes on to end the session. */
    XStoreName(d, window, "win4wine-splash");
    /* bridge-wm/frames.c draws it above all others: what is raised over it would show until this program knows. */
    long yes = 1;
    XChangeProperty(d, window, XInternAtom(d, "_WIN4WINE_COVER", False), XA_CARDINAL, 32, PropModeReplace,
                    (unsigned char *)&yes, 1);
    XMapWindow(d, window);
    XFlush(d);

    struct sigaction action = {.sa_handler = on_terminate};
    sigaction(SIGTERM, &action, NULL);
    /* It comes in only while ppoll waits: between the check and the wait it would be lost. */
    sigset_t term, before;
    sigemptyset(&term);
    sigaddset(&term, SIGTERM);
    sigprocmask(SIG_BLOCK, &term, &before);
    sigdelset(&before, SIGTERM);
    int words = logoff ? STDIN_FILENO : -1;
    gint64 started = g_get_monotonic_time(), frame = 1000 * splash->frame_ms, next_frame = started + frame;
    gint64 stay_until = 0;
    while (!terminated || staying || (logoff && splash->now)) {
        /* The computer goes off: every program of the session gets SIGTERM at the same time, and
         * the windows of those that end later would show. The X server ends soon. */
        if (terminated && !stay_until) {
            stay_until = g_get_monotonic_time() + STAY_SECONDS * G_USEC_PER_SEC;
            /* The X server closes the windows some time before it goes itself: behind this one is the same. */
            leave_picture();
            alone = TRUE;
            hide_others();
            if (!staying) {
                go_on_alone();
                words = -1;
            }
        }
        if (stay_until && g_get_monotonic_time() >= stay_until)
            break;
        while (XPending(d)) {
            XEvent event;
            XNextEvent(d, &event);
            /* Stay above what the session maps or raises meanwhile, as Windows' screens do. */
            gboolean mapped = event.type == MapNotify && event.xmap.window != window;
            gboolean raised = event.type == ConfigureNotify && event.xconfigure.window != window &&
                              event.xconfigure.above == window;
            if (mapped && alone) {
                XErrorHandler handler = XSetErrorHandler(xwin_ignore_error);   /* it may be gone */
                XUnmapWindow(d, event.xmap.window);
                XSync(d, False);
                XSetErrorHandler(handler);
            }
            if (mapped || raised) {
                XRaiseWindow(d, window);
                XFlush(d);
            } else if (event.type == ButtonPress && event.xbutton.button == 1) {
                held = splash->press(event.xbutton.x, event.xbutton.y);
            } else if (event.type == ButtonRelease && event.xbutton.button == 1) {
                held = FALSE;
            } else if (event.type == MotionNotify) {
                /* Only the last of the motions that wait. */
                while (XCheckTypedWindowEvent(d, window, MotionNotify, &event))
                    ;
                if (held && splash->drag(event.xmotion.x, event.xmotion.y)) {
                    cairo_surface_destroy(base);
                    base = splash->render(width, height, line);
                    show();
                }
            } else if (event.type == Expose && event.xexpose.window == window && event.xexpose.count == 0)
                animate();
        }
        if (alone && !blocks)
            block_others();
        struct pollfd fds[2] = {{ConnectionNumber(d), POLLIN, 0}, {words, POLLIN, 0}};
        int timeout = frame ? (int)((MAX(0, next_frame - g_get_monotonic_time()) + 999) / 1000)
                    : alone && !blocks ? 30 : staying ? 1000 : -1;
        struct timespec wait = {timeout / 1000, timeout % 1000 * 1000000L};
        int ready = ppoll(fds, words >= 0 ? 2 : 1, timeout < 0 ? NULL : &wait, &before);
        if (ready < 0 && errno != EINTR)
            break;
        if (ready > 0 && (fds[0].revents & (POLLERR | POLLHUP)))
            return 0;   /* the X server is gone */
        if (ready > 0 && words >= 0 && (fds[1].revents & (POLLIN | POLLHUP | POLLERR))) {
            char text[257];
            ssize_t n = read(words, text, 256);
            if (n <= 0)
                words = -1;   /* The supervisor is gone; stay until the X server ends. */
            else {
                text[n] = 0;
                char **asked = g_strsplit_set(text, " \t\r\n", -1);
                for (char **word = asked; *word; word++)
                    if (set_word(*word))
                        show();
                g_strfreev(asked);
            }
        }
        gint64 now = g_get_monotonic_time();
        if (frame && now >= next_frame) {
            gint64 frames = (now - started) / frame;
            phase = splash->now ? splash->now() : frames * splash->step;
            next_frame = started + (frames + 1) * frame;
            animate();
        }
    }
    if (logoff) {
        /* Keep the last line on the screen until the display manager ends the X server. */
        if (!stay_until)
            leave_picture();
        hide_others();
    } else if (splash->desktop && splash->desktop())
        xwin_set_root_background(d, splash->desktop());
    /* The background is kept after the program (RetainPermanent): not the window. */
    XDestroyWindow(d, window);
    XSync(d, False);
    return 0;
}
