/* Apply a setting that a Windows settings dialog made to the Linux system.
 *
 *   settings time SECONDS        set the clock (seconds since 1970, UTC)
 *   settings timezone KEY        set the time zone, by its Windows key name
 *   settings input NAME=VALUE... the mouse and the keyboard, as Windows has them (only those given)
 *   settings scroll touchpad=0|1 mouse=0|1 tap=0|1  the scrolling direction, 1 reversed, and
 *                                whether a touchpad's taps click (one or more)
 *   settings scroll-status FILE  the same now, touchpad=, mouse= and tap= (0, 1 or none) into FILE,
 *                                and the pointer's speed=, accel= and swap= (X; none on Wayland)
 *   settings input-prefix PREFIX all of these from the prefix's registry (at logon)
 *   settings input-again         all of these once more, for devices connected since (X)
 *   settings sleep ACTION        suspend or hibernate the system now
 *   settings display             record the outputs' modes, as Windows keeps them
 *   settings display-restore     probe the outputs, set the recorded modes again (at logon)
 *   settings display-logoff      record the outputs' rotations (at log off)
 *   settings hostname NAME       rename the computer
 *   settings description TEXT    describe it (its "pretty" host name)
 *   settings ipv4-get UUID       a connection's TCP/IP settings, one KEY=VALUE a line
 *   settings ipv4-set UUID KEY=VALUE...  change them (the keys of ipv4-get)
 *   settings adapters FILE       the network adapters and their TCP/IP settings, into FILE
 *   settings ntp-status FILE     network time synchronization, KEY=VALUE lines into FILE
 *   settings ntp on|off          synchronize with network time servers, or not
 *   settings ntp-sync            synchronize now; exit status 0 when it did
 *   settings zones               the Linux zones of the Windows ones it knows (tests)
 *
 * The session's Wine runs it (WIN4WINE_SETTINGS names it; Wine patch dlls-date-time-to-linux)
 * when a program sets the time (SetLocalTime, SetSystemTime) or the time zone
 * (SetTimeZoneInformation, SetDynamicTimeZoneInformation), as Date and Time
 * Properties does. systemd-timedated makes the change; polkit asks for an
 * administrator's password where the system wants one, through the session's
 * agent (session/polkit-agent.c). Exit status 0 when the change was made.
 *
 * timedated does not set the clock while the system synchronizes it with
 * network time servers (it would undo the change): a time set by hand turns
 * the synchronization off first (exit status 2: Wine then says so to the time
 * service, so Internet Time shows it off), and on again if the time is not set
 * after all.
 *
 * Mouse and Keyboard Properties (Wine patch dlls-mouse-keyboard-to-linux passes their values whenever
 * one changes): speed (pointer speed 1 to 20), accel ("Enhance pointer
 * precision", 0 or 1), swap (the primary and secondary buttons swapped), delay
 * (keyboard repeat delay 0 to 3) and rate (repeat rate 0 to 31). On X they
 * go to libinput's properties of every pointer (xinput) and to the server's
 * autorepeat (xset), on Wayland into labwc's rc.xml (WIN4WINE_LABWC_RC),
 * which it reads again on SIGHUP. Linux programs and Windows ones follow
 * alike; Wine leaves the buttons to the X server then.
 *
 * The scrolling direction ("natural scrolling") is win4wine's own page in Mouse
 * Properties (xp-explorer/helpers/linuxscroll.c), for touchpads and for mice:
 * libinput's property on X, a <device> of labwc's rc.xml for each kind on
 * Wayland. A touchpad is a device that libinput can have taps on, as for labwc.
 * The page keeps the values in the registry (Software\win4wine\Input); a kind
 * without one is left as the Linux system has it.
 *
 * The page's "Tap to click" is kept there too (TapToClick). Without a value taps
 * click: labwc has them on by itself; libinput has them off, so on X they are
 * turned on at logon and with input-again.
 *
 * On X a device that is connected later has the X server's defaults: what was
 * applied last is kept in the user's runtime directory, and the supervisor
 * runs input-again. (user.reg is no source for it: Wine writes it with a delay.)
 * labwc reads its rc.xml for each new device.
 *
 * Standby and hibernation from Windows (SetSuspendState, as XP's Turn Off
 * Computer calls it; Wine patch dlls-power-options-to-linux) go to logind through systemctl; logind
 * has the session lock the screen first (session/logind-watch.c).
 *
 * Display Properties' screen resolution (Wine patch dlls-screen-resolution-to-linux): Wine sets the mode
 * through XRandR itself and runs "display" when the mode is kept in the
 * registry; the outputs' modes, rates and places then go to displays.json in
 * the session's state directory, and the session sets them again at the next
 * logon on X ("display-restore", which first has the X server probe the
 * outputs: after its reset at logon an output has no EDID until a probe, and
 * Wine named the monitor without it), as Windows starts with its saved mode.
 * Outputs that are not connected then, or no longer offer the mode, keep
 * theirs. The rotation (Windows 7's Orientation, DM_DISPLAYORIENTATION, which
 * Wine sets as the CRTC's rotation) is recorded with the mode; one made from
 * Linux is recorded at the log off ("display-logoff"). Monitors plugged in or
 * out during the session are set as Windows does ("display-hotplug").
 *
 * System Properties' Computer Name (SetComputerNameEx; Wine patch dlls-computer-name-to-linux) renames
 * the Linux system through systemd-hostnamed, its static host name, which a
 * host name that DHCP gives does not override. Linux takes letters, digits and
 * hyphens only, where Windows takes more: the others end with exit status 3,
 * and Windows says the name is not valid. /etc/hosts keeps the old name;
 * libnss-myhostname (scripts/setup.sh) resolves the new one. The computer's
 * description, which Windows keeps for the network, is Linux's "pretty" host
 * name, a free text; Wine's NetServerSetInfo sets it, NetServerGetInfo reads it.
 *
 * A network connection's Internet Protocol (TCP/IP) Properties, XP's own
 * dialogs that the notification area's helper shows (xp-explorer/helpers/
 * netprops.c), are its NetworkManager profile's IPv4 settings. ipv4-get prints
 * and ipv4-set takes: method (auto, which XP calls "obtain automatically", or
 * manual), address (IP/PREFIX, repeated), gateway (IP or IP/METRIC, repeated:
 * the first is the profile's gateway, the others default routes), dns (IP,
 * repeated), dns-auto (1: the DHCP server's too, 0: these only), search (DNS
 * suffix, repeated) and metric (the interface metric, -1 automatic); ipv4-get
 * also device and active. With method auto the addresses and the gateways are
 * dropped, as XP drops them for DHCP. An active connection's device takes the
 * new settings (nmcli device reapply), or the connection is activated again,
 * without waiting for it. NetworkManager asks polkit for an administrator's
 * password where the system wants one. Exit status 0 when the change was made,
 * 3 for a value NetworkManager does not take.
 *
 * ReactOS's Network Connections (its netshell.dll and netcfgx.dll) list the
 * network adapters that Wine's setupapi.dll makes of the Linux interfaces
 * (Wine patch setupapi-reactos-network-adapters), from adapters: a block of KEY=VALUE lines for each
 * Ethernet or wireless interface, the blocks apart by an empty line, with
 * index (the interface's index, which Wine's adapter has too), name, model
 * (the device's, from udev), uuid (the NetworkManager profile that the
 * interface uses or would use, or none) and that profile's ipv4-get settings
 * with active (whether the profile is active; a disabled connection's device
 * stays disabled until it is). The TCP/IP settings that ReactOS's dialogs
 * change go back with ipv4-set.
 *
 * Enabling or disabling a network connection (Wine's netman.dll, the XP and
 * Windows 7 Network Connections' Enable and Disable) is device NAME up or
 * down: the interface's NetworkManager device connects (activating its
 * profile) or disconnects, which keeps it from connecting by itself again
 * until it is connected. Exit status 0 when NetworkManager did it.
 *
 * XP's Network Connections' Repair: device NAME renew (Wine's dhcpcsvc.dll,
 * the adapter's lease taken again) connects the device again, which activates
 * its profile again; neigh-flush NAME (Wine's FlushIpNetTable) clears the
 * interface's ARP cache through /usr/local/libexec/win4wine-network
 * (session/network-root.c, installed by session/account-setup.c), which
 * pkexec runs after an administrator's password. Exit status 0 when it was done.
 *
 * XP's Wireless Network Connection window (xp-explorer/helpers/xptray.c, in
 * the Windows 2000 session too): wifi-connect SSID BSSID activates the saved
 * NetworkManager profile of the network, or connects to an open network
 * without one. With METHOD (wpa-psk, sae or none, which is WEP) and KEYFILE
 * (the key in a line, deleted as soon as it is read) it makes a profile with
 * that key and activates it; the profile goes again only when NetworkManager
 * says that the activation failed, not when it is merely slow. Exit status 0
 * when connected, 4 when NetworkManager was still at it after 60 seconds
 * (WIN4WINE_WIFI_WAIT), 5 when the access point did not accept the key (known
 * within seconds; the profile goes), otherwise 1 with error=NetworkManager's words on the
 * standard output. wifi-disconnect SSID takes down the active connection of
 * that network, whatever its profile is called. wifi-active prints the SSID
 * of each activated wireless connection. Windows 7's network flyout (Wine's
 * wlanapi.dll) asks for the networks with wifi-list INTERFACE FILE, after a
 * scan with wifi-scan, and connects and disconnects the same way;
 * wifi-autoconnect SSID yes|no tells whether NetworkManager joins the network
 * in use by itself from now on ("Connect automatically").
 *
 * Internet Time (Wine's w32time.dll, Wine patch w32time-linux-ntp-service, the Windows Time
 * service that Date and Time asks): ntp-status writes can (the system has an
 * NTP client that systemd-timedated drives), enabled (it runs), synchronized
 * (the kernel's clock is), server (the server systemd-timesyncd uses, or the
 * first it is given; empty for other clients), last (systemd-timesyncd's last
 * synchronization, seconds since 1970; 0 when not known) and poll (its
 * seconds between synchronizations; 0 when not known). ntp turns the client
 * on or off through timedated; ntp-sync has it synchronize again (restarting
 * systemd-timesyncd, or turning another client off and on), waiting up to 15
 * seconds. polkit asks for an administrator's password where the system wants
 * one.
 *
 * For tests, WIN4WINE_SYS_NET, WIN4WINE_NETWORK_HELPER and
 * WIN4WINE_TIMESYNC_CLOCK stand for /sys/class/net, the network helper and
 * systemd-timesyncd's clock file. */
#define _GNU_SOURCE
#include "w4w.h"
#include "windows-zones.h"

#include <limits.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char USAGE[] =
    "usage:\n"
    "  settings time SECONDS        set the clock (seconds since 1970, UTC)\n"
    "  settings timezone KEY        set the time zone, by its Windows key name\n"
    "  settings input NAME=VALUE... the mouse and the keyboard, as Windows has them\n"
    "  settings scroll touchpad=0|1 mouse=0|1 tap=0|1  the scrolling direction, 1 reversed, and\n"
    "                               whether a touchpad's taps click (one or more)\n"
    "  settings scroll-status FILE  the same now, touchpad=, mouse= and tap= (0, 1 or none) into FILE\n"
    "  settings input-prefix PREFIX all of these from the prefix's registry (at logon)\n"
    "  settings input-again         all of these once more, for devices connected since (X)\n"
    "  settings sleep ACTION        suspend or hibernate the system now\n"
    "  settings display             record the outputs' modes, as Windows keeps them\n"
    "  settings display-restore     probe the outputs, set the recorded modes again (at logon)\n"
    "  settings display-hotplug LAYOUT [OUTPUT...]  light the outputs just connected, leave those gone\n"
    "  settings display-logoff      record the outputs' rotations (at log off)\n"
    "  settings hostname NAME       rename the computer\n"
    "  settings description TEXT    describe it (its \"pretty\" host name)\n"
    "  settings ipv4-get UUID       a connection's TCP/IP settings, one KEY=VALUE a line\n"
    "  settings ipv4-set UUID KEY=VALUE...  change them (the keys of ipv4-get)\n"
    "  settings wifi-connect SSID BSSID [METHOD KEYFILE]  connect to a wireless network\n"
    "  settings wifi-disconnect SSID  disconnect from it\n"
    "  settings wifi-autoconnect SSID yes|no  whether the network in use is joined by itself\n"
    "  settings wifi-active         the wireless networks in use, an SSID a line\n"
    "  settings wifi-list INTERFACE FILE  the access points in range, a line each into FILE\n"
    "  settings wifi-scan INTERFACE FILE  the same, after a new scan\n"
    "  settings adapters FILE       the network adapters and their TCP/IP settings, into FILE\n"
    "  settings ntp-status FILE     network time synchronization, KEY=VALUE lines into FILE\n"
    "  settings ntp on|off          synchronize with network time servers, or not\n"
    "  settings ntp-sync            synchronize now; exit status 0 when it did\n";

/* XP's zones that later Windows renamed or merged. */
static const char *const LEGACY[][2] = {
    { "Mexico Standard Time", "America/Mexico_City" },
    { "Mexico Standard Time 2", "America/Chihuahua" },
    { "Mid-Atlantic Standard Time", "Etc/GMT+2" },
};
/* CLDR keeps the zones' first names; tzdata has them only as links, which
 * Debian moved to tzdata-legacy. */
static const char *const RENAMED[][2] = {
    { "America/Indianapolis", "America/Indiana/Indianapolis" },
    { "America/Buenos_Aires", "America/Argentina/Buenos_Aires" },
    { "America/Godthab", "America/Nuuk" },
    { "Europe/Kiev", "Europe/Kyiv" },
    { "Asia/Calcutta", "Asia/Kolkata" },
    { "Asia/Katmandu", "Asia/Kathmandu" },
    { "Asia/Rangoon", "Asia/Yangon" },
};

typedef struct {
    const char *name, *path, *interface;
} Service;

static const Service TIMEDATE = { "org.freedesktop.timedate1", "/org/freedesktop/timedate1",
                                  "org.freedesktop.timedate1" };
static const Service TIMESYNC = { "org.freedesktop.timesync1", "/org/freedesktop/timesync1",
                                  "org.freedesktop.timesync1.Manager" };
static const Service SYSTEMD = { "org.freedesktop.systemd1", "/org/freedesktop/systemd1",
                                 "org.freedesktop.systemd1.Manager" };
static const Service HOSTNAME = { "org.freedesktop.hostname1", "/org/freedesktop/hostname1",
                                  "org.freedesktop.hostname1" };

static void log_(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void log_(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    char *text = g_strdup_vprintf(format, ap);
    va_end(ap);
    fprintf(stderr, "settings: %s\n", text);
    fflush(stderr);
    g_free(text);
}

/* TEXT in quotes, as Python's repr() shows a string. */
static char *repr(const char *text)
{
    GString *out = g_string_new(strchr(text, '\'') && !strchr(text, '"') ? "\"" : "'");
    char quote = out->str[0];
    for (const char *p = text; *p; p++) {
        if (*p == quote || *p == '\\')
            g_string_append_c(out, '\\');
        g_string_append_c(out, *p);
    }
    g_string_append_c(out, quote);
    return g_string_free(out, FALSE);
}

/* Run ARGV (a program in PATH) and wait: its exit status, or -1 when it could not
 * run. OUT and ERR (may be NULL) get what it printed. */
static int capture(char **argv, char **out, char **err)
{
    char *o = NULL, *e = NULL;
    int status = 0;
    GError *error = NULL;
    if (out)
        *out = NULL;
    if (err)
        *err = NULL;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &o, &e, &status, &error)) {
        if (err)
            *err = g_strdup(error->message);
        g_error_free(error);
        return -1;
    }
    if (out)
        *out = o;
    else
        g_free(o);
    if (err)
        *err = e;
    else
        g_free(e);
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

