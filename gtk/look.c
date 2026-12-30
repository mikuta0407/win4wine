/* The shell's settings, from the prefix's registry (user.reg): the colors,
 * sizes and fonts that Display Properties sets, and its theme. The rules are
 * the Qt style's (qt/scheme.cpp). */
#include "look.h"
#include <fontconfig/fontconfig.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>

Look look;

int px(int length)
{
    return (length * look.dpi + 48) / 96;
}

static const char *prefix(void)
{
    const char *path = g_getenv("WINEPREFIX");
    return path && *path ? path : NULL;
}

/* ---- The registry ---- */

static char *unescaped(const char *text)
{
    GString *out = g_string_new(NULL);
    for (; *text; text++) {
        if (*text == '\\' && text[1])
            text++;
        g_string_append_c(out, *text);
    }
    return g_string_free(out, FALSE);
}

/* The values of the wanted keys, as "key\name" in lower case. Strings are
 * unquoted, the rest stays as in the file ("dword:...", "hex:..."). */
static GHashTable *read_hive(void)
{
    static const char *const wanted[] = {
        "control panel\\\\colors", "control panel\\\\desktop", "control panel\\\\desktop\\\\windowmetrics",
        "control panel\\\\mouse", "software\\\\microsoft\\\\windows\\\\currentversion\\\\thememanager",
    };
    GHashTable *values = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    char *path = prefix() ? g_build_filename(prefix(), "user.reg", NULL) : NULL, *all = NULL;
    if (!path || !g_file_get_contents(path, &all, NULL, NULL)) {
        g_free(path);
        return values;
    }
    g_free(path);
    GString *pending = g_string_new(NULL);
    char *key = NULL;
    for (char *line = all, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (*line == '[') {
            g_free(key);
            key = NULL;
            g_string_truncate(pending, 0);
            char *close = strrchr(line, ']');
            if (!close)
                continue;
            *close = 0;
            char *name = g_ascii_strdown(line + 1, -1);
            for (gsize i = 0; i < G_N_ELEMENTS(wanted) && !key; i++)
                if (!strcmp(name, wanted[i]))
                    key = g_strdup(strrchr(name, '\\') + 1);
            g_free(name);
            continue;
        }
        if (!key)
            continue;
        g_strstrip(line);
        const size_t length = strlen(line);
        if (length && line[length - 1] == '\\') {
            g_string_append_len(pending, line, (gssize)length - 1);
            continue;
        }
        g_string_append(pending, line);
        char *split = strstr(pending->str, "\"=");
        if (pending->str[0] == '"' && split) {
            char *value = split + 2, *quoted = NULL;
            *split = 0;
            if (g_str_has_prefix(value, "str(") && strchr(value, '"'))
                value = strchr(value, '"'); /* REG_EXPAND_SZ: str(2):"..." */
            if (*value == '"') {
                value[strlen(value) - 1] = 0;
                quoted = unescaped(value + 1);
            }
            char *name = g_ascii_strdown(pending->str + 1, -1);
            g_hash_table_replace(values, g_strdup_printf("%s\\%s", key, name), quoted ? quoted : g_strdup(value));
            g_free(name);
        }
        g_string_truncate(pending, 0);
    }
    g_string_free(pending, TRUE);
    g_free(key);
    g_free(all);
    return values;
}

static int number(GHashTable *values, const char *name, int otherwise)
{
    const char *value = g_hash_table_lookup(values, name);
    char *end;
    if (!value || !*value)
        return otherwise;
    const long n = g_str_has_prefix(value, "dword:") ? (int)strtoul(value + 6, &end, 16) : strtol(value, &end, 10);
    return *end ? otherwise : (int)n;
}

/* WindowMetrics: negative numbers are twips, positive ones pixels. */
static int metric(GHashTable *values, const char *name, int dpi, int otherwise)
{
    const int n = number(values, name, otherwise);
    return n < 0 ? (-n * dpi + 720) / 1440 : n;
}

