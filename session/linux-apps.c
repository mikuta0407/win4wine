/* Show the Linux desktop's applications in the shell's Start menu.
 *
 *   linux-apps PREFIX [--wine WINE] [--remove]
 *
 * Reads the desktop entries of the XDG data directories (freedesktop.org Desktop
 * Entry Specification) and keeps one shortcut per shown application in the
 * prefix's common Programs folder, sorted into XP-like folders by category and
 * named "NAME (Linux)". Each shortcut starts the program through
 * linux-launch.exe, under a name of its own (apps\<desktop file ID>.exe, a hard
 * link): XP's Start menu counts the uses of a program by the executable its
 * shortcut runs, so with one launcher for all, every application would count as
 * one. Icons are converted from the icon theme. Only shortcuts that this
 * program made are changed or removed; their list is kept in
 * C:\xp\linux-apps\state.json. --remove takes them all out. The session runs it
 * through .local/bridge/linux-apps-watch (session/linux-apps-watch.c), which
 * runs it again after every change to the application directories.
 *
 * relaunch.tsv, beside state.json, gives the proxy (bridge-wm/proxy.c) the
 * application a Linux window belongs to (Windows 7's jump lists and pinning).
 *
 * For tests: linux-apps --wanted prints the shortcuts it would make (JSON),
 * --command NAME how --run would start NAME, --icon NAME FILE writes an icon, --split-exec TEXT prints Exec's arguments.
 *
 * bridge-wm/build.sh builds it into .local/bridge/linux-apps. */
#define _GNU_SOURCE
#include "w4w.h"

#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define WINDOWS_PROGRAMS "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs"
#define SHELL_FOLDERS "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders"
#define STATE "drive_c/xp/linux-apps"
#define WINDOWS_STATE "C:\\xp\\linux-apps"

static const int ICON_SIZES[] = { 16, 32, 48 };

/* XDG main categories to Start menu folders, as on XP where one exists
 * (Japanese, other languages, Japanese in Windows 7). Windows 7 keeps its own
 * folders under their English names, which desktop.ini translates (`w4w
 * win7`). The first category of an entry that is listed here decides;
 * TerminalEmulator goes with XP's command prompt. */
static const char *const FOLDERS[][4] = {
    { "TerminalEmulator", "アクセサリ", "Accessories", "Accessories" },
    { "AudioVideo", "アクセサリ\\エンターテイメント", "Accessories\\Entertainment", "Accessories\\エンターテイメント" },
    { "Audio", "アクセサリ\\エンターテイメント", "Accessories\\Entertainment", "Accessories\\エンターテイメント" },
    { "Video", "アクセサリ\\エンターテイメント", "Accessories\\Entertainment", "Accessories\\エンターテイメント" },
    { "Development", "開発", "Development", "開発" },
    { "Education", "教育", "Education", "教育" },
    { "Game", "ゲーム", "Games", "Games" },
    { "Graphics", "グラフィックス", "Graphics", "グラフィックス" },
    { "Network", "インターネット", "Internet", "インターネット" },
    { "Office", "オフィス", "Office", "オフィス" },
    { "Science", "科学", "Science", "科学" },
    { "Settings", "設定", "Settings", "設定" },
    { "System", "アクセサリ\\システム ツール", "Accessories\\System Tools", "Accessories\\System Tools" },
    { "Utility", "アクセサリ", "Accessories", "Accessories" },
};

/* Desktop entries ------------------------------------------------------------ */

/* PATH as Python's pathlib writes it: no empty or "." parts, no trailing slash. */
static char *normalized(const char *path)
{
    char **parts = g_strsplit(path, "/", -1);
    GString *out = g_string_new(path[0] == '/' ? "" : NULL);
    for (char **p = parts; *p; p++) {
        if (!**p || !strcmp(*p, "."))
            continue;
        if (out->len || path[0] == '/')
            g_string_append_c(out, '/');
        g_string_append(out, *p);
    }
    g_strfreev(parts);
    if (!out->len)
        g_string_append(out, path[0] == '/' ? "/" : ".");
    return g_string_free(out, FALSE);
}

static GPtrArray *data_dirs(void)
{
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    const char *home = g_getenv("XDG_DATA_HOME"), *rest = g_getenv("XDG_DATA_DIRS");
    char *home_dir = home && *home ? g_strdup(home) : g_build_filename(g_get_home_dir(), ".local/share", NULL);
    char **list = g_strsplit(rest && *rest ? rest : "/usr/local/share:/usr/share", ":", -1);
    GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);
    char **all = g_new0(char *, g_strv_length(list) + 2);
    all[0] = home_dir;
    for (guint i = 0; list[i]; i++)
        all[i + 1] = list[i];
    for (char **d = all; *d; d++)
        if (**d == '/' && !g_hash_table_contains(seen, *d)) {
            g_hash_table_add(seen, *d);
            g_ptr_array_add(dirs, normalized(*d));
        }
    g_hash_table_destroy(seen);
    g_free(all);
    g_strfreev(list);
    g_free(home_dir);
    return dirs;
}

static char *unescape(const char *value)
{
    GString *out = g_string_new(NULL);
    for (const char *p = value; *p; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
            case 's': g_string_append_c(out, ' '); break;
            case 'n': g_string_append_c(out, '\n'); break;
            case 't': g_string_append_c(out, '\t'); break;
            case 'r': g_string_append_c(out, '\r'); break;
            case '\\': g_string_append_c(out, '\\'); break;
            default: g_string_append_c(out, '\\'); g_string_append_c(out, *p);
            }
        } else
            g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

/* The [Desktop Entry] group as key -> value (the first of a key), with locale
 * keys like Name[ja]; NULL when the file cannot be read as UTF-8. */
static GHashTable *parse(const char *path)
{
    char *text;
    gsize length;
    if (!g_file_get_contents(path, &text, &length, NULL))
        return NULL;
    if (!g_utf8_validate(text, length, NULL) || strlen(text) != length) {
        g_free(text);
        return NULL;
    }
    GHashTable *entry = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    char **lines = g_strsplit_set(text, "\r\n", -1);
    g_free(text);
    bool inside = false;
    for (char **l = lines; *l; l++) {
        char *line = g_strstrip(*l);
        if (!*line || *line == '#')
            continue;
        if (*line == '[') {
            inside = !strcmp(line, "[Desktop Entry]");
            continue;
        }
        char *eq = strchr(line, '=');
        if (!inside || !eq)
            continue;
        *eq = 0;
        char *key = g_strstrip(line), *value = g_strstrip(eq + 1);
        if (!g_hash_table_contains(entry, key))
            g_hash_table_insert(entry, g_strdup(key), g_strdup(value));
    }
    g_strfreev(lines);
    return entry;
}

static const char *get(GHashTable *entry, const char *key)
{
    return g_hash_table_lookup(entry, key);
}

