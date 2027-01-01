/* Linux applications' notifications (libnotify) in the Windows shell.
 *
 * Owns org.freedesktop.Notifications on the session bus, so a Linux program's
 * notification reaches the shell's own notification area: it writes each one
 * to the bridge IPC directory, and proxy.exe shows it as the shell's balloon
 * with Shell_NotifyIconW (NIF_INFO). The user's click and the balloon's end
 * come back as *.notify files, and go out as ActionInvoked and
 * NotificationClosed. On a desktop that already runs a notification daemon
 * this host steps aside, as the tray bridge does for its watcher.
 *
 * Files (all atomically renamed in the IPC directory):
 * - notify.tsv: one line per notification, oldest first:
 *   "ID TAB SEQ TAB TIMEOUT TAB FLAGS TAB PID TAB APP TAB TITLE TAB BODY TAB DESKTOP".
 *   FLAGS has any of a (actions), e (error), l (low urgency), s (silent).
 * - notify-ID.argb: the application icon (W4I1), for a temporary tray icon.
 * - notify-ID-image.argb: the notification image (W4I1), Windows 7's large
 *   balloon icon.
 * - notify-ID.actions: "SEQ" then "INDEX TAB LABEL" per action, when any.
 * - from the proxy, *.notify: "shown ID SEQ" (its timeout starts), "menu ID
 *   SEQ" (its menu is open: the timeout stops until the next "shown"),
 *   "click ID SEQ", "action ID SEQ INDEX" or "closed ID SEQ REASON" (reason 1
 *   expired, 2 dismissed).
 *
 * tests/notifications.py checks it against a private session bus. */
#define _GNU_SOURCE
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
#include <unistd.h>

#include <gio/gio.h>
#include <glib-unix.h>
#include <gdk-pixbuf/gdk-pixbuf.h>

#define NOTIFICATIONS "org.freedesktop.Notifications"
#define OBJECT "/org/freedesktop/Notifications"
#define MAX_NOTIFICATIONS 32
#define MAX_ACTIONS 8
#define DEFAULT_TIMEOUT 5000
#define MAX_TIMEOUT 30000
#define ICON_SIZE 32
#define VERSION "0.19"

static const char XML[] =
    "<node><interface name=\"org.freedesktop.Notifications\">"
    "<method name=\"GetCapabilities\"><arg name=\"capabilities\" type=\"as\" direction=\"out\"/></method>"
    "<method name=\"CloseNotification\"><arg name=\"id\" type=\"u\" direction=\"in\"/></method>"
    "<method name=\"Notify\">"
    "<arg name=\"app_name\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"replaces_id\" type=\"u\" direction=\"in\"/>"
    "<arg name=\"app_icon\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"summary\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"body\" type=\"s\" direction=\"in\"/>"
    "<arg name=\"actions\" type=\"as\" direction=\"in\"/>"
    "<arg name=\"hints\" type=\"a{sv}\" direction=\"in\"/>"
    "<arg name=\"expire_timeout\" type=\"i\" direction=\"in\"/>"
    "<arg name=\"id\" type=\"u\" direction=\"out\"/></method>"
    "<method name=\"GetServerInformation\">"
    "<arg name=\"name\" type=\"s\" direction=\"out\"/>"
    "<arg name=\"vendor\" type=\"s\" direction=\"out\"/>"
    "<arg name=\"version\" type=\"s\" direction=\"out\"/>"
    "<arg name=\"spec_version\" type=\"s\" direction=\"out\"/></method>"
    "<signal name=\"NotificationClosed\"><arg name=\"id\" type=\"u\"/><arg name=\"reason\" type=\"u\"/></signal>"
    "<signal name=\"ActionInvoked\"><arg name=\"id\" type=\"u\"/><arg name=\"action_key\" type=\"s\"/></signal>"
    "</interface></node>";

enum
{
    CLOSED_EXPIRED = 1,
    CLOSED_DISMISSED = 2,
    CLOSED_CALL = 3
};

enum
{
    FLAG_ACTIONS = 1 << 0,
    FLAG_ERROR = 1 << 1,
    FLAG_LOW = 1 << 2,
    FLAG_SILENT = 1 << 3
};

struct action
{
    char *id;
    char *label;
};

struct notification
{
    guint id;
    guint seq;
    guint timeout; /* milliseconds; 0 = no timeout */
    guint pid;     /* the application's process, for its tray icon */
    int urgency;
    int flags;
    char *app, *summary, *body, *desktop;
    struct action actions[MAX_ACTIONS];
    int action_count;
    guint timer;
    GBytes *icon;  /* app icon, W4I1; the temporary tray icon */
    GBytes *image; /* notification image, W4I1; Windows 7's large balloon icon */
};

static struct
{
    char *ipc;
    GDBusConnection *bus;
    GMainLoop *loop;
    GHashTable *notifications; /* id: struct notification */
    GQueue order;              /* struct notification, oldest first */
    guint next_id, next_seq;
    int changes;
    int owned;
    int taking_over;
    pid_t stale_pid;
    char *stale_ipc;
    GBytes *tsv; /* last written notify.tsv */
    GPtrArray *icon_dirs;
    GHashTable *icon_paths; /* name: path, or "" when none */
} host;

/* ---- Files --------------------------------------------------------------- */

static char *ipc_path(const char *name)
{
    return g_build_filename(host.ipc, name, NULL);
}