static gsize bytes(GHashTable *values, const char *name, guint8 *out, gsize room)
{
    const char *value = g_hash_table_lookup(values, name);
    gsize count = 0;
    if (!value || !g_str_has_prefix(value, "hex") || !(value = strchr(value, ':')))
        return 0;
    for (value++; count < room && g_ascii_isxdigit(value[0]) && g_ascii_isxdigit(value[1]); value += value[2] ? 3 : 2)
        out[count++] = (guint8)(g_ascii_xdigit_value(value[0]) << 4 | g_ascii_xdigit_value(value[1]));
    return count;
}

char *look_unix_path(const char *windows)
{
    static const char *const variables[] = { "%systemroot%", "%windir%" };
    char *path = g_strdup(windows ? windows : "");
    for (gsize i = 0; i < G_N_ELEMENTS(variables); i++)
        if (!g_ascii_strncasecmp(path, variables[i], strlen(variables[i]))) {
            char *whole = g_strconcat("C:\\windows", path + strlen(variables[i]), NULL);
            g_free(path);
            path = whole;
        }
    if (!prefix() || !g_ascii_isalpha(path[0]) || path[1] != ':') {
        g_free(path);
        return NULL;
    }
    char drive[3] = { g_ascii_tolower(path[0]), ':', 0 };
    char *at = g_build_filename(prefix(), "dosdevices", drive, NULL), **names = g_strsplit_set(path + 2, "\\/", -1);
    for (int i = 0; names[i] && at; i++) {
        if (!*names[i])
            continue;
        char *next = g_build_filename(at, names[i], NULL);
        if (!g_file_test(next, G_FILE_TEST_EXISTS)) {
            g_free(next);
            next = NULL;
            GDir *folder = g_dir_open(at, 0, NULL);
            for (const char *entry; folder && !next && (entry = g_dir_read_name(folder));)
                if (!g_ascii_strcasecmp(entry, names[i]))
                    next = g_build_filename(at, entry, NULL);
            if (folder)
                g_dir_close(folder);
        }
        g_free(at);
        at = next;
    }
    g_strfreev(names);
    g_free(path);
    return at;
}

/* ---- Fonts ---- */

/* The disc's own fonts, before another version of them that the system may
 * have; and as GDI draws text: hinted, on whole pixels, without kerning. */
static void add_fonts(void)
{
    static const char *const files[] = { "tahoma.ttf", "tahomabd.ttf", "segoeui.ttf", "segoeuib.ttf", "trebuc.ttf", "trebucbd.ttf" };
    static bool added;
    if (added)
        return;
    added = true;
    /* GDI does not kern. */
    static const char rules[] =
        "<?xml version=\"1.0\"?><!DOCTYPE fontconfig SYSTEM \"urn:fontconfig:fonts.dtd\"><fontconfig><match target=\"font\">"
        "<edit name=\"fontfeatures\" mode=\"append\"><string>kern=0</string></edit></match></fontconfig>";
    FcConfigParseAndLoadFromMemory(FcConfigGetCurrent(), (const FcChar8 *)rules, FcFalse);
    for (gsize i = 0; prefix() && i < G_N_ELEMENTS(files); i++) {
        char *path = g_build_filename(prefix(), "drive_c/windows/Fonts", files[i], NULL);
        if (g_file_test(path, G_FILE_TEST_EXISTS))
            FcConfigAppFontAddFile(NULL, (const FcChar8 *)path);
        g_free(path);
    }
}

/* The table TAG of the font file that fontconfig takes for F */
static Bytes font_table(const Font *f, const char *tag, GMappedFile **map)
{
    Bytes none = { NULL, 0 };
    *map = NULL;
    FcPattern *wanted = FcPatternBuild(NULL, FC_FAMILY, FcTypeString, (const FcChar8 *)f->family, FC_WEIGHT, FcTypeInteger,
                                       f->bold ? FC_WEIGHT_BOLD : FC_WEIGHT_NORMAL, (char *)NULL);
    FcConfigSubstitute(NULL, wanted, FcMatchPattern);
    FcDefaultSubstitute(wanted);
    FcResult result;
    FcPattern *found = FcFontMatch(NULL, wanted, &result);
    FcChar8 *file = NULL;
    if (found && FcPatternGetString(found, FC_FILE, 0, &file) == FcResultMatch)
        *map = g_mapped_file_new((const char *)file, FALSE, NULL);
    if (found)
        FcPatternDestroy(found);
    FcPatternDestroy(wanted);
    if (!*map)
        return none;
    const Bytes all = { (const guint8 *)g_mapped_file_get_contents(*map), g_mapped_file_get_length(*map) };
    for (guint32 i = 0; i < u8at(all, 5) + (u8at(all, 4) << 8) && i < 200; i++) {
        const gint64 at = 12 + 16 * (gint64)i;
        if ((guint64)at + 16 > all.size || memcmp(all.data + at, tag, 4))
            continue;
        const guint32 start = GUINT32_SWAP_LE_BE(u32at(all, at + 8)), size = GUINT32_SWAP_LE_BE(u32at(all, at + 12));
        if (start <= all.size && size <= all.size - start)
            return (Bytes){ all.data + start, size };
    }
    return none;
}

