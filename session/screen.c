/* The XP and Windows 7 sessions' screen savers and lock screen, and what shares the screen
 * with them: the permission prompt.
 *
 * The supervisor owns this and sleeps on its pipes (screen_fds) and processes
 * (screen_processes) with everything else; screen_handle() then does what has
 * happened. It polls nothing, so an idle machine is not woken up.
 *
 *  - session/idle-watch.c says when the user is idle and when they come back,
 *    with the settings of XP's Display Properties or Windows 7's Screen Saver
 *    Settings (HKCU\Control Panel\Desktop in the prefix's user.reg, which is
 *    watched with inotify; the wineserver writes it within half a minute of a
 *    change).
 *  - The screen saver is the .scr the user chose, run with /s as Windows runs it.
 *  - Power Options' scheme (HKCU\Control Panel\PowerCfg, Wine patch dlls-power-options-to-linux)
 *    says when the monitor goes off (DPMS, which the X server then does) and
 *    when the system goes to standby or hibernates (systemd, through logind,
 *    which locks the screen first as for any suspend). Without a scheme the
 *    session's "dpms" setting holds and the system does not sleep. In the
 *    Windows 7 session it is the active power plan instead (HKLM's
 *    Control\Power in system.reg, Wine patch powrprof-power-plans). The times
 *    of the power source in use apply: the kernel's uevents (a netlink socket,
 *    no polling) say when a power supply changes, and plugging the charger in
 *    or pulling it out applies the other times at once.
 *  - One lock screen waits, ready but not shown (--standby), so that locking
 *    does not wait for a program to start; the next one is started when the
 *    screen is unlocked.
 *  - The polkit agent (session/polkit-agent.c) runs here too, as it must give
 *    way: its prompt holds the keyboard, so it has to be gone before a lock
 *    screen or a screen saver shows, or the password typed there would go into
 *    the hidden prompt. A problem with the agent never keeps the screen from
 *    locking. An agent that ends is started again.
 *  - The lock screen (greeter/xp-lock.c) comes up when it is asked for: by
 *    LockWorkStation (Wine patch user32-lock-work-station-request writes IPC/lock-request), by logind (lid
 *    and suspend, session/logind-watch.c) or with "On resume, password
 *    protect" behind a starting screen saver. IPC/lock exists while the screen
 *    is locked; a lock screen that dies without unlocking is started again.
 *
 * Between this and the lock screen (its stdin and stdout):
 *   to it:    start        to the waiting one: lock now, with the options after it
 *             yield        a screen saver starts over the locked screen
 *             saver-ended  the screen saver's process ended
 *             lock         lock now, also within the screen saver's grace time
 *   from it:  locked       it holds the keyboard and the pointer
 *             behind       it waits below the screen saver
 * and it exits with 0 when unlocked, 2 when it cannot work on this machine.
 *
 * Between this and the agent:
 *   to it:    hide         before a lock screen or a screen saver: end the prompt
 *             show         the screen is unlocked and no screen saver runs
 *   from it:  hidden       the prompt's process has ended
 * After 2 s without "hidden" its process group is killed, which ends the prompt.
 * It exits with 2 when another agent is registered. Started while the screen is
 * not free, it gets --hidden.
 */
#define _GNU_SOURCE
#include "screen.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <linux/netlink.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <unistd.h>

#define DESKTOP_KEY "Control Panel\\Desktop"
/* Seconds in which a screen saver can be dismissed without the password, as
 * XP's ScreenSaverGracePeriod. */
#define GRACE 5
/* Lock screens that may die in a row before one has locked anything */
#define LOCK_FAILURES 3
/* Seconds the agent has to end its prompt before it is killed */
#define HIDE_WAIT 2
#define POWER_KEY "Control Panel\\PowerCfg"
/* Windows 7's power plans (system.reg): the subgroup and setting of the
 * monitor's timeout, of sleep and of hibernation, in seconds. */
#define WIN7_POWER_KEY "System\\ControlSet001\\Control\\Power"
#define WIN7_VIDEO "7516b95f-f776-4464-8c53-06167f40cc99\\3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e"
#define WIN7_SLEEP "238c9fa8-0aad-41ed-83f4-97be242c8f20\\29f6c1db-86da-48c5-9fdb-f2b67b1f44da"
#define WIN7_HIBERNATE "238c9fa8-0aad-41ed-83f4-97be242c8f20\\9d7815a6-7ee4-497e-8888-515a05f02364"

/* Settings and power ------------------------------------------------------ */

#define POWER_SUPPLY "/sys/class/power_supply"

/* Whether DIRECTORY's power supplies (sysfs' power_supply class) have a mains
 * supply and none of them is online. */
static bool on_batteries_in(const char *directory)
{
    bool mains = false, online = false;
    DIR *d = opendir(directory);
    if (!d)
        return false;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        char *type_path = g_strdup_printf("%s/%s/type", directory, e->d_name);
        char *type = read_text(type_path);
        g_free(type_path);
        if (type && !strcmp(g_strstrip(type), "Mains")) {
            mains = true;
            char *online_path = g_strdup_printf("%s/%s/online", directory, e->d_name);
            char *value = read_text(online_path);
            g_free(online_path);
            if (value && !strcmp(g_strstrip(value), "1"))
                online = true;
            g_free(value);
        }
        g_free(type);
    }
    closedir(d);
    return mains && !online;
}

bool on_batteries(void)
{
    return on_batteries_in(POWER_SUPPLY);
}

static const char *string_value(GPtrArray *keys, const char *key, const char *name)
{
    const RegValue *v = reg_find(keys, key, name);
    return v && v->type == REG_STRING_V ? v->string : NULL;
}

/* Python's int() of a string: optional spaces and sign, digits. */
static bool parse_int(const char *text, long *out)
{
    if (!text)
        return false;
    char *copy = g_strstrip(g_strdup(text)), *end;
    errno = 0;
    long value = strtol(copy, &end, 10);
    bool ok = *copy && !*end && !errno && (g_ascii_isdigit(copy[0]) || copy[0] == '-' || copy[0] == '+');
    g_free(copy);
    if (ok)
        *out = value;
    return ok;
}

