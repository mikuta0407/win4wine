/* Session supervisor with shell readiness checks and bounded recovery.
 *
 *   supervisor [--config ~/.config/win4wine/session.json]
 *
 * In the X11 session it starts bridge-wm; in the Wayland session
 * (xp-shell-wayland-session) win4wine's labwc is the window manager, runs
 * this as its session command and gives the IPC directory in WIN4WINE_IPC.
 *
 * It starts the shell's Wine programs (the proxy and the shell), waits until
 * the shell's taskbar is there, starts the session's helpers, starts the
 * shell again when it fails (or Wine's own explorer after too many
 * failures), and ends the session after the shell's log off, shut down or
 * restart. The screen savers, the lock screen and the permission prompt are
 * session/screen.c's. */
#define _GNU_SOURCE
#include "dpi.h"
#include "logoff.h"
#include "prefix-update.h"
#include "screen.h"
#include "shells.h"
#include "w4w.h"
#include "xsettings.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <glob.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <xcb/randr.h>
#include <xcb/xcb.h>
#include <xcb/xcbext.h>

#ifndef PR_SET_THP_DISABLE
#define PR_SET_THP_DISABLE 41
#endif

/* Seconds the shut-down screen waits for the system to end the session (compositor) */
#define POWER_OFF_WAIT 60
/* How long the started shell's taskbar may be away before the shell counts as
 * failed. A program that changes the display mode (a full-screen game going
 * to 640x480) leaves the taskbar outside the new screen for a moment, and
 * Wine unmaps a window that is wholly outside it until Explorer moves it in. */
#define TASKBAR_GRACE 10
/* A shell that is not ready after readiness_timeout may go on starting while
 * the login uses this share of a CPU, looked at every so many seconds, and for
 * this many seconds in all. */
#define PROGRESS_CPU 0.1
#define PROGRESS_INTERVAL 10
#define READINESS_LIMIT 300
/* An X11 WM that ends is started again this many times within this many seconds */
#define WM_RESTARTS 3
#define WM_RESTART_WINDOW 60
/* The lock screen checks the password with this PAM service (greeter/install.sh) */
#define LOCK_PAM "/etc/pam.d/win4wine-lock"
/* polkit's setuid helper checks the password for the permission prompt (package polkitd) */
#define POLKIT_HELPER "/usr/lib/polkit-1/polkit-agent-helper-1"
/* The prefix tools, in Go (w4w/; scripts/setup.sh builds them) */
#define W4W ".local/bin/w4w"

typedef void (*Task)(void);
typedef struct {
    double when;
    Task task;
} Due;

static struct {
    Json *config;
    const Shell *shell;
    char *root;
    char *wine, *prefix, *state, *ipc, *request, *shell_ended, *proxy;
    char *template; /* the shell's own prefix, when PREFIX is the one that all shells share */
    char *config_path;
    char *language_notice; /* why the shell will not start in this locale, for the recovery terminal */
    bool compositor, xp, win7, win2k, guarded;
    bool wine_waits; /* an update's Wine stays beside the one in use */
    char **env;
    GPtrArray *wine_envs;          /* char ** each */
    const char *input_method;
    int dpi;
    bool cleartype;
    Json *outputs;
    char *primary;
    char *cursor_theme;
    char *linux_font;
    bool linux_menu;
    Json *network_places, *removable;
    Proc *network, *menu, *daily, *mounter, *drive_watch, *shares, *shutdown_watch, *welcome, *wm;
    GArray *due;
    bool composite;
    bool tear_free;
    GArray *wm_starts;
    char **shutdown_command, **reboot_command;
    Screen *guard;
    bool screen_saver, lock_screen, lock_on_suspend, permission_prompt;
    int dpms;
    GPtrArray *processes;          /* Proc *, all started with spawn() */
    const char *welcome_screen;
    bool powering_off;
    volatile sig_atomic_t stopping;
    double readiness_timeout;
    int failures;
    xcb_connection_t *x;
    uint8_t randr_event;      /* RandR's first event; 0: monitors are not watched */
    GHashTable *monitors;     /* the outputs that are connected (their ids) */
    GPtrArray *plugged;       /* the names of those connected since hotplug() last ran */
    double hotplug_at;        /* when it runs; 0: not now */
    uint8_t xinput;           /* the X Input extension's opcode; 0: input devices are not watched */
    double input_at;          /* when input_again() runs; 0: not now */
    xcb_window_t root_window;
    int screen_number;
    xcb_atom_t class_atom;
    int wakeup[2];
    xcb_window_t tray_window;      /* XCB_NONE: none found */
    xcb_window_t xsettings;
    jmp_buf fatal;
} S;