static guint32 be16(Bytes b, gint64 at)
{
    return u8at(b, at) << 8 | u8at(b, at + 1);
}

/* Windows' standard smoothing leaves the sizes alone that the font asks it to ("gasp"). */
static bool wants_smoothing(const Font *f)
{
    GMappedFile *map;
    const Bytes gasp = font_table(f, "gasp", &map);
    bool wants = true;
    for (guint32 i = 0; i < be16(gasp, 2); i++)
        if ((guint32)f->pixels <= be16(gasp, 4 + 4 * (gint64)i)) {
            wants = be16(gasp, 6 + 4 * (gint64)i) & 2;
            break;
        }
    if (map)
        g_mapped_file_unref(map);
    return wants;
}

/* A positive LOGFONT height is the line's: the em of that. */
static int em_of_cell(const Font *f, int cell)
{
    GMappedFile *map, *map2;
    const Bytes head = font_table(f, "head", &map), os2 = font_table(f, "OS/2", &map2);
    const guint32 em = be16(head, 18), line = be16(os2, 74) + be16(os2, 76);
    if (map)
        g_mapped_file_unref(map);
    if (map2)
        g_mapped_file_unref(map2);
    return em && line ? MAX(1, (int)(cell * em / line)) : cell;
}

/* A LOGFONTW; without one, Tahoma 8 */
static Font log_font(const guint8 *data, gsize size, int dpi)
{
    Font f = { "Tahoma", (11 * dpi + 48) / 96, false, false };
    if (size < 92)
        return f;
    const Bytes b = { data, size };
    const int height = (int)u32at(b, 0);
    f.bold = u32at(b, 16) >= 600;
    f.italic = data[20];
    GString *name = g_string_new(NULL);
    for (int at = 28; at < 92 && u16at(b, at); at += 2)
        g_string_append_unichar(name, u16at(b, at));
    if (name->len && !g_str_has_prefix(name->str, "MS Shell Dlg"))
        g_strlcpy(f.family, name->str, sizeof(f.family));
    g_string_free(name, TRUE);
    f.pixels = MAX(1, height > 0 ? em_of_cell(&f, height) : -height);
    return f;
}

/* ---- The look ---- */

#define COLORS(C) \
    C(face, "buttonface", 0xd4d0c8, "btnface") C(light, "buttonlight", 0xd4d0c8, "light3d") \
    C(hilight, "buttonhilight", 0xffffff, "btnhighlight") C(shadow, "buttonshadow", 0x808080, "btnshadow") \
    C(dk_shadow, "buttondkshadow", 0x404040, "dkshadow3d") C(button_text, "buttontext", 0x000000, "btntext") \
    C(gray_text, "graytext", 0x808080, "graytext") C(window, "window", 0xffffff, "window") \
    C(window_text, "windowtext", 0x000000, "windowtext") C(window_frame, "windowframe", 0x000000, "windowframe") \
    C(highlight, "hilight", 0x0a246a, "highlight") C(highlight_text, "hilighttext", 0xffffff, "highlighttext") \
    C(menu, "menu", 0xd4d0c8, "menu") C(menu_text, "menutext", 0x000000, "menutext") \
    C(scroll_bar, "scrollbar", 0xd4d0c8, "scrollbar") C(info, "infowindow", 0xffffe1, "infobk") \
    C(info_text, "infotext", 0x000000, "infotext") C(workspace, "appworkspace", 0x808080, "appworkspace") \
    C(hot_track, "hottrackingcolor", 0x0000ff, "hottracking") C(active_title, "activetitle", 0x0a246a, "activecaption") \
    C(active_title2, "gradientactivetitle", 0xa6caf0, "gradientactivecaption") C(title_text, "titletext", 0xffffff, "captiontext") \
    C(inactive_title, "inactivetitle", 0x808080, "inactivecaption") \
    C(inactive_title2, "gradientinactivetitle", 0xc0c0c0, "gradientinactivecaption") \
    C(inactive_title_text, "inactivetitletext", 0xd4d0c8, "inactivecaptiontext") \
    C(menu_bar, "menubar", l.menu, "menubar") C(menu_hilight, "menuhilight", l.highlight, "menuhilight")