static int capture_v(char **out, char **err, const char *first, ...) G_GNUC_NULL_TERMINATED;
static int capture_v(char **out, char **err, const char *first, ...)
{
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    va_list ap;
    va_start(ap, first);
    for (const char *s = first; s; s = va_arg(ap, const char *))
        g_ptr_array_add(a, g_strdup(s));
    va_end(ap);
    g_ptr_array_add(a, NULL);
    int status = capture((char **)a->pdata, out, err);
    g_ptr_array_free(a, TRUE);
    return status;
}

/* Call a systemd service; polkit may ask for a password. Whether it worked. */
static bool call(const Service *s, const char *method, const char *signature, ...) G_GNUC_NULL_TERMINATED;
static bool call(const Service *s, const char *method, const char *signature, ...)
{
    char **argv = strv_new("busctl", "call", "--allow-interactive-authorization=yes", "--timeout=120", s->name,
                           s->path, s->interface, method, signature, NULL);
    va_list ap;
    va_start(ap, signature);
    for (const char *a = va_arg(ap, const char *); a; a = va_arg(ap, const char *))
        strv_append(&argv, a);
    va_end(ap);
    char *err;
    int status = capture(argv, NULL, &err);
    g_strfreev(argv);
    if (status)
        log_("%s: %s", method, err ? g_strstrip(err) : "");
    g_free(err);
    return status == 0;
}

/* A property of a systemd service (its JSON "data"), or NULL. */
static Json *get_property(const Service *s, const char *name)
{
    char *out;
    int status = capture_v(&out, NULL, "busctl", "get-property", "--json=short", s->name, s->path, s->interface,
                           name, NULL);
    if (status) {
        g_free(out);
        return NULL;
    }
    Json *reply = json_parse(out, NULL);
    g_free(out);
    Json *data = json_get(reply, "data");
    if (!data) {
        json_free(reply);
        return NULL;
    }
    /* Keep only the data: detach it from the reply. */
    for (guint i = 0; i < reply->keys->len; i++)
        if (reply->items->pdata[i] == data)
            reply->items->pdata[i] = NULL;
    json_free(reply);
    return data;
}

static bool property_true(const Service *s, const char *name)
{
    Json *v = get_property(s, name);
    bool on = v && json_is_true(v);
    json_free(v);
    return on;
}

static bool set_ntp(bool on)
{
    return call(&TIMEDATE, "SetNTP", "bb", on ? "true" : "false", "true", NULL);
}

/* Set the clock; the exit status: 0 when set, 2 when set with network
 * time synchronization turned off, 1 when not set. timedated refuses while
 * NTP is on ("Automatic time synchronization is enabled"): a time set by
 * hand turns synchronization off first (Wine patch ntdll-time-set-turns-sync-off then writes the
 * time service's setting, which Internet Time shows), and on again if the
 * time is not set after all. */
static int set_time(const char *seconds)
{
    char *end;
    double value = g_ascii_strtod(seconds, &end);
    while (g_ascii_isspace(*end))
        end++;
    if (end == seconds || *end || !isfinite(value)) {
        log_("not a time: %s", seconds);
        return 1;
    }
    bool ntp = property_true(&TIMEDATE, "NTP");
    if (ntp) {
        log_("turning NTP off for a time set by hand");
        if (!set_ntp(false))
            return 1;
    }
    char usec[32];
    snprintf(usec, sizeof(usec), "%.0f", nearbyint(value * 1000000));
    if (call(&TIMEDATE, "SetTime", "xbb", usec, "false", "true", NULL))
        return ntp ? 2 : 0;
    if (ntp)
        set_ntp(true);
    return 1;
}

static const char *zone_of(const char *key)
{
    const char *zone = NULL;
    for (size_t i = 0; i < G_N_ELEMENTS(WINDOWS_ZONES) && !zone; i++)
        if (!strcmp(WINDOWS_ZONES[i][0], key))
            zone = WINDOWS_ZONES[i][1];
    for (size_t i = 0; i < G_N_ELEMENTS(LEGACY) && !zone; i++)
        if (!strcmp(LEGACY[i][0], key))
            zone = LEGACY[i][1];
    return zone;
}

static const char *renamed(const char *zone)
{
    for (size_t i = 0; i < G_N_ELEMENTS(RENAMED); i++)
        if (!strcmp(RENAMED[i][0], zone))
            return RENAMED[i][1];
    return zone;
}

/* Whether IANA zones A and B give the same UTC offset from now on (every six
 * hours over two years): a Windows zone stands for several of them. */
static bool same_clock(const char *a, const char *b)
{
    GTimeZone *first = g_time_zone_new_identifier(a), *second = g_time_zone_new_identifier(b);
    bool same = first && second;
    gint64 moment = g_get_real_time() / G_USEC_PER_SEC / 3600 * 3600;
    for (int i = 0; same && i < 2 * 365 * 4; i++, moment += 6 * 3600) {
        int one = g_time_zone_find_interval(first, G_TIME_TYPE_UNIVERSAL, moment);
        int two = g_time_zone_find_interval(second, G_TIME_TYPE_UNIVERSAL, moment);
        same = g_time_zone_get_offset(first, one) == g_time_zone_get_offset(second, two);
    }
    if (first)
        g_time_zone_unref(first);
    if (second)
        g_time_zone_unref(second);
    return same;
}

static bool set_timezone(const char *key)
{
    const char *zone = zone_of(key);
    if (!zone) {
        char *quoted = repr(key);
        log_("no Linux time zone for %s", quoted);
        g_free(quoted);
        return false;
    }
    zone = renamed(zone);
    /* The table has one IANA zone per Windows key (CLDR's main one: "FLE
     * Standard Time" is Kyiv). A system on Sofia, which Windows shows as the
     * same zone, keeps its own when the zone is applied again. */
    Json *current = get_property(&TIMEDATE, "Timezone");
    if (current && current->type == J_STRING && current->string[0] &&
        (!strcmp(current->string, zone) || same_clock(current->string, zone))) {
        log_("%s: keeping %s (the same clock as %s)", key, current->string, zone);
        json_free(current);
        return true;
    }
    json_free(current);
    return call(&TIMEDATE, "SetTimezone", "sb", zone, "true", NULL);
}

static const char *timesync_clock(void)
{
    const char *path = g_getenv("WIN4WINE_TIMESYNC_CLOCK");
    /* Touched by systemd-timesyncd at each synchronization. */
    return path && *path ? path : "/var/lib/systemd/timesync/clock";
}

/* The clock file's time, or -1. */
static double clock_time(void)
{
    struct stat st;
    if (stat(timesync_clock(), &st))
        return -1;
    return st.st_mtim.tv_sec + st.st_mtim.tv_nsec / 1e9;
}

static bool ntp_status(const char *path)
{
    Json *can = get_property(&TIMEDATE, "CanNTP"), *enabled = get_property(&TIMEDATE, "NTP");
    bool on = enabled && json_is_true(enabled);
    /* Not asked while off: D-Bus would start systemd-timesyncd. */
    char *server = NULL;
    if (on) {
        Json *name = get_property(&TIMESYNC, "ServerName");
        if (name && name->type == J_STRING && *name->string)
            server = g_strdup(name->string);
        json_free(name);
        const char *lists[] = { "LinkNTPServers", "SystemNTPServers", "FallbackNTPServers" };
        for (int i = 0; i < 3 && !server; i++) {
            Json *servers = get_property(&TIMESYNC, lists[i]);
            if (servers && servers->type == J_ARRAY && servers->items->len) {
                Json *first = servers->items->pdata[0];
                server = first->type == J_STRING ? g_strdup(first->string) : json_dump(first);
            }
            json_free(servers);
        }
    }
    /* the last synchronization holds while the client is off, as on Windows */
    double last = clock_time();
    long long poll = 0;
    if (on) {
        Json *interval = get_property(&TIMESYNC, "PollIntervalUSec");
        if (interval && interval->type == J_NUMBER)
            poll = (long long)floor(interval->number / 1000000);
        json_free(interval);
    }
    bool synchronized = property_true(&TIMEDATE, "NTPSynchronized");
    char *text = g_strdup_printf("can=%d\nenabled=%d\nsynchronized=%d\nserver=%s\nlast=%lld\npoll=%lld\n",
                                 can && json_is_true(can), on, synchronized, server ? server : "",
                                 last > 0 ? (long long)last : 0, poll);
    GError *error = NULL;
    bool ok = g_file_set_contents(path, text, -1, &error);
    if (!ok) {
        log_("ntp-status: %s", error->message);
        g_error_free(error);
    }
    g_free(text);
    g_free(server);
    json_free(can);
    json_free(enabled);
    return ok;
}

/* Restart the NTP client, then wait for it to synchronize. */
static bool ntp_sync(void)
{
    if (!property_true(&TIMEDATE, "NTP"))
        return false;
    double start = wall_time();
    /* One request, so that polkit asks once: systemd-timesyncd synchronizes
     * when it starts; another client is turned off and on through timedated. */
    Json *interval = get_property(&TIMESYNC, "PollIntervalUSec");
    bool timesyncd = interval != NULL;
    json_free(interval);
    if (timesyncd) {
        if (!call(&SYSTEMD, "RestartUnit", "ss", "systemd-timesyncd.service", "replace", NULL))
            return false;
    } else if (!set_ntp(false) || !set_ntp(true))
        return false;
    while (wall_time() - start < 15) {
        double last = clock_time();
        if ((last >= 0 && last >= floor(start)) || (last < 0 && property_true(&TIMEDATE, "NTPSynchronized")))
            return true;
        usleep(500000);
    }
    log_("ntp-sync: not synchronized");
    return false;
}

/* Mouse and keyboard --------------------------------------------------------- */

typedef struct {
    long speed, accel, swap, delay, rate, seq;
} Input;

static const Input INPUT_DEFAULTS = { 10, 1, 0, 1, 31, 0 };
static const Input INPUT_UNSET = { -1, -1, -1, -1, -1, 0 }; /* -1: it stays as it is */

/* The Scrolling page. The scrolling direction of each kind of device: 1
 * reversed, 0 not, -1 not set (it stays as it is). And whether a touchpad's
 * taps click: 1, 0, or -1 not set (they do). */
typedef struct {
    long touchpad, mouse, tap;
} Scroll;

static const Scroll SCROLL_UNSET = { -1, -1, -1 };

static long *input_field(Input *v, const char *name)
{
    if (!strcmp(name, "speed")) return &v->speed;
    if (!strcmp(name, "accel")) return &v->accel;
    if (!strcmp(name, "swap")) return &v->swap;
    if (!strcmp(name, "delay")) return &v->delay;
    if (!strcmp(name, "rate")) return &v->rate;
    if (!strcmp(name, "seq")) return &v->seq;
    return NULL;
}

static bool digits(const char *text)
{
    return *text && strspn(text, "0123456789") == strlen(text);
}

/* NAME=VALUE arguments, the rest unset; false if one is wrong. The keyboard's
 * delay and rate go together, as xset takes them. */
static bool input_values(char **arguments, int count, Input *values)
{
    *values = INPUT_UNSET;
    for (int i = 0; i < count; i++) {
        char *eq = strchr(arguments[i], '=');
        char *name = eq ? g_strndup(arguments[i], eq - arguments[i]) : g_strdup(arguments[i]);
        long *field = input_field(values, name);
        g_free(name);
        const char *value = eq ? eq + 1 : "";
        if (!field || !digits(value))
            return false;
        *field = strtol(value, NULL, 10);
    }
    return (values->delay < 0) == (values->rate < 0);
}

/* touchpad=0|1, mouse=0|1 and tap=0|1, one or more; false if one is wrong. */
static bool scroll_values(char **arguments, int count, Scroll *values)
{
    *values = SCROLL_UNSET;
    for (int i = 0; i < count; i++) {
        const char *a = arguments[i];
        long *field = g_str_has_prefix(a, "touchpad=") ? &values->touchpad
                    : g_str_has_prefix(a, "mouse=")    ? &values->mouse
                    : g_str_has_prefix(a, "tap=")      ? &values->tap : NULL;
        const char *value = field ? strchr(a, '=') + 1 : "";
        if (strcmp(value, "0") && strcmp(value, "1"))
            return false;
        *field = *value - '0';
    }
    return count > 0;
}

static long clamp(long value, long low, long high)
{
    return value < low ? low : value > high ? high : value;
}

/* Windows' pointer speed (1 to 20, 10 normal) as libinput's (-1 to 1, 0 normal). */
static double pointer_speed(long speed)
{
    return fmax(-1.0, fmin(1.0, (clamp(speed, 1, 20) - 10) / 10.0));
}

/* The other way round, for libinput's TEXT: LAST, what Windows had set, where it
 * is that. Otherwise the nearest step of the slider of XP and Windows 7, which
 * has 1 and the even ones: Cancel sets the slider's step, not the speed that it read. */
static long windows_speed(const char *text, long last)
{
    double speed = g_ascii_strtod(text, NULL);
    if (fabs(speed - pointer_speed(last)) < 0.05)
        return clamp(last, 1, 20);
    return speed < -0.85 ? 1 : clamp(2 * lround(speed * 5 + 5), 2, 20);
}

/* Windows' keyboard delay (0 to 3) and rate (0 to 31) as milliseconds and repeats a second. */
static void repeat(const Input *v, long *delay, long *rate)
{
    *delay = 250 * (clamp(v->delay, 0, 3) + 1);
    *rate = (long)nearbyint(2.5 + clamp(v->rate, 0, 31) * 27.5 / 31);
}

/* "libinput NAME (NUMBER):\tVALUES" of xinput list-props: NAME, and VALUES split at ", ". */
static bool libinput_property(const char *line, char **name, char ***values)
{
    while (g_ascii_isspace(*line))
        line++;
    if (!g_str_has_prefix(line, "libinput "))
        return false;
    const char *open = strchr(line, '(');
    if (!open || open - line < 10 || open[-1] != ' ')
        return false;
    const char *p = open + 1;
    if (!g_ascii_isdigit(*p))
        return false;
    while (g_ascii_isdigit(*p))
        p++;
    if (p[0] != ')' || p[1] != ':')
        return false;
    p += 2;
    while (g_ascii_isspace(*p))
        p++;
    *name = g_strndup(line, open - 1 - line);
    *values = g_strsplit(p, ", ", -1);
    return true;
}

/* The numbers of the X server's input devices, or NULL. */
static char **x_devices(void)
{
    char *out, *err, **devices = NULL;
    if (capture_v(&out, &err, "xinput", "list", "--id-only", NULL) < 0)
        log_("xinput: %s", err ? err : "");
    else
        devices = g_strsplit_set(g_strstrip(out ? out : g_strdup("")), " \t\n", -1);
    g_free(out);
    g_free(err);
    return devices;
}

/* DEVICE's libinput properties: name -> values. */
static GHashTable *x_properties(const char *device)
{
    char *props;
    capture_v(&props, NULL, "xinput", "list-props", device, NULL);
    GHashTable *found = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_strfreev);
    char **lines = g_strsplit(props ? props : "", "\n", -1);
    g_free(props);
    for (char **l = lines; *l; l++) {
        char *name, **values;
        if (libinput_property(*l, &name, &values))
            g_hash_table_replace(found, name, values);
    }
    g_strfreev(lines);
    return found;
}

static bool last_input(Input *v, Scroll *scroll);

#define NATURAL "libinput Natural Scrolling Enabled"
#define TAPPING "libinput Tapping Enabled"

/* The value of SCROLL for the device with these properties; NULL for one that does not scroll. */
static long *scroll_field(GHashTable *properties, Scroll *scroll)
{
    if (!g_hash_table_contains(properties, NATURAL))
        return NULL;
    return g_hash_table_contains(properties, TAPPING) ? &scroll->touchpad : &scroll->mouse;
}

/* libinput's properties of each pointer (xinput) and the autorepeat (xset);
 * V or SCROLL may be NULL. LAST is the speed that Windows had before V, 0 to
 * set V's in any case. */