static void write_atomic(const char *name, const void *data, gsize length)
{
    const char *dot = strrchr(name, '.');
    char *stem = dot ? g_strndup(name, dot - name) : g_strdup(name);
    char *tmp_name = g_strconcat(stem, ".tmp-notify", NULL);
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

static void unlink_notification(unsigned id)
{
    char name[64];
    char *path;
    snprintf(name, sizeof(name), "notify-%u.argb", id);
    path = ipc_path(name);
    unlink(path);
    g_free(path);
    snprintf(name, sizeof(name), "notify-%u-image.argb", id);
    path = ipc_path(name);
    unlink(path);
    g_free(path);
    snprintf(name, sizeof(name), "notify-%u.actions", id);
    path = ipc_path(name);
    unlink(path);
    g_free(path);
}

/* Whitespace runs become one space and at most LIMIT characters stay. */
static char *one_line(const char *text, int limit)
{
    GString *out = g_string_new(NULL);
    char *valid = g_utf8_make_valid(text ? text : "", -1);
    int count = 0, space = 0;
    for (const char *p = valid; *p && count < limit; p = g_utf8_next_char(p))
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
            if (count >= limit) break;
        }
        g_string_append_unichar(out, c);
        count++;
    }
    g_free(valid);
    return g_string_free(out, FALSE);
}

struct markup
{
    GString *text;
};

static void markup_text(GMarkupParseContext *context, const char *text, gsize length, gpointer data,
                        GError **error)
{
    struct markup *markup = data;
    (void)context, (void)error;
    g_string_append_len(markup->text, text, length);
}

static void markup_start(GMarkupParseContext *context, const char *element, const char **attribute_names,
                         const char **attribute_values, gpointer data, GError **error)
{
    struct markup *markup = data;
    (void)context, (void)attribute_names, (void)attribute_values, (void)error;
    if (!strcmp(element, "br") || !strcmp(element, "p") || !strcmp(element, "div") || !strcmp(element, "li"))
        g_string_append_c(markup->text, ' ');
}

static void markup_end(GMarkupParseContext *context, const char *element, gpointer data, GError **error)
{
    struct markup *markup = data;
    (void)context, (void)error;
    if (!strcmp(element, "p") || !strcmp(element, "div") || !strcmp(element, "li"))
        g_string_append_c(markup->text, ' ');
}

/* libnotify sends body-markup; the shell's balloon has plain text. */
static char *strip_markup(const char *text)
{
    GMarkupParser parser = {markup_start, markup_end, markup_text, NULL, NULL};
    struct markup markup = {g_string_new(NULL)};
    GMarkupParseContext *context;
    int ok;
    if (!text || !*text) return g_string_free(markup.text, FALSE);
    context = g_markup_parse_context_new(&parser, 0, &markup, NULL);
    ok = g_markup_parse_context_parse(context, text, -1, NULL) &&
         g_markup_parse_context_end_parse(context, NULL);
    g_markup_parse_context_free(context);
    if (ok) return g_string_free(markup.text, FALSE);
    /* Not well-formed markup: take the tags out and keep the rest. */
    g_string_free(markup.text, TRUE);
    markup.text = g_string_new(NULL);
    for (const char *p = text; *p;)
    {
        if (*p == '<')
        {
            const char *end = strchr(p + 1, '>');
            if (end)
            {
                p = end + 1;
                continue;
            }
        }
        if (*p == '&')
        {
            const char *semi = strchr(p + 1, ';');
            if (semi && semi - p <= 10)
            {
                char entity[16];
                gsize n = semi - (p + 1);
                memcpy(entity, p + 1, n);
                entity[n] = 0;
                if (!strcmp(entity, "amp")) g_string_append_c(markup.text, '&');
                else if (!strcmp(entity, "lt")) g_string_append_c(markup.text, '<');
                else if (!strcmp(entity, "gt")) g_string_append_c(markup.text, '>');
                else if (!strcmp(entity, "quot")) g_string_append_c(markup.text, '"');
                else if (!strcmp(entity, "apos")) g_string_append_c(markup.text, '\'');
                else if (entity[0] == '#')
                {
                    gunichar c = (gunichar)strtoul(entity + 1, NULL, entity[1] == 'x' || entity[1] == 'X' ? 16 : 10);
                    if (c) g_string_append_unichar(markup.text, c);
                }
                else g_string_append_len(markup.text, p, semi - p + 1);
                p = semi + 1;
                continue;
            }
        }
        const char *next = g_utf8_next_char(p);
        g_string_append_len(markup.text, p, next - p);
        p = next;
    }
    return g_string_free(markup.text, FALSE);
}

/* ---- Icons ---------------------------------------------------------------- */

/* A W4I1 image of SIZE x SIZE, the picture scaled to fit and centred. */
static GBytes *pixbuf_bytes(GdkPixbuf *pixbuf, int size)
{
    GdkPixbuf *picture = g_object_ref(pixbuf);
    int width = gdk_pixbuf_get_width(pixbuf), height = gdk_pixbuf_get_height(pixbuf);
    if (width < 1 || height < 1)
    {
        g_object_unref(picture);
        return NULL;
    }
    if (width != size || height != size)
    {
        double scale = (double)size / (width > height ? width : height);
        int sw = (int)rint(width * scale), sh = (int)rint(height * scale);
        GdkPixbuf *scaled, *canvas;
        if (sw < 1) sw = 1;
        if (sh < 1) sh = 1;
        scaled = gdk_pixbuf_scale_simple(pixbuf, sw, sh, GDK_INTERP_HYPER);
        canvas = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, size, size);
        g_object_unref(picture);
        if (!scaled || !canvas)
        {
            if (scaled) g_object_unref(scaled);
            if (canvas) g_object_unref(canvas);
            return NULL;
        }
        gdk_pixbuf_fill(canvas, 0);
        gdk_pixbuf_composite(scaled, canvas, (size - sw) / 2, (size - sh) / 2, sw, sh,
                             (size - sw) / 2, (size - sh) / 2, 1, 1, GDK_INTERP_BILINEAR, 255);
        g_object_unref(scaled);
        picture = canvas;
    }
    if (!gdk_pixbuf_get_has_alpha(picture))
    {
        GdkPixbuf *with_alpha = gdk_pixbuf_add_alpha(picture, FALSE, 0, 0, 0);
        g_object_unref(picture);
        picture = with_alpha;
    }
    if (!picture) return NULL;
    {
        guchar *data = gdk_pixbuf_get_pixels(picture);
        int stride = gdk_pixbuf_get_rowstride(picture);
        gsize length = 12 + (gsize)size * size * 4;
        guchar *out = g_malloc(length);
        int side = size;
        memcpy(out, "W4I1", 4);
        memcpy(out + 4, &side, 4);
        memcpy(out + 8, &side, 4);
        for (int y = 0, o = 12; y < size; y++)
        {
            const guchar *row = data + (gsize)y * stride;
            /* W4I1 pixels are little-endian ARGB words: B, G, R, A in memory. */
            for (int x = 0; x < size; x++, o += 4)
            {
                out[o] = row[x * 4 + 2];
                out[o + 1] = row[x * 4 + 1];
                out[o + 2] = row[x * 4];
                out[o + 3] = row[x * 4 + 3];
            }
        }
        g_object_unref(picture);
        return g_bytes_new_take(out, length);
    }
}