static guint32 color_of(GHashTable *values, const char *name, guint32 otherwise)
{
    char key[64];
    int r, g, b;
    g_snprintf(key, sizeof(key), "colors\\%s", name);
    const char *value = g_hash_table_lookup(values, key);
    guint32 color = value && sscanf(value, "%d %d %d", &r, &g, &b) == 3
                    ? (guint32)((r & 255) << 16 | (g & 255) << 8 | (b & 255)) : otherwise;
    const char *version = g_getenv("WIN4WINE_SHELL_VERSION");

    /* the display of Windows 2.11 and 1.0 shows its eight colours like this (Wine: dlls/winex11.drv/bitblt.c) */
    if ((!g_strcmp0(version, "win211") || !g_strcmp0(version, "win101")) && color && color != 0xffffff &&
        !((color ^ color >> 1) & 0x7f7f7f)) color |= 0x555555;
    return color;
}

/* What Windows' settings take over from a theme when it is chosen */
static void take_theme(Look *l)
{
    const Theme *t = l->theme;
#define TAKE(field, name, standard, property) l->field = theme_color(t, "sysmetrics", 0, 0, property, l->field);
    COLORS(TAKE)
#undef TAKE
    l->flat_menus = theme_number(t, "sysmetrics", 0, 0, "flatmenus", 0);
    l->scroll = (theme_number(t, "sysmetrics", 0, 0, "scrollbarwidth", 17) * l->dpi + 48) / 96;
    l->menu_height = ((theme_modern(t) ? theme_number(t, "sysmetrics", 0, 0, "menubarheight", 19) : 18) * l->dpi + 48) / 96;
    /* The theme's own font names need its language file; these are the ones of all of Microsoft's. */
    l->message = log_font(NULL, 0, l->dpi);
    if (theme_modern(t)) {
        g_strlcpy(l->message.family, "Segoe UI", sizeof(l->message.family));
        l->message.pixels = (12 * l->dpi + 48) / 96;
    }
    l->menu_font = l->status = l->caption = l->message;
    l->caption.bold = !theme_modern(t);
}

static Font font_of(GHashTable *values, const char *name, int dpi)
{
    guint8 data[92];
    char key[64];
    g_snprintf(key, sizeof(key), "windowmetrics\\%s", name);
    return log_font(data, bytes(values, key, data, sizeof(data)), dpi);
}