static bool x_input(const Input *v, const Scroll *scroll, long last)
{
    if (!g_getenv("DISPLAY") || !*g_getenv("DISPLAY"))
        return false;
    char **devices = x_devices();
    bool ok = devices != NULL;
    for (char **d = devices; d && *d; d++) {
        if (!**d)
            continue;
        GHashTable *found = x_properties(*d);
        GPtrArray *changes = g_ptr_array_new_with_free_func((GDestroyNotify)g_strfreev);
        /* A tablet (absolute) has no speed but buttons; a keyboard has neither. */
        char **now = v && v->speed >= 0 ? g_hash_table_lookup(found, "libinput Accel Speed") : NULL;
        /* One between two of Windows' speeds stays while Windows shows it as V's. */
        if (now && (!last || windows_speed(now[0], last) != v->speed)) {
            char speed[32];
            snprintf(speed, sizeof(speed), "%.2f", pointer_speed(v->speed));
            g_ptr_array_add(changes, strv_new("libinput Accel Speed", speed, NULL));
        }
        char **profile = v && v->accel >= 0 ? g_hash_table_lookup(found, "libinput Accel Profile Enabled") : NULL;
        if (profile && g_strv_length(profile) >= 2) {
            /* adaptive, flat (and custom on newer libinput) */
            char **change = strv_new("libinput Accel Profile Enabled", v->accel ? "1" : "0", v->accel ? "0" : "1",
                                     NULL);
            for (guint i = 2; i < g_strv_length(profile); i++)
                strv_append(&change, "0");
            g_ptr_array_add(changes, change);
        }
        if (v && v->swap >= 0 && g_hash_table_contains(found, "libinput Left Handed Enabled"))
            g_ptr_array_add(changes, strv_new("libinput Left Handed Enabled", v->swap ? "1" : "0", NULL));
        Scroll wanted = scroll ? *scroll : SCROLL_UNSET;
        const long *natural = scroll_field(found, &wanted);
        if (natural && *natural >= 0)
            g_ptr_array_add(changes, strv_new(NATURAL, *natural ? "1" : "0", NULL));
        /* Not set, they are turned on at logon and for a device connected since (both V and SCROLL). */
        if (scroll && (v || scroll->tap >= 0) && g_hash_table_contains(found, TAPPING))
            g_ptr_array_add(changes, strv_new(TAPPING, scroll->tap ? "1" : "0", NULL));
        for (guint i = 0; i < changes->len; i++) {
            char **change = changes->pdata[i];
            char **argv = strv_new("xinput", "set-prop", *d, NULL);
            strv_extend(&argv, change);
            char *problem;
            if (capture(argv, NULL, &problem)) {
                log_("xinput %s %s: %s", *d, change[0], problem ? g_strstrip(problem) : "");
                ok = false;
            }
            g_free(problem);
            g_strfreev(argv);
        }
        g_ptr_array_free(changes, TRUE);
        g_hash_table_destroy(found);
    }
    g_strfreev(devices);
    if (!v || v->delay < 0)
        return ok;
    long delay, rate;
    repeat(v, &delay, &rate);
    char delay_text[16], rate_text[16];
    snprintf(delay_text, sizeof(delay_text), "%ld", delay);
    snprintf(rate_text, sizeof(rate_text), "%ld", rate);
    char **xset = strv_new("xset", "r", "rate", delay_text, rate_text, NULL);
    if (run_command(xset, NULL, NULL, false, 10))
        ok = false;
    g_strfreev(xset);
    return ok;
}

/* FIELD is what every device has so far: -1 none yet, -2 they differ. */
static void same(long *field, long value)
{
    *field = *field == -1 || *field == value ? value : -2;
}

/* What the X server's devices have; -1 for a kind that is not there. And the
 * pointers' speed, precision and swap in POINTER, below 0 without one answer. */
static Scroll x_scroll(Input *pointer)
{
    Input last;
    Scroll unused;
    last_input(&last, &unused);
    Scroll now = SCROLL_UNSET;
    char **devices = x_devices();
    for (char **d = devices; d && *d; d++) {
        if (!**d)
            continue;
        GHashTable *found = x_properties(*d);
        long *field = scroll_field(found, &now);
        /* Several of a kind: reversed when all are. */
        if (field && *field)
            *field = !g_strcmp0(((char **)g_hash_table_lookup(found, NATURAL))[0], "1");
        char **tapping = g_hash_table_lookup(found, TAPPING);
        if (tapping && now.tap)
            now.tap = !g_strcmp0(tapping[0], "1");
        char **speed = g_hash_table_lookup(found, "libinput Accel Speed");
        char **profile = g_hash_table_lookup(found, "libinput Accel Profile Enabled");
        char **left = g_hash_table_lookup(found, "libinput Left Handed Enabled");
        if (speed)
            same(&pointer->speed, windows_speed(speed[0], last.speed));
        if (profile && g_strv_length(profile) >= 2) /* neither: custom, which Windows does not have */
            same(&pointer->accel, !strcmp(profile[0], "1") ? 1 : !strcmp(profile[1], "1") ? 0 : -2);
        if (left)
            same(&pointer->swap, !strcmp(left[0], "1"));
        g_hash_table_destroy(found);
    }
    g_strfreev(devices);
    return now;
}

/* labwc's rc.xml: a small element tree (GMarkup), enough to change some
 * elements and write it again; comments stay. */
typedef struct Node Node;
struct Node {
    char *tag;             /* NULL for text or a comment */
    char *text;            /* text, or a comment's whole markup */
    bool comment;
    char **names, **values;
    GPtrArray *children;   /* Node * */
    Node *parent;
};

static Node *node_new(const char *tag, Node *parent)
{
    Node *n = g_new0(Node, 1);
    n->tag = g_strdup(tag);
    n->children = g_ptr_array_new();
    n->parent = parent;
    if (parent)
        g_ptr_array_add(parent->children, n);
    return n;
}

static void node_free(Node *n)
{
    for (guint i = 0; i < n->children->len; i++)
        node_free(n->children->pdata[i]);
    g_ptr_array_free(n->children, TRUE);
    g_free(n->tag);
    g_free(n->text);
    g_strfreev(n->names);
    g_strfreev(n->values);
    g_free(n);
}

static void start_element(GMarkupParseContext *context, const char *tag, const char **names, const char **values,
                          gpointer data, GError **error)
{
    Node **current = data;
    Node *n = node_new(tag, *current);
    n->names = g_strdupv((char **)names);
    n->values = g_strdupv((char **)values);
    *current = n;
}

static void end_element(GMarkupParseContext *context, const char *tag, gpointer data, GError **error)
{
    Node **current = data;
    if ((*current)->parent)
        *current = (*current)->parent;
}

static void text(GMarkupParseContext *context, const char *text, gsize length, gpointer data, GError **error)
{
    Node **current = data;
    Node *n = node_new(NULL, *current);
    n->text = g_strndup(text, length);
}

static void passthrough(GMarkupParseContext *context, const char *text, gsize length, gpointer data,
                        GError **error)
{
    Node **current = data;
    if (length < 4 || strncmp(text, "<!--", 4))
        return; /* the declaration and the like: not written again, as ElementTree */
    Node *n = node_new(NULL, *current);
    n->text = g_strndup(text, length);
    n->comment = true;
}

static Node *xml_parse(const char *path, char **problem)
{
    char *data;
    GError *error = NULL;
    if (!g_file_get_contents(path, &data, NULL, &error)) {
        *problem = g_strdup(error->message);
        g_error_free(error);
        return NULL;
    }
    Node *document = node_new(NULL, NULL), *current = document;
    GMarkupParser parser = { start_element, end_element, text, passthrough, NULL };
    GMarkupParseContext *context = g_markup_parse_context_new(&parser, 0, &current, NULL);
    bool ok = g_markup_parse_context_parse(context, data, -1, &error) && g_markup_parse_context_end_parse(context, &error);
    g_markup_parse_context_free(context);
    g_free(data);
    Node *root = NULL;
    for (guint i = 0; ok && i < document->children->len && !root; i++)
        if (((Node *)document->children->pdata[i])->tag)
            root = document->children->pdata[i];
    if (!ok || !root) {
        *problem = g_strdup(error ? error->message : "no root element");
        if (error)
            g_error_free(error);
        node_free(document);
        return NULL;
    }
    return document;
}

static void xml_write(GString *out, Node *n)
{
    if (!n->tag) {
        if (n->comment)
            g_string_append(out, n->text);
        else {
            char *escaped = g_markup_escape_text(n->text, -1);
            g_string_append(out, escaped);
            g_free(escaped);
        }
        return;
    }
    g_string_append_printf(out, "<%s", n->tag);
    for (int i = 0; n->names && n->names[i]; i++) {
        char *escaped = g_markup_escape_text(n->values[i], -1);
        g_string_append_printf(out, " %s=\"%s\"", n->names[i], escaped);
        g_free(escaped);
    }
    if (!n->children->len) {
        g_string_append(out, " />");
        return;
    }
    g_string_append_c(out, '>');
    for (guint i = 0; i < n->children->len; i++)
        xml_write(out, n->children->pdata[i]);
    g_string_append_printf(out, "</%s>", n->tag);
}

/* The first child TAG of PARENT with the attribute NAME=VALUE (NAME NULL: any), or NULL. */
static Node *find_child(Node *parent, const char *tag, const char *name, const char *value)
{
    for (guint i = 0; i < parent->children->len; i++) {
        Node *n = parent->children->pdata[i];
        if (!n->tag || strcmp(n->tag, tag))
            continue;
        if (!name)
            return n;
        for (int k = 0; n->names && n->names[k]; k++)
            if (!strcmp(n->names[k], name) && !strcmp(n->values[k], value))
                return n;
    }
    return NULL;
}

/* The same, made when there is none. */
static Node *child(Node *parent, const char *tag, const char *name, const char *value)
{
    Node *n = find_child(parent, tag, name, value);
    if (n)
        return n;
    n = node_new(tag, parent);
    if (name) {
        n->names = strv_new(name, NULL);
        n->values = strv_new(value, NULL);
    } else {
        n->names = g_new0(char *, 1);
        n->values = g_new0(char *, 1);
    }
    return n;
}

static void set_text(Node *n, const char *value)
{
    for (guint i = 0; i < n->children->len; i++)
        node_free(n->children->pdata[i]);
    g_ptr_array_set_size(n->children, 0);
    Node *t = node_new(NULL, n);
    t->text = g_strdup(value);
}

/* The text of PARENT's child TAG, or NULL. */
static const char *child_text(Node *parent, const char *tag)
{
    Node *n = parent ? find_child(parent, tag, NULL, NULL) : NULL;
    return n && n->children->len ? ((Node *)n->children->pdata[0])->text : NULL;
}

static void hangup_labwc(void)
{
    const char *pid = g_getenv("LABWC_PID");
    if (pid && digits(pid))
        kill(atoi(pid), SIGHUP);
}

/* rc.xml's document and its root element, or NULL. */
static Node *labwc_config(const char *rc, Node **root)
{
    char *problem = NULL;
    Node *document = xml_parse(rc, &problem);
    if (!document) {
        log_("%s: %s", rc, problem);
        g_free(problem);
        return NULL;
    }
    *root = NULL;
    for (guint i = 0; i < document->children->len && !*root; i++)
        if (((Node *)document->children->pdata[i])->tag)
            *root = document->children->pdata[i];
    return document;
}

/* labwc's names for a kind of device. */
#define LABWC_TOUCHPAD "touchpad"
#define LABWC_MOUSE "non-touch"

/* labwc's rc.xml: <keyboard>'s repeat and <libinput>'s devices; then SIGHUP.
 * V or SCROLL may be NULL. */
static bool labwc_input(const Input *v, const Scroll *scroll, const char *rc)
{
    Node *root, *document = labwc_config(rc, &root);
    if (!document)
        return false;
    Node *libinput = child(root, "libinput", NULL, NULL);
    char number[32];
    if (v && v->delay >= 0) {
        long delay, rate;
        repeat(v, &delay, &rate);
        Node *keyboard = child(root, "keyboard", NULL, NULL);
        snprintf(number, sizeof(number), "%ld", rate);
        set_text(child(keyboard, "repeatRate", NULL, NULL), number);
        snprintf(number, sizeof(number), "%ld", delay);
        set_text(child(keyboard, "repeatDelay", NULL, NULL), number);
    }
    if (v && v->speed >= 0) {
        snprintf(number, sizeof(number), "%.2f", pointer_speed(v->speed));
        set_text(child(child(libinput, "device", "category", "default"), "pointerSpeed", NULL, NULL), number);
    }
    if (v && v->accel >= 0)
        set_text(child(child(libinput, "device", "category", "default"), "accelProfile", NULL, NULL),
                 v->accel ? "adaptive" : "flat");
    if (v && v->swap >= 0)
        set_text(child(child(libinput, "device", "category", "default"), "leftHanded", NULL, NULL),
                 v->swap ? "yes" : "no");
    /* "no" is written too: labwc leaves what is not there as it was. */
    if (scroll && scroll->touchpad >= 0)
        set_text(child(child(libinput, "device", "category", LABWC_TOUCHPAD), "naturalScroll", NULL, NULL),
                 scroll->touchpad ? "yes" : "no");
    if (scroll && scroll->mouse >= 0)
        set_text(child(child(libinput, "device", "category", LABWC_MOUSE), "naturalScroll", NULL, NULL),
                 scroll->mouse ? "yes" : "no");
    if (scroll && scroll->tap >= 0)
        set_text(child(child(libinput, "device", "category", LABWC_TOUCHPAD), "tap", NULL, NULL),
                 scroll->tap ? "yes" : "no");
    /* A device takes one category only, not the default's settings with it. */
    static const char *const categories[] = { LABWC_TOUCHPAD, LABWC_MOUSE };
    static const char *const common[] = { "pointerSpeed", "accelProfile", "leftHanded" };
    Node *all = find_child(libinput, "device", "category", "default");
    for (size_t i = 0; i < G_N_ELEMENTS(categories); i++) {
        Node *device = find_child(libinput, "device", "category", categories[i]);
        for (size_t k = 0; device && k < G_N_ELEMENTS(common); k++) {
            const char *value = child_text(all, common[k]);
            if (value)
                set_text(child(device, common[k], NULL, NULL), value);
        }
    }
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < document->children->len; i++) {
        Node *n = document->children->pdata[i];
        if (n->tag || n->comment)
            xml_write(out, n);
    }
    node_free(document);
    bool ok = write_atomic(rc, out->str, NULL);
    g_string_free(out, TRUE);
    if (!ok)
        log_("%s: %s", rc, strerror(errno));
    hangup_labwc();
    return ok;
}

/* Whether udev has an input device with PROPERTY (ID_INPUT_TOUCHPAD). */
static bool udev_input(const char *property)
{
    const char *data = g_getenv("WIN4WINE_UDEV_DATA"); /* (tests) */
    if (!data || !*data)
        data = "/run/udev/data";
    char *wanted = g_strdup_printf("\nE:%s=1\n", property);
    GDir *dir = g_dir_open(data, 0, NULL);
    const char *name;
    bool found = false;
    while (dir && !found && (name = g_dir_read_name(dir))) {
        if (!g_str_has_prefix(name, "c13:")) /* the input devices' major number */
            continue;
        char *path = g_build_filename(data, name, NULL), *text = NULL;
        found = g_file_get_contents(path, &text, NULL, NULL) && strstr(text, wanted);
        g_free(text);
        g_free(path);
    }
    if (dir)
        g_dir_close(dir);
    g_free(wanted);
    return found;
}