static GdkPixbuf *image_pixbuf(GVariant *image)
{
    gint32 width, height, rowstride, bits, channels;
    gboolean alpha;
    GVariant *data;
    GdkPixbuf *pixbuf;
    const guchar *pixels;
    guchar *out;
    gsize length;
    int stride;
    if (!image || !g_variant_is_of_type(image, G_VARIANT_TYPE("(iiibiiay)"))) return NULL;
    g_variant_get(image, "(iiibii@ay)", &width, &height, &rowstride, &alpha, &bits, &channels, &data);
    pixels = g_variant_get_fixed_array(data, &length, 1);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024 || bits != 8 || channels < 3 ||
        channels > 4 || rowstride < (gint64)width * channels || length < (gsize)rowstride * height)
        pixbuf = NULL;
    else if ((pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, channels == 4, 8, width, height)))
    {
        stride = gdk_pixbuf_get_rowstride(pixbuf);
        out = gdk_pixbuf_get_pixels(pixbuf);
        for (gint32 y = 0; y < height; y++)
            memcpy(out + (gsize)y * stride, pixels + (gsize)y * rowstride, (gsize)width * channels);
    }
    g_variant_unref(data);
    return pixbuf;
}

static void add_icon_dir(GPtrArray *dirs, const char *base)
{
    char *path;
    if (!base || !*base) return;
    path = g_build_filename(base, "icons", NULL);
    g_ptr_array_add(dirs, path);
    path = g_build_filename(base, "pixmaps", NULL);
    g_ptr_array_add(dirs, path);
}

static void icon_dirs(void)
{
    const char *dirs = g_getenv("XDG_DATA_DIRS");
    char **list;
    if (host.icon_dirs) return;
    host.icon_dirs = g_ptr_array_new_with_free_func(g_free);
    add_icon_dir(host.icon_dirs, g_get_user_data_dir());
    list = g_strsplit(dirs && *dirs ? dirs : "/usr/local/share:/usr/share", ":", -1);
    for (int i = 0; list[i]; i++) add_icon_dir(host.icon_dirs, list[i]);
    g_strfreev(list);
    /* Some programs only install their icon here. */
    g_ptr_array_add(host.icon_dirs, g_strdup("/usr/share/pixmaps"));
}

/* An icon file NAME (with .png, .svg or .xpm added) in DIR, or below its
 * SIZE/CATEGORY; the first that exists. */
static char *existing_icon(const char *dir, const char *size, const char *category, const char *name)
{
    static const char *extensions[] = {"", ".png", ".svg", ".xpm"};
    for (int e = 0; e < (int)G_N_ELEMENTS(extensions); e++)
    {
        char *file = *extensions[e] ? g_strconcat(name, extensions[e], NULL) : g_strdup(name);
        char *path = size && category ? g_build_filename(dir, size, category, file, NULL) :
                     size ? g_build_filename(dir, size, file, NULL) : g_build_filename(dir, file, NULL);
        if (g_file_test(path, G_FILE_TEST_IS_REGULAR))
        {
            g_free(file);
            return path;
        }
        g_free(path);
        g_free(file);
    }
    return NULL;
}