bool look_load(void)
{
    static bool loaded;
    Look l;
    guint8 mask[8];
    GHashTable *values = read_hive();
    memset(&l, 0, sizeof(l));
    add_fonts();
    /* Without a registry: the Windows Standard scheme. */
#define READ(field, name, standard, property) l.field = color_of(values, name, standard);
    COLORS(READ)
#undef READ
    l.dpi = CLAMP(number(values, "desktop\\logpixels", 96), 48, 480);
    l.scroll = MAX(8, metric(values, "windowmetrics\\scrollwidth", l.dpi, -240));
    l.menu_height = MAX(8, metric(values, "windowmetrics\\menuheight", l.dpi, -270));
    l.menu_delay = number(values, "desktop\\menushowdelay", 400);
    l.wheel_lines = number(values, "desktop\\wheelscrolllines", 3);
    l.double_click = number(values, "mouse\\doubleclickspeed", 500);
    l.caret_blink = number(values, "desktop\\cursorblinkrate", 530);
    const gsize known = bytes(values, "desktop\\userpreferencesmask", mask, sizeof(mask));
    l.flat_menus = known > 2 && mask[2] & 0x02;
    l.underlines = !known || mask[0] & 0x20;
    l.smoothing = !number(values, "desktop\\fontsmoothing", 0) ? 0 : number(values, "desktop\\fontsmoothingtype", 1) == 2 ? 2 : 1;
    l.message = font_of(values, "messagefont", l.dpi);
    l.menu_font = font_of(values, "menufont", l.dpi);
    l.status = font_of(values, "statusfont", l.dpi);
    l.caption = font_of(values, "captionfont", l.dpi);

    /* WIN4WINE_GTK_THEME=FILE.msstyles[;COLOR[;SIZE]]: a theme for any desktop, with its own colors
     * and fonts; "classic" for none. Otherwise the Qt style's, or the one the shell uses. */
    const char *wish = g_getenv("WIN4WINE_GTK_THEME");
    if (!wish || !*wish)
        wish = g_getenv("WIN4WINE_QT_THEME");
    if (wish && *wish) {
        char **words = g_strsplit(wish, ";", 3);
        l.theme = theme_open(words[0], words[1], words[1] ? words[2] : NULL, l.dpi);
        if (l.theme) {
            take_theme(&l);
            l.smoothing = l.smoothing ? l.smoothing : 2;
        }
        g_strfreev(words);
    } else if (!g_strcmp0(g_hash_table_lookup(values, "thememanager\\themeactive"), "1")) {
        char *file = look_unix_path(g_hash_table_lookup(values, "thememanager\\dllname"));
        l.theme = theme_open(file, g_hash_table_lookup(values, "thememanager\\colorname"),
                             g_hash_table_lookup(values, "thememanager\\sizename"), l.dpi);
        g_free(file);
    }
    l.modern = theme_modern(l.theme);
    if (l.smoothing == 1 && !wants_smoothing(&l.message))
        l.smoothing = 0;
    g_hash_table_destroy(values);
    /* (Nothing in it points into memory that changed, but the theme: another one has another place.) */
    const bool other = !loaded || memcmp(&l, &look, sizeof(l));
    look = l;
    loaded = true;
    return other;
}

/* ---- Changes ---- */

static void (*on_change)(void);
static guint pending;

static gboolean reload(gpointer data)
{
    (void)data;
    char *path = g_build_filename(prefix(), "user.reg", NULL);
    const bool there = g_file_test(path, G_FILE_TEST_EXISTS);
    g_free(path);
    if (!there)
        return G_SOURCE_CONTINUE; /* between the old file and the new one */
    pending = 0;
    if (look_load())
        on_change();
    return G_SOURCE_REMOVE;
}

static void hive_changed(GFileMonitor *monitor, GFile *file, GFile *other, GFileMonitorEvent event, gpointer data)
{
    (void)monitor, (void)file, (void)other, (void)event, (void)data;
    if (!pending)
        pending = g_timeout_add(150, reload, NULL);
}

/* wineserver replaces user.reg when it saves it. */
void look_watch(void (*changed)(void))
{
    static GFileMonitor *monitor;
    on_change = changed;
    if (monitor || !prefix())
        return;
    char *path = g_build_filename(prefix(), "user.reg", NULL);
    GFile *file = g_file_new_for_path(path);
    if (g_file_test(path, G_FILE_TEST_EXISTS) && (monitor = g_file_monitor_file(file, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL)))
        g_signal_connect(monitor, "changed", G_CALLBACK(hive_changed), NULL);
    g_object_unref(file);
    g_free(path);
}

/* ---- Icons ---- */

/* The shell's extracted files: "assets" in the prefix's SHELL-shell.json, an
 * object that win4wine writes itself. */