SaverSettings screen_settings(const char *prefix)
{
    char *hive = g_build_filename(prefix, "user.reg", NULL);
    GPtrArray *keys = reg_read(hive, DESKTOP_KEY, false);
    g_free(hive);
    const char *saver = string_value(keys, DESKTOP_KEY, "SCRNSAVE.EXE");
    char *name = g_strstrip(g_strdup(saver ? saver : ""));
    long timeout = 300;
    const char *text = string_value(keys, DESKTOP_KEY, "ScreenSaveTimeOut");
    if (text && !parse_int(text, &timeout))
        timeout = 300;
    const char *active = string_value(keys, DESKTOP_KEY, "ScreenSaveActive");
    if ((active && !strcmp(active, "0")) || !*name || !g_ascii_strcasecmp(name, "(none)"))
        timeout = 0;
    const char *secure = string_value(keys, DESKTOP_KEY, "ScreenSaverIsSecure");
    SaverSettings s = { name, timeout > 0 ? (int)timeout : 0, secure && !strcmp(secure, "1") };
    reg_keys_free(keys);
    return s;
}

void saver_settings_clear(SaverSettings *s)
{
    g_free(s->saver);
    s->saver = NULL;
}

static int win7_seconds(GPtrArray *keys, const char *plan, const char *setting, const char *part)
{
    char *key = g_strdup_printf(WIN7_POWER_KEY "\\user\\powerschemes\\%s\\%s", plan, setting);
    char *name = g_strdup_printf("%ssettingindex", part);
    const RegValue *v = reg_find(keys, key, name);
    g_free(key);
    if (!v) {
        char *defaults = g_strdup_printf(WIN7_POWER_KEY "\\powersettings\\%s\\defaultpowerschemevalues\\%s",
                                         setting, plan);
        v = reg_find(keys, defaults, name);
        g_free(defaults);
    }
    g_free(name);
    return v && v->type == REG_DWORD_V ? (int)v->dword : 0;
}

static bool win7_power(const char *prefix, int batteries, Power *out)
{
    char *hive = g_build_filename(prefix, "system.reg", NULL);
    GPtrArray *keys = reg_read(hive, WIN7_POWER_KEY, true);
    g_free(hive);
    const RegValue *active = reg_find(keys, WIN7_POWER_KEY "\\User\\PowerSchemes", "ActivePowerScheme");
    char *plan = NULL;
    if (active && active->type == REG_STRING_V)
        plan = g_ascii_strdown(active->string, -1);
    else if (active && active->type == REG_DWORD_V)
        plan = g_strdup_printf("%u", active->dword);
    if (!plan || !*plan) {
        g_free(plan);
        reg_keys_free(keys);
        return false;
    }
    const char *part = (batteries < 0 ? on_batteries() : batteries) ? "dc" : "ac";
    int video = win7_seconds(keys, plan, WIN7_VIDEO, part);
    int sleep = win7_seconds(keys, plan, WIN7_SLEEP, part);
    int hibernate = win7_seconds(keys, plan, WIN7_HIBERNATE, part);
    g_free(plan);
    reg_keys_free(keys);
    if (sleep)
        *out = (Power){ video, sleep, "suspend" };
    else
        *out = (Power){ video, hibernate, hibernate ? "hibernate" : "suspend" };
    return true;
}

static uint32_t u32(const guint8 *data, int offset)
{
    return data[offset] | data[offset + 1] << 8 | data[offset + 2] << 16 | (uint32_t)data[offset + 3] << 24;
}

bool screen_power(const char *prefix, int batteries, bool win7, Power *out)
{
    if (win7)
        return win7_power(prefix, batteries, out);
    char *hive = g_build_filename(prefix, "user.reg", NULL);
    GPtrArray *keys = reg_read(hive, POWER_KEY, true);
    g_free(hive);
    const char *current = string_value(keys, POWER_KEY, "CurrentPowerPolicy");
    bool digits = current && *current;
    for (const char *p = current; digits && *p; p++)
        digits = g_ascii_isdigit(*p);
    if (!digits) {
        reg_keys_free(keys);
        return false;
    }
    char *key = g_strdup_printf(POWER_KEY "\\PowerPolicies\\%s", current);
    const RegValue *policies = reg_find(keys, key, "Policies");
    g_free(key);
    if (!policies || policies->type != REG_BINARY_V || policies->binary->len < 64) {
        reg_keys_free(keys);
        return false;
    }
    const guint8 *d = policies->binary->data;
    uint32_t action_ac = u32(d, 4), action_dc = u32(d, 16);
    uint32_t idle_ac = u32(d, 28), idle_dc = u32(d, 32), video_ac = u32(d, 56), video_dc = u32(d, 60);
    reg_keys_free(keys);
    bool dc = batteries < 0 ? on_batteries() : batteries;
    uint32_t action = dc ? action_dc : action_ac, idle = dc ? idle_dc : idle_ac, video = dc ? video_dc : video_ac;
    /* PowerActionSleep, PowerActionHibernate */
    const char *name = action == 2 ? "suspend" : action == 3 ? "hibernate" : NULL;
    if (!name)
        idle = 0;
    *out = (Power){ (int)video, (int)idle, name ? name : "suspend" };
    return true;
}

static bool listed(const char *directory, const char *name)
{
    DIR *d = opendir(directory);
    if (!d)
        return false;
    bool found = false;
    struct dirent *e;
    while (!found && (e = readdir(d)))
        found = !g_ascii_strcasecmp(e->d_name, name);
    closedir(d);
    return found;
}