static const char *theme_path(const char *name)
{
    static const char *sizes[] = {"32x32", "48x48", "64x64", "24x24", "22x22", "16x16", "36x36",
                                  "72x72", "96x96", "128x128", "192x192", "256x256", "512x512",
                                  "16", "22", "24", "32", "48", "64", "96", "128", "256", "scalable", "symbolic"};
    static const char *categories[] = {"apps", "status", "devices", "actions", "places",
                                       "notifications", "mimetypes", "categories", "legacy",
                                       "panel", "emblems", "emotes", "stock"};
    const char *plain = name;
    const char *cached;
    char *stripped = NULL;
    char *found = NULL;
    if (!name || !*name || strchr(name, '/') || strchr(name, '\\') || !strcmp(name, ".") || !strcmp(name, ".."))
        return NULL;
    if ((cached = g_hash_table_lookup(host.icon_paths, name))) return *cached ? cached : NULL;
    if (g_str_has_suffix(name, "-symbolic"))
    {
        stripped = g_strndup(name, strlen(name) - strlen("-symbolic"));
        plain = stripped;
    }
    icon_dirs();
    for (guint d = 0; d < host.icon_dirs->len && !found; d++)
    {
        const char *dir = host.icon_dirs->pdata[d];
        if (!(found = existing_icon(dir, NULL, NULL, name)) && strcmp(name, plain))
            found = existing_icon(dir, NULL, NULL, plain);
        /* hicolor first: where applications should install their icons. */
        for (int s = 0; s < (int)G_N_ELEMENTS(sizes) && !found; s++)
            for (int c = 0; c < (int)G_N_ELEMENTS(categories) && !found; c++)
            {
                char *theme_dir = g_build_filename(dir, "hicolor", sizes[s], categories[c], NULL);
                found = existing_icon(theme_dir, NULL, NULL, name);
                if (!found && strcmp(name, plain)) found = existing_icon(theme_dir, NULL, NULL, plain);
                g_free(theme_dir);
            }
        /* Then the desktop's other icon themes (Adwaita, Breeze...), whose
         * status icons are not in hicolor: dialog-information is one. */
        GDir *themes = g_dir_open(dir, 0, NULL);
        const char *theme;
        while (themes && !found && (theme = g_dir_read_name(themes)))
        {
            char *theme_dir;
            if (theme[0] == '.' || !strcmp(theme, "hicolor")) continue;
            theme_dir = g_build_filename(dir, theme, NULL);
            if (!g_file_test(theme_dir, G_FILE_TEST_IS_DIR))
            {
                g_free(theme_dir);
                continue;
            }
            found = existing_icon(theme_dir, NULL, NULL, name);
            if (!found && strcmp(name, plain)) found = existing_icon(theme_dir, NULL, NULL, plain);
            for (int s = 0; s < (int)G_N_ELEMENTS(sizes) && !found; s++)
                for (int c = 0; c < (int)G_N_ELEMENTS(categories) && !found; c++)
                {
                    /* theme/SIZE/CATEGORY (hicolor, Adwaita) and
                     * theme/CATEGORY/SIZE (Breeze). */
                    found = existing_icon(theme_dir, sizes[s], categories[c], name);
                    if (!found && strcmp(name, plain))
                        found = existing_icon(theme_dir, sizes[s], categories[c], plain);
                    if (!found && !strchr(sizes[s], 'x'))
                    {
                        found = existing_icon(theme_dir, categories[c], sizes[s], name);
                        if (!found && strcmp(name, plain))
                            found = existing_icon(theme_dir, categories[c], sizes[s], plain);
                    }
                }
            g_free(theme_dir);
        }
        if (themes) g_dir_close(themes);
    }
    {
        char *value = found ? found : "";
        g_hash_table_insert(host.icon_paths, g_strdup(name), g_strdup(value));
        g_free(found);
    }
    g_free(stripped);
    cached = g_hash_table_lookup(host.icon_paths, name);
    return cached && *cached ? cached : NULL;
}

static GdkPixbuf *load_picture_file(const char *path, int size)
{
    struct stat st;
    if (!path || !g_file_test(path, G_FILE_TEST_IS_REGULAR)) return NULL;
    if (stat(path, &st) == 0 && st.st_size > 4 * 1024 * 1024) return NULL;
    return gdk_pixbuf_new_from_file_at_size(path, size, size, NULL);
}

static GdkPixbuf *load_picture(const char *source, int size)
{
    if (!source || !*source) return NULL;
    if (g_str_has_prefix(source, "file://"))
    {
        GFile *file = g_file_new_for_uri(source);
        char *path = g_file_get_path(file);
        GdkPixbuf *pixbuf = load_picture_file(path, size);
        g_free(path);
        g_object_unref(file);
        return pixbuf;
    }
    if (strchr(source, '/'))
        return load_picture_file(source, size);
    {
        const char *path = theme_path(source);
        return path ? load_picture_file(path, size) : NULL;
    }
}

static GdkPixbuf *image_picture(GVariant *hints)
{
    GVariant *image = NULL;
    const char *path = NULL;
    GdkPixbuf *pixbuf = NULL;
    if (!hints) return NULL;
    image = g_variant_lookup_value(hints, "image-data", G_VARIANT_TYPE("(iiibiiay)"));
    if (!image) image = g_variant_lookup_value(hints, "image_data", G_VARIANT_TYPE("(iiibiiay)"));
    if (image)
    {
        pixbuf = image_pixbuf(image);
        g_variant_unref(image);
    }
    if (!pixbuf && g_variant_lookup(hints, "image-path", "&s", &path))
        pixbuf = load_picture(path, ICON_SIZE);
    if (!pixbuf && g_variant_lookup(hints, "image_path", "&s", &path))
        pixbuf = load_picture(path, ICON_SIZE);
    if (!pixbuf)
    {
        /* The deprecated hint; image-path and image-data take priority. */
        image = g_variant_lookup_value(hints, "icon_data", G_VARIANT_TYPE("(iiibiiay)"));
        if (!image) image = g_variant_lookup_value(hints, "icon-data", G_VARIANT_TYPE("(iiibiiay)"));
        if (image)
        {
            pixbuf = image_pixbuf(image);
            g_variant_unref(image);
        }
    }
    return pixbuf;
}

static GdkPixbuf *app_picture(const char *app_icon, GVariant *hints)
{
    const char *desktop = NULL;
    GdkPixbuf *pixbuf = load_picture(app_icon, ICON_SIZE);
    if (!pixbuf && hints && g_variant_lookup(hints, "desktop-entry", "&s", &desktop))
    {
        char *base = g_path_get_basename(desktop);
        if (g_str_has_suffix(base, ".desktop")) base[strlen(base) - strlen(".desktop")] = 0;
        pixbuf = load_picture(base, ICON_SIZE);
        g_free(base);
    }
    return pixbuf;
}

/* ---- Notifications -------------------------------------------------------- */

static void emit(const char *signal, GVariant *parameters)
{
    if (!host.bus) return;
    g_dbus_connection_emit_signal(host.bus, NULL, OBJECT, NOTIFICATIONS, signal, parameters, NULL);
}

static struct notification *find_notification(guint id)
{
    return id ? g_hash_table_lookup(host.notifications, GUINT_TO_POINTER(id)) : NULL;
}

static void notification_free(gpointer data)
{
    struct notification *notification = data;
    if (notification->timer)
    {
        g_source_remove(notification->timer);
        notification->timer = 0;
    }
    for (int i = 0; i < notification->action_count; i++)
    {
        g_free(notification->actions[i].id);
        g_free(notification->actions[i].label);
    }
    if (notification->icon) g_bytes_unref(notification->icon);
    if (notification->image) g_bytes_unref(notification->image);
    g_free(notification->app);
    g_free(notification->summary);
    g_free(notification->body);
    g_free(notification->desktop);
    g_free(notification);
}

