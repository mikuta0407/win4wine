/* Tray host that shows Linux tray icons in the XP notification area.
 *
 * Owns org.kde.StatusNotifierWatcher on the session bus and registers itself
 * as the host. When no other X tray runs, it also owns _NET_SYSTEM_TRAY_S0 and
 * takes in XEmbed icon windows, which it keeps off the screen. Each item's
 * icon, tooltip and menu go to the bridge IPC directory; the Win32 proxy adds
 * them with Shell_NotifyIcon and writes the user's clicks back as *.tray
 * files. Wakes only for D-Bus, X and directory events.
 *
 * Files (all atomically renamed in the IPC directory; why files:
 * docs/ipc-design.md):
 * - tray.tsv: "ID TAB status TAB tooltip" per shown item, status A (active)
 *   or N (needs attention); passive items are left out.
 *   XEmbed icons share the IDs; their menus are the applications' own.
 * - tray-ID.argb: W4I1 icon at the size the proxy asks for in tray-size.
 * - tray-ids.tsv: "ID TAB PID TAB Id TAB IconName" per StatusNotifierItem,
 *   so the proxy can attach a notification to the application's tray icon.
 * - menu-ID.tsv: "SEQ" then "depth TAB item TAB flags TAB label" per entry;
 *   flags are any of s (separator), d (disabled), c (checked), r (radio).
 * - from the proxy, *.tray: "activate ID X Y", "secondary ID X Y",
 *   "context ID X Y" or "event ID SEQ ITEM".
 *
 * Written in place of an earlier Python host (GIO, GdkPixbuf and libxcb do
 * what Gio, GdkPixbuf and python-xlib did); tests/tray_host.py checks it. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <gio/gio.h>
#include <glib-unix.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <xcb/xcb.h>
#include <xcb/composite.h>
#include <xcb/damage.h>
#include <xcb/shape.h>
#include <xcb/xtest.h>

#define WATCHER "org.kde.StatusNotifierWatcher"
#define ITEM "org.kde.StatusNotifierItem"
#define MENU "com.canonical.dbusmenu"
static const char WATCHER_XML[] =
    "<node><interface name=\"org.kde.StatusNotifierWatcher\">"
    "<method name=\"RegisterStatusNotifierItem\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>"
    "<method name=\"RegisterStatusNotifierHost\"><arg name=\"service\" type=\"s\" direction=\"in\"/></method>"
    "<property name=\"RegisteredStatusNotifierItems\" type=\"as\" access=\"read\"/>"
    "<property name=\"IsStatusNotifierHostRegistered\" type=\"b\" access=\"read\"/>"
    "<property name=\"ProtocolVersion\" type=\"i\" access=\"read\"/>"
    "<signal name=\"StatusNotifierItemRegistered\"><arg type=\"s\"/></signal>"
    "<signal name=\"StatusNotifierItemUnregistered\"><arg type=\"s\"/></signal>"
    "<signal name=\"StatusNotifierHostRegistered\"/>"
    "<signal name=\"StatusNotifierHostUnregistered\"/>"
    "</interface></node>";
#define MAX_ITEMS 64
#define MAX_MENU 256
#define SYSTEM_TRAY_REQUEST_DOCK 0
#define XEMBED_EMBEDDED_NOTIFY 0
#define XEMBED_MAPPED 1
/* A window of the default depth has no alpha. It is shown on this colour,
 * that of XP's Luna notification area, and the pixels left in it become
 * transparent. */
#define XEMBED_BACKGROUND 0x1397ed

/* One entry of the notification area: a StatusNotifierItem or an XEmbed icon. */
struct entry
{
    unsigned id;
    int embedded;
    GBytes *icon; /* last written icon */
};

struct item
{
    struct entry entry;
    char *key, *name, *path;
    unsigned serial, watch, subscription;
    unsigned pid; /* the application process that owns the item */
    GVariant *props; /* a{sv} */
    int menu_seq;
    char *menu;
};

struct embedded
{
    struct entry entry;
    xcb_window_t window, frame;
    xcb_damage_damage_t damage;
    int depth, mapped; /* mapped: -1 unknown */
    char *title;
    GdkPixbuf *image;
    guchar *pixels;
    int width, height;
};

static struct
{
    char *ipc;
    GHashTable *items; /* key: struct item */
    unsigned ids, serials;
    GBytes *tsv;
    GBytes *ids_tsv; /* last written tray-ids.tsv */
    GDBusConnection *bus;
    GMainLoop *loop;
    int changes; /* inotify */
    int size; /* last tray-size seen, 0 for none */
    GPtrArray *theme_dirs;
    GHashTable *index; /* name: GArray of struct choice */
    struct xembed *xembed;
    GPtrArray *harvested; /* items of a stale host, to register after takeover */
    int taking_over;      /* a stale host's name is being awaited */
    pid_t stale_pid;
    char *stale_ipc;
} host;

struct choice
{
    int size;
    char *path;
    guint order; /* found order, for a stable sort */
};

/* ---- Files --------------------------------------------------------------- */

static char *ipc_path(const char *name)
{
    return g_build_filename(host.ipc, name, NULL);
}

static void write_atomic(const char *name, const void *data, gsize length)
{
    /* Path.with_suffix('.tmp-tray'): the extension replaced. */
    const char *dot = strrchr(name, '.');
    char *stem = dot ? g_strndup(name, dot - name) : g_strdup(name);
    char *tmp_name = g_strconcat(stem, ".tmp-tray", NULL);
    char *tmp = ipc_path(tmp_name), *path = ipc_path(name);
    GError *error = NULL;
    if (!g_file_set_contents_full(tmp, data, length, G_FILE_SET_CONTENTS_NONE, 0644, &error))
    {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
    }
    else if (rename(tmp, path))
        perror(path);
    g_free(stem);
    g_free(tmp_name);
    g_free(tmp);
    g_free(path);
}

static void unlink_ipc(const char *format, unsigned id)
{
    char *name = g_strdup_printf(format, id), *path = ipc_path(name);
    unlink(path);
    g_free(name);
    g_free(path);
}

static int icon_size(void)
{
    char *path = ipc_path("tray-size"), *text = NULL;
    int size = 16;
    if (g_file_get_contents(path, &text, NULL, NULL))
    {
        char *end;
        long value;
        errno = 0;
        value = strtol(text, &end, 10);
        if (end != text && !errno && (!*end || isspace((unsigned char)*end)) && value >= 8 && value <= 64)
            size = (int)value;
    }
    g_free(text);
    g_free(path);
    return size;
}

/* ' '.join(text.split())[:127]: whitespace runs become one space, at most 127 characters. */
static char *one_line(const char *text)
{
    GString *out = g_string_new(NULL);
    char *valid = g_utf8_make_valid(text ? text : "", -1);
    int count = 0, space = 0;
    for (const char *p = valid; *p && count < 127; p = g_utf8_next_char(p))
    {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c) || c == 0x1c || c == 0x1d || c == 0x1e || c == 0x1f || c == 0x85)
        {
            space = out->len > 0;
            continue;
        }
        if (space)
        {
            g_string_append_c(out, ' ');
            count++;
            space = 0;
            if (count >= 127) break;
        }
        g_string_append_unichar(out, c);
        count++;
    }
    g_free(valid);
    return g_string_free(out, FALSE);
}

/* dbusmenu marks access keys with _ (and __ for a literal _); Win32 uses &. */
static char *mnemonic(const char *label)
{
    GString *out = g_string_new(NULL);
    for (const char *p = label; *p;)
    {
        const char *next = g_utf8_next_char(p);
        if (*p == '_' && *next)
        {
            const char *after = g_utf8_next_char(next);
            if (*next == '_') g_string_append_c(out, '_');
            else
            {
                g_string_append_c(out, '&');
                g_string_append_len(out, next, after - next);
            }
            p = after;
            continue;
        }
        if (*p == '&') g_string_append(out, "&&");
        else g_string_append_len(out, p, next - p);
        p = next;
    }
    for (char *c = out->str; *c; c++)
        if (*c == '\t' || *c == '\n') *c = ' ';
    return g_string_free(out, FALSE);
}

/* A W4I1 image of size x size, the picture scaled to fit and centred. */
static GBytes *pixbuf_bytes(GdkPixbuf *pixbuf, int size)
{
    GdkPixbuf *picture = g_object_ref(pixbuf), *with_alpha;
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    if (width != size || height != size)
    {
        double scale = (double)size / (width > height ? width : height);
        int sw = (int)rint(width * scale), sh = (int)rint(height * scale);
        GdkPixbuf *scaled, *canvas;
        if (sw < 1) sw = 1;
        if (sh < 1) sh = 1;
        scaled = gdk_pixbuf_scale_simple(pixbuf, sw, sh, GDK_INTERP_HYPER);
        canvas = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, size, size);
        if (!scaled || !canvas)
        {
            if (scaled) g_object_unref(scaled);
            if (canvas) g_object_unref(canvas);
            g_object_unref(picture);
            return NULL;
        }
        gdk_pixbuf_fill(canvas, 0);
        gdk_pixbuf_copy_area(scaled, 0, 0, sw, sh, canvas, (size - sw) / 2, (size - sh) / 2);
        g_object_unref(scaled);
        g_object_unref(picture);
        picture = canvas;
    }
    with_alpha = gdk_pixbuf_get_has_alpha(picture) ? g_object_ref(picture)
                                                   : gdk_pixbuf_add_alpha(picture, FALSE, 0, 0, 0);
    g_object_unref(picture);
    if (!with_alpha) return NULL;
    int stride = gdk_pixbuf_get_rowstride(with_alpha);
    const guchar *data = gdk_pixbuf_read_pixels(with_alpha);
    gsize length = 12 + (gsize)size * size * 4;
    guchar *out = g_malloc(length), *o = out + 12;
    guint32 side = GUINT32_TO_LE((guint32)size);
    memcpy(out, "W4I1", 4);
    memcpy(out + 4, &side, 4);
    memcpy(out + 8, &side, 4);
    for (int y = 0; y < size; y++)
    {
        const guchar *row = data + (gsize)y * stride;
        /* W4I1 pixels are little-endian ARGB words: B, G, R, A in memory. */
        for (int x = 0; x < size; x++, o += 4)
        {
            o[0] = row[x * 4 + 2];
            o[1] = row[x * 4 + 1];
            o[2] = row[x * 4];
            o[3] = row[x * 4 + 3];
        }
    }
    g_object_unref(with_alpha);
    return g_bytes_new_take(out, length);
}