/* Locale keys to try, best first (lang_COUNTRY@MODIFIER, lang_COUNTRY, lang@MODIFIER, lang). */
static char **locale_names(void)
{
    const char *value = NULL;
    const char *keys[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (int i = 0; i < 3 && !value; i++)
        if (g_getenv(keys[i]) && *g_getenv(keys[i]))
            value = g_getenv(keys[i]);
    char *copy = g_strdup(value ? value : "C");
    char *at = strchr(copy, '@');
    char *modifier = at ? at + 1 : NULL;
    if (at)
        *at = 0;
    char *dot = strchr(copy, '.');
    if (dot)
        *dot = 0;
    char *underscore = strchr(copy, '_');
    char *country = underscore ? underscore + 1 : NULL;
    if (underscore)
        *underscore = 0;
    char **names = g_new0(char *, 5);
    int n = 0;
    if (strcmp(copy, "C") && strcmp(copy, "POSIX") && *copy) {
        if (country && *country && modifier)
            names[n++] = g_strdup_printf("%s_%s@%s", copy, country, modifier);
        if (country && *country)
            names[n++] = g_strdup_printf("%s_%s", copy, country);
        if (modifier)
            names[n++] = g_strdup_printf("%s@%s", copy, modifier);
        names[n++] = g_strdup(copy);
    }
    g_free(copy);
    return names;
}

static char **LOCALES;

static char *localized(GHashTable *entry, const char *key)
{
    for (char **name = LOCALES; *name; name++) {
        char *full = g_strdup_printf("%s[%s]", key, *name);
        const char *value = get(entry, full);
        g_free(full);
        if (value)
            return unescape(value);
    }
    return get(entry, key) ? unescape(get(entry, key)) : NULL;
}

static bool boolean(GHashTable *entry, const char *key)
{
    const char *value = get(entry, key);
    if (!value)
        return false;
    char *copy = g_ascii_strdown(value, -1);
    bool on = !strcmp(g_strstrip(copy), "true");
    g_free(copy);
    return on;
}

/* KEY's ;-separated strings, without empty ones. */
static char **strings(GHashTable *entry, const char *key)
{
    char *value = unescape(get(entry, key) ? get(entry, key) : "");
    char **parts = g_strsplit(value, ";", -1);
    g_free(value);
    char **out = g_new0(char *, g_strv_length(parts) + 1);
    int n = 0;
    for (char **p = parts; *p; p++)
        if (**p)
            out[n++] = g_strdup(*p);
    g_strfreev(parts);
    return out;
}

static char *find_program(const char *name)
{
    if (strchr(name, '/'))
        return g_file_test(name, G_FILE_TEST_IS_REGULAR) && !access(name, X_OK) ? g_strdup(name) : NULL;
    return g_find_program_in_path(name);
}

static bool shown(GHashTable *entry)
{
    if (g_strcmp0(get(entry, "Type"), "Application") || !get(entry, "Exec") || !*get(entry, "Exec"))
        return false;
    if (boolean(entry, "NoDisplay") || boolean(entry, "Hidden"))
        return false;
    const char *current = g_getenv("XDG_CURRENT_DESKTOP");
    char **desktops = g_strsplit(current ? current : "", ":", -1);
    char **only = strings(entry, "OnlyShowIn"), **not = strings(entry, "NotShowIn");
    bool show = true;
    if (*only) {
        show = false;
        for (char **o = only; *o; o++)
            for (char **d = desktops; *d; d++)
                show |= **d && !strcmp(*o, *d);
    }
    for (char **o = not; *o && show; o++)
        for (char **d = desktops; *d; d++)
            if (**d && !strcmp(*o, *d))
                show = false;
    g_strfreev(desktops);
    g_strfreev(only);
    g_strfreev(not);
    const char *try_exec = get(entry, "TryExec");
    if (show && try_exec && *try_exec) {
        char *program = unescape(try_exec), *found = find_program(program);
        show = found != NULL;
        g_free(found);
        g_free(program);
    }
    return show;
}

/* Exec's arguments: double quotes group, and inside them a backslash escapes " ` $ \.
 * NULL for an unterminated quote. */
static char **split_exec(const char *value)
{
    GPtrArray *args = g_ptr_array_new();
    GString *current = g_string_new(NULL);
    bool quoted = false, started = false;
    for (const char *p = value; *p; p++) {
        char c = *p;
        if (quoted) {
            if (c == '\\' && p[1] && strchr("\"`$\\", p[1]))
                g_string_append_c(current, *++p);
            else if (c == '"')
                quoted = false;
            else
                g_string_append_c(current, c);
        } else if (c == '"')
            quoted = started = true;
        else if (c == ' ' || c == '\t') {
            if (started) {
                g_ptr_array_add(args, g_strdup(current->str));
                g_string_truncate(current, 0);
                started = false;
            }
        } else {
            g_string_append_c(current, c);
            started = true;
        }
    }
    if (quoted) {
        g_string_free(current, TRUE);
        g_ptr_array_set_free_func(args, g_free);
        g_ptr_array_free(args, TRUE);
        return NULL;
    }
    if (started)
        g_ptr_array_add(args, g_strdup(current->str));
    g_string_free(current, TRUE);
    g_ptr_array_add(args, NULL);
    return (char **)g_ptr_array_free(args, FALSE);
}

/* The argument list of an entry started without files or URLs, or NULL for
 * one that cannot be started (an Exec that is not well formed, a program that
 * is not there). */
static char **command(GHashTable *entry, const char *path)
{
    char *exec = unescape(get(entry, "Exec"));
    /* One desktop file with an unterminated quote must not end the menu for
     * all the others (the first pass and the watcher). */
    char **words = split_exec(exec);
    g_free(exec);
    if (!words)
        return NULL;
    char **args = g_new0(char *, 1);
    static const char *const dropped[] = { "%f", "%F", "%u", "%U", "%d", "%D", "%n", "%N", "%v", "%m" };
    for (char **w = words; *w; w++) {
        bool drop = false;
        for (size_t i = 0; i < G_N_ELEMENTS(dropped); i++)
            drop |= !strcmp(*w, dropped[i]);
        if (drop)
            continue;
        if (!strcmp(*w, "%i")) {
            if (get(entry, "Icon") && *get(entry, "Icon")) {
                char *icon = unescape(get(entry, "Icon"));
                strv_append(&args, "--icon");
                strv_append(&args, icon);
                g_free(icon);
            }
            continue;
        }
        GString *out = g_string_new(NULL);
        for (const char *p = *w; *p; p++) {
            if (*p == '%' && p[1]) {
                char code = *++p;
                if (code == '%')
                    g_string_append_c(out, '%');
                else if (code == 'c') {
                    char *name = localized(entry, "Name");
                    g_string_append(out, name ? name : "");
                    g_free(name);
                } else if (code == 'k')
                    g_string_append(out, path);
            } else
                g_string_append_c(out, *p);
        }
        strv_append(&args, out->str);
        g_string_free(out, TRUE);
    }
    g_strfreev(words);
    char *program = args[0] ? find_program(args[0]) : NULL;
    if (!program) {
        g_strfreev(args);
        return NULL;
    }
    g_free(program);
    if (boolean(entry, "Terminal")) {
        char *emulator = g_find_program_in_path("x-terminal-emulator");
        char **terminal = strv_new(emulator ? "x-terminal-emulator" : "xterm", "-e", NULL);
        g_free(emulator);
        strv_extend(&terminal, args);
        g_strfreev(args);
        args = terminal;
    }
    return args;
}

static bool WIN7;

static const char *folder(GHashTable *entry, bool japanese)
{
    char **categories = strings(entry, "Categories");
    const char *result = "";
    for (size_t i = 0; i < G_N_ELEMENTS(FOLDERS) && !*result; i++)
        if (g_strv_contains((const char *const *)categories, FOLDERS[i][0]))
            result = FOLDERS[i][japanese ? (WIN7 ? 3 : 1) : 2];
    g_strfreev(categories);
    return result;
}

typedef struct {
    char *path;
    GHashTable *entry;
} Found;

static void found_free(Found *f)
{
    g_free(f->path);
    if (f->entry)
        g_hash_table_destroy(f->entry);
    g_free(f);
}

static int compare_strings(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* os.walk's top-down order: the files of DIRECTORY, sorted, then each subdirectory's. */
static void walk(const char *apps, const char *directory, const char *relative, GHashTable *found)
{
    DIR *d = opendir(directory);
    if (!d)
        return;
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free), *subdirs = g_ptr_array_new_with_free_func(g_free);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
            continue;
        char *full = g_build_filename(directory, e->d_name, NULL);
        struct stat st;
        if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
            struct stat link;
            /* Wine's own menu entries for Windows programs live in applications/wine. */
            bool skip = !*relative && !strcmp(e->d_name, "wine");
            /* Not into links to directories (os.walk). */
            if (!skip && lstat(full, &link) == 0 && !S_ISLNK(link.st_mode))
                g_ptr_array_add(subdirs, g_strdup(e->d_name));
        } else
            g_ptr_array_add(files, g_strdup(e->d_name));
        g_free(full);
    }
    closedir(d);
    g_ptr_array_sort(files, compare_strings);
    g_ptr_array_sort(subdirs, compare_strings);
    for (guint i = 0; i < files->len; i++) {
        const char *name = files->pdata[i];
        if (!g_str_has_suffix(name, ".desktop"))
            continue;
        char *file_id = *relative ? g_strdup_printf("%s-%s", relative, name) : g_strdup(name);
        if (g_hash_table_contains(found, file_id)) {
            g_free(file_id);
            continue;
        }
        Found *f = g_new0(Found, 1);
        f->path = g_build_filename(directory, name, NULL);
        f->entry = parse(f->path);
        g_hash_table_insert(found, file_id, f);
    }
    for (guint i = 0; i < subdirs->len; i++) {
        const char *name = subdirs->pdata[i];
        char *sub = g_build_filename(directory, name, NULL);
        char *rel = *relative ? g_strdup_printf("%s-%s", relative, name) : g_strdup(name);
        walk(apps, sub, rel, found);
        g_free(sub);
        g_free(rel);
    }
    g_ptr_array_free(files, TRUE);
    g_ptr_array_free(subdirs, TRUE);
}

/* Shown desktop entries by desktop file ID; earlier data directories win. */
static GHashTable *entries(void)
{
    GHashTable *found = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)found_free);
    GPtrArray *dirs = data_dirs();
    for (guint i = 0; i < dirs->len; i++) {
        char *apps = g_build_filename(dirs->pdata[i], "applications", NULL);
        if (g_file_test(apps, G_FILE_TEST_IS_DIR))
            walk(apps, apps, "", found);
        g_free(apps);
    }
    g_ptr_array_free(dirs, TRUE);
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, found);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        Found *f = value;
        if (!f->entry || !shown(f->entry))
            g_hash_table_iter_remove(&it);
    }
    return found;
}

/* The keys of TABLE, sorted. */
static GPtrArray *sorted_keys(GHashTable *table)
{
    GPtrArray *keys = g_ptr_array_new();
    GHashTableIter it;
    gpointer key;
    g_hash_table_iter_init(&it, table);
    while (g_hash_table_iter_next(&it, &key, NULL))
        g_ptr_array_add(keys, key);
    g_ptr_array_sort(keys, compare_strings);
    return keys;
}

/* Icons: the icon theme lookup of the Icon Theme Specification, simplified to
 * the directory sizes of each theme's index.theme. ----------------------------- */

static char *icon_theme(void)
{
    char *paths[] = { g_build_filename(g_get_home_dir(), ".config/gtk-3.0/settings.ini", NULL),
                      g_strdup("/etc/gtk-3.0/settings.ini") };
    char *theme = NULL;
    for (int i = 0; i < 2; i++) {
        char *text = theme ? NULL : read_text(paths[i]);
        char **lines = g_strsplit(text ? text : "", "\n", -1);
        for (char **l = lines; *l && !theme; l++) {
            char *eq = strchr(*l, '=');
            if (!eq)
                continue;
            *eq = 0;
            char *key = g_strstrip(*l), *value = g_strstrip(eq + 1);
            if (!strcmp(key, "gtk-icon-theme-name") && *value)
                theme = g_strdup(value);
        }
        g_strfreev(lines);
        g_free(text);
        g_free(paths[i]);
    }
    return theme ? theme : g_strdup("Adwaita");
}

typedef struct {
    char *directory;
    int size;
    bool scalable;
} ThemeDir;