static void write_icon(struct notification *notification)
{
    char name[64];
    if (notification->icon)
    {
        snprintf(name, sizeof(name), "notify-%u.argb", notification->id);
        write_atomic(name, g_bytes_get_data(notification->icon, NULL), g_bytes_get_size(notification->icon));
    }
    else
    {
        char *path;
        snprintf(name, sizeof(name), "notify-%u.argb", notification->id);
        path = ipc_path(name);
        unlink(path);
        g_free(path);
    }
}

static void write_image(struct notification *notification)
{
    char name[64];
    char *path;
    snprintf(name, sizeof(name), "notify-%u-image.argb", notification->id);
    if (notification->image)
    {
        write_atomic(name, g_bytes_get_data(notification->image, NULL), g_bytes_get_size(notification->image));
        return;
    }
    path = ipc_path(name);
    unlink(path);
    g_free(path);
}

static void write_actions(struct notification *notification)
{
    char name[64];
    char *path;
    GString *text;
    snprintf(name, sizeof(name), "notify-%u.actions", notification->id);
    path = ipc_path(name);
    if (!notification->action_count)
    {
        unlink(path);
        g_free(path);
        return;
    }
    text = g_string_new(NULL);
    g_string_append_printf(text, "%u\n", notification->seq);
    for (int i = 0; i < notification->action_count; i++)
        g_string_append_printf(text, "%d\t%s\n", i, notification->actions[i].label);
    write_atomic(name, text->str, text->len);
    g_string_free(text, TRUE);
    g_free(path);
}

static void write_tsv(void)
{
    GString *text = g_string_new(NULL);
    GBytes *bytes;
    for (GList *l = host.order.head; l; l = l->next)
    {
        struct notification *notification = l->data;
        g_string_append_printf(text, "%u\t%u\t%u\t%s%s%s%s\t%u\t%s\t%s\t%s\t%s\n", notification->id,
                               notification->seq,
                               notification->timeout <= MAX_TIMEOUT ? notification->timeout : MAX_TIMEOUT,
                               notification->flags & FLAG_ACTIONS ? "a" : "",
                               notification->flags & FLAG_ERROR ? "e" : "",
                               notification->flags & FLAG_LOW ? "l" : "",
                               notification->flags & FLAG_SILENT ? "s" : "",
                               notification->pid, notification->app, notification->summary, notification->body,
                               notification->desktop);
    }
    bytes = g_string_free_to_bytes(text);
    if (!host.tsv || !g_bytes_equal(bytes, host.tsv))
    {
        write_atomic("notify.tsv", g_bytes_get_data(bytes, NULL), g_bytes_get_size(bytes));
        if (host.tsv) g_bytes_unref(host.tsv);
        host.tsv = bytes;
    }
    else g_bytes_unref(bytes);
}

static void write_notification(struct notification *notification)
{
    write_icon(notification);
    write_image(notification);
    write_actions(notification);
    write_tsv();
}

static void remove_notification(guint id, guint reason)
{
    struct notification *notification = find_notification(id);
    if (!notification) return;
    if (notification->timer)
    {
        g_source_remove(notification->timer);
        notification->timer = 0;
    }
    g_queue_remove(&host.order, notification);
    g_hash_table_remove(host.notifications, GUINT_TO_POINTER(id));
    unlink_notification(id);
    emit("NotificationClosed", g_variant_new("(uu)", id, reason));
    write_tsv();
}

static gboolean expire(gpointer data)
{
    guint id = GPOINTER_TO_UINT(data);
    struct notification *notification = find_notification(id);
    if (notification) notification->timer = 0;
    remove_notification(id, CLOSED_EXPIRED);
    return G_SOURCE_REMOVE;
}

static void schedule_timeout(struct notification *notification, guint timeout)
{
    if (notification->timer)
    {
        g_source_remove(notification->timer);
        notification->timer = 0;
    }
    if (timeout)
        notification->timer = g_timeout_add(timeout, expire, GUINT_TO_POINTER(notification->id));
}

static void schedule_fallback(struct notification *notification)
{
    /* The proxy ends a shown balloon with "closed ... 1". Keep a long fallback
     * so a notification that is never shown (or a dead proxy) does not stay
     * forever. Critical notifications do not expire automatically. */
    if (notification->urgency >= 2) return;
    schedule_timeout(notification, notification->timeout ? 120000 : 0);
}

static void schedule_expiry(struct notification *notification)
{
    /* Start the real timeout when the proxy shows the balloon. The proxy may
     * also send "closed ... 1" on NIN_BALLOONTIMEOUT; either is fine.
     * Critical notifications do not expire automatically. */
    if (notification->urgency >= 2) return;
    schedule_timeout(notification, notification->timeout);
}

static void add_action(struct notification *notification, const char *id, const char *label)
{
    struct action *action;
    char *plain;
    if (notification->action_count >= MAX_ACTIONS) return;
    plain = strip_markup(label);
    action = &notification->actions[notification->action_count++];
    action->id = g_strdup(id ? id : "");
    action->label = one_line(plain, 63);
    g_free(plain);
}

