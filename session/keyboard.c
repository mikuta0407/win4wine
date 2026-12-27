/* The session's keyboard layout, as XP's Regional and Language Options (or
 * Windows 7's Region and Language) set it.
 *
 * XP keeps the user's input languages in HKCU\Keyboard Layout\Preload (in
 * order, with Substitutes for variants such as French (Canada)) and the key
 * that switches them in HKCU\Keyboard Layout\Toggle; XP's Text Services and
 * Input Languages (input.dll) writes them, and Wine patch win32u-external-input-languages gives them to
 * Windows programs. The keys themselves follow the session's XKB layout, so the
 * session sets XKB from the same list: labwc's environment file in the Wayland
 * session, setxkbmap in the X11 session. A prefix first takes the Linux
 * system's layout as its input language, using /etc/default/keyboard if
 * localectl cannot report an X11 layout during offline setup.
 *
 *   keyboard seed PREFIX --wine WINE    the system's layout as XP's (Windows 7's), once
 *   keyboard env PREFIX                 XKB_DEFAULT_* lines for labwc
 *   keyboard apply PREFIX               set XKB from the prefix's choice
 *   keyboard apply --klids 0000040c,00000409 [--toggle 1]
 *                                       set XKB from these (proxy.exe)
 *   keyboard system [--keyboard-file FILE]
 *                                       the system's settings and their KLIDs (tests)
 */
#define _GNU_SOURCE
#include "w4w.h"

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Windows keyboard layout identifiers (KLIDs) and the XKB layout and variant
 * that type the same characters. A KLID's low word is its language. */
static const char *const LAYOUTS[][3] = {
    { "00000409", "us", "" }, { "00010409", "us", "dvorak" }, { "00020409", "us", "intl" },
    { "00030409", "us", "dvorak-l" }, { "00040409", "us", "dvorak-r" }, { "00000809", "gb", "" },
    { "00001809", "ie", "" }, { "00000c09", "au", "" }, { "00001009", "ca", "fr" },
    { "0000040c", "fr", "" }, { "0000080c", "be", "" }, { "0001080c", "be", "" }, { "00000c0c", "ca", "fr-legacy" },
    { "0000100c", "ch", "fr" }, { "0000140c", "fr", "" }, { "0000180c", "fr", "" },
    { "00000407", "de", "" }, { "00010407", "de", "" }, { "00000807", "ch", "" }, { "00000c07", "at", "" },
    { "00001007", "de", "" }, { "00001407", "de", "" }, { "00000410", "it", "" }, { "00010410", "it", "" },
    { "00000810", "ch", "" }, { "0000040a", "es", "" }, { "0001040a", "es", "" }, { "0000080a", "latam", "" },
    { "00000816", "pt", "" }, { "00000416", "br", "" }, { "00010416", "br", "" }, { "00000413", "nl", "" },
    { "00000813", "be", "" }, { "00000406", "dk", "" }, { "0000040b", "fi", "" }, { "00000414", "no", "" },
    { "0000041d", "se", "" }, { "0000040f", "is", "" }, { "00000405", "cz", "" }, { "00010405", "cz", "qwerty" },
    { "0000041b", "sk", "" }, { "0000040e", "hu", "" }, { "00000415", "pl", "" }, { "00010415", "pl", "" },
    { "00000418", "ro", "" }, { "0000041a", "hr", "" }, { "00000424", "si", "" }, { "00000c1a", "rs", "" },
    { "0000081a", "rs", "latin" }, { "00000402", "bg", "" }, { "00000419", "ru", "" }, { "00000422", "ua", "" },
    { "00000423", "by", "" }, { "00000408", "gr", "" }, { "0000041f", "tr", "" }, { "0001041f", "tr", "f" },
    { "00000425", "ee", "" }, { "00000426", "lv", "" }, { "00000427", "lt", "" }, { "0000040d", "il", "" },
    { "00000401", "ara", "" }, { "00000429", "ir", "" }, { "0000041e", "th", "" }, { "0000042a", "vn", "" },
    { "00000411", "jp", "" }, { "e0010411", "jp", "" }, { "00000412", "kr", "" }, { "e0010412", "kr", "" },
    { "00000437", "ge", "" }, { "0000042b", "am", "" }, { "0000042f", "mk", "" }, { "0000041c", "al", "" },
    { "00000439", "in", "" }, { "00000438", "fo", "" }, { "0000043f", "kz", "" },
};
#define LAYOUT_COUNT (sizeof(LAYOUTS) / sizeof(LAYOUTS[0]))
#define MARKER "HKCU\\Software\\Win4Wine\\Profile"