/* THEME's directories (ThemeDir) from its index.theme, and the themes it inherits. */
static GArray *theme_dirs(const char *theme, GPtrArray *bases, char ***inherits)
{
    GArray *result = g_array_new(FALSE, TRUE, sizeof(ThemeDir));
    *inherits = g_new0(char *, 1);
    for (guint b = 0; b < bases->len; b++) {
        char *index = g_build_filename(bases->pdata[b], theme, "index.theme", NULL);
        char *text = g_file_test(index, G_FILE_TEST_IS_REGULAR) ? read_text(index) : NULL;
        g_free(index);
        if (!text)
            continue;
        GHashTable *groups = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                                   (GDestroyNotify)g_hash_table_destroy);
        GHashTable *group = NULL;
        char **lines = g_strsplit_set(text, "\r\n", -1);
        g_free(text);
        for (char **l = lines; *l; l++) {
            char *line = g_strstrip(*l);
            if (*line == '[') {
                size_t n = strlen(line);
                char *name = g_strndup(line + 1, n >= 2 ? n - 2 : 0);
                group = g_hash_table_lookup(groups, name);
                if (!group) {
                    group = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
                    g_hash_table_insert(groups, g_strdup(name), group);
                }
                g_free(name);
            } else if (group && strchr(line, '=')) {
                char *eq = strchr(line, '=');
                *eq = 0;
                g_hash_table_replace(group, g_strdup(g_strstrip(line)), g_strdup(g_strstrip(eq + 1)));
            }
        }
        g_strfreev(lines);
        GHashTable *main_group = g_hash_table_lookup(groups, "Icon Theme");
        const char *directories = main_group ? g_hash_table_lookup(main_group, "Directories") : NULL;
        char **names = g_strsplit(directories ? directories : "", ",", -1);
        for (char **n = names; *n; n++) {
            char *name = g_strstrip(*n);
            GHashTable *info = g_hash_table_lookup(groups, name);
            if (!info)
                continue;
            const char *scale = g_hash_table_lookup(info, "Scale");
            if (scale && strcmp(scale, "1"))
                continue;
            const char *size = g_hash_table_lookup(info, "Size");
            char *end;
            long value = strtol(size ? size : "0", &end, 10);
            if (size && (*end || !*size))
                continue;
            const char *type = g_hash_table_lookup(info, "Type");
            ThemeDir dir = { g_strdup(name), (int)value, !g_strcmp0(type ? type : "Threshold", "Scalable") };
            g_array_append_val(result, dir);
        }
        g_strfreev(names);
        const char *inherited = main_group ? g_hash_table_lookup(main_group, "Inherits") : NULL;
        char **parts = g_strsplit(inherited ? inherited : "", ",", -1);
        for (char **p = parts; *p; p++)
            if (*g_strstrip(*p))
                strv_append(inherits, *p);
        g_strfreev(parts);
        g_hash_table_destroy(groups);
        return result;
    }
    return result;
}

typedef struct {
    int size;
    bool scalable;
    char *path;
    int order;
} Candidate;

/* Candidate files for an icon name, from the first theme that has it. */
static GArray *icon_files(const char *name)
{
    GArray *found = g_array_new(FALSE, TRUE, sizeof(Candidate));
    if (name[0] == '/') {
        if (g_file_test(name, G_FILE_TEST_IS_REGULAR)) {
            Candidate c = { 0, g_str_has_suffix(name, ".svg"), g_strdup(name), 0 };
            g_array_append_val(found, c);
        }
        return found;
    }
    static const char *const extensions[] = { "png", "svg", "xpm" };
    GPtrArray *dirs = data_dirs(), *bases = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(bases, g_build_filename(g_get_home_dir(), ".icons", NULL));
    for (guint i = 0; i < dirs->len; i++)
        g_ptr_array_add(bases, g_build_filename(dirs->pdata[i], "icons", NULL));
    g_ptr_array_free(dirs, TRUE);
    /* The user's theme and the themes it inherits, then hicolor. */
    GQueue queue = G_QUEUE_INIT;
    g_queue_push_tail(&queue, icon_theme());
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    while (!g_queue_is_empty(&queue) && !found->len) {
        char *theme = g_queue_pop_head(&queue);
        if (g_hash_table_contains(seen, theme)) {
            g_free(theme);
            continue;
        }
        g_hash_table_add(seen, theme);
        char **inherits;
        GArray *directories = theme_dirs(theme, bases, &inherits);
        for (guint d = 0; d < directories->len; d++) {
            ThemeDir *dir = &g_array_index(directories, ThemeDir, d);
            for (guint b = 0; b < bases->len; b++)
                for (int e = 0; e < 3; e++) {
                    char *file = g_strdup_printf("%s.%s", name, extensions[e]);
                    char *path = g_build_filename(bases->pdata[b], theme, dir->directory, file, NULL);
                    g_free(file);
                    if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
                        Candidate c = { dir->size, dir->scalable || e == 1, path, (int)found->len };
                        g_array_append_val(found, c);
                    } else
                        g_free(path);
                }
            g_free(dir->directory);
        }
        g_array_free(directories, TRUE);
        if (!found->len) {
            for (char **t = inherits; *t; t++)
                if (strcmp(*t, "hicolor"))
                    g_queue_push_tail(&queue, g_strdup(*t));
            if (g_queue_is_empty(&queue) && !g_hash_table_contains(seen, "hicolor"))
                g_queue_push_tail(&queue, g_strdup("hicolor"));
        }
        g_strfreev(inherits);
    }
    g_queue_clear_full(&queue, g_free);
    g_hash_table_destroy(seen);
    g_ptr_array_free(bases, TRUE);
    for (int e = 0; e < 3 && !found->len; e++) {
        char *path = g_strdup_printf("/usr/share/pixmaps/%s.%s", name, extensions[e]);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
            Candidate c = { 0, e == 1, path, 0 };
            g_array_append_val(found, c);
        } else
            g_free(path);
    }
    return found;
}

static int RANK_SIZE;

static void rank(const Candidate *c, int key[2])
{
    if (c->size == RANK_SIZE)
        key[0] = 0, key[1] = 0;
    else if (c->scalable)
        key[0] = 1, key[1] = 0;
    /* Prefer scaling down from the nearest larger image. */
    else if (c->size > RANK_SIZE)
        key[0] = 2, key[1] = c->size - RANK_SIZE;
    else
        key[0] = 3, key[1] = RANK_SIZE - c->size;
}

static int compare_candidates(const void *a, const void *b)
{
    int x[2], y[2];
    rank(a, x);
    rank(b, y);
    if (x[0] != y[0])
        return x[0] - y[0];
    if (x[1] != y[1])
        return x[1] - y[1];
    return ((const Candidate *)a)->order - ((const Candidate *)b)->order;
}

/* BGRA rows (top first) of one icon size, or NULL. */
static guint8 *icon_image(GArray *candidates, int size)
{
    RANK_SIZE = size;
    Candidate *sorted = g_memdup2(candidates->data, candidates->len * sizeof(Candidate));
    qsort(sorted, candidates->len, sizeof(Candidate), compare_candidates);
    guint8 *canvas = NULL;
    for (guint i = 0; i < candidates->len && !canvas; i++) {
        GdkPixbuf *image;
        if (sorted[i].scalable)
            image = gdk_pixbuf_new_from_file_at_size(sorted[i].path, size, size, NULL);
        else {
            image = gdk_pixbuf_new_from_file(sorted[i].path, NULL);
            int width = image ? gdk_pixbuf_get_width(image) : 0, height = image ? gdk_pixbuf_get_height(image) : 0;
            if (image && (width != size || height != size)) {
                double scale = (double)size / MAX(width, height);
                GdkPixbuf *scaled = gdk_pixbuf_scale_simple(image, MAX(1, (int)nearbyint(width * scale)),
                                                            MAX(1, (int)nearbyint(height * scale)),
                                                            GDK_INTERP_HYPER);
                g_object_unref(image);
                image = scaled;
            }
        }
        if (!image)
            continue;
        if (!gdk_pixbuf_get_has_alpha(image)) {
            GdkPixbuf *alpha = gdk_pixbuf_add_alpha(image, FALSE, 0, 0, 0);
            g_object_unref(image);
            image = alpha;
        }
        int width = gdk_pixbuf_get_width(image), height = gdk_pixbuf_get_height(image);
        int stride = gdk_pixbuf_get_rowstride(image);
        const guint8 *data = gdk_pixbuf_read_pixels(image);
        canvas = g_malloc0(size * size * 4);
        int left = (size - width) / 2, top = (size - height) / 2;
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++) {
                const guint8 *p = data + y * stride + x * 4;
                guint8 *q = canvas + ((top + y) * size + left + x) * 4;
                q[0] = p[2], q[1] = p[1], q[2] = p[0], q[3] = p[3];
            }
        g_object_unref(image);
    }
    g_free(sorted);
    return canvas;
}

static void put16(GByteArray *out, guint16 v)
{
    guint8 b[2] = { v & 0xff, v >> 8 };
    g_byte_array_append(out, b, 2);
}

static void put32(GByteArray *out, guint32 v)
{
    guint8 b[4] = { v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, v >> 24 };
    g_byte_array_append(out, b, 4);
}

/* Windows NT 3.51: Program Manager keeps a group and its icons in 64 KB, so
 * they have 64 colours there. */
static bool NT351;
enum { COLOURS = 64 };

static int SORT_CHANNEL;

static int compare_channel(const void *a, const void *b)
{
    return ((const guint8 *)a)[SORT_CHANNEL] - ((const guint8 *)b)[SORT_CHANNEL];
}

/* COLOURS colours for the opaque pixels of IMAGE (BGRA): the box of pixels with
 * the widest channel is halved until there are enough. */
static void palette(const guint8 *image, int pixels, guint8 colours[COLOURS][4])
{
    guint8 *sorted = g_malloc(pixels * 4 + 1);
    int start[COLOURS + 1], boxes = 1, count = 0;
    for (int i = 0; i < pixels; i++)
        if (image[i * 4 + 3] >= 128)
            memcpy(sorted + count++ * 4, image + i * 4, 4);
    start[0] = 0, start[1] = count;
    while (boxes < COLOURS - 1) { /* the last colour stays black, for the masked pixels */
        int best = 0, box = -1, channel = 0;
        for (int b = 0; b < boxes; b++)
            for (int c = 0; c < 3; c++) {
                int low = 255, high = 0;
                for (int i = start[b]; i < start[b + 1]; i++) {
                    low = MIN(low, sorted[i * 4 + c]);
                    high = MAX(high, sorted[i * 4 + c]);
                }
                if (high - low > best)
                    best = high - low, box = b, channel = c;
            }
        if (box < 0)
            break;
        SORT_CHANNEL = channel;
        qsort(sorted + start[box] * 4, start[box + 1] - start[box], 4, compare_channel);
        memmove(start + box + 2, start + box + 1, (boxes - box) * sizeof(*start));
        start[box + 1] = (start[box] + start[box + 2]) / 2;
        boxes++;
    }
    memset(colours, 0, COLOURS * 4);
    for (int b = 0; b < boxes; b++)
        for (int c = 0; c < 3; c++) {
            int sum = 0, n = start[b + 1] - start[b];
            for (int i = start[b]; i < start[b + 1]; i++)
                sum += sorted[i * 4 + c];
            colours[b][c] = n ? (sum + n / 2) / n : 0;
        }
    g_free(sorted);
}