static void fatal(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void fatal(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    fprintf(stderr, "supervisor: ");
    vfprintf(stderr, format, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stderr);
    longjmp(S.fatal, 1);
}

static void say(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void say(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    fputc('\n', stderr);
    va_end(ap);
    fflush(stderr);
}

static char *path(const char *first, ...) G_GNUC_NULL_TERMINATED;
static char *path(const char *first, ...)
{
    va_list ap;
    va_start(ap, first);
    char *result = g_build_filename_valist(first, &ap);
    va_end(ap);
    return result;
}

static char *bridge(const char *name)
{
    return path(S.root, ".local/bridge", name, NULL);
}

static double json_number(const Json *object, const char *key, double fallback, bool *valid)
{
    Json *v = json_get(object, key);
    *valid = true;
    if (!v)
        return fallback;
    if (v->type == J_NUMBER)
        return v->number;
    if (v->type == J_BOOL)
        return v->boolean;
    if (v->type == J_STRING) {
        char *end;
        double d = g_ascii_strtod(v->string, &end);
        if (end != v->string && !*g_strchug(end))
            return d;
    }
    *valid = false;
    return fallback;
}

/* A command list of strings from the configuration, or FALLBACK. */
static char **json_command(const Json *object, const char *key, char **fallback)
{
    Json *v = json_get(object, key);
    if (!v || v->type != J_ARRAY)
        return fallback;
    char **command = NULL;
    for (guint i = 0; i < v->items->len; i++) {
        Json *item = v->items->pdata[i];
        char *text = item->type == J_STRING ? g_strdup(item->string) : json_dump(item);
        strv_append(&command, text);
        g_free(text);
    }
    g_strfreev(fallback);
    return command;
}

/* Environment ------------------------------------------------------------- */

static char **env_set(char **env, const char *name, const char *value)
{
    return g_environ_setenv(env, name, value, TRUE);
}

/* BASE with the variables every Wine program of the shell's session needs
 * (session/shells.c, which win4wine-wine shares). */
static char **environment(char **env)
{
    char *settings = bridge("settings");
    env = shell_environment(env, S.shell, S.wine, S.prefix, json_str(S.config, "locale", NULL), settings);
    g_free(settings);
    return env;
}

/* ENV with session/app-defaults as the user's folder of X programs' defaults:
 * xterm's own fonts have no Japanese. The X resources (~/.Xresources) go before
 * these. Someone with such a folder or file of their own keeps it. */
static char **terminal_defaults(char **env)
{
    static const char *const own[] = { "XTerm", "UXTerm" };
    if (g_environ_getenv(env, "XAPPLRESDIR") || g_environ_getenv(env, "XUSERFILESEARCHPATH"))
        return env;
    for (size_t i = 0; i < G_N_ELEMENTS(own); i++) {
        char *file = path(g_get_home_dir(), own[i], NULL);
        bool there = is_file(file);
        g_free(file);
        if (there)
            return env;
    }
    char *folder = path(checkout_root(), "session/app-defaults", NULL);
    env = env_set(env, "XAPPLRESDIR", folder);
    g_free(folder);
    return env;
}

/* X ------------------------------------------------------------------------ */

static xcb_atom_t atom(const char *name)
{
    xcb_intern_atom_reply_t *r = xcb_intern_atom_reply(S.x, xcb_intern_atom(S.x, 0, strlen(name), name), NULL);
    xcb_atom_t a = r ? r->atom : XCB_NONE;
    free(r);
    return a;
}

static char *atom_name(xcb_atom_t a)
{
    xcb_get_atom_name_reply_t *r = xcb_get_atom_name_reply(S.x, xcb_get_atom_name(S.x, a), NULL);
    if (!r)
        return NULL;
    char *name = g_strndup(xcb_get_atom_name_name(r), xcb_get_atom_name_name_length(r));
    free(r);
    return name;
}

/* A property's reply (any type), or NULL when the window has none. */
static xcb_get_property_reply_t *property(xcb_window_t w, xcb_atom_t a)
{
    xcb_get_property_reply_t *r =
        xcb_get_property_reply(S.x, xcb_get_property(S.x, 0, w, a, XCB_GET_PROPERTY_TYPE_ANY, 0, 1 << 24), NULL);
    if (r && r->type == XCB_NONE) {
        free(r);
        return NULL;
    }
    return r;
}

static bool viewable(xcb_window_t w)
{
    xcb_get_window_attributes_reply_t *r =
        xcb_get_window_attributes_reply(S.x, xcb_get_window_attributes(S.x, w), NULL);
    bool v = r && r->map_state == XCB_MAP_STATE_VIEWABLE;
    free(r);
    return v;
}

static void event_mask(xcb_window_t w, uint32_t mask)
{
    xcb_change_window_attributes(S.x, w, XCB_CW_EVENT_MASK, &mask);
}

/* The root's top-level windows; *n of them. */
static xcb_window_t *top_level(int *n)
{
    xcb_query_tree_reply_t *r = xcb_query_tree_reply(S.x, xcb_query_tree(S.x, S.root_window), NULL);
    if (!r) {
        *n = 0;
        return NULL;
    }
    *n = xcb_query_tree_children_length(r);
    xcb_window_t *children = g_memdup2(xcb_query_tree_children(r), *n * sizeof(xcb_window_t));
    free(r);
    return children;
}

/* Whether an XIM server of this name is registered on the display and
 * running: its name stays in XIM_SERVERS when the server ends (a crash), but
 * the selection of that name has no owner then. */
static bool xim_server(const char *name)
{
    xcb_get_property_reply_t *r = property(S.root_window, atom("XIM_SERVERS"));
    if (!r)
        return false;
    char *wanted = g_strconcat("@server=", name, NULL);
    bool found = false;
    if (r->format == 32) {
        xcb_atom_t *atoms = xcb_get_property_value(r);
        int n = xcb_get_property_value_length(r) / 4;
        for (int i = 0; i < n && !found; i++) {
            char *atom_text = atom_name(atoms[i]);
            if (atom_text && !strcmp(atom_text, wanted)) {
                xcb_get_selection_owner_reply_t *owner =
                    xcb_get_selection_owner_reply(S.x, xcb_get_selection_owner(S.x, atoms[i]), NULL);
                found = owner && owner->owner != XCB_NONE;
                free(owner);
            }
            g_free(atom_text);
        }
    }
    g_free(wanted);
    free(r);
    return found;
}

/* Processes ----------------------------------------------------------------- */

static Proc *spawn_env(char **args, const char *name, char **env)
{
    char *log = g_strdup_printf("%s/%s.log", S.state, name);
    char *banner = g_strdup_printf("\n--- start %f ---\n", wall_time());
    SpawnOptions o = { .log = log, .banner = banner, .new_session = true, .env = env ? env : S.env };
    Proc *p = proc_spawn(args, &o);
    int e = errno;
    g_free(log);
    g_free(banner);
    if (!p) {
        errno = e;
        fatal("cannot start %s: %s", args[0], strerror(e));
    }
    g_ptr_array_add(S.processes, p);
    return p;
}

static Proc *spawn(char **args, const char *name)
{
    return spawn_env(args, name, NULL);
}

/* The child processes that have ended are reaped (no zombies). */
static void reap(void)
{
    for (guint i = 0; i < S.processes->len; i++)
        proc_poll(S.processes->pdata[i]);
}

/* End the processes' groups: SIGTERM together, then SIGKILL after three
 * seconds. At the end of a login the display manager kills what is left
 * soon; waiting for each group in turn could leave the later ones running. */
static void halt(Proc **procs, int count)
{
    GPtrArray *alive = g_ptr_array_new();
    for (int i = 0; i < count; i++)
        if (procs[i] && !proc_poll(procs[i]) && kill(-procs[i]->pid, SIGTERM) == 0)
            g_ptr_array_add(alive, procs[i]);
    double deadline = monotonic() + 3;
    for (guint i = 0; i < alive->len; i++) {
        Proc *p = alive->pdata[i];
        double left = deadline - monotonic();
        proc_wait(p, left > 0 ? left : 0);
        /* Children that ignore SIGTERM, such as Wine's start.exe waiting for
         * its program, go with the group. */
        kill(-p->pid, SIGKILL);
    }
    g_ptr_array_free(alive, TRUE);
}

static void halt1(Proc *p)
{
    halt(&p, 1);
}

/* The CPU seconds that the programs of this login have used (their control
 * group's), or -1. */
static double session_cpu(void)
{
    double used = -1;
    char *text = NULL;
    if (!g_file_get_contents("/proc/self/cgroup", &text, NULL, NULL))
        return -1;
    char **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    for (char **line = lines; *line; line++) {
        if (!g_str_has_prefix(*line, "0::"))
            continue;
        char *file = g_strconcat("/sys/fs/cgroup", *line + 3, "/cpu.stat", NULL), *stat = NULL;
        if (g_file_get_contents(file, &stat, NULL, NULL)) {
            const char *value = strstr(stat, "usage_usec ");
            if (value)
                used = g_ascii_strtod(value + strlen("usage_usec "), NULL) / 1e6;
            g_free(stat);
        }
        g_free(file);
    }
    g_strfreev(lines);
    return used;
}

/* Is a shell that is late still starting? The first start after an
 * installation can take minutes, and one that is ended begins again from
 * nothing. A shell that hangs leaves the CPU idle. */
typedef struct {
    double since, cpu;
    bool busy;
} Progress;

static bool still_starting(Progress *p)
{
    double now = monotonic();
    if (now - p->since >= PROGRESS_INTERVAL) {
        double cpu = session_cpu();
        p->busy = cpu >= 0 && p->cpu >= 0 && cpu - p->cpu > PROGRESS_CPU * (now - p->since);
        p->since = now;
        p->cpu = cpu;
    }
    return p->busy;
}

static void status_write(const char *state, const char *extra)
{
    char *t = g_strdup_printf("%.7f", wall_time());
    char *text = g_strdup_printf("{\n  \"state\": \"%s\",\n  \"time\": %s%s\n}\n", state, t, extra ? extra : "");
    char *target = path(S.state, "status.json", NULL), *tmp = path(S.state, "status.tmp", NULL);
    write_atomic(target, text, tmp);
    g_free(target);
    g_free(tmp);
    g_free(text);
    g_free(t);
}

static void status(const char *state)
{
    status_write(state, NULL);
}

/* Call each task that many seconds from now. What the desktop does not need
 * at once waits until it is up: each helper costs time of an Atom's CPU to start. */
static void later(Due *tasks, int count)
{
    g_array_set_size(S.due, 0);
    double now = monotonic();
    for (int i = 0; i < count; i++) {
        Due d = { now + tasks[i].when, tasks[i].task };
        g_array_append_val(S.due, d);
    }
}

/* Call what is due; the seconds until the next, or -1. */
static double run_due(void)
{
    double now = monotonic();
    GArray *ready = g_array_new(FALSE, FALSE, sizeof(Due));
    for (guint i = 0; i < S.due->len;) {
        Due d = g_array_index(S.due, Due, i);
        if (d.when <= now) {
            g_array_append_val(ready, d);
            g_array_remove_index(S.due, i);
        } else
            i++;
    }
    for (guint i = 0; i < ready->len; i++)
        g_array_index(ready, Due, i).task();
    g_array_free(ready, TRUE);
    if (!S.due->len)
        return -1;
    double next = INFINITY;
    for (guint i = 0; i < S.due->len; i++)
        next = fmin(next, g_array_index(S.due, Due, i).when);
    return fmax(0, next - monotonic());
}

/* The shell's files ------------------------------------------------------------ */

static Json *marker(void)
{
    char *file = path(S.prefix, S.shell->marker, NULL);
    Json *m = json_read_file(file, NULL);
    g_free(file);
    return m;
}

/* The language of the prefix's media: "language" in the XP prefix's marker
 * (w4w create; Japanese before English was supported), "lang" in the
 * ReactOS and Windows 7 prefixes' (w4w reactos, w4w win7). */
static char *language(void)
{
    Json *m = marker();
    const char *language = NULL;
    Json *v = json_get(m, "language");
    if (v && json_is_true(v) && v->type == J_STRING)
        language = v->string;
    else if ((v = json_get(m, "lang")) && json_is_true(v) && v->type == J_STRING)
        language = v->string;
    char *result = g_strdup(language ? language : "ja");
    json_free(m);
    return result;
}

/* The XP files the prefix was made from (xp-shell.json), or this checkout's. */
static char *xp_assets(void)
{
    char *file = path(S.prefix, "xp-shell.json", NULL);
    Json *m = json_read_file(file, NULL);
    g_free(file);
    Json *assets = json_get(m, "assets");
    char *result = assets && assets->type == J_STRING ? g_strdup(assets->string) : path(S.root, ".local/assets", NULL);
    json_free(m);
    return result;
}

/* The shell's files the prefix was made from: XP's (xp_assets) or, for
 * ReactOS's and Windows 7's shells, their marker's "assets". */
static char *shell_assets(void)
{
    if (S.shell->name) {
        Json *m = marker();
        Json *assets = json_get(m, "assets");
        char *result;
        if (assets && assets->type == J_STRING)
            result = g_strdup(assets->string);
        else {
            char *name = g_strdup_printf(".local/assets-%s", S.shell->name);
            result = path(S.root, name, NULL);
            g_free(name);
        }
        json_free(m);
        return result;
    }
    return xp_assets();
}

static bool find_cursor_theme(const char *name)
{
    const char *data = g_getenv("XDG_DATA_HOME");
    char *icons = data && *data ? path(data, "icons", NULL) : path(g_get_home_dir(), ".local/share/icons", NULL);
    char *candidates[] = { icons, path(g_get_home_dir(), ".icons", NULL), g_strdup("/usr/share/icons") };
    bool found = false;
    for (int i = 0; i < 3; i++) {
        char *file = path(candidates[i], name, "cursors/left_ptr", NULL);
        found = found || is_file(file);
        g_free(file);
        g_free(candidates[i]);
    }
    return found;
}

static char *xml_escape(const char *text)
{
    GString *out = g_string_new(NULL);
    for (const char *p = text; *p; p++) {
        if (*p == '&')
            g_string_append(out, "&amp;");
        else if (*p == '<')
            g_string_append(out, "&lt;");
        else if (*p == '>')
            g_string_append(out, "&gt;");
        else
            g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

/* Prefer one family for Linux applications' sans-serif text.
 *
 * The prefix's Fonts directory is added so that the XP shell's own fonts,
 * such as MS UI Gothic, serve Linux applications too. The system
 * configuration, and through it the user's, still applies. With XP's
 * ClearType, fonts are drawn in its RGB subpixel order. */
static char *font_config(void)
{
    char *directory = path(S.state, "fontconfig", NULL);
    mkdir(directory, 0700);
    char *family = xml_escape(S.linux_font);
    char *fonts = path(S.prefix, "drive_c/windows/Fonts", NULL);
    char *fonts_escaped = xml_escape(fonts);
    GString *text = g_string_new("<?xml version=\"1.0\"?>\n<!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\">\n"
                                 "<fontconfig>\n"
                                 "  <include ignore_missing=\"yes\">/etc/fonts/fonts.conf</include>\n");
    g_string_append_printf(text, "  <dir>%s</dir>\n", fonts_escaped);
    const char *generics[] = { "sans-serif", "Sans", "system-ui" };
    for (int i = 0; i < 3; i++)
        g_string_append_printf(text, "  <alias binding=\"strong\"><family>%s</family>"
                               "<prefer><family>%s</family></prefer></alias>\n", generics[i], family);
    if (!S.compositor)
        g_string_append_printf(text, "  <match target=\"pattern\"><edit name=\"dpi\" mode=\"assign\">"
                               "<double>%d</double></edit></match>\n", S.dpi);
    if (S.cleartype)
        g_string_append(text, "  <match target=\"font\"><edit name=\"rgba\" mode=\"assign\"><const>rgb</const></edit>"
                        "<edit name=\"lcdfilter\" mode=\"assign\"><const>lcddefault</const></edit></match>\n");
    g_string_append(text, "</fontconfig>\n");
    char *target = path(directory, "fonts.conf", NULL), *tmp = path(directory, "fonts.tmp", NULL);
    write_atomic(target, text->str, tmp);
    g_string_free(text, TRUE);
    g_free(tmp);
    g_free(fonts);
    g_free(fonts_escaped);
    g_free(family);
    g_free(directory);
    return target;
}

/* Input method --------------------------------------------------------------- */

/* Add the options of WANTED ("key=value" each) that CONFIG does not set, under SECTION. */
static void fcitx_option(const char *config, const char *section, const char *const *wanted)
{
    char *text = read_text(config);
    char **lines = text ? g_strsplit(text, "\n", -1) : g_new0(char *, 1);
    g_free(text);
    guint count = g_strv_length(lines);
    if (count && !*lines[count - 1]) {
        g_free(lines[count - 1]);
        lines[--count] = NULL;
    }
    GHashTable *keys = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < count; i++) {
        char *eq = strchr(lines[i], '=');
        if (eq) {
            char *key = g_strstrip(g_strndup(lines[i], eq - lines[i]));
            g_hash_table_add(keys, key);
        }
    }
    GPtrArray *missing = g_ptr_array_new();
    for (const char *const *w = wanted; *w; w++) {
        char *key = g_strndup(*w, strchr(*w, '=') - *w);
        if (!g_hash_table_contains(keys, key))
            g_ptr_array_add(missing, (gpointer)*w);
        g_free(key);
    }
    g_hash_table_destroy(keys);
    if (!missing->len) {
        g_ptr_array_free(missing, TRUE);
        g_strfreev(lines);
        return;
    }
    GPtrArray *out = g_ptr_array_new();
    if (!section) {
        g_ptr_array_extend(out, missing, NULL, NULL);
        for (guint i = 0; i < count; i++)
            g_ptr_array_add(out, lines[i]);
    } else {
        guint index = count;
        for (guint i = 0; i < count; i++)
            if (!strcmp(lines[i], section)) {
                index = i;
                break;
            }
        if (index < count) {
            for (guint i = 0; i <= index; i++)
                g_ptr_array_add(out, lines[i]);
            g_ptr_array_extend(out, missing, NULL, NULL);
            for (guint i = index + 1; i < count; i++)
                g_ptr_array_add(out, lines[i]);
        } else {
            for (guint i = 0; i < count; i++)
                g_ptr_array_add(out, lines[i]);
            g_ptr_array_add(out, (gpointer)section);
            g_ptr_array_extend(out, missing, NULL, NULL);
        }
    }
    GString *joined = g_string_new(NULL);
    for (guint i = 0; i < out->len; i++) {
        g_string_append(joined, out->pdata[i]);
        g_string_append_c(joined, '\n');
    }
    char *parent = g_path_get_dirname(config);
    g_mkdir_with_parents(parent, 0755);
    char *temporary = g_strconcat(config, ".win4wine", NULL);
    write_atomic(config, joined->str, temporary);
    g_free(temporary);
    g_free(parent);
    g_string_free(joined, TRUE);
    g_ptr_array_free(out, TRUE);
    g_ptr_array_free(missing, TRUE);
    g_strfreev(lines);
}

/* XP's IME shows its mode in the taskbar, not beside the caret.
 *
 * fcitx5 shows the input method's name at the caret when it changes or a
 * window gets the focus; for XIM clients (Wine) it then leaves that window
 * black until it hides it. The tray icon already shows the mode. Options
 * that the user set in fcitx5's configuration are kept. */
static void fcitx_defaults(void)
{
    const char *config = g_getenv("XDG_CONFIG_HOME");
    char *base = config && *config ? path(config, "fcitx5", NULL) : path(g_get_home_dir(), ".config/fcitx5", NULL);
    char *main_config = path(base, "config", NULL), *xim = path(base, "conf/xim.conf", NULL);
    const char *behavior[] = { "ShowInputMethodInformation=False", "showInputMethodInformationWhenFocusIn=False",
                               NULL };
    fcitx_option(main_config, "[Behavior]", behavior);
    /* Japanese input shows the text being converted in the text box itself
     * (on-the-spot); fcitx5 offers XIM clients only over-the-spot otherwise,
     * which shows it in the candidate window. Wine gives the caret's place. */
    const char *spot[] = { "UseOnTheSpot=True", NULL };
    fcitx_option(xim, NULL, spot);
    g_free(main_config);
    g_free(xim);
    g_free(base);
}

/* Installed Qt versions without fcitx5's input context plugin. Without it,
 * Qt applications ignore QT_IM_MODULE=fcitx silently and take only the
 * keyboard's own characters. */
static GPtrArray *missing_frontends(void)
{
    GPtrArray *missing = g_ptr_array_new_with_free_func(g_free);
    glob_t g;
    GPtrArray *libraries = g_ptr_array_new_with_free_func(g_free);
    if (glob("/usr/lib/*-linux-gnu", 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++)
            g_ptr_array_add(libraries, g_strdup(g.gl_pathv[i]));
        globfree(&g);
    }
    g_ptr_array_add(libraries, g_strdup("/usr/lib"));
    const char *versions[][2] = { { "qt5", "libQt5Core.so.5" }, { "qt6", "libQt6Core.so.6" } };
    for (int v = 0; v < 2; v++) {
        bool core = false, plugin = false;
        for (guint i = 0; i < libraries->len; i++) {
            char *file = path(libraries->pdata[i], versions[v][1], NULL);
            core = core || access(file, F_OK) == 0;
            g_free(file);
            char *pattern = g_strdup_printf("%s/%s/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin*",
                                            (char *)libraries->pdata[i], versions[v][0]);
            if (glob(pattern, 0, NULL, &g) == 0) {
                plugin = plugin || g.gl_pathc > 0;
                globfree(&g);
            }
            g_free(pattern);
        }
        if (core && !plugin)
            g_ptr_array_add(missing, g_strdup_printf("fcitx5-frontend-%s", versions[v][0]));
    }
    g_ptr_array_free(libraries, TRUE);
    return missing;
}

/* Ubuntu's login (im-config) has started IBus on this display, unless the user
 * chose otherwise. fcitx5 ends it when it is ready; until then IBus starts up
 * on a processor that the shell needs. The daemon comes first (the lowest
 * number), then its panel and helpers, which would wait for another daemon. */
static void end_ibus(void)
{
    const char *display = g_getenv("DISPLAY");
    if (!display)
        return;
    char *ours = g_strconcat("DISPLAY=", display, NULL);
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        int pid = atoi(e->d_name);
        char *folder = pid > 0 ? g_strdup_printf("/proc/%d", pid) : NULL, *name = NULL, *environment = NULL;
        struct stat st;
        gsize size = 0;
        if (folder && !stat(folder, &st) && st.st_uid == getuid()) {
            char *comm = g_build_filename(folder, "comm", NULL), *env = g_build_filename(folder, "environ", NULL);
            if (g_file_get_contents(comm, &name, NULL, NULL) && g_str_has_prefix(name, "ibus-") &&
                strcmp(name, "ibus-portal\n") &&
                g_file_get_contents(env, &environment, &size, NULL)) {
                for (char *v = environment; v < environment + size; v += strlen(v) + 1)
                    if (!strcmp(v, ours)) {
                        kill(pid, SIGTERM);
                        break;
                    }
            }
            g_free(comm);
            g_free(env);
        }
        g_free(folder);
        g_free(name);
        g_free(environment);
    }
    if (d)
        closedir(d);
    g_free(ours);
}

static Proc *start_input_method(void)
{
    if (!S.input_method || xim_server("fcitx"))
        return NULL; /* Not configured, or started by the login already. */
    GPtrArray *missing = missing_frontends();
    if (missing->len) {
        char *log = path(S.state, "fcitx5.log", NULL);
        FILE *f = fopen(log, "a");
        if (f) {
            for (guint i = 0; i < missing->len; i++)
                fprintf(f, "%s is not installed: Qt applications get no input method\n", (char *)missing->pdata[i]);
            fclose(f);
        }
        g_free(log);
    }
    g_ptr_array_free(missing, TRUE);
    fcitx_defaults();
    end_ibus();
    char **command = strv_new("fcitx5", NULL);
    Proc *p = spawn(command, "fcitx5");
    g_strfreev(command);
    return p;
}

/* Restart an input method that exited, at most three times in two minutes. */
static Proc *restart_input_method(GArray *restarts)
{
    double now = monotonic();
    g_array_append_val(restarts, now);
    while (restarts->len && now - g_array_index(restarts, double, 0) > 120)
        g_array_remove_index(restarts, 0);
    if (restarts->len > 3) {
        say("input method keeps exiting; see fcitx5.log");
        return NULL;
    }
    return start_input_method();
}

/* Helpers started once the shell is up ----------------------------------------- */

/* Once the shell is up: put the Linux applications into the Start menu and
 * follow changes. The menu keeps them between sessions, so it has them from
 * the beginning; what changed since comes in now. */
static void start_linux_menu(void)
{
    if (S.menu)
        return;
    if (!S.linux_menu) { /* no applications; win4wine's settings window stays */
        char *apps = bridge("linux-apps");
        char **command = strv_new(apps, S.prefix, "--wine", S.wine, "--remove", NULL);
        S.menu = spawn(command, "linux-apps");
        g_strfreev(command);
        g_free(apps);
        return;
    }
    char *watch = bridge("linux-apps-watch");
    if (!is_executable(watch)) {
        say("linux-apps-watch is not built (bridge-wm/build.sh): no Linux applications");
        g_free(watch);
        return;
    }
    char *apps = bridge("linux-apps");
    char **command = strv_new(watch, "--", apps, S.prefix, "--wine", S.wine, NULL);
    S.menu = spawn(command, "linux-apps");
    g_strfreev(command);
    g_free(apps);
    g_free(watch);
}

/* The settings tool's look for a newer win4wine, when a day has passed since
 * the last (w4w setup-tool daily); asked again each hour of a long session. */
static void daily_check(void)
{
    char *w4w = path(checkout_root(), ".local/bin/w4w", NULL);
    if (is_executable(w4w) && (!S.daily || proc_poll(S.daily))) {
        char **command = strv_new(w4w, "setup-tool", "daily", NULL);
        S.daily = spawn(command, "setup-tool");
        g_strfreev(command);
    }
    g_free(w4w);
    Due again = { monotonic() + 3600, daily_check };
    g_array_append_val(S.due, again);
}

/* Once the shell is up: it starts Wine, whose desktop process the shell must
 * be the first to start. Switched off, it removes its shortcuts. */
static void start_network_places(void)
{
    if (S.network || (!S.xp && !S.win2k))
        return;
    char *links = bridge("linux-links.exe");
    bool have = is_file(links);
    g_free(links);
    if (!have)
        return;
    char *watch = bridge("network-places");
    char **command = NULL;
    if (S.network_places && S.network_places->type == J_BOOL && !S.network_places->boolean) {
        char *shortcuts = bridge("network-shortcuts");
        command = strv_new(shortcuts, S.prefix, "--wine", S.wine, "--remove", NULL);
        g_free(shortcuts);
    } else if (!is_executable(watch)) {
        say("network-places is not built (bridge-wm/build.sh): no My Network Places");
        g_free(watch);
        return;
    } else {
        command = strv_new(watch, S.prefix, "--wine", S.wine, NULL);
        if (S.network_places && S.network_places->type == J_OBJECT) {
            char *options = json_dump(S.network_places);
            strv_append(&command, "--options");
            strv_append(&command, options);
            g_free(options);
        }
    }
    S.network = spawn(command, "network-places");
    g_strfreev(command);
    g_free(watch);
}

/* Once the shell is up, so that it sees the drives arrive. Any shell: Wine's
 * mountmgr.sys makes the drives. In the XP shell xptray.exe and autoplay.exe
 * do the rest of XP's hotplug UI; the other shells have no password dialog
 * for an encrypted stick, which stays locked there. */
static void start_removable(void)
{
    if (S.mounter || (S.removable->type == J_BOOL && !S.removable->boolean))
        return;
    char *udisks = which("udisksctl");
    g_free(udisks);
    if (!udisks)
        return; /* no UDisks2 (the Debian package udisks2) */
    char *mounter = bridge("removable");
    if (!is_executable(mounter)) {
        say("removable is not built (bridge-wm/build.sh): no USB sticks");
        g_free(mounter);
        return;
    }
    char **command = strv_new(mounter, S.prefix, "--wine", S.wine, NULL);
    S.mounter = spawn(command, "removable");
    g_strfreev(command);
    g_free(mounter);
}

/* Once the shell is up: "Open in Linux Terminal" and "Mount" on .iso files
 * for the ReactOS, Windows 7 and Windows 2000 shells (session/shell-verbs.c; the XP shell
 * has them from w4w extras). Nothing is done while they are
 * registered already. */
static void start_shell_verbs(void)
{
    char *launch = bridge("linux-launch.exe"), *verbs = bridge("shell-verbs");
    if (!S.xp && is_file(launch) && is_executable(verbs)) {
        char **command = strv_new(verbs, S.prefix, "--wine", S.wine, NULL);
        spawn(command, "shell-verbs");
        g_strfreev(command);
    }
    g_free(verbs);
    g_free(launch);
}

/* Once the shell is up: the network drives to be reconnected at logon, as
 * Windows 2000 restores them (the XP shell's xptray.exe does it there). */
static void reconnect_drives(void)
{
    char *provider = path(S.prefix, "drive_c/win2k/bin/linuxnp.dll", NULL);
    if (S.win2k && is_file(provider)) {
        char **command = strv_new(S.wine, "C:\\windows\\syswow64\\rundll32.exe",
                                  "C:\\win2k\\bin\\linuxnp.dll,ReconnectRunDll", NULL);
        spawn(command, "reconnect");
        g_strfreev(command);
    }
    g_free(provider);
}

/* Once the shell is up: Windows 2000's AutoRun of the CDs that arrive, which
 * its own Explorer does not take from Wine's drives (autoplay.exe --watch). */
static void start_autorun(void)
{
    char *program = path(S.prefix, "drive_c/win2k/bin/autoplay.exe", NULL);
    if (S.win2k && is_file(program)) {
        char **command = strv_new(S.wine, "C:\\win2k\\bin\\autoplay.exe", "--watch", NULL);
        spawn(command, "autorun");
        g_strfreev(command);
    }
    g_free(program);
}

/* Once the shell is up: network drives (linuxnp.dll) whose computer does not
 * answer are disconnected until it does. The XP and Windows 2000 shells. */
static void start_drive_watch(void)
{
    if (S.drive_watch || (!S.xp && !S.win2k))
        return;
    char *watch = bridge("netdrive-watch");
    if (!is_executable(watch)) {
        say("netdrive-watch is not built (bridge-wm/build.sh)");
        g_free(watch);
        return;
    }
    char **command = strv_new(watch, S.prefix, NULL);
    S.drive_watch = spawn(command, "netdrives");
    g_strfreev(command);
    g_free(watch);
}

/* Once the shell is up: when Linux shuts down or restarts without the shell
 * (the power button, "reboot"), the Windows programs are told first, so that
 * they save what they hold (session/end-programs.c). */
static void start_shutdown_watch(void)
{
    char *watch = bridge("logind-watch"), *program = bridge("end-programs.exe");
    if (!S.shutdown_watch && is_executable(watch) && is_file(program)) {
        char **command = strv_new(watch, "--shutdown", S.wine, program, NULL);
        S.shutdown_watch = spawn(command, "shutdown-watch");
        g_strfreev(command);
    }
    g_free(watch);
    g_free(program);
}

/* Once the shell is up: Samba, if folders are shared (linuxshare.dll,
 * session/smb-share.c). It runs on after the session, as XP's and Windows
 * 2000's shares do. */
static void start_shares(void)
{
    if (S.shares || (!S.xp && !S.win2k))
        return;
    char *share = bridge("smb-share");
    char **command = strv_new(share, "--start", NULL);
    S.shares = spawn(command, "shares");
    g_strfreev(command);
    g_free(share);
}

/* An event of XP's, Windows 7's or Windows 2000's sound scheme, as they play
 * it (or "--startup", Windows 7's startup sound; session/playsound.c). */
static Proc *play_sound(const char *event)
{
    char *player = bridge("playsound.exe");
    if ((!S.xp && !S.win7 && !S.win2k) || !is_file(player)) {
        g_free(player);
        return NULL;
    }
    char **command = strv_new(S.wine, player, event, NULL);
    Proc *p = spawn(command, "sounds");
    g_strfreev(command);
    g_free(player);
    return p;
}

/* The sound of a logon: the startup sound at the first logon since the
 * machine started (Windows 7's own, from imageres.dll), the logon sound at
 * the others, as XP and Windows 7 play them. The kernel's boot id tells the
 * first one: the state folder keeps the last one seen. */
static void play_logon_sound(void)
{
    char *boot = read_text("/proc/sys/kernel/random/boot_id");
    char *stamp = path(S.state, "boot-id", NULL);
    char *seen = read_text(stamp);
    bool first = !boot || !seen || strcmp(g_strstrip(boot), g_strstrip(seen));
    if (boot)
        g_file_set_contents(stamp, boot, -1, NULL);
    /* Windows 2000 has no logon sound: it plays Start Windows at each logon. */
    /* XP too: its short logon sound is for switching back to a session. */
    play_sound(S.win2k || S.xp || (first && !S.win7) ? "SystemStart" : !first ? "WindowsLogon" : "--startup");
    g_free(boot);
    g_free(seen);
    g_free(stamp);
}

/* The session's keyboard layout from XP's, Windows 7's or Windows 2000's input
 * languages (Wine patch win32u-external-input-languages), or the Linux system's while the prefix has none. */
static Proc *keyboard(void)
{
    if (!S.xp && !S.win7 && !S.win2k)
        return NULL;
    char *program = bridge("keyboard");
    char **command = strv_new(program, "apply", S.prefix, NULL);
    Proc *p = spawn(command, "keyboard");
    g_strfreev(command);
    g_free(program);
    return p;
}

/* Welcome screen -------------------------------------------------------------- */

static void hide_welcome(void)
{
    if (S.welcome) {
        halt1(S.welcome);
        proc_wait(S.welcome, 1);
        proc_free(S.welcome);
        S.welcome = NULL;
    }
}

static void show_welcome(const char *mode)
{
    if (!S.welcome_screen)
        return;
    hide_welcome();
    char *log = path(S.state, "welcome.log", NULL);
    /* A program of .local/bridge */
    char *script = bridge(S.welcome_screen);
    char *dpi = g_strdup_printf("%d", S.dpi);
    char **command = strv_new(script, mode, "--dpi", dpi, NULL);
    /* The session's own files: the logon screen may not be installed (setup.sh without --greeter). */
    char *assets = shell_assets();
    strv_append(&command, "--assets");
    strv_append(&command, assets);
    g_free(assets);
    if (!S.xp && !S.win7) {
        char *lang = language();
        strv_append(&command, "--lang");
        strv_append(&command, lang);
        g_free(lang);
    }
    /* Not one of S.processes: close_session keeps it until the end. */
    SpawnOptions o = { .log = log, .pipe_in = true, .new_session = true, .env = S.env }; /* WINEPREFIX, for the wallpaper */
    S.welcome = proc_spawn(command, &o);
    if (!S.welcome)
        say("cannot start the welcome screen: %s", strerror(errno));
    g_strfreev(command);
    g_free(dpi);
    g_free(script);
    g_free(log);
}

static void sleep_seconds(double seconds)
{
    struct timespec t = { (time_t)seconds, (long)((seconds - floor(seconds)) * 1e9) };
    while (nanosleep(&t, &t) && errno == EINTR)
        ;
}

/* Wait until the screen is up (it names its window), so that the session's
 * end, shut down at once by a fast machine, does not take it away unseen. */
static void wait_welcome(double timeout)
{
    double end = monotonic() + timeout;
    xcb_atom_t wm_name = XCB_ATOM_WM_NAME;
    while (S.welcome && !proc_poll(S.welcome) && monotonic() < end) {
        int n;
        xcb_window_t *children = top_level(&n);
        bool up = false;
        for (int i = 0; i < n && !up; i++) {
            xcb_get_property_reply_t *r = property(children[i], wm_name);
            if (r && xcb_get_property_value_length(r) == 15 &&
                !memcmp(xcb_get_property_value(r), "win4wine-splash", 15))
                up = viewable(children[i]);
            free(r);
        }
        g_free(children);
        if (up)
            return;
        sleep_seconds(0.05);
    }
}

/* Wait until the shell has drawn its desktop, which is black at first: its taskbar is
 * there sooner. A desktop that really is black waits for the whole TIMEOUT. Where X does
 * not keep the pictures of covered windows, this may end too early, never too late. */
static void wait_desktop(double timeout)
{
    double end = monotonic() + timeout;
    while (S.welcome && !proc_poll(S.welcome) && !S.stopping && monotonic() < end) {
        int n;
        xcb_window_t *windows = top_level(&n);
        bool drawn = false;
        for (int i = 0; i < n && !drawn; i++) {
            xcb_get_property_reply_t *p = property(windows[i], S.class_atom);
            char *name = p ? g_strndup(xcb_get_property_value(p), xcb_get_property_value_length(p)) : NULL;
            free(p);
            bool desktop = name && !g_ascii_strcasecmp(name, "progman") && viewable(windows[i]);
            g_free(name);
            xcb_get_geometry_reply_t *g =
                desktop ? xcb_get_geometry_reply(S.x, xcb_get_geometry(S.x, windows[i]), NULL) : NULL;
            /* Three lines across it are enough. */
            for (int part = 1; g && part < 4 && !drawn; part++) {
                xcb_get_image_reply_t *image = xcb_get_image_reply(
                    S.x, xcb_get_image(S.x, XCB_IMAGE_FORMAT_Z_PIXMAP, windows[i], 0, g->height * part / 4, g->width, 1,
                                       0xffffff), NULL);
                const uint8_t *data = image ? xcb_get_image_data(image) : NULL;
                for (int k = 0; image && k < xcb_get_image_data_length(image) && !drawn; k++)
                    drawn = k % 4 != 3 && data[k]; /* not the unused byte */
                free(image);
            }
            free(g);
        }
        g_free(windows);
        if (drawn)
            return;
        sleep_seconds(0.03);
    }
}

/* Change the line of the log-off screen ('saving', 'shutdown'). */
static void tell_welcome(const char *word)
{
    if (S.welcome && !proc_poll(S.welcome) && S.welcome->in >= 0) {
        char *line = g_strconcat(word, "\n", NULL);
        (void)!write(S.welcome->in, line, strlen(line));
        g_free(line);
    }
}

/* WM --------------------------------------------------------------------------- */

/* XP with the Welcome screen turned off: "classic_logon": true in the logon
 * screen's configuration (greeter/install.sh --classic-logon on). */
static bool classic_logon(void)
{
    Json *config = json_read_file("/etc/win4wine/greeter.json", NULL);
    Json *value = json_get(config, "classic_logon");
    bool classic = value && value->type == J_BOOL && json_truthy(config, "classic_logon", false);
    json_free(config);
    return classic;
}

/* XP's Fast User Switching, which needs the Welcome screen. */
static bool user_switching(void)
{
    Json *config = json_read_file("/etc/win4wine/greeter.json", NULL);
    Json *value = json_get(config, "fast_user_switching");
    bool off = value && value->type == J_BOOL && !json_truthy(config, "fast_user_switching", true);
    json_free(config);
    return !off && !classic_logon();
}

/* Windows' logon type for the Start menu's Shut Down and Log Off: XP's own
 * msgina shows the classic dialogs with 0, "Turn off computer" with 1. Without
 * the tracker's policy it asks for no reason to shut down. */
static void set_logon_type(void)
{
    /* What the prefix has: a new one lacks these values, and without
     * AllowMultipleTSSessions its Log Off offers no Switch User. */
    char *mark = path(S.prefix, "logon-options", NULL), *was = read_text(mark);
    bool classic = classic_logon(), switching = user_switching();
    char *config = read_text("/etc/win4wine/greeter.json");
    bool tracker = config && g_regex_match_simple("\"shutdown_event_tracker\"\\s*:\\s*true\\s*[,}]", config, 0, 0);
    char *wanted = g_strdup_printf("classic %d switching %d tracker %d\n", classic, switching, tracker);
    if (g_strcmp0(was, wanted)) {
        const char *values[][3] = {
            { "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", "LogonType", classic ? "0" : "1" },
            { "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", "LogonType", classic ? "0" : "1" },
            { "HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows NT\\Reliability", "ShutdownReasonOn", tracker ? "1" : "0" },
            /* The documented policy: no Disconnect, which is for remote sessions. */
            { "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer", "NoDisconnect",
              classic || !switching ? "1" : "0" },
            /* What XP's User Accounts writes for Fast User Switching, and the policy. */
            { "HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", "AllowMultipleTSSessions",
              switching ? "1" : "0" },
            { "HKLM\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", "HideFastUserSwitching",
              switching ? "0" : "1" },
        };
        bool done = true;
        /* Both views: XP's shell is a 32-bit program, which reads its own. */
        for (size_t i = 0; i < 2 * G_N_ELEMENTS(values); i++) {
            const char **value = values[i / 2];
            char **command = strv_new(S.wine, "reg", "add", value[0], "/v", value[1], "/t", "REG_DWORD",
                                      "/d", value[2], "/f", i % 2 ? "/reg:32" : "/reg:64", NULL);
            done = run_command(command, S.env, NULL, false, 60) == 0 && done;
            g_strfreev(command);
        }
        if (!done)
            say("cannot set the logon type: the Start menu keeps its Shut Down dialog");
        else
            g_file_set_contents(mark, wanted, -1, NULL);
    }
    g_free(wanted);
    g_free(config);
    g_free(was);
    g_free(mark);
}

/* Puts DATA in PATH in one piece, readable for the logon screen. */
static bool put_picture(const char *path, const char *data, gsize length)
{
    char *temporary = g_strconcat(path, ".new", NULL);
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    bool done = fd >= 0 && write(fd, data, length) == (ssize_t)length && !fchmod(fd, 0644);
    if (fd >= 0 && close(fd))
        done = false;
    done = done && !rename(temporary, path);
    if (!done && fd >= 0)
        unlink(temporary);
    g_free(temporary);
    return done;
}

/* The user's picture is in three places: the Start menu's in the prefix, the
 * logon screen's (which cannot enter a home folder), and ~/.face. XP's User
 * Accounts (useraccounts.c) writes them together. This is for a picture chosen
 * before the logon screen's folder was there, and for one that an
 * administrator chose for this user in another session: that one is newer than
 * the prefix's. A ~/.face that is another picture stays. */
static void share_picture(void)
{
    const char *name = g_get_user_name();
    char *file = g_strconcat(name, ".bmp", NULL);
    char *own = g_build_filename(S.prefix, "drive_c/ProgramData/Microsoft/User Account Pictures", file, NULL);
    char *shown = g_build_filename("/var/lib/win4wine/pictures", name, NULL);
    char *face = g_build_filename(g_get_home_dir(), ".face", NULL);
    char *mine = NULL, *theirs = NULL, *linux_one = NULL;
    gsize mine_length = 0, theirs_length = 0, face_length = 0;
    struct stat st;
    bool have = g_file_get_contents(own, &mine, &mine_length, NULL);
    bool there = !lstat(shown, &st);
    if (there && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
        g_file_get_contents(shown, &theirs, &theirs_length, NULL) && theirs_length) {
        bool differs = !have || mine_length != theirs_length || memcmp(mine, theirs, mine_length);
        bool follows = !g_file_get_contents(face, &linux_one, &face_length, NULL) ||
                       (have && face_length == mine_length && !memcmp(linux_one, mine, mine_length));
        if (differs && put_picture(own, theirs, theirs_length) && follows)
            put_picture(face, theirs, theirs_length);
    } else if (!there && have && mine_length) {
        put_picture(shown, mine, mine_length);
        if (!g_file_test(face, G_FILE_TEST_EXISTS))
            put_picture(face, mine, mine_length);
    }
    g_free(linux_one);
    g_free(theirs);
    g_free(mine);
    g_free(face);
    g_free(shown);
    g_free(own);
    g_free(file);
}

static void mark_classic(void)
{
    char *mark = path(S.ipc, "classic", NULL);
    if (classic_logon())
        g_file_set_contents(mark, "", 0, NULL);
    else
        unlink(mark);
    g_free(mark);
}

static void start_wm(void)
{
    char *wm = bridge("wm");
    if (!is_executable(wm))
        fatal("No WM at %s: run bridge-wm/build.sh (scripts/setup.sh does)", wm);
    char **command = strv_new(wm, "--ipc", S.ipc, NULL);
    if (!S.composite)
        strv_append(&command, "--no-composite");
    S.wm = spawn(command, "wm");
    g_strfreev(command);
    g_free(wm);
}

/* Whether a graphics card draws the screen, not a virtual machine's card or a
 * plain framebuffer: one with a render node and none of these drivers. */
static bool real_gpu(void)
{
    static const char *const virtual[] = { "virtio_gpu", "virtio-pci", "vmwgfx", "vboxvideo", "qxl", "bochs-drm", "cirrus",
                                           "cirrus-qemu", "hyperv_drm", "simple-framebuffer", "vkms", "vgem", NULL };
    bool found = false;
    glob_t g;
    if (glob("/sys/class/drm/renderD*/device/driver", 0, NULL, &g) != 0)
        return false;
    for (size_t i = 0; i < g.gl_pathc && !found; i++) {
        char *driver = realpath(g.gl_pathv[i], NULL);
        if (driver) {
            char *name = g_path_get_basename(driver);
            found = !g_strv_contains(virtual, name);
            g_free(name);
        }
        free(driver);
    }
    globfree(&g);
    return found;
}

/* session.json "tear_free": by default where a graphics card does the work. */
static bool tear_free(Json *config)
{
    Json *value = json_get(config, "tear_free");
    return value && value->type != J_NULL ? json_truthy(config, "tear_free", false) : real_gpu();
}

/* X draws straight into the picture that the monitor is showing, so a moving
 * window's edges are out of line between two parts of the screen (tearing).
 * bridge-wm/frames.c shows whole pictures in step with the monitor. */
static Proc *start_frames(void)
{
    if (!S.tear_free || S.compositor)
        return NULL;
    char *program = bridge("frames");
    Proc *p = NULL;
    if (is_executable(program)) {
        char **command = strv_new(program, NULL);
        p = spawn(command, "frames");
        g_strfreev(command);
    } else
        say("No %s: run bridge-wm/build.sh (scripts/setup.sh does)", program);
    g_free(program);
    return p;
}

/* Again when it ended, at most three times in two minutes; X then draws by
 * itself. Not when it cannot work here (3), as with a compositing manager. */
static Proc *restart_frames(Proc *ended, GArray *restarts)
{
    if (ended->status == 3) {
        say("whole pictures are not available here; see frames.log");
        return NULL;
    }
    double now = monotonic();
    g_array_append_val(restarts, now);
    while (restarts->len && now - g_array_index(restarts, double, 0) > 120)
        g_array_remove_index(restarts, 0);
    if (restarts->len > 3) {
        say("frames keeps exiting; see frames.log");
        return NULL;
    }
    return start_frames();
}

/* Wait until the WM manages the screen (_NET_SUPPORTING_WM_CHECK), or has
 * ended (check_wm then decides). */
static void wait_wm(double timeout)
{
    xcb_atom_t check = atom("_NET_SUPPORTING_WM_CHECK");
    double end = monotonic() + timeout;
    while (monotonic() < end) {
        if (proc_poll(S.wm))
            return;
        xcb_get_property_reply_t *r = property(S.root_window, check);
        free(r);
        if (r)
            return;
        sleep_seconds(0.02);
    }
}

/* Start the WM again when it has ended; fatal when it ends too often. */
static void check_wm(const char *when)
{
    if (!S.wm || !proc_poll(S.wm) || S.stopping)
        return;
    double now = monotonic();
    while (S.wm_starts->len && now - g_array_index(S.wm_starts, double, 0) > WM_RESTART_WINDOW)
        g_array_remove_index(S.wm_starts, 0);
    if (S.wm_starts->len >= WM_RESTARTS)
        fatal("WM exited %s again; see wm.log", when);
    g_array_append_val(S.wm_starts, now);
    char *message = g_strdup_printf("wm exited %s (%d); starting it again", when, S.wm->status);
    say("%s, see wm.log", message);
    /* wm.log, where the message points: after the ended WM's output. */
    char *log = path(S.state, "wm.log", NULL);
    FILE *f = fopen(log, "a");
    if (f) {
        fprintf(f, "%s\n", message);
        fclose(f);
    }
    g_free(log);
    g_free(message);
    start_wm();
    wait_wm(3);
    if (proc_poll(S.wm))
        fatal("WM exited %s; see wm.log", when);
}

/* Screen savers, lock, permission prompt --------------------------------------- */

/* The polkit agent with its permission prompt, or NULL. */
static char **agent_command(void)
{
    if (!S.permission_prompt)
        return NULL;
    char *assets = shell_assets(), *agent = bridge("polkit-agent");
    char *request = S.lock_screen ? path(S.ipc, "lock-request", NULL) : NULL;
    char **command = screen_agent_command(agent, POLKIT_HELPER, assets, S.shell->name, S.dpi, request);
    g_free(request);
    g_free(agent);
    g_free(assets);
    return command;
}

/* The shell's lock screen, or NULL. XP's (greeter/xp-lock.c) is kept ready
 * (session/screen.c's standby); Windows 7's and ReactOS's
 * (greeter/shell-lock.c) start when the screen locks, so that they take no
 * memory while it is unlocked. */
static char **lock_command(void)
{
    if (!S.lock_screen)
        return NULL;
    char **command = NULL;
    if (S.shell->name) {
        char *program = bridge("shell-lock");
        if (!is_executable(program))
            say("shell-lock is not built (bridge-wm/build.sh): no lock screen");
        else {
            char *assets = shell_assets(), *lang = language();
            command = screen_shell_lock_command(program, S.shell->name, assets, lang, S.dpi);
            g_free(lang);
            g_free(assets);
        }
        g_free(program);
        return command;
    }
    /* As XP: without Fast User Switching a lock is the classic one, under the
     * Welcome screen too. */
    if (!user_switching()) {
        char *program = bridge("shell-lock");
        if (is_executable(program)) {
            char *assets = xp_assets(), *lang = language();
            command = screen_shell_lock_command(program, "xp", assets, lang, S.dpi);
            g_free(lang);
            g_free(assets);
        }
        g_free(program);
        if (command)
            return command;
        say("no classic lock screen: XP's Welcome screen locks instead");
    }
    char *locker = bridge("xp-lock");
    if (!is_executable(locker))
        say("xp-lock is not built (bridge-wm/build.sh): no lock screen");
    else {
        char *assets = xp_assets(), *dpi = g_strdup_printf("%d", S.dpi);
        command = strv_new(locker, "--dpi", dpi, "--assets", assets, NULL);
        g_free(dpi);
        g_free(assets);
    }
    g_free(locker);
    return command;
}

/* Only xp-lock can be kept waiting (--standby), not the classic shell-lock. */
static bool keep_lock_waiting(char **lock)
{
    return S.xp && lock && g_str_has_suffix(lock[0], "xp-lock");
}

/* The wallpaper on the X root window, which XP's explorer covered until it left. */
static void show_desktop(void)
{
    char *program = bridge("win2k-security");
    if (!S.compositor && is_executable(program)) {
        char **command = strv_new(program, "--desktop", NULL);
        spawn(command, "desktop");
        g_strfreev(command);
    }
    g_free(program);
}

/* User Accounts (or greeter/install.sh) changed how users log on: without a
 * new session. */
static void apply_logon_options(void)
{
    mark_classic();
    set_logon_type();
    char **lock = lock_command();
    screen_set_logon(S.guard, lock, keep_lock_waiting(lock), !user_switching());
    g_strfreev(lock);
    /* Behind the desktop is still the Welcome screen that the user logged on with: it would show at the
     * log-off, between the desktop and the classic dialog. */
    if (classic_logon())
        show_desktop();
}

/* Whether the display manager shows XP's logon screen: greeter/install.sh writes
 * the shown one's desktop file, and removes it with --remove. With another
 * logon screen Win+L only locks, as in the other shells. */
static bool welcome_screen(void)
{
    char *text = read_text("/usr/share/xgreeters/win4wine-greeter.desktop");
    bool shown = text && strstr(text, "win4wine-xp-greeter");
    g_free(text);
    return shown;
}

/* Screen savers, the lock screen and the permission prompt, once the shell is up. */
static void start_guard(void)
{
    if (!S.guarded || S.guard)
        return;
    char *idle = bridge("idle-watch");
    bool idle_ok = is_executable(idle);
    /* In the Windows 7 session idle-watch serves the power plan only: its
     * screen savers are not there yet. */
    if (S.screen_saver && !idle_ok)
        say("idle-watch is not built (bridge-wm/build.sh): no screen saver");
    char **lock = lock_command();
    char **logind = NULL;
    if (lock) {
        char *watch = bridge("logind-watch");
        if (S.lock_on_suspend && is_executable(watch))
            logind = strv_new(watch, NULL);
        else if (S.lock_on_suspend)
            say("logind-watch is not built (bridge-wm/build.sh): no lock on suspend");
        g_free(watch);
    }
    char **saver = strv_new(S.wine, NULL);
    char **idle_command = S.screen_saver && idle_ok ? strv_new(idle, NULL) : NULL;
    char **agent = agent_command();
    bool standby = keep_lock_waiting(lock);
    /* As XP: no sound at a lock or unlock; its logoff sound at Switch User and
     * its logon sound on the way back. */
    char *player = bridge("playsound.exe");
    char **switch_sound = S.xp && is_file(player) ? strv_new(S.wine, player, "WindowsLogoff", NULL) : NULL;
    char **return_sound = S.xp && is_file(player) ? strv_new(S.wine, player, "WindowsLogon", NULL) : NULL;
    g_free(player);
    ScreenConfig c = { .prefix = S.prefix, .ipc = S.ipc, .logs = S.state, .env = S.env, .saver_command = saver,
                       .idle_command = idle_command, .lock_command = lock, .logind_command = logind,
                       .agent_command = agent, .dpms = S.compositor ? 0 : S.dpms, .standby = standby, .switch_sound_command = switch_sound,
                       .return_sound_command = return_sound, .win7 = S.win7, .batteries = -1,
                       .logon_config = S.xp ? "/etc/win4wine/greeter.json" : NULL,
                       .lock_switches = S.xp && welcome_screen(), .no_switch = S.xp && !user_switching() };
    S.guard = screen_new(&c);
    screen_start(S.guard);
    g_strfreev(switch_sound);
    g_strfreev(return_sound);
    g_strfreev(saver);
    g_strfreev(idle_command);
    g_strfreev(agent);
    g_strfreev(lock);
    g_strfreev(logind);
    g_free(idle);
}

static void close_guard(void)
{
    if (S.guard) {
        screen_close(S.guard, halt);
        screen_free(S.guard);
        S.guard = NULL;
    }
    S.guarded = false;
}

/* Taskbar and waiting ------------------------------------------------------------ */

/* Wake for the changes of TASKBAR only, or of every top-level window while
 * there is none. Each step of a window drag changes top-level windows, and
 * waking for them cost a tenth of a core on an Atom. */
static void watch(xcb_window_t taskbar)
{
    if (taskbar) {
        xcb_void_cookie_t c = xcb_change_window_attributes_checked(
            S.x, taskbar, XCB_CW_EVENT_MASK, (uint32_t[]){ XCB_EVENT_MASK_STRUCTURE_NOTIFY });
        xcb_generic_error_t *e = xcb_request_check(S.x, c);
        if (e) {
            free(e);
            event_mask(S.root_window, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
            return;
        }
        event_mask(S.root_window, XCB_EVENT_MASK_NO_EVENT);
    } else
        event_mask(S.root_window, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
}

/* Whether the shell's taskbar is there. The taskbar found last time is
 * checked first; a full search asks the X server about every top-level window. */
static bool tray(void)
{
    int n;
    xcb_window_t *windows;
    if (S.tray_window == XCB_NONE)
        windows = top_level(&n);
    else {
        windows = g_new(xcb_window_t, 1);
        windows[0] = S.tray_window;
        n = 1;
    }
    for (int i = 0; i < n; i++) {
        xcb_window_t w = windows[i];
        xcb_get_property_reply_t *p = property(w, S.class_atom);
        bool match = false;
        if (p) {
            int length = xcb_get_property_value_length(p);
            char *value = g_strndup(xcb_get_property_value(p), length);
            match = !g_ascii_strcasecmp(value, "shell_traywnd");
            g_free(value);
            free(p);
        }
        if (!match || !viewable(w))
            continue;
        if (S.tray_window != w)
            watch(w);
        S.tray_window = w;
        xcb_get_geometry_reply_t *g = xcb_get_geometry_reply(S.x, xcb_get_geometry(S.x, w), NULL);
        if (!g)
            continue;
        /* Along the screen's edge it is docked to: Windows 7's taskbar
         * properties (and dragging an unlocked taskbar) dock it left or
         * right too, where it is narrow and tall. */
        int width = g->width, height = g->height;
        free(g);
        g_free(windows);
        return MAX(width, height) >= 200 && MIN(width, height) >= 20;
    }
    g_free(windows);
    if (S.tray_window != XCB_NONE) {
        S.tray_window = XCB_NONE;
        watch(XCB_NONE);
        return tray();
    }
    return false;
}

/* Monitors plugged in or out on X (session/settings.c, "display-hotplug"). */

/* Note whether OUTPUT is connected; its name when it just was, for the caller to free. */
static char *note_monitor(xcb_randr_output_t output, bool *changed)
{
    char *name = NULL;
    xcb_randr_get_output_info_reply_t *info = xcb_randr_get_output_info_reply(
        S.x, xcb_randr_get_output_info(S.x, output, XCB_CURRENT_TIME), NULL);
    if (!info)
        return NULL;
    bool known = g_hash_table_contains(S.monitors, GUINT_TO_POINTER(output));
    bool connected = info->connection == XCB_RANDR_CONNECTION_CONNECTED;
    if (connected && !known) {
        g_hash_table_add(S.monitors, GUINT_TO_POINTER(output));
        name = g_strndup((const char *)xcb_randr_get_output_info_name(info),
                         xcb_randr_get_output_info_name_length(info));
    } else if (!connected && known) {
        g_hash_table_remove(S.monitors, GUINT_TO_POINTER(output));
    }
    *changed = connected != known;
    free(info);
    return name;
}

/* After the recorded modes are set: those outputs are there from the start. */
static void watch_monitors(void)
{
    const xcb_query_extension_reply_t *randr = xcb_get_extension_data(S.x, &xcb_randr_id);
    if (!randr || !randr->present)
        return;
    /* (RandR's requests need the client's version first.) */
    free(xcb_randr_query_version_reply(S.x, xcb_randr_query_version(S.x, 1, 3), NULL));
    S.monitors = g_hash_table_new(NULL, NULL);
    S.plugged = g_ptr_array_new_with_free_func(g_free);
    xcb_randr_select_input(S.x, S.root_window, XCB_RANDR_NOTIFY_MASK_OUTPUT_CHANGE);
    xcb_randr_get_screen_resources_current_reply_t *r = xcb_randr_get_screen_resources_current_reply(
        S.x, xcb_randr_get_screen_resources_current(S.x, S.root_window), NULL);
    if (!r)
        return;
    xcb_randr_output_t *outputs = xcb_randr_get_screen_resources_current_outputs(r);
    bool changed;
    for (int i = 0; i < xcb_randr_get_screen_resources_current_outputs_length(r); i++)
        g_free(note_monitor(outputs[i], &changed));
    free(r);
    S.randr_event = randr->first_event;
}

/* An event of the X connection: a monitor's waits for the others of a docking
 * station, and for a program of the user's that sets the outputs itself. */
static void monitor_event(const xcb_generic_event_t *e)
{
    const xcb_randr_notify_event_t *notify = (const void *)e;
    if (!S.randr_event || (e->response_type & 0x7f) != S.randr_event + XCB_RANDR_NOTIFY ||
        notify->subCode != XCB_RANDR_NOTIFY_OUTPUT_CHANGE)
        return;
    bool changed = false;
    char *name = note_monitor(notify->u.oc.output, &changed);
    if (name)
        g_ptr_array_add(S.plugged, name);
    if (changed)
        S.hotplug_at = monotonic() + 1;
}

static void hotplug(void)
{
    S.hotplug_at = 0;
    char *helper = bridge("settings"), *layout = path(S.ipc, "displays-before.json", NULL);
    char **command = strv_new(helper, "display-hotplug", layout, NULL);
    for (guint i = 0; i < S.plugged->len; i++)
        strv_append(&command, S.plugged->pdata[i]);
    g_ptr_array_set_size(S.plugged, 0);
    spawn(command, "settings");
    g_strfreev(command);
    g_free(layout);
    g_free(helper);
}

/* Mice, touchpads and keyboards connected on X (session/settings.c,
 * "input-again"): a new device has the X server's defaults. */

/* The two requests of the X Input extension 2 and the event that this needs
 * (X Input Extension 2, XI2proto.txt). Written out here: libxcb-xinput is a
 * library of its own, which an installed session may not have. */
static xcb_extension_t xinput_extension = { "XInputExtension", 0 };
enum { XI_SELECT_EVENTS = 46, XI_QUERY_VERSION = 47 };       /* requests */
enum { XI_HIERARCHY_CHANGED = 11 };                          /* event */
enum { XI_SLAVE_ADDED = 1 << 2, XI_DEVICE_ENABLED = 1 << 6 }; /* its flags */

typedef struct {
    uint8_t major, minor;
    uint16_t length;
    uint16_t major_version, minor_version;
} XIQueryVersion;

typedef struct {
    uint8_t major, minor;
    uint16_t length;
    xcb_window_t window;
    uint16_t count, pad;
    uint16_t device, mask_length; /* device 0: all */
    uint32_t mask;
} XISelectEvents;

typedef struct {
    uint8_t type, extension;
    uint16_t sequence;
    uint32_t length;
    uint16_t event, device;
    xcb_timestamp_t time;
    uint32_t flags;
} XIHierarchyEvent;

/* Send REQUEST (its first four bytes are filled in by libxcb). */
static unsigned xinput_request(void *request, size_t size, uint8_t opcode, bool is_void, int flags)
{
    struct iovec parts[4] = { [2] = { request, size }, [3] = { NULL, -size & 3 } };
    const xcb_protocol_request_t protocol = { 2, &xinput_extension, opcode, is_void };
    return xcb_send_request(S.x, flags, parts + 2, &protocol);
}

static void watch_input(void)
{
    const xcb_query_extension_reply_t *extension = xcb_get_extension_data(S.x, &xinput_extension);
    if (!extension || !extension->present)
        return;
    /* (The server sends XI2's events to clients that said their version.) */
    XIQueryVersion version = { .major_version = 2, .minor_version = 0 };
    xcb_generic_error_t *error = NULL;
    void *reply = xcb_wait_for_reply(S.x, xinput_request(&version, sizeof(version), XI_QUERY_VERSION, false,
                                                         XCB_REQUEST_CHECKED), &error);
    free(error);
    if (!reply)
        return;
    free(reply);
    XISelectEvents select = { .window = S.root_window, .count = 1, .mask_length = 1,
                              .mask = 1 << XI_HIERARCHY_CHANGED };
    xinput_request(&select, sizeof(select), XI_SELECT_EVENTS, true, 0);
    S.xinput = extension->major_opcode;
}

/* A new device's settings wait for its properties, and for the others of a docking station. */
static void input_event(const xcb_generic_event_t *e)
{
    const XIHierarchyEvent *event = (const void *)e;
    if (S.xinput && (e->response_type & 0x7f) == XCB_GE_GENERIC && event->extension == S.xinput &&
        event->event == XI_HIERARCHY_CHANGED && event->flags & (XI_SLAVE_ADDED | XI_DEVICE_ENABLED))
        S.input_at = monotonic() + 0.5;
}

static void input_again(void)
{
    S.input_at = 0;
    char *helper = bridge("settings");
    char **command = strv_new(helper, "input-again", NULL);
    spawn(command, "settings");
    g_strfreev(command);
    g_free(helper);
}

static void check_x(void)
{
    if (xcb_connection_has_error(S.x)) {
        S.stopping = true;
        fatal("the X server connection was lost");
    }
}

/* Sleep until a window changes, one of the processes exits, a signal comes or
 * the timeout passes (< 0: none). It also wakes for the screen savers and the
 * lock screen, and handles them. */
static void wait_for(Proc **procs, int count, double timeout)
{
    reap();
    GArray *fds = g_array_new(FALSE, FALSE, sizeof(int));
    int x_fd = xcb_get_file_descriptor(S.x);
    g_array_append_val(fds, x_fd);
    g_array_append_val(fds, S.wakeup[0]);
    GPtrArray *all = g_ptr_array_new();
    for (int i = 0; i < count; i++)
        if (procs[i])
            g_ptr_array_add(all, procs[i]);
    /* Every child: one that ends is reaped at once (no zombies). */
    for (guint i = 0; i < S.processes->len; i++)
        if (!g_ptr_array_find(all, S.processes->pdata[i], NULL))
            g_ptr_array_add(all, S.processes->pdata[i]);
    if (S.guard) {
        screen_fds(S.guard, fds);
        if (screen_processes(S.guard, all))
            timeout = 0; /* exited since it was handled */
    }
    for (guint i = 0; i < all->len; i++) {
        Proc *p = all->pdata[i];
        if (!proc_poll(p) && p->pidfd >= 0)
            g_array_append_val(fds, p->pidfd);
    }
    g_ptr_array_free(all, TRUE);
    struct pollfd *pfds = g_new0(struct pollfd, fds->len);
    for (guint i = 0; i < fds->len; i++)
        pfds[i] = (struct pollfd){ g_array_index(fds, int, i), POLLIN, 0 };
    for (;;) {
        bool other = false;
        xcb_flush(S.x);
        xcb_generic_event_t *queued = xcb_poll_for_queued_event(S.x);
        if (!queued && !S.stopping) {
            for (guint i = 0; i < fds->len; i++)
                pfds[i].revents = 0;
            double sleep = timeout;
            const double due[] = { S.hotplug_at, S.input_at };
            for (size_t i = 0; i < G_N_ELEMENTS(due); i++)
                if (due[i]) {
                    double left = fmax(0, due[i] - monotonic());
                    sleep = sleep < 0 ? left : fmin(sleep, left);
                }
            int r = poll(pfds, fds->len, sleep < 0 ? -1 : (int)ceil(sleep * 1000));
            if (r > 0)
                for (guint i = 1; i < fds->len; i++)
                    other = other || pfds[i].revents;
        }
        char drain[512];
        while (read(S.wakeup[0], drain, sizeof(drain)) > 0)
            ;
        bool moves = true;
        for (xcb_generic_event_t *e = queued ? queued : xcb_poll_for_event(S.x); e; e = xcb_poll_for_event(S.x)) {
            moves = (e->response_type & 0x7f) == XCB_CONFIGURE_NOTIFY && moves;
            monitor_event(e);
            input_event(e);
            free(e);
        }
        check_x();
        if (S.hotplug_at && monotonic() >= S.hotplug_at && !S.stopping)
            hotplug();
        if (S.input_at && monotonic() >= S.input_at && !S.stopping)
            input_again();
        /* Without a timeout the taskbar is up: windows that only move or
         * change size (each step of a drag) need no check. */
        if (timeout >= 0 || !moves || S.stopping || other) {
            if (S.guard && !S.stopping)
                screen_handle(S.guard);
            break;
        }
    }
    g_free(pfds);
    g_array_free(fds, TRUE);
}

/* Wine ---------------------------------------------------------------------------- */

static void stop_wine(void)
{
    char *directory = g_path_get_dirname(S.wine);
    char *server = path(directory, "wineserver", NULL);
    for (guint i = 0; i < S.wine_envs->len; i++) {
        char **env = S.wine_envs->pdata[i];
        char **kill_command = strv_new(server, "-k", NULL), **wait_command = strv_new(server, "-w", NULL);
        run_command(kill_command, env, NULL, false, 10);
        run_command(wait_command, env, NULL, false, 10);
        g_strfreev(kill_command);
        g_strfreev(wait_command);
    }
    g_free(server);
    g_free(directory);
}

/* Tell the user why the session ends before it has a desktop, in a terminal:
 * a line in the session's language, and DETAIL. */
static void notice(const char *detail, const char *ja, const char *en)
{
    const char *locale = json_str(S.config, "locale", "");
    bool japanese = g_str_has_prefix(locale, "ja");
    hide_welcome();
    char **env = env_set(g_get_environ(), "TEXT", japanese ? ja : en);
    env = env_set(env, "DETAIL", detail);
    env = env_set(env, "KEY", japanese ? "Enter キーを押すとログイン画面に戻ります。" : "Press Enter to return to the login screen.");
    if (*locale)
        env = env_set(env, "LC_ALL", locale);
    char **command = strv_new("xterm", "-u8", "-fa", "Monospace:lang=en", "-fs", "10", "-geometry", "80x12+80+80", "-title", "win4wine",
                              "-e", "sh", "-c", "printf '\\n %b\\n\\n %s\\n\\n %s\\n' \"$TEXT\" \"$DETAIL\" \"$KEY\"; "
                              "timeout --foreground 120 sh -c 'read -r _'", NULL);
    run_command(command, env, NULL, false, 130);
    g_strfreev(command);
    g_strfreev(env);
}

/* One session at a time runs in the prefix that all shells share: it holds a
 * lock for its life. Wine programs that are there without a session are an
 * earlier one's, and would keep the shell's part from being changed. */
static void claim_prefix(void)
{
    char *directory = path(S.prefix, ".win4wine", NULL), *file = path(directory, "session.lock", NULL);
    g_mkdir_with_parents(directory, 0755);
    int fd = open(file, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) {
        double end = monotonic() + 10; /* for one that is ending */
        int busy;
        while ((busy = flock(fd, LOCK_EX | LOCK_NB)) && errno == EWOULDBLOCK && monotonic() < end)
            sleep_seconds(0.2);
        if (busy && errno == EWOULDBLOCK) {
            notice("", "このユーザーの別のセッションが動いています。\n 先にそちらからログオフしてください。",
                   "Another session of this user is running. Log off from it first.");
            fatal("another session runs in %s", S.prefix);
        }
    }
    g_free(file);
    g_free(directory);
    char *bin = g_path_get_dirname(S.wine), *server = path(bin, "wineserver", NULL);
    char **env = env_set(g_get_environ(), "WINEPREFIX", S.prefix);
    char **kill_command = strv_new(server, "-k", NULL), **wait_command = strv_new(server, "-w", NULL);
    run_command(kill_command, env, NULL, false, 10);
    run_command(wait_command, env, NULL, false, 10);
    g_strfreev(kill_command);
    g_strfreev(wait_command);
    g_strfreev(env);
    g_free(server);
    g_free(bin);
}

/* The shell's part of the prefix that all shells share, from its template
 * (w4w shared): the shell of the last login gives way to this one's. HOW:
 * "use", or "prepare", which also imports the shells' earlier prefixes where
 * scripts/setup.sh could not, under a running session. */
static void use_template(const char *how)
{
    if (!S.template)
        return;
    if (!strcmp(how, "use"))
        claim_prefix();
    char *w4w = path(S.root, W4W, NULL);
    char **command = strv_new(w4w, "shared", how, S.prefix, S.shell->key, S.template, NULL);
    double started = monotonic();
    char *log = path(g_get_user_runtime_dir(), "win4wine-shared.log", NULL), *text = NULL;
    unlink(log);
    int result = run_command(command, NULL, log, false, -1);
    if (g_file_get_contents(log, &text, NULL, NULL))
        say("%s", g_strstrip(text));
    if (result) {
        notice(text ? text : "", "シェルを切り替えられません。", "The shell cannot be changed.");
        fatal("w4w shared failed");
    }
    g_free(text);
    g_free(log);
    say("%s is ready for %s (%.1f s)", S.prefix, S.shell->key, monotonic() - started);
    g_strfreev(command);
    g_free(w4w);
}

/* The programs' prefix must not be outdated when the session's first Wine
 * program starts there (the proxy, the shell): Wine would update it by
 * itself, with its offer to install Wine Mono (which XP's own Add or Remove
 * Programs answers) and with its registrations over the shell's, after which
 * the shell is a folder window and no desktop. The update is the stage's,
 * which registers the shell again; the prefix of all shells has the record
 * with the template's part (w4w shared). Where they leave it outdated all
 * the same, w4w wine-hold has Wine leave the prefix alone: the session runs
 * as before the update, and the next login's stage or w4w shared brings it. */
static void hold_update(void)
{
    if (prefix_update(S.wine, S.prefix) != PREFIX_OUTDATED)
        return;
    char *w4w = path(S.root, W4W, NULL);
    char **command = strv_new(w4w, "wine-hold", S.prefix, "--wine", S.wine, NULL);
    int result = run_command(command, NULL, NULL, false, 60);
    if (result)
        say("%s is not up to date with this Wine, and w4w wine-hold failed (%d): Wine updates it by itself", S.prefix,
            result);
    else
        say("%s is not up to date with this Wine: its update waits for the next login", S.prefix);
    g_strfreev(command);
    g_free(w4w);
}

/* XP Explorer's additions that an update during a session could not make
 * (scripts/setup.sh leaves the file); the Welcome screen covers it. Once: a
 * failure must not slow down every login. */
static void add_additions(void)
{
    if (S.template && access(S.template, W_OK))
        return; /* the template of all users: scripts/setup.sh made it whole */
    char *prefix = S.template ? S.template : S.prefix;
    char *pending = path(prefix, ".additions-pending", NULL);
    if (S.xp && !S.wine_waits && is_file(pending)) {
        char *script = path(S.root, "scripts/xp-additions.sh", NULL);
        char *log = path(S.state, "additions.log", NULL);
        /* Its whole process group, if it hangs: the login must go on. */
        char **command = strv_new("timeout", "-k", "10", "1200", script, prefix, S.wine, NULL);
        double started = monotonic();
        int result = run_command(command, NULL, log, false, -1);
        if (result)
            say("The XP Explorer additions failed (%d): see %s and run scripts/setup.sh again", result, log);
        else
            say("Added the XP Explorer additions in %.0f s", monotonic() - started);
        unlink(pending);
        g_strfreev(command);
        g_free(log);
        g_free(script);
    }
    g_free(pending);
}

typedef struct {
    char *name;
    int x, width, height; /* the place now, the mode's size */
    bool turned;
} Output;

static void output_free(gpointer p)
{
    g_free(((Output *)p)->name);
    g_free(p);
}

static int json_whole(const Json *object, const char *key)
{
    Json *v = json_get(object, key);
    return v && v->type == J_NUMBER ? (int)v->number : 0;
}

static gint by_x(gconstpointer a, gconstpointer b)
{
    return (*(Output *const *)a)->x - (*(Output *const *)b)->x;
}

/* The width that OUTPUT has in the layout with SCALE and its SETTINGS. */
static int output_width(const Output *output, const Json *settings, double scale)
{
    int width = output->width, height = output->height, w, h;
    const char *mode = json_str(settings, "custom_mode", json_str(settings, "mode", ""));
    if (sscanf(mode, "%dx%d", &w, &h) == 2)
        width = w, height = h;
    bool turned = output->turned;
    Json *transform = json_get(settings, "transform");
    if (transform) {
        char *text = transform->type == J_STRING ? g_strdup(transform->string) : json_dump(transform);
        turned = g_str_has_suffix(text, "90") || g_str_has_suffix(text, "270");
        g_free(text);
    }
    return (int)((turned ? height : width) / scale);
}

/* Wayland: the outputs' scale and place (wlr-randr), and Win32's primary monitor.
 *
 * The compositor puts the primary output first for Xwayland and makes it
 * RandR's primary; Wine puts Win32's 0,0 at its top-left. Without "primary"
 * in the configuration it is the leftmost output.
 *
 * The shell and Windows programs draw at LogPixels themselves, whatever the
 * scale; Linux applications take it from the output. An output without a
 * "scale" of its own gets the shell's, so that both have the same size, unless
 * the configuration places outputs: the places are for the scales written there.
 * The compositor leaves an output where it is when the scale of the one beside
 * it changes, so they are put in a row again (wlr-randr 0.4 has no --right-of). */
static void configure_outputs(void)
{
    if (S.primary) {
        char *target = path(S.ipc, "primary", NULL), *tmp = path(S.ipc, "primary.tmp", NULL);
        char *text = g_strconcat(S.primary, "\n", NULL);
        write_atomic(target, text, tmp);
        g_free(text);
        g_free(target);
        g_free(tmp);
    }
    GPtrArray *names = g_ptr_array_new_with_free_func(output_free);
    char **list = strv_new("wlr-randr", "--json", NULL);
    char *listing = run_output(list, S.env, 10);
    g_strfreev(list);
    Json *outputs = listing ? json_parse(listing, NULL) : NULL;
    bool valid = outputs && outputs->type == J_ARRAY;
    for (guint i = 0; valid && i < outputs->items->len; i++) {
        Json *o = outputs->items->pdata[i];
        Json *name = json_get(o, "name"), *enabled = json_get(o, "enabled");
        if (!name || name->type != J_STRING) {
            valid = false;
            break;
        }
        if (enabled && !json_is_true(enabled))
            continue;
        Output *output = g_new0(Output, 1);
        output->name = g_strdup(name->string);
        output->x = json_whole(json_get(o, "position"), "x");
        const char *transform = json_str(o, "transform", "");
        output->turned = g_str_has_suffix(transform, "90") || g_str_has_suffix(transform, "270");
        Json *modes = json_get(o, "modes");
        for (guint k = 0; modes && modes->type == J_ARRAY && k < modes->items->len; k++) {
            Json *mode = modes->items->pdata[k], *current = json_get(mode, "current");
            if (current && json_is_true(current)) {
                output->width = json_whole(mode, "width");
                output->height = json_whole(mode, "height");
            }
        }
        g_ptr_array_add(names, output);
    }
    g_ptr_array_sort(names, by_x);
    if (!valid) {
        g_ptr_array_set_size(names, 0);
        say("wlr-randr is not available: outputs keep their settings");
    }
    json_free(outputs);
    g_free(listing);
    bool follow = S.dpi > DPI_DEFAULT;
    for (guint i = 0; i < names->len; i++)
        follow = follow && !json_get(json_get(S.outputs, ((Output *)names->pdata[i])->name), "position");
    int x = 0;
    char **command = strv_new("wlr-randr", NULL);
    for (guint i = 0; i < names->len; i++) {
        Output *output = names->pdata[i];
        const char *name = output->name;
        Json *settings = json_get(S.outputs, name);
        if (!settings && !follow)
            continue;
        /* One call for all outputs: one at a time, the compositor would move
         * the others out of the way in between. */
        strv_append(&command, "--output");
        strv_append(&command, name);
        const char *options[][2] = { { "mode", "--mode" }, { "custom_mode", "--custom-mode" },
                                     { "position", "--pos" }, { "scale", "--scale" },
                                     { "transform", "--transform" } };
        for (int k = 0; k < 5; k++) {
            Json *v = json_get(settings, options[k][0]);
            if (!v)
                continue;
            char *text = v->type == J_STRING ? g_strdup(v->string) : json_dump(v);
            if (v->type == J_BOOL)
                text = (g_free(text), g_strdup(v->boolean ? "True" : "False"));
            strv_append(&command, options[k][1]);
            strv_append(&command, text);
            g_free(text);
        }
        if (!follow)
            continue;
        double scale = dpi_output_scale(S.dpi);
        char text[G_ASCII_DTOSTR_BUF_SIZE];
        Json *own = json_get(settings, "scale");
        if (own) {
            char *number = own->type == J_STRING ? g_strdup(own->string) : json_dump(own);
            scale = g_ascii_strtod(number, NULL);
            g_free(number);
        } else {
            strv_append(&command, "--scale");
            strv_append(&command, g_ascii_formatd(text, sizeof(text), "%.6f", scale));
        }
        if (names->len > 1 && scale > 0) {
            snprintf(text, sizeof(text), "%d,0", x);
            strv_append(&command, "--pos");
            strv_append(&command, text);
            x += output_width(output, settings, scale);
        }
    }
    if (g_strv_length(command) > 1)
        run_command(command, S.env, NULL, false, 10);
    g_strfreev(command);
    g_ptr_array_free(names, TRUE);
}

/* At a log off, end what else runs in the login session (session/logoff.c), while the X server is still there. */
static void end_programs(void)
{
    char *scope = logoff_login_scope(g_getenv("DISPLAY"), NULL, NULL);
    if (!scope)
        return; /* not the session's own supervisor */
    GArray *members = logoff_members(scope);
    g_free(scope);
    if (!members) {
        printf("Could not end the login session's other programs: %s\n", strerror(errno));
        fflush(stdout);
        return;
    }
    pid_t keep = S.welcome ? S.welcome->pid : 0;
    GPtrArray *ended = g_ptr_array_new_with_free_func(g_free), *left = g_ptr_array_new_with_free_func(g_free);
    logoff_end((pid_t *)members->data, members->len, &keep, keep ? 1 : 0, LOGOFF_WAIT, ended, left);
    const char *headings[] = { "Ended at log off", "Still running after SIGTERM" };
    GPtrArray *lists[] = { ended, left };
    for (int k = 0; k < 2; k++)
        if (lists[k]->len) {
            g_ptr_array_add(lists[k], NULL);
            char *joined = g_strjoinv(", ", (char **)lists[k]->pdata);
            printf("%s: %s\n", headings[k], joined);
            fflush(stdout);
            g_free(joined);
        }
    g_ptr_array_free(ended, TRUE);
    g_ptr_array_free(left, TRUE);
    g_array_free(members, TRUE);
}

/* An update of win4wine, or a shell being added, by the settings tool (w4w
 * setup-tool job): the log off waits, as Windows does for its updates. The
 * log-off screen says so, or a terminal window without one. */
static void wait_for_update(void)
{
    char *root = settings_root(), *lock = path(root, ".local/setup-tool/job.lock", NULL);
    g_free(root);
    int fd = open(lock, O_RDWR | O_CLOEXEC);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK) {
        say("the log off waits for the update");
        Proc *window = NULL;
        if (S.welcome && !proc_poll(S.welcome))
            tell_welcome("updating");
        else {
            const char *locale = json_str(S.config, "locale", "");
            char **env = env_set(g_get_environ(), "TEXT",
                                 g_str_has_prefix(locale, "ja")
                                     ? "win4wine を更新しています。\n 終わるとログオフします。電源を切らないでください。"
                                     : "win4wine is being updated. The log off goes on when it is finished.\n Please do not turn the computer off.");
            if (*locale)
                env = env_set(env, "LC_ALL", locale);
            char **command = strv_new("xterm", "-u8", "-fa", "Monospace:lang=en", "-fs", "10", "-geometry", "80x8+80+80", "-title",
                                      "win4wine", "-e", "sh", "-c", "printf '\\n %b\\n' \"$TEXT\"; exec sleep infinity", NULL);
            window = spawn_env(command, "update-wait", env);
            g_strfreev(command);
            g_strfreev(env);
        }
        /* The window may be closed; the wait goes on. */
        while (flock(fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK)
            sleep_seconds(0.5);
        if (window)
            halt1(window);
        tell_welcome("logoff");
    }
    if (fd >= 0)
        close(fd);
    g_free(lock);
}

/* The session ----------------------------------------------------------------------- */

/* How an explorer.exe that the user ran ended, from xptray.exe (watch_shell): 0 on
 * purpose, 1 not; -1 while it runs. */
static int other_shell_ended(void)
{
    char *text = read_text(S.shell_ended);
    int ended = text && strchr(text, '\n') ? strcmp(text, "0\n") != 0 : -1;
    g_free(text);
    return ended;
}

static bool end_requested(Proc *shell)
{
    /* Finish the session after an XP log off, shut down or restart. */
    char *text = read_text(S.request);
    if (!text)
        return false;
    char *request = g_strstrip(text);
    if (strcmp(request, "logoff") && strcmp(request, "shutdown") && strcmp(request, "reboot")) {
        g_free(text);
        return false;
    }
    close_guard();
    /* wineboot has asked the programs, and the shutdown below is our own. */
    if (S.shutdown_watch)
        halt1(S.shutdown_watch);
    show_welcome("logoff");
    wait_welcome(5);
    wait_for_update();
    /* Exit Windows' sound when shutting down or restarting, as XP and Windows 7
     * play them; XP and Windows 2000 play it at a log off too. */
    Proc *sound = play_sound(!strcmp(request, "logoff") && !S.win2k && !S.xp ? "WindowsLogoff" : "SystemExit");
    proc_wait(shell, 30); /* let wineboot end the applications first */
    if (sound)
        proc_wait(sound, 10); /* the log off sound ends before the session */
    char *extra = g_strdup_printf(",\n  \"request\": \"%s\"", request);
    status_write("ending", extra);
    g_free(extra);
    tell_welcome("saving");
    if (!S.compositor) {
        /* A rotation made from Linux, for the next logon (session/settings.c). */
        char *helper = bridge("settings");
        char **record = strv_new(helper, "display-logoff", NULL);
        run_command(record, S.env, NULL, false, 10);
        g_strfreev(record);
        g_free(helper);
    }
    tell_welcome("saved");
    S.stopping = true;
    char **command = !strcmp(request, "shutdown") ? S.shutdown_command
                   : !strcmp(request, "reboot")   ? S.reboot_command : NULL;
    if (command) {
        tell_welcome("shutdown");
        if (!S.compositor)
            tell_welcome("stay"); /* systemd ends the session's programs together, this one too */
        sleep_seconds(0.5); /* for the screen to show the line */
        S.powering_off = true;
        /* Not one of the session's processes, which close_session ends. */
        SpawnOptions o = { .devnull_out = true, .new_session = true };
        proc_free(proc_spawn(command, &o));
    }
    g_free(text);
    return true;
}

/* Windows 7's files have their texts in MUI files, of which the prefix holds
 * the installation medium's language only (C:\w7\ja-JP), and Wine looks for
 * the session's language and for en-US (patch ntdll-mui-files). Without either the shell
 * has no menus or strings and ends at once: say so in the log, and in the
 * recovery terminal when it comes to that. LOCALE is the session's. */
static void check_language(const char *locale)
{
    if (!S.win7)
        return;
    /* ja_JP.UTF-8@x is ja-JP; C and POSIX are en-US */
    char *wanted = g_strdup(locale ? locale : "");
    wanted[strcspn(wanted, ".@")] = 0;
    g_strdelimit(wanted, "_", '-');
    if (!*wanted || !g_ascii_strcasecmp(wanted, "C") || !g_ascii_strcasecmp(wanted, "POSIX")) {
        g_free(wanted);
        wanted = g_strdup("en-US");
    }
    char *folder = path(S.prefix, "drive_c/w7", NULL), *held = NULL;
    if (S.template && !g_file_test(folder, G_FILE_TEST_IS_DIR)) {
        g_free(folder);
        folder = path(S.template, "drive_c/w7", NULL);
    }
    bool found = false;
    GDir *dir = g_dir_open(folder, 0, NULL);
    const char *name;
    while (dir && (name = g_dir_read_name(dir))) {
        char *mui = path(folder, name, "w7-explorer.exe.mui", NULL);
        if (is_file(mui)) {
            /* A locale without a country ("ja") is its language's default one. */
            size_t n = strlen(wanted);
            if (!g_ascii_strcasecmp(name, "en-US") || !g_ascii_strcasecmp(name, wanted) ||
                (!strchr(wanted, '-') && !g_ascii_strncasecmp(name, wanted, n) && name[n] == '-'))
                found = true;
            else if (!held)
                held = g_strdup(name);
        }
        g_free(mui);
    }
    if (dir)
        g_dir_close(dir);
    if (!found && held) {
        char *works = g_strdup(held);
        g_strdelimit(works, "-", '_');
        say("The session's locale is %s, but the prefix holds Windows 7's texts in %s only (the installation "
            "medium's language): the shell is not expected to start. Set \"locale\" in %s to %s.UTF-8",
            locale && *locale ? locale : "unset", held, S.config_path, works);
        bool japanese = g_str_has_prefix(json_str(S.config, "locale", ""), "ja");
        S.language_notice = g_strdup_printf(
            japanese ? "Windows 7 のシェルを起動できませんでした。\n\n"
                       " セッションのロケールは %s ですが、この prefix にある Windows 7 の表示言語は\n"
                       " %s だけです（インストール メディアの言語）。\n\n"
                       " %s の\n"
                       " \"locale\" を %s.UTF-8 にして、ログインし直してください。"
                     : "The Windows 7 shell could not be started.\n\n"
                       " The session's locale is %s, but this prefix holds Windows 7's display\n"
                       " language %s only (the installation medium's language).\n\n"
                       " Set \"locale\" in %s\n"
                       " to %s.UTF-8 and log in again.",
            locale && *locale ? locale : "-", held, S.config_path, works);
        g_free(works);
    }
    g_free(held);
    g_free(folder);
    g_free(wanted);
}

static void fallback(void)
{
    hide_welcome();
    if (S.guard)
        screen_stop_saving(S.guard);
    char **env = g_strdupv(S.env);
    env = g_environ_unsetenv(env, "WIN4WINE_EXTERNAL_SHELL");
    env = g_environ_unsetenv(env, "WIN4WINE_SHELL");
    /* Native shell COM registrations can also affect builtin explorer. Keep
     * recovery independent of both the XP files and their registry entries. */
    char *recovery = path(S.prefix, "recovery", NULL);
    env = env_set(env, "WINEPREFIX", recovery);
    g_free(recovery);
    env = env_set(env, "WINEDLLOVERRIDES",
                  "explorer,shell32,shdocvw,browseui,shlwapi,comctl32,uxtheme=b;mscoree,mshtml=;winemenubuilder.exe=d");
    g_ptr_array_add(S.wine_envs, env);
    status("fallback");
    /* A Wine desktop plus file browser and a native terminal gives an escape route. */
    char *home = windows_path(g_get_home_dir());
    char **explorer = strv_new(S.wine, "explorer", home, NULL);
    char **xterm = strv_new("xterm", "-title", "win4wine shell recovery", NULL);
    if (S.language_notice) {
        /* The reason first, then the shell as without one. */
        const char *more[] = { "-u8", "-fa", "Monospace:lang=en", "-fs", "10", "-e", "sh", "-c",
                               "printf '\\n %s\\n\\n' \"$WIN4WINE_NOTICE\"; unset WIN4WINE_NOTICE; "
                               "exec \"${SHELL:-/bin/sh}\"", NULL };
        for (int i = 0; more[i]; i++)
            strv_append(&xterm, more[i]);
    }
    Proc *browser = spawn_env(explorer, "fallback", env);
    char **terminal_env = S.language_notice ? env_set(g_strdupv(env), "WIN4WINE_NOTICE", S.language_notice) : NULL;
    Proc *terminal = spawn_env(xterm, "recovery-terminal", terminal_env ? terminal_env : env);
    g_strfreev(terminal_env);
    g_strfreev(explorer);
    g_strfreev(xterm);
    g_free(home);
    while (!S.stopping) {
        check_wm("during the fallback");
        if (proc_poll(browser) && proc_poll(terminal))
            break;
        Proc *procs[] = { S.wm, browser, terminal };
        wait_for(procs, 3, -1);
    }
}

static void run(void)
{
    if (S.compositor) {
        /* win4wine's labwc manages the windows; it ends the session when this exits. */
        configure_outputs();
    } else {
        /* The screen resolution that Display Properties kept (session/settings.c). */
        char *helper = bridge("settings");
        char **command = strv_new(helper, "display-restore", NULL);
        if (run_command(command, S.env, NULL, false, 30) == -1001)
            say("display-restore did not finish");
        g_strfreev(command);
        g_free(helper);
        watch_monitors();
        watch_input();
    }
    if (S.xp) {
        /* The WM's Ctrl+Alt+Delete (bridge-wm/wm.c): XP's security dialog, from these
         * files, while the IPC folder says that the logon is classic. */
        mark_classic();
        char *assets = xp_assets();
        S.env = env_set(S.env, "WIN4WINE_CLASSIC", assets);
        g_free(assets);
    }
    show_welcome("logon");
    if (S.tear_free)
        wait_welcome(1); /* until then the logon screen's picture may move on the root window */
    Proc *frames = start_frames();
    if (!S.compositor) {
        start_wm();
        wait_wm(3);
        check_wm("at its start");
    }
    GArray *frames_restarts = g_array_new(FALSE, FALSE, sizeof(double));
    if (S.cursor_theme && !S.compositor) {
        char *xsetroot = which("xsetroot");
        if (xsetroot) {
            /* The WM's root cursor comes from the core cursor font; xsetroot takes the theme's. */
            char **command = strv_new(xsetroot, "-cursor_name", "left_ptr", NULL);
            run_command(command, S.env, NULL, false, -1);
            g_strfreev(command);
            g_free(xsetroot);
        }
    }
    /* Linux tray icons (StatusNotifierItem) reach the XP notification area
     * through the proxy; the input method shows its mode there. */
    char *tray_bridge = bridge("tray");
    if (is_executable(tray_bridge)) {
        char **command = strv_new(tray_bridge, "--ipc", S.ipc, NULL);
        spawn(command, "tray");
        g_strfreev(command);
    } else
        say("No tray bridge at %s: run bridge-wm/build.sh (scripts/setup.sh does)", tray_bridge);
    g_free(tray_bridge);
    /* Linux applications' notifications (libnotify) show as the shell's own
     * balloons, through the proxy. */
    char *notify_bridge = bridge("notify");
    if (is_executable(notify_bridge)) {
        char **command = strv_new(notify_bridge, "--ipc", S.ipc, NULL);
        spawn(command, "notify");
        g_strfreev(command);
    } else
        say("No notification bridge at %s: run bridge-wm/build.sh (scripts/setup.sh does)", notify_bridge);
    g_free(notify_bridge);
    Proc *im = start_input_method();
    GArray *im_restarts = g_array_new(FALSE, FALSE, sizeof(double));
    /* The keyboard layout is set meanwhile; Wine reads it when it starts. */
    Proc *layout = keyboard();
    /* The mouse and keyboard settings of Mouse and Keyboard Properties, which Wine
     * and the Scrolling page pass on as they change (session/settings.c). */
    char *settings = bridge("settings");
    char **input = strv_new(settings, "input-prefix", S.prefix, NULL);
    spawn(input, "input");
    g_strfreev(input);
    g_free(settings);
    /* Install only the shell family in this dedicated prefix. Runtime overrides select them. */
    char *w4w = path(S.root, W4W, NULL);
    char **command = strv_new(w4w, S.shell->stage[0], NULL);
    if (S.shell->stage[1])
        strv_append(&command, S.shell->stage[1]);
    strv_append(&command, S.template ? S.template : S.prefix);
    strv_append(&command, "--wine");
    strv_append(&command, S.wine);
    add_additions();
    /* The template is ready for the Wine that still waits (scripts/setup.sh):
     * the present one would take it back to its own version. */
    bool ahead = S.wine_waits && S.template && prefix_update(S.wine, S.template) == PREFIX_OUTDATED;
    /* The locale the shell will run in, which need not be the prefix's. */
    const char *locale = json_str(S.config, "locale", NULL);
    if (!locale || !*locale)
        locale = getenv("LC_ALL");
    if (!locale || !*locale)
        locale = getenv("LANG");
    char **stage_env = g_environ_setenv(g_get_environ(), "WIN4WINE_LOCALE", locale ? locale : "", TRUE);
    bool all_users = S.template && access(S.template, W_OK); /* staged by scripts/setup.sh */
    int staged = all_users || ahead ? 0 : run_command(command, stage_env, NULL, false, -1);
    if (ahead)
        say("%s is for the new Wine already: left as it is", S.template);
    g_strfreev(stage_env);
    g_strfreev(command);
    g_free(w4w);
    if (staged != 0)
        fatal("w4w %s failed (%d)", S.shell->stage[0], staged);
    if (!all_users)
        use_template("prepare"); /* with what the stage brought, after an update */
    if (S.xp)
        share_picture();
    hold_update(); /* before the session's first Wine program there */
    if (S.xp)
        set_logon_type();
    check_language(locale);
    if (layout && !proc_wait(layout, 30))
        halt1(layout);
    /* Wine's desktop process keeps the environment of the program that started
     * it. The stage stops any Wine it started; this is for one left from an
     * earlier session, so that the shell starts the desktop. */
    stop_wine();
    GArray *crashes = g_array_new(FALSE, FALSE, sizeof(double));
    int attempt = 0;
    while (!S.stopping) {
        check_wm("during the session");
        attempt++;
        unlink(S.request);
        char *ipc_win = windows_path(S.ipc);
        char **proxy_command = strv_new(S.wine, S.proxy, ipc_win, NULL);
        /* The XP, Windows 7 and Windows 2000 sessions' proxy also follows their
         * input languages (session/keyboard.c). */
        if (S.xp || S.win7 || S.win2k) {
            char *follow = bridge("keyboard");
            strv_append(&proxy_command, follow);
            g_free(follow);
        }
        Proc *proxy = spawn(proxy_command, "proxy");
        g_strfreev(proxy_command);
        g_free(ipc_win);
        char **shell_command = strv_new(S.wine, S.shell->command, NULL);
        Proc *shell = spawn(shell_command, "xp-shell");
        g_strfreev(shell_command);
        double started = monotonic();
        Progress progress = { started, session_cpu(), false };
        bool ready = false;
        double missing = -1; /* since when the started shell's taskbar is away */
        bool left = false;   /* XP's explorer was ended on purpose; the session goes on */
        bool again = false;  /* ... and one that the user ran is the shell now */
        while (!S.stopping) {
            check_wm("during the session");
            if (im && proc_poll(im))
                im = restart_input_method(im_restarts);
            if (frames && proc_poll(frames))
                frames = restart_frames(frames, frames_restarts);
            bool has_tray = tray();
            if (has_tray && !ready) {
                ready = true;
                char *extra = g_strdup_printf(",\n  \"attempt\": %d", attempt);
                status_write("xp-shell", extra);
                g_free(extra);
                if (!S.compositor)
                    wait_desktop(1.5);
                hide_welcome();
                if (attempt == 1)
                    play_logon_sound();
                start_guard();
                start_removable();
                start_shutdown_watch();
                /* One at a time, while the desktop is already usable */
                Due tasks[] = { { 5, start_linux_menu }, { 8, start_shell_verbs }, { 9, reconnect_drives },
                                { 10, start_drive_watch }, { 11, start_autorun },
                                { 12, start_shares }, { 15, start_network_places }, { 60, daily_check } };
                later(tasks, G_N_ELEMENTS(tasks));
            }
            /* 0 when the shell was ended on purpose, 1 when it ended otherwise, -1 while it runs. */
            int ended = again ? other_shell_ended() : proc_poll(shell) ? shell->status != 0 : -1;
            if (ready && has_tray) {
                missing = -1;
                if (left) {
                    left = false;
                    again = true;
                    unlink(S.shell_ended);
                }
            }
            else if (ready && S.xp && !is_file(S.request) && (left || ended == 0)) {
                /* As XP after Task Manager's End Process (exit status 0 in Wine;
                 * a crash has another): nothing restarts, the windows keep their
                 * frames and the wallpaper stays. A new explorer may be run. */
                if (!left)
                    show_desktop();
                left = true;
                missing = -1;
            }
            else if (ready && (ended != -1 || is_file(S.request)))
                break; /* The shell exited, or logs off: no waiting for the taskbar. */
            else if (ready && missing < 0)
                missing = monotonic();
            else if (ready && monotonic() - missing > TASKBAR_GRACE)
                break;
            if (!ready) {
                double waited = monotonic() - started;
                bool going_on = still_starting(&progress);
                if (proc_poll(shell) || (waited > S.readiness_timeout && !going_on) ||
                    waited > MAX(S.readiness_timeout, READINESS_LIMIT))
                    break;
            }
            if (proc_poll(proxy))
                break;
            /* While the shell starts, its taskbar may get its class or size
             * without an event this client sees; check every second. */
            if (S.guard && S.xp && screen_logon_changed(S.guard))
                apply_logon_options();
            double next_due = run_due();
            Proc *procs[] = { S.wm, im, frames, proxy, shell };
            wait_for(procs, 5, ready && missing < 0 && !left ? next_due : 1);
        }
        if (S.stopping)
            break;
        g_array_set_size(S.due, 0); /* the next shell's start plans them again */
        if (end_requested(shell))
            break;
        halt1(shell);
        halt1(proxy);
        /* Release the prior desktop manager too; environment is inherited at its creation. */
        stop_wine();
        double now = monotonic();
        g_array_append_val(crashes, now);
        while (crashes->len && now - g_array_index(crashes, double, 0) > 120)
            g_array_remove_index(crashes, 0);
        char *extra = g_strdup_printf(",\n  \"attempt\": %d,\n  \"failures\": %u", attempt, crashes->len);
        status_write("retry", extra);
        g_free(extra);
        if ((int)crashes->len >= S.failures) {
            fallback();
            break;
        }
        sleep_seconds(1);
    }
    g_array_free(crashes, TRUE);
    g_array_free(im_restarts, TRUE);
    g_array_free(frames_restarts, TRUE);
}

static void close_session(void)
{
    S.stopping = true;
    close_guard();
    /* Reversed, as they were started; the mounter after Wine. */
    GPtrArray *ending = g_ptr_array_new();
    for (int i = S.processes->len - 1; i >= 0; i--)
        if (S.processes->pdata[i] != S.mounter)
            g_ptr_array_add(ending, S.processes->pdata[i]);
    halt((Proc **)ending->pdata, ending->len);
    g_ptr_array_free(ending, TRUE);
    stop_wine();
    /* After Wine, which may hold files open: it locks the encrypted drives it unlocked. */
    if (S.mounter)
        halt1(S.mounter);
    /* Linux programs that left their process groups. The system ends them
     * itself when it shuts down; a Wayland session is the compositor's. */
    if (!S.powering_off && !S.compositor)
        end_programs();
    if (S.powering_off && S.compositor && S.welcome && !proc_poll(S.welcome)) {
        /* The compositor ends with this process, and the shut-down screen with it
         * (on X11 it stays as the root window's background): keep it until the
         * system ends the session, as Windows shows it until the power goes off. */
        struct pollfd p = { S.wakeup[0], POLLIN, 0 };
        poll(&p, 1, POWER_OFF_WAIT * 1000);
    }
    /* The log-off screen leaves its last image as the root window's background. When the
     * computer goes off it stays itself, moving, until the X server ends. */
    if (!S.powering_off || S.compositor)
        hide_welcome();
    reap();
    if (S.x)
        xcb_disconnect(S.x);
    S.x = NULL;
    char **rm = strv_new("rm", "-rf", "--", S.ipc, NULL);
    run_command(rm, NULL, NULL, true, 30);
    g_strfreev(rm);
    status("stopped");
}

static void on_signal(int signal_number)
{
    (void)signal_number;
    int e = errno;
    S.stopping = true;
    (void)!write(S.wakeup[1], "x", 1);
    errno = e;
}

/* With "huge_pages": false, no transparent huge pages for this process and
 * what it starts, which all inherit it. They cost memory: khugepaged turns
 * areas with one used page into whole 2 MB pages. */
static void huge_pages(void)
{
    Json *v = json_get(S.config, "huge_pages");
    if (!v || v->type != J_BOOL || v->boolean)
        return;
    if (prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0))
        printf("Could not switch huge pages off: %s\n", strerror(errno)), fflush(stdout);
}

static char *resolve(const char *name, const char *value)
{
    if (!value)
        fatal("session.json has no \"%s\"", name);
    char *expanded = g_str_has_prefix(value, "~/") ? path(g_get_home_dir(), value + 2, NULL) : g_strdup(value);
    char *real = realpath(expanded, NULL);
    if (!real)
        fatal("%s: %s", expanded, strerror(errno));
    g_free(expanded);
    char *result = g_strdup(real);
    free(real);
    return result;
}

/* An update made during a session leaves its Wine beside the one in use
 * (scripts/setup.sh); it takes its place now, unless another session still
 * runs from that one. */
static void take_wine(void)
{
    char *w4w = path(S.root, W4W, NULL), *install = path(S.root, ".local/wine-install", NULL);
    char *next = g_strconcat(install, ".next", NULL);
    if (g_file_test(next, G_FILE_TEST_IS_DIR)) {
        char **command = strv_new(w4w, "wine-install", "--take", install, NULL);
        S.wine_waits = run_command(command, NULL, NULL, false, -1) != 0;
        say(S.wine_waits ? "the new Wine waits: programs still run from the present one" : "took the new Wine");
        g_strfreev(command);
    }
    g_free(next);
    g_free(install);
    g_free(w4w);
}

/* session.json "window_snap", true by default in every shell's session. */
static bool window_snap(Json *config)
{
    return json_truthy(config, "window_snap", true);
}

/* With an install for all users (scripts/system-install.sh), the user's
 * configuration comes from its .local/session.json: at the first login, and
 * once for a user who had a prefix in a checkout. */
static void personal_config(const char *config_path)
{
    char *defaults = path(checkout_root(), SYSTEM_CONFIG, NULL);
    if (is_file(defaults)) {
        char *w4w = path(checkout_root(), W4W, NULL);
        char **command = strv_new(w4w, "shared", "personal", defaults, config_path, NULL);
        if (run_command(command, NULL, NULL, false, -1))
            say("%s stays as it is", config_path);
        g_strfreev(command);
        g_free(w4w);
    }
    g_free(defaults);
}

static void setup(const char *config_path)
{
    char *error = NULL;
    S.config = json_read_file(config_path, &error);
    if (!S.config || S.config->type != J_OBJECT)
        fatal("%s: %s", config_path, error ? error : "not an object");
    S.config_path = g_strdup(config_path);
    huge_pages();
    S.root = g_strdup(checkout_root());
    take_wine();
    S.wine = resolve("wine", json_str(S.config, "wine", NULL));
    if (json_str(S.config, "template", NULL)) {
        S.template = resolve("template", json_str(S.config, "template", NULL));
        /* The first login of all makes the shared prefix. */
        if (json_str(S.config, "prefix", NULL))
            g_mkdir_with_parents(json_str(S.config, "prefix", NULL), 0755);
    }
    S.prefix = resolve("prefix", json_str(S.config, "prefix", NULL));
    /* The shell: XP's explorer from the user's media, or ReactOS's or Windows 7's explorer in a prefix made for it. */
    const char *key = json_str(S.config, "shell", "xp");
    S.shell = shell_find(key);
    if (!S.shell)
        fatal("Unsupported shell");
    use_template("use");
    char *marker_path = path(S.prefix, S.shell->marker, NULL);
    if (!is_file(marker_path))
        fatal("Expected a dedicated prefix with %s", S.shell->marker);
    g_free(marker_path);
    S.xp = !strcmp(S.shell->marker, "xp-shell.json");
    S.proxy = bridge("proxy.exe");
    if (!is_file(S.proxy))
        fatal("Build bridge-wm first");
    const char *state = json_str(S.config, "state", NULL);
    S.state = state ? g_strdup(state) : path(g_get_home_dir(), ".local/state/win4wine", NULL);
    g_mkdir_with_parents(S.state, 0700);
    /* The logs only grow while a session runs (Wine's debug channels and
     * restarts append). Each session starts them anew and keeps the previous
     * session's as NAME.log.1. */
    DIR *d = opendir(S.state);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)))
            if (g_str_has_suffix(e->d_name, ".log")) {
                char *from = path(S.state, e->d_name, NULL);
                char *to = g_strconcat(from, ".1", NULL);
                rename(from, to);
                g_free(from);
                g_free(to);
            }
        closedir(d);
    }
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    /* Under win4wine's labwc the compositor is the window manager and owns the IPC directory. */
    S.compositor = g_getenv("WIN4WINE_IPC") && *g_getenv("WIN4WINE_IPC") && g_getenv("WAYLAND_DISPLAY") &&
                   *g_getenv("WAYLAND_DISPLAY");
    if (S.compositor)
        S.ipc = resolve("WIN4WINE_IPC", g_getenv("WIN4WINE_IPC"));
    else {
        char *template = g_strdup_printf("%s/win4wine-%d-XXXXXX", runtime ? runtime : "/tmp", getuid());
        if (!mkdtemp(template))
            fatal("%s: %s", template, strerror(errno));
        S.ipc = template;
    }
    /* The tray bridge tells its own stale host (a session that ended without
     * taking it down) from a live one: this process is still here. */
    {
        char *pid = path(S.ipc, "supervisor.pid", NULL);
        char *text = g_strdup_printf("%d\n", (int)getpid());
        g_file_set_contents(pid, text, -1, NULL);
        g_free(text);
        g_free(pid);
    }
    /* Wine's errors, with the time, but not its fixmes: every program of the
     * session inherits this and writes to the shell's or the proxy's log.
     * (+seh logged each window message call of a 32-bit process, several MB
     * within minutes.) session.json's "debug" sets other channels. */
    S.env = g_get_environ();
    S.env = env_set(S.env, "WINEDEBUG", json_str(S.config, "debug", "+timestamp,fixme-all"));
    S.env = environment(S.env);
    S.env = terminal_defaults(S.env);
    /* Under the compositor, layered windows' translucent pixels are blended by
     * it; Wine leaves them as they are (Windows 7's Start button, patch dlls-external-win7-start-button). */
    if (S.compositor)
        S.env = env_set(S.env, "WIN4WINE_COMPOSITED", "1");
    /* The proxy snaps windows to half of the screen (Win+arrows, dragging to an
     * edge), as Windows 7 does: on by default in every shell, "window_snap": false turns it off. */
    if (window_snap(S.config))
        S.env = env_set(S.env, "WIN4WINE_WINDOW_SNAP", "1");
    S.tear_free = tear_free(S.config);
    Json *im = json_get(S.config, "input_method");
    if (im && im->type != J_NULL && !(im->type == J_STRING && !strcmp(im->string, "fcitx5")))
        fatal("Unsupported input_method");
    S.input_method = im && im->type == J_STRING ? im->string : NULL;
    if (S.input_method) {
        char *program = g_find_program_in_path(S.input_method);
        if (!program) {
            say("%s is not installed: no input method", S.input_method);
            S.input_method = NULL;
        }
        g_free(program);
    }
    if (S.input_method) {
        /* An input method framework already chosen for this login (for
         * example by im-config from Xsession) keeps its variables. */
        const char *names[] = { "XMODIFIERS", "GTK_IM_MODULE", "QT_IM_MODULE", "SDL_IM_MODULE", "CLUTTER_IM_MODULE" };
        bool chosen = false;
        for (int i = 0; i < 5; i++)
            chosen = chosen || (g_getenv(names[i]) && *g_getenv(names[i]));
        if (!chosen) {
            S.env = env_set(S.env, "XMODIFIERS", "@im=fcitx");
            S.env = env_set(S.env, "QT_IM_MODULE", "fcitx");
            S.env = env_set(S.env, "SDL_IM_MODULE", "fcitx");
            /* On Wayland GTK talks to fcitx5 through the compositor (text-input-v3). */
            if (!S.compositor)
                S.env = env_set(S.env, "GTK_IM_MODULE", "fcitx");
        }
    }
    /* Linux applications take the XP shell's DPI (LogPixels) and ClearType too. */
    S.dpi = dpi_prefix(S.prefix, !strcmp(S.shell->key, "xp") || !strcmp(S.shell->key, "win2k"));
    S.cleartype = dpi_prefix_cleartype(S.prefix);
    S.env = dpi_environment(S.env, S.dpi);
    /* Wayland: each output's scale, and the one Win32 takes as its primary monitor. */
    S.outputs = json_get(S.config, "outputs");
    Json *primary = json_get(S.config, "primary");
    if (primary && json_is_true(primary))
        S.primary = primary->type == J_STRING ? g_strdup(primary->string) : json_dump(primary);
    /* XP's cursors (greeter/install.sh installs them as an X cursor theme): winex11
     * shows Windows' standard cursors through the theme, Linux applications use it too. */
    Json *theme = json_get(S.config, "cursor_theme");
    const char *theme_name = !theme ? "win4wine-xp" : theme->type == J_STRING ? theme->string : NULL;
    if (theme_name && *theme_name && find_cursor_theme(theme_name)) {
        S.cursor_theme = g_strdup(theme_name);
        S.env = env_set(S.env, "XCURSOR_THEME", theme_name);
    }
    /* Linux applications take the XP shell's UI font: MS UI Gothic on
     * Japanese XP, Tahoma on Western XP (the prefix's "language"). */
    char *lang = language();
    Json *font = json_get(S.config, "linux_font");
    if (!font)
        S.linux_font = g_strdup(!strcmp(lang, "ja") ? "MS UI Gothic" : "Tahoma");
    else if (font->type == J_STRING && *font->string)
        S.linux_font = g_strdup(font->string);
    g_free(lang);
    S.linux_menu = json_truthy(S.config, "linux_menu", true);
    /* Devices on the local network in My Network Places (session/network-places.c):
     * true, false, or its options ("show", "limit", "grace"). */
    static Json yes = { .type = J_BOOL, .boolean = true };
    S.network_places = json_get(S.config, "network_places");
    if (!S.network_places)
        S.network_places = &yes;
    if (S.network_places->type != J_BOOL && S.network_places->type != J_OBJECT)
        fatal("Invalid network_places");
    /* USB sticks and memory cards mounted as they come (session/removable.c):
     * true, false, or {"forget_autoplay": true} to drop at each logon what
     * AutoPlay's "Always do the selected action" kept (for a demonstration). */
    S.removable = json_get(S.config, "removable");
    if (!S.removable)
        S.removable = &yes;
    if (S.removable->type != J_BOOL && S.removable->type != J_OBJECT)
        fatal("Invalid removable");
    if (S.removable->type == J_OBJECT && json_truthy(S.removable, "forget_autoplay", false))
        S.env = env_set(S.env, "WIN4WINE_AUTOPLAY_FORGET", "1");
    S.composite = json_truthy(S.config, "composite", true);
    S.wm_starts = g_array_new(FALSE, FALSE, sizeof(double));
    S.due = g_array_new(FALSE, FALSE, sizeof(Due));
    /* Wine's ExitWindowsEx records log off / shut down / restart here, so that
     * the shell's exit ends the session instead of restarting it. */
    S.request = path(S.state, "session-request", NULL);
    char *state_real = realpath(S.state, NULL);
    char *request_real = path(state_real ? state_real : S.state, "session-request", NULL);
    free(state_real);
    char *request_win = windows_path(request_real);
    S.env = env_set(S.env, "WIN4WINE_SESSION_REQUEST", request_win);
    g_free(request_win);
    g_free(request_real);
    /* Without questions: nobody is left to answer one while the session ends. */
    S.shutdown_command = json_command(S.config, "shutdown_command",
                                      strv_new("systemctl", "--no-ask-password", "poweroff", NULL));
    S.reboot_command = json_command(S.config, "reboot_command",
                                    strv_new("systemctl", "--no-ask-password", "reboot", NULL));
    /* Screen savers, Power Options' monitor and standby timers, the lock
     * screen and the permission prompt (session/screen.c), in the XP and
     * ReactOS sessions on X; in the Windows 7 session on X the power plan's
     * timers, the lock screen and the permission prompt. Wine's
     * LockWorkStation asks for the lock in a file. Each shell has its own
     * lock screen: XP's greeter/xp-lock.c, Windows 7's and ReactOS's
     * greeter/shell-lock.c. */
    S.win7 = S.shell->name && !strcmp(S.shell->name, "win7");
    S.win2k = S.shell->name && !strcmp(S.shell->name, "win2k");
    S.guarded = true;
    /* On Wayland only the permission prompt: an X client neither knows when the
     * user is idle nor can lock the screen there. */
    S.screen_saver = !S.compositor && json_truthy(S.config, "screen_saver", true);
    S.lock_screen = !S.compositor && json_truthy(S.config, "lock_screen", true) && is_file(LOCK_PAM);
    S.lock_on_suspend = json_truthy(S.config, "lock_on_suspend", true);
    /* A password prompt when Linux wants an administrator's (session/polkit-agent.c). */
    S.permission_prompt = json_truthy(S.config, "permission_prompt", true);
    bool valid;
    double dpms = json_number(S.config, "dpms", 0, &valid);
    Json *dpms_value = json_get(S.config, "dpms");
    if ((dpms_value && dpms_value->type != J_NUMBER && dpms_value->type != J_BOOL) || dpms < 0 || dpms != floor(dpms))
        fatal("Invalid dpms: the seconds until the monitor goes off, 0 for never");
    S.dpms = (int)dpms;
    S.shell_ended = path(S.ipc, "shell-ended", NULL);
    if (S.xp) {
        char *ended_windows = windows_path(S.shell_ended);
        S.env = env_set(S.env, "WIN4WINE_SHELL_ENDED", ended_windows);
        g_free(ended_windows);
    }
    if (S.lock_screen) {
        char *request = path(S.ipc, "lock-request", NULL);
        char *request_windows = windows_path(request);
        S.env = env_set(S.env, "WIN4WINE_LOCK_REQUEST", request_windows);
        g_free(request_windows);
        g_free(request);
    }
    S.processes = g_ptr_array_new();
    /* XP's Welcome screen covers the shell's start and the session's end (greeter/xp-splash.c). */
    S.welcome_screen = json_truthy(S.config, "welcome_screen", true) ? S.shell->welcome : NULL;
    /* w4w's update of the prefix goes on behind it, without Wine's window about it (Wine patch
     * wineboot-no-update-window). */
    if (S.welcome_screen)
        g_setenv("WIN4WINE_NO_UPDATE_WINDOW", "1", TRUE);
    S.wine_envs = g_ptr_array_new();
    g_ptr_array_add(S.wine_envs, S.env);
    S.readiness_timeout = json_number(S.config, "readiness_timeout", 30, &valid);
    if (!valid)
        fatal("Invalid readiness_timeout");
    S.failures = (int)json_number(S.config, "failures", 3, &valid);
    if (!valid || S.failures < 1 || S.readiness_timeout <= 0)
        fatal("Invalid recovery limits");
    S.x = xcb_connect(NULL, &S.screen_number);
    if (xcb_connection_has_error(S.x))
        fatal("cannot open the display %s", g_getenv("DISPLAY") ? g_getenv("DISPLAY") : "");
    xcb_screen_iterator_t it = xcb_setup_roots_iterator(xcb_get_setup(S.x));
    for (int i = 0; i < S.screen_number; i++)
        xcb_screen_next(&it);
    S.root_window = it.data->root;
    dpi_set_resources(S.x, S.root_window, S.dpi, S.cleartype);
    /* GTK would take a cursor theme of the user's settings.ini over XCURSOR_THEME.
     * From 192 DPI on it learns its scale here too. */
    if (S.cursor_theme || dpi_gtk_scale(S.dpi) > 1) {
        const char *size_text = g_environ_getenv(S.env, "XCURSOR_SIZE");
        bool digits = size_text && *size_text;
        for (const char *p = size_text; digits && *p; p++)
            digits = g_ascii_isdigit(*p);
        S.xsettings = xsettings_serve(S.x, S.screen_number, S.cursor_theme, digits ? atoi(size_text) : -1,
                                      dpi_gtk_scale(S.dpi), S.dpi);
        if (!S.xsettings && !S.compositor)
            S.env = dpi_gtk_environment(S.env, S.dpi);
    }
    S.class_atom = atom("_WIN4WINE_CLASS");
    /* The supervisor sleeps until a top-level window changes, a child exits
     * or a signal comes; signal handlers write to this pipe. */
    event_mask(S.root_window, XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY);
    xcb_flush(S.x);
    if (pipe2(S.wakeup, O_NONBLOCK | O_CLOEXEC))
        fatal("pipe: %s", strerror(errno));
    S.tray_window = XCB_NONE;
    if (S.linux_font) {
        char *fonts = font_config();
        S.env = env_set(S.env, "FONTCONFIG_FILE", fonts);
        g_free(fonts);
    }
    S.env = session_variables(S.env);
    S.wine_envs->pdata[0] = S.env;
    status("starting");
}

