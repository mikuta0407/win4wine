/* Tell the session supervisor when the user has been idle.
 *
 * The XP session starts its screen savers itself (session/screen.py). This
 * helper follows the X server's IDLETIME counter (XSync) with alarms, so it
 * sleeps in poll() and wakes only when the idle time is reached and when the
 * user comes back: an idle machine is not woken up. Programs that call
 * XResetScreenSaver (mpv, VLC, Wine's dinput for a joystick) reset the
 * counter and so hold the screen saver off.
 *
 * The X server's own blanking is turned off, as the session replaces it, and
 * the monitor's power saving (DPMS) is set as the session asks; the X server
 * then does that by itself.
 *
 *   stdin:  idle SECONDS   report "idle" after SECONDS without input
 *           off            report nothing
 *           sleep SECONDS  report "sleep" after SECONDS without input (Power
 *                          Options' standby or hibernation); 0: never
 *           dpms SECONDS   turn the monitor off after SECONDS; 0: never
 *   stdout: idle           the idle time was reached
 *           active         input came after "idle"
 *           sleep          the sleeping time was reached
 *           awake          input came after "sleep"
 *
 * It exits when stdin ends or the X server goes away. */
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/extensions/dpms.h>
#include <X11/extensions/sync.h>

/* The longest idle time, so that it fits in the alarm's milliseconds */
#define LONGEST (24 * 60 * 60)

static Display *display;
static XSyncCounter counter;
static int alarm_event;

/* Two times without input, each with its alarm: the screen saver's and Power Options' sleep. */
static struct watch
{
    const char *reached, *back;   /* what is reported */
    XSyncAlarm alarm;
    int timeout_ms;               /* 0: off */
    int idle;                     /* REACHED was reported, and BACK not yet */
} watches[2] = {{"idle", "active", None, 0, 0}, {"sleep", "awake", None, 0, 0}};

static void report(const char *word)
{
    puts(word);
    fflush(stdout);
}

static long long idle_time(void)
{
    XSyncValue value;
    if (!XSyncQueryCounter(display, counter, &value)) return 0;
    return ((long long)XSyncValueHigh32(value) << 32) | XSyncValueLow32(value);
}

static void disarm(struct watch *w)
{
    if (w->alarm != None) XSyncDestroyAlarm(display, w->alarm);
    w->alarm = None;
}

/* One alarm for the counter crossing MS upwards or downwards. */
static void set_alarm(struct watch *w, XSyncTestType test, int ms)
{
    XSyncAlarmAttributes attributes;
    disarm(w);
    attributes.trigger.counter = counter;
    attributes.trigger.value_type = XSyncAbsolute;
    attributes.trigger.test_type = test;
    XSyncIntToValue(&attributes.trigger.wait_value, ms);
    XSyncIntToValue(&attributes.delta, 0);
    attributes.events = True;
    w->alarm = XSyncCreateAlarm(display, XSyncCACounter | XSyncCAValueType | XSyncCATestType | XSyncCAValue |
                                XSyncCADelta | XSyncCAEvents, &attributes);
}

/* Wait for the next change. The counter is read after the alarm is set: an
 * alarm only sees the counter cross its value, which it may just have done. */
static void arm(struct watch *w)
{
    for (;;)
    {
        if (w->idle)
        {
            set_alarm(w, XSyncNegativeTransition, w->timeout_ms - 1);
            if (idle_time() >= w->timeout_ms) return;
            w->idle = 0;
            report(w->back);
        }
        else
        {
            if (!w->timeout_ms)
            {
                disarm(w);
                return;
            }
            set_alarm(w, XSyncPositiveTransition, w->timeout_ms);
            if (idle_time() < w->timeout_ms) return;
            w->idle = 1;
            report(w->reached);
        }
    }
}

static void set_dpms(int seconds)
{
    int event, error;
    if (!DPMSQueryExtension(display, &event, &error) || !DPMSCapable(display))
    {
        if (seconds) fprintf(stderr, "idle-watch: the display has no power saving (DPMS)\n");
        return;
    }
    if (seconds) DPMSEnable(display);
    DPMSSetTimeouts(display, 0, 0, seconds);
}

static void command(char *line)
{
    char *end, *value = strchr(line, ' ');
    long seconds = 0;
    if (value)
    {
        *value++ = 0;
        errno = 0;
        seconds = strtol(value, &end, 10);
        if (errno || end == value || *end || seconds < 0) value = NULL;
        if (seconds > LONGEST) seconds = LONGEST;
    }
    if ((!strcmp(line, "idle") || !strcmp(line, "sleep")) && value)
    {
        /* A new time starts afresh: it is reported again if it is reached. */
        struct watch *w = &watches[line[0] == 's'];
        w->idle = 0;
        w->timeout_ms = seconds * 1000;
        arm(w);
    }
    else if (!strcmp(line, "off"))
    {
        watches[0].idle = 0;
        watches[0].timeout_ms = 0;
        disarm(&watches[0]);
    }
    else if (!strcmp(line, "dpms") && value) set_dpms(seconds);
    else fprintf(stderr, "idle-watch: unknown command %s\n", line);
}

int main(void)
{
    int sync_error, major, minor, count, blank, interval, prefer, exposures, i;
    XSyncSystemCounter *counters;
    char input[256];
    size_t used = 0;

    if (!(display = XOpenDisplay(NULL)))
    {
        fprintf(stderr, "idle-watch: cannot open the display\n");
        return 1;
    }
    if (!XSyncQueryExtension(display, &alarm_event, &sync_error) || !XSyncInitialize(display, &major, &minor))
    {
        fprintf(stderr, "idle-watch: the X server has no SYNC extension\n");
        return 1;
    }
    alarm_event += XSyncAlarmNotify;
    counters = XSyncListSystemCounters(display, &count);
    for (i = 0; i < count; i++)
        if (!strcmp(counters[i].name, "IDLETIME")) counter = counters[i].counter;
    if (counters) XSyncFreeSystemCounterList(counters);
    if (!counter)
    {
        fprintf(stderr, "idle-watch: the X server has no IDLETIME counter\n");
        return 1;
    }
    XGetScreenSaver(display, &blank, &interval, &prefer, &exposures);
    XSetScreenSaver(display, 0, interval, prefer, exposures);

    for (;;)
    {
        struct pollfd fds[2] = {{ConnectionNumber(display), POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}};

        /* Replies to the requests above may have brought events with them. */
        while (XPending(display))
        {
            XEvent event;
            XSyncAlarmNotifyEvent *notify = (XSyncAlarmNotifyEvent *)&event;
            XNextEvent(display, &event);
            if (event.type != alarm_event || notify->state == XSyncAlarmDestroyed) continue;
            for (i = 0; i < 2; i++)
            {
                struct watch *w = &watches[i];
                if (w->alarm == None || notify->alarm != w->alarm) continue;
                w->idle = !w->idle;
                report(w->idle ? w->reached : w->back);
                arm(w);
            }
        }
        XFlush(display);
        if (poll(fds, 2, -1) < 0)
        {
            if (errno == EINTR) continue;
            perror("idle-watch: poll");
            return 1;
        }
        if (fds[1].revents)
        {
            ssize_t n = read(STDIN_FILENO, input + used, sizeof(input) - 1 - used);
            char *start = input, *end;
            if (n <= 0) return 0;  /* the supervisor is gone */
            used += n;
            input[used] = 0;
            while ((end = strchr(start, '\n')))
            {
                *end = 0;
                command(start);
                start = end + 1;
            }
            used = strlen(start);
            memmove(input, start, used);
            if (used == sizeof(input) - 1) used = 0;  /* no command is that long */
        }
    }
}