typedef struct {
    char *layout, *model, *variant, *options;
} Xkb;

static const char *KEYS[] = { "layout", "model", "variant", "options" };

static char **field(Xkb *x, int i)
{
    return i == 0 ? &x->layout : i == 1 ? &x->model : i == 2 ? &x->variant : &x->options;
}

static void xkb_clear(Xkb *x)
{
    for (int i = 0; i < 4; i++)
        g_free(*field(x, i));
}

/* XP's switching key (Toggle\Hotkey) as an XKB option: 1 Left Alt+Shift
 * (XP's default), 2 Ctrl+Shift, 3 none, 4 the grave accent; NULL for another. */
static const char *toggle_option(const char *toggle)
{
    if (!strcmp(toggle, "1")) return "grp:lalt_lshift_toggle";
    if (!strcmp(toggle, "2")) return "grp:ctrl_shift_toggle";
    if (!strcmp(toggle, "3")) return "";
    if (!strcmp(toggle, "4")) return "grp:tilde_toggle";
    return NULL;
}

/* The Linux system's XKB settings, including during offline setup. */
static Xkb system_settings(const char *keyboard_file)
{
    Xkb s = { g_strdup("us"), g_strdup(""), g_strdup(""), g_strdup("") };
    char **env = g_environ_setenv(g_get_environ(), "LC_ALL", "C", TRUE);
    char **command = strv_new("localectl", "status", NULL);
    SpawnOptions o = { .pipe_out = true, .env = env };
    char *out = NULL;
    Proc *p = proc_spawn(command, &o);
    if (p) {
        /* Its status does not matter: what it printed does. */
        GString *text = g_string_new(NULL);
        double end = monotonic() + 10;
        for (;;) {
            char buffer[4096];
            ssize_t n = read(p->out, buffer, sizeof(buffer));
            if (n > 0) {
                g_string_append_len(text, buffer, n);
                continue;
            }
            if (n == 0 || (errno != EAGAIN && errno != EINTR) || monotonic() > end)
                break;
            usleep(10000);
        }
        if (!proc_wait(p, 0)) {
            kill(p->pid, SIGKILL);
            proc_wait(p, -1);
        }
        proc_free(p);
        out = g_string_free(text, FALSE);
    }
    g_strfreev(command);
    g_strfreev(env);
    bool have_layout = false;
    Xkb reported = { 0 };
    char **lines = g_strsplit(out ? out : "", "\n", -1);
    g_free(out);
    for (int k = 0; k < 4; k++) {
        char *title = g_strdup_printf("X11 %c%s:", g_ascii_toupper(KEYS[k][0]), KEYS[k] + 1);
        for (char **l = lines; *l; l++) {
            const char *p = *l;
            while (*p == ' ' || *p == '\t')
                p++;
            if (!g_str_has_prefix(p, title))
                continue;
            p += strlen(title);
            while (*p == ' ' || *p == '\t')
                p++;
            size_t n = strcspn(p, " \t\r\v\f");
            /* localectl's words for a setting the system does not have */
            if (n && strncmp(p, "n/a", MAX(n, 3)) && strncmp(p, "(unset)", MAX(n, 7))) {
                *field(&reported, k) = g_strndup(p, n);
                have_layout = have_layout || k == 0;
            }
            break;
        }
        g_free(title);
    }
    g_strfreev(lines);
    if (have_layout) {
        for (int k = 0; k < 4; k++)
            if (*field(&reported, k)) {
                g_free(*field(&s, k));
                *field(&s, k) = *field(&reported, k);
            }
        return s;
    }
    xkb_clear(&reported);
    char *text = read_text(keyboard_file ? keyboard_file : "/etc/default/keyboard");
    if (!text || !g_utf8_validate(text, -1, NULL)) {
        g_free(text);
        return s;
    }
    lines = g_strsplit(text, "\n", -1);
    g_free(text);
    for (char **l = lines; *l; l++) {
        char *line = g_strstrip(*l), *eq = strchr(line, '=');
        if (!eq)
            continue;
        char *key = g_strstrip(g_strndup(line, eq - line));
        int k = -1;
        for (int i = 0; i < 4; i++) {
            char *name = g_ascii_strup(KEYS[i], -1);
            char *wanted = g_strconcat("XKB", name, NULL);
            if (!strcmp(key, wanted))
                k = i;
            g_free(name);
            g_free(wanted);
        }
        g_free(key);
        if (k < 0)
            continue;
        int argc = 0;
        char **words = NULL;
        if (g_shell_parse_argv(eq + 1, &argc, &words, NULL) && argc == 1) {
            g_free(*field(&s, k));
            *field(&s, k) = g_strdup(words[0]);
        }
        g_strfreev(words);
    }
    g_strfreev(lines);
    return s;
}