char *screen_program(const char *prefix, const char *path)
{
    /* ^(?:(c:\\windows)\\system32\\)?([^\\:]+)$, case-insensitive */
    const char *name = path, *windows = NULL;
    size_t windows_length = 0;
    if (!g_ascii_strncasecmp(path, "c:\\windows\\system32\\", 20)) {
        windows = path;
        windows_length = 10;
        name = path + 20;
    }
    if (!*name || strpbrk(name, "\\:"))
        return g_strdup(path);
    char *system32 = g_build_filename(prefix, "drive_c/windows/system32", NULL);
    char *syswow64 = g_build_filename(prefix, "drive_c/windows/syswow64", NULL);
    bool native = listed(system32, name), wow = listed(syswow64, name);
    g_free(system32);
    g_free(syswow64);
    if (native || !wow)
        return g_strdup(path);
    char *head = windows ? g_strndup(windows, windows_length) : g_strdup("C:\\windows");
    char *result = g_strdup_printf("%s\\syswow64\\%s", head, name);
    g_free(head);
    return result;
}

/* Commands ---------------------------------------------------------------- */

/* Whether the files are there; says which are not. */
static bool all_there(GPtrArray *needed, const char *what)
{
    GString *missing = g_string_new(NULL);
    for (guint i = 0; i < needed->len; i++)
        if (!is_file(needed->pdata[i]))
            g_string_append_printf(missing, "%s%s", missing->len ? ", " : "", (char *)needed->pdata[i]);
    bool ok = !missing->len;
    if (!ok) {
        fprintf(stderr, "no %s: missing %s\n", what, missing->str);
        fflush(stderr);
    }
    g_string_free(missing, TRUE);
    g_ptr_array_free(needed, TRUE);
    return ok;
}

char **screen_agent_command(const char *agent, const char *helper, const char *assets, const char *shell, int dpi,
                            const char *lock_request)
{
    GPtrArray *needed = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(needed, g_strdup(agent));
    /* polkit 126 and later start the helper for the prompt through this
     * socket (greeter/permission.c); the file need not be there then. */
    if (access("/run/polkit/agent-helper.socket", F_OK))
        g_ptr_array_add(needed, g_strdup(helper));
    char *manifest = g_build_filename(assets, "manifest.json", NULL);
    if (shell && !strcmp(shell, "win2k")) {
        /* Windows 2000's look (greeter/permission-w2k.c): msgina's banner, its fonts. */
        g_ptr_array_add(needed, g_build_filename(assets, "system32/msgina.dll", NULL));
        g_ptr_array_add(needed, g_build_filename(assets, "fonts/tahoma.ttf", NULL));
    } else if (is_file(manifest) && shell && !strcmp(shell, "reactos")) {
        /* ReactOS's classic look (greeter/permission-classic.c). */
        g_ptr_array_add(needed, g_build_filename(assets, "resources/credui.dll", NULL));
        g_ptr_array_add(needed, g_build_filename(assets, "fonts/tahoma.ttf", NULL));
    } else if (shell && !strcmp(shell, "win7")) {
        /* Windows 7's User Account Control look (greeter/permission-w7.c). */
        g_ptr_array_add(needed, g_build_filename(assets, "themes/Aero/aero.msstyles", NULL));
        g_ptr_array_add(needed, g_build_filename(assets, "system32/imageres.dll", NULL));
        g_ptr_array_add(needed, g_build_filename(assets, "system32/authui.dll", NULL));
    } else {
        g_ptr_array_add(needed, g_build_filename(assets, "credui/credui.dll", NULL));
        g_ptr_array_add(needed, g_build_filename(assets, "themes/Luna/luna.msstyles", NULL));
    }
    g_free(manifest);
    if (!all_there(needed, "permission prompt"))
        return NULL;
    char text[16];
    snprintf(text, sizeof(text), "%d", dpi);
    char **command = strv_new(agent, "--dpi", text, "--assets", assets, NULL);
    if (lock_request) {
        strv_append(&command, "--lock-request");
        strv_append(&command, lock_request);
    }
    return command;
}

char **screen_shell_lock_command(const char *program, const char *shell, const char *assets, const char *lang,
                                 int dpi)
{
    GPtrArray *needed = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(needed, g_build_filename(assets, !strcmp(shell, "win7") ? "system32/authui.dll"
                                                                           : "system32/msgina.dll", NULL));
    if (!all_there(needed, "lock screen"))
        return NULL;
    char text[16];
    snprintf(text, sizeof(text), "%d", dpi);
    return strv_new(program, "--shell", shell, "--assets", assets, "--lang", lang, "--dpi", text, NULL);
}

/* Helpers: children that talk in lines ------------------------------------ */

typedef struct {
    Proc *proc;
    GString *buffer;
    bool ended;      /* its stdout is at its end */
} Helper;

static Helper *helper_start(char **command, const char *log, char **env)
{
    char *banner = g_strdup_printf("\n--- start %f ---\n", wall_time());
    SpawnOptions o = { .log = log, .banner = banner, .pipe_in = true, .pipe_out = true, .new_session = true,
                       .env = env };
    Proc *p = proc_spawn(command, &o);
    g_free(banner);
    if (!p)
        return NULL;
    Helper *h = g_new0(Helper, 1);
    h->proc = p;
    h->buffer = g_string_new(NULL);
    return h;
}

static void helper_send(Helper *h, const char *word)
{
    if (h->proc->in < 0)
        return;
    char *line = g_strconcat(word, "\n", NULL);
    /* It may have exited; its exit is handled. */
    void (*old)(int) = signal(SIGPIPE, SIG_IGN);
    (void)!write(h->proc->in, line, strlen(line));
    signal(SIGPIPE, old);
    g_free(line);
}

/* The complete lines it wrote since the last call (stripped). */
static char **helper_lines(Helper *h)
{
    while (!h->ended && h->proc->out >= 0) {
        char data[4096];
        ssize_t n = read(h->proc->out, data, sizeof(data));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        if (n == 0)
            h->ended = true;
        g_string_append_len(h->buffer, data, n);
    }
    GPtrArray *lines = g_ptr_array_new();
    char *newline;
    while ((newline = memchr(h->buffer->str, '\n', h->buffer->len))) {
        char *line = g_strndup(h->buffer->str, newline - h->buffer->str);
        g_ptr_array_add(lines, g_strstrip(line));
        g_string_erase(h->buffer, 0, newline - h->buffer->str + 1);
    }
    g_ptr_array_add(lines, NULL);
    return (char **)g_ptr_array_free(lines, FALSE);
}