static int nearest(const guint8 *pixel, guint8 colours[COLOURS][4])
{
    int best = 0, least = G_MAXINT;
    for (int i = 0; i < COLOURS; i++) {
        int b = pixel[0] - colours[i][0], g = pixel[1] - colours[i][1], r = pixel[2] - colours[i][2];
        if (b * b + g * g + r * r < least)
            least = b * b + g * g + r * r, best = i;
    }
    return best;
}

/* An .ico file of 32-bit images (16, 32, 48 where present), with an AND mask for alpha 0. */
static GByteArray *ico(guint8 *images[3])
{
    int count = 0;
    for (int i = 0; i < 3; i++)
        count += images[i] != NULL;
    GByteArray *header = g_byte_array_new(), *blobs = g_byte_array_new();
    put16(header, 0);
    put16(header, 1);
    put16(header, count);
    guint32 offset = 6 + 16 * count;
    for (int i = 0; i < 3; i++) {
        if (!images[i])
            continue;
        int size = ICON_SIZES[i];
        int mask_stride = (size + 31) / 32 * 4;
        GByteArray *blob = g_byte_array_new();
        put32(blob, 40);
        put32(blob, size);
        put32(blob, size * 2);
        put16(blob, 1);
        put16(blob, NT351 ? 8 : 32);
        put32(blob, 0);
        put32(blob, size * size * (NT351 ? 1 : 4) + mask_stride * size);
        for (int k = 0; k < 4; k++)
            put32(blob, NT351 && k == 2 ? COLOURS : 0);
        if (NT351) {
            guint8 colours[COLOURS][4];
            palette(images[i], size * size, colours);
            g_byte_array_append(blob, colours[0], sizeof(colours));
            for (int y = size - 1; y >= 0; y--)
                for (int x = 0; x < size; x++) {
                    const guint8 *pixel = images[i] + (y * size + x) * 4;
                    guint8 index = COLOURS - 1;
                    if (pixel[3] >= 128)
                        index = nearest(pixel, colours);
                    g_byte_array_append(blob, &index, 1);
                }
        } else
            for (int y = size - 1; y >= 0; y--)
                g_byte_array_append(blob, images[i] + y * size * 4, size * 4);
        for (int y = size - 1; y >= 0; y--) {
            guint8 *bits = g_malloc0(mask_stride);
            for (int x = 0; x < size; x++)
                if (images[i][(y * size + x) * 4 + 3] < (NT351 ? 128 : 1))
                    bits[x / 8] |= 0x80 >> (x % 8);
            g_byte_array_append(blob, bits, mask_stride);
            g_free(bits);
        }
        guint8 entry[4] = { size % 256, size % 256, 0, 0 };
        g_byte_array_append(header, entry, 4);
        put16(header, 1);
        put16(header, NT351 ? 8 : 32);
        put32(header, blob->len);
        put32(header, offset);
        offset += blob->len;
        g_byte_array_append(blobs, blob->data, blob->len);
        g_byte_array_free(blob, TRUE);
    }
    g_byte_array_append(header, blobs->data, blobs->len);
    g_byte_array_free(blobs, TRUE);
    return header;
}

/* Write TARGET from the theme icon NAME; returns whether it exists. */
static bool make_icon(const char *name, const char *target)
{
    if (!name || !*name)
        return false;
    GArray *candidates = icon_files(name);
    bool ok = false;
    if (candidates->len) {
        guint8 *images[3];
        bool any = false;
        for (int i = 0; i < 3; i++)
            any |= (images[i] = icon_image(candidates, ICON_SIZES[i])) != NULL;
        if (any) {
            GByteArray *data = ico(images);
            char *base = g_str_has_suffix(target, ".ico") ? g_strndup(target, strlen(target) - 4) : g_strdup(target);
            char *temporary = g_strconcat(base, ".tmp", NULL);
            ok = g_file_set_contents(temporary, (const char *)data->data, data->len, NULL) &&
                 rename(temporary, target) == 0;
            g_free(base);
            g_free(temporary);
            g_byte_array_free(data, TRUE);
        }
        for (int i = 0; i < 3; i++)
            g_free(images[i]);
    }
    for (guint i = 0; i < candidates->len; i++)
        g_free(g_array_index(candidates, Candidate, i).path);
    g_array_free(candidates, TRUE);
    return ok;
}

/* The menu ------------------------------------------------------------------------ */

/* ARGS as one Windows command line (Python's subprocess.list2cmdline). */
static char *quote(char **args)
{
    GString *out = g_string_new(NULL);
    for (char **a = args; *a; a++) {
        if (a != args)
            g_string_append_c(out, ' ');
        bool needquote = strchr(*a, ' ') || strchr(*a, '\t') || !**a;
        if (needquote)
            g_string_append_c(out, '"');
        size_t backslashes = 0;
        for (const char *c = *a; *c; c++) {
            if (*c == '\\')
                backslashes++;
            else if (*c == '"') {
                for (size_t i = 0; i < backslashes * 2; i++)
                    g_string_append_c(out, '\\');
                backslashes = 0;
                g_string_append(out, "\\\"");
            } else {
                for (; backslashes; backslashes--)
                    g_string_append_c(out, '\\');
                g_string_append_c(out, *c);
            }
        }
        for (size_t i = 0; i < backslashes * (needquote ? 2 : 1); i++)
            g_string_append_c(out, '\\');
        if (needquote)
            g_string_append_c(out, '"');
    }
    return g_string_free(out, FALSE);
}

static char *windows_path_in(const char *prefix, const char *path)
{
    char *drive = g_build_filename(prefix, "drive_c", NULL);
    const char *rest = path + strlen(drive);
    char *result = g_strconcat("C:\\", *rest == '/' ? rest + 1 : rest, NULL);
    for (char *p = result; *p; p++)
        if (*p == '/')
            *p = '\\';
    g_free(drive);
    return result;
}

typedef struct {
    char *link, *launcher, *arguments, *directory, *description, *icon, *source, *hash;
    gint64 mtime;
} Item;

static void item_free(Item *item)
{
    g_free(item->link);
    g_free(item->launcher);
    g_free(item->arguments);
    g_free(item->directory);
    g_free(item->description);
    g_free(item->icon);
    g_free(item->source);
    g_free(item->hash);
    g_free(item);
}

/* ITEM as Python's json.dumps(item, sort_keys=True): what its hash is of, so
 * that shortcuts the Python version made are not written again. */
static char *item_json(const Item *item, bool with_hash)
{
    GString *out = g_string_new("{");
    const char *keys[] = { "arguments", "description", "directory", "hash", "icon", "launcher", "link", "mtime",
                           "source" };
    const char *values[] = { item->arguments, item->description, item->directory, item->hash, item->icon,
                             item->launcher, item->link, NULL, item->source };
    bool first = true;
    for (size_t i = 0; i < G_N_ELEMENTS(keys); i++) {
        if (!strcmp(keys[i], "hash") && !with_hash)
            continue;
        g_string_append(out, first ? "" : ", ");
        first = false;
        json_quote(out, keys[i]);
        g_string_append(out, ": ");
        if (!strcmp(keys[i], "mtime"))
            g_string_append_printf(out, "%" G_GINT64_FORMAT, item->mtime);
        else
            json_quote(out, values[i]);
    }
    g_string_append_c(out, '}');
    return g_string_free(out, FALSE);
}

static char *replace_chars(const char *text, const char *from, char to)
{
    char *copy = g_strdup(text);
    for (char *p = copy; *p; p++)
        if (strchr(from, *p))
            *p = to;
    return copy;
}

/* NAME with \/:*?"<>| as "_", control characters out and " ." stripped at both ends. */
static char *link_name(const char *name)
{
    GString *out = g_string_new(NULL);
    for (const char *p = name; *p; p++) {
        if ((unsigned char)*p < 32)
            continue;
        g_string_append_c(out, strchr("\\/:*?\"<>|", *p) ? '_' : *p);
    }
    char *start = out->str;
    while (*start == ' ' || *start == '.')
        start++;
    size_t length = strlen(start);
    while (length && (start[length - 1] == ' ' || start[length - 1] == '.'))
        length--;
    char *result = g_strndup(start, length);
    g_string_free(out, TRUE);
    return result;
}

/* FILE_ID without ".desktop", each character but A-Z a-z 0-9 . _ - as "_", and ".exe". */
static char *launcher_name(const char *file_id)
{
    size_t n = strlen(file_id);
    char *stem = g_str_has_suffix(file_id, ".desktop") ? g_strndup(file_id, n - 8) : g_strdup(file_id);
    GString *out = g_string_new(NULL);
    for (const char *p = stem; *p; p = g_utf8_next_char(p))
        g_string_append_c(out, (g_ascii_isalnum(*p) || strchr("._-", *p)) && (unsigned char)*p < 0x80 ? *p : '_');
    g_string_append(out, ".exe");
    g_free(stem);
    return g_string_free(out, FALSE);
}

static bool JAPANESE;