static char *assets_file(const char *name)
{
    static const char *const folders[] = { "resources", "sxs", "sxs/i386/asms/6000/msft/windows/common/controls", "system32" };
    char *assets = NULL, *found = NULL;
    GDir *files = prefix() ? g_dir_open(prefix(), 0, NULL) : NULL;
    for (const char *base; files && !assets && (base = g_dir_read_name(files));) {
        char *json = NULL, *path = g_build_filename(prefix(), base, NULL);
        if (g_str_has_suffix(base, "-shell.json") && g_file_get_contents(path, &json, NULL, NULL)) {
            GRegex *entry = g_regex_new("\"assets\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\"", 0, 0, NULL);
            GMatchInfo *match;
            if (g_regex_match(entry, json, 0, &match)) {
                char *text = g_match_info_fetch(match, 1);
                assets = unescaped(text);
                g_free(text);
            }
            g_match_info_free(match);
            g_regex_unref(entry);
            g_free(json);
        }
        g_free(path);
    }
    if (files)
        g_dir_close(files);
    for (gsize i = 0; assets && i < G_N_ELEMENTS(folders) && !found; i++) {
        char *path = g_build_filename(assets, folders[i], name, NULL);
        if (g_file_test(path, G_FILE_TEST_EXISTS))
            found = path;
        else
            g_free(path);
    }
    g_free(assets);
    return found;
}

/* Pictures of the disc's files for the names that applications ask for. Windows Vista and
 * later have most of them in imageres.dll, the versions before in user32.dll and shell32.dll.
 * A negative number in the last column is one of the later shell32.dll. */
enum { USER32, SHELL32, IMAGERES, COMCTL32, FILES };
static const char *const icon_files[FILES] = { "user32.dll", "shell32.dll", "imageres.dll", "comctl32.dll" };
static const struct { const char *folder, *name; int user32, shell32, imageres; } icons[] = {
    { "status", "dialog-warning", 101, 0, 84 }, { "status", "dialog-question", 102, 0, 99 },
    { "status", "dialog-error", 103, 0, 98 }, { "status", "dialog-information", 104, 0, 81 },
    { "mimetypes", "text-x-generic", 0, 152, 102 }, { "mimetypes", "application-octet-stream", 0, 1, 2 }, { "mimetypes", "unknown", 0, 1, 2 },
    { "mimetypes", "application-x-executable", 0, 3, 15 }, { "mimetypes", "application-x-sharedlib", 0, 154, 67 },
    { "mimetypes", "x-office-document", 0, 2, 19 }, { "mimetypes", "image-x-generic", 0, 226, 132 }, { "mimetypes", "audio-x-generic", 0, 225, 131 },
    { "mimetypes", "video-x-generic", 0, 224, 133 }, { "mimetypes", "package-x-generic", 0, 0, 174 }, { "mimetypes", "font-x-generic", 0, 156, 158 },
    { "mimetypes", "inode-directory", 0, 4, 3 }, { "places", "folder", 0, 4, 3 }, { "status", "folder-open", 0, 5, 5 },
    { "places", "user-home", 0, 4, 123 }, { "places", "folder-documents", 0, 235, 112 }, { "places", "folder-pictures", 0, 236, 113 },
    { "places", "folder-music", 0, 237, 108 }, { "places", "folder-videos", 0, 238, 189 }, { "places", "folder-download", 0, 4, 184 },
    { "places", "folder-remote", 0, 275, 143 }, { "places", "network-server", 0, 10, 33 }, { "places", "network-workgroup", 0, 19, 25 },
    { "places", "user-desktop", 0, 35, 110 }, { "places", "user-trash", 0, 32, 55 }, { "status", "user-trash-full", 0, 33, 54 },
    { "devices", "media-floppy", 0, 7, 28 }, { "devices", "drive-harddisk", 0, 9, 32 }, { "devices", "drive-removable-media", 0, 8, 35 },
    { "devices", "media-optical", 0, 12, 61 }, { "devices", "drive-optical", 0, 12, 30 }, { "devices", "computer", 0, 16, 109 },
    { "devices", "printer", 0, 17, 51 }, { "actions", "system-search", 0, 23, -323 },
    { "actions", "go-home", 0, 4, 123 }, { "actions", "document-new", 0, 0, 2 }, { "actions", "document-open", 0, 0, 5 },
    { "actions", "document-save", 0, 0, -16761 }, { "actions", "document-print", 0, 0, 51 }, { "actions", "document-properties", 0, 0, -274 },
    { "actions", "document-open-recent", 0, 20, -16741 }, { "actions", "edit-cut", 0, 0, -16762 }, { "actions", "edit-copy", 0, 0, -243 },
    { "actions", "edit-paste", 0, 0, -16763 }, { "actions", "edit-delete", 0, 0, -240 }, { "actions", "edit-find", 0, 0, -323 },
    { "actions", "folder-new", 0, 0, -319 }, { "actions", "view-refresh", 0, 0, -16739 }, { "actions", "media-playback-start", 0, 0, -246 },
    { "actions", "help-browser", 0, 0, -324 }, { "actions", "help-contents", 0, 0, -324 }, { "actions", "help-about", 0, 0, 81 },
};
/* The common controls' tool bar pictures: IDB_STD, IDB_VIEW and IDB_HIST, in both sizes. The first
 * are of sixteen colors everywhere, and only used by the shells whose own programs have them. */