/* The same as x_scroll(), from labwc's rc.xml and udev: labwc does not tell its devices. */
static Scroll labwc_scroll(const char *rc)
{
    Scroll now = SCROLL_UNSET;
    Node *root, *document = labwc_config(rc, &root);
    Node *libinput = document ? find_child(root, "libinput", NULL, NULL) : NULL;
    if (udev_input("ID_INPUT_TOUCHPAD")) {
        Node *touchpad = libinput ? find_child(libinput, "device", "category", LABWC_TOUCHPAD) : NULL;
        now.touchpad = !g_strcmp0(child_text(touchpad, "naturalScroll"), "yes");
        now.tap = g_strcmp0(child_text(touchpad, "tap"), "no") != 0; /* labwc's default is yes */
    }
    if (udev_input("ID_INPUT_MOUSE"))
        now.mouse = libinput && !g_strcmp0(child_text(find_child(libinput, "device", "category", LABWC_MOUSE),
                                                      "naturalScroll"), "yes");
    if (document)
        node_free(document);
    return now;
}

/* What scroll-status says. */
static bool scroll_status(const char *path)
{
    const char *rc = g_getenv("WIN4WINE_LABWC_RC");
    Input pointer = INPUT_UNSET;
    Scroll now = rc && *rc ? labwc_scroll(rc) : x_scroll(&pointer);
    static const char *const words[] = { "none", "0", "1" };
    GString *out = g_string_new(NULL);
    g_string_printf(out, "touchpad=%s\nmouse=%s\ntap=%s\n", words[now.touchpad + 1], words[now.mouse + 1],
                    words[now.tap + 1]);
    const long values[] = { pointer.speed, pointer.accel, pointer.swap };
    static const char *const names[] = { "speed", "accel", "swap" };
    for (size_t i = 0; i < G_N_ELEMENTS(values); i++)
        if (values[i] < 0)
            g_string_append_printf(out, "%s=none\n", names[i]);
        else
            g_string_append_printf(out, "%s=%ld\n", names[i], values[i]);
    char *text = g_string_free(out, FALSE);
    GError *error = NULL;
    bool ok = g_file_set_contents(path, text, -1, &error);
    if (!ok) {
        log_("scroll-status: %s", error->message);
        g_error_free(error);
    }
    g_free(text);
    return ok;
}

/* A file of this program's in the user's runtime directory; its end is SUFFIX. */
static char *input_file(const char *suffix)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    return g_strdup_printf("%s/win4wine-input-%u.%s", runtime && *runtime ? runtime : "/tmp", getuid(), suffix);
}

/* What was applied last, for input-again; false when nothing was. */
static bool last_input(Input *v, Scroll *scroll)
{
    char *path = input_file("last"), *text = NULL;
    *v = INPUT_DEFAULTS;
    *scroll = SCROLL_UNSET;
    bool ok = g_file_get_contents(path, &text, NULL, NULL) &&
              sscanf(text, "speed=%ld accel=%ld swap=%ld delay=%ld rate=%ld touchpad=%ld mouse=%ld tap=%ld",
                     &v->speed, &v->accel, &v->swap, &v->delay, &v->rate, &scroll->touchpad, &scroll->mouse,
                     &scroll->tap) >= 7; /* (7: from before tap) */
    g_free(text);
    g_free(path);
    return ok;
}

/* V and SCROLL together are everything (at logon); one alone (the other NULL)
 * changes what is there, V only what is set in it. */
static void note_input(const Input *v, const Scroll *scroll)
{
    Input all;
    Scroll both;
    bool known = last_input(&all, &both);
    if (!v || !scroll) {
        if (!known)
            both = SCROLL_UNSET;
        if (scroll && scroll->touchpad >= 0)
            both.touchpad = scroll->touchpad;
        if (scroll && scroll->mouse >= 0)
            both.mouse = scroll->mouse;
        if (scroll && scroll->tap >= 0)
            both.tap = scroll->tap;
    } else
        both = *scroll;
    if (v && v->speed >= 0)
        all.speed = v->speed;
    if (v && v->accel >= 0)
        all.accel = v->accel;
    if (v && v->swap >= 0)
        all.swap = v->swap;
    if (v && v->delay >= 0) {
        all.delay = v->delay;
        all.rate = v->rate;
    }
    char *path = input_file("last");
    char *text = g_strdup_printf("speed=%ld accel=%ld swap=%ld delay=%ld rate=%ld touchpad=%ld mouse=%ld tap=%ld\n",
                                 all.speed, all.accel, all.swap, all.delay, all.rate, both.touchpad, both.mouse,
                                 both.tap);
    if (!write_atomic(path, text, NULL))
        log_("%s: %s", path, strerror(errno));
    g_free(text);
    g_free(path);
}

/* Apply VALUES, without those that are older (seq, from Wine) than what was
 * applied last: Wine starts this in the background for each change. And SCROLL;
 * either may be NULL, and both are to apply the last ones again. */
static bool set_input(const Input *v, const Scroll *scroll)
{
    char *path = input_file("lock");
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    g_free(path);
    if (fd < 0) {
        log_("input: %s", strerror(errno));
        return false;
    }
    flock(fd, LOCK_EX);
    char last[96] = "";
    ssize_t n = pread(fd, last, sizeof(last) - 1, 0);
    last[n > 0 ? n : 0] = 0;
    long applied[4] = { 0 }; /* the seq of the last speed, accel, swap, and delay and rate */
    (void)!sscanf(last, "%ld %ld %ld %ld", &applied[0], &applied[1], &applied[2], &applied[3]);
    Input newer;
    if (v && v->seq) {
        newer = *v;
        long *fields[] = { &newer.speed, &newer.accel, &newer.swap, &newer.delay };
        for (size_t i = 0; i < G_N_ELEMENTS(fields); i++)
            if (*fields[i] >= 0 && applied[i] >= v->seq)
                *fields[i] = -1;
            else if (*fields[i] >= 0)
                applied[i] = v->seq;
        v = &newer;
        if (v->speed < 0 && v->accel < 0 && v->swap < 0 && v->delay < 0 && !scroll) {
            close(fd);
            return true;
        }
    }
    Input last_values;
    Scroll last_scroll;
    long before = v && v->seq && last_input(&last_values, &last_scroll) ? last_values.speed : 0;
    if (v || scroll)
        note_input(v, scroll);
    else if (last_input(&last_values, &last_scroll)) {
        v = &last_values;
        scroll = &last_scroll;
    } else {
        close(fd);
        return true;
    }
    const char *rc = g_getenv("WIN4WINE_LABWC_RC");
    bool ok = rc && *rc ? labwc_input(v, scroll, rc) : x_input(v, scroll, before);
    if (v && v->seq) {
        char text[96];
        int length = snprintf(text, sizeof(text), "%ld %ld %ld %ld", applied[0], applied[1], applied[2], applied[3]);
        if (ftruncate(fd, 0) == 0)
            (void)!pwrite(fd, text, length, 0);
    }
    close(fd);
    return ok;
}

/* Python's int() of a string: spaces around, a sign, digits. */
static bool parse_long(const char *text, long *out)
{
    char *copy = g_strstrip(g_strdup(text)), *end;
    const char *p = copy + (*copy == '+' || *copy == '-');
    bool ok = digits(p);
    if (ok)
        *out = strtol(copy, &end, 10);
    g_free(copy);
    return ok;
}

/* The values from the prefix's registry, as Windows keeps them (Control Panel\Mouse,
 * Keyboard), and the Scrolling page's. */
static Input prefix_input(const char *prefix, Scroll *scroll)
{
    char *hive = g_build_filename(prefix, "user.reg", NULL);
    GPtrArray *own = reg_read(hive, "Software\\win4wine\\Input", false);
    const RegValue *touchpad = reg_find(own, "Software\\win4wine\\Input", "NaturalScrollTouchpad");
    const RegValue *mouse = reg_find(own, "Software\\win4wine\\Input", "NaturalScrollMouse");
    scroll->touchpad = touchpad && touchpad->type == REG_DWORD_V ? touchpad->dword != 0 : -1;
    scroll->mouse = mouse && mouse->type == REG_DWORD_V ? mouse->dword != 0 : -1;
    const RegValue *tap = reg_find(own, "Software\\win4wine\\Input", "TapToClick");
    scroll->tap = tap && tap->type == REG_DWORD_V ? tap->dword != 0 : -1;
    reg_keys_free(own);
    GPtrArray *keys = reg_read(hive, "Control Panel", true);
    g_free(hive);
    Input v = { 0 };
    long mouse_speed;
    const void *table[][4] = {
        { "Control Panel\\Mouse", "MouseSensitivity", (void *)10, &v.speed },
        { "Control Panel\\Mouse", "MouseSpeed", (void *)1, &mouse_speed },
        { "Control Panel\\Mouse", "SwapMouseButtons", (void *)0, &v.swap },
        { "Control Panel\\Keyboard", "KeyboardDelay", (void *)1, &v.delay },
        { "Control Panel\\Keyboard", "KeyboardSpeed", (void *)31, &v.rate },
    };
    for (int i = 0; i < 5; i++) {
        const RegValue *value = reg_find(keys, table[i][0], table[i][1]);
        long *out = (long *)table[i][3];
        *out = (long)(intptr_t)table[i][2];
        if (value && value->type == REG_STRING_V && !parse_long(value->string, out))
            *out = (long)(intptr_t)table[i][2];
    }
    reg_keys_free(keys);
    v.accel = mouse_speed ? 1 : 0;
    v.swap = v.swap ? 1 : 0;
    v.seq = 0;
    return v;
}

/* Display ---------------------------------------------------------------------- */

static char *displays_file(void)
{
    const char *state = g_getenv("XDG_STATE_HOME");
    return state && *state ? g_build_filename(state, "win4wine/displays.json", NULL)
                           : g_build_filename(g_get_home_dir(), ".local/state/win4wine/displays.json", NULL);
}

typedef struct {
    char *name;
    bool primary;
    char *position;        /* "X,Y", or NULL when off */
    GHashTable *modes;     /* set */
    bool active;
    char *mode, *rate;
    char *rotation;        /* xrandr's --rotate: normal, left, inverted or right */
} Output;

static void output_free(Output *o)
{
    g_free(o->name);
    g_free(o->position);
    g_hash_table_destroy(o->modes);
    g_free(o->mode);
    g_free(o->rate);
    g_free(o->rotation);
    g_free(o);
}

static bool mode_word(const char *word)
{
    /* \d+x\d+i? */
    const char *p = word;
    if (!g_ascii_isdigit(*p))
        return false;
    while (g_ascii_isdigit(*p))
        p++;
    if (*p++ != 'x' || !g_ascii_isdigit(*p))
        return false;
    while (g_ascii_isdigit(*p))
        p++;
    if (*p == 'i')
        p++;
    return !*p;
}

/* "NAME connected[ primary][ WxH+X+Y]...": the output, or NULL. */
static Output *connected(const char *line)
{
    size_t n = strcspn(line, " \t");
    if (!n || strncmp(line + n, " connected", 10))
        return NULL;
    Output *o = g_new0(Output, 1);
    o->name = g_strndup(line, n);
    o->modes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    const char *p = line + n + 10;
    if (g_str_has_prefix(p, " primary")) {
        o->primary = true;
        p += 8;
    }
    int w, h, x, y, used = 0;
    if (*p == ' ' && sscanf(p + 1, "%dx%d+%d+%d%n", &w, &h, &x, &y, &used) == 4 && used && w >= 0 && h >= 0 &&
        g_ascii_isdigit(p[1])) {
        o->position = g_strdup_printf("%d,%d", x, y);
        p += 1 + used;
    }
    /* The rotation follows the place, when it is not "normal" (a reflection, which Windows does not have, after it). */
    static const char *const rotations[] = { "left", "inverted", "right" };
    o->rotation = g_strdup("normal");
    for (int i = 0; o->position && i < 3; i++) {
        size_t length = strlen(rotations[i]);
        if (*p == ' ' && !strncmp(p + 1, rotations[i], length) && (!p[1 + length] || p[1 + length] == ' ')) {
            g_free(o->rotation);
            o->rotation = g_strdup(rotations[i]);
        }
    }
    return o;
}

/* The X server's connected outputs (xrandr); PROBE asks the server to probe them first. NULL when xrandr fails to run. */
static GPtrArray *x_outputs(bool probe)
{
    char *out, *err;
    int status = probe ? capture_v(&out, &err, "xrandr", NULL) : capture_v(&out, &err, "xrandr", "--current", NULL);
    if (status < 0) {
        log_("xrandr: %s", err ? err : "");
        g_free(err);
        return NULL;
    }
    g_free(err);
    GPtrArray *outputs = g_ptr_array_new_with_free_func((GDestroyNotify)output_free);
    Output *current = NULL;
    char **lines = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    for (char **l = lines; *l; l++) {
        if ((*l)[0] != ' ') {
            current = connected(*l);
            if (current)
                g_ptr_array_add(outputs, current);
            continue;
        }
        char **fields = g_strsplit_set(g_strstrip(*l), " \t", -1);
        GPtrArray *words = g_ptr_array_new();
        for (char **f = fields; *f; f++)
            if (**f)
                g_ptr_array_add(words, *f);
        if (current && words->len && mode_word(words->pdata[0])) {
            g_hash_table_add(current->modes, g_strdup(words->pdata[0]));
            for (guint i = 1; i < words->len; i++) {
                char *rate = words->pdata[i];
                if (strchr(rate, '*') && current->position) {
                    g_free(current->mode);
                    g_free(current->rate);
                    current->active = true;
                    current->mode = g_strdup(words->pdata[0]);
                    char *trimmed = g_strdup(rate);
                    char *start = trimmed + strspn(trimmed, "*+");
                    size_t length = strlen(start);
                    while (length && strchr("*+", start[length - 1]))
                        length--;
                    current->rate = g_strndup(start, length);
                    g_free(trimmed);
                }
            }
        }
        g_ptr_array_free(words, TRUE);
        g_strfreev(fields);
    }
    g_strfreev(lines);
    return outputs;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp((*(Output *const *)a)->name, (*(Output *const *)b)->name);
}

static const char *json_string_or(const Json *object, const char *key, const char *fallback)
{
    Json *v = object ? json_get(object, key) : NULL;
    return v && v->type == J_STRING ? v->string : fallback;
}

static bool rotation_word(const char *word)
{
    return !strcmp(word, "normal") || !strcmp(word, "left") || !strcmp(word, "inverted") || !strcmp(word, "right");
}

/* An output as displays.json keeps it. */
static Output *recorded(const char *name, const Json *mode)
{
    Json *m = json_get(mode, "mode");
    if (mode->type != J_OBJECT || !m || m->type != J_STRING)
        return NULL;
    Output *o = g_new0(Output, 1);
    o->name = g_strdup(name);
    o->modes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    o->active = true;
    o->mode = g_strdup(m->string);
    o->rate = g_strdup(json_string_or(mode, "rate", ""));
    o->position = g_strdup(json_string_or(mode, "position", "0,0"));
    o->primary = json_truthy(mode, "primary", false);
    const char *rotation = json_string_or(mode, "rotation", "normal");
    o->rotation = g_strdup(rotation_word(rotation) ? rotation : "normal");
    return o;
}

/* Write outputs as recorded() reads them. */
static bool write_records(const char *path, const GPtrArray *records)
{
    GString *text = g_string_new("{\n"), *shown = g_string_new("{");
    for (guint i = 0; i < records->len; i++) {
        Output *o = records->pdata[i];
        g_string_append(text, "  ");
        json_quote(text, o->name);
        g_string_append(text, ": {\n    \"mode\": ");
        json_quote(text, o->mode);
        g_string_append(text, ",\n    \"position\": ");
        json_quote(text, o->position);
        g_string_append_printf(text, ",\n    \"primary\": %s,\n    \"rate\": ", o->primary ? "true" : "false");
        json_quote(text, o->rate);
        g_string_append(text, ",\n    \"rotation\": ");
        json_quote(text, o->rotation);
        g_string_append_printf(text, "\n  }%s\n", i + 1 < records->len ? "," : "");
        g_string_append_printf(shown, "%s'%s': {'mode': '%s', 'rate': '%s', 'position': '%s', "
                               "'primary': %s, 'rotation': '%s'}", i ? ", " : "", o->name, o->mode, o->rate,
                               o->position, o->primary ? "True" : "False", o->rotation);
    }
    g_string_append(text, "}\n");
    g_string_append_c(shown, '}');
    char *temporary = g_strconcat(path, ".tmp", NULL);
    bool ok = write_atomic(path, text->str, temporary);
    g_free(temporary);
    if (ok)
        log_("display: %s", shown->str);
    g_string_free(text, TRUE);
    g_string_free(shown, TRUE);
    return ok;
}