/* file ID -> Item for the current desktop entries. */
static GHashTable *wanted(void)
{
    GHashTable *result = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)item_free);
    GHashTable *found = entries(), *used = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray *ids = sorted_keys(found);
    for (guint i = 0; i < ids->len; i++) {
        const char *file_id = ids->pdata[i];
        Found *f = g_hash_table_lookup(found, file_id);
        char **args = command(f->entry, f->path);
        char *localized_name = localized(f->entry, "Name");
        char *name = link_name(localized_name ? localized_name : "");
        g_free(localized_name);
        if (!args || !*name) {
            g_strfreev(args);
            g_free(name);
            continue;
        }
        const char *directory = folder(f->entry, JAPANESE);
        char *link = g_strdup_printf("%s (Linux)", name);
        for (int number = 2;; number++) {
            char *lower = g_utf8_strdown(link, -1), *key = g_strdup_printf("%s\x01%s", directory, lower);
            g_free(lower);
            if (!g_hash_table_contains(used, key)) {
                g_hash_table_add(used, key);
                break;
            }
            g_free(key);
            g_free(link);
            link = g_strdup_printf("%s (Linux %d)", name, number);
        }
        Item *item = g_new0(Item, 1);
        item->link = *directory ? g_strdup_printf("%s\\%s.lnk", directory, link) : g_strdup_printf("%s.lnk", link);
        item->launcher = launcher_name(file_id);
        item->arguments = quote(args);
        char *work = unescape(get(f->entry, "Path") ? get(f->entry, "Path") : "");
        if (work[0] == '/') {
            char *backslashed = replace_chars(work, "/", '\\');
            item->directory = g_strconcat("Z:", backslashed, NULL);
            g_free(backslashed);
        } else
            item->directory = g_strdup("");
        g_free(work);
        char *comment = localized(f->entry, "Comment");
        if (!comment || !*comment) {
            g_free(comment);
            comment = localized(f->entry, "GenericName");
        }
        item->description = replace_chars(comment ? comment : "", "\t\n", ' ');
        g_free(comment);
        item->icon = unescape(get(f->entry, "Icon") ? get(f->entry, "Icon") : "");
        item->source = normalized(f->path);
        struct stat st;
        item->mtime = stat(f->path, &st) == 0 ? (gint64)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec : 0;
        g_hash_table_insert(result, g_strdup(file_id), item);
        g_free(link);
        g_free(name);
        g_strfreev(args);
    }
    g_ptr_array_free(ids, TRUE);
    g_hash_table_destroy(used);
    g_hash_table_destroy(found);
    return result;
}

typedef struct {
    char *prefix, *wine, *programs, *windows_programs, *state_dir, *state_file;
} Menu;

/* The common Programs folder the prefix registers (Windows 2000's profile has it in
 * Documents and Settings, by the media's language); Wine's default otherwise. */
static char *common_programs(const char *prefix)
{
    char *file = g_build_filename(prefix, "system.reg", NULL);
    GPtrArray *keys = reg_read(file, SHELL_FOLDERS, false);
    const RegValue *v = keys ? reg_find(keys, SHELL_FOLDERS, "Common Programs") : NULL;
    char *path = v && v->type == REG_STRING_V && g_ascii_strncasecmp(v->string, "C:\\", 3) == 0 &&
                 !strstr(v->string, "..") ? g_strdup(v->string) : g_strdup(WINDOWS_PROGRAMS);
    reg_keys_free(keys);
    g_free(file);
    return path;
}

static char *link_path(const Menu *m, const char *link)
{
    char *relative = replace_chars(link, "\\", '/');
    char *path = g_build_filename(m->programs, relative, NULL);
    g_free(relative);
    return path;
}

/* The links (file ID -> link) and the folders of the last run. */
static void load(const Menu *m, GHashTable *links, GHashTable *hashes, GHashTable *folders)
{
    Json *state = json_read_file(m->state_file, NULL);
    Json *list = state ? json_get(state, "links") : NULL;
    for (guint i = 0; list && list->type == J_OBJECT && i < list->keys->len; i++) {
        Json *item = list->items->pdata[i];
        const char *link = json_str(item, "link", NULL);
        if (!link)
            continue;
        g_hash_table_replace(links, g_strdup(list->keys->pdata[i]), g_strdup(link));
        const char *hash = json_str(item, "hash", NULL);
        if (hash)
            g_hash_table_replace(hashes, g_strdup(list->keys->pdata[i]), g_strdup(hash));
    }
    Json *made = state ? json_get(state, "folders") : NULL;
    for (guint i = 0; made && made->type == J_ARRAY && i < made->items->len; i++) {
        Json *f = made->items->pdata[i];
        if (f->type == J_STRING)
            g_hash_table_add(folders, g_strdup(f->string));
    }
    json_free(state);
}

/* TEXT as a JSON string with its non-ASCII characters as they are (Python's
 * ensure_ascii=False). */
static void json_quote_utf8(GString *out, const char *text)
{
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p >= 0x80)
            g_string_append_c(out, *p);
        else {
            char one[2] = { *p, 0 };
            GString *quoted = g_string_new(NULL);
            json_quote(quoted, one);
            g_string_append_len(out, quoted->str + 1, quoted->len - 2);
            g_string_free(quoted, TRUE);
        }
    }
    g_string_append_c(out, '"');
}

/* state.json as Python's json.dumps(..., ensure_ascii=False, indent=1) wrote it. */
static void save(const Menu *m, GHashTable *done, GHashTable *folders)
{
    GString *out = g_string_new("{\n \"links\": {");
    GPtrArray *ids = sorted_keys(done);
    for (guint i = 0; i < ids->len; i++) {
        const Item *item = g_hash_table_lookup(done, ids->pdata[i]);
        const char *keys[] = { "link", "launcher", "arguments", "directory", "description", "icon", "source" };
        const char *values[] = { item->link, item->launcher, item->arguments, item->directory, item->description,
                                 item->icon, item->source };
        g_string_append(out, i ? ",\n  " : "\n  ");
        json_quote_utf8(out, ids->pdata[i]);
        g_string_append(out, ": {");
        for (size_t k = 0; k < G_N_ELEMENTS(keys); k++) {
            g_string_append_printf(out, "%s\n   \"%s\": ", k ? "," : "", keys[k]);
            json_quote_utf8(out, values[k]);
        }
        g_string_append_printf(out, ",\n   \"mtime\": %" G_GINT64_FORMAT ",\n   \"hash\": ", item->mtime);
        json_quote_utf8(out, item->hash);
        g_string_append(out, "\n  }");
    }
    g_string_append(out, ids->len ? "\n }," : "},");
    g_ptr_array_free(ids, TRUE);
    GPtrArray *names = sorted_keys(folders);
    g_string_append(out, "\n \"folders\": [");
    for (guint i = 0; i < names->len; i++) {
        g_string_append(out, i ? ",\n  " : "\n  ");
        json_quote_utf8(out, names->pdata[i]);
    }
    g_string_append(out, names->len ? "\n ]\n}\n" : "]\n}\n");
    g_ptr_array_free(names, TRUE);
    char *temporary = g_build_filename(m->state_dir, "state.tmp", NULL);
    write_atomic(m->state_file, out->str, temporary);
    g_free(temporary);
    g_string_free(out, TRUE);
}

typedef struct {
    char *keys[4];
    char *row;
} Relaunch;

/* relaunch.tsv: for the proxy, the application a Linux window belongs to,
 * found by its WM_CLASS class or Wayland app_id (lower case): KEY, name,
 * command (the shortcut's) and icon, each as Windows 7's taskbar takes them
 * from a window (AppUserModel Relaunch*: the jump list's title, pinning).
 * Keys in order of trust: StartupWMClass, the desktop file ID, the ID's last
 * dotted part, the program's name. */
static void save_relaunch(const Menu *m, GHashTable *links)
{
    GHashTable *found = entries();
    GPtrArray *ids = sorted_keys(links), *rows = g_ptr_array_new();
    for (guint i = 0; i < ids->len; i++) {
        const char *file_id = ids->pdata[i];
        Item *item = g_hash_table_lookup(links, file_id);
        Found *f = g_hash_table_lookup(found, file_id);
        if (!f)
            continue;
        char *localized_name = localized(f->entry, "Name");
        char *name = g_strstrip(replace_chars(localized_name ? localized_name : "", "\t", ' '));
        g_free(localized_name);
        char **args = command(f->entry, f->path);
        if (!*name || !args) {
            g_free(name);
            g_strfreev(args);
            continue;
        }
        char *launcher[] = { WINDOWS_STATE "\\linux-launch.exe", NULL };
        char *quoted = quote(launcher);
        char *icon_file = g_strdup_printf("%s/icons/%s.ico", m->state_dir, file_id);
        char *icon = NULL;
        if (g_file_test(icon_file, G_FILE_TEST_IS_REGULAR)) {
            char *windows = windows_path_in(m->prefix, icon_file);
            icon = g_strconcat(windows, ",0", NULL);
            g_free(windows);
        }
        Relaunch *r = g_new0(Relaunch, 1);
        r->row = g_strdup_printf("%s\t%s %s\t%s", name, quoted, item->arguments, icon ? icon : "");
        const char *wm_class = get(f->entry, "StartupWMClass");
        size_t n = strlen(file_id);
        char *stem = g_str_has_suffix(file_id, ".desktop") ? g_strndup(file_id, n - 8) : g_strdup(file_id);
        const char *dot = strrchr(stem, '.');
        r->keys[0] = g_strdup(wm_class ? wm_class : "");
        r->keys[1] = g_strdup(stem);
        r->keys[2] = g_strdup(dot ? dot + 1 : stem);
        r->keys[3] = g_path_get_basename(args[0]);
        g_ptr_array_add(rows, r);
        g_free(stem);
        g_free(icon);
        g_free(icon_file);
        g_free(quoted);
        g_free(name);
        g_strfreev(args);
    }
    GHashTable *keyed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (int rank = 0; rank < 4; rank++)
        for (guint i = 0; i < rows->len; i++) {
            Relaunch *r = rows->pdata[i];
            char *stripped = g_strstrip(g_strdup(r->keys[rank]));
            char *key = g_utf8_strdown(stripped, -1);
            g_free(stripped);
            if (*key && !strchr(key, '\t') && !g_hash_table_contains(keyed, key))
                g_hash_table_insert(keyed, key, r->row);
            else
                g_free(key);
        }
    GPtrArray *keys = sorted_keys(keyed);
    GString *text = g_string_new(NULL);
    for (guint i = 0; i < keys->len; i++)
        g_string_append_printf(text, "%s\t%s\n", (char *)keys->pdata[i],
                               (char *)g_hash_table_lookup(keyed, keys->pdata[i]));
    char *target = g_build_filename(m->state_dir, "relaunch.tsv", NULL);
    char *old = read_text(target);
    if (!old || strcmp(old, text->str)) {
        char *temporary = g_build_filename(m->state_dir, "relaunch.tmp", NULL);
        write_atomic(target, text->str, temporary);
        g_free(temporary);
    }
    g_free(old);
    g_free(target);
    g_string_free(text, TRUE);
    g_ptr_array_free(keys, TRUE);
    g_hash_table_destroy(keyed);
    for (guint i = 0; i < rows->len; i++) {
        Relaunch *r = rows->pdata[i];
        for (int k = 0; k < 4; k++)
            g_free(r->keys[k]);
        g_free(r->row);
        g_free(r);
    }
    g_ptr_array_free(rows, TRUE);
    g_ptr_array_free(ids, TRUE);
    g_hash_table_destroy(found);
}