static const struct { int bitmap, at; const char *name; } tools[] = {
    { 120, 0, "edit-cut" }, { 120, 1, "edit-copy" }, { 120, 2, "edit-paste" }, { 120, 3, "edit-undo" }, { 120, 4, "edit-redo" },
    { 120, 5, "edit-delete" }, { 120, 6, "document-new" }, { 120, 7, "document-open" }, { 120, 8, "document-save" },
    { 120, 9, "document-print-preview" }, { 120, 10, "document-properties" }, { 120, 11, "help-contents" }, { 120, 11, "help-browser" },
    { 120, 12, "edit-find" }, { 120, 13, "edit-find-replace" }, { 120, 14, "document-print" }, { 124, 8, "go-up" }, { 124, 11, "folder-new" },
    { 130, 0, "go-previous" }, { 130, 1, "go-next" }, { 130, 2, "user-bookmarks" }, { 130, 3, "bookmark-new" },
};
static const int icon_sizes[] = { 16, 24, 32, 48 };

static cairo_surface_t *resized(cairo_surface_t *from, int size)
{
    const double scale = (double)size / cairo_image_surface_get_width(from);
    cairo_surface_t *to = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(to);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, from, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BEST);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(from);
    return to;
}

static void put_icon(cairo_surface_t *image, const char *folder, int size, const char *kind, const char *name)
{
    char *to = g_strdup_printf("%s/win4wine/%dx%d/%s/%s.png", folder, size, size, kind, name);
    cairo_surface_write_to_png(image, to);
    g_free(to);
}

static void put_icons(const char *folder, char *const *paths)
{
    Module modules[FILES];
    bool has[FILES];
    for (int f = 0; f < FILES; f++)
        has[f] = module_open(&modules[f], paths[f]);
    for (gsize i = 0; i < G_N_ELEMENTS(icons); i++)
        for (gsize s = 0; s < G_N_ELEMENTS(icon_sizes); s++) {
            const int late = has[IMAGERES] ? icons[i].imageres : 0;
            const int file = late > 0 ? IMAGERES : late < 0 || !icons[i].user32 ? SHELL32 : USER32;
            const int id = has[IMAGERES] ? ABS(late) : icons[i].user32 ? icons[i].user32 : icons[i].shell32;
            cairo_surface_t *image = has[file] && id ? module_icon(&modules[file], id, icon_sizes[s]) : NULL;
            if (!image && has[file] && !strcmp(icons[i].folder, "places")) /* a folder at least */
                image = module_icon(&modules[file], has[IMAGERES] ? 3 : 4, icon_sizes[s]);
            /* In every size, as some applications don't scale what comes too large */
            for (gsize larger = s + 1; larger < G_N_ELEMENTS(icon_sizes) && id && has[file]; larger++) {
                if (image && cairo_image_surface_get_width(image) == icon_sizes[s])
                    break;
                g_clear_pointer(&image, cairo_surface_destroy);
                if ((image = module_icon(&modules[file], id, icon_sizes[larger])) && cairo_image_surface_get_width(image) == icon_sizes[larger])
                    image = resized(image, icon_sizes[s]);
            }
            if (image && cairo_image_surface_get_width(image) == icon_sizes[s])
                put_icon(image, folder, icon_sizes[s], icons[i].folder, icons[i].name);
            if (image)
                cairo_surface_destroy(image);
        }
    for (gsize i = 0; has[COMCTL32] && i < G_N_ELEMENTS(tools); i++)
        for (int large = 0; large < 2 && !(has[IMAGERES] && tools[i].bitmap == 120); large++) {
            cairo_surface_t *all = module_bitmap(&modules[COMCTL32], tools[i].bitmap + large);
            const int size = large ? 24 : 16;
            if (!all)
                continue;
            cairo_surface_t *one = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
            cairo_t *cr = cairo_create(one);
            cairo_set_source_surface(cr, all, -tools[i].at * size, 0);
            cairo_paint(cr);
            cairo_destroy(cr);
            put_icon(one, folder, size, "actions", tools[i].name);
            cairo_surface_destroy(one);
            cairo_surface_destroy(all);
        }
    for (int f = 0; f < FILES; f++)
        if (has[f])
            module_close(&modules[f]);
}