static void free_pixels(guchar *pixels, gpointer data)
{
    (void)data;
    g_free(pixels);
}

/* ---- Icon themes ----------------------------------------------------------- */

static void free_choices(gpointer data)
{
    GArray *choices = data;
    for (guint i = 0; i < choices->len; i++) g_free(g_array_index(choices, struct choice, i).path);
    g_array_free(choices, TRUE);
}

/* The size of a directory like 16x16 or 32x32@2; 0 when it is none. */
static int directory_size(const char *part, int size)
{
    const char *x = strchr(part, 'x');
    char *end;
    long value;
    if (!x) return size;
    /* part.split('@')[0].split('x')[0].isdigit() */
    if (x == part) return size;
    for (const char *p = part; p < x; p++)
        if (*p == '@' || !isdigit((unsigned char)*p)) return size;
    value = strtol(part, &end, 10);
    return end == x && value <= INT_MAX ? (int)value : size;
}

/* Index PNG and SVG icons below root by name: (size or 0 for scalable, path). */
static void scan(const char *directory, int size, int depth, GHashTable *index)
{
    DIR *dir;
    struct dirent *entry;
    if (depth > 16 || !(dir = opendir(directory))) return;
    while ((entry = readdir(dir)))
    {
        const char *name = entry->d_name, *ext;
        gboolean icon;
        char *path;
        struct stat st;
        if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) continue;
        /* Most of the thousands of files need no look at each (0.7 s of a slow
         * machine's login): the directory tells what they are. */
        ext = strrchr(name, '.');
        icon = ext && ext != name && (!strcmp(ext, ".png") || !strcmp(ext, ".svg"));
        if (entry->d_type == DT_REG && !icon) continue;
        path = g_build_filename(directory, name, NULL);
        st.st_mode = entry->d_type == DT_REG ? S_IFREG : entry->d_type == DT_DIR ? S_IFDIR : 0;
        /* os.walk: links to directories are not followed, links to files count */
        if (st.st_mode) ;
        else if (lstat(path, &st) || (S_ISLNK(st.st_mode) && (stat(path, &st) || S_ISDIR(st.st_mode))))
        {
            g_free(path);
            continue;
        }
        if (S_ISDIR(st.st_mode)) scan(path, directory_size(name, size), depth + 1, index);
        else if (icon)
        {
            char *stem = g_strndup(name, ext - name);
            GArray *choices = g_hash_table_lookup(index, stem);
            struct choice choice = {!strcmp(ext, ".svg") ? 0 : size, g_strdup(path), 0};
            if (!choices)
            {
                choices = g_array_new(FALSE, FALSE, sizeof(struct choice));
                g_hash_table_insert(index, g_strdup(stem), choices);
            }
            choice.order = choices->len;
            g_array_append_val(choices, choice);
            g_free(stem);
        }
        g_free(path);
    }
    closedir(dir);
}

static GHashTable *new_index(void)
{
    return g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_choices);
}

static int wanted_size;

/* An image of the wanted size, then a scalable one, then the nearest larger
 * and finally the largest smaller image (a stable sort, as Python's). */
static int compare_choices(gconstpointer a, gconstpointer b)
{
    const struct choice *x = a, *y = b;
    int keys_x[4] = {x->size != wanted_size, x->size != 0, x->size < wanted_size, abs(x->size - wanted_size)};
    int keys_y[4] = {y->size != wanted_size, y->size != 0, y->size < wanted_size, abs(y->size - wanted_size)};
    for (int i = 0; i < 4; i++)
        if (keys_x[i] != keys_y[i]) return keys_x[i] < keys_y[i] ? -1 : 1;
    return x->order < y->order ? -1 : x->order > y->order;
}

static GdkPixbuf *theme_icon(const char *name, int size, const char *extra)
{
    GArray *choices = NULL, *sorted;
    GHashTable *extra_index = NULL;
    GdkPixbuf *pixbuf = NULL;
    if (name[0] == '/')
    {
        sorted = g_array_new(FALSE, FALSE, sizeof(struct choice));
        struct choice choice = {0, g_strdup(name), 0};
        g_array_append_val(sorted, choice);
    }
    else
    {
        char *plain = NULL;
        if (g_str_has_suffix(name, "-symbolic"))
            plain = g_strndup(name, strlen(name) - strlen("-symbolic"));
        if (extra && *extra && g_file_test(extra, G_FILE_TEST_IS_DIR))
        {
            extra_index = new_index();
            scan(extra, 0, 0, extra_index);
            choices = g_hash_table_lookup(extra_index, name);
            if ((!choices || !choices->len) && plain) choices = g_hash_table_lookup(extra_index, plain);
        }
        /* The application's own theme comes first: a desktop's whole icon
         * theme is large, and an item that brings its theme should not wait
         * for it. */
        if (!choices || !choices->len)
        {
            if (!host.index)
            {
                host.index = new_index();
                for (guint i = 0; i < host.theme_dirs->len; i++) scan(host.theme_dirs->pdata[i], 0, 0, host.index);
            }
            choices = g_hash_table_lookup(host.index, name);
            if ((!choices || !choices->len) && plain) choices = g_hash_table_lookup(host.index, plain);
        }
        g_free(plain);
        if (!choices || !choices->len)
        {
            if (extra_index) g_hash_table_destroy(extra_index);
            return NULL;
        }
        sorted = g_array_new(FALSE, FALSE, sizeof(struct choice));
        for (guint i = 0; i < choices->len; i++)
        {
            struct choice choice = g_array_index(choices, struct choice, i);
            choice.path = g_strdup(choice.path);
            g_array_append_val(sorted, choice);
        }
        wanted_size = size;
        g_array_sort(sorted, compare_choices);
    }
    for (guint i = 0; i < sorted->len && !pixbuf; i++)
        pixbuf = gdk_pixbuf_new_from_file_at_size(g_array_index(sorted, struct choice, i).path, size, size, NULL);
    free_choices(sorted);
    if (extra_index) g_hash_table_destroy(extra_index);
    return pixbuf;
}

/* ---- StatusNotifierItems --------------------------------------------------- */

static void publish(void);
static void remove_item(const char *key);
static unsigned next_id(void);

static const char *prop_string(struct item *item, const char *name, const char *fallback)
{
    const char *value = NULL;
    if (item->props && g_variant_lookup(item->props, name, "&s", &value)) return value;
    if (item->props && g_variant_lookup(item->props, name, "&o", &value)) return value;
    return fallback;
}

static const char *item_status(struct item *item)
{
    const char *status = prop_string(item, "Status", "Active");
    if (!strcmp(status, "Passive")) return "";
    if (!strcmp(status, "NeedsAttention")) return "N";
    return "A";
}

static char *item_tooltip(struct item *item)
{
    GVariant *tip = item->props ? g_variant_lookup_value(item->props, "ToolTip", NULL) : NULL;
    const char *text = NULL;
    char *line;
    if (tip && g_variant_is_container(tip) && g_variant_n_children(tip) > 2)
    {
        GVariant *title = g_variant_get_child_value(tip, 2);
        if (g_variant_is_of_type(title, G_VARIANT_TYPE_STRING) && *g_variant_get_string(title, NULL))
            text = g_variant_get_string(title, NULL);
        line = text ? one_line(text) : NULL;
        g_variant_unref(title);
        if (line)
        {
            g_variant_unref(tip);
            return line;
        }
    }
    if (tip) g_variant_unref(tip);
    text = prop_string(item, "Title", "");
    if (!*text) text = prop_string(item, "Id", "");
    return one_line(text);
}

static GdkPixbuf *item_pixbuf(struct item *item, int size)
{
    const char *prefixes[2] = {"AttentionIcon", "Icon"};
    int attention = !strcmp(item_status(item), "N");
    for (int p = attention ? 0 : 1; p < 2; p++)
    {
        char *key = g_strconcat(prefixes[p], "Pixmap", NULL);
        GVariant *pixmaps = item->props ? g_variant_lookup_value(item->props, key, G_VARIANT_TYPE("a(iiay)")) : NULL;
        const char *name;
        g_free(key);
        if (pixmaps)
        {
            /* The smallest image at least as large as wanted scales best. */
            GVariant *best = NULL;
            int best_width = 0, best_height = 0;
            gsize n = g_variant_n_children(pixmaps);
            for (gsize i = 0; i < n; i++)
            {
                GVariant *child = g_variant_get_child_value(pixmaps, i), *bytes;
                gint32 width, height;
                gsize length;
                g_variant_get(child, "(ii@ay)", &width, &height, &bytes);
                g_variant_get_fixed_array(bytes, &length, 1);
                if (width > 0 && height > 0 && (guint64)length == (guint64)width * height * 4 &&
                    (!best || (width < size) < (best_width < size) ||
                     ((width < size) == (best_width < size) && abs(width - size) < abs(best_width - size))))
                {
                    if (best) g_variant_unref(best);
                    best = g_variant_ref(bytes);
                    best_width = width;
                    best_height = height;
                }
                g_variant_unref(bytes);
                g_variant_unref(child);
            }
            g_variant_unref(pixmaps);
            if (best)
            {
                gsize length;
                const guchar *argb = g_variant_get_fixed_array(best, &length, 1);
                guchar *rgba = g_malloc(length);
                /* Network byte order ARGB */
                for (gsize i = 0; i < length; i += 4)
                {
                    rgba[i] = argb[i + 1];
                    rgba[i + 1] = argb[i + 2];
                    rgba[i + 2] = argb[i + 3];
                    rgba[i + 3] = argb[i];
                }
                g_variant_unref(best);
                return gdk_pixbuf_new_from_data(rgba, GDK_COLORSPACE_RGB, TRUE, 8, best_width, best_height,
                                                best_width * 4, free_pixels, NULL);
            }
        }
        key = g_strconcat(prefixes[p], "Name", NULL);
        name = prop_string(item, key, "");
        g_free(key);
        if (*name)
        {
            GdkPixbuf *pixbuf = theme_icon(name, size, prop_string(item, "IconThemePath", ""));
            if (pixbuf) return pixbuf;
        }
    }
    return NULL;
}