/* Record the outputs as Wine has just set them, for the next logon; with
 * LOGOFF, at a log off, only the rotations the outputs have now (from Linux:
 * XP, Windows 2000 and ReactOS have no setting for it), and the whole mode of
 * a turned output that was not recorded. A mode that a program set for itself
 * and did not keep is not recorded then, as Windows starts with the kept one.
 *
 * The outputs that are not connected keep their records, as Windows keeps
 * a monitor's settings until it is there again. */
static bool save_display(bool logoff)
{
    if (g_getenv("WIN4WINE_LABWC_RC") && *g_getenv("WIN4WINE_LABWC_RC")) {
        log_("display: not recorded on Wayland");
        return false;
    }
    char *path = displays_file();
    char *directory = g_path_get_dirname(path);
    g_mkdir_with_parents(directory, 0755);
    char *lock_path = g_build_filename(directory, "displays.lock", NULL);
    int lock = open(lock_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    g_free(lock_path);
    if (lock >= 0)
        flock(lock, LOCK_EX);
    bool ok = false;
    GPtrArray *outputs = x_outputs(false);
    if (outputs) {
        GPtrArray *records = g_ptr_array_new_with_free_func((GDestroyNotify)output_free);
        char *text = read_text(path);
        Json *saved = text ? json_parse(text, NULL) : NULL;
        g_free(text);
        bool changed = !logoff, primary = false;
        for (guint i = 0; i < outputs->len; i++) {
            Output *o = outputs->pdata[i];
            if (!o->active)
                continue;
            Json *entry = saved && saved->type == J_OBJECT ? json_get(saved, o->name) : NULL;
            Output *r = logoff && entry ? recorded(o->name, entry) : NULL;
            if (r) {
                if (strcmp(r->rotation, o->rotation)) {
                    g_free(r->rotation);
                    r->rotation = g_strdup(o->rotation);
                    changed = true;
                }
            } else if (!logoff || strcmp(o->rotation, "normal")) {
                r = g_new0(Output, 1);
                r->name = g_strdup(o->name);
                r->modes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
                r->active = true;
                r->primary = o->primary;
                r->position = g_strdup(o->position);
                r->mode = g_strdup(o->mode);
                r->rate = g_strdup(o->rate);
                r->rotation = g_strdup(o->rotation);
                changed = true;
            }
            if (r) {
                primary = primary || r->primary;
                g_ptr_array_add(records, r);
            }
        }
        /* A turned output is wider or taller than it was: the places that go with it too. */
        for (guint i = 0; logoff && changed && i < records->len; i++) {
            Output *r = records->pdata[i];
            for (guint k = 0; k < outputs->len; k++) {
                Output *o = outputs->pdata[k];
                if (o->active && !strcmp(o->name, r->name) && strcmp(o->position, r->position)) {
                    g_free(r->position);
                    r->position = g_strdup(o->position);
                }
            }
        }
        /* The other recorded outputs as they were: not connected (or, at a log off, not changed). */
        for (guint i = 0; saved && saved->type == J_OBJECT && i < saved->keys->len; i++) {
            const char *name = saved->keys->pdata[i];
            bool kept = false;
            for (guint k = 0; k < records->len && !kept; k++)
                kept = !strcmp(((Output *)records->pdata[k])->name, name);
            for (guint k = 0; k < outputs->len && !kept && !logoff; k++)
                kept = !strcmp(((Output *)outputs->pdata[k])->name, name);
            Output *r = kept ? NULL : recorded(name, saved->items->pdata[i]);
            if (r)
                g_ptr_array_add(records, r);
        }
        for (guint i = 0; i < records->len && primary && !logoff; i++) {
            Output *r = records->pdata[i];
            bool connected_now = false;
            for (guint k = 0; k < outputs->len; k++)
                connected_now = connected_now || !strcmp(((Output *)outputs->pdata[k])->name, r->name);
            if (!connected_now)
                r->primary = false; /* the primary is one of those there now */
        }
        json_free(saved);
        qsort(records->pdata, records->len, sizeof(gpointer), compare_names);
        if (!changed)
            ok = true;
        else if (records->len)
            ok = write_records(path, records);
        g_ptr_array_free(records, TRUE);
        g_ptr_array_free(outputs, TRUE);
    }
    if (lock >= 0)
        close(lock);
    g_free(directory);
    g_free(path);
    return ok;
}

static char *json_text(const Json *v)
{
    return v->type == J_STRING ? g_strdup(v->string) : json_dump(v);
}

typedef struct {
    int x, y, width, height;
} Place;

/* Where an output of MODE ("WxH") at POSITION ("X,Y"), turned by ROTATION, shows. */
static bool place_of(const char *mode, const char *position, const char *rotation, Place *place)
{
    if (!mode || !position || sscanf(mode, "%dx%d", &place->width, &place->height) != 2 ||
        sscanf(position, "%d,%d", &place->x, &place->y) != 2)
        return false;
    if (rotation && (!strcmp(rotation, "left") || !strcmp(rotation, "right"))) {
        int width = place->width;
        place->width = place->height;
        place->height = width;
    }
    return true;
}

/* Whether the recorded MODE, at PLACE, is what OUTPUT has now. */
static bool same_mode(const Output *o, const Json *mode, const Place *place)
{
    int x, y;
    if (!o->active || mode->keys->len < 4 || mode->keys->len > 5)
        return false;
    Json *m = json_get(mode, "mode"), *r = json_get(mode, "rate"), *p = json_get(mode, "position"),
         *primary = json_get(mode, "primary");
    if (mode->keys->len == 5 && !json_get(mode, "rotation"))
        return false;
    if (strcmp(json_string_or(mode, "rotation", "normal"), o->rotation))
        return false;
    return m && m->type == J_STRING && !strcmp(m->string, o->mode) && r && r->type == J_STRING &&
           !strcmp(r->string, o->rate) && p && p->type == J_STRING && sscanf(o->position, "%d,%d", &x, &y) == 2 &&
           x == place->x && y == place->y && primary &&
           (primary->type == J_BOOL || primary->type == J_NUMBER) && json_is_true(primary) == o->primary;
}

/* Whether two outputs show parts of each other: not side by side, and not the same (duplicated). */
static bool partly_over(const Place *a, const Place *b)
{
    return memcmp(a, b, sizeof(*a)) && a->x < b->x + b->width && b->x < a->x + a->width &&
           a->y < b->y + b->height && b->y < a->y + a->height;
}

static bool named(const char *name, char *const *names)
{
    for (; names && *names; names++)
        if (!strcmp(*names, name))
            return true;
    return false;
}

/* The connected output NAME in OUTPUTS, or -1. */
static int output_index(const GPtrArray *outputs, const char *name)
{
    for (guint i = 0; i < outputs->len; i++)
        if (!strcmp(((Output *)outputs->pdata[i])->name, name))
            return i;
    return -1;
}

/* Whether the record MODE can be set on OUTPUT. */
static bool usable(const Output *o, const Json *mode)
{
    Json *wanted = mode && mode->type == J_OBJECT ? json_get(mode, "mode") : NULL;
    return wanted && wanted->type == J_STRING && g_hash_table_contains(o->modes, wanted->string);
}

/* The xrandr options that set the connected outputs as SAVED (NULL: nothing)
 * has them. PLUGGED, when not NULL, names the outputs just connected: other
 * ones that are off stay off, and those without a record are lit as well.
 *
 * With one of the recorded outputs missing, the others move to the top left:
 * X's screen starts there, also where no output shows it.
 *
 * An output without a record (a new monitor) goes to the right of the others
 * when it is off, or where the recorded modes would show only a part of it:
 * the X server starts with one mode common to all outputs, duplicated. With
 * the recorded mode on one of them they are no duplicate any more, but lay
 * over each other at 0,0. Windows only knows duplicated or extended monitors;
 * a duplicate that still is one stays. */
static char **arrange(const GPtrArray *outputs, const Json *saved, char *const *plugged)
{
    char **command = strv_new("xrandr", NULL);
    Place *places = g_new0(Place, outputs->len + 1);
    bool *fixed = g_new0(bool, outputs->len + 1), *moved = g_new0(bool, outputs->len + 1);
    int left = INT_MAX, top = INT_MAX;
    for (guint i = 0; i < outputs->len; i++) {
        Output *o = outputs->pdata[i];
        Json *mode = saved ? json_get(saved, o->name) : NULL;
        if (o->active)
            place_of(o->mode, o->position, o->rotation, &places[i]);
        if (!usable(o, mode) || (plugged && !o->active && !named(o->name, plugged)))
            continue;
        Json *position = json_get(mode, "position");
        char *place = position ? json_text(position) : g_strdup("0,0");
        if (place_of(json_get(mode, "mode")->string, place, json_string_or(mode, "rotation", "normal"), &places[i])) {
            fixed[i] = true;
            left = MIN(left, places[i].x);
            top = MIN(top, places[i].y);
        }
        g_free(place);
    }
    for (guint i = 0; i < outputs->len; i++) {
        if (fixed[i]) {
            places[i].x -= left;
            places[i].y -= top;
        }
    }
    for (guint i = 0; saved && i < saved->keys->len; i++) {
        const char *name = saved->keys->pdata[i];
        Json *mode = saved->items->pdata[i];
        int index = output_index(outputs, name);
        if (index < 0 || !fixed[index] || same_mode(outputs->pdata[index], mode, &places[index]))
            continue;
        char *place = g_strdup_printf("%dx%d", places[index].x, places[index].y);
        strv_append(&command, "--output");
        strv_append(&command, name);
        strv_append(&command, "--mode");
        strv_append(&command, json_get(mode, "mode")->string);
        strv_append(&command, "--pos");
        strv_append(&command, place);
        g_free(place);
        Json *rate = json_get(mode, "rate");
        if (rate && json_is_true(rate)) {
            char *r = json_text(rate);
            strv_append(&command, "--rate");
            strv_append(&command, r);
            g_free(r);
        }
        const char *rotation = json_string_or(mode, "rotation", "normal");
        if (rotation_word(rotation)) {
            strv_append(&command, "--rotate");
            strv_append(&command, rotation);
        }
        if (json_truthy(mode, "primary", false))
            strv_append(&command, "--primary");
    }
    int last = -1; /* the output furthest to the right */
    for (guint i = 0; i < outputs->len; i++) {
        Output *o = outputs->pdata[i];
        moved[i] = !fixed[i] && !o->active && named(o->name, plugged);
        for (guint k = 0; k < outputs->len && !fixed[i] && o->active; k++)
            moved[i] |= fixed[k] && partly_over(&places[i], &places[k]);
        if (!moved[i] && (fixed[i] || o->active) &&
            (last < 0 || places[i].x + places[i].width > places[last].x + places[last].width))
            last = i;
    }
    for (guint i = 0; i < outputs->len; i++) {
        if (!moved[i])
            continue;
        strv_append(&command, "--output");
        strv_append(&command, ((Output *)outputs->pdata[i])->name);
        strv_append(&command, "--auto");
        if (last >= 0) {
            strv_append(&command, "--right-of");
            strv_append(&command, ((Output *)outputs->pdata[last])->name);
        }
        last = i;
    }
    g_free(places);
    g_free(fixed);
    g_free(moved);
    return command;
}

/* Run COMMAND, unless it is xrandr without options, and free it. */
static bool run_xrandr(char **command, const char *what)
{
    int status = 0;
    if (g_strv_length(command) > 1) {
        char *err;
        status = capture(command, NULL, &err);
        if (status) {
            char *joined = g_strjoinv(" ", command);
            log_("%s: %s: %s", what, joined, err ? g_strstrip(err) : "");
            g_free(joined);
        }
        g_free(err);
    }
    g_strfreev(command);
    return status == 0;
}

/* The records in the file at PATH; NULL with *MISSING when there is none. */
static Json *read_records(const char *path, const char *what, bool *missing)
{
    char *text = read_text(path);
    *missing = !text && errno == ENOENT;
    if (!text) {
        if (!*missing)
            log_("%s: %s", what, strerror(errno));
        return NULL;
    }
    char *problem = NULL;
    Json *saved = json_parse(text, &problem);
    g_free(text);
    if (!saved || saved->type != J_OBJECT) {
        log_("%s: %s", what, problem ? problem : "not an object");
        json_free(saved);
        saved = NULL;
    }
    g_free(problem);
    return saved;
}

/* Set the recorded outputs' modes again (X); true when nothing was to be done.
 *
 * The outputs are probed first, also when nothing was recorded: after the X
 * server's reset at logon an output has no EDID property until a probe, and
 * Wine, which does not probe, took the monitor for one without EDID
 * ("Display1", a Generic Non-PnP Monitor) until the next mode change. */
static bool restore_display(void)
{
    GPtrArray *outputs = x_outputs(true);
    if (!outputs)
        return false;
    char *path = displays_file();
    bool missing;
    Json *saved = read_records(path, "display-restore", &missing);
    g_free(path);
    bool ok = missing;
    if (saved)
        ok = run_xrandr(arrange(outputs, saved, NULL), "display-restore");
    json_free(saved);
    g_ptr_array_free(outputs, TRUE);
    return ok;
}

/* The outputs that are not connected any more but still have their part of the screen. */
static GPtrArray *unplugged_outputs(void)
{
    GPtrArray *gone = g_ptr_array_new_with_free_func((GDestroyNotify)output_free);
    char *out = NULL;
    if (capture_v(&out, NULL, "xrandr", "--current", NULL) < 0)
        return gone;
    char **lines = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    for (char **l = lines; *l; l++) {
        size_t n = strcspn(*l, " \t");
        if (!n || strncmp(*l + n, " disconnected", 13))
            continue;
        char *line = g_strdup_printf("%.*s connected%s", (int)n, *l, *l + n + 13);
        Output *o = connected(line);
        g_free(line);
        int width, height;
        const char *size = strstr(*l + n + 13, o->primary ? " primary " : " ");
        size = size ? size + (o->primary ? 9 : 1) : "";
        if (!o->position || sscanf(size, "%dx%d", &width, &height) != 2) {
            output_free(o);
            continue;
        }
        bool turned = !strcmp(o->rotation, "left") || !strcmp(o->rotation, "right");
        o->active = true;
        o->mode = g_strdup_printf("%dx%d", turned ? height : width, turned ? width : height);
        o->rate = g_strdup(""); /* the server has forgotten its modes */
        g_ptr_array_add(gone, o);
    }
    g_strfreev(lines);
    return gone;
}

/* A monitor was plugged in or out (X; the supervisor names the outputs just
 * connected). X only notes it: a new monitor stayed dark, and one that is
 * gone kept its part of the desktop, with the windows on it. As on Windows, a
 * new one is lit: where it was before it was pulled out (LAYOUT, a file of
 * this session), as recorded, or to the right of the others. One that is gone
 * leaves the desktop, unless it is the last: a monitor may disconnect only
 * because it is switched off. */
static bool hotplug_display(const char *layout, char *const *plugged)
{
    char *path = displays_file();
    char *directory = g_path_get_dirname(path);
    g_mkdir_with_parents(directory, 0755);
    char *lock_path = g_build_filename(directory, "displays.lock", NULL);
    int lock = open(lock_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    g_free(lock_path);
    g_free(directory);
    if (lock >= 0)
        flock(lock, LOCK_EX);
    bool ok = true, missing;
    GPtrArray *outputs = x_outputs(false);
    Json *before = read_records(layout, "display-hotplug", &missing);
    bool dark = false; /* one of the plugged outputs is off (another program may have lit it) */
    for (guint i = 0; outputs && i < outputs->len; i++) {
        Output *o = outputs->pdata[i];
        dark |= !o->active && named(o->name, plugged);
    }
    if (dark) {
        Json *recorded_modes = read_records(path, "display-hotplug", &missing), *saved = NULL;
        for (guint i = 0; i < outputs->len; i++) {
            Output *o = outputs->pdata[i];
            if (o->active || !named(o->name, plugged))
                continue;
            if (before && usable(o, json_get(before, o->name)))
                saved = before;
            else if (!saved && recorded_modes && usable(o, json_get(recorded_modes, o->name)))
                saved = recorded_modes;
        }
        ok = run_xrandr(arrange(outputs, saved, plugged), "display-hotplug");
        json_free(recorded_modes);
        bool complete = before != NULL;
        for (guint i = 0; before && i < before->keys->len; i++)
            complete = complete && output_index(outputs, before->keys->pdata[i]) >= 0;
        if (complete)
            unlink(layout);
        g_ptr_array_free(outputs, TRUE);
        outputs = x_outputs(false);
    }
    GPtrArray *gone = unplugged_outputs(), *shown = g_ptr_array_new();
    bool primary = false, known = before != NULL;
    int left = INT_MAX, top = INT_MAX;
    Output *first = NULL;
    for (guint i = 0; outputs && i < outputs->len; i++) {
        Output *o = outputs->pdata[i];
        int x, y;
        if (!o->active || sscanf(o->position, "%d,%d", &x, &y) != 2)
            continue;
        g_ptr_array_add(shown, o);
        if (x < left)
            first = o;
        left = MIN(left, x);
        top = MIN(top, y);
        primary |= o->primary;
        known = known && json_get(before, o->name);
    }
    for (guint i = 0; i < gone->len; i++)
        known = known && json_get(before, ((Output *)gone->pdata[i])->name);
    if (gone->len && shown->len) {
        char **command = strv_new("xrandr", NULL);
        for (guint i = 0; i < gone->len; i++) {
            strv_append(&command, "--output");
            strv_append(&command, ((Output *)gone->pdata[i])->name);
            strv_append(&command, "--off");
        }
        for (guint i = 0; i < shown->len; i++) {
            Output *o = shown->pdata[i];
            int x = 0, y = 0;
            sscanf(o->position, "%d,%d", &x, &y);
            bool leads = !primary && o == first;
            if (!left && !top && !leads)
                continue;
            char *place = g_strdup_printf("%dx%d", x - left, y - top);
            strv_append(&command, "--output");
            strv_append(&command, o->name);
            strv_append(&command, "--pos");
            strv_append(&command, place);
            if (leads)
                strv_append(&command, "--primary");
            g_free(place);
        }
        if (!known) {
            for (guint i = 0; i < gone->len; i++)
                g_ptr_array_add(shown, gone->pdata[i]);
            write_records(layout, shown);
        }
        ok = run_xrandr(command, "display-hotplug") && ok;
    }
    g_ptr_array_free(shown, TRUE);
    g_ptr_array_free(gone, TRUE);
    if (outputs)
        g_ptr_array_free(outputs, TRUE);
    json_free(before);
    g_free(path);
    if (lock >= 0)
        close(lock);
    return ok;
}

/* Host name --------------------------------------------------------------------- */

/* A host name Linux takes: labels of letters, digits and hyphens, not at either end. */
static bool host_name(const char *name)
{
    if (!*name)
        return false;
    char **labels = g_strsplit(name, ".", -1);
    bool ok = true;
    for (char **l = labels; *l && ok; l++) {
        size_t n = strlen(*l);
        ok = n >= 1 && n <= 63 && g_ascii_isalnum((*l)[0]) && g_ascii_isalnum((*l)[n - 1]);
        for (size_t i = 0; i < n && ok; i++)
            ok = g_ascii_isalnum((*l)[i]) || (*l)[i] == '-';
    }
    g_strfreev(labels);
    return ok;
}

/* Exit status: 0 renamed (or already the name), 1 refused, 3 not a Linux host name. */
static int set_hostname(const char *name)
{
    char current[256] = "";
    gethostname(current, sizeof(current) - 1);
    if (!strcmp(name, current))
        return 0;
    if (g_utf8_strlen(name, -1) > 64 || !host_name(name)) {
        char *quoted = repr(name);
        log_("not a Linux host name: %s", quoted);
        g_free(quoted);
        return 3;
    }
    return call(&HOSTNAME, "SetStaticHostname", "sb", name, "true", NULL) ? 0 : 1;
}

static bool set_description(const char *text)
{
    return call(&HOSTNAME, "SetPrettyHostname", "sb", text, "true", NULL);
}

/* NetworkManager -------------------------------------------------------------------- */

static const char *IPV4_FIELDS[] = { "ipv4.method", "ipv4.addresses", "ipv4.gateway", "ipv4.dns",
                                     "ipv4.ignore-auto-dns", "ipv4.dns-search", "ipv4.route-metric", "ipv4.routes",
                                     "connection.interface-name", "GENERAL.STATE" };
#define FIELD_COUNT G_N_ELEMENTS(IPV4_FIELDS)

static bool uuid_word(const char *text)
{
    size_t n = strlen(text);
    return n >= 8 && n <= 64 && strspn(text, "0123456789abcdefABCDEF-") == n;
}

/* A Linux network interface's name: up to 15 characters, no slash or white space. */
static bool interface_word(const char *text)
{
    glong n = g_utf8_strlen(text, -1);
    if (n < 1 || n > 15 || strchr(text, '/'))
        return false;
    for (const char *p = text; *p; p = g_utf8_next_char(p))
        if (g_unichar_isspace(g_utf8_get_char(p)))
            return false;
    return true;
}

/* nmcli's list of values: comma separated, and a space after the comma in some. */
static GPtrArray *nm_list(const char *value)
{
    GPtrArray *items = g_ptr_array_new_with_free_func(g_free);
    char **parts = g_strsplit(value ? value : "", ",", -1);
    for (char **p = parts; *p; p++) {
        char *item = g_strstrip(*p);
        if (*item && strcmp(item, "--"))
            g_ptr_array_add(items, g_strdup(item));
    }
    g_strfreev(parts);
    return items;
}

/* The profile's routes: the default routes as "GATEWAY" or "GATEWAY/METRIC"
 * into GATEWAYS (may be NULL), the others as they are into OTHERS (may be NULL). */
static void default_routes(const char *routes, GPtrArray *gateways, GPtrArray *others)
{
    GPtrArray *list = nm_list(routes);
    for (guint i = 0; i < list->len; i++) {
        char *route = list->pdata[i];
        char **parts = g_strsplit_set(route, " \t", -1);
        GPtrArray *words = g_ptr_array_new();
        for (char **p = parts; *p; p++)
            if (**p)
                g_ptr_array_add(words, *p);
        if (words->len >= 2 && !strcmp(words->pdata[0], "0.0.0.0/0") && !strchr(words->pdata[1], '=')) {
            if (gateways) {
                bool metric = words->len > 2 && digits(words->pdata[2]);
                g_ptr_array_add(gateways, metric ? g_strdup_printf("%s/%s", (char *)words->pdata[1],
                                                                   (char *)words->pdata[2])
                                                 : g_strdup(words->pdata[1]));
            }
        } else if (others)
            g_ptr_array_add(others, g_strdup(route));
        g_ptr_array_free(words, TRUE);
        g_strfreev(parts);
    }
    g_ptr_array_free(list, TRUE);
}

static int nmcli(char **out, char **err, ...) G_GNUC_NULL_TERMINATED;
static int nmcli(char **out, char **err, ...)
{
    char **argv = strv_new("nmcli", NULL);
    va_list ap;
    va_start(ap, err);
    for (const char *a = va_arg(ap, const char *); a; a = va_arg(ap, const char *))
        strv_append(&argv, a);
    va_end(ap);
    int status = capture(argv, out, err);
    g_strfreev(argv);
    return status;
}

/* The ipv4-get lines of what nmcli printed for IPV4_FIELDS, a line for each. */
static GPtrArray *ipv4_answer(char **parts, guint have)
{
    const char *values[FIELD_COUNT];
    for (size_t i = 0; i < FIELD_COUNT; i++)
        values[i] = i < have ? parts[i] : NULL;
#define VALUE(i, fallback) (values[i] ? values[i] : (fallback))
    GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(lines, g_strdup_printf("method=%s", VALUE(0, "")));
    GPtrArray *list = nm_list(VALUE(1, ""));
    for (guint i = 0; i < list->len; i++)
        g_ptr_array_add(lines, g_strdup_printf("address=%s", (char *)list->pdata[i]));
    g_ptr_array_free(list, TRUE);
    GPtrArray *gateways = g_ptr_array_new_with_free_func(g_free);
    default_routes(VALUE(7, ""), gateways, NULL);
    char *gateway = g_strstrip(g_strdup(VALUE(2, "")));
    if (*gateway && strcmp(gateway, "--"))
        g_ptr_array_add(lines, g_strdup_printf("gateway=%s", gateway));
    g_free(gateway);
    for (guint i = 0; i < gateways->len; i++)
        g_ptr_array_add(lines, g_strdup_printf("gateway=%s", (char *)gateways->pdata[i]));
    g_ptr_array_free(gateways, TRUE);
    list = nm_list(VALUE(3, ""));
    for (guint i = 0; i < list->len; i++)
        g_ptr_array_add(lines, g_strdup_printf("dns=%s", (char *)list->pdata[i]));
    g_ptr_array_free(list, TRUE);
    char *ignore = g_strstrip(g_strdup(VALUE(4, "")));
    g_ptr_array_add(lines, g_strdup_printf("dns-auto=%d", strcmp(ignore, "yes") ? 1 : 0));
    g_free(ignore);
    list = nm_list(VALUE(5, ""));
    for (guint i = 0; i < list->len; i++)
        g_ptr_array_add(lines, g_strdup_printf("search=%s", (char *)list->pdata[i]));
    g_ptr_array_free(list, TRUE);
    char *metric = g_strstrip(g_strdup(VALUE(6, "-1")));
    g_ptr_array_add(lines, g_strdup_printf("metric=%s", *metric ? metric : "-1"));
    g_free(metric);
    char *device = g_strstrip(g_strdup(VALUE(8, "")));
    g_ptr_array_add(lines, g_strdup_printf("device=%s", strcmp(device, "--") ? device : ""));
    g_free(device);
    char *state = g_strstrip(g_strdup(VALUE(9, "")));
    g_ptr_array_add(lines, g_strdup_printf("active=%d", !strcmp(state, "activated")));
    g_free(state);
#undef VALUE
    return lines;
}

/* The profile's ipv4-get lines, or NULL. */
static GPtrArray *ipv4_lines(const char *uuid)
{
    GString *fields = g_string_new(NULL);
    for (size_t i = 0; i < FIELD_COUNT; i++)
        g_string_append_printf(fields, "%s%s", i ? "," : "", IPV4_FIELDS[i]);
    char *out, *err;
    int status = nmcli(&out, &err, "-t", "-g", fields->str, "connection", "show", "uuid", uuid, NULL);
    g_string_free(fields, TRUE);
    if (status) {
        log_("ipv4-get: %s", err ? g_strstrip(err) : "");
        g_free(out);
        g_free(err);
        return NULL;
    }
    g_free(err);
    char **parts = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    GPtrArray *lines = ipv4_answer(parts, g_strv_length(parts));
    g_strfreev(parts);
    return lines;
}

static int ipv4_get(const char *uuid)
{
    GPtrArray *lines = ipv4_lines(uuid);
    if (!lines)
        return 1;
    for (guint i = 0; i < lines->len; i++)
        printf("%s\n", (char *)lines->pdata[i]);
    g_ptr_array_free(lines, TRUE);
    return 0;
}

/* Interface name -> the UUID of the NetworkManager profile it uses: the
 * active one, or else one made for it (the first that names it). LINES gets
 * the profiles' ipv4-get lines by UUID. Two nmcli for all of it: each start
 * takes 0.1 s on a slow machine, and Wine's start waits for this. */
static GHashTable *interface_profiles(GHashTable *lines)
{
    GHashTable *profiles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    char *out, **argv, **rows, **row;
    if (nmcli(&out, NULL, "-t", "-f", "UUID,DEVICE", "connection", "show", NULL)) {
        g_free(out);
        return profiles;
    }
    GString *fields = g_string_new("connection.uuid,connection.interface-name");
    for (size_t i = 0; i < FIELD_COUNT; i++)
        g_string_append_printf(fields, ",%s", IPV4_FIELDS[i]);
    argv = strv_new("nmcli", "-t", "-g", fields->str, "connection", "show", NULL);
    g_string_free(fields, TRUE);
    GHashTable *uuids = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    rows = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    for (row = rows; *row; row++) {
        char *device = strchr(*row, ':'); /* only an active profile has one */
        if (!device || device == *row)
            continue;
        *device++ = 0;
        if (*device && !g_hash_table_contains(profiles, device))
            g_hash_table_insert(profiles, g_strdup(device), g_strdup(*row));
        g_hash_table_add(uuids, g_strdup(*row));
        strv_append(&argv, "uuid");
        strv_append(&argv, *row);
    }
    g_strfreev(rows);
    if (g_hash_table_size(uuids) && !capture(argv, &out, NULL)) {
        /* A line for each field and an empty one between two profiles; an
         * inactive one has no GENERAL.STATE, so that the next UUID tells. */
        rows = g_strsplit(out ? out : "", "\n", -1);
        for (row = rows; *row;) {
            char **next = row + 1;
            while (*next && !g_hash_table_contains(uuids, *next))
                next++;
            if (g_hash_table_contains(uuids, *row) && next - row >= 2) {
                if (*row[1] && !g_hash_table_contains(profiles, row[1]))
                    g_hash_table_insert(profiles, g_strdup(row[1]), g_strdup(*row));
                g_hash_table_insert(lines, g_strdup(*row), ipv4_answer(row + 2, next - row - 2));
            }
            row = next;
        }
        g_strfreev(rows);
        g_free(out);
    }
    g_strfreev(argv);
    g_hash_table_destroy(uuids);
    return profiles;
}

static void free_lines(gpointer lines)
{
    g_ptr_array_free(lines, TRUE);
}

typedef struct {
    long index;
    char *name, *path;
} Interface;

static int compare_interfaces(const void *a, const void *b)
{
    const Interface *x = a, *y = b;
    if (x->index != y->index)
        return (x->index > y->index) - (x->index < y->index);
    return strcmp(x->path, y->path);
}

static char *file_text(const char *directory, const char *name)
{
    char *path = g_build_filename(directory, name, NULL);
    char *text = read_text(path);
    g_free(path);
    return text;
}

static bool exists(const char *directory, const char *name)
{
    char *path = g_build_filename(directory, name, NULL);
    bool there = access(path, F_OK) == 0;
    g_free(path);
    return there;
}

/* The Ethernet and wireless interfaces (ARPHRD_ETHER, not bridges), with
 * their profiles' TCP/IP settings, into TARGET. */
static bool adapters(const char *target)
{
    char *nm = which("nmcli");
    GHashTable *ipv4 = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_lines);
    GHashTable *profiles = nm ? interface_profiles(ipv4) : g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    g_free(nm);
    const char *net = g_getenv("WIN4WINE_SYS_NET");
    if (!net || !*net)
        net = "/sys/class/net";
    GArray *interfaces = g_array_new(FALSE, FALSE, sizeof(Interface));
    DIR *d = opendir(net);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char *path = g_build_filename(net, e->d_name, NULL);
        char *type = file_text(path, "type"), *index = file_text(path, "ifindex");
        long number;
        if (type && !strcmp(g_strstrip(type), "1") && !exists(path, "bridge") && index &&
            parse_long(index, &number)) {
            Interface i = { number, g_strdup(e->d_name), path };
            g_array_append_val(interfaces, i);
        } else
            g_free(path);
        g_free(type);
        g_free(index);
    }
    if (d)
        closedir(d);
    /* in the order the system made them, as Windows names new connections */
    g_array_sort(interfaces, compare_interfaces);
    GString *out = g_string_new(NULL);
    for (guint k = 0; k < interfaces->len; k++) {
        Interface *i = &g_array_index(interfaces, Interface, k);
        char *props = NULL;
        capture_v(&props, NULL, "udevadm", "info", "-q", "property", "-p", i->path, NULL);
        const char *vendor = "", *model = "";
        char **lines = g_strsplit(props ? props : "", "\n", -1);
        for (char **l = lines; *l; l++) {
            if (g_str_has_prefix(*l, "ID_VENDOR_FROM_DATABASE="))
                vendor = *l + strlen("ID_VENDOR_FROM_DATABASE=");
            else if (g_str_has_prefix(*l, "ID_MODEL_FROM_DATABASE="))
                model = *l + strlen("ID_MODEL_FROM_DATABASE=");
        }
        char *shown = *model ? g_strstrip(g_strdup_printf("%s %s", vendor, model)) : g_strdup("");
        const char *uuid = g_hash_table_lookup(profiles, i->name);
        if (k)
            g_string_append_c(out, '\n');
        g_string_append_printf(out, "index=%ld\nname=%s\nmodel=%s\nuuid=%s\nwireless=%d\n", i->index, i->name, shown,
                               uuid ? uuid : "", exists(i->path, "wireless"));
        GPtrArray *settings = uuid ? g_hash_table_lookup(ipv4, uuid) : NULL;
        for (guint s = 0; settings && s < settings->len; s++)
            if (!g_str_has_prefix(settings->pdata[s], "device="))
                g_string_append_printf(out, "%s\n", (char *)settings->pdata[s]);
        g_free(shown);
        g_strfreev(lines);
        g_free(props);
        g_free(i->name);
        g_free(i->path);
    }
    g_array_free(interfaces, TRUE);
    g_hash_table_destroy(profiles);
    g_hash_table_destroy(ipv4);
    GError *error = NULL;
    bool ok = g_file_set_contents(target, out->str, -1, &error);
    if (!ok) {
        log_("adapters: %s", error->message);
        g_error_free(error);
    }
    g_string_free(out, TRUE);
    return ok;
}