const char *look_icons(const char *under)
{
    static char *made, *made_under;
    if (made && (!under || !g_strcmp0(made_under, under))) /* NULL: the last ones */
        return made;
    /* One folder for each source: the files' times tell a new extraction from an old one. */
    char *paths[FILES];
    bool any = false;
    GString *source = g_string_new("5|");
    for (int f = 0; f < FILES; f++) {
        GStatBuf status = { 0 };
        paths[f] = assets_file(icon_files[f]);
        any |= paths[f] != NULL;
        if (paths[f])
            g_stat(paths[f], &status);
        g_string_append_printf(source, "%s|%lld|", paths[f] ? paths[f] : "", (long long)status.st_mtime);
    }
    g_string_append(source, under ? under : "");
    char *name = g_strdup_printf("win4wine-icons-%08x", g_str_hash(source->str));
    char *folder = g_build_filename(g_get_user_runtime_dir(), name, NULL), *index = g_build_filename(folder, "win4wine/index.theme", NULL);
    if (any && !g_file_test(index, G_FILE_TEST_EXISTS)) {
        /* Made beside its place and moved there, as other applications may be starting too */
        static const char *const kinds[] = { "actions", "status", "mimetypes", "places", "devices" };
        char *fresh = g_strdup_printf("%s.%d", folder, (int)getpid());
        GString *text = g_string_new("[Icon Theme]\nName=win4wine\nComment=The shell's own icons\nInherits=");
        GString *sections = g_string_new(NULL);
        g_string_append_printf(text, "%s\nDirectories=", under && *under ? under : "hicolor");
        for (gsize s = 0; s < G_N_ELEMENTS(icon_sizes); s++)
            for (gsize k = 0; k < G_N_ELEMENTS(kinds); k++) {
                const int size = icon_sizes[s];
                char *sub = g_strdup_printf("%s/win4wine/%dx%d/%s", fresh, size, size, kinds[k]);
                g_mkdir_with_parents(sub, 0700);
                g_free(sub);
                g_string_append_printf(text, "%dx%d/%s,", size, size, kinds[k]);
                g_string_append_printf(sections, "\n[%dx%d/%s]\nSize=%d\nType=Threshold\n", size, size, kinds[k], size);
            }
        g_string_append_printf(text, "\n%s", sections->str);
        put_icons(fresh, paths);
        char *to = g_build_filename(fresh, "win4wine/index.theme", NULL);
        g_file_set_contents(to, text->str, (gssize)text->len, NULL);
        g_free(to);
        g_string_free(sections, TRUE);
        g_string_free(text, TRUE);
        if (g_rename(fresh, folder) && !g_file_test(index, G_FILE_TEST_EXISTS)) {
            g_free(folder);
            folder = g_steal_pointer(&fresh);
        }
        g_free(fresh);
    }
    g_free(made);
    g_free(made_under);
    made = any ? folder : NULL;
    made_under = g_strdup(under);
    if (!any)
        g_free(folder);
    for (int f = 0; f < FILES; f++)
        g_free(paths[f]);
    g_free(index);
    g_free(name);
    g_string_free(source, TRUE);
    return made;
}