static guint sender_pid(const char *sender)
{
    GError *error = NULL;
    GVariant *reply;
    guint32 pid = 0;
    if (!sender) return 0;
    reply = g_dbus_connection_call_sync(host.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                        "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                                        g_variant_new("(s)", sender), G_VARIANT_TYPE("(u)"),
                                        G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    if (reply)
    {
        g_variant_get(reply, "(u)", &pid);
        g_variant_unref(reply);
    }
    else if (error) g_error_free(error);
    return pid;
}

static guint notify(const char *sender, const char *app, guint replaces, const char *app_icon, const char *summary,
                    const char *body, GVariant *actions, GVariant *hints, gint32 timeout)
{
    struct notification *notification = replaces ? find_notification(replaces) : NULL;
    guint id;
    guint8 urgency = 1;
    gboolean silent = FALSE;
    const char *sound = NULL, *desktop;
    int flags = 0;
    char *title, *text;
    GdkPixbuf *app_picture_value, *image_picture_value;
    if (notification)
    {
        id = replaces;
        notification->seq = host.next_seq = host.next_seq % G_MAXUINT + 1;
        if (notification->timer)
        {
            g_source_remove(notification->timer);
            notification->timer = 0;
        }
        for (int i = 0; i < notification->action_count; i++)
        {
            g_free(notification->actions[i].id);
            g_free(notification->actions[i].label);
        }
        notification->action_count = 0;
        g_free(notification->app);
        g_free(notification->summary);
        g_free(notification->body);
        g_free(notification->desktop);
        if (notification->icon) g_bytes_unref(notification->icon);
        if (notification->image) g_bytes_unref(notification->image);
        notification->icon = notification->image = NULL;
    }
    else
    {
        if (g_hash_table_size(host.notifications) >= MAX_NOTIFICATIONS)
        {
            struct notification *oldest = g_queue_peek_head(&host.order);
            if (oldest) remove_notification(oldest->id, CLOSED_EXPIRED);
        }
        notification = g_new0(struct notification, 1);
        do id = ++host.next_id; while (!id || find_notification(id));
        notification->id = id;
        notification->seq = host.next_seq = host.next_seq % G_MAXUINT + 1;
        g_hash_table_insert(host.notifications, GUINT_TO_POINTER(id), notification);
        g_queue_push_tail(&host.order, notification);
    }
    title = strip_markup(summary);
    text = strip_markup(body);
    notification->pid = sender_pid(sender);
    notification->app = one_line(app ? app : "", 63);
    notification->summary = one_line(title, 63);
    notification->body = one_line(text, 255);
    desktop = NULL;
    if (hints) g_variant_lookup(hints, "desktop-entry", "&s", &desktop);
    notification->desktop = one_line(desktop ? desktop : "", 127);
    g_free(title);
    g_free(text);
    if (!*notification->app)
    {
        g_free(notification->app);
        notification->app = g_strdup("Notification");
    }
    if (!*notification->summary)
    {
        g_free(notification->summary);
        notification->summary = g_strdup(notification->app);
    }
    notification->timeout = timeout < 0 ? DEFAULT_TIMEOUT : (guint)timeout;
    if (notification->timeout && notification->timeout < 1000) notification->timeout = 1000;
    notification->urgency = urgency;
    if (hints)
    {
        guint32 as_uint;
        if (g_variant_lookup(hints, "urgency", "y", &urgency)) notification->urgency = urgency;
        else if (!g_variant_lookup(hints, "urgency", "i", &notification->urgency) &&
                 g_variant_lookup(hints, "urgency", "u", &as_uint))
            notification->urgency = (int)as_uint;
        g_variant_lookup(hints, "suppress-sound", "b", &silent);
        if (g_variant_lookup(hints, "sound-name", "&s", &sound) && sound && !strcmp(sound, "silent"))
            silent = TRUE;
    }
    if (notification->urgency >= 2) flags |= FLAG_ERROR;
    else if (notification->urgency <= 0) flags |= FLAG_LOW;
    if (silent) flags |= FLAG_SILENT;
    if (actions)
    {
        gsize n = g_variant_n_children(actions);
        for (gsize i = 0; i + 1 < n; i += 2)
        {
            GVariant *key = g_variant_get_child_value(actions, i);
            GVariant *label = g_variant_get_child_value(actions, i + 1);
            if (g_variant_is_of_type(key, G_VARIANT_TYPE_STRING) &&
                g_variant_is_of_type(label, G_VARIANT_TYPE_STRING))
                add_action(notification, g_variant_get_string(key, NULL), g_variant_get_string(label, NULL));
            g_variant_unref(key);
            g_variant_unref(label);
        }
    }
    if (notification->action_count) flags |= FLAG_ACTIONS;
    notification->flags = flags;
    app_picture_value = app_picture(app_icon, hints);
    image_picture_value = image_picture(hints);
    if (!app_picture_value && image_picture_value) app_picture_value = g_object_ref(image_picture_value);
    if (!image_picture_value && app_picture_value) image_picture_value = g_object_ref(app_picture_value);
    if (app_picture_value)
    {
        notification->icon = pixbuf_bytes(app_picture_value, ICON_SIZE);
        g_object_unref(app_picture_value);
    }
    if (image_picture_value)
    {
        notification->image = pixbuf_bytes(image_picture_value, ICON_SIZE);
        g_object_unref(image_picture_value);
    }
    write_notification(notification);
    schedule_fallback(notification);
    return id;
}

static void invoke_action(struct notification *notification, int index)
{
    guint id = notification->id;
    char *key = NULL;
    if (index >= 0 && index < notification->action_count) key = g_strdup(notification->actions[index].id);
    /* ActionInvoked first, then NotificationClosed, as the usual daemons do. */
    if (key) emit("ActionInvoked", g_variant_new("(us)", id, key));
    g_free(key);
    remove_notification(id, CLOSED_DISMISSED);
}

static void invoke_default_action(struct notification *notification)
{
    for (int i = 0; i < notification->action_count; i++)
        if (g_strcmp0(notification->actions[i].id, "default") == 0)
        {
            invoke_action(notification, i);
            return;
        }
    /* No "default" action: the click only dismisses the notification. */
    remove_notification(notification->id, CLOSED_DISMISSED);
}

static void process_command(const char *name)
{
    char *path = ipc_path(name), *text = NULL;
    unsigned id = 0, seq = 0, index = 0, reason = CLOSED_DISMISSED;
    struct notification *notification;
    if (g_file_get_contents(path, &text, NULL, NULL))
    {
        if (sscanf(text, "click %u %u", &id, &seq) == 2 || sscanf(text, "action %u %u %u", &id, &seq, &index) == 3 ||
            sscanf(text, "closed %u %u %u", &id, &seq, &reason) == 3 || sscanf(text, "shown %u %u", &id, &seq) == 2 ||
            sscanf(text, "menu %u %u", &id, &seq) == 2)
        {
            notification = find_notification(id);
            if (notification && notification->seq == seq)
            {
                if (!strncmp(text, "click", 5)) invoke_default_action(notification);
                else if (!strncmp(text, "action", 6)) invoke_action(notification, (int)index);
                else if (!strncmp(text, "shown", 5)) schedule_expiry(notification);
                else if (!strncmp(text, "menu", 4)) schedule_fallback(notification);
                else remove_notification(id, reason == CLOSED_EXPIRED ? CLOSED_EXPIRED : CLOSED_DISMISSED);
            }
        }
        g_free(text);
    }
    unlink(path);
    g_free(path);
}

static gboolean changes_ready(gint fd, GIOCondition condition, gpointer data)
{
    char buffer[16384] __attribute__((aligned(__alignof__(struct inotify_event))));
    ssize_t length;
    (void)condition, (void)data;
    while ((length = read(fd, buffer, sizeof(buffer))) > 0)
    {
        for (char *p = buffer; p < buffer + length;)
        {
            struct inotify_event *event = (void *)p;
            if (event->len && g_str_has_suffix(event->name, ".notify")) process_command(event->name);
            p += sizeof(*event) + event->len;
        }
    }
    return G_SOURCE_CONTINUE;
}

/* ---- D-Bus ---------------------------------------------------------------- */

static void method_call(GDBusConnection *bus, const char *sender, const char *path, const char *interface,
                        const char *method, GVariant *parameters, GDBusMethodInvocation *invocation, gpointer data)
{
    (void)bus, (void)sender, (void)path, (void)interface, (void)data;
    if (!strcmp(method, "Notify"))
    {
        const char *app, *app_icon, *summary, *body;
        guint replaces;
        GVariant *actions, *hints;
        gint32 timeout;
        guint id;
        g_variant_get(parameters, "(&su&s&s&s@as@a{sv}i)", &app, &replaces, &app_icon, &summary, &body,
                      &actions, &hints, &timeout);
        id = notify(sender, app, replaces, app_icon, summary, body, actions, hints, timeout);
        g_variant_unref(actions);
        g_variant_unref(hints);
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(u)", id));
        return;
    }
    if (!strcmp(method, "CloseNotification"))
    {
        guint id;
        g_variant_get(parameters, "(u)", &id);
        remove_notification(id, CLOSED_CALL);
        g_dbus_method_invocation_return_value(invocation, NULL);
        return;
    }
    if (!strcmp(method, "GetCapabilities"))
    {
        const char *capabilities[] = {"actions", "body", "body-markup", "icon-static", "persistence", NULL};
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(^as)", capabilities));
        return;
    }
    if (!strcmp(method, "GetServerInformation"))
    {
        g_dbus_method_invocation_return_value(invocation, g_variant_new("(ssss)", "win4wine", "win4wine",
                                                                        VERSION, "1.2"));
        return;
    }
    g_dbus_method_invocation_return_dbus_error(invocation, "org.freedesktop.DBus.Error.UnknownMethod",
                                               "Unknown method");
}

static void bus_acquired(GDBusConnection *bus, const char *name, gpointer data)
{
    GDBusNodeInfo *node;
    GError *error = NULL;
    static const GDBusInterfaceVTable vtable = {method_call, NULL, NULL, {0}};
    (void)name, (void)data;
    node = g_dbus_node_info_new_for_xml(XML, NULL);
    if (!g_dbus_connection_register_object(bus, OBJECT, node->interfaces[0], &vtable, NULL, NULL, &error))
    {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        g_main_loop_quit(host.loop);
    }
    g_dbus_node_info_unref(node);
}

static void name_lost(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)name, (void)data;
    if (host.taking_over)
    {
        fprintf(stderr, "waiting for the stale notification host to release the name\n");
        return;
    }
    if (bus)
        fprintf(stderr, "another notification daemon owns %s; exiting\n", NOTIFICATIONS);
    else
        fprintf(stderr, "the session bus is not available\n");
    /* Another daemon may have taken the name; its files are not ours to remove. */
    host.owned = 0;
    g_main_loop_quit(host.loop);
}

