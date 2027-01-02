/* LightDM ends the X server after a session. Until the next one draws, or at shutdown
 * Plymouth, the kernel shows its text console: a black screen with a cursor. This keeps the
 * session's last picture there instead. LightDM runs it as root (greeter/install.sh):
 *
 *   win4wine-last-picture            session-cleanup-script, and ExecStop of lightdm.service (at
 *                                    shutdown systemd ends the X server before that script):
 *                                    the X server still runs. Takes its picture and leaves
 *                                    "--hold" behind.
 *   win4wine-last-picture --stopped  display-stopped-script: after the logon screen's X
 *                                    server, no picture; only the cursor goes.
 *   win4wine-last-picture --starting ExecStartPre of lightdm.service: between Plymouth's boot
 *                                    screen and the first X server. With XP's logon screens and
 *                                    Windows 2000's "Windows is starting up...", and ReactOS's
 *                                    "ReactOS is starting up..." (starting-up.h), otherwise
 *                                    only the cursor and the boot's messages go.
 *   win4wine-last-picture --session  session-setup-script: a session starts on this display. LightDM runs
 *                                    session-cleanup-script also after a wrong password, when there
 *                                    was none.
 *   win4wine-last-picture --display  display-setup-script: the logon screen's X server has started. Moves
 *                                    the strip of the picture until a window covers the screen.
 *   win4wine-last-picture --x-server ARGUMENTS
 *                                    xserver-command: X in its place. The console that LightDM chose
 *                                    ("vt8") would show its text and cursor until X is ready.
 *   win4wine-last-picture --hold     (its own) until something else draws, half a minute at most (while the
 *                                    computer starts, a minute and a half; when it goes off without Plymouth,
 *                                    a second and a half)
 *
 * The picture is on a console of its own (OWN_VT), and the next X server starts with it
 * ("-background none"), until the logon screen draws.
 *
 * It never fails: without a frame buffer of the screen's size only the cursor goes. */
#include <fcntl.h>
#include <glob.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>

#include "starting-up.h"

#define PICTURE "/run/win4wine-last-picture"
#define LOCK PICTURE ".lock"
#define SHOWN PICTURE ".shown"
#define TURN PICTURE ".turn"
#define PLACE PICTURE ".strip"       /* the strip of the picture shown: a struct strip and its frames' pixels */
#define NEXT PICTURE ".next"         /* the next X server has the screen */
#define CLASSIC "/run/win4wine-classic.png"   /* for Plymouth's theme (boot/win4wine-xp.script) */
/* The shell of the session, from a switch of shells to its end (session/setup-root.c). */
#define RUNNING "/run/win4wine-shutdown-*.png"
#define SESSION PICTURE ".session"   /* and the display's name: a session runs there */
#define STRIP_PROPERTY "_WIN4WINE_STRIP"   /* xwin.h */
#define CURSOR "/sys/module/vt/parameters/global_cursor_default"

enum { HOLD_SECONDS = 30, STARTING_SECONDS = 90, SETTLE_MS = 400, HANDOVER_MS = 15000, GOING_OFF_MS = 1500, FIRST_X_VT = 7, OWN_VT = 62,
       STRIP_STEP = 5 /* w2kdialog.h's W2K_STATUS_STEP */ };
#define OWN_VT_FILE "/dev/tty62"
#define NEXT_VT_FILE "/dev/tty7"   /* FIRST_X_VT */

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000;
}

static void nap(int ms)
{
    struct timespec t = {0, ms * 1000000L};
    nanosleep(&t, NULL);
}

static int write_all(int fd, const char *data, size_t size, off_t at)
{
    while (size) {
        ssize_t n = pwrite(fd, data, size, at);
        if (n <= 0)
            return 0;
        data += n, at += n, size -= n;
    }
    return 1;
}

/* ---- the picture ------------------------------------------------------------------------------ */

/* As lightdm.service's ExecStop: LightDM's X server, with the authority that it made for it. */
static void find_display(void)
{
    glob_t found;
    if (getenv("DISPLAY") || glob("/run/lightdm/root/:*", 0, NULL, &found))
        return;
    setenv("DISPLAY", strrchr(found.gl_pathv[0], ':'), 1);
    setenv("XAUTHORITY", found.gl_pathv[0], 1);
    globfree(&found);
}