/* ITEMS split at commas, padded with "" to N items (N < 0: as many as there are). */
static char **split(const char *text, int n)
{
    char **parts = g_strsplit(text, ",", -1);
    if (n < 0)
        return parts;
    char **out = g_new0(char *, n + 1);
    int have = g_strv_length(parts);
    for (int i = 0; i < n; i++)
        out[i] = g_strdup(i < have ? parts[i] : "");
    g_strfreev(parts);
    return out;
}

/* The KLIDs of the system's layouts, for the prefix's Preload. */
static GPtrArray *klids_for(const Xkb *s)
{
    char **layouts = split(s->layout, -1);
    int n = g_strv_length(layouts);
    char **variants = split(s->variant, n);
    GPtrArray *klids = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; i < n; i++) {
        const char *exact = NULL, *loose = NULL;
        for (size_t k = 0; k < LAYOUT_COUNT; k++) {
            if (!exact && !strcmp(LAYOUTS[k][1], layouts[i]) && !strcmp(LAYOUTS[k][2], variants[i]))
                exact = LAYOUTS[k][0];
            if (!loose && !strcmp(LAYOUTS[k][1], layouts[i]) && !*LAYOUTS[k][2])
                loose = LAYOUTS[k][0];
        }
        const char *klid = exact ? exact : loose;
        bool seen = false;
        for (guint k = 0; klid && k < klids->len; k++)
            seen = seen || !strcmp(klids->pdata[k], klid);
        if (klid && !seen)
            g_ptr_array_add(klids, g_strdup(klid));
    }
    if (!klids->len)
        g_ptr_array_add(klids, g_strdup("00000409"));
    g_strfreev(layouts);
    g_strfreev(variants);
    return klids;
}

static const char *string_of(GPtrArray *keys, const char *key, const char *name)
{
    const RegValue *v = reg_find(keys, key, name);
    return v && v->type == REG_STRING_V ? v->string : NULL;
}

static int preload_order(const void *a, const void *b)
{
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    bool dx = *x && strspn(x, "0123456789") == strlen(x), dy = *y && strspn(y, "0123456789") == strlen(y);
    long nx = dx ? strtol(x, NULL, 10) : 99, ny = dy ? strtol(y, NULL, 10) : 99;
    return (nx > ny) - (nx < ny);
}

/* strcmp on the elements of a GPtrArray of strings (g_ptr_array_sort_values
 * is GLib 2.76's; Debian 12 has 2.74). */