static bool lines_have(char **lines, const char *word)
{
    bool found = false;
    for (char **l = lines; *l; l++)
        found = found || !strcmp(*l, word);
    return found;
}

static void helper_drain(Helper *h)
{
    g_strfreev(helper_lines(h));
}

static void helper_free(Helper *h)
{
    if (!h)
        return;
    proc_free(h->proc);
    g_string_free(h->buffer, TRUE);
    g_free(h);
}

/* At most RESTARTS starts within 120 s: record one now; whether it was too many. */
static bool too_often(GArray *times, guint restarts)
{
    double now = monotonic();
    g_array_append_val(times, now);
    while (times->len && now - g_array_index(times, double, 0) > 120)
        g_array_remove_index(times, 0);
    return times->len > restarts;
}

/* The screen ------------------------------------------------------------- */

struct Screen {
    char *prefix, *ipc, *logs;
    char **env, **saver_command, **idle_command, **lock_command, **logind_command, **agent_command;
    int dpms, batteries;
    bool win7;
    Helper *idle, *logind, *lock, *standby, *agent;
    bool standby_wanted;
    GArray *standby_restarts, *agent_restarts, *idle_restarts;
    bool agent_hidden;      /* told to hide its prompt */
    Proc *saver;            /* the screen saver's process */
    int watch;              /* inotify, -1 without */
    int watch_prefix, watch_ipc, watch_logon;
    char *logon_config;     /* XP's logon options' file */
    bool logon_changed, lock_switches, no_switch;
    int uevents;            /* the kernel's uevents (netlink), -1 without */
    char *power_supply;     /* sysfs' power_supply class */
    bool dc;                /* on batteries, when batteries is -1 */
    char *sent;             /* the idle command idle-watch has */
    bool have_power;
    Power power;            /* the Power Options times it has */
    Proc *sleeper;          /* systemctl suspend or hibernate */
    bool lock_ready;        /* the lock screen reported that it is up */
    char **switch_sound_command, **return_sound_command;
    Proc *sound;
    int lock_failures;
    bool suspending;        /* logind waits for the screen to be locked */
    bool switch_wanted;     /* Switch User: the logon screen once the screen is locked */
    bool switched;          /* gone to the logon screen: the next unlock is a return */
    bool started;
    char *request, *lock_file;
};

static char **strv_copy(char **v)
{
    return v ? g_strdupv(v) : NULL;
}

Screen *screen_new(const ScreenConfig *c)
{
    Screen *s = g_new0(Screen, 1);
    s->prefix = g_strdup(c->prefix);
    s->ipc = g_strdup(c->ipc);
    s->logs = g_strdup(c->logs);
    s->env = strv_copy(c->env);
    s->saver_command = strv_copy(c->saver_command);
    s->idle_command = strv_copy(c->idle_command);
    s->lock_command = strv_copy(c->lock_command);
    s->switch_sound_command = strv_copy(c->switch_sound_command);
    s->return_sound_command = strv_copy(c->return_sound_command);
    s->logind_command = strv_copy(c->logind_command);
    s->agent_command = strv_copy(c->agent_command);
    s->dpms = c->dpms;
    s->win7 = c->win7;
    s->batteries = c->batteries;
    s->power_supply = g_strdup(c->power_supply ? c->power_supply : POWER_SUPPLY);
    s->uevents = -1;
    s->standby_wanted = c->standby;
    s->standby_restarts = g_array_new(FALSE, FALSE, sizeof(double));
    s->agent_restarts = g_array_new(FALSE, FALSE, sizeof(double));
    s->idle_restarts = g_array_new(FALSE, FALSE, sizeof(double));
    s->watch = s->watch_logon = -1;
    s->logon_config = g_strdup(c->logon_config);
    s->lock_switches = c->lock_switches;
    s->no_switch = c->no_switch;
    s->request = g_build_filename(c->ipc, "lock-request", NULL);
    s->lock_file = g_build_filename(c->ipc, "lock", NULL);
    return s;
}

static char *log_path(Screen *s, const char *name)
{
    return g_build_filename(s->logs, name, NULL);
}

static void say(const char *message)
{
    printf("%s\n", message);
    fflush(stdout);
}

static void start_idle(Screen *s);
static void start_agent(Screen *s);
static void start_standby(Screen *s);
static void apply_settings(Screen *s);
static void request_lock(Screen *s);
static void switch_user(Screen *s);
static void locked(Screen *s);
static void handle_lock(Screen *s);
static void handle_standby(Screen *s);
static void handle_idle(Screen *s);
static void handle_agent(Screen *s);

/* The kernel's uevents (as udev gets them), or -1. Each says what changed in
 * which subsystem; they come when a device does, not on a timer. */
static int uevent_socket(void)
{
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    struct sockaddr_nl address = { .nl_family = AF_NETLINK, .nl_groups = 1 };
    if (fd >= 0 && bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        close(fd);
        fd = -1;
    }
    if (fd < 0)
        printf("no uevents (%s): Power Options keep the power source of the logon\n", strerror(errno)), fflush(stdout);
    return fd;
}

/* Whether a power supply changed in the uevents that came since the last call:
 * the kernel's own (from port 0) with SUBSYSTEM=power_supply. A full queue
 * (ENOBUFS) may have dropped one. */
static bool power_supply_changed(Screen *s)
{
    bool changed = false;
    char buffer[8192];
    for (;;) {
        struct sockaddr_nl from;
        socklen_t length = sizeof(from);
        ssize_t n = recvfrom(s->uevents, buffer, sizeof(buffer) - 1, 0, (struct sockaddr *)&from, &length);
        if (n < 0) {
            if (errno == ENOBUFS) {
                changed = true;
                continue;
            }
            return changed;
        }
        if (length != sizeof(from) || from.nl_pid != 0)
            continue;
        buffer[n] = 0;
        for (char *field = buffer; field < buffer + n; field += strlen(field) + 1)
            if (!strcmp(field, "SUBSYSTEM=power_supply"))
                changed = true;
    }
}