static bool same_contents(const char *a, const char *b)
{
    char *x, *y;
    gsize nx, ny;
    bool same = g_file_get_contents(a, &x, &nx, NULL) && g_file_get_contents(b, &y, &ny, NULL) && nx == ny &&
                !memcmp(x, y, nx);
    if (same) {
        g_free(x);
        g_free(y);
    }
    return same;
}

static bool same_file(const char *a, const char *b)
{
    struct stat x, y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

static bool copy_file(const char *source, const char *target)
{
    char *data;
    gsize length;
    if (!g_file_get_contents(source, &data, &length, NULL))
        return false;
    bool ok = g_file_set_contents_full(target, data, length, G_FILE_SET_CONTENTS_NONE, 0755, NULL);
    g_free(data);
    return ok;
}

static void install_launcher(const Menu *m, GHashTable *launchers)
{
    char *source = g_build_filename(checkout_root(), ".local/bridge/linux-launch.exe", NULL);
    char *target = g_build_filename(m->state_dir, "linux-launch.exe", NULL);
    if (!g_file_test(target, G_FILE_TEST_IS_REGULAR) || !same_contents(source, target)) {
        char *temporary = g_build_filename(m->state_dir, "linux-launch.tmp", NULL);
        if (copy_file(source, temporary))
            rename(temporary, target);
        else
            fprintf(stderr, "linux-apps: %s: %s\n", source, strerror(errno));
        g_free(temporary);
    }
    /* One name per application: hard links to the launcher (copies elsewhere). */
    char *apps = g_build_filename(m->state_dir, "apps", NULL);
    mkdir(apps, 0777);
    DIR *d = opendir(apps);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!g_str_has_suffix(e->d_name, ".exe"))
            continue;
        char *path = g_build_filename(apps, e->d_name, NULL);
        if (!g_hash_table_contains(launchers, e->d_name) ||
            (!same_file(path, target) && !same_contents(path, target)))
            unlink(path);
        g_free(path);
    }
    if (d)
        closedir(d);
    GHashTableIter it;
    gpointer name;
    g_hash_table_iter_init(&it, launchers);
    while (g_hash_table_iter_next(&it, &name, NULL)) {
        char *path = g_build_filename(apps, name, NULL);
        if (access(path, F_OK) && link(target, path))
            copy_file(target, path);
        g_free(path);
    }
    g_free(apps);
    g_free(target);
    g_free(source);
}

/* DATA into the program TARGET of the state folder, unless it has it; a new
 * file, as the old one may be running. */
static bool install_program(const char *target, const char *data, gsize length)
{
    char *old = NULL;
    gsize old_length = 0;
    bool ok = g_file_get_contents(target, &old, &old_length, NULL) && old_length == length && !memcmp(old, data, length) &&
              !access(target, X_OK);
    if (!ok) {
        char *temporary = g_strconcat(target, ".tmp", NULL);
        ok = g_file_set_contents_full(temporary, data, length, G_FILE_SET_CONTENTS_NONE, 0755, NULL) &&
             !rename(temporary, target);
        g_free(temporary);
    }
    g_free(old);
    return ok;
}

/* "desktop-entry" and "run-command" beside the launcher: its --desktop starts
 * .desktop files with the one, its --run commands with the other. */
static void add_opener(const Menu *m)
{
    char *self = g_file_read_link("/proc/self/exe", NULL);
    if (self) {
        static const char *const programs[][2] = { { "desktop-entry", "--open" }, { "run-command", "--run" } };
        char *quoted = g_shell_quote(self);
        for (size_t i = 0; i < G_N_ELEMENTS(programs); i++) {
            char *target = g_build_filename(m->state_dir, programs[i][0], NULL);
            char *script = g_strdup_printf("#!/bin/sh\nexec %s %s \"$@\"\n", quoted, programs[i][1]);
            install_program(target, script, strlen(script));
            g_free(script);
            g_free(target);
        }
        g_free(quoted);
    }
    g_free(self);
}

static int compare_length_descending(const void *a, const void *b)
{
    size_t x = strlen(*(char *const *)a), y = strlen(*(char *const *)b);
    return (x < y) - (x > y);
}

static bool empty_directory(const char *path)
{
    DIR *d = opendir(path);
    if (!d)
        return false;
    struct dirent *e;
    bool empty = true;
    while (empty && (e = readdir(d)))
        empty = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
    closedir(d);
    return empty;
}

typedef struct {
    bool done, ok;
    char *out, *err;
} Result;

static gboolean time_out(gpointer cancel)
{
    g_cancellable_cancel(cancel);
    return G_SOURCE_REMOVE;
}

static void communicated(GObject *source, GAsyncResult *result, gpointer data)
{
    Result *r = data;
    r->ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), result, &r->out, &r->err, NULL);
    r->done = true;
}

/* Run linux-links.exe with LINES on its input: the links that failed (a "*"
 * for all), the empty set when all were written. */
static GHashTable *write_links(const Menu *m, const char *lines)
{
    GHashTable *failed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    char **env = g_get_environ();
    env = g_environ_setenv(env, "WINEPREFIX", m->prefix, TRUE);
    /* Saving a link in Wine's shell32 would otherwise ask winemenubuilder to
     * make a Linux menu entry for it, which this program would read back. */
    const char *overrides = g_environ_getenv(env, "WINEDLLOVERRIDES");
    char *value = overrides && *overrides ? g_strconcat(overrides, ";winemenubuilder.exe=d", NULL)
                                          : g_strdup("winemenubuilder.exe=d");
    env = g_environ_setenv(env, "WINEDLLOVERRIDES", value, TRUE);
    g_free(value);
    env = g_environ_unsetenv(env, "WINEARCH");
    char *helper = g_build_filename(checkout_root(), ".local/bridge/linux-links.exe", NULL);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_set_environ(launcher, env);
    GError *error = NULL;
    GSubprocess *process = g_subprocess_launcher_spawn(launcher, &error, m->wine, helper, NULL);
    char *out = NULL, *err = NULL;
    if (process) {
        /* 120 seconds at most, as the Python version's timeout. */
        GCancellable *cancel = g_cancellable_new();
        guint timer = g_timeout_add_seconds(120, time_out, cancel);
        GMainContext *context = g_main_context_default();
        Result r = { 0 };
        g_subprocess_communicate_utf8_async(process, lines, cancel, communicated, &r);
        while (!r.done)
            g_main_context_iteration(context, TRUE);
        if (!g_cancellable_is_cancelled(cancel))
            g_source_remove(timer);
        if (!r.ok) {
            g_subprocess_force_exit(process);
            fprintf(stderr, "linux-apps: linux-links.exe did not finish\n");
            g_hash_table_add(failed, g_strdup("*"));
        } else {
            out = r.out;
            err = r.err;
            g_subprocess_wait(process, NULL, NULL);
        }
        g_object_unref(cancel);
    } else {
        fprintf(stderr, "linux-apps: %s: %s\n", m->wine, error->message);
        g_error_free(error);
        g_hash_table_add(failed, g_strdup("*"));
    }
    char **result = g_strsplit(out ? out : "", "\n", -1);
    for (char **l = result; *l; l++) {
        g_strchomp(*l);
        if (!g_str_has_prefix(*l, "fail"))
            continue;
        fprintf(stderr, "linux-apps: %s\n", *l);
        char **parts = g_strsplit(*l, " ", 3);
        g_hash_table_add(failed, g_strdup(parts[g_strv_length(parts) - 1]));
        g_strfreev(parts);
    }
    g_strfreev(result);
    if (process && !g_hash_table_size(failed) && out &&
        (!g_subprocess_get_if_exited(process) || g_subprocess_get_exit_status(process))) {
        size_t n = err ? strlen(err) : 0;
        fprintf(stderr, "linux-apps: linux-links.exe failed %d %s\n",
                g_subprocess_get_if_exited(process) ? g_subprocess_get_exit_status(process) : -1,
                err ? err + (n > 2000 ? n - 2000 : 0) : "");
        g_hash_table_add(failed, g_strdup("*"));
    }
    g_free(out);
    g_free(err);
    if (process)
        g_object_unref(process);
    g_object_unref(launcher);
    g_free(helper);
    g_strfreev(env);
    return failed;
}

/* Bring the shortcuts up to date, or with REMOVE take out all of them; the
 * numbers written and removed. */