/* An IPv4 address as Python's ipaddress takes it: four decimal numbers to 255, no leading zeros. */
static bool ipv4_address(const char *text, uint32_t *out)
{
    char **parts = g_strsplit(text, ".", -1);
    bool ok = g_strv_length(parts) == 4;
    uint32_t value = 0;
    for (int i = 0; ok && i < 4; i++) {
        size_t n = strlen(parts[i]);
        ok = n >= 1 && n <= 3 && digits(parts[i]) && (n == 1 || parts[i][0] != '0');
        long octet = ok ? strtol(parts[i], NULL, 10) : 0;
        ok = ok && octet <= 255;
        value = value << 8 | (uint32_t)octet;
    }
    g_strfreev(parts);
    if (ok && out)
        *out = value;
    return ok;
}

/* ADDRESS/PREFIX as IPv4Interface takes it: a prefix length, a netmask or a hostmask. */
static bool ipv4_interface(const char *text)
{
    const char *slash = strchr(text, '/');
    if (!slash)
        return ipv4_address(text, NULL);
    char *address = g_strndup(text, slash - text);
    bool ok = ipv4_address(address, NULL);
    g_free(address);
    const char *prefix = slash + 1;
    if (!ok)
        return false;
    if (digits(prefix))
        return strlen(prefix) <= 2 && strtol(prefix, NULL, 10) <= 32;
    uint32_t mask;
    if (!ipv4_address(prefix, &mask))
        return false;
    uint32_t inverse = ~mask;
    /* contiguous ones from the top (a netmask) or from the bottom (a hostmask) */
    return (inverse & (inverse + 1)) == 0 || (mask & (mask + 1)) == 0;
}