static int compare_strings(gconstpointer a, gconstpointer b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The prefix's input languages (Substitutes applied, lower case) and its switching key. */
static GPtrArray *preload(const char *prefix, char **toggle)
{
    char *hive = g_build_filename(prefix, "user.reg", NULL);
    GPtrArray *keys = reg_read(hive, "Keyboard Layout", true);
    g_free(hive);
    GPtrArray *klids = g_ptr_array_new_with_free_func(g_free);
    const char *hotkey = string_of(keys, "Keyboard Layout\\Toggle", "Hotkey");
    *toggle = g_strdup(hotkey ? hotkey : "1");
    RegKey *order = NULL;
    for (guint i = 0; keys && i < keys->len; i++)
        if (!strcmp(((RegKey *)keys->pdata[i])->name, "keyboard layout\\preload"))
            order = keys->pdata[i];
    if (order) {
        GPtrArray *names = g_ptr_array_new();
        GHashTableIter it;
        gpointer name, value;
        g_hash_table_iter_init(&it, order->values);
        while (g_hash_table_iter_next(&it, &name, &value))
            if (((RegValue *)value)->type == REG_STRING_V)
                g_ptr_array_add(names, name);
        /* As Python's stable sort over the file's order would; equal numbers do not occur. */
        g_ptr_array_sort(names, compare_strings);
        qsort(names->pdata, names->len, sizeof(gpointer), preload_order);
        for (guint i = 0; i < names->len; i++) {
            const char *klid = ((RegValue *)g_hash_table_lookup(order->values, names->pdata[i]))->string;
            char *lower = g_ascii_strdown(klid, -1);
            const char *substitute = string_of(keys, "Keyboard Layout\\Substitutes", lower);
            g_ptr_array_add(klids, g_ascii_strdown(substitute ? substitute : klid, -1));
            g_free(lower);
        }
        g_ptr_array_free(names, TRUE);
    }
    reg_keys_free(keys);
    return klids;
}

/* XKB settings for the input languages KLIDS: the system's model and
 * options, and its variant where it has the same layout (fr's azerty). */
static Xkb xkb(GPtrArray *klids, const char *toggle, const Xkb *base)
{
    char **system_layouts = split(base->layout, -1);
    int n = g_strv_length(system_layouts);
    char **system_variants = split(base->variant, n);
    GPtrArray *layouts = g_ptr_array_new_with_free_func(g_free), *variants = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < klids->len; i++) {
        char *wanted = g_ascii_strdown(klids->pdata[i], -1);
        const char *layout = NULL, *variant = "";
        for (size_t k = 0; k < LAYOUT_COUNT && !layout; k++)
            if (!strcmp(LAYOUTS[k][0], wanted)) {
                layout = LAYOUTS[k][1];
                variant = LAYOUTS[k][2];
            }
        g_free(wanted);
        if (!layout)
            continue;
        bool seen = false;
        for (guint k = 0; k < layouts->len; k++)
            seen = seen || (!strcmp(layouts->pdata[k], layout) && !strcmp(variants->pdata[k], variant));
        if (seen)
            continue;
        if (!*variant)
            for (int k = 0; k < n; k++)
                if (!strcmp(system_layouts[k], layout)) {
                    variant = system_variants[k];
                    break;
                }
        g_ptr_array_add(layouts, g_strdup(layout));
        g_ptr_array_add(variants, g_strdup(variant));
    }
    g_strfreev(system_layouts);
    g_strfreev(system_variants);
    Xkb result;
    if (!layouts->len) {
        result = (Xkb){ g_strdup(base->layout), g_strdup(base->model), g_strdup(base->variant),
                        g_strdup(base->options) };
    } else {
        GPtrArray *options = g_ptr_array_new_with_free_func(g_free);
        char **old = g_strsplit(base->options, ",", -1);
        for (char **o = old; *o; o++)
            if (**o && !g_str_has_prefix(*o, "grp:"))
                g_ptr_array_add(options, g_strdup(*o));
        g_strfreev(old);
        const char *option = toggle_option(toggle);
        if (!option)
            option = toggle_option("1");
        if (layouts->len > 1 && *option)
            g_ptr_array_add(options, g_strdup(option));
        bool any_variant = false;
        for (guint k = 0; k < variants->len; k++)
            any_variant = any_variant || *(char *)variants->pdata[k];
        g_ptr_array_add(layouts, NULL);
        g_ptr_array_add(variants, NULL);
        g_ptr_array_add(options, NULL);
        result = (Xkb){ g_strjoinv(",", (char **)layouts->pdata), g_strdup(base->model),
                        any_variant ? g_strjoinv(",", (char **)variants->pdata) : g_strdup(""),
                        g_strjoinv(",", (char **)options->pdata) };
        g_ptr_array_free(options, TRUE);
    }
    g_ptr_array_free(layouts, TRUE);
    g_ptr_array_free(variants, TRUE);
    return result;
}

static bool same_list(GPtrArray *a, GPtrArray *b)
{
    if (a->len != b->len)
        return false;
    for (guint i = 0; i < a->len; i++)
        if (strcmp(a->pdata[i], b->pdata[i]))
            return false;
    return true;
}