static void sync_menu(const Menu *m, bool remove, int *written, int *removed)
{
    char *icons = g_build_filename(m->state_dir, "icons", NULL);
    g_mkdir_with_parents(m->state_dir, 0777);
    mkdir(icons, 0777);
    GHashTable *old = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free),
               *hashes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free),
               *folders = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    load(m, old, hashes, folders);
    GHashTable *new = remove ? g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)item_free)
                             : wanted();
    if (!remove)
        add_opener(m);
    GHashTable *launchers = g_hash_table_new(g_str_hash, g_str_equal);
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, new);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        Item *item = value;
        g_hash_table_add(launchers, item->launcher);
        char *json = item_json(item, false);
        if (NT351) { /* also where the icons had 32 bits */
            char *salted = g_strconcat(json, " 64 colours", NULL);
            g_free(json);
            json = salted;
        }
        item->hash = g_compute_checksum_for_string(G_CHECKSUM_SHA256, json, -1);
        g_free(json);
    }
    install_launcher(m, launchers);
    g_hash_table_destroy(launchers);
    /* Remove the links that went away or moved, then the folders made for them. */
    *removed = 0;
    g_hash_table_iter_init(&it, old);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        Item *now = g_hash_table_lookup(new, key);
        if (!now)
            (*removed)++;
        if (!now || strcmp(now->link, value)) {
            char *path = link_path(m, value);
            unlink(path);
            g_free(path);
            if (!now) {
                char *icon = g_strdup_printf("%s/%s.ico", icons, (char *)key);
                unlink(icon);
                g_free(icon);
            }
        }
    }
    GPtrArray *made = sorted_keys(folders);
    g_ptr_array_sort(made, compare_length_descending);
    for (guint i = 0; i < made->len; i++) {
        char *path = link_path(m, made->pdata[i]);
        if (g_file_test(path, G_FILE_TEST_IS_DIR) && empty_directory(path))
            rmdir(path);
        if (access(path, F_OK))
            g_hash_table_remove(folders, made->pdata[i]);
        g_free(path);
    }
    g_ptr_array_free(made, TRUE);
    GString *lines = g_string_new(NULL);
    GHashTable *done = g_hash_table_new(g_str_hash, g_str_equal), *pending = g_hash_table_new(g_str_hash, g_str_equal);
    GPtrArray *ids = sorted_keys(new);
    *written = 0;
    for (guint i = 0; i < ids->len; i++) {
        const char *file_id = ids->pdata[i];
        Item *item = g_hash_table_lookup(new, file_id);
        char *path = link_path(m, item->link);
        bool present = g_file_test(path, G_FILE_TEST_IS_REGULAR);
        g_free(path);
        if (g_hash_table_contains(old, file_id) && !g_strcmp0(g_hash_table_lookup(hashes, file_id), item->hash) &&
            present) {
            g_hash_table_insert(done, (char *)file_id, item);
            continue;
        }
        char **parts = g_strsplit(item->link, "\\", -1);
        guint count = g_strv_length(parts);
        for (guint k = 1; k < count; k++) {
            char *saved = parts[k];
            parts[k] = NULL;
            char *directory = g_strjoinv("\\", parts);
            parts[k] = saved;
            char *full = link_path(m, directory);
            if (access(full, F_OK))
                g_hash_table_add(folders, directory);
            else
                g_free(directory);
            g_free(full);
        }
        g_strfreev(parts);
        char *icon = g_strdup_printf("%s/%s.ico", icons, file_id);
        char *location = make_icon(item->icon, icon) ? windows_path_in(m->prefix, icon) : g_strdup("");
        g_string_append_printf(lines, "%s\\%s\t%s\\apps\\%s\t%s\t%s\t%s\t%s\n", m->windows_programs, item->link,
                               WINDOWS_STATE, item->launcher, item->arguments, item->directory, location,
                               item->description);
        g_free(location);
        g_free(icon);
        g_hash_table_add(pending, (char *)file_id);
        (*written)++;
    }
    GHashTable *failed = lines->len ? write_links(m, lines->str)
                                    : g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < ids->len; i++) {
        const char *file_id = ids->pdata[i];
        if (!g_hash_table_contains(pending, file_id))
            continue;
        Item *item = g_hash_table_lookup(new, file_id);
        char *link = g_strdup_printf("%s\\%s", m->windows_programs, item->link);
        if (!g_hash_table_contains(failed, "*") && !g_hash_table_contains(failed, link))
            g_hash_table_insert(done, (char *)file_id, item);
        g_free(link);
    }
    save(m, done, folders);
    save_relaunch(m, done);
    g_hash_table_destroy(failed);
    g_string_free(lines, TRUE);
    g_ptr_array_free(ids, TRUE);
    g_hash_table_destroy(pending);
    g_hash_table_destroy(done);
    g_hash_table_destroy(new);
    g_hash_table_destroy(old);
    g_hash_table_destroy(hashes);
    g_hash_table_destroy(folders);
    g_free(icons);
}

static void print_wanted(void)
{
    GHashTable *items = wanted();
    GPtrArray *ids = sorted_keys(items);
    GString *out = g_string_new("{");
    for (guint i = 0; i < ids->len; i++) {
        char *item = item_json(g_hash_table_lookup(items, ids->pdata[i]), false);
        g_string_append(out, i ? ", " : "");
        json_quote(out, ids->pdata[i]);
        g_string_append_printf(out, ": %s", item);
        g_free(item);
    }
    g_string_append(out, "}\n");
    fputs(out->str, stdout);
    g_string_free(out, TRUE);
    g_ptr_array_free(ids, TRUE);
    g_hash_table_destroy(items);
}

static int usage(void)
{
    fputs("usage: linux-apps PREFIX [--wine WINE] [--remove]\n", stderr);
    return 2;
}

/* A .desktop file that the user opens ------------------------------------------- */

/* Whether the user has made FILE a program, or it is one of the installed
 * applications. One that came by mail or from the web is neither, and may look
 * like a document: Linux desktops ask before they start it. */
static bool trusted_entry(const char *file)
{
    struct stat st;
    if (!stat(file, &st) && (st.st_mode & S_IXUSR))
        return true;
    bool found = false;
    char *real = realpath(file, NULL);
    GPtrArray *dirs = data_dirs();
    for (guint i = 0; real && i < dirs->len && !found; i++) {
        char *joined = g_build_filename(dirs->pdata[i], "applications", NULL), *apps = realpath(joined, NULL);
        size_t length = apps ? strlen(apps) : 0;
        found = apps && !strncmp(real, apps, length) && real[length] == '/';
        free(apps);
        g_free(joined);
    }
    g_ptr_array_free(dirs, TRUE);
    free(real);
    return found;
}

static int answer(const char *reply, const char *kind, const char *text)
{
    char *out = g_strdup_printf("%s\n%s\n", kind, text);
    bool ok = g_file_set_contents(reply, out, -1, NULL);
    g_free(out);
    return ok && strcmp(kind, "error") ? 0 : 1;
}

/* Start ARGS in DIRECTORY and answer. */
static int start(const char *directory, char **args, const char *reply)
{
    GError *error = NULL;
    int result;
    /* The session's debug channels are for its own logs. */
    char **env = g_environ_unsetenv(g_get_environ(), "WINEDEBUG");
    if (g_spawn_async(directory, args, env, G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL |
                      G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, &error))
        result = answer(reply, "ok", "");
    else {
        result = answer(reply, "error", error->message);
        g_error_free(error);
    }
    g_strfreev(env);
    return result;
}

/* linux-apps --open FILE REPLY [trusted]: start the .desktop file FILE, for
 * linux-launch.exe. REPLY gets "ok", "ask" and the command (it is not trusted:
 * the user is to decide), or "error" and the reason. */
static int open_entry(const char *file, const char *reply, bool trusted)
{
    GHashTable *entry = parse(file);
    const char *type = entry ? get(entry, "Type") : NULL;
    char **args = NULL;
    char *shown_command = NULL, *directory = NULL;
    int result;
    if (type && !strcmp(type, "Link") && get(entry, "URL") && *get(entry, "URL")) {
        char *url = unescape(get(entry, "URL"));
        args = strv_new("xdg-open", url, NULL);
        shown_command = g_strdup(url);
        g_free(url);
    } else if (type && !strcmp(type, "Application") && get(entry, "Exec")) {
        args = command(entry, file);
        shown_command = unescape(get(entry, "Exec"));
        if (get(entry, "Path") && *get(entry, "Path"))
            directory = unescape(get(entry, "Path"));
    }
    if (!directory)
        directory = g_strdup(g_get_home_dir());
    if (!shown_command)
        result = answer(reply, "error", JAPANESE ? "起動できるアプリケーションの .desktop ファイルではありません。"
                                                 : "It is not a .desktop file of an application that can be started.");
    else if (!args) {
        char *text = g_strdup_printf(JAPANESE ? "プログラムが見つかりません: %s" : "Its program was not found: %s", shown_command);
        result = answer(reply, "error", text);
        g_free(text);
    } else if (!trusted && !trusted_entry(file))
        result = answer(reply, "ask", shown_command);
    else {
        result = start(directory, args, reply);
    }
    g_free(directory);
    g_free(shown_command);
    g_strfreev(args);
    if (entry)
        g_hash_table_destroy(entry);
    return result;
}

/* A command typed into the Run dialog -------------------------------------------- */

/* Libraries of programs that open windows. Not libX11 alone: xprop, xrandr and
 * others with it write text. */
static const char *const WINDOW_LIBRARIES[] = {
    "libgtk-", "libgtk4", "libQt5Widgets", "libQt5Gui", "libQt5Quick", "libQt6Widgets", "libQt6Gui", "libQt6Quick",
    "libKF5", "libKF6", "libXt.", "libXaw", "libXm.", "libXft.", "libSDL", "libGL.", "libGLX.", "libEGL.", "libfltk",
    "libwx_", "libglfw", "libglut",
};

/* SIZE bytes at OFFSET of the LENGTH bytes DATA, or NULL. */
static const void *piece(const char *data, gsize length, guint64 offset, guint64 size)
{
    return offset <= length && size <= length - offset ? data + offset : NULL;
}

/* Whether the ELF program PATH needs one of WINDOW_LIBRARIES. FALSE for all it
 * cannot read, scripts among them. Of this computer's word size and byte order. */
static bool opens_windows(const char *path)
{
    GMappedFile *file = g_mapped_file_new(path, FALSE, NULL);
    const char *data = file ? g_mapped_file_get_contents(file) : NULL;
    gsize length = data ? g_mapped_file_get_length(file) : 0;
    const Elf64_Ehdr *header = data ? piece(data, length, 0, sizeof(*header)) : NULL;
    bool found = false;
    if (header && !memcmp(header->e_ident, ELFMAG, SELFMAG) && header->e_ident[EI_CLASS] == ELFCLASS64 &&
        header->e_shentsize == sizeof(Elf64_Shdr) && header->e_shoff % 8 == 0) {
        const Elf64_Shdr *sections = piece(data, length, header->e_shoff, (guint64)header->e_shnum * sizeof(*sections));
        for (int i = 0; sections && i < header->e_shnum && !found; i++) {
            if (sections[i].sh_type != SHT_DYNAMIC || sections[i].sh_link >= header->e_shnum || sections[i].sh_offset % 8)
                continue;
            const Elf64_Shdr *strings = &sections[sections[i].sh_link];
            const Elf64_Dyn *dynamic = piece(data, length, sections[i].sh_offset, sections[i].sh_size);
            const char *names = piece(data, length, strings->sh_offset, strings->sh_size);
            if (!dynamic || !names || !strings->sh_size || names[strings->sh_size - 1])
                continue;
            for (guint64 j = 0; j < sections[i].sh_size / sizeof(*dynamic) && dynamic[j].d_tag != DT_NULL; j++)
                for (size_t k = 0; dynamic[j].d_tag == DT_NEEDED && dynamic[j].d_un.d_val < strings->sh_size &&
                                   k < G_N_ELEMENTS(WINDOW_LIBRARIES); k++)
                    found |= g_str_has_prefix(names + dynamic[j].d_un.d_val, WINDOW_LIBRARIES[k]);
        }
    }
    if (file)
        g_mapped_file_unref(file);
    return found;
}