/* The frame at this moment, as in the other programs (w2k_status_now). */
static unsigned int frame_now(void)
{
    return (unsigned int)(now_ms() / STARTING_UP_MS);
}

/* The X screen into PICTURE, in the frame buffer's own layout; nothing where that differs. */
static void take_picture(char *strip, size_t size)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    Display *d = XOpenDisplay(NULL);
    int fb = open("/dev/fb0", O_RDONLY | O_CLOEXEC);
    if (!d || fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &f))
        return;
    Atom type;
    int format;
    unsigned long count, left;
    unsigned char *place = NULL;
    if (!XGetWindowProperty(d, DefaultRootWindow(d), XInternAtom(d, STRIP_PROPERTY, False), 0, 4, False, XA_CARDINAL,
                            &type, &format, &count, &left, &place) && place && format == 32 && count == 4) {
        const long *r = (const void *)place;
        snprintf(strip, size, "%ld,%ld,%ld,%ld,%u", r[0], r[1], r[2], r[3], frame_now());
    }
    int width = DisplayWidth(d, DefaultScreen(d)), height = DisplayHeight(d, DefaultScreen(d));
    if (v.bits_per_pixel != 32 || v.red.offset != 16 || v.green.offset != 8 || v.blue.offset ||
        (int)v.xres != width || (int)v.yres != height)
        return;
    XImage *image = XGetImage(d, DefaultRootWindow(d), 0, 0, width, height, AllPlanes, ZPixmap);
    if (!image || image->bits_per_pixel != 32)
        return;
    int out = open(PICTURE, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600), ok = out >= 0;
    for (int y = 0; ok && y < height; y++)
        ok = write_all(out, image->data + (size_t)y * image->bytes_per_line, (size_t)width * 4,
                       (off_t)y * f.line_length);
    if (out >= 0 && !ok)
        unlink(PICTURE);
}

/* ---- the console ------------------------------------------------------------------------------ */

static int console_mode(int *vt)
{
    int mode = -1, tty = open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    struct vt_stat state;
    if (tty < 0)
        return -1;
    if (ioctl(tty, KDGETMODE, &mode) || ioctl(tty, VT_GETSTATE, &state))
        mode = -1;
    else
        *vt = state.v_active;
    close(tty);
    return mode;
}