static void cleanup(void)
{
    GDir *dir = g_dir_open(host.ipc, 0, NULL);
    const char *name;
    while (dir && (name = g_dir_read_name(dir)))
    {
        if (g_str_has_prefix(name, "notify") || g_str_has_suffix(name, ".notify"))
        {
            char *path = g_build_filename(host.ipc, name, NULL);
            unlink(path);
            g_free(path);
        }
    }
    if (dir) g_dir_close(dir);
}

static void name_acquired(GDBusConnection *bus, const char *name, gpointer data)
{
    (void)bus, (void)name, (void)data;
    host.taking_over = 0;
    host.stale_pid = 0;
    g_clear_pointer(&host.stale_ipc, g_free);
    host.owned = 1;
    cleanup();
    write_tsv();
    host.changes = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (host.changes < 0 || inotify_add_watch(host.changes, host.ipc, IN_MOVED_TO) < 0)
        perror("notifications: inotify");
    else
        g_unix_fd_add(host.changes, G_IO_IN, changes_ready, NULL);
}

static gboolean quit(gpointer data)
{
    (void)data;
    g_main_loop_quit(host.loop);
    return G_SOURCE_REMOVE;
}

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

/* Do not leave the notification bus name to a session that has ended. */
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
    for (char *p = buffer; p < buffer + length; p += strlen(p) + 1)
    {
        if (!strcmp(p, "--ipc") && p + strlen(p) + 1 < buffer + length) return g_strdup(p + strlen(p) + 1);
        if (!strncmp(p, "--ipc=", 6)) return g_strdup(p + 6);
    }
    return NULL;
}