typedef struct {
    char *method;          /* NULL: none given */
    GPtrArray *address, *gateway, *dns, *search;
    int dns_auto;          /* -1: not given */
    bool have_metric;
    long metric;
} Ipv4;

static void ipv4_clear(Ipv4 *v)
{
    g_free(v->method);
    g_ptr_array_free(v->address, TRUE);
    g_ptr_array_free(v->gateway, TRUE);
    g_ptr_array_free(v->dns, TRUE);
    g_ptr_array_free(v->search, TRUE);
}

/* KEY=VALUE arguments of ipv4-set, checked; false when one is wrong. */
static bool ipv4_values(char **arguments, int count, Ipv4 *v)
{
    *v = (Ipv4){ NULL, g_ptr_array_new_with_free_func(g_free), g_ptr_array_new_with_free_func(g_free),
                 g_ptr_array_new_with_free_func(g_free), g_ptr_array_new_with_free_func(g_free), -1, false, -1 };
    for (int i = 0; i < count; i++) {
        const char *argument = arguments[i], *eq = strchr(argument, '=');
        char *key = eq ? g_strndup(argument, eq - argument) : g_strdup(argument);
        const char *value = eq ? eq + 1 : "";
        bool ok = true;
        GPtrArray *list = !strcmp(key, "address") ? v->address : !strcmp(key, "gateway") ? v->gateway
                        : !strcmp(key, "dns") ? v->dns : !strcmp(key, "search") ? v->search : NULL;
        if (list) {
            if (list == v->address)
                ok = ipv4_interface(value) && strchr(value, '/');
            else if (list == v->gateway) {
                const char *slash = strchr(value, '/');
                char *address = slash ? g_strndup(value, slash - value) : g_strdup(value);
                ok = ipv4_address(address, NULL);
                g_free(address);
                const char *metric = slash ? slash + 1 : "";
                if (ok && *metric)
                    ok = digits(metric) && strlen(metric) <= 4 && strtol(metric, NULL, 10) >= 1;
            } else if (list == v->dns)
                ok = ipv4_address(value, NULL);
            else
                ok = host_name(value);
            if (ok)
                g_ptr_array_add(list, g_strdup(value));
        } else if (!strcmp(key, "method") && (!strcmp(value, "auto") || !strcmp(value, "manual"))) {
            g_free(v->method);
            v->method = g_strdup(value);
        } else if (!strcmp(key, "dns-auto") && (!strcmp(value, "0") || !strcmp(value, "1")))
            v->dns_auto = value[0] == '1';
        else if (!strcmp(key, "metric") && (!strcmp(value, "-1") || (digits(value) && strlen(value) <= 4))) {
            v->have_metric = true;
            v->metric = strtol(value, NULL, 10);
        } else
            ok = false;
        g_free(key);
        if (!ok) {
            log_("ipv4-set: not a TCP/IP setting: %s", list ? value : argument);
            ipv4_clear(v);
            return false;
        }
    }
    if (!v->method || (!strcmp(v->method, "manual") && !v->address->len)) {
        log_("ipv4-set: no method, or no address for a manual one");
        ipv4_clear(v);
        return false;
    }
    return true;
}

static char *joined(GPtrArray *items)
{
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < items->len; i++)
        g_string_append_printf(out, "%s%s", i ? "," : "", (char *)items->pdata[i]);
    return g_string_free(out, FALSE);
}

static int ipv4_set(const char *uuid, Ipv4 *v)
{
    char *out, *err;
    if (nmcli(&out, &err, "-t", "-g", "ipv4.routes,GENERAL.STATE,GENERAL.DEVICES", "connection", "show", "uuid", uuid,
              NULL)) {
        log_("ipv4-set: %s", err ? g_strstrip(err) : "");
        g_free(out);
        g_free(err);
        return 1;
    }
    g_free(err);
    char **parts = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    guint have = g_strv_length(parts);
    const char *routes = have > 0 ? parts[0] : "", *state = have > 1 ? parts[1] : "", *device = have > 2 ? parts[2] : "";
    GPtrArray *others = g_ptr_array_new_with_free_func(g_free);
    default_routes(routes, NULL, others);
    bool manual = !strcmp(v->method, "manual");
    char *first = g_strdup("");
    if (manual && v->gateway->len) {
        const char *g = v->gateway->pdata[0], *slash = strchr(g, '/');
        g_free(first);
        first = slash ? g_strndup(g, slash - g) : g_strdup(g);
    }
    for (guint i = 1; manual && i < v->gateway->len; i++) {
        const char *g = v->gateway->pdata[i], *slash = strchr(g, '/');
        char *address = slash ? g_strndup(g, slash - g) : g_strdup(g);
        const char *metric = slash ? slash + 1 : "";
        g_ptr_array_add(others, *metric ? g_strdup_printf("0.0.0.0/0 %s %s", address, metric)
                                        : g_strdup_printf("0.0.0.0/0 %s", address));
        g_free(address);
    }
    bool dns_auto = manual ? false : v->dns_auto != 0;
    char *addresses = manual ? joined(v->address) : g_strdup(""), *route_list = joined(others),
         *dns = joined(v->dns), *search = joined(v->search);
    char metric[16];
    snprintf(metric, sizeof(metric), "%ld", v->have_metric ? v->metric : -1);
    int status = nmcli(NULL, &err, "connection", "modify", "uuid", uuid, "ipv4.method", v->method, "ipv4.addresses",
                       addresses, "ipv4.gateway", first, "ipv4.routes", route_list, "ipv4.dns", dns,
                       "ipv4.ignore-auto-dns", dns_auto ? "no" : "yes", "ipv4.dns-search", search,
                       "ipv4.route-metric", metric, NULL);
    g_free(addresses);
    g_free(route_list);
    g_free(dns);
    g_free(search);
    g_free(first);
    g_ptr_array_free(others, TRUE);
    int result = 0;
    if (status) {
        log_("ipv4-set: %s", err ? g_strstrip(err) : "");
        /* nmcli's exit status 2 is an argument it does not take; 3 a timeout, 4 activation. */
        result = status == 2 ? 3 : 1;
    } else {
        char *s = g_strstrip(g_strdup(state)), *dev = g_strstrip(g_strdup(device));
        if (!strcmp(s, "activated") || !strcmp(s, "activating")) {
            /* The device takes the new settings as it is; when it cannot, the
             * connection comes up again, which with DHCP takes a while that
             * Windows does not wait either. */
            bool reapplied = *dev && !nmcli(NULL, NULL, "--wait", "10", "device", "reapply", dev, NULL);
            if (!reapplied) {
                char **up = strv_new("nmcli", "connection", "up", "uuid", uuid, NULL);
                SpawnOptions o = { .devnull_out = true, .new_session = true };
                /* Not waited for: it outlives this program. */
                proc_free(proc_spawn(up, &o));
                g_strfreev(up);
            }
        }
        g_free(s);
        g_free(dev);
    }
    g_free(err);
    g_strfreev(parts);
    return result;
}

static bool set_device(const char *name, bool up)
{
    char *err;
    int status = nmcli(NULL, &err, "device", up ? "connect" : "disconnect", name, NULL);
    if (status)
        log_("device %s: %s", name, err ? g_strstrip(err) : "");
    g_free(err);
    return status == 0;
}

static bool neigh_flush(const char *name)
{
    const char *helper = g_getenv("WIN4WINE_NETWORK_HELPER");
    if (!helper || !*helper)
        helper = "/usr/local/libexec/win4wine-network";
    if (access(helper, X_OK)) {
        log_("neigh-flush %s: %s is not installed (session/account-setup.c)", name, helper);
        return false;
    }
    char *err;
    int status = capture_v(NULL, &err, "pkexec", helper, "neigh-flush", name, NULL);
    if (status)
        log_("neigh-flush %s: %s", name, err ? g_strstrip(err) : "");
    g_free(err);
    return status == 0;
}

/* ---- Wireless networks --------------------------------------------------- */

/* The last line of what nmcli said, without its "Error: ". */
static char *nm_words(const char *err)
{
    char **lines = g_strsplit(err ? err : "", "\n", -1), *words = NULL;
    /* Its "Error:" line, which a "Hint:" may follow; else the last line. */
    for (guint i = 0; lines[i] && !words; i++)
        if (g_str_has_prefix(g_strstrip(lines[i]), "Error: "))
            words = g_strdup(lines[i] + 7);
    for (guint i = g_strv_length(lines); i-- > 0 && !words;)
        if (*g_strstrip(lines[i]))
            words = g_strdup(lines[i]);
    g_strfreev(lines);
    return words ? words : g_strdup("");
}

/* What xptray shows when the connection fails. */
static int wifi_failed(const char *what, const char *err)
{
    char *words = nm_words(err);
    log_("%s: %s", what, words);
    printf("error=%s\n", words);
    g_free(words);
    return 1;
}

static char *wifi_ssid(const char *uuid)
{
    char *out = NULL;
    if (nmcli(&out, NULL, "--escape", "no", "-g", "802-11-wireless.ssid", "connection", "show", "uuid", uuid, NULL)) {
        g_free(out);
        return NULL;
    }
    char *end = strpbrk(out, "\r\n");
    if (end)
        *end = 0;
    return out;
}

/* The UUIDs of the wireless profiles for SSID: the saved ones, or the active
 * ones (ACTIVATED_ONLY: only those that NetworkManager has finished activating). */
static char **wifi_profiles(const char *ssid, bool active, bool activated_only)
{
    char **found = strv_new(NULL, NULL), *out = NULL;
    int status = active ? nmcli(&out, NULL, "-t", "-f", "UUID,TYPE,STATE", "connection", "show", "--active", NULL)
                        : nmcli(&out, NULL, "-t", "-f", "UUID,TYPE", "connection", "show", NULL);
    if (status) {
        g_free(out);
        return found;
    }
    char **lines = g_strsplit(out, "\n", -1);
    for (char **line = lines; *line; line++) {
        char **parts = g_strsplit(g_strstrip(*line), ":", 3);
        if (g_strv_length(parts) >= 2 && uuid_word(parts[0]) && !strcmp(parts[1], "802-11-wireless") &&
            (!activated_only || (parts[2] && !strcmp(parts[2], "activated")))) {
            char *name = wifi_ssid(parts[0]);
            if (name && (!ssid ? *name != 0 : !strcmp(name, ssid)))
                strv_append(&found, ssid ? parts[0] : name);
            g_free(name);
        }
        g_strfreev(parts);
    }
    g_strfreev(lines);
    g_free(out);
    return found;
}

/* NetworkManager's state of the device that has the connection UUID (50
 * configuring, which is where it associates; 70 getting its addresses; 100
 * connected), or -1 when no device has it. */
static int wifi_device_state(const char *uuid)
{
    char *out = NULL, *device = NULL;
    int state = -1;
    if (!nmcli(&out, NULL, "-t", "-f", "CON-UUID,DEVICE", "device", "status", NULL)) {
        char **lines = g_strsplit(out, "\n", -1);
        for (char **line = lines; *line && !device; line++)
            if (g_str_has_prefix(*line, uuid) && (*line)[strlen(uuid)] == ':')
                device = g_strdup(g_strstrip(*line + strlen(uuid) + 1));
        g_strfreev(lines);
    }
    g_free(out);
    out = NULL;
    if (device && !nmcli(&out, NULL, "-t", "-f", "GENERAL.STATE", "device", "show", device, NULL) &&
        g_str_has_prefix(out, "GENERAL.STATE:"))
        state = atoi(out + strlen("GENERAL.STATE:"));
    g_free(out);
    g_free(device);
    return state;
}

/* "nmcli connection up uuid UUID passwd-file /dev/stdin" (ARGV) with the key
 * (INPUT): 0 connected, 3 still at it after WAIT seconds, WIFI_KEY_REFUSED,
 * or nmcli's own failure with its words in ERR.
 *
 * nmcli is NetworkManager's source of the key for this activation. When the
 * access point refuses the key, NetworkManager asks for it again, nmcli
 * gives the same one, and that goes round until nmcli's time is up: a wrong
 * key looked like a slow network, for a minute. So nmcli goes once the device
 * has the key (it is configuring): a refused key then ends the activation by
 * itself, in a few seconds, and the device's state tells the rest. */