/* Whether seed has run for the prefix: until then Preload holds only Wine's
 * default (the locale's layout), not the user's choice. A Windows 7 prefix is
 * seeded by its stage, which runs after the login's apply. */
static bool seeded(const char *prefix)
{
    char *hive = g_build_filename(prefix, "user.reg", NULL);
    GPtrArray *keys = reg_read(hive, "Software\\Win4Wine\\Profile", false);
    g_free(hive);
    bool found = reg_find(keys, "Software\\Win4Wine\\Profile", "KeyboardLayout") != NULL;
    reg_keys_free(keys);
    return found;
}

/* The XKB settings of the prefix's input languages; the system's own while
 * the prefix has none (or is not seeded), or only those that seed could give
 * a system whose layout has no KLID (US English stands for it until the user
 * chooses). */
static Xkb prefix_settings(const char *prefix)
{
    char *toggle;
    GPtrArray *klids = preload(prefix, &toggle);
    if (!seeded(prefix))
        g_ptr_array_set_size(klids, 0);
    Xkb base = system_settings(NULL);
    GPtrArray *seeded = klids_for(&base);
    bool unknown = false;
    char **layouts = split(base.layout, -1);
    for (char **l = layouts; *l; l++) {
        bool known = false;
        for (size_t k = 0; k < LAYOUT_COUNT; k++)
            known = known || !strcmp(LAYOUTS[k][1], *l);
        unknown = unknown || !known;
    }
    g_strfreev(layouts);
    bool stand_in = same_list(klids, seeded) && unknown;
    Xkb result;
    if (klids->len && !stand_in) {
        result = xkb(klids, toggle, &base);
        xkb_clear(&base);
    } else
        result = base;
    g_ptr_array_free(seeded, TRUE);
    g_ptr_array_free(klids, TRUE);
    g_free(toggle);
    return result;
}

static char *environment(const Xkb *s)
{
    GString *out = g_string_new(NULL);
    for (int k = 0; k < 4; k++) {
        char *name = g_ascii_strup(KEYS[k], -1);
        g_string_append_printf(out, "XKB_DEFAULT_%s=%s\n", name, *field((Xkb *)s, k));
        g_free(name);
    }
    return g_string_free(out, FALSE);
}

/* Set the session's layout: labwc's environment file and a reconfigure
 * (Wayland; Xwayland and Wine follow), or setxkbmap (X11). */
static bool apply(const Xkb *s)
{
    const char *env_file = g_getenv("WIN4WINE_LABWC_ENV");
    if (env_file && *env_file) {
        char *text = environment(s);
        bool ok = write_atomic(env_file, text, NULL);
        g_free(text);
        const char *pid = g_getenv("LABWC_PID");
        if (ok && pid && *pid && strspn(pid, "0123456789") == strlen(pid))
            kill(atoi(pid), SIGHUP);
        return ok;
    }
    char *setxkbmap = which("setxkbmap");
    if (!g_getenv("DISPLAY") || !*g_getenv("DISPLAY") || !setxkbmap) {
        g_free(setxkbmap);
        return false;
    }
    char **command = strv_new(setxkbmap, "-layout", s->layout, "-variant", s->variant, "-option", "", NULL);
    if (*s->model) {
        strv_append(&command, "-model");
        strv_append(&command, s->model);
    }
    if (*s->options) {
        strv_append(&command, "-option");
        strv_append(&command, s->options);
    }
    int status = run_command(command, NULL, NULL, false, 10);
    g_strfreev(command);
    g_free(setxkbmap);
    return status == 0;
}

static bool reg(const char *wine, char **env, ...) G_GNUC_NULL_TERMINATED;
static bool reg(const char *wine, char **env, ...)
{
    char **command = strv_new(wine, "reg", NULL);
    va_list ap;
    va_start(ap, env);
    for (const char *a = va_arg(ap, const char *); a; a = va_arg(ap, const char *))
        strv_append(&command, a);
    va_end(ap);
    int status = run_command(command, env, NULL, true, 120);
    g_strfreev(command);
    return status == 0;
}