/* A power supply changed: when the machine went from mains to batteries or
 * back, the other times of the scheme apply. A battery's own changes (its
 * charge) change nothing. */
static void power_changed(Screen *s)
{
    bool dc = on_batteries_in(s->power_supply);
    if (dc == s->dc)
        return;
    s->dc = dc;
    say(dc ? "running on batteries" : "plugged in");
    apply_settings(s);
}

void screen_start(Screen *s)
{
    if (s->started)
        return;
    s->started = true;
    unlink(s->request);
    s->watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (s->watch >= 0) {
        s->watch_prefix = inotify_add_watch(s->watch, s->prefix, IN_CLOSE_WRITE | IN_MOVED_TO);
        s->watch_ipc = inotify_add_watch(s->watch, s->ipc, IN_CLOSE_WRITE | IN_MOVED_TO);
        if (s->logon_config) {
            char *folder = g_path_get_dirname(s->logon_config);
            s->watch_logon = inotify_add_watch(s->watch, folder, IN_CLOSE_WRITE | IN_MOVED_TO);
            g_free(folder);
        }
    }
    if (s->batteries < 0) {
        s->dc = on_batteries_in(s->power_supply);
        s->uevents = uevent_socket();
    }
    if (s->idle_command)
        start_idle(s);
    if (s->logind_command && s->lock_command) {
        char *log = log_path(s, "logind.log");
        s->logind = helper_start(s->logind_command, log, s->env);
        g_free(log);
    }
    start_agent(s);
    start_standby(s);
}

static void helpers(Screen *s, Helper **out, int *n)
{
    *n = 0;
    Helper *all[] = { s->idle, s->logind, s->lock, s->standby, s->agent };
    for (int i = 0; i < 5; i++)
        if (all[i])
            out[(*n)++] = all[i];
}

void screen_fds(Screen *s, GArray *fds)
{
    if (s->watch >= 0)
        g_array_append_val(fds, s->watch);
    if (s->uevents >= 0)
        g_array_append_val(fds, s->uevents);
    Helper *h[5];
    int n;
    helpers(s, h, &n);
    for (int i = 0; i < n; i++)
        if (!h[i]->ended && h[i]->proc->out >= 0)
            g_array_append_val(fds, h[i]->proc->out);
}

bool screen_processes(Screen *s, GPtrArray *procs)
{
    Helper *h[5];
    int n;
    bool ended = false;
    helpers(s, h, &n);
    for (int i = 0; i < n; i++) {
        g_ptr_array_add(procs, h[i]->proc);
        ended = ended || proc_poll(h[i]->proc);
    }
    if (s->saver) {
        g_ptr_array_add(procs, s->saver);
        ended = ended || proc_poll(s->saver);
    }
    return ended;
}

/* The names of the files written or renamed into the watched directories since the last call. */
static void changed_files(Screen *s, bool *registry, bool *request)
{
    *registry = *request = false;
    if (s->watch < 0)
        return;
    char buffer[65536] __attribute__((aligned(__alignof__(struct inotify_event))));
    for (;;) {
        ssize_t n = read(s->watch, buffer, sizeof(buffer));
        if (n <= 0)
            return;
        for (char *p = buffer; p < buffer + n;) {
            struct inotify_event *e = (struct inotify_event *)p;
            if (e->len) {
                if (e->wd == s->watch_prefix && (!strcmp(e->name, "user.reg") || !strcmp(e->name, "system.reg")))
                    *registry = true;
                if (e->wd == s->watch_ipc && !strcmp(e->name, "lock-request"))
                    *request = true;
                if (e->wd == s->watch_logon) {
                    char *name = g_path_get_basename(s->logon_config);
                    s->logon_changed = s->logon_changed || !strcmp(e->name, name);
                    g_free(name);
                }
            }
            p += sizeof(struct inotify_event) + e->len;
        }
    }
}

void screen_handle(Screen *s)
{
    if (!s->started)
        return;
    bool registry, request;
    changed_files(s, &registry, &request);
    if (registry)
        apply_settings(s);
    if (s->uevents >= 0 && power_supply_changed(s))
        power_changed(s);
    if (request && is_file(s->request)) {
        char *text = NULL;
        g_file_get_contents(s->request, &text, NULL, NULL);
        unlink(s->request);
        /* "switch" (Wine's WinStationDisconnect, Windows 7's Switch User):
         * locked first, then the display manager's logon screen. With XP's
         * Fast User Switching and its Welcome screen a lock (Win+L) is the same,
         * as on XP: the Welcome screen with every account. */
        if (!s->no_switch && (s->lock_switches || (text && g_str_has_prefix(text, "switch"))))
            s->switch_wanted = true;
        g_free(text);
        request_lock(s);
        if (s->switch_wanted && s->lock && s->lock_ready)
            switch_user(s);
    }
    if (s->logind) {
        char **lines = helper_lines(s->logind);
        for (char **l = lines; *l; l++)
            if (!strcmp(*l, "lock")) {
                s->suspending = true;
                request_lock(s);
            } else if (!strcmp(*l, "unlock") && s->lock) {
                /* Back from Switch User: the logon screen has checked the password. */
                helper_send(s->lock, "unlock");
            }
        g_strfreev(lines);
        if (proc_poll(s->logind->proc)) {
            say("logind-watch exited: no lock on suspend; see logind.log");
            helper_free(s->logind);
            s->logind = NULL;
            s->suspending = false;
        }
    }
    if (s->sleeper && proc_poll(s->sleeper)) {
        proc_free(s->sleeper);
        s->sleeper = NULL;
    }
    if (s->saver && proc_poll(s->saver)) {
        proc_free(s->saver);
        s->saver = NULL;
        if (s->lock)
            helper_send(s->lock, "saver-ended");
    }
    if (s->lock)
        handle_lock(s);
    if (s->standby)
        handle_standby(s);
    if (s->idle)
        handle_idle(s);
    /* Last, when it is known what the screen shows now. */
    if (s->agent)
        handle_agent(s);
}