#define WIFI_KEY_REFUSED 1000
static int wifi_up_with_key(char **argv, const char *input, const char *uuid, int wait, char **err)
{
    GPid pid;
    int in = -1, error_fd = -1, status = 0, result = 3, gone = 0, configuring = 0;
    bool running = true, dismissed = false, addresses = false;
    *err = NULL;
    if (!g_spawn_async_with_pipes(NULL, argv, NULL,
                                  G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL, NULL,
                                  NULL, &pid, &in, NULL, &error_fd, NULL))
        return -1;
    signal(SIGPIPE, SIG_IGN);
    for (size_t left = strlen(input); left;) {
        ssize_t n = write(in, input + strlen(input) - left, left);
        if (n <= 0)
            break;
        left -= (size_t)n;
    }
    close(in);
    gint64 end = g_get_monotonic_time() + (gint64)wait * G_USEC_PER_SEC;
    while (g_get_monotonic_time() < end) {
        if (running && waitpid(pid, &status, WNOHANG) == pid) {
            running = false;
            if (!dismissed) {
                /* nmcli's own end: connected, or what it says */
                result = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
                break;
            }
        }
        int state = wifi_device_state(uuid);
        if (state >= 100) {
            result = 0;
            break;
        }
        addresses = addresses || state >= 70;
        configuring = state >= 50 ? configuring + 1 : 0;
        if (running && !dismissed && configuring >= 2) {
            kill(pid, SIGTERM);
            dismissed = true;
        }
        gone = dismissed && state < 0 ? gone + 1 : 0;
        if (gone >= 2) {
            /* The activation ended without getting there: before any address,
             * it is the key (or the access point would not have us). */
            result = addresses ? 1 : WIFI_KEY_REFUSED;
            break;
        }
        g_usleep(300000);
    }
    if (running) {
        kill(pid, SIGTERM);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
    }
    GString *text = g_string_new(NULL);
    char buffer[512];
    ssize_t n;
    while ((n = read(error_fd, buffer, sizeof(buffer))) > 0)
        g_string_append_len(text, buffer, n);
    close(error_fd);
    g_spawn_close_pid(pid);
    *err = g_string_free(text, FALSE);
    if (result == 1 && dismissed) {
        g_free(*err);
        *err = g_strdup("Error: the network did not give an address");
    }
    return result;
}

/* How long nmcli waits for an activation, in seconds. A slow machine or a
 * slow DHCP server takes more than the 20 that this once was. */
static const char *wifi_wait(void)
{
    const char *wait = g_getenv("WIN4WINE_WIFI_WAIT");
    return wait && digits(wait) ? wait : "60";
}

/* nmcli's exit status for an activation: 0 connected, 4 still going on when
 * nmcli stopped waiting (its 3), 1 failed. */
static int wifi_result(int status, const char *err)
{
    if (!status)
        return 0;
    if (status == 3) {
        log_("wifi-connect: not connected after %s seconds, NetworkManager goes on", wifi_wait());
        return 4;
    }
    return wifi_failed("wifi-connect", err);
}

static int wifi_connect(const char *ssid, const char *bssid, const char *method, const char *key_file)
{
    char *err = NULL, *key = NULL;
    int status, result;
    if (key_file) {
        /* The key leaves the disk before anything else can fail. */
        bool read = g_file_get_contents(key_file, &key, NULL, NULL);
        unlink(key_file);
        if (!read)
            return wifi_failed("wifi-connect", "the key could not be read");
        key[strcspn(key, "\r\n")] = 0;
    }
    if (!key) {
        /* A saved profile by its UUID, which leaves nmcli nothing to choose:
         * "device wifi connect" with a BSSID may make a new profile, without
         * the key, beside one that is not bound to that access point. */
        char **saved = wifi_profiles(ssid, false, false);
        /* Of several, the one that was connected last. */
        const char *best = saved[0];
        gint64 newest = -1;
        for (char **uuid = saved; *uuid && saved[1]; uuid++) {
            char *out = NULL;
            if (!nmcli(&out, NULL, "-g", "connection.timestamp", "connection", "show", "uuid", *uuid, NULL) &&
                g_ascii_strtoll(out, NULL, 10) > newest) {
                newest = g_ascii_strtoll(out, NULL, 10);
                best = *uuid;
            }
            g_free(out);
        }
        if (best)
            status = nmcli(NULL, &err, "--wait", wifi_wait(), "connection", "up", "uuid", best, NULL);
        else if (*bssid)
            status = nmcli(NULL, &err, "--wait", wifi_wait(), "device", "wifi", "connect", ssid, "bssid", bssid, NULL);
        else
            status = nmcli(NULL, &err, "--wait", wifi_wait(), "device", "wifi", "connect", ssid, NULL);
        g_strfreev(saved);
        result = wifi_result(status, err);
        g_free(err);
        return result;
    }
    /* A new protected network: a profile of its own, which NetworkManager
     * connects to by itself only once the key has worked. The key goes to
     * nmcli's standard input, never on a command line. */
    bool wep = !strcmp(method, "none");
    char *uuid = g_uuid_string_random();
    char **add = strv_new("nmcli", "connection", "add", "type", "wifi", "con-name", ssid, "ssid", ssid,
                          "connection.uuid", uuid, "connection.autoconnect", "no", "wifi-sec.key-mgmt", method, NULL);
    if (wep) {
        strv_append(&add, "wifi-sec.wep-key-type");
        strv_append(&add, "1");
    }
    status = capture(add, NULL, &err);
    g_strfreev(add);
    if (status) {
        result = wifi_failed("wifi-connect", status < 0 ? "nmcli could not be run" : err);
    } else {
        g_free(err);
        char *secret = g_strdup_printf("802-11-wireless-security.%s:%s\n", wep ? "wep-key0" : "psk", key);
        char **up = strv_new("nmcli", "--wait", wifi_wait(), "connection", "up", "uuid", uuid, "passwd-file",
                             "/dev/stdin", NULL);
        status = wifi_up_with_key(up, secret, uuid, atoi(wifi_wait()), &err);
        g_strfreev(up);
        memset(secret, 0, strlen(secret));
        g_free(secret);
        if (status == WIFI_KEY_REFUSED) {
            /* 5: the key was not accepted; the profile with it goes (below). */
            log_("wifi-connect: the access point did not accept the key");
            nmcli(NULL, NULL, "connection", "down", "uuid", uuid, NULL);
            result = 5;
        } else
            result = wifi_result(status, err);
        if (!result)
            nmcli(NULL, NULL, "connection", "modify", "uuid", uuid, "connection.autoconnect", "yes", NULL);
        else if (result != 4)
            /* Only what this attempt made, and only when it failed for certain. */
            nmcli(NULL, NULL, "connection", "delete", "uuid", uuid, NULL);
    }
    memset(key, 0, strlen(key));
    g_free(key);
    g_free(uuid);
    g_free(err);
    return result;
}

/* The active connection of the network goes down by its UUID: its profile
 * need not have the SSID as its name. */
static int wifi_disconnect(const char *ssid)
{
    char **active = wifi_profiles(ssid, true, false), *err = NULL;
    int result = 0;
    if (!active[0])
        result = wifi_failed("wifi-disconnect", "no active connection of this network");
    for (char **uuid = active; *uuid; uuid++) {
        if (nmcli(NULL, &err, "connection", "down", "uuid", *uuid, NULL))
            result = wifi_failed("wifi-disconnect", err);
        g_free(err);
    }
    g_strfreev(active);
    return result;
}

static int wifi_autoconnect(const char *ssid, const char *value)
{
    char **active = wifi_profiles(ssid, true, false), *err = NULL;
    int result = active[0] ? 0 : wifi_failed("wifi-autoconnect", "no active connection of this network");
    for (char **uuid = active; *uuid; uuid++) {
        if (nmcli(NULL, &err, "connection", "modify", "uuid", *uuid, "connection.autoconnect", value, NULL))
            result = wifi_failed("wifi-autoconnect", err);
        g_free(err);
    }
    g_strfreev(active);
    return result;
}

static int wifi_active(void)
{
    char **active = wifi_profiles(NULL, true, true);
    for (char **ssid = active; *ssid; ssid++)
        printf("%s\n", *ssid);
    g_strfreev(active);
    return 0;
}

/* The access points that the interface sees, a line each into PATH: signal
 * (percent), channel, rate (Mbit/s), BSSID, whether the network has a saved
 * profile, its SSID in hexadecimal and what protects it (nmcli's words, none
 * for an open network). A hidden network has no name to show: left out. */
static int wifi_list(const char *interface, const char *path, bool scan)
{
    char *out = NULL, *err = NULL;
    if (nmcli(&out, &err, "-t", "-f", "SIGNAL,CHAN,RATE,SSID-HEX,BSSID,SECURITY", "device", "wifi", "list", "ifname",
              interface, "--rescan", scan ? "yes" : "no", NULL)) {
        int result = wifi_failed("wifi-list", err);
        g_free(out);
        g_free(err);
        return result;
    }
    char **saved = wifi_profiles(NULL, false, false), **lines = g_strsplit(out, "\n", -1);
    GHashTable *known = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (char **ssid = saved; *ssid; ssid++) {
        GString *hex = g_string_new(NULL);
        for (const char *p = *ssid; *p; p++)
            g_string_append_printf(hex, "%02X", (unsigned char)*p);
        g_hash_table_add(known, g_string_free(hex, FALSE));
    }
    GString *text = g_string_new(NULL);
    for (char **line = lines; *line; line++) {
        /* only the BSSID has colons of its own, after a backslash */
        char **parts = g_strsplit(*line, ":", 5);
        if (g_strv_length(parts) == 5 && *parts[3]) {
            GString *bssid = g_string_new(NULL);
            const char *p = parts[4];
            for (; *p && *p != ':'; p++) {
                if (*p == '\\' && p[1])
                    p++;
                g_string_append_c(bssid, *p);
            }
            const char *security = *p ? p + 1 : "";
            g_string_append_printf(text, "%d %d %d %s %d %s %s\n", atoi(parts[0]), atoi(parts[1]), atoi(parts[2]),
                                   bssid->str, g_hash_table_contains(known, parts[3]), parts[3],
                                   strcmp(security, "--") ? security : "");
            g_string_free(bssid, TRUE);
        }
        g_strfreev(parts);
    }
    GError *error = NULL;
    bool ok = g_file_set_contents(path, text->str, -1, &error);
    if (!ok) {
        log_("wifi-list: %s", error->message);
        g_error_free(error);
    }
    g_string_free(text, TRUE);
    g_hash_table_destroy(known);
    g_strfreev(lines);
    g_strfreev(saved);
    g_free(out);
    g_free(err);
    return ok ? 0 : 1;
}

static bool bssid_word(const char *text)
{
    return strlen(text) <= 17 && strspn(text, "0123456789abcdefABCDEF:") == strlen(text);
}

static bool sleep_(const char *action)
{
    char *err;
    int status = capture_v(NULL, &err, "systemctl", action, NULL);
    if (status)
        log_("%s: %s", action, err ? g_strstrip(err) : "");
    g_free(err);
    return status == 0;
}

int main(int argc, char **argv)
{
    char **a = argv + 1;
    int n = argc - 1;
    if (n == 2 && !strcmp(a[0], "time"))
        return set_time(a[1]);
    if (n == 2 && !strcmp(a[0], "timezone"))
        return set_timezone(a[1]) ? 0 : 1;
    Input input;
    if (n >= 1 && !strcmp(a[0], "input") && input_values(a + 1, n - 1, &input))
        return set_input(&input, NULL) ? 0 : 1;
    Scroll scroll;
    if (n >= 1 && !strcmp(a[0], "scroll") && scroll_values(a + 1, n - 1, &scroll))
        return set_input(NULL, &scroll) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "scroll-status"))
        return scroll_status(a[1]) ? 0 : 1;
    if (n == 1 && !strcmp(a[0], "input-again"))
        return set_input(NULL, NULL) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "sleep") && (!strcmp(a[1], "suspend") || !strcmp(a[1], "hibernate")))
        return sleep_(a[1]) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "hostname"))
        return set_hostname(a[1]);
    if (n == 2 && !strcmp(a[0], "description"))
        return set_description(a[1]) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "ipv4-get") && uuid_word(a[1]))
        return ipv4_get(a[1]);
    if (n >= 2 && !strcmp(a[0], "ipv4-set") && uuid_word(a[1])) {
        Ipv4 values;
        if (!ipv4_values(a + 2, n - 2, &values))
            return 3;
        int status = ipv4_set(a[1], &values);
        ipv4_clear(&values);
        return status;
    }
    if (n == 3 && !strcmp(a[0], "device") && interface_word(a[1]) &&
        (!strcmp(a[2], "up") || !strcmp(a[2], "down") || !strcmp(a[2], "renew")))
        /* Connecting an active device activates its profile again: a new lease. */
        return set_device(a[1], strcmp(a[2], "down")) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "neigh-flush") && interface_word(a[1]))
        return neigh_flush(a[1]) ? 0 : 1;
    if ((n == 3 || n == 5) && !strcmp(a[0], "wifi-connect") && *a[1] && bssid_word(a[2]) &&
        (n == 3 || !strcmp(a[3], "wpa-psk") || !strcmp(a[3], "sae") || !strcmp(a[3], "none")))
        return wifi_connect(a[1], a[2], n == 5 ? a[3] : NULL, n == 5 ? a[4] : NULL);
    if (n == 2 && !strcmp(a[0], "wifi-disconnect") && *a[1])
        return wifi_disconnect(a[1]);
    if (n == 3 && !strcmp(a[0], "wifi-autoconnect") && *a[1] && (!strcmp(a[2], "yes") || !strcmp(a[2], "no")))
        return wifi_autoconnect(a[1], a[2]);
    if (n == 1 && !strcmp(a[0], "wifi-active"))
        return wifi_active();
    if (n == 3 && (!strcmp(a[0], "wifi-list") || !strcmp(a[0], "wifi-scan")) && interface_word(a[1]))
        return wifi_list(a[1], a[2], !strcmp(a[0], "wifi-scan"));
    if (n == 2 && !strcmp(a[0], "adapters"))
        return adapters(a[1]) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "ntp-status"))
        return ntp_status(a[1]) ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "ntp") && (!strcmp(a[1], "on") || !strcmp(a[1], "off")))
        return set_ntp(!strcmp(a[1], "on")) ? 0 : 1;
    if (n == 1 && !strcmp(a[0], "ntp-sync"))
        return ntp_sync() ? 0 : 1;
    if (n == 1 && !strcmp(a[0], "display"))
        return save_display(false) ? 0 : 1;
    if (n == 1 && !strcmp(a[0], "display-logoff"))
        return save_display(true) ? 0 : 1;
    if (n >= 2 && !strcmp(a[0], "display-hotplug"))
        return hotplug_display(a[1], a + 2) ? 0 : 1;
    if (n == 1 && !strcmp(a[0], "display-restore"))
        return restore_display() ? 0 : 1;
    if (n == 2 && !strcmp(a[0], "input-prefix")) {
        Input values = prefix_input(a[1], &scroll);
        return set_input(&values, &scroll) ? 0 : 1;
    }
    if (n == 1 && !strcmp(a[0], "zones")) {
        for (size_t i = 0; i < G_N_ELEMENTS(WINDOWS_ZONES); i++)
            printf("%s\n", renamed(WINDOWS_ZONES[i][1]));
        for (size_t i = 0; i < G_N_ELEMENTS(LEGACY); i++)
            printf("%s\n", renamed(LEGACY[i][1]));
        return 0;
    }
    fputs(USAGE, stderr);
    return 2;
}