/* Whether the application ENTRY is NAME itself: its Exec has only options and
 * places for files beside the program ("python3 /usr/share/x.py" is not python3). */
static bool entry_runs(GHashTable *entry, const char *name)
{
    char *exec = unescape(get(entry, "Exec")), **words = split_exec(exec);
    bool same = false;
    if (words && words[0]) {
        char *base = g_path_get_basename(words[0]);
        same = !strcmp(base, name);
        for (char **w = words + 1; *w && same; w++)
            same = **w == '-' || **w == '%';
        g_free(base);
    }
    g_strfreev(words);
    g_free(exec);
    return same;
}

/* Whether ID, a desktop file's, is NAME: "org.mozilla.firefox.desktop" is firefox. */
static bool id_names(const char *id, const char *name)
{
    char *stem = g_strndup(id, strlen(id) - strlen(".desktop"));
    const char *dot = strrchr(stem, '.');
    bool same = !g_ascii_strcasecmp(stem, name) || (dot && !g_ascii_strcasecmp(dot + 1, name));
    g_free(stem);
    return same;
}

static bool is_login_shell(const char *program)
{
    char *text = NULL, *base = g_path_get_basename(program);
    bool found = false;
    if (g_file_get_contents("/etc/shells", &text, NULL, NULL)) {
        char **lines = g_strsplit(text, "\n", -1);
        for (char **l = lines; *l && !found; l++)
            if (**l == '/') {
                char *shell = g_path_get_basename(g_strstrip(*l));
                found = !strcmp(shell, base);
                g_free(shell);
            }
        g_strfreev(lines);
    }
    g_free(text);
    g_free(base);
    return found;
}

/* The arguments that start the command NAME: its program, in a terminal if it
 * opens no window. NULL: there is none. HOLD: the terminal waits for a key at
 * the end, to let the output be read. An application's entry says what the
 * program is; without one, its libraries. A terminal too many does no harm,
 * while a program without the terminal it needs shows nothing at all. */
static char **typed_command(const char *name, bool *terminal, bool *hold)
{
    char *lower = g_ascii_strdown(name, -1), *program = NULL, **args = NULL;
    *terminal = *hold = false;
    if (strchr(name, '/') || !(program = g_find_program_in_path(name)))
        program = strchr(name, '/') ? NULL : g_find_program_in_path(lower);
    GHashTable *apps = entries();
    GPtrArray *ids = sorted_keys(apps);
    if (program) {
        bool window = false, text = false;
        char *base = g_path_get_basename(program);
        for (guint i = 0; i < ids->len; i++) {
            Found *f = g_hash_table_lookup(apps, ids->pdata[i]);
            if (entry_runs(f->entry, base))
                *(boolean(f->entry, "Terminal") ? &text : &window) = true;
        }
        *terminal = !window && (text || !opens_windows(program));
        *hold = *terminal && !text && !is_login_shell(program);
        args = strv_new(program, NULL);
        g_free(base);
    } else
        /* An application whose program is not in PATH (Flatpak). */
        for (guint i = 0; i < ids->len && !args; i++) {
            Found *f = g_hash_table_lookup(apps, ids->pdata[i]);
            if (id_names(ids->pdata[i], lower))
                args = command(f->entry, f->path);
        }
    g_ptr_array_free(ids, TRUE);
    g_hash_table_destroy(apps);
    g_free(program);
    g_free(lower);
    return args;
}

/* linux-apps --run REPLY NAME [ARGUMENTS...]: start a command for
 * linux-launch.exe. REPLY gets "ok", "none" (no such program) or "error" and the
 * reason. No shell reads the arguments; only "~/" at the start of one is the
 * home folder. */
static int run_typed(const char *reply, char **typed)
{
    bool terminal, hold;
    char **args = typed_command(typed[0], &terminal, &hold);
    if (!args)
        return answer(reply, "none", "");
    for (char **t = typed + 1; *t; t++) {
        char *home = !strcmp(*t, "~") || g_str_has_prefix(*t, "~/") ? g_strconcat(g_get_home_dir(), *t + 1, NULL) : NULL;
        strv_append(&args, home ? home : *t);
        g_free(home);
    }
    /* A shell stays open by itself, but not with a command: sh -c "ls | wc". */
    hold |= terminal && typed[1] && is_login_shell(args[0]);
    if (terminal) {
        const char *names[] = { "x-terminal-emulator", "xterm" };
        char *emulator = NULL;
        for (int i = 0; i < 2 && !emulator; i++)
            emulator = g_find_program_in_path(names[i]);
        if (!emulator) {
            char *text = g_strdup_printf(JAPANESE ? "%s は端末で動くプログラムですが、端末（x-terminal-emulator か xterm）が見つかりません。"
                                                  : "%s runs in a terminal, but there is none (x-terminal-emulator or xterm).", typed[0]);
            int result = answer(reply, "error", text);
            g_free(text);
            g_strfreev(args);
            return result;
        }
        char **line = strv_new(emulator, "-e", NULL);
        if (hold) {
            /* Ctrl+C ends the program, not the shell that waits. The window is
             * named after the program. */
            strv_append(&line, "/bin/sh");
            strv_append(&line, "-c");
            strv_append(&line, "trap : INT; m=$1; shift; printf '\\033]0;%s\\007' \"${1##*/}\"; \"$@\"; "
                               "printf '\\n%s' \"$m\"; read -r _");
            strv_append(&line, "sh");
            strv_append(&line, JAPANESE ? "[終了しました。Enter キーで閉じます]" : "[Finished. Press Enter to close]");
        }
        strv_extend(&line, args);
        g_strfreev(args);
        args = line;
        g_free(emulator);
    }
    int result = start(g_get_home_dir(), args, reply);
    g_strfreev(args);
    return result;
}

static int print_command(const char *name)
{
    bool terminal, hold;
    char **args = typed_command(name, &terminal, &hold);
    if (!args)
        return 1;
    char *text = g_strjoinv(" ", args);
    printf("%s%s\n", hold ? "terminal, held: " : terminal ? "terminal: " : "", text);
    g_free(text);
    g_strfreev(args);
    return 0;
}

int main(int argc, char **argv)
{
    LOCALES = locale_names();
    JAPANESE = LOCALES[0] && !strcmp(LOCALES[g_strv_length(LOCALES) - 1], "ja");
    if (argc == 2 && !strcmp(argv[1], "--wanted")) {
        print_wanted();
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--icon"))
        return make_icon(argv[2], argv[3]) ? 0 : 1;
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "--open"))
        return open_entry(argv[2], argv[3], argc == 5 && !strcmp(argv[4], "trusted"));
    if (argc >= 4 && !strcmp(argv[1], "--run"))
        return run_typed(argv[2], argv + 3);
    if (argc == 3 && !strcmp(argv[1], "--command"))
        return print_command(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--split-exec")) {
        char **args = split_exec(argv[2]);
        if (!args)
            return 1;
        for (char **a = args; *a; a++)
            printf("%s\n", *a);
        g_strfreev(args);
        return 0;
    }
    const char *prefix_arg = NULL, *wine = g_getenv("WINE") ? g_getenv("WINE") : "wine";
    bool remove = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--remove"))
            remove = true;
        else if (!strcmp(argv[i], "--wine") && i + 1 < argc)
            wine = argv[++i];
        else if (g_str_has_prefix(argv[i], "--wine="))
            wine = argv[i] + 7;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs("usage: linux-apps PREFIX [--wine WINE] [--remove]\n\n"
                  "Show the Linux desktop's applications in the shell's Start menu; --remove\n"
                  "removes the shortcuts and folders made here.\n", stdout);
            return 0;
        } else if (argv[i][0] == '-' || prefix_arg)
            return usage();
        else
            prefix_arg = argv[i];
    }
    if (!prefix_arg)
        return usage();
    char *real = realpath(prefix_arg, NULL);
    if (!real) {
        fprintf(stderr, "linux-apps: %s: %s\n", prefix_arg, strerror(errno));
        return 1;
    }
    bool marked = false;
    const char *markers[] = { "xp-shell.json", "reactos-shell.json", "win7-shell.json", "vista-shell.json", "win8-shell.json", "win81-shell.json", "win10-shell.json", "win1507-shell.json", "win2k-shell.json", "nt4-shell.json", "winme-shell.json", "win98-shell.json", "win95-shell.json", "nt351-shell.json", "wfw311-shell.json", "win211-shell.json", "win101-shell.json" };
    for (size_t i = 0; i < G_N_ELEMENTS(markers); i++) {
        char *marker = g_build_filename(real, markers[i], NULL);
        marked |= is_file(marker);
        if (!strcmp(markers[i], "win7-shell.json") || !strcmp(markers[i], "vista-shell.json") ||
            !strcmp(markers[i], "win8-shell.json") || !strcmp(markers[i], "win81-shell.json") ||
            !strcmp(markers[i], "win10-shell.json") || !strcmp(markers[i], "win1507-shell.json"))
            WIN7 |= is_file(marker);
        if (!strcmp(markers[i], "nt351-shell.json") || !strcmp(markers[i], "wfw311-shell.json") ||
            !strcmp(markers[i], "win211-shell.json") || !strcmp(markers[i], "win101-shell.json"))
            NT351 |= is_file(marker);
        g_free(marker);
    }
    if (!marked) {
        fputs("Expected a dedicated shell prefix\n", stderr);
        return 1;
    }
    Menu m = { real, (char *)wine, NULL, common_programs(real), g_build_filename(real, STATE, NULL), NULL };
    char *relative = replace_chars(m.windows_programs + 3, "\\", '/');
    m.programs = g_build_filename(real, "drive_c", relative, NULL);
    g_free(relative);
    m.state_file = g_build_filename(m.state_dir, "state.json", NULL);
    int written, removed;
    sync_menu(&m, remove, &written, &removed);
    if (remove)
        printf("linux-apps: %d removed\n", removed);
    else if (written || removed)
        printf("linux-apps: %d written, %d removed\n", written, removed);
    fflush(stdout);
    return 0;
}