typedef enum { HOST_NONE, HOST_OTHER, HOST_ACTIVE, HOST_STALE } host_state;

static host_state previous_notify_host(pid_t *owner, char **owner_ipc)
{
    GError *error = NULL;
    GVariant *reply = g_dbus_connection_call_sync(host.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                  "org.freedesktop.DBus", "GetConnectionUnixProcessID",
                                                  g_variant_new("(s)", NOTIFICATIONS), G_VARIANT_TYPE("(u)"),
                                                  G_DBUS_CALL_FLAGS_NONE, 1000, NULL, &error);
    guint32 pid;
    char *exe, *self, *ipc;
    *owner = 0;
    *owner_ipc = NULL;
    if (!reply) { if (error) g_error_free(error); return HOST_NONE; }
    g_variant_get(reply, "(u)", &pid);
    g_variant_unref(reply);
    if (!pid) return HOST_OTHER;
    if (!(exe = proc_link((pid_t)pid, "exe"))) return HOST_OTHER;
    if (!(self = proc_link(getpid(), "exe"))) { g_free(exe); return HOST_OTHER; }
    strip_deleted(exe);
    strip_deleted(self);
    if (strcmp(exe, self))
    {
        fprintf(stderr, "another notification daemon (%s) owns the name; exiting\n", exe);
        g_free(exe); g_free(self);
        return HOST_OTHER;
    }
    g_free(exe); g_free(self);
    if (!(ipc = process_ipc((pid_t)pid))) return HOST_OTHER;
    if (proxy_running(ipc) || supervisor_alive(ipc))
    {
        fprintf(stderr, "another notification daemon (this login's host %d) owns the name; exiting\n", (int)pid);
        g_free(ipc);
        return HOST_ACTIVE;
    }
    fprintf(stderr, "taking over the stale notification host %d (%s)\n", (int)pid, ipc);
    *owner = (pid_t)pid;
    *owner_ipc = ipc;
    return HOST_STALE;
}

static gboolean stop_waiting(gpointer data)
{
    (void)data;
    if (host.taking_over)
    {
        fprintf(stderr, "could not take over the stale notification host's name; exiting\n");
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
        if (ipc && host.stale_ipc && !strcmp(ipc, host.stale_ipc))
        {
            fprintf(stderr, "the stale notification host %d did not stop; killing it\n", (int)host.stale_pid);
            kill(host.stale_pid, SIGKILL);
        }
        g_free(ipc);
        host.stale_pid = 0;
        g_timeout_add(2000, stop_waiting, NULL);
    }
    return G_SOURCE_REMOVE;
}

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

int main(int argc, char **argv)
{
    char *ipc = NULL;
    GOptionEntry entries[] = {{"ipc", 0, 0, G_OPTION_ARG_FILENAME, &ipc, "the bridge's IPC directory", "DIR"},
                              {NULL}};
    GError *error = NULL;
    GOptionContext *context = g_option_context_new(NULL);
    guint owner = 0;
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || !ipc)
    {
        if (error) fprintf(stderr, "%s\n", error->message);
        else fprintf(stderr, "usage: notifications --ipc DIR\n");
        return 2;
    }
    g_option_context_free(context);
    if (error) g_error_free(error);
    signal(SIGPIPE, SIG_IGN);
    host.ipc = g_canonicalize_filename(ipc, NULL);
    g_free(ipc);
    host.changes = -1;
    host.notifications = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, notification_free);
    host.icon_paths = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    host.loop = g_main_loop_new(NULL, FALSE);
    /* Before previous_notify_host(), which asks it for the name's owner. */
    if (!(host.bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &error)))
    {
        fprintf(stderr, "the session bus is not available: %s\n", error->message);
        return 0;
    }
    {
        pid_t stale = 0;
        char *stale_ipc = NULL;
        host_state previous = previous_notify_host(&stale, &stale_ipc);
        GBusNameOwnerFlags flags = G_BUS_NAME_OWNER_FLAGS_DO_NOT_QUEUE;
        if (previous == HOST_OTHER || previous == HOST_ACTIVE)
        {
            g_free(stale_ipc);
            if (host.tsv) g_bytes_unref(host.tsv);
            if (host.changes >= 0) close(host.changes);
            if (host.bus) g_object_unref(host.bus);
            g_hash_table_destroy(host.notifications);
            g_hash_table_destroy(host.icon_paths);
            if (host.icon_dirs) g_ptr_array_free(host.icon_dirs, TRUE);
            g_main_loop_unref(host.loop);
            g_free(host.ipc);
            return 0;
        }
        if (previous == HOST_STALE)
        {
            fprintf(stderr, "stopping the stale notification host %d\n", (int)stale);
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
        owner = g_bus_own_name(G_BUS_TYPE_SESSION, NOTIFICATIONS, flags, bus_acquired, name_acquired, name_lost,
                               NULL, NULL);
    }
    g_unix_signal_add(SIGTERM, quit, NULL);
    g_unix_signal_add(SIGINT, quit, NULL);
    g_timeout_add_seconds(5, session_still_there, NULL);
    g_main_loop_run(host.loop);
    if (host.owned) cleanup();
    if (host.tsv) g_bytes_unref(host.tsv);
    if (host.changes >= 0) close(host.changes);
    if (owner) g_bus_unown_name(owner);
    if (host.bus) g_object_unref(host.bus);
    g_hash_table_destroy(host.notifications);
    g_hash_table_destroy(host.icon_paths);
    if (host.icon_dirs) g_ptr_array_free(host.icon_dirs, TRUE);
    g_main_loop_unref(host.loop);
    g_free(host.ipc);
    return 0;
}