/* An asynchronous reply for an item: the item may be gone by then. */
struct pending
{
    char *key;
    unsigned serial;
    int seq;
    char *menu;
};

static struct pending *pending_new(struct item *item)
{
    struct pending *pending = g_new0(struct pending, 1);
    pending->key = g_strdup(item->key);
    pending->serial = item->serial;
    return pending;
}

static struct item *pending_item(struct pending *pending)
{
    struct item *item = g_hash_table_lookup(host.items, pending->key);
    return item && item->serial == pending->serial ? item : NULL;
}

static void pending_free(struct pending *pending)
{
    g_free(pending->key);
    g_free(pending->menu);
    g_free(pending);
}

static void ignore(GObject *source, GAsyncResult *result, gpointer data)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    (void)data;
    if (reply) g_variant_unref(reply);
    else
    {
        fprintf(stderr, "call failed: %s\n", error->message);
        g_error_free(error);
    }
}

static void refreshed(GObject *source, GAsyncResult *result, gpointer data)
{
    struct pending *pending = data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    struct item *item = pending_item(pending);
    if (!reply)
    {
        if (item) fprintf(stderr, "properties of %s %s %s\n", item->name, item->path, error->message);
        g_error_free(error);
    }
    else if (item)
    {
        if (item->props) g_variant_unref(item->props);
        item->props = g_variant_get_child_value(reply, 0);
        publish();
    }
    if (reply) g_variant_unref(reply);
    pending_free(pending);
}

static void refresh(struct item *item)
{
    g_dbus_connection_call(host.bus, item->name, item->path, "org.freedesktop.DBus.Properties", "GetAll",
                           g_variant_new("(s)", ITEM), G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, 2000,
                           NULL, refreshed, pending_new(item));
}

static void item_signal(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                        const char *signal_name, GVariant *parameters, gpointer data)
{
    struct item *item = pending_item(data);
    (void)bus, (void)sender, (void)path, (void)interface, (void)signal_name, (void)parameters;
    if (item) refresh(item);
}

static void item_vanished(GDBusConnection *bus, const char *name, gpointer data)
{
    struct item *item = pending_item(data);
    (void)bus, (void)name;
    if (item) remove_item(item->key);
}

static void item_call(struct item *item, const char *method, GVariant *args)
{
    g_dbus_connection_call(host.bus, item->name, item->path, ITEM, method, args, NULL, G_DBUS_CALL_FLAGS_NONE, 2000,
                           NULL, ignore, NULL);
}

static void walk(GVariant *node, int depth, GPtrArray *lines)
{
    GVariant *children = g_variant_get_child_value(node, 2);
    gsize n = g_variant_n_children(children);
    for (gsize i = 0; i < n && lines->len <= MAX_MENU; i++)
    {
        GVariant *boxed = g_variant_get_child_value(children, i), *child = g_variant_get_variant(boxed), *props;
        gint32 id;
        gboolean visible = TRUE, enabled = TRUE;
        gint32 toggle = 0;
        const char *type = "", *toggle_type = "", *label = "";
        char flags[8], *f = flags, *text;
        g_variant_unref(boxed);
        if (!g_variant_is_of_type(child, G_VARIANT_TYPE("(ia{sv}av)")))
        {
            g_variant_unref(child);
            continue;
        }
        g_variant_get_child(child, 0, "i", &id);
        props = g_variant_get_child_value(child, 1);
        g_variant_lookup(props, "visible", "b", &visible);
        if (!visible)
        {
            g_variant_unref(props);
            g_variant_unref(child);
            continue;
        }
        g_variant_lookup(props, "enabled", "b", &enabled);
        g_variant_lookup(props, "type", "&s", &type);
        g_variant_lookup(props, "toggle-state", "i", &toggle);
        g_variant_lookup(props, "toggle-type", "&s", &toggle_type);
        g_variant_lookup(props, "label", "&s", &label);
        if (!strcmp(type, "separator")) *f++ = 's';
        if (!enabled) *f++ = 'd';
        if (toggle == 1) *f++ = !strcmp(toggle_type, "radio") ? 'r' : 'c';
        if (f == flags) *f++ = '-';
        *f = 0;
        text = mnemonic(label);
        g_ptr_array_add(lines, g_strdup_printf("%d\t%d\t%s\t%s", depth, id, flags, text));
        g_free(text);
        if (depth < 8) walk(child, depth + 1, lines);
        g_variant_unref(props);
        g_variant_unref(child);
    }
    g_variant_unref(children);
}

static void write_menu(GObject *source, GAsyncResult *result, gpointer data)
{
    struct pending *pending = data;
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    struct item *item = pending_item(pending);
    if (!reply)
    {
        if (item) fprintf(stderr, "menu of %s %s\n", item->name, error->message);
        g_error_free(error);
    }
    else if (item)
    {
        GVariant *root = g_variant_get_child_value(reply, 1);
        GPtrArray *lines = g_ptr_array_new_with_free_func(g_free);
        GString *text = g_string_new(NULL);
        char name[32];
        g_ptr_array_add(lines, g_strdup_printf("%d", pending->seq));
        walk(root, 0, lines);
        for (guint i = 0; i < lines->len; i++)
        {
            g_string_append(text, lines->pdata[i]);
            g_string_append_c(text, '\n');
        }
        g_free(item->menu);
        item->menu = g_strdup(pending->menu);
        snprintf(name, sizeof(name), "menu-%u.tsv", item->entry.id);
        write_atomic(name, text->str, text->len);
        g_string_free(text, TRUE);
        g_ptr_array_free(lines, TRUE);
        g_variant_unref(root);
    }
    if (reply) g_variant_unref(reply);
    pending_free(pending);
}

static void about_to_show(GObject *source, GAsyncResult *result, gpointer data)
{
    struct pending *pending = data;
    GVariant *reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
    struct item *item = pending_item(pending);
    /* Optional for the application. */
    if (reply) g_variant_unref(reply);
    if (!item)
    {
        pending_free(pending);
        return;
    }
    g_dbus_connection_call(host.bus, item->name, pending->menu, MENU, "GetLayout",
                           g_variant_new("(ii@as)", 0, -1, g_variant_new_strv(NULL, 0)),
                           G_VARIANT_TYPE("(u(ia{sv}av))"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, write_menu, pending);
}

static void item_context(struct item *item, int x, int y)
{
    const char *menu = prop_string(item, "Menu", "");
    struct pending *pending;
    if (!*menu || !strcmp(menu, "/"))
    {
        item_call(item, "ContextMenu", g_variant_new("(ii)", x, y));
        return;
    }
    pending = pending_new(item);
    pending->seq = ++item->menu_seq;
    pending->menu = g_strdup(menu);
    /* AboutToShow lets the application update the entries first. */
    g_dbus_connection_call(host.bus, item->name, menu, MENU, "AboutToShow", g_variant_new("(i)", 0), NULL,
                           G_DBUS_CALL_FLAGS_NONE, 1000, NULL, about_to_show, pending);
}

static void item_activate(struct item *item, int x, int y)
{
    gboolean is_menu = FALSE;
    if (item->props) g_variant_lookup(item->props, "ItemIsMenu", "b", &is_menu);
    if (is_menu) item_context(item, x, y);
    else item_call(item, "Activate", g_variant_new("(ii)", x, y));
}

static void item_event(struct item *item, int seq, int id)
{
    if (seq != item->menu_seq || !item->menu) return;
    g_dbus_connection_call(host.bus, item->name, item->menu, MENU, "Event",
                           g_variant_new("(isvu)", id, "clicked", g_variant_new_int32(0), (guint32)time(NULL)), NULL,
                           G_DBUS_CALL_FLAGS_NONE, 2000, NULL, ignore, NULL);
}

/* The process behind a bus name, for pairing a tray icon with the application
 * that sends notifications. 0 if the name has no owner any more. */
static unsigned connection_pid(const char *name)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(host.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                                                  g_variant_new("(s)", name), G_VARIANT_TYPE("(u)"),
                                                  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    guint32 pid = 0;
    if (reply)
    {
        g_variant_get(reply, "(u)", &pid);
        g_variant_unref(reply);
    }
    else if (error) g_error_free(error);
    return pid;
}

static struct item *item_new(const char *key, const char *name, const char *path)
{    struct item *item = g_new0(struct item, 1);
    item->entry.id = next_id();
    item->key = g_strdup(key);
    item->name = g_strdup(name);
    item->path = g_strdup(path);
    item->serial = ++host.serials;
    item->pid = connection_pid(name);
    g_hash_table_insert(host.items, item->key, item);
    item->watch = g_bus_watch_name_on_connection(host.bus, name, G_BUS_NAME_WATCHER_FLAGS_NONE, NULL, item_vanished,
                                                 pending_new(item), (GDestroyNotify)pending_free);
    item->subscription = g_dbus_connection_signal_subscribe(host.bus, name, ITEM, NULL, path, NULL,
                                                            G_DBUS_SIGNAL_FLAGS_NONE, item_signal, pending_new(item),
                                                            (GDestroyNotify)pending_free);
    refresh(item);
    return item;
}

static void item_free(gpointer data)
{
    struct item *item = data;
    g_bus_unwatch_name(item->watch);
    g_dbus_connection_signal_unsubscribe(host.bus, item->subscription);
    unlink_ipc("tray-%u.argb", item->entry.id);
    unlink_ipc("menu-%u.tsv", item->entry.id);
    if (item->props) g_variant_unref(item->props);
    if (item->entry.icon) g_bytes_unref(item->entry.icon);
    g_free(item->name);
    g_free(item->path);
    g_free(item->menu);
    g_free(item->key);
    g_free(item);
}

/* ---- XEmbed icons ---------------------------------------------------------- */

struct xembed
{
    xcb_connection_t *conn;
    xcb_screen_t *screen;
    xcb_window_t root, window;
    xcb_atom_t selection;
    GHashTable *icons; /* window: struct embedded */
    int size;
    xcb_timestamp_t last_time;
    uint8_t damage_event;
    unsigned watch;
};

enum
{
    A_XEMBED_INFO, A_XEMBED, A_NET_WM_NAME, A_UTF8_STRING, A_TRAY_OPCODE, A_TRAY_ORIENTATION, A_TRAY_VISUAL,
    A_TRAY_ICON_SIZE, A_MANAGER, A_TRAY_TIME, A_COUNT
};
static const char *const atom_names[A_COUNT] = {
    "_XEMBED_INFO", "_XEMBED", "_NET_WM_NAME", "UTF8_STRING", "_NET_SYSTEM_TRAY_OPCODE",
    "_NET_SYSTEM_TRAY_ORIENTATION", "_NET_SYSTEM_TRAY_VISUAL", "_NET_SYSTEM_TRAY_ICON_SIZE", "MANAGER",
    "_WIN4WINE_TRAY_TIME"};
static xcb_atom_t atoms[A_COUNT];

static xcb_atom_t intern(xcb_connection_t *conn, const char *name)
{
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, strlen(name), name), NULL);
    xcb_atom_t atom = reply ? reply->atom : XCB_ATOM_NONE;
    free(reply);
    return atom;
}