/* SIGTERM, then SIGKILL after three seconds (screen.py's halting). */
static void halting(Proc *p)
{
    if (proc_poll(p))
        return;
    kill(p->pid, SIGTERM);
    if (!proc_wait(p, 3)) {
        kill(p->pid, SIGKILL);
        proc_wait(p, -1);
    }
}

bool screen_logon_changed(Screen *s)
{
    bool changed = s->logon_changed;
    s->logon_changed = false;
    return changed;
}

void screen_set_logon(Screen *s, char **lock_command, bool standby, bool no_switch)
{
    /* A lock screen kept waiting is of the old kind. */
    if (s->standby) {
        halting(s->standby->proc);
        helper_free(s->standby);
        s->standby = NULL;
    }
    g_strfreev(s->lock_command);
    s->lock_command = strv_copy(lock_command);
    s->standby_wanted = standby;
    s->no_switch = no_switch;
    if (s->started)
        start_standby(s);
}

void screen_stop_saving(Screen *s)
{
    if (s->idle) {
        halting(s->idle->proc);
        helper_free(s->idle);
        s->idle = NULL;
    }
    g_strfreev(s->idle_command);
    s->idle_command = NULL;
}

void screen_close(Screen *s, void (*halt)(Proc **procs, int count))
{
    GPtrArray *procs = g_ptr_array_new();
    screen_processes(s, procs);
    if (procs->len)
        halt((Proc **)procs->pdata, procs->len);
    g_ptr_array_free(procs, TRUE);
    helper_free(s->idle);
    helper_free(s->logind);
    helper_free(s->lock);
    helper_free(s->standby);
    helper_free(s->agent);
    proc_free(s->saver);
    s->idle = s->logind = s->lock = s->standby = s->agent = NULL;
    s->saver = NULL;
    if (s->watch >= 0) {
        close(s->watch);
        s->watch = -1;
    }
    if (s->uevents >= 0) {
        close(s->uevents);
        s->uevents = -1;
    }
    unlink(s->lock_file);
    s->started = false;
}

void screen_free(Screen *s)
{
    if (!s)
        return;
    g_free(s->prefix);
    g_free(s->ipc);
    g_free(s->logs);
    g_strfreev(s->env);
    g_strfreev(s->saver_command);
    g_strfreev(s->idle_command);
    g_strfreev(s->lock_command);
    g_strfreev(s->switch_sound_command);
    g_strfreev(s->return_sound_command);
    proc_free(s->sound);
    g_strfreev(s->logind_command);
    g_strfreev(s->agent_command);
    g_array_free(s->standby_restarts, TRUE);
    g_array_free(s->agent_restarts, TRUE);
    g_array_free(s->idle_restarts, TRUE);
    g_free(s->sent);
    proc_free(s->sleeper);
    g_free(s->request);
    g_free(s->lock_file);
    g_free(s->logon_config);
    g_free(s->power_supply);
    g_free(s);
}

/* Idle time and screen saver ---------------------------------------------- */

static void start_idle(Screen *s)
{
    char *log = log_path(s, "idle-watch.log");
    s->idle = helper_start(s->idle_command, log, s->env);
    g_free(log);
    g_free(s->sent);
    s->sent = NULL;
    s->have_power = false;
    if (!s->idle)
        printf("cannot start idle-watch: %s\n", strerror(errno)), fflush(stdout);
    apply_settings(s);
}

static void apply_settings(Screen *s)
{
    SaverSettings current = screen_settings(s->prefix);
    if (!s->idle) {
        saver_settings_clear(&current);
        return;
    }
    Power scheme;
    if (!screen_power(s->prefix, s->batteries < 0 ? s->dc : s->batteries, s->win7, &scheme))
        scheme = (Power){ s->dpms, 0, "suspend" };
    bool same = s->have_power && scheme.video == s->power.video && scheme.sleep == s->power.sleep &&
                !strcmp(scheme.action, s->power.action);
    if (!same) {
        char word[64];
        if (!s->have_power || scheme.video != s->power.video) {
            snprintf(word, sizeof(word), "dpms %d", scheme.video);
            helper_send(s->idle, word);
        }
        if (!s->have_power || scheme.sleep != s->power.sleep) {
            snprintf(word, sizeof(word), "sleep %d", scheme.sleep);
            helper_send(s->idle, word);
        }
        s->power = scheme;
        s->have_power = true;
    }
    char *command = current.timeout ? g_strdup_printf("idle %d", current.timeout) : g_strdup("off");
    if (!s->sent || strcmp(command, s->sent)) {
        /* Only a change: a new time starts idle-watch's report afresh. */
        g_free(s->sent);
        s->sent = g_strdup(command);
        helper_send(s->idle, command);
    }
    g_free(command);
    saver_settings_clear(&current);
}

static void hide_agent(Screen *s);
static void start_lock(Screen *s, bool behind, int grace);

static void power_sleep(Screen *s, const char *action)
{
    /* Power Options' standby or hibernation, through logind: it locks the
     * screen first (logind-watch) and refuses what the machine cannot do. */
    char *log = log_path(s, "power.log");
    char *banner = g_strdup_printf("%f %s\n", wall_time(), action);
    char **command = strv_new("systemctl", action, NULL);
    SpawnOptions o = { .log = log, .banner = banner, .new_session = true, .env = s->env };
    /* Not waited for: logind asks this loop to lock the screen first. */
    s->sleeper = proc_spawn(command, &o);
    if (!s->sleeper) {
        FILE *f = fopen(log, "a");
        if (f) {
            fprintf(f, "%s\n", strerror(errno));
            fclose(f);
        }
    }
    g_strfreev(command);
    g_free(banner);
    g_free(log);
}