static void console_write(const char *text)
{
    int tty = open("/dev/tty0", O_WRONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (tty >= 0) {
        (void)!write(tty, text, strlen(text));
        close(tty);
    }
}

static void set_new_cursors(char value)
{
    int fd = open(CURSOR, O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        (void)!write(fd, &value, 1);
        close(fd);
    }
}

static volatile sig_atomic_t ended;

static void on_signal(int number)
{
    (void)number;
    ended = 1;
}

/* ---- "Windows is starting up..." -------------------------------------------------------------- */

/* A moving part of the screen: FRAMES pictures, the first of them at the frame FIRST. */
struct strip {
    unsigned int x, y, w, h, first, frames;
};

typedef struct {
    char *pixels;
    size_t size;
    struct starting_up head;      /* frames 0: nothing moves */
    char *strips;
    size_t line;                  /* bytes from a line of the screen to the next */
    size_t strip_at;              /* the strip's first byte in PIXELS */
    unsigned int first;           /* the frame that STRIPS begins with */
} Picture;

static char *read_file(const char *name, size_t *size)
{
    int in = open(name, O_RDONLY | O_CLOEXEC);
    struct stat s;
    char *data = NULL;
    if (in >= 0 && !fstat(in, &s) && s.st_size > 0 && (data = malloc(s.st_size + 1))) {
        *size = s.st_size;
        data[s.st_size] = 0;
        if (pread(in, data, s.st_size, 0) != s.st_size) {
            free(data);
            data = NULL;
        }
    }
    if (in >= 0)
        close(in);
    return data;
}

/* The one of the logon screen that LightDM is about to show: all but Windows 7's have one. */
static const char *starting_up_file(void)
{
    size_t size;
    char *greeter = read_file("/usr/share/xgreeters/win4wine-greeter.desktop", &size),
         *config = read_file("/etc/win4wine/greeter.json", &size), *flag;
    int xp = greeter && strstr(greeter, "win4wine-xp-greeter"), win2k = greeter && strstr(greeter, "win4wine-win2k-greeter"),
        reactos = greeter && strstr(greeter, "win4wine-reactos-greeter"),
        classic = config && (flag = strstr(config, "\"classic_logon\"")) && (flag = strchr(flag, ':')) &&
             !strncmp(flag + 1 + strspn(flag + 1, " \t\r\n"), "true", 4);
    free(greeter);
    free(config);
    return win2k ? STARTING_UP_WIN2K : reactos ? STARTING_UP_REACTOS : !xp ? NULL :
           classic ? STARTING_UP_CLASSIC : STARTING_UP_WELCOME;
}

static void next_strip(Picture *p, unsigned int frame)
{
    size_t row = (size_t)p->head.strip_w * 4;
    const char *from = p->strips + (frame - p->first) % p->head.frames * row * p->head.strip_h;
    for (unsigned int y = 0; y < p->head.strip_h; y++)
        memcpy(p->pixels + p->strip_at + y * p->line, from + y * row, row);
}

static int read_starting_up(const char *name, char **data, struct starting_up *h)
{
    size_t size = 0;
    if (!name || !(*data = read_file(name, &size)))
        return 0;
    if (size >= sizeof *h) {
        memcpy(h, *data, sizeof *h);
        if (h->magic == STARTING_UP_MAGIC && h->w <= 16384 && h->h <= 16384 && h->frames <= 4096 && h->strip_w <= h->w &&
            h->strip_x <= h->w - h->strip_w && h->strip_h <= h->h && h->strip_y <= h->h - h->strip_h &&
            size == sizeof *h + ((size_t)h->w * h->h + (size_t)h->strip_w * h->strip_h * h->frames) * 4)
            return 1;
    }
    free(*data);
    return 0;
}

/* All frames of the strip S from its pixels ONE, which goes round by STRIP_STEP pixels a frame; their number in
 * FRAMES. As w2k_status_now has them. */
static char *strip_frames(const struct strip *s, const char *one, unsigned int *frames)
{
    size_t row = (size_t)s->w * 4;
    *frames = s->w / STRIP_STEP ? s->w / STRIP_STEP : 1;
    char *all = malloc(row * s->h * *frames), *to = all;
    for (unsigned int i = 0; all && i < *frames; i++) {
        size_t right = (size_t)s->w * i / *frames * 4;
        for (unsigned int y = 0; y < s->h; y++, to += row) {
            memcpy(to + right, one + y * row, row - right);
            memcpy(to, one + y * row + row - right, right);
        }
    }
    return all;
}

/* The session's last picture has a strip at PLACE, "X,Y,W,H,FRAME": it goes on from there, whichever shell's it is. */
static void session_strip(Picture *p, int fb, const char *place)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    struct strip s;
    char *one;
    if (!p->pixels || sscanf(place, "%u,%u,%u,%u,%u", &s.x, &s.y, &s.w, &s.h, &s.first) != 5 ||
        ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &f))
        return;
    if (!s.w || !s.h || s.w > v.xres || s.x > v.xres - s.w || s.h > v.yres || s.y > v.yres - s.h ||
        p->size < (size_t)v.yres * f.line_length - (f.line_length - v.xres * 4) || !(one = malloc((size_t)s.w * s.h * 4)))
        return;
    p->line = f.line_length;
    p->strip_at = (size_t)s.y * f.line_length + s.x * 4;
    for (unsigned int y = 0; y < s.h; y++)
        memcpy(one + (size_t)y * s.w * 4, p->pixels + p->strip_at + y * p->line, (size_t)s.w * 4);
    if ((p->strips = strip_frames(&s, one, &p->head.frames)))
        p->head.strip_w = s.w, p->head.strip_h = s.h, p->first = s.first;
    else
        p->head.frames = 0;
    free(one);
}