int main(int argc, char **argv)
{
    char *volatile config_path = NULL;
    const char *value = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--config") && i + 1 < argc)
            config_path = g_strdup(argv[++i]);
        else if (!strcmp(argv[i], "--value") && i + 1 < argc)
            value = argv[++i];
        else if (g_str_has_prefix(argv[i], "--config="))
            config_path = g_strdup(argv[i] + 9);
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            printf("usage: supervisor [--config CONFIG] [--value KEY]\n\nSession supervisor with shell readiness "
                   "checks and bounded recovery.\nWith --value, print KEY of CONFIG (a string, or true for a true\n"
                   "value) and end: wayland/session.sh reads the configuration so.\n");
            return 0;
        } else {
            fprintf(stderr, "usage: supervisor [--config CONFIG]\nsupervisor: unrecognized argument %s\n", argv[i]);
            return 2;
        }
    }
    bool own_config = config_path;
    if (!config_path)
        config_path = path(g_get_home_dir(), ".config/win4wine/session.json", NULL);
    if (value) {
        Json *config = json_read_file(config_path, NULL);
        Json *v = config && config->type == J_OBJECT ? json_get(config, value) : NULL;
        if (v && v->type == J_STRING)
            printf("%s\n", v->string);
        else if (!strcmp(value, "window_snap") ? config && config->type == J_OBJECT && window_snap(config)
                                                : json_truthy(config, value, false))
            printf("true\n");
        else
            return 1;
        return 0;
    }
    /* What it writes into a broken pipe (a closed log screen's stdin) only fails. */
    signal(SIGPIPE, SIG_IGN);
    if (setjmp(S.fatal))
        return 1; /* before the session was set up */
    if (!own_config)
        personal_config(config_path);
    setup(config_path);
    struct sigaction action = { 0 };
    action.sa_handler = on_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
    sigaction(SIGHUP, &action, NULL);
    volatile int result = 0;
    if (setjmp(S.fatal))
        result = 1;
    else
        run();
    if (setjmp(S.fatal))
        return 1;
    close_session();
    return result;
}