static void start_saver(Screen *s)
{
    /* idle-watch reports "idle" once until the user comes back, so a screen
     * saver that ends by itself is not started again before that. */
    SaverSettings current = screen_settings(s->prefix);
    if (s->saver || !current.timeout) {
        saver_settings_clear(&current);
        return;
    }
    hide_agent(s);
    if (s->lock)
        helper_send(s->lock, "yield");
    else if (current.secure && s->lock_command)
        start_lock(s, true, GRACE);
    char *log = log_path(s, "screensaver.log");
    char *banner = g_strdup_printf("\n--- %s %f ---\n", current.saver, wall_time());
    char **command = g_strdupv(s->saver_command);
    char *program = screen_program(s->prefix, current.saver);
    strv_append(&command, program);
    strv_append(&command, "/s");
    g_free(program);
    SpawnOptions o = { .log = log, .banner = banner, .new_session = true, .env = s->env };
    s->saver = proc_spawn(command, &o);
    if (!s->saver) {
        FILE *f = fopen(log, "a");
        if (f) {
            fprintf(f, "%s\n", strerror(errno));
            fclose(f);
        }
        if (s->lock)
            helper_send(s->lock, "saver-ended");
    }
    g_strfreev(command);
    g_free(banner);
    g_free(log);
    saver_settings_clear(&current);
}

static void handle_idle(Screen *s)
{
    char **lines = helper_lines(s->idle);
    for (char **l = lines; *l; l++) {
        if (!strcmp(*l, "idle"))
            start_saver(s);
        else if (!strcmp(*l, "sleep") && s->have_power && s->power.sleep)
            power_sleep(s, s->power.action);
    }
    g_strfreev(lines);
    if (proc_poll(s->idle->proc)) {
        helper_free(s->idle);
        s->idle = NULL;
        if (too_often(s->idle_restarts, 3))
            say("idle-watch keeps exiting: no screen saver; see idle-watch.log");
        else
            start_idle(s);
    }
}

/* Lock screen ------------------------------------------------------------- */

static void unlocked(Screen *s);

static void sound(Screen *s, char **command);

/* The display manager's logon screen beside the locked session (LightDM's
 * dm-tool, as the lock screens' Switch User button runs it). */
static void switch_user(Screen *s)
{
    s->switch_wanted = false;
    char *tool = g_find_program_in_path("dm-tool");
    if (!tool) {
        say("no dm-tool: Switch User only locks the screen");
        return;
    }
    if (s->lock && g_str_has_suffix(s->lock_command[0], "xp-lock"))
        helper_send(s->lock, "switch"); /* one that was there already */
    sound(s, s->switch_sound_command);
    s->switched = true;
    char *argv[] = {tool, "switch-to-greeter", NULL};
    GError *error = NULL;
    if (!g_spawn_async(NULL, argv, s->env, G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL,
                       &error)) {
        printf("cannot run dm-tool: %s\n", error->message);
        fflush(stdout);
        g_error_free(error);
    }
    g_free(tool);
}

static void request_lock(Screen *s)
{
    if (!s->lock_command)
        locked(s);
    else if (s->lock) {
        helper_send(s->lock, "lock");
        if (s->lock_ready)
            locked(s);
    } else {
        s->lock_failures = 0;
        start_lock(s, s->saver != NULL, 0);
    }
}

/* Whether the lock screen is to be black, as the logon screen takes over next:
 * XP's own lock screen can. */
static bool lock_for_switch(Screen *s)
{
    if (!s->switch_wanted || !g_str_has_suffix(s->lock_command[0], "xp-lock"))
        return false;
    char *tool = g_find_program_in_path("dm-tool");
    g_free(tool);
    return tool != NULL;
}

static void start_lock(Screen *s, bool behind, int grace)
{
    bool switching = lock_for_switch(s);
    hide_agent(s); /* first: nothing else may be reading the keyboard */
    s->lock_ready = false;
    write_atomic(s->lock_file, "locked\n", NULL);
    char grace_text[16];
    snprintf(grace_text, sizeof(grace_text), "%d", grace);
    Helper *waiting = s->standby;
    s->standby = NULL;
    if (waiting) {
        if (!proc_poll(waiting->proc)) {
            /* Should it die now, handle_lock starts another. */
            char *word = g_strdup_printf("start --grace %s%s%s", grace_text, behind ? " --behind" : "",
                                         switching ? " --switch" : "");
            helper_send(waiting, word);
            g_free(word);
            s->lock = waiting;
            return;
        }
        helper_free(waiting);
    }
    char **command = g_strdupv(s->lock_command);
    strv_append(&command, "--grace");
    strv_append(&command, grace_text);
    if (behind)
        strv_append(&command, "--behind");
    if (switching)
        strv_append(&command, "--switch");
    char *log = log_path(s, "lock.log");
    s->lock = helper_start(command, log, s->env);
    g_free(log);
    g_strfreev(command);
    if (!s->lock) {
        printf("cannot start the lock screen: %s\n", strerror(errno));
        fflush(stdout);
        unlocked(s);
    }
}

/* The sound of a user switch or the return from one, unless the one before it
 * is still playing. A plain lock or unlock has none, as XP. */
static void sound(Screen *s, char **command)
{
    if (!command)
        return;
    if (s->sound) {
        if (!proc_poll(s->sound))
            return;
        proc_free(s->sound);
        s->sound = NULL;
    }
    SpawnOptions o = { .new_session = true, .env = s->env };
    s->sound = proc_spawn(command, &o);
}

static void handle_lock(Screen *s)
{
    bool ended = proc_poll(s->lock->proc); /* first, so that its last lines are read below */
    char **lines = helper_lines(s->lock);
    for (char **l = lines; *l; l++)
        if (!strcmp(*l, "locked") || !strcmp(*l, "behind")) {
            s->lock_ready = true;
            s->lock_failures = 0;
            locked(s);
            if (s->switch_wanted)
                switch_user(s);
        }
    g_strfreev(lines);
    if (!ended)
        return;
    int status = s->lock->proc->status;
    helper_free(s->lock);
    s->lock = NULL;
    if (status == 0) {
        if (s->switched)
            sound(s, s->return_sound_command);
        s->switched = false;
        unlocked(s);
    }
    else if (status == 2) {
        s->standby_wanted = false;
        say("the lock screen cannot work here; see lock.log");
        unlocked(s);
    } else {
        /* It died with the screen locked, or on its way there. */
        if (!s->lock_ready)
            s->lock_failures++;
        if (s->lock_failures < LOCK_FAILURES) {
            printf("the lock screen ended with status %d: starting it again\n", status);
            fflush(stdout);
            start_lock(s, s->saver != NULL, 0);
        } else {
            say("the lock screen keeps failing: giving up; see lock.log");
            unlocked(s);
        }
    }
}