/* For the next X server (on_display). */
static void leave_strip(const Picture *p)
{
    struct strip s = {.x = p->strip_at % p->line / 4, .y = p->strip_at / p->line, .w = p->head.strip_w,
                      .h = p->head.strip_h, .first = p->first, .frames = p->head.frames};
    int out = open(PLACE, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out >= 0 && (!write_all(out, (const char *)&s, sizeof s, 0) ||
                     !write_all(out, p->strips, (size_t)s.w * s.h * 4 * s.frames, sizeof s)))
        unlink(PLACE);
    if (out >= 0)
        close(out);
}

/* The dialog where msgina has it (w2k_status_new; ReactOS's is in the middle), on a screen of the frame buffer's size. */
static void starting_picture(Picture *p, int fb)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    struct starting_up h;
    const char *file = starting_up_file();
    char *data;
    if (ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &f) || !read_starting_up(file, &data, &h))
        return;
    if (v.bits_per_pixel != 32 || v.red.offset != 16 || v.green.offset != 8 || v.blue.offset || h.w > v.xres ||
        h.h > v.yres || (!h.frames && (h.w != v.xres || h.h != v.yres)) || f.line_length < v.xres * 4 ||
        !(p->pixels = calloc(v.yres, f.line_length))) {
        free(data);
        return;
    }
    const char *dialog = data + sizeof h;
    unsigned int left = (v.xres - h.w) / 2, top = (v.yres - h.h) / (strcmp(file, STARTING_UP_REACTOS) ? 3 : 2);
    for (unsigned int y = 0; y < v.yres; y++)
        for (unsigned int x = 0; x < v.xres; x++)
            memcpy(p->pixels + (size_t)y * f.line_length + x * 4, &h.background, 4);
    for (unsigned int y = 0; y < h.h; y++)
        memcpy(p->pixels + (size_t)(top + y) * f.line_length + left * 4, dialog + (size_t)y * h.w * 4, (size_t)h.w * 4);
    p->size = (size_t)v.yres * f.line_length;
    p->line = f.line_length;
    p->strip_at = (size_t)(top + h.strip_y) * f.line_length + (left + h.strip_x) * 4;
    p->strips = data + sizeof h + (size_t)h.w * h.h * 4;
    p->head = h;
    if (h.frames)
        next_strip(p, frame_now());
}

/* ---- the console of its own ------------------------------------------------------------------- */

static void activate(int vt)
{
    int tty = open("/dev/tty0", O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty >= 0) {
        ioctl(tty, VT_ACTIVATE, vt);
        close(tty);
    }
}

static volatile sig_atomic_t asked, acquired;

static void on_ask(int number)
{
    (void)number;
    asked = 1;
}

static void on_acquire(int number)
{
    (void)number;
    acquired = 1;
}

/* To OWN_VT, which has no text. When the X server ends in the foreground, the screen goes off for a
 * moment; from another console it does not. In graphics mode the kernel does not clear it, but lets
 * nobody else have the screen either, unless this program agrees (VT_PROCESS), as an X server does. */
