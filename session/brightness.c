/* The keyboard's brightness keys: change the built-in panel's backlight.
 *
 *   brightness up|down|cycle
 *
 * The WM runs this on X11 (bridge-wm/wm.c) and labwc on Wayland
 * (wayland/labwc/rc.xml). The kernel's /sys/class/backlight can be written by
 * root alone; logind's SetBrightness does it for the user of the session at
 * the machine. A step is a twentieth of the range, and the lowest level is one
 * step above the end, where some panels turn off. "cycle", for keyboards with
 * one key, goes up and starts again from the lowest level. Without a backlight
 * (a desktop computer, a virtual machine) it does nothing.
 *
 * WIN4WINE_BACKLIGHTS names another directory than /sys/class/backlight (tests/brightness.py).
 * bridge-wm/build.sh builds it into .local/bridge/brightness.
 */
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <fcntl.h>

#define STEPS 20

static char *read_value(const char *directory, const char *device, const char *name)
{
    g_autofree char *path = g_build_filename(directory, device, name, NULL);
    char *text = NULL;

    return g_file_get_contents(path, &text, NULL, NULL) ? g_strstrip(text) : NULL;
}

static gint64 read_number(const char *directory, const char *device, const char *name)
{
    g_autofree char *text = read_value(directory, device, name);

    return text ? g_ascii_strtoll(text, NULL, 10) : -1;
}

/* The kernel's advice where there is more than one: the firmware's interface,
 * then the platform's, then the graphics driver's (raw); of two of a kind (a
 * laptop with two graphics chips), the one whose panel is in use. */
static int rank(const char *directory, const char *device)
{
    g_autofree char *type = read_value(directory, device, "type");
    g_autofree char *enabled = read_value(directory, device, "device/enabled");
    int value = !g_strcmp0(type, "firmware") ? 6 : !g_strcmp0(type, "platform") ? 4 : 2;

    return value + (g_strcmp0(enabled, "disabled") != 0);
}

int main(int argc, char **argv)
{
    const char *directory = g_getenv("WIN4WINE_BACKLIGHTS"), *name;
    g_autofree char *best = NULL, *lock_path = NULL;
    g_autoptr(GDBusConnection) bus = NULL;
    g_autoptr(GVariant) result = NULL;
    g_autoptr(GError) error = NULL;
    gint64 level, maximum, target, steps, index;
    int best_rank = 0, lock;
    GDir *list;

    if (argc != 2 || (strcmp(argv[1], "up") && strcmp(argv[1], "down") && strcmp(argv[1], "cycle"))) {
        fprintf(stderr, "usage: brightness up|down|cycle\n");
        return 2;
    }
    if (!directory) directory = "/sys/class/backlight";
    /* A held key starts this again before the last one is done: one after the other. */
    lock_path = g_build_filename(g_get_user_runtime_dir(), "win4wine-brightness.lock", NULL);
    lock = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lock >= 0) flock(lock, LOCK_EX);

    if (!(list = g_dir_open(directory, 0, NULL))) return 0;
    while ((name = g_dir_read_name(list))) {
        int value = rank(directory, name);

        if (value <= best_rank || read_number(directory, name, "max_brightness") <= 0) continue;
        best_rank = value;
        g_free(best);
        best = g_strdup(name);
    }
    g_dir_close(list);
    if (!best) return 0;

    maximum = read_number(directory, best, "max_brightness");
    level = read_number(directory, best, "brightness");
    if (level < 0) return 1;
    /* Whole steps, so that up and down meet the same levels; panels with few levels take each */
    steps = MIN(maximum, STEPS);
    index = (level * steps + maximum / 2) / maximum + (strcmp(argv[1], "down") ? 1 : -1);
    if (index > steps && !strcmp(argv[1], "cycle")) index = 1;
    target = CLAMP(index, 1, steps) * maximum / steps;
    if (target == level) return 0;

    if (!(bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error)) ||
        !(result = g_dbus_connection_call_sync(bus, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                                               "org.freedesktop.login1.Session", "SetBrightness",
                                               g_variant_new("(ssu)", "backlight", best, (guint32)target), NULL,
                                               G_DBUS_CALL_FLAGS_NONE, 5000, NULL, &error))) {
        fprintf(stderr, "brightness: %s\n", error->message);
        return 1;
    }
    return 0;
}