static void unlocked(Screen *s)
{
    unlink(s->lock_file);
    locked(s); /* nothing left to wait for */
    start_standby(s);
}

static void start_standby(Screen *s)
{
    /* A lock screen for the next time, ready but not shown. */
    if (!(s->standby_wanted && s->lock_command) || s->standby || s->lock)
        return;
    char **command = g_strdupv(s->lock_command);
    strv_append(&command, "--standby");
    char *log = log_path(s, "lock.log");
    s->standby = helper_start(command, log, s->env);
    if (!s->standby) {
        printf("cannot start the lock screen ahead: %s\n", strerror(errno));
        fflush(stdout);
    }
    g_free(log);
    g_strfreev(command);
}

static void handle_standby(Screen *s)
{
    bool ended = proc_poll(s->standby->proc);
    helper_drain(s->standby); /* it has nothing to say; this notices the end of its stdout */
    if (!ended)
        return;
    int status = s->standby->proc->status;
    helper_free(s->standby);
    s->standby = NULL;
    /* Without one, a lock screen is started when it is asked for. */
    if (too_often(s->standby_restarts, 3) || status == 2) {
        s->standby_wanted = false;
        printf("the waiting lock screen ended with status %d: none is kept; see lock.log\n", status);
        fflush(stdout);
    } else
        start_standby(s);
}

/* Permission prompt ------------------------------------------------------- */

static void start_agent(Screen *s)
{
    if (!s->agent_command)
        return;
    s->agent_hidden = s->lock || s->saver;
    char **command = g_strdupv(s->agent_command);
    if (s->agent_hidden)
        strv_append(&command, "--hidden");
    char *log = log_path(s, "polkit.log");
    s->agent = helper_start(command, log, s->env);
    g_free(log);
    g_strfreev(command);
    if (!s->agent) {
        printf("cannot start the polkit agent: no permission prompt: %s\n", strerror(errno));
        fflush(stdout);
        g_strfreev(s->agent_command);
        s->agent_command = NULL;
    }
}

static void kill_agent(Screen *s)
{
    /* The agent and its prompt, which is in the agent's process group. */
    kill(-s->agent->proc->pid, SIGKILL);
    proc_wait(s->agent->proc, -1);
}

static void hide_agent(Screen *s)
{
    /* Have the agent end its prompt, and return once that is gone, after
     * HIDE_WAIT seconds at the latest. */
    if (!s->agent || s->agent_hidden)
        return;
    s->agent_hidden = true;
    helper_drain(s->agent); /* nothing old is taken for the answer */
    helper_send(s->agent, "hide");
    double deadline = monotonic() + HIDE_WAIT;
    for (;;) {
        char **lines = helper_lines(s->agent);
        bool hidden = lines_have(lines, "hidden");
        g_strfreev(lines);
        if (hidden)
            return;
        double left = deadline - monotonic();
        if (proc_poll(s->agent->proc) || left <= 0) {
            if (left <= 0)
                say("the polkit agent does not hide its prompt: killed");
            kill_agent(s);
            return;
        }
        /* Briefly: the agent may end and leave its stdout to its prompt. */
        if (!s->agent->ended && s->agent->proc->out >= 0) {
            struct pollfd fd = { s->agent->proc->out, POLLIN, 0 };
            poll(&fd, 1, (int)ceil(fmin(left, 0.05) * 1000));
        } else
            usleep((useconds_t)(fmin(left, 0.05) * 1e6));
    }
}

static void handle_agent(Screen *s)
{
    bool ended = proc_poll(s->agent->proc);
    helper_drain(s->agent); /* a late "hidden"; this notices the end of its stdout */
    if (!ended) {
        if (s->agent_hidden && !s->lock && !s->saver) {
            s->agent_hidden = false;
            helper_send(s->agent, "show");
        }
        return;
    }
    int status = s->agent->proc->status;
    kill_agent(s); /* a prompt it left behind */
    helper_free(s->agent);
    s->agent = NULL;
    bool often = too_often(s->agent_restarts, 3);
    if (status == 2) {
        say("another polkit agent is registered: no permission prompt until the next logon; see polkit.log");
        g_strfreev(s->agent_command);
        s->agent_command = NULL;
    } else if (often) {
        printf("the polkit agent keeps ending (status %d): no permission prompt until the next logon; "
               "see polkit.log\n", status);
        fflush(stdout);
        g_strfreev(s->agent_command);
        s->agent_command = NULL;
    } else
        start_agent(s);
}

static void locked(Screen *s)
{
    /* Let logind suspend the machine, if it waits for the lock. */
    if (s->suspending && s->logind)
        helper_send(s->logind, "locked");
    s->suspending = false;
}

/* For tests/screen_guard.py ------------------------------------------------ */

int screen_test_fds(Screen *s, int *fds, int size)
{
    GArray *a = g_array_new(FALSE, FALSE, sizeof(int));
    screen_fds(s, a);
    int n = MIN((int)a->len, size);
    memcpy(fds, a->data, n * sizeof(int));
    g_array_free(a, TRUE);
    return n;
}

int screen_test_pid(Screen *s, const char *which)
{
    Helper *h = !strcmp(which, "idle") ? s->idle : !strcmp(which, "lock") ? s->lock
              : !strcmp(which, "standby") ? s->standby : !strcmp(which, "agent") ? s->agent : NULL;
    if (h)
        return h->proc->pid;
    if (!strcmp(which, "saver") && s->saver)
        return s->saver->pid;
    return 0;
}

static void halt_each(Proc **procs, int count)
{
    for (int i = 0; i < count; i++)
        halting(procs[i]);
}

void screen_test_close(Screen *s)
{
    screen_close(s, halt_each);
}

void screen_test_power_changed(Screen *s)
{
    power_changed(s);
}