static void xembed_handle(struct xembed *tray, xcb_generic_event_t *event);
static void xembed_close(struct xembed *tray);

static void set_cardinal(struct xembed *tray, xcb_window_t window, xcb_atom_t atom, xcb_atom_t type, uint32_t value)
{
    xcb_change_property(tray->conn, XCB_PROP_MODE_REPLACE, window, atom, type, 32, 1, &value);
}

/* A server time: the last one seen, or a new one from a property change. */
static xcb_timestamp_t server_time(struct xembed *tray, int fresh)
{
    if (fresh || tray->last_time == XCB_CURRENT_TIME)
    {
        xcb_generic_event_t *event;
        set_cardinal(tray, tray->window, atoms[A_TRAY_TIME], XCB_ATOM_CARDINAL, 0);
        xcb_flush(tray->conn);
        while ((event = xcb_wait_for_event(tray->conn)))
        {
            xcb_property_notify_event_t *notify = (void *)event;
            if ((event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY && notify->window == tray->window)
            {
                tray->last_time = notify->time;
                free(event);
                break;
            }
            xembed_handle(tray, event);
            free(event);
            if (!tray->conn) return XCB_CURRENT_TIME;
        }
    }
    return tray->last_time;
}

static void send_xembed(struct xembed *tray, xcb_window_t window, uint32_t message, uint32_t detail, uint32_t data1,
                        uint32_t data2)
{
    xcb_client_message_event_t event = {0};
    event.response_type = XCB_CLIENT_MESSAGE;
    event.format = 32;
    event.window = window;
    event.type = atoms[A_XEMBED];
    event.data.data32[0] = server_time(tray, 0);
    event.data.data32[1] = message;
    event.data.data32[2] = detail;
    event.data.data32[3] = data1;
    event.data.data32[4] = data2;
    if (tray->conn) xcb_send_event(tray->conn, 0, window, XCB_EVENT_MASK_NO_EVENT, (const char *)&event);
}

static void embedded_info(struct xembed *tray, struct embedded *icon)
{
    xcb_get_property_reply_t *reply = xcb_get_property_reply(
        tray->conn, xcb_get_property(tray->conn, 0, icon->window, atoms[A_XEMBED_INFO], XCB_GET_PROPERTY_TYPE_ANY, 0, 2),
        NULL);
    int mapped = 1;
    /* Without the property the icon counts as mapped. */
    if (reply && reply->format == 32 && xcb_get_property_value_length(reply) >= 8)
        mapped = !!(((uint32_t *)xcb_get_property_value(reply))[1] & XEMBED_MAPPED);
    free(reply);
    if (mapped != icon->mapped)
    {
        icon->mapped = mapped;
        if (mapped) xcb_map_window(tray->conn, icon->window);
        else
        {
            xcb_unmap_window(tray->conn, icon->window);
            publish();
        }
    }
}

static char *text_property(struct xembed *tray, xcb_window_t window, xcb_atom_t atom, xcb_atom_t type)
{
    xcb_get_property_reply_t *reply =
        xcb_get_property_reply(tray->conn, xcb_get_property(tray->conn, 0, window, atom, type, 0, 4096), NULL);
    char *text = NULL;
    if (reply && reply->format == 8 && xcb_get_property_value_length(reply) > 0)
        text = g_strndup(xcb_get_property_value(reply), xcb_get_property_value_length(reply));
    free(reply);
    return text;
}

/* XEmbed has no tooltip; the window's name or class stands in. */
static void embedded_name(struct xembed *tray, struct embedded *icon)
{
    char *title = text_property(tray, icon->window, atoms[A_NET_WM_NAME], atoms[A_UTF8_STRING]), *line;
    if (!title || !*title)
    {
        g_free(title);
        title = text_property(tray, icon->window, XCB_ATOM_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY);
    }
    if (!title || !*title)
    {
        /* WM_CLASS: instance NUL class NUL */
        char *class_property = text_property(tray, icon->window, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING);
        g_free(title);
        title = NULL;
        if (class_property)
        {
            const char *second = memchr(class_property, 0, strlen(class_property) + 1);
            title = g_strdup(second ? second + 1 : "");
            g_free(class_property);
        }
    }
    line = one_line(title ? title : "");
    g_free(title);
    if (!icon->title || strcmp(line, icon->title))
    {
        g_free(icon->title);
        icon->title = line;
        publish();
    }
    else g_free(line);
}

static void embedded_capture(struct xembed *tray, struct embedded *icon)
{
    xcb_get_geometry_reply_t *geometry =
        xcb_get_geometry_reply(tray->conn, xcb_get_geometry(tray->conn, icon->window), NULL);
    xcb_get_image_reply_t *image;
    int width, height;
    const uint8_t *data;
    guchar *rgba;
    gsize length;
    if (!geometry) return;
    width = geometry->width;
    height = geometry->height;
    free(geometry);
    image = xcb_get_image_reply(tray->conn,
                                xcb_get_image(tray->conn, XCB_IMAGE_FORMAT_Z_PIXMAP, icon->window, 0, 0, width, height,
                                              0xffffffff),
                                NULL);
    if (!image) return;
    length = (gsize)width * height * 4;
    /* Only 32 bits per pixel, as on any TrueColor screen. */
    if ((gsize)xcb_get_image_data_length(image) != length)
    {
        free(image);
        return;
    }
    data = xcb_get_image_data(image);
    rgba = g_malloc0(length);
    for (gsize i = 0; i < length; i += 4)
    {
        uint8_t b = data[i], g = data[i + 1], r = data[i + 2], a = data[i + 3];
        if (icon->depth == 32)
        {
            /* Pixels of ARGB visuals are premultiplied; icons are not. */
            if (a)
            {
                rgba[i] = MIN(255, r * 255 / a);
                rgba[i + 1] = MIN(255, g * 255 / a);
                rgba[i + 2] = MIN(255, b * 255 / a);
                rgba[i + 3] = a;
            }
        }
        else
        {
            rgba[i] = r;
            rgba[i + 1] = g;
            rgba[i + 2] = b;
            rgba[i + 3] = (r == (XEMBED_BACKGROUND >> 16) && g == (XEMBED_BACKGROUND >> 8 & 255) &&
                           b == (XEMBED_BACKGROUND & 255)) ? 0 : 255;
        }
    }
    free(image);
    if (icon->pixels && icon->width == width && icon->height == height && !memcmp(icon->pixels, rgba, length))
    {
        g_free(rgba);
        return;
    }
    if (icon->image) g_object_unref(icon->image);
    g_free(icon->pixels);
    icon->pixels = rgba;
    icon->width = width;
    icon->height = height;
    icon->image = gdk_pixbuf_new_from_data(g_memdup2(rgba, length), GDK_COLORSPACE_RGB, TRUE, 8, width, height,
                                           width * 4, free_pixels, NULL);
    publish();
}

static void embedded_release(struct embedded *icon)
{
    unlink_ipc("tray-%u.argb", icon->entry.id);
    if (icon->image) g_object_unref(icon->image);
    g_free(icon->pixels);
    if (icon->entry.icon) g_bytes_unref(icon->entry.icon);
    g_free(icon->title);
    g_free(icon);
}

static void embedded_free(struct xembed *tray, struct embedded *icon, int gone)
{
    xcb_damage_destroy(tray->conn, icon->damage);
    if (!gone)
    {
        /* A window that stays alive goes back to the root for the next tray. */
        xcb_unmap_window(tray->conn, icon->window);
        xcb_reparent_window(tray->conn, icon->window, tray->root, 0, 0);
        xcb_change_save_set(tray->conn, XCB_SET_MODE_DELETE, icon->window);
    }
    xcb_destroy_window(tray->conn, icon->frame);
    embedded_release(icon);
}

/* Click the icon with the pointer where the user just clicked its XP icon.
 *
 * For the click only, the frame is put under the pointer and takes input,
 * and the X server gets a real button press and release (XTest): toolkits
 * such as GTK 3 take pointer input through XInput 2 and ignore sent events.
 * Applications place their menus beside the icon's window. */
static void embedded_click(struct xembed *tray, struct embedded *icon, int button)
{
    xcb_query_pointer_reply_t *pointer =
        xcb_query_pointer_reply(tray->conn, xcb_query_pointer(tray->conn, tray->root), NULL);
    uint32_t values[3];
    if (!pointer)
    {
        fprintf(stderr, "click on XEmbed icon failed: no pointer\n");
        return;
    }
    values[0] = (uint32_t)(pointer->root_x - tray->size / 2);
    values[1] = (uint32_t)(pointer->root_y - tray->size / 2);
    values[2] = XCB_STACK_MODE_ABOVE;
    free(pointer);
    xcb_configure_window(tray->conn, icon->frame,
                         XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_STACK_MODE, values);
    xcb_shape_mask(tray->conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, icon->frame, 0, 0, XCB_NONE);
    xcb_test_fake_input(tray->conn, XCB_BUTTON_PRESS, button, XCB_CURRENT_TIME, XCB_NONE, 0, 0, 0);
    xcb_test_fake_input(tray->conn, XCB_BUTTON_RELEASE, button, XCB_CURRENT_TIME, XCB_NONE, 0, 0, 0);
    xcb_shape_rectangles(tray->conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, icon->frame, 0,
                         0, 0, NULL);
    free(xcb_get_input_focus_reply(tray->conn, xcb_get_input_focus(tray->conn), NULL));
}

static struct embedded *embedded_new(struct xembed *tray, xcb_window_t window)
{
    struct embedded *icon = g_new0(struct embedded, 1);
    uint32_t values[2], mask;
    xcb_get_geometry_reply_t *geometry;
    xcb_generic_error_t *error = NULL;
    int size = tray->size;
    icon->window = window;
    icon->mapped = -1;
    icon->frame = xcb_generate_id(tray->conn);
    values[0] = XEMBED_BACKGROUND;
    values[1] = 1;
    xcb_create_window(tray->conn, XCB_COPY_FROM_PARENT, icon->frame, tray->root, -size, -size, size, size, 0,
                      XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT,
                      XCB_CW_BACK_PIXEL | XCB_CW_OVERRIDE_REDIRECT, values);
    xcb_shape_rectangles(tray->conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, XCB_CLIP_ORDERING_UNSORTED, icon->frame, 0,
                         0, 0, NULL);
    xcb_composite_redirect_window(tray->conn, icon->frame, XCB_COMPOSITE_REDIRECT_MANUAL);
    mask = XCB_EVENT_MASK_STRUCTURE_NOTIFY | XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(tray->conn, window, XCB_CW_EVENT_MASK, &mask);
    xcb_change_save_set(tray->conn, XCB_SET_MODE_INSERT, window);
    xcb_reparent_window(tray->conn, window, icon->frame, 0, 0);
    {
        uint32_t config[5] = {0, 0, (uint32_t)size, (uint32_t)size, 0};
        xcb_configure_window(tray->conn, window,
                             XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH |
                                 XCB_CONFIG_WINDOW_HEIGHT | XCB_CONFIG_WINDOW_BORDER_WIDTH,
                             config);
    }
    geometry = xcb_get_geometry_reply(tray->conn, xcb_get_geometry(tray->conn, window), &error);
    if (!geometry)
    {
        fprintf(stderr, "XEmbed icon 0x%x could not be embedded: X error %d\n", window, error ? error->error_code : 0);
        free(error);
        xcb_destroy_window(tray->conn, icon->frame);
        g_free(icon);
        return NULL;
    }
    icon->depth = geometry->depth;
    free(geometry);
    icon->damage = xcb_generate_id(tray->conn);
    xcb_damage_create(tray->conn, icon->damage, window, XCB_DAMAGE_REPORT_LEVEL_NON_EMPTY);
    send_xembed(tray, window, XEMBED_EMBEDDED_NOTIFY, 0, icon->frame, 0);
    if (!tray->conn)
    {
        g_free(icon);
        return NULL;
    }
    xcb_map_window(tray->conn, icon->frame);
    icon->title = g_strdup("");
    embedded_info(tray, icon);
    embedded_name(tray, icon);
    return icon;
}

static void dock(struct xembed *tray, xcb_window_t window)
{
    struct embedded *icon;
    if (g_hash_table_contains(tray->icons, GUINT_TO_POINTER(window)) ||
        g_hash_table_size(host.items) + g_hash_table_size(tray->icons) >= MAX_ITEMS)
        return;
    icon = embedded_new(tray, window);
    if (!icon || !tray->conn) return;
    icon->entry.id = next_id();
    icon->entry.embedded = 1;
    g_hash_table_insert(tray->icons, GUINT_TO_POINTER(window), icon);
    free(xcb_get_input_focus_reply(tray->conn, xcb_get_input_focus(tray->conn), NULL));
    publish();
}

static void undock(struct xembed *tray, xcb_window_t window, int gone)
{
    struct embedded *icon = g_hash_table_lookup(tray->icons, GUINT_TO_POINTER(window));
    if (!icon) return;
    g_hash_table_remove(tray->icons, GUINT_TO_POINTER(window));
    embedded_free(tray, icon, gone);
    xcb_flush(tray->conn);
    publish();
}

static void xembed_handle(struct xembed *tray, xcb_generic_event_t *event)
{
    uint8_t type = event->response_type & 0x7f;
    struct embedded *icon;
    if (!type) return; /* an error: ignored, as the Python host did */
    if (type == XCB_PROPERTY_NOTIFY || type == XCB_SELECTION_CLEAR)
    {
        xcb_timestamp_t time = type == XCB_PROPERTY_NOTIFY ? ((xcb_property_notify_event_t *)event)->time
                                                           : ((xcb_selection_clear_event_t *)event)->time;
        if (time) tray->last_time = time;
    }
    if (type == XCB_CLIENT_MESSAGE)
    {
        xcb_client_message_event_t *message = (void *)event;
        if (message->window == tray->window && message->type == atoms[A_TRAY_OPCODE] && message->format == 32 &&
            message->data.data32[1] == SYSTEM_TRAY_REQUEST_DOCK)
            dock(tray, message->data.data32[2]);
    }
    else if (type == tray->damage_event)
    {
        xcb_damage_notify_event_t *notify = (void *)event;
        if (notify->timestamp) tray->last_time = notify->timestamp;
        if ((icon = g_hash_table_lookup(tray->icons, GUINT_TO_POINTER(notify->drawable))))
        {
            xcb_damage_subtract(tray->conn, icon->damage, XCB_NONE, XCB_NONE);
            embedded_capture(tray, icon);
        }
    }
    else if (type == XCB_PROPERTY_NOTIFY)
    {
        xcb_property_notify_event_t *notify = (void *)event;
        if ((icon = g_hash_table_lookup(tray->icons, GUINT_TO_POINTER(notify->window))))
        {
            if (notify->atom == atoms[A_XEMBED_INFO]) embedded_info(tray, icon);
            else if (notify->atom == atoms[A_NET_WM_NAME] || notify->atom == XCB_ATOM_WM_NAME)
                embedded_name(tray, icon);
        }
    }
    else if (type == XCB_DESTROY_NOTIFY)
        undock(tray, ((xcb_destroy_notify_event_t *)event)->window, 1);
    else if (type == XCB_REPARENT_NOTIFY)
    {
        xcb_reparent_notify_event_t *notify = (void *)event;
        icon = g_hash_table_lookup(tray->icons, GUINT_TO_POINTER(notify->window));
        if (icon && notify->parent != icon->frame) undock(tray, notify->window, 1);
    }
    else if (type == XCB_SELECTION_CLEAR && ((xcb_selection_clear_event_t *)event)->owner == tray->window)
    {
        fprintf(stderr, "another X system tray took over\n");
        xembed_close(tray);
    }
}

static gboolean xembed_events(gpointer data)
{
    struct xembed *tray = data;
    xcb_generic_event_t *event;
    if (!tray->conn) return G_SOURCE_REMOVE;
    while (tray->conn && (event = xcb_poll_for_event(tray->conn)))
    {
        xembed_handle(tray, event);
        free(event);
    }
    if (tray->conn && xcb_connection_has_error(tray->conn))
    {
        GHashTableIter iter;
        gpointer value;
        fprintf(stderr, "X connection closed; XEmbed icons stop\n");
        g_hash_table_iter_init(&iter, tray->icons);
        while (g_hash_table_iter_next(&iter, NULL, &value)) embedded_release(value);
        g_hash_table_remove_all(tray->icons);
        xcb_disconnect(tray->conn);
        tray->conn = NULL;
        publish();
    }
    if (tray->conn) xcb_flush(tray->conn);
    if (!tray->conn)
    {
        tray->watch = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static gboolean xembed_fd(int fd, GIOCondition condition, gpointer data)
{
    (void)fd, (void)condition;
    return xembed_events(data);
}

/* Handle events that replies to our own requests left in the queue. */
static gboolean drain_once(gpointer data)
{
    xembed_events(data);
    return G_SOURCE_REMOVE;
}

static void xembed_drain(struct xembed *tray)
{
    if (tray->conn) g_idle_add(drain_once, tray);
}

static xcb_visualid_t argb_visual(xcb_screen_t *screen)
{
    for (xcb_depth_iterator_t depth = xcb_screen_allowed_depths_iterator(screen); depth.rem; xcb_depth_next(&depth))
        if (depth.data->depth == 32)
            for (xcb_visualtype_iterator_t visual = xcb_depth_visuals_iterator(depth.data); visual.rem;
                 xcb_visualtype_next(&visual))
                if (visual.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR) return visual.data->visual_id;
    return 0;
}

static int has_extension(xcb_connection_t *conn, xcb_extension_t *extension, const char *name)
{
    const xcb_query_extension_reply_t *reply = xcb_get_extension_data(conn, extension);
    if (reply && reply->present) return 1;
    fprintf(stderr, "no %s extension; XEmbed icons are not shown\n", name);
    return 0;
}

/* The X system tray (_NET_SYSTEM_TRAY_Sn), taken only when no other tray runs. */
static struct xembed *xembed_new(void)
{
    struct xembed *tray;
    int screen_number;
    xcb_connection_t *conn = xcb_connect(NULL, &screen_number);
    xcb_screen_iterator_t screens;
    xcb_get_selection_owner_reply_t *owner;
    char name[40];
    uint32_t values[2];
    xcb_timestamp_t stamp;
    xcb_visualid_t visual;
    if (xcb_connection_has_error(conn))
    {
        fprintf(stderr, "no X system tray: cannot open the display\n");
        xcb_disconnect(conn);
        return NULL;
    }
    tray = g_new0(struct xembed, 1);
    tray->conn = conn;
    screens = xcb_setup_roots_iterator(xcb_get_setup(conn));
    for (int i = 0; i < screen_number && screens.rem; i++) xcb_screen_next(&screens);
    tray->screen = screens.data;
    tray->root = tray->screen->root;
    for (int i = 0; i < A_COUNT; i++) atoms[i] = intern(conn, atom_names[i]);
    snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", screen_number);
    tray->selection = intern(conn, name);
    tray->icons = g_hash_table_new(g_direct_hash, g_direct_equal);
    tray->size = icon_size();
    owner = xcb_get_selection_owner_reply(conn, xcb_get_selection_owner(conn, tray->selection), NULL);
    if (owner && owner->owner != XCB_NONE)
    {
        fprintf(stderr, "another X system tray runs; XEmbed icons stay with it\n");
        free(owner);
        goto unused;
    }
    free(owner);
    if (!has_extension(conn, &xcb_composite_id, "Composite") || !has_extension(conn, &xcb_damage_id, "DAMAGE") ||
        !has_extension(conn, &xcb_shape_id, "SHAPE") || !has_extension(conn, &xcb_test_id, "XTEST"))
        goto unused;
    free(xcb_composite_query_version_reply(conn, xcb_composite_query_version(conn, 0, 4), NULL));
    free(xcb_damage_query_version_reply(conn, xcb_damage_query_version(conn, 1, 1), NULL));
    tray->damage_event = xcb_get_extension_data(conn, &xcb_damage_id)->first_event + XCB_DAMAGE_NOTIFY;
    tray->window = xcb_generate_id(conn);
    values[0] = 1;
    values[1] = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(conn, XCB_COPY_FROM_PARENT, tray->window, tray->root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK,
                      values);
    set_cardinal(tray, tray->window, atoms[A_TRAY_ORIENTATION], XCB_ATOM_CARDINAL, 0);
    if ((visual = argb_visual(tray->screen)))
        set_cardinal(tray, tray->window, atoms[A_TRAY_VISUAL], XCB_ATOM_VISUALID, visual);
    set_cardinal(tray, tray->window, atoms[A_TRAY_ICON_SIZE], XCB_ATOM_CARDINAL, tray->size);
    stamp = server_time(tray, 1);
    if (!tray->conn) goto gone;
    xcb_set_selection_owner(conn, tray->window, tray->selection, stamp);
    owner = xcb_get_selection_owner_reply(conn, xcb_get_selection_owner(conn, tray->selection), NULL);
    if (!owner || owner->owner != tray->window)
    {
        fprintf(stderr, "could not take the X system tray\n");
        free(owner);
        goto unused;
    }
    free(owner);
    {
        xcb_client_message_event_t event = {0};
        event.response_type = XCB_CLIENT_MESSAGE;
        event.format = 32;
        event.window = tray->root;
        event.type = atoms[A_MANAGER];
        event.data.data32[0] = stamp;
        event.data.data32[1] = tray->selection;
        event.data.data32[2] = tray->window;
        xcb_send_event(conn, 0, tray->root, XCB_EVENT_MASK_STRUCTURE_NOTIFY, (const char *)&event);
    }
    xcb_flush(conn);
    tray->watch = g_unix_fd_add(xcb_get_file_descriptor(conn), G_IO_IN | G_IO_HUP | G_IO_ERR | G_IO_NVAL,
                                xembed_fd, tray);
    xembed_drain(tray);
    return tray;
unused:
    xcb_disconnect(conn);
    tray->conn = NULL;
gone:
    g_hash_table_destroy(tray->icons);
    g_free(tray);
    return NULL;
}

static void xembed_resize(struct xembed *tray, int size)
{
    GHashTableIter iter;
    gpointer value;
    uint32_t sides[2] = {(uint32_t)size, (uint32_t)size};
    if (!tray->conn || size == tray->size) return;
    tray->size = size;
    set_cardinal(tray, tray->window, atoms[A_TRAY_ICON_SIZE], XCB_ATOM_CARDINAL, size);
    g_hash_table_iter_init(&iter, tray->icons);
    while (g_hash_table_iter_next(&iter, NULL, &value))
    {
        struct embedded *icon = value;
        xcb_configure_window(tray->conn, icon->frame, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, sides);
        xcb_configure_window(tray->conn, icon->window, XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, sides);
    }
    xcb_flush(tray->conn);
}

static void xembed_close(struct xembed *tray)
{
    GList *windows;
    if (!tray->conn) return;
    windows = g_hash_table_get_keys(tray->icons);
    for (GList *l = windows; l; l = l->next) undock(tray, GPOINTER_TO_UINT(l->data), 0);
    g_list_free(windows);
    xcb_flush(tray->conn);
    xcb_disconnect(tray->conn);
    tray->conn = NULL;
}

/* ---- The host ----------------------------------------------------------- */

static gint compare_entries(gconstpointer a, gconstpointer b)
{
    const struct entry *x = *(struct entry *const *)a, *y = *(struct entry *const *)b;
    return x->id < y->id ? -1 : x->id > y->id;
}

/* Every item, StatusNotifierItem or XEmbed icon, in the order of their IDs. */
static GPtrArray *shown(void)
{
    GPtrArray *entries = g_ptr_array_new();
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, host.items);
    while (g_hash_table_iter_next(&iter, NULL, &value)) g_ptr_array_add(entries, value);
    if (host.xembed && host.xembed->conn)
    {
        g_hash_table_iter_init(&iter, host.xembed->icons);
        while (g_hash_table_iter_next(&iter, NULL, &value)) g_ptr_array_add(entries, value);
    }
    g_ptr_array_sort(entries, compare_entries);
    return entries;
}

static unsigned next_id(void)
{
    GPtrArray *entries = shown();
    for (;;)
    {
        int used = 0;
        host.ids = host.ids % 0xffff + 1;
        for (guint i = 0; i < entries->len && !used; i++) used = ((struct entry *)entries->pdata[i])->id == host.ids;
        if (!used) break;
    }
    g_ptr_array_free(entries, TRUE);
    return host.ids;
}

static const char *entry_status(struct entry *entry)
{
    if (entry->embedded)
    {
        struct embedded *icon = (struct embedded *)entry;
        return icon->mapped == 1 && icon->image ? "A" : "";
    }
    return item_status((struct item *)entry);
}

static GBytes *entry_icon(struct entry *entry, int size)
{
    GdkPixbuf *pixbuf;
    GBytes *bytes;
    if (entry->embedded)
    {
        struct embedded *icon = (struct embedded *)entry;
        return icon->image ? pixbuf_bytes(icon->image, size) : NULL;
    }
    if (!(pixbuf = item_pixbuf((struct item *)entry, size))) return NULL;
    bytes = pixbuf_bytes(pixbuf, size);
    g_object_unref(pixbuf);
    return bytes;
}

static void publish_ids(void)
{
    GPtrArray *entries = shown();
    GString *text = g_string_new(NULL);
    GBytes *bytes;
    for (guint i = 0; i < entries->len; i++)
    {
        struct item *item;
        char *id, *icon;
        if (((struct entry *)entries->pdata[i])->embedded) continue;
        item = entries->pdata[i];
        id = one_line(prop_string(item, "Id", ""));
        icon = one_line(prop_string(item, "IconName", ""));
        g_string_append_printf(text, "%u\t%u\t%s\t%s\n", item->entry.id, item->pid, id, icon);
        g_free(id);
        g_free(icon);
    }
    g_ptr_array_free(entries, TRUE);
    bytes = g_string_free_to_bytes(text);
    if (!host.ids_tsv || !g_bytes_equal(bytes, host.ids_tsv))
    {
        write_atomic("tray-ids.tsv", g_bytes_get_data(bytes, NULL), g_bytes_get_size(bytes));
        if (host.ids_tsv) g_bytes_unref(host.ids_tsv);
        host.ids_tsv = bytes;
    }
    else g_bytes_unref(bytes);
}

static void publish(void)
{
    int size = icon_size();
    GPtrArray *entries = shown();
    GString *text = g_string_new(NULL);
    GBytes *tsv;
    for (guint i = 0; i < entries->len; i++)
    {
        struct entry *entry = entries->pdata[i];
        const char *status = entry_status(entry);
        GBytes *icon;
        char *tooltip;
        if (!*status) continue;
        icon = entry_icon(entry, size);
        if (icon && (!entry->icon || !g_bytes_equal(icon, entry->icon)))
        {
            char name[32];
            snprintf(name, sizeof(name), "tray-%u.argb", entry->id);
            write_atomic(name, g_bytes_get_data(icon, NULL), g_bytes_get_size(icon));
        }
        if (entry->icon) g_bytes_unref(entry->icon);
        entry->icon = icon;
        tooltip = entry->embedded ? g_strdup(((struct embedded *)entry)->title) : item_tooltip((struct item *)entry);
        g_string_append_printf(text, "%u\t%s\t%s\n", entry->id, status, tooltip);
        g_free(tooltip);
    }
    g_ptr_array_free(entries, TRUE);
    tsv = g_string_free_to_bytes(text);
    if (!host.tsv || !g_bytes_equal(tsv, host.tsv))
    {
        write_atomic("tray.tsv", g_bytes_get_data(tsv, NULL), g_bytes_get_size(tsv));
        if (host.tsv) g_bytes_unref(host.tsv);
        host.tsv = tsv;
    }
    else g_bytes_unref(tsv);
    publish_ids();
}

static void emit(const char *signal_name, GVariant *parameters)
{
    g_dbus_connection_emit_signal(host.bus, NULL, "/StatusNotifierWatcher", WATCHER, signal_name, parameters, NULL);
}

static void remove_item(const char *key)
{
    char *copy = g_strdup(key);
    if (g_hash_table_remove(host.items, copy))
    {
        emit("StatusNotifierItemUnregistered", g_variant_new("(s)", copy));
        publish();
    }
    g_free(copy);
}

static void method_call(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                        const char *method, GVariant *parameters, GDBusMethodInvocation *invocation, gpointer data)
{
    (void)bus, (void)path, (void)interface, (void)data;
    if (!strcmp(method, "RegisterStatusNotifierItem"))
    {
        const char *service;
        const char *name, *object;
        char *key;
        g_variant_get(parameters, "(&s)", &service);
        /* Some items pass their object path and are named by the sender. */
        if (service[0] == '/')
        {
            name = sender;
            object = service;
        }
        else
        {
            name = service;
            object = "/StatusNotifierItem";
        }
        key = g_strconcat(name, object, NULL);
        if (!g_hash_table_contains(host.items, key) && g_hash_table_size(host.items) < MAX_ITEMS)
        {
            item_new(key, name, object);
            emit("StatusNotifierItemRegistered", g_variant_new("(s)", key));
        }
        g_free(key);
    }
    g_dbus_method_invocation_return_value(invocation, NULL);
}

static GVariant *get_property(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                              const char *name, GError **error, gpointer data)
{
    (void)bus, (void)sender, (void)path, (void)interface, (void)error, (void)data;
    if (!strcmp(name, "RegisteredStatusNotifierItems"))
    {
        GVariantBuilder builder;
        GHashTableIter iter;
        gpointer key;
        g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
        g_hash_table_iter_init(&iter, host.items);
        while (g_hash_table_iter_next(&iter, &key, NULL)) g_variant_builder_add(&builder, "s", key);
        return g_variant_builder_end(&builder);
    }
    if (!strcmp(name, "IsStatusNotifierHostRegistered")) return g_variant_new_boolean(TRUE);
    return g_variant_new_int32(0);
}

/* ---- A stale tray host ----------------------------------------------------- */

/* A tray process left by a session that ended (or was killed) keeps the
 * watcher name, so the new session's tray would exit and every icon would go
 * to its dead IPC directory. If the owner is our own tray and no proxy or
 * supervisor uses its directory any more, end it, wait for the name, and
 * register the items it listed before it goes. Another desktop's watcher, or
 * another win4wine session that is still running, keeps the name. */

static char *proc_link(pid_t pid, const char *name)
{
    char path[64], target[PATH_MAX];
    ssize_t length;
    snprintf(path, sizeof(path), "/proc/%d/%s", (int)pid, name);
    length = readlink(path, target, sizeof(target) - 1);
    if (length < 0) return NULL;
    target[length] = 0;
    return g_strdup(target);
}

static void strip_deleted(char *path)
{
    size_t length = strlen(path), deleted = strlen(" (deleted)");
    if (length > deleted && !strcmp(path + length - deleted, " (deleted)")) path[length - deleted] = 0;
}

static char *process_ipc(pid_t pid)
{
    char path[64], buffer[4096];
    ssize_t length;
    int fd;
    snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    length = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    if (length <= 0) return NULL;
    buffer[length] = 0;
    {
        char *argv[64];
        int count = 0;
        for (char *p = buffer; p < buffer + length && count < (int)G_N_ELEMENTS(argv); p += strlen(p) + 1)
            argv[count++] = p;
        for (int i = 1; i < count; i++)
        {
            if (!strcmp(argv[i], "--ipc") && i + 1 < count) return g_strdup(argv[i + 1]);
            if (!strncmp(argv[i], "--ipc=", 6)) return g_strdup(argv[i] + 6);
        }
    }
    return NULL;
}

/* Whether the proxy of that session still holds proxy.lock (a POSIX lock
 * under wineserver's lock file). */
static gboolean proxy_running(const char *ipc)
{
    char *path = g_build_filename(ipc, "proxy.lock", NULL);
    struct flock lock = {0};
    gboolean running = FALSE;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd >= 0)
    {
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        if (fcntl(fd, F_GETLK, &lock) == 0 && lock.l_type != F_UNLCK) running = TRUE;
        close(fd);
    }
    g_free(path);
    return running;
}

/* The supervisor of a session that is still starting (its proxy is not yet
 * there) writes this. */
static gboolean supervisor_alive(const char *ipc)
{
    char *path = g_build_filename(ipc, "supervisor.pid", NULL), *text = NULL;
    gboolean alive = FALSE;
    if (g_file_get_contents(path, &text, NULL, NULL))
    {
        char *end;
        long pid = strtol(text, &end, 10);
        if (end != text && pid > 0 && pid <= INT_MAX && (kill((pid_t)pid, 0) == 0 || errno == EPERM))
            alive = TRUE;
    }
    g_free(text);
    g_free(path);
    return alive;
}

static GPtrArray *registered_items(void)
{
    GPtrArray *items = g_ptr_array_new_with_free_func(g_free);
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(host.bus, WATCHER, "/StatusNotifierWatcher",
                                                  "org.freedesktop.DBus.Properties", "Get",
                                                  g_variant_new("(ss)", WATCHER, "RegisteredStatusNotifierItems"),
                                                  G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 1000, NULL,
                                                  &error);
    if (reply)
    {
        GVariant *value = g_variant_get_child_value(reply, 0), *array = g_variant_get_variant(value);
        if (array && g_variant_is_of_type(array, G_VARIANT_TYPE("as")))
        {
            gsize n = g_variant_n_children(array);
            for (gsize i = 0; i < n; i++)
            {
                GVariant *child = g_variant_get_child_value(array, i);
                const char *key = g_variant_get_string(child, NULL);
                if (key && strchr(key, '/')) g_ptr_array_add(items, g_strdup(key));
                g_variant_unref(child);
            }
        }
        if (array) g_variant_unref(array);
        g_variant_unref(value);
        g_variant_unref(reply);
    }
    else
    {
        if (error)
        {
            fprintf(stderr, "registered items of the previous host: %s\n", error->message);
            g_error_free(error);
        }
    }
    return items;
}

typedef enum
{
    HOST_NONE,
    HOST_OTHER,
    HOST_ACTIVE,
    HOST_STALE
} host_state;

static host_state previous_host(GPtrArray **harvested, pid_t *owner, char **owner_ipc)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(host.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                                                  g_variant_new("(s)", WATCHER), G_VARIANT_TYPE("(u)"),
                                                  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    guint32 pid;
    char *exe, *self, *ipc;
    *owner = 0;
    *owner_ipc = NULL;
    if (!reply)
    {
        if (error) g_error_free(error);
        return HOST_NONE;
    }
    g_variant_get(reply, "(u)", &pid);
    g_variant_unref(reply);
    if (!pid) return HOST_OTHER;
    if (!(exe = proc_link((pid_t)pid, "exe"))) return HOST_OTHER;
    if (!(self = proc_link(getpid(), "exe")))
    {
        g_free(exe);
        return HOST_OTHER;
    }
    strip_deleted(exe);
    strip_deleted(self);
    if (strcmp(exe, self))
    {
        fprintf(stderr, "another StatusNotifierWatcher (%s) owns the name; exiting\n", exe);
        g_free(exe);
        g_free(self);
        return HOST_OTHER;
    }
    g_free(exe);
    g_free(self);
    if (!(ipc = process_ipc((pid_t)pid))) return HOST_OTHER;
    if (proxy_running(ipc) || supervisor_alive(ipc))
    {
        fprintf(stderr, "another StatusNotifierWatcher (this login's tray host %d) owns the name; exiting\n",
                (int)pid);
        g_free(ipc);
        return HOST_ACTIVE;
    }
    fprintf(stderr, "taking over the stale tray host %d (%s)\n", (int)pid, ipc);
    *owner = (pid_t)pid;
    *owner_ipc = ipc;
    *harvested = registered_items();
    return HOST_STALE;
}

static void harvest(void)
{
    if (!host.harvested) return;
    for (guint i = 0; i < host.harvested->len; i++)
    {
        const char *key = host.harvested->pdata[i];
        const char *slash = strchr(key, '/');
        if (slash && slash != key)
        {
            char *service = g_strndup(key, slash - key);
            if (!g_hash_table_contains(host.items, key)) item_new(key, service, slash);
            g_free(service);
        }
    }
    g_ptr_array_free(host.harvested, TRUE);
    host.harvested = NULL;
}

static void acquired(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)bus, (void)name, (void)data;
    host.taking_over = 0;
    host.stale_pid = 0;
    g_free(host.stale_ipc);
    host.stale_ipc = NULL;
    emit("StatusNotifierHostRegistered", NULL);
    if (getenv("DISPLAY") && *getenv("DISPLAY") && !host.xembed) host.xembed = xembed_new();
    harvest();
    publish();
}