/* Once per prefix: the system's layouts become XP's or Windows 7's input languages. */
static void seed(const char *prefix, const char *wine)
{
    char **env = g_get_environ();
    env = g_environ_setenv(env, "WINEPREFIX", prefix, TRUE);
    env = g_environ_setenv(env, "WINEDEBUG", "-all", TRUE);
    env = g_environ_unsetenv(env, "WINEARCH");
    if (reg(wine, env, "query", MARKER, "/v", "KeyboardLayout", NULL)) {
        g_strfreev(env);
        return;
    }
    Xkb s = system_settings(NULL);
    GPtrArray *klids = klids_for(&s);
    reg(wine, env, "delete", "HKCU\\Keyboard Layout\\Preload", "/f", NULL);
    for (guint i = 0; i < klids->len; i++) {
        char number[16];
        snprintf(number, sizeof(number), "%u", i + 1);
        reg(wine, env, "add", "HKCU\\Keyboard Layout\\Preload", "/v", number, "/d", (char *)klids->pdata[i], "/f",
            NULL);
    }
    reg(wine, env, "add", MARKER, "/v", "KeyboardLayout", "/t", "REG_DWORD", "/d", "1", "/f", NULL);
    g_ptr_array_add(klids, NULL);
    char *joined = g_strjoinv(", ", (char **)klids->pdata);
    printf("Input languages: %s\n", joined);
    g_free(joined);
    g_ptr_array_free(klids, TRUE);
    xkb_clear(&s);
    g_strfreev(env);
}

static int usage(const char *problem)
{
    fprintf(stderr, "usage: keyboard {seed,env,apply,system} [PREFIX] [--wine WINE] [--klids KLIDS] [--toggle N]\n");
    if (problem)
        fprintf(stderr, "keyboard: error: %s\n", problem);
    return 2;
}

int main(int argc, char **argv)
{
    const char *action = NULL, *prefix = NULL, *klids = NULL, *toggle = "1", *keyboard_file = NULL;
    const char *wine = g_getenv("WINE") ? g_getenv("WINE") : "wine";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char **target = !strcmp(a, "--wine") ? &wine : !strcmp(a, "--klids") ? &klids
                            : !strcmp(a, "--toggle") ? &toggle : !strcmp(a, "--keyboard-file") ? &keyboard_file : NULL;
        if (target) {
            if (i + 1 >= argc)
                return usage("an option needs its value");
            *target = argv[++i];
        } else if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            printf("usage: keyboard {seed,env,apply,system} [PREFIX] [--wine WINE] [--klids KLIDS] [--toggle N]\n");
            return 0;
        } else if (!action)
            action = a;
        else if (!prefix)
            prefix = a;
        else
            return usage("too many arguments");
    }
    if (!action || (strcmp(action, "seed") && strcmp(action, "env") && strcmp(action, "apply") &&
                    strcmp(action, "system")))
        return usage("the action is seed, env, apply or system");
    if (!strcmp(action, "system")) {
        Xkb s = system_settings(keyboard_file);
        GPtrArray *found = klids_for(&s);
        for (int k = 0; k < 4; k++)
            printf("%s=%s\n", KEYS[k], *field(&s, k));
        g_ptr_array_add(found, NULL);
        char *joined = g_strjoinv(",", (char **)found->pdata);
        printf("klids=%s\n", joined);
        g_free(joined);
        return 0;
    }
    if (!strcmp(action, "apply") && klids) {
        GPtrArray *list = g_ptr_array_new_with_free_func(g_free);
        char **parts = g_strsplit(klids, ",", -1);
        for (char **p = parts; *p; p++)
            g_ptr_array_add(list, g_strdup(*p));
        g_strfreev(parts);
        Xkb base = system_settings(NULL);
        Xkb s = xkb(list, toggle, &base);
        apply(&s);
        return 0;
    }
    if (!prefix)
        return usage("the prefix is needed");
    char *real = realpath(prefix, NULL);
    if (!real) {
        fprintf(stderr, "keyboard: %s: %s\n", prefix, strerror(errno));
        return 1;
    }
    if (!strcmp(action, "seed"))
        seed(real, wine);
    else {
        Xkb s = prefix_settings(real);
        if (!strcmp(action, "env")) {
            char *text = environment(&s);
            fputs(text, stdout);
            g_free(text);
        } else
            apply(&s);
    }
    free(real);
    return 0;
}