static int own_console(void)
{
    struct vt_mode asks = {.mode = VT_PROCESS, .relsig = SIGUSR1, .acqsig = SIGUSR2};
    struct sigaction action = {.sa_handler = on_ask};
    sigaction(SIGUSR1, &action, NULL);
    action.sa_handler = on_acquire;
    sigaction(SIGUSR2, &action, NULL);
    int tty = open(OWN_VT_FILE, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (tty < 0 || ioctl(tty, VT_SETMODE, &asks)) {
        if (tty >= 0)
            close(tty);
        return -1;
    }
    ioctl(tty, KDSETMODE, KD_GRAPHICS);
    activate(OWN_VT);
    return tty;
}

/* In graphics mode the kernel leaves the last program's picture on the screen: if that program ended
 * then, the screen would go off. SHOWN says that it may. */
static void show_frame_buffer(int fb)
{
    struct fb_var_screeninfo v;
    if (!ioctl(fb, FBIOGET_VSCREENINFO, &v)) {
        v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
        ioctl(fb, FBIOPUT_VSCREENINFO, &v);
    }
    int shown = open(SHOWN, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (shown >= 0)
        close(shown);
}

/* Whether a program (an X server) has TTY. */
static int in_use(int tty)
{
    struct vt_mode m;
    return ioctl(tty, VT_GETMODE, &m) || m.mode != VT_AUTO;
}

/* FILE, the next X server's console, not to be cleared before that takes it; -1 when it is in use. */
static int keep_next(const char *file)
{
    int tty = open(file, O_RDWR | O_NOCTTY | O_CLOEXEC), mode;
    if (tty >= 0 && !in_use(tty) && !ioctl(tty, KDGETMODE, &mode) && mode == KD_TEXT &&
        !ioctl(tty, KDSETMODE, KD_GRAPHICS))
        return tty;
    if (tty >= 0)
        close(tty);
    return -1;
}

/* Nobody could leave that console if no X server took it. */
static void leave_next(int tty)
{
    for (long until = now_ms() + 3000; !ended && now_ms() < until; nap(20))
        if (in_use(tty)) {
            close(tty);
            return;
        }
    ioctl(tty, KDSETMODE, KD_TEXT);
    close(tty);
}

static void move_strip(Picture *p, int fb, unsigned int *frame)
{
    if (!p->head.frames || frame_now() == *frame)
        return;
    next_strip(p, *frame = frame_now());
    for (unsigned int y = 0; y < p->head.strip_h; y++) {
        size_t at = p->strip_at + y * p->line;
        write_all(fb, p->pixels + at, (size_t)p->head.strip_w * 4, at);
    }
}

static int going_down(void)
{
    char state[32] = "";
    FILE *in = popen("systemctl is-system-running 2>/dev/null", "re");
    if (in) {
        (void)!fgets(state, sizeof state, in);
        pclose(in);
    }
    return !strncmp(state, "stopping", 8);
}

/* Whether Plymouth shows a screen when the computer goes off. */
static int plymouth_comes(void)
{
    char line[4096] = "", *word, *rest = line;
    FILE *in = fopen("/proc/cmdline", "re");
    int splash = 0;
    if (in) {
        (void)!fgets(line, sizeof line, in);
        fclose(in);
    }
    while ((word = strsep(&rest, " \n"))) {
        if (!strcmp(word, "splash") || !strcmp(word, "rhgb"))
            splash = 1;
        else if (!strcmp(word, "nosplash") || !strcmp(word, "plymouth.enable=0") || !strcmp(word, "rd.plymouth=0"))
            return 0;
    }
    return splash && (!access("/usr/sbin/plymouthd", X_OK) || !access("/usr/bin/plymouthd", X_OK));
}

/* PLACE: the strip's, or "starting", or NULL. */
static int hold(const char *place)
{
    int starting = place && !strcmp(place, "starting");
    int lock = open(LOCK, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB))
        return 0;   /* one is at it */
    int fb = open("/dev/fb0", O_RDWR | O_CLOEXEC), first, vt, own = -1, following = -1;
    Picture p = {0};
    char before = '1';
    int mode = console_mode(&first), cursor = open(CURSOR, O_RDONLY | O_CLOEXEC);
    if (mode < 0)
        return 0;
    if (cursor >= 0)
        (void)!read(cursor, &before, 1);
    struct sigaction action = {.sa_handler = on_signal};
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    /* The cursor of this console, and of one that Plymouth opens. */
    set_new_cursors('0');
    console_write("\033[?25l");
    if (starting) {
        /* The boot's messages, which show when Plymouth goes. */
        console_write("\033[H\033[2J");
        if (fb >= 0)
            starting_picture(&p, fb);
    } else if (fb >= 0)
        p.pixels = read_file(PICTURE, &p.size);
    if (fb >= 0 && place && !starting)
        session_strip(&p, fb, place);
    unlink(NEXT);
    unlink(PLACE);
    if (p.head.frames)
        leave_strip(&p);
    if (p.pixels) {
        /* Already now, unseen: it shows as soon as X or Plymouth lets go of the screen. */
        write_all(fb, p.pixels, p.size, 0);
        own = own_console();
    }
    unlink(PICTURE);
    /* Without a picture only the cursor goes: not for long, as the next picture waits for this one to end. */
    long begun = now_ms(), until = begun + (starting ? STARTING_SECONDS : p.pixels ? HOLD_SECONDS : 3) * 1000,
         settled = 0, next = 0;
    int shown = 0;   /* the console that the picture is on */
    /* When the computer goes off and no Plymouth takes over, nothing draws any more: it must not wait for this. */
    long ask = starting || plymouth_comes() ? until : begun;
    unsigned int frame = 0;
    while (!ended && now_ms() < until && (mode = console_mode(&vt)) >= 0) {
        if (now_ms() >= ask) {
            ask = now_ms() + 1000;
            if (going_down())
                ask = until = MIN(until, now_ms() + GOING_OFF_MS);
        }
        if (acquired) {
            acquired = 0;
            ioctl(own, VT_RELDISP, VT_ACKACQ);
            show_frame_buffer(fb);
        }
        if (asked) {
            asked = 0;
            if (following < 0)
                following = keep_next(NEXT_VT_FILE);
            ioctl(own, VT_RELDISP, 1);
            continue;
        }
        if (vt != first && vt < FIRST_X_VT)
            break;   /* the user's own choice of console */
        if (mode != KD_TEXT && (vt != OWN_VT || own < 0)) {
            if (shown)
                break;   /* the next X server, or Plymouth, has it */
        } else {
            if (shown != vt) {
                if (vt != OWN_VT)
                    console_write("\033[?25l");
                shown = vt, settled = now_ms() + SETTLE_MS, next = 0;
            }
            /* The kernel clears it while it takes over, at a moment that is not known; later others may
             * write there, but not on OWN_VT. */
            if (now_ms() >= next && (vt != OWN_VT || !next || now_ms() < settled)) {
                if (p.pixels)
                    write_all(fb, p.pixels, p.size, 0);
                next = now_ms() + (now_ms() < settled ? 8 : 100);
            }
            move_strip(&p, fb, &frame);
        }
        nap(2);
    }
    /* The next X server, or Plymouth, has the console, but at first it shows the same frame buffer still. */
    if (shown && mode >= 0 && mode != KD_TEXT && !ended)
        for (long end = now_ms() + HANDOVER_MS; p.head.frames && !ended && now_ms() < end && access(NEXT, F_OK); nap(5))
            move_strip(&p, fb, &frame);
    set_new_cursors(before == '0' ? '0' : '1');
    int left = console_mode(&vt) >= 0 && vt == OWN_VT;
    if (own >= 0) {
        struct vt_mode as_usual = {.mode = VT_AUTO};
        ioctl(own, KDSETMODE, KD_TEXT);
        ioctl(own, VT_SETMODE, &as_usual);
        if (left)
            activate(first);
        close(own);
    }
    if ((mode == KD_TEXT || left) && !ended)
        /* Nothing came: a console to work with. */
        console_write(vt == first ? "\033[?25h\033[H\033[J" : "\033[?25h");
    if (following >= 0)
        leave_next(following);
    return 0;
}

/* The X server or Plymouth must not end before the screen is OWN_VT's: LightDM and systemd wait for
 * this program. */
static int wait_own_console(void)
{
    for (long until = now_ms() + 1000; now_ms() < until; nap(5))
        if (!unlink(SHOWN))
            return 1;
    return 0;
}

/* The session whose shell RUNNING names is over: the shutdown screen is that of the shell chosen since. */
static void forget_running(void)
{
    glob_t found;
    if (glob(RUNNING, 0, NULL, &found))
        return;
    for (size_t i = 0; i < found.gl_pathc; i++)
        unlink(found.gl_pathv[i]);
    globfree(&found);
}

/* While the computer goes off, LightDM would start an X server for the next logon, which would take
 * the screen, black, until systemd ends it. LightDM waits for this program, and systemd ends both. */
static void keep_lightdm(void)
{
    if (!going_down())
        forget_running();
    else
        for (long until = now_ms() + 20000; now_ms() < until;)
            nap(100);
}

static int ignore_error(Display *d, XErrorEvent *e)
{
    (void)d;
    (void)e;
    return 0;
}

/* The logon screen's X server has started with the picture ("-background none"). */
static void on_display(void)
{
    char *data;
    struct strip s;
    size_t size;
    int null, made = open(NEXT, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (made >= 0)
        close(made);
    if (!(data = read_file(PLACE, &size)))
        return;
    unlink(PLACE);
    if (size < sizeof s)
        return;
    memcpy(&s, data, sizeof s);
    if (!s.w || !s.h || s.w > 16384 || s.h > 16384 || !s.frames || s.frames > 4096 ||
        size != sizeof s + (size_t)s.w * s.h * 4 * s.frames)
        return;
    Display *d = XOpenDisplay(NULL);
    if (!d || fork())   /* LightDM waits for this program */
        _exit(0);
    setsid();
    if ((null = open("/dev/null", O_RDWR)) >= 0)
        for (int i = 0; i < 3; i++)
            dup2(null, i);
    XSetErrorHandler(ignore_error);
    int screen = DefaultScreen(d), width = DisplayWidth(d, screen), height = DisplayHeight(d, screen);
    Window root = DefaultRootWindow(d);
    char *strips = data + sizeof s;
    XImage *there = s.x + s.w <= (unsigned int)width && s.y + s.h <= (unsigned int)height
                        ? XGetImage(d, root, s.x, s.y, s.w, s.h, AllPlanes, ZPixmap) : NULL,
           *image = XCreateImage(d, DefaultVisual(d, screen), DefaultDepth(d, screen), ZPixmap, 0, NULL, s.w, s.h, 32, 0);
    /* Not on a black screen, where the X server did not take the picture over. */
    if (!there || !image || image->bits_per_pixel != 32 || !(XGetPixel(there, 0, 0) & 0xffffff))
        return;
    XSelectInput(d, root, SubstructureNotifyMask);
    for (long until = now_ms() + HOLD_SECONDS * 1000; now_ms() < until; nap(STARTING_UP_MS)) {
        while (XPending(d)) {
            XEvent e;
            XWindowAttributes a;
            XNextEvent(d, &e);
            if (e.type == MapNotify && XGetWindowAttributes(d, e.xmap.window, &a) && a.width >= width && a.height >= height)
                return;
        }
        image->data = strips + (size_t)((frame_now() - s.first) % s.frames) * s.w * s.h * 4;
        XPutImage(d, root, DefaultGC(d, screen), image, 0, 0, s.x, s.y, s.w, s.h);
        XFlush(d);
    }
}

/* Plymouth's theme cannot read a configuration, only pictures: this one says that the shutdown screen is the
 * classic logon's dialog, not the Welcome screen's. */
static void say_classic(int classic)
{
    static const unsigned char png[] = {   /* 1x1 */
        0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0,
        0x1f, 0x15, 0xc4, 0x89, 0, 0, 0, 11, 'I', 'D', 'A', 'T', 0x78, 0x9c, 0x63, 0x60, 0, 2, 0, 0, 5, 0, 1, 0x7a,
        0x5e, 0xab, 0x3f, 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82,
    };
    int out = classic ? open(CLASSIC, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644) : -1;
    if (!classic)
        unlink(CLASSIC);
    if (out >= 0) {
        (void)!write(out, png, sizeof png);
        close(out);
    }
}

/* Whether a session ran on this display (LightDM's scripts have DISPLAY), or now does. */
static int session(int starts)
{
    const char *display = getenv("DISPLAY");
    char name[128];
    if (!display || strchr(display, '/') || snprintf(name, sizeof name, SESSION "%s", display) >= (int)sizeof name)
        return 0;
    if (!starts)
        return !unlink(name);
    int made = open(name, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    return made >= 0 && !close(made);
}

/* X with ARGUMENTS, whatever happens here. */
static int x_server(char **arguments)
{
    int vt = 0;
    char file[32];
    for (char **a = arguments + 1; *a; a++)
        if (sscanf(*a, "vt%d", &vt) == 1)
            break;
    if (vt > 0 && vt < OWN_VT && !geteuid()) {
        snprintf(file, sizeof file, "/dev/tty%d", vt);
        int tty = keep_next(file);
        /* Not X's child, which LightDM waits for. */
        pid_t child = tty >= 0 ? fork() : -1;
        if (!child) {
            if (!fork()) {
                setsid();
                leave_next(tty);
            }
            _exit(0);
        }
        if (child > 0)
            waitpid(child, NULL, 0);
        else if (tty >= 0)
            ioctl(tty, KDSETMODE, KD_TEXT);
    }
    arguments[0] = "X";
    execvp("X", arguments);
    perror("X");
    return 127;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "--x-server"))
        return x_server(argv + 1);
    char self[4096];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (argc == 2 && !strcmp(argv[1], "--hold"))
        return hold(NULL);
    if (argc == 3 && !strcmp(argv[1], "--hold"))
        return hold(argv[2]);
    if (n <= 0 || geteuid())
        return 0;
    if (argc == 2 && !strcmp(argv[1], "--session")) {
        session(1);
        forget_running();
        return 0;   /* also on Wayland, without DISPLAY: LightDM starts no session after a 1 */
    }
    if (argc == 2 && !strcmp(argv[1], "--display")) {
        on_display();
        return 0;
    }
    int session_ended = argc == 1 && !getenv("MAINPID");   /* not ExecStop: LightDM's script */
    if (session_ended && !session(0)) {
        if (!getenv("DISPLAY") && !going_down())   /* a Wayland session, of which there is no picture */
            forget_running();
        return 0;
    }
    self[n] = 0;
    /* At shutdown LightDM and systemd run this at the same time: the second waits for the first's
     * picture to be on the screen. */
    int turn = open(TURN, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    for (long until = now_ms() + 3000; turn >= 0 && flock(turn, LOCK_EX | LOCK_NB) && now_ms() < until;)
        nap(10);
    /* It is held already: LightDM waits for this program. */
    int lock = open(LOCK, O_RDWR | O_CLOEXEC);
    int held = lock >= 0 && flock(lock, LOCK_EX | LOCK_NB);
    if (lock >= 0)
        close(lock);
    if (held) {
        if (turn >= 0)
            close(turn);
        if (session_ended)
            keep_lightdm();
        return 0;
    }
    unlink(PICTURE);
    unlink(SHOWN);
    char strip[64] = "";
    if (argc == 1) {
        find_display();
        take_picture(strip, sizeof strip);
        const char *file = starting_up_file();
        say_classic(*strip || (file && !strcmp(file, STARTING_UP_CLASSIC)));
    }
    int starting = argc == 2 && !strcmp(argv[1], "--starting"), pictured;
    glob_t stale;
    if (starting && !glob(SESSION ":*", 0, NULL, &stale)) {   /* of a LightDM that did not end its sessions */
        for (size_t i = 0; i < stale.gl_pathc; i++)
            unlink(stale.gl_pathv[i]);
        globfree(&stale);
    }
    const char *file = starting ? starting_up_file() : PICTURE;
    pictured = file && !access(file, F_OK);
    /* Not one of LightDM's processes: systemd waits for those before it starts Plymouth. Without
     * default dependencies it can start, and stays, while the computer goes off.
     * After the logon screen's X server the next one need not wait for it. */
    const char *wait = argc == 1 || starting ? "--property=Type=exec" : "--no-block";
    pid_t child = fork();
    if (!child) {
        execlp("systemd-run", "systemd-run", "--quiet", "--collect", "--property=DefaultDependencies=no", wait,
               self, "--hold", starting ? "starting" : *strip ? strip : (char *)NULL, (char *)NULL);
        _exit(127);
    }
    int status = -1;
    if (child < 0 || waitpid(child, &status, 0) < 0 || status)
        unlink(PICTURE);
    else if (pictured && wait_own_console() && starting)
        /* Before LightDM does: that would put the X server on the console that is shown. */
        execlp("plymouth", "plymouth", "quit", (char *)NULL);
    if (turn >= 0)
        close(turn);
    if (session_ended)
        keep_lightdm();
    return 0;
}