static void lost(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)bus, (void)name, (void)data;
    if (host.taking_over)
    {
        /* Queued behind the stale host until SIGTERM ends it; g_bus_own_name
         * calls the lost handler for a queued request too. */
        fprintf(stderr, "waiting for the stale tray host to release the name\n");
        return;
    }
    /* Another watcher (a desktop's own tray) already serves this login. */
    fprintf(stderr, "another StatusNotifierWatcher owns the name; exiting\n");
    g_main_loop_quit(host.loop);
}

static gboolean stop_waiting(gpointer data)
{
    (void)data;
    if (host.taking_over)
    {
        fprintf(stderr, "could not take over the stale tray host's name; exiting\n");
        g_main_loop_quit(host.loop);
    }
    return G_SOURCE_REMOVE;
}

static gboolean kill_stale(gpointer data)
{
    (void)data;
    if (host.taking_over && host.stale_pid > 0)
    {
        char *ipc = process_ipc(host.stale_pid);
        /* The PID may have been reused while the name was being released. */
        if (ipc && host.stale_ipc && !strcmp(ipc, host.stale_ipc))
        {
            fprintf(stderr, "the stale tray host %d did not stop; killing it\n", (int)host.stale_pid);
            kill(host.stale_pid, SIGKILL);
        }
        g_free(ipc);
        host.stale_pid = 0;
        g_timeout_add(2000, stop_waiting, NULL);
    }
    return G_SOURCE_REMOVE;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int parse_int(const char *word, int *value)
{
    char *end;
    long number;
    errno = 0;
    number = strtol(word, &end, 10);
    if (end == word || *end || errno || number < INT_MIN || number > INT_MAX) return 0;
    *value = (int)number;
    return 1;
}

static void commands(void)
{
    char *size_path = ipc_path("tray-size");
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    DIR *dir;
    struct dirent *entry;
    if (g_file_test(size_path, G_FILE_TEST_EXISTS) && host.size != icon_size())
    {
        GPtrArray *entries;
        host.size = icon_size();
        if (host.xembed) xembed_resize(host.xembed, host.size);
        entries = shown();
        for (guint i = 0; i < entries->len; i++)
        {
            struct entry *e = entries->pdata[i];
            if (e->icon) g_bytes_unref(e->icon);
            e->icon = NULL;
        }
        g_ptr_array_free(entries, TRUE);
        publish();
    }
    g_free(size_path);
    if ((dir = opendir(host.ipc)))
    {
        while ((entry = readdir(dir)))
            if (g_str_has_suffix(entry->d_name, ".tray")) g_ptr_array_add(names, g_strdup(entry->d_name));
        closedir(dir);
    }
    qsort(names->pdata, names->len, sizeof(char *), compare_names);
    for (guint n = 0; n < names->len; n++)
    {
        char *path = ipc_path(names->pdata[n]), *text = NULL, **words;
        int count, ident, args[2], ok = 1;
        struct entry *found = NULL;
        GPtrArray *entries;
        if (!g_file_get_contents(path, &text, NULL, NULL) || unlink(path))
        {
            g_free(text);
            g_free(path);
            continue;
        }
        g_free(path);
        words = g_strsplit_set(g_strstrip(text), " \t\n\r\f\v", -1);
        /* split(): runs of whitespace separate words */
        {
            int j = 0;
            for (int i = 0; words[i]; i++)
                if (*words[i]) words[j++] = words[i];
                else g_free(words[i]);
            words[j] = NULL;
            count = j;
        }
        g_free(text);
        if (count < 2 || !parse_int(words[1], &ident)) ok = 0;
        for (int i = 2; ok && i < count; i++)
            if (i < 4 ? !parse_int(words[i], &args[i - 2]) : !parse_int(words[i], &(int){0})) ok = 0;
        if (ok)
        {
            entries = shown();
            for (guint i = 0; i < entries->len && !found; i++)
                if (((struct entry *)entries->pdata[i])->id == (unsigned)ident) found = entries->pdata[i];
            g_ptr_array_free(entries, TRUE);
        }
        if (found && count == 4)
        {
            const char *op = words[0];
            if (found->embedded)
            {
                struct embedded *icon = (struct embedded *)found;
                if (!strcmp(op, "activate")) embedded_click(host.xembed, icon, 1);
                else if (!strcmp(op, "secondary")) embedded_click(host.xembed, icon, 2);
                else if (!strcmp(op, "context")) embedded_click(host.xembed, icon, 3);
            }
            else
            {
                struct item *item = (struct item *)found;
                if (!strcmp(op, "activate")) item_activate(item, args[0], args[1]);
                else if (!strcmp(op, "secondary"))
                    item_call(item, "SecondaryActivate", g_variant_new("(ii)", args[0], args[1]));
                else if (!strcmp(op, "context")) item_context(item, args[0], args[1]);
                else if (!strcmp(op, "event")) item_event(item, args[0], args[1]);
            }
        }
        g_strfreev(words);
    }
    g_ptr_array_free(names, TRUE);
    if (host.xembed && host.xembed->conn) xembed_drain(host.xembed);
}

/* The WM and the proxy write their own files here all the time (geometry.tsv
 * in each step of a window drag); a GIO monitor woke for each of their
 * creations, writes and renames. The proxy renames the tray's files into
 * place, so only renames are seen. */
static gboolean changed(int fd, GIOCondition condition, gpointer data)
{
    char buffer[16384] __attribute__((aligned(__alignof__(struct inotify_event))));
    ssize_t length;
    int wanted = 0;
    (void)condition, (void)data;
    while ((length = read(fd, buffer, sizeof(buffer))) > 0)
        for (char *p = buffer; p < buffer + length;)
        {
            struct inotify_event *event = (void *)p;
            if (event->len && (g_str_has_suffix(event->name, ".tray") || !strcmp(event->name, "tray-size")))
                wanted = 1;
            p += sizeof(*event) + event->len;
        }
    if (wanted) commands();
    return G_SOURCE_CONTINUE;
}

static gboolean stop(gpointer data)
{
    (void)data;
    g_main_loop_quit(host.loop);
    return G_SOURCE_REMOVE;
}

/* A session that ended without stopping its tray must not keep the watcher
 * forever. The proxy's lock and the supervisor's PID say whether this tray's
 * session still exists; the first half minute covers the startup before the
 * proxy is there. */
static gboolean session_still_there(gpointer data)
{
    (void)data;
    static gint64 started;
    if (!started) started = g_get_monotonic_time();
    if (g_get_monotonic_time() - started > 30 * G_USEC_PER_SEC &&
        !proxy_running(host.ipc) && !supervisor_alive(host.ipc))
    {
        fprintf(stderr, "the session's proxy and supervisor are gone; exiting\n");
        g_main_loop_quit(host.loop);
    }
    return G_SOURCE_CONTINUE;
}

static void add_theme_dir(const char *data_dir)
{
    const char *subdirs[2] = {"icons", "pixmaps"};
    for (int i = 0; i < 2; i++)
    {
        char *path = g_build_filename(data_dir, subdirs[i], NULL);
        if (g_file_test(path, G_FILE_TEST_IS_DIR)) g_ptr_array_add(host.theme_dirs, path);
        else g_free(path);
    }
}

int main(int argc, char **argv)
{
    static const GDBusInterfaceVTable vtable = {method_call, get_property, NULL, {0}};
    GError *error = NULL;
    GDBusNodeInfo *node;
    char *host_name, *tsv;
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--ipc") && i + 1 < argc) host.ipc = argv[++i];
        else if (!strncmp(argv[i], "--ipc=", 6)) host.ipc = argv[i] + 6;
        else
        {
            fprintf(stderr, "usage: %s --ipc DIRECTORY\n", argv[0]);
            return 2;
        }
    }
    if (!host.ipc)
    {
        fprintf(stderr, "usage: %s --ipc DIRECTORY\n", argv[0]);
        return 2;
    }
    host.items = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, item_free);
    if (!(host.bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error)))
    {
        fprintf(stderr, "no session bus: %s\n", error->message);
        return 1;
    }
    host.loop = g_main_loop_new(NULL, FALSE);
    if ((host.changes = inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) < 0 ||
        inotify_add_watch(host.changes, host.ipc, IN_MOVED_TO) < 0)
    {
        perror(host.ipc);
        return 1;
    }
    g_unix_fd_add(host.changes, G_IO_IN, changed, NULL);
    node = g_dbus_node_info_new_for_xml(WATCHER_XML, NULL);
    if (!g_dbus_connection_register_object(host.bus, "/StatusNotifierWatcher", node->interfaces[0], &vtable, NULL, NULL,
                                           &error))
    {
        fprintf(stderr, "%s\n", error->message);
        return 1;
    }
    {
        GPtrArray *harvested = NULL;
        pid_t stale = 0;
        char *stale_ipc = NULL;
        host_state previous = previous_host(&harvested, &stale, &stale_ipc);
        GBusNameOwnerFlags flags = G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE;
        if (previous == HOST_OTHER || previous == HOST_ACTIVE)
        {
            if (harvested) g_ptr_array_free(harvested, TRUE);
            g_free(stale_ipc);
            return 0;
        }
        if (previous == HOST_STALE)
        {
            /* The current owner may not allow replacement (it predates
             * ALLOW_REPLACEMENT): end it, then queue for the name it releases.
             * The old host handles SIGTERM; a version that did not would be
             * ended by the signal's default action. */
            fprintf(stderr, "stopping the stale tray host %d\n", (int)stale);
            host.taking_over = 1;
            host.stale_pid = stale;
            host.stale_ipc = stale_ipc;
            if (stale > 0)
            {
                kill(stale, SIGTERM);
                g_timeout_add(3000, kill_stale, NULL);
            }
            g_timeout_add(6000, stop_waiting, NULL);
            /* Queue for the name, but do not make this host replaceable. */
            flags = G_BUS_NAME_OWNER_FLAGS_NONE;
        }
        else g_free(stale_ipc);
        host.harvested = harvested;
        g_bus_own_name_on_connection(host.bus, WATCHER, flags, acquired, lost, NULL, NULL);
    }
    host_name = g_strdup_printf("org.kde.StatusNotifierHost-%d", (int)getpid());
    g_bus_own_name_on_connection(host.bus, host_name, G_BUS_NAME_OWNER_FLAGS_NONE, NULL, NULL, NULL, NULL);
    g_free(host_name);
    /* Every theme below the icon directories is searched; the names of tray
     * icons rarely collide between themes. */
    host.theme_dirs = g_ptr_array_new_with_free_func(g_free);
    add_theme_dir(g_get_user_data_dir());
    for (const char *const *dir = g_get_system_data_dirs(); *dir; dir++) add_theme_dir(*dir);
    g_unix_signal_add(SIGTERM, stop, NULL);
    g_unix_signal_add(SIGINT, stop, NULL);
    g_unix_signal_add(SIGHUP, stop, NULL);
    g_timeout_add_seconds(5, session_still_there, NULL);
    commands();
    g_main_loop_run(host.loop);
    if (host.xembed) xembed_close(host.xembed);
    tsv = ipc_path("tray.tsv");
    unlink(tsv);
    g_free(tsv);
    tsv = ipc_path("tray-ids.tsv");
    unlink(tsv);
    g_free(tsv);
    g_dbus_node_info_unref(node);
    return 0;
}
