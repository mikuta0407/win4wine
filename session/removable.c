/* Mount USB sticks and memory cards as they come, for any shell.
 *
 *   removable PREFIX --wine WINE
 *
 * The session (session/supervisor.c, setting "removable") runs it. UDisks2 does
 * the mounting, at /media/USER/LABEL, so Linux programs see the files too, and
 * Wine's mountmgr.sys, which follows UDisks2, makes the removable disk of it
 * (Wine patches mountmgr-removable-disks, mountmgr-eject-sticks, mountmgr-free-removed-letters). The rest of XP's
 * hotplug behaviour is Windows programs' (xptray.exe, autoplay.exe), which follow WM_DEVICECHANGE.
 *
 * The ReactOS and Windows 7 shells have no xptray.exe: there an encrypted stick
 * stays locked (the dialog cannot start, as when it is cancelled) and a disk that
 * cannot be mounted gets no message.
 *
 * It follows UDisks2's objects on the system bus. After a change to them, once
 * 0.3 s pass without another (2 s at the latest), it looks at the block devices.
 * A file system of a removable drive is mounted once, when it appears: one that
 * was ejected and stayed (a card in its reader) is left unmounted until it goes
 * and comes back. Nothing but mount is asked of a stick, except of an encrypted
 * one (LUKS): for that it asks for the password once, with XP's dialog
 * (xptray.exe --unlock), and unlocks it; the unlocked device is then mounted like
 * any other. The password goes from the dialog's output to UDisks2, through a
 * pipe and D-Bus, and nowhere else. The dialog answers on its output with
 * "passphrase:..." for each try, and reads "ok", "wrong", "failed" or "gone"
 * (pulled out) on its input; it exits without another line when cancelled. At
 * the end of the session (SIGTERM, SIGHUP) what was unlocked here is unmounted and
 * locked again.
 *
 * A file system that cannot be mounted gets XP's "The disk in drive E: is not
 * formatted." message (xptray.exe --not-formatted).
 *
 * bridge-wm/build.sh builds it into .local/bridge/removable.
 */
#include <gio/gio.h>
#include <glib-unix.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define UDISKS "org.freedesktop.UDisks2"
#define BLOCKS "/org/freedesktop/UDisks2/block_devices/"
#define BLOCK UDISKS ".Block"
#define FILESYSTEM UDISKS ".Filesystem"
#define DRIVE UDISKS ".Drive"
#define ENCRYPTED UDISKS ".Encrypted"
#define PASSPHRASE "passphrase:"
#define CLOSING_US (2 * G_USEC_PER_SEC) /* the end of the session has to lock what was unlocked */
#define QUIET_MS 300                    /* without another change before the devices are read */
#define LATEST_US (2 * G_USEC_PER_SEC)  /* and at the latest after the first */
#define MOUNT_MS 60000
#define UNLOCK_MS 120000
#define CLOSE_MS 10000

typedef struct {
    char *path, *device, *name, *size;
    gboolean quiet;
} Waiting;

typedef struct {
    char *path, *device;
    GPid pid;
    int input, output;
    GString *heard;
    guint reader;
} Dialog;

static const char *prefix, *wine;
static GDBusObjectManager *manager;
static GMainLoop *loop;
static GHashTable *handled;  /* object path: identity of the file system mounted or tried */
static GHashTable *asked;    /* object path: identity of the encrypted device seen */
static GHashTable *unlocked; /* object path: device of what was unlocked here */
static GQueue waiting = G_QUEUE_INIT;
static Dialog *dialog;
static guint dialogs; /* how many were shown: tells one from the next */
static gboolean started;
static gint64 first_change; /* 0: no change waits */
static guint quiet_timer;

static void ask(void);
static void reconcile(void);

static void say(const char *format, ...) G_GNUC_PRINTF(1, 2);
static void say(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    putchar('\n');
    fflush(stdout);
}

/* ---- UDisks2's objects ---------------------------------------------------- */

static GVariant *property(const char *path, const char *interface, const char *name)
{
    GDBusInterface *proxy = path ? g_dbus_object_manager_get_interface(manager, path, interface) : NULL;
    GVariant *value = proxy ? g_dbus_proxy_get_cached_property(G_DBUS_PROXY(proxy), name) : NULL;

    if (proxy)
        g_object_unref(proxy);
    return value;
}

static gboolean has(const char *path, const char *interface)
{
    GDBusInterface *proxy = g_dbus_object_manager_get_interface(manager, path, interface);
    if (proxy)
        g_object_unref(proxy);
    return proxy != NULL;
}

static char *text(const char *path, const char *interface, const char *name)
{
    GVariant *value = property(path, interface, name);
    char *out;

    if (!value)
        return g_strdup("");
    if (g_variant_is_of_type(value, G_VARIANT_TYPE_BYTESTRING))
        out = g_variant_dup_bytestring(value, NULL);
    else if (g_variant_is_of_type(value, G_VARIANT_TYPE_STRING) ||
             g_variant_is_of_type(value, G_VARIANT_TYPE_OBJECT_PATH))
        out = g_variant_dup_string(value, NULL);
    else if (g_variant_is_of_type(value, G_VARIANT_TYPE_UINT64))
        out = g_strdup_printf("%" G_GUINT64_FORMAT, g_variant_get_uint64(value));
    else
        out = g_variant_print(value, FALSE);
    g_variant_unref(value);
    return out;
}

static gboolean flag(const char *path, const char *interface, const char *name)
{
    GVariant *value = property(path, interface, name);
    gboolean out = value && g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(value);

    if (value)
        g_variant_unref(value);
    return out;
}

static guint64 number(const char *path, const char *interface, const char *name)
{
    GVariant *value = property(path, interface, name);
    guint64 out = value && g_variant_is_of_type(value, G_VARIANT_TYPE_UINT64) ? g_variant_get_uint64(value) : 0;

    if (value)
        g_variant_unref(value);
    return out;
}

/* An object path property, or NULL for none ("/"). */
static char *object(const char *path, const char *interface, const char *name)
{
    char *value = text(path, interface, name);

    if (!*value || !strcmp(value, "/")) {
        g_free(value);
        return NULL;
    }
    return value;
}

static gboolean mounted(const char *path)
{
    GVariant *points = property(path, FILESYSTEM, "MountPoints");
    gboolean out = points && g_variant_n_children(points) > 0;

    if (points)
        g_variant_unref(points);
    return out;
}

/* The drive of BLOCK if it is a removable one and not to be left alone, else
 * NULL. An unlocked encrypted device has no drive of its own, and UDisks2 calls
 * it a system device: its encrypted device's drive and hints are the ones that
 * count. */
static char *removable_drive(const char *block)
{
    char *outer = object(block, BLOCK, "CryptoBackingDevice"), *drive;

    if (outer && !has(outer, BLOCK)) {
        g_free(outer);
        return NULL;
    }
    if (!outer)
        outer = g_strdup(block);
    drive = object(outer, BLOCK, "Drive");
    if (!drive || !flag(drive, DRIVE, "Removable") || number(block, BLOCK, "Size") == 0 ||
        flag(outer, BLOCK, "HintSystem") || flag(block, BLOCK, "HintIgnore") || flag(outer, BLOCK, "HintIgnore")) {
        g_free(drive);
        drive = NULL;
    }
    g_free(outer);
    return drive;
}

static char *identity(const char *path)
{
    char *uuid = text(path, BLOCK, "IdUUID"), *out;

    out = g_strdup_printf("%s\n%" G_GUINT64_FORMAT, uuid, number(path, BLOCK, "Size"));
    g_free(uuid);
    return out;
}

/* strcmp on the elements of a GPtrArray of strings (g_ptr_array_sort_values
 * is GLib 2.76's; Debian 12 has 2.74). */
static int compare_strings(gconstpointer a, gconstpointer b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The block devices' object paths, sorted. */
static GPtrArray *blocks(void)
{
    GList *objects = g_dbus_object_manager_get_objects(manager);
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);

    for (GList *l = objects; l; l = l->next) {
        const char *path = g_dbus_object_get_object_path(l->data);
        if (g_str_has_prefix(path, BLOCKS) && has(path, BLOCK))
            g_ptr_array_add(out, g_strdup(path));
    }
    g_list_free_full(objects, g_object_unref);
    g_ptr_array_sort(out, compare_strings);
    return out;
}

/* ---- calls ------------------------------------------------------------------ */

static GVariant *options(GVariant *key_file)
{
    GVariantBuilder builder;

    g_variant_builder_init(&builder, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&builder, "{sv}", "auth.no_user_interaction", g_variant_new_boolean(TRUE));
    if (key_file)
        g_variant_builder_add(&builder, "{sv}", "keyfile_contents", key_file);
    return g_variant_builder_end(&builder);
}

/* Call METHOD of PATH's INTERFACE; the reply, or NULL with the error's text in *ERROR. */
static GVariant *call(const char *path, const char *interface, const char *method, GVariant *arguments,
                      const char *reply, int timeout, char **error)
{
    GDBusInterface *proxy = g_dbus_object_manager_get_interface(manager, path, interface);
    GError *failure = NULL;
    GVariant *result;

    if (!proxy) {
        g_variant_unref(g_variant_ref_sink(arguments));
        *error = g_strdup_printf("%s is gone", path);
        return NULL;
    }
    result = g_dbus_proxy_call_sync(G_DBUS_PROXY(proxy), method, arguments, G_DBUS_CALL_FLAGS_NONE, timeout, NULL,
                                    &failure);
    g_object_unref(proxy);
    if (!result) {
        *error = g_strdup(failure->message);
        g_error_free(failure);
    } else if (reply && !g_variant_is_of_type(result, G_VARIANT_TYPE(reply))) {
        g_variant_unref(result);
        *error = g_strdup("an unexpected reply");
        return NULL;
    }
    return result;
}

static double since(gint64 start)
{
    return (g_get_monotonic_time() - start) / (double)G_USEC_PER_SEC;
}

/* The Windows drive of DEVICE, as mountmgr links it in dosdevices, or NULL. */
static char *drive_letter(const char *device)
{
    gint64 deadline = g_get_monotonic_time() + 3 * G_USEC_PER_SEC;

    for (;;) {
        for (char letter = 'd'; letter <= 'y'; letter++) {
            char *path = g_strdup_printf("%s/dosdevices/%c::", prefix, letter), *target = g_file_read_link(path, NULL);
            gboolean found = target && !strcmp(target, device);
            g_free(target);
            g_free(path);
            if (found)
                return g_strdup_printf("%c:", g_ascii_toupper(letter));
        }
        if (g_get_monotonic_time() >= deadline)
            return NULL;
        g_usleep(200000);
    }
}

static void reap(GPid pid, gint status, gpointer data)
{
    g_spawn_close_pid(pid);
}

static void tell_not_formatted(const char *device)
{
    char *letter = drive_letter(device);
    char *argv[] = {(char *)wine, "C:\\xp\\bin\\xptray.exe", "--not-formatted", letter, NULL};
    GPid pid;

    if (letter && g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &pid,
                                NULL))
        g_child_watch_add(pid, reap, NULL);
    g_free(letter);
}

static void mount(const char *path, const char *device)
{
    gint64 start = g_get_monotonic_time();
    char *error = NULL, *where;
    GVariant *result = call(path, FILESYSTEM, "Mount", g_variant_new("(@a{sv})", options(NULL)), "(s)", MOUNT_MS,
                            &error);

    if (result) {
        g_variant_get(result, "(s)", &where);
        say("Mounted %s at %s (%.1f s)", device, where, since(start));
        g_free(where);
        g_variant_unref(result);
    } else if (!strstr(error, "AlreadyMounted")) {
        say("%s could not be mounted: %s", device, error);
        tell_not_formatted(device);
    }
    g_free(error);
}

/* ---- the password ----------------------------------------------------------- */

static void free_waiting(Waiting *entry)
{
    g_free(entry->path);
    g_free(entry->device);
    g_free(entry->name);
    g_free(entry->size);
    g_free(entry);
}

static void tell(Dialog *d, const char *word)
{
    char *line = g_strconcat(word, "\n", NULL);
    if (d->input >= 0 && write(d->input, line, strlen(line)) < 0) {
        /* it has closed */
    }
    g_free(line);
}

/* End the dialog: tell it WORD, or kill it without one. */
static void end_dialog(const char *word)
{
    Dialog *d = dialog;

    dialog = NULL;
    dialogs++;
    if (word)
        tell(d, word);
    else
        kill(d->pid, SIGKILL);
    if (d->reader)
        g_source_remove(d->reader);
    close(d->input);
    close(d->output);
    g_child_watch_add(d->pid, reap, NULL);
    g_string_free(d->heard, TRUE);
    g_free(d->path);
    g_free(d->device);
    g_free(d);
}

/* A device went: what appears under its name is new, also a stick that is back
 * before the devices are read. */
static void forget(const char *path)
{
    GList *l = waiting.head;

    g_hash_table_remove(handled, path);
    g_hash_table_remove(asked, path);
    g_hash_table_remove(unlocked, path);
    while (l) {
        GList *next = l->next;
        if (!strcmp(((Waiting *)l->data)->path, path)) {
            free_waiting(l->data);
            g_queue_delete_link(&waiting, l);
        }
        l = next;
    }
    /* The next one is asked for once the devices are read: another partition
     * of the same stick may be going too. */
    if (dialog && !strcmp(dialog->path, path))
        end_dialog("gone");
}

static void unlock(const char *secret, gsize length)
{
    Dialog *d = dialog;
    gint64 start = g_get_monotonic_time();
    char *error = NULL;
    GVariant *key, *result;

    if (!length) {
        tell(d, "wrong");
        return;
    }
    /* The bytes as they are, as udisksctl's --key-file takes them. */
    key = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, secret, length, 1);
    result = call(d->path, ENCRYPTED, "Unlock", g_variant_new("(s@a{sv})", "", options(key)), "(o)", UNLOCK_MS,
                  &error);
    if (result) {
        say("Unlocked %s (%.1f s)", d->device, since(start));
        g_variant_unref(result);
        g_hash_table_replace(unlocked, g_strdup(d->path), g_strdup(d->device));
        end_dialog("ok");
        /* What appeared is mounted once the change is read. */
    } else if (strstr(error, "Incorrect passphrase")) {
        say("%s: incorrect password (%.1f s)", d->device, since(start));
        tell(d, "wrong");
    } else {
        say("%s could not be unlocked: %s", d->device, error);
        end_dialog("failed");
        ask();
    }
    g_free(error);
}

/* Read what the dialog says: a password to try, or that it has closed. */
static gboolean on_dialog(int fd, GIOCondition condition, gpointer data)
{
    Dialog *d = data;
    char chunk[4096], *end;
    ssize_t got = read(fd, chunk, sizeof chunk);
    guint serial = dialogs;

    if (got < 0 && errno == EAGAIN)
        return G_SOURCE_CONTINUE;
    if (got <= 0) {
        gint64 deadline = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
        int status = 0;
        pid_t done;
        char *device = g_strdup(d->device);

        d->reader = 0;
        while ((done = waitpid(d->pid, &status, WNOHANG)) == 0 && g_get_monotonic_time() < deadline)
            g_usleep(20000);
        if (done == 0) {
            kill(d->pid, SIGKILL);
            waitpid(d->pid, &status, 0);
        }
        dialog = NULL;
        dialogs++;
        close(d->input);
        close(d->output);
        g_string_free(d->heard, TRUE);
        g_free(d->path);
        g_free(d->device);
        g_free(d);
        if (WIFEXITED(status) && WEXITSTATUS(status) == 1)
            say("%s stays locked", device);
        else
            say("the password dialog of %s ended with status %d", device,
                WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status));
        g_free(device);
        ask();
        return G_SOURCE_REMOVE;
    }
    g_string_append_len(d->heard, chunk, got);
    while (serial == dialogs && dialog == d && (end = memchr(d->heard->str, '\n', d->heard->len))) {
        gsize length = end - d->heard->str;
        char *line = g_malloc(length + 1); /* the bytes as they are, NUL too */

        memcpy(line, d->heard->str, length);
        line[length] = 0;
        g_string_erase(d->heard, 0, length + 1);
        if (g_str_has_prefix(line, PASSPHRASE)) {
            gsize size = length - strlen(PASSPHRASE);
            if (size && line[strlen(PASSPHRASE) + size - 1] == '\r')
                size--;
            unlock(line + strlen(PASSPHRASE), size);
        }
        memset(line, 0, length);
        g_free(line);
    }
    return serial == dialogs && dialog == d ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* Show the dialog for the next locked device, one at a time. */
static void ask(void)
{
    Waiting *next;
    GError *error = NULL;
    Dialog *d;

    if (dialog || g_queue_is_empty(&waiting))
        return;
    next = g_queue_pop_head(&waiting);
    {
        char *argv[] = {(char *)wine, "C:\\xp\\bin\\xptray.exe", "--unlock", next->name, next->size,
                        next->quiet ? "--quiet" : NULL, NULL};
        d = g_new0(Dialog, 1);
        if (!g_spawn_async_with_pipes(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL,
                                      &d->pid, &d->input, &d->output, NULL, &error)) {
            say("no password dialog for %s: %s", next->device, error->message);
            g_error_free(error);
            g_free(d);
            free_waiting(next);
            return;
        }
    }
    say("%s is encrypted: asking for its password", next->device);
    d->path = g_strdup(next->path);
    d->device = g_strdup(next->device);
    d->heard = g_string_new(NULL);
    fcntl(d->input, F_SETFD, FD_CLOEXEC);
    fcntl(d->output, F_SETFD, FD_CLOEXEC);
    g_unix_set_fd_nonblocking(d->output, TRUE, NULL);
    d->reader = g_unix_fd_add(d->output, G_IO_IN | G_IO_HUP | G_IO_ERR, on_dialog, d);
    dialog = d;
    free_waiting(next);
}

/* ---- reading the devices ---------------------------------------------------- */

/* Mount the removable file systems that have appeared since the last time,
 * and ask for the password of the locked devices that have. */
static void reconcile(void)
{
    GPtrArray *paths = blocks();
    GHashTable *found = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);      /* fs: identity */
    GHashTable *containers = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free); /* LUKS: identity */
    GHashTable *locked = g_hash_table_new(g_str_hash, g_str_equal);
    GHashTableIter iter;
    gpointer key, value;
    GPtrArray *gone = g_ptr_array_new_with_free_func(g_free);

    for (guint i = 0; i < paths->len; i++) {
        const char *path = paths->pdata[i];
        char *usage = text(path, BLOCK, "IdUsage"), *drive;
        if (has(path, FILESYSTEM) && !strcmp(usage, "filesystem") && (drive = removable_drive(path))) {
            g_hash_table_replace(found, g_strdup(path), identity(path));
            g_free(drive);
        }
        g_free(usage);
    }
    /* What is still there as it was stays handled. */
    g_hash_table_iter_init(&iter, handled);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const char *now = g_hash_table_lookup(found, key);
        if (!now || strcmp(now, value))
            g_ptr_array_add(gone, g_strdup(key));
    }
    for (guint i = 0; i < gone->len; i++)
        g_hash_table_remove(handled, gone->pdata[i]);
    g_ptr_array_set_size(gone, 0);
    for (guint i = 0; i < paths->len; i++) {
        const char *path = paths->pdata[i];
        char *device;
        if (!g_hash_table_contains(found, path) || g_hash_table_contains(handled, path))
            continue;
        g_hash_table_replace(handled, g_strdup(path), g_strdup(g_hash_table_lookup(found, path)));
        if (!mounted(path)) {
            device = text(path, BLOCK, "Device");
            mount(path, device);
            g_free(device);
        }
    }

    /* LUKS devices on removable drives. Other encryption (BitLocker, VeraCrypt)
     * is left alone: UDisks2 cannot take its password as a key file. */
    for (guint i = 0; i < paths->len; i++) {
        const char *path = paths->pdata[i];
        char *type = text(path, BLOCK, "IdType"), *drive, *cleartext;
        if (has(path, ENCRYPTED) && !strcmp(type, "crypto_LUKS") && (drive = removable_drive(path))) {
            g_hash_table_replace(containers, g_strdup(path), identity(path));
            cleartext = object(path, ENCRYPTED, "CleartextDevice");
            if (!cleartext)
                g_hash_table_add(locked, (gpointer)path);
            g_free(cleartext);
            g_free(drive);
        }
        g_free(type);
    }
    g_hash_table_iter_init(&iter, asked);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        const char *now = g_hash_table_lookup(containers, key);
        if (!now || strcmp(now, value))
            g_ptr_array_add(gone, g_strdup(key));
    }
    for (guint i = 0; i < gone->len; i++)
        forget(gone->pdata[i]);
    for (guint i = 0; i < paths->len; i++) {
        const char *path = paths->pdata[i];
        if (!g_hash_table_contains(containers, path) || g_hash_table_contains(asked, path))
            continue;
        g_hash_table_replace(asked, g_strdup(path), g_strdup(g_hash_table_lookup(containers, path)));
        if (g_hash_table_contains(locked, path)) {
            Waiting *entry = g_new0(Waiting, 1);
            char *drive = removable_drive(path), *model = text(drive, DRIVE, "Model");
            char *label = text(path, BLOCK, "IdLabel"), *vendor = text(drive, DRIVE, "Vendor");
            entry->path = g_strdup(path);
            entry->device = text(path, BLOCK, "Device");
            /* Without a model the vendor may be a bare USB ID ("090c"): no
             * name then, and the dialog says "Removable Disk". */
            if (*label)
                entry->name = g_strdup(label);
            else if (*model)
                entry->name = *vendor ? g_strdup_printf("%s %s", vendor, model) : g_strdup(model);
            else
                entry->name = g_strdup("");
            entry->size = g_strdup_printf("%" G_GUINT64_FORMAT, number(path, BLOCK, "Size"));
            entry->quiet = !started; /* what was there at the start gets no "hardware inserted" sound */
            g_queue_push_tail(&waiting, entry);
            g_free(vendor);
            g_free(label);
            g_free(model);
            g_free(drive);
        }
    }
    started = TRUE;
    /* Unlocked by another program meanwhile. */
    for (GList *l = waiting.head; l;) {
        GList *next = l->next;
        if (!g_hash_table_contains(locked, ((Waiting *)l->data)->path)) {
            free_waiting(l->data);
            g_queue_delete_link(&waiting, l);
        }
        l = next;
    }
    if (dialog && !g_hash_table_contains(locked, dialog->path))
        end_dialog("ok");
    ask();
    g_ptr_array_unref(gone);
    g_hash_table_unref(locked);
    g_hash_table_unref(containers);
    g_hash_table_unref(found);
    g_ptr_array_unref(paths);
}

static gboolean on_quiet(gpointer data)
{
    quiet_timer = 0;
    first_change = 0;
    reconcile();
    return G_SOURCE_REMOVE;
}

/* A change: the devices are read once the changes stop, or at the latest 2 s after the first. */
static void changed(void)
{
    gint64 now = g_get_monotonic_time();
    gint64 wait_ms;

    if (!first_change)
        first_change = now;
    wait_ms = MIN(QUIET_MS, (first_change + LATEST_US - now) / 1000);
    if (quiet_timer)
        g_source_remove(quiet_timer);
    quiet_timer = g_timeout_add(MAX(wait_ms, 0), on_quiet, NULL);
}

static void on_object_removed(GDBusObjectManager *m, GDBusObject *gone, gpointer data)
{
    const char *path = g_dbus_object_get_object_path(gone);

    if (g_str_has_prefix(path, BLOCKS))
        forget(path);
    changed();
}

static void on_change(GDBusObjectManager *m, gpointer a, gpointer b, gpointer data)
{
    changed();
}

static void on_properties(GDBusObjectManagerClient *m, GDBusObjectProxy *object, GDBusProxy *proxy,
                          GVariant *properties, const char *const *invalidated, gpointer data)
{
    if (g_str_has_prefix(g_dbus_object_get_object_path(G_DBUS_OBJECT(object)), BLOCKS))
        changed();
}

static void on_owner(GObject *m, GParamSpec *spec, gpointer data)
{
    char *owner = g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(m));

    say(owner ? "UDisks2 is running" : "UDisks2 has gone");
    g_free(owner);
    changed();
}

/* ---- the end of the session ------------------------------------------------- */

/* Lock what was unlocked here, so that the next person at the computer does not find it open. */
static void close_all(void)
{
    gint64 deadline = g_get_monotonic_time() + CLOSING_US;
    GMainContext *context = g_main_context_default();

    if (dialog)
        end_dialog(NULL);
    while (g_hash_table_size(unlocked)) {
        GHashTableIter iter;
        gpointer key, value;
        GPtrArray *done = g_ptr_array_new_with_free_func(g_free);

        g_hash_table_iter_init(&iter, unlocked);
        while (g_hash_table_iter_next(&iter, &key, &value)) {
            char *cleartext = object(key, ENCRYPTED, "CleartextDevice"), *error = NULL;
            GVariant *result;
            if (!cleartext) {
                g_ptr_array_add(done, g_strdup(key));
                continue;
            }
            if (mounted(cleartext)) {
                result = call(cleartext, FILESYSTEM, "Unmount", g_variant_new("(@a{sv})", options(NULL)), NULL,
                              CLOSE_MS, &error);
                if (!result) {
                    say("%s", error);
                    g_free(error);
                    g_free(cleartext);
                    continue;
                }
                g_variant_unref(result);
            }
            result = call(key, ENCRYPTED, "Lock", g_variant_new("(@a{sv})", options(NULL)), NULL, CLOSE_MS, &error);
            if (result) {
                say("Locked %s.", (char *)value);
                g_variant_unref(result);
                g_ptr_array_add(done, g_strdup(key));
            } else {
                say("%s", error);
                g_free(error);
            }
            g_free(cleartext);
        }
        for (guint i = 0; i < done->len; i++)
            g_hash_table_remove(unlocked, done->pdata[i]);
        g_ptr_array_unref(done);
        if (g_get_monotonic_time() >= deadline)
            break;
        /* Let the changes come in. */
        for (gint64 until = g_get_monotonic_time() + 200000; g_hash_table_size(unlocked) &&
                                                             g_get_monotonic_time() < until;)
            if (!g_main_context_iteration(context, FALSE))
                g_usleep(10000);
    }
    {
        GHashTableIter iter;
        gpointer value;
        g_hash_table_iter_init(&iter, unlocked);
        while (g_hash_table_iter_next(&iter, NULL, &value))
            say("%s is left unlocked", (char *)value);
    }
}

static gboolean on_signal(gpointer data)
{
    g_main_loop_quit(loop);
    return G_SOURCE_CONTINUE; /* a second signal does not cut the locking short */
}

int main(int argc, char **argv)
{
    char *wine_option = NULL;
    GOptionEntry entries[] = {{"wine", 0, 0, G_OPTION_ARG_FILENAME, &wine_option, "the Wine to run xptray.exe with",
                               "WINE"},
                              {NULL}};
    GOptionContext *context = g_option_context_new("PREFIX");
    GError *error = NULL;

    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2 || !wine_option) {
        fprintf(stderr, "usage: removable PREFIX --wine WINE\n");
        return 2;
    }
    prefix = argv[1];
    wine = wine_option;
    signal(SIGPIPE, SIG_IGN);
    handled = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    asked = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    unlocked = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    manager = g_dbus_object_manager_client_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_NONE,
                                                            UDISKS, "/org/freedesktop/UDisks2", NULL, NULL, NULL,
                                                            NULL, &error);
    if (!manager) {
        fprintf(stderr, "removable: no UDisks2: %s\n", error->message);
        return 1;
    }
    g_signal_connect(manager, "object-added", G_CALLBACK(on_change), NULL);
    g_signal_connect(manager, "object-removed", G_CALLBACK(on_object_removed), NULL);
    g_signal_connect(manager, "interface-added", G_CALLBACK(on_change), NULL);
    g_signal_connect(manager, "interface-removed", G_CALLBACK(on_change), NULL);
    g_signal_connect(manager, "interface-proxy-properties-changed", G_CALLBACK(on_properties), NULL);
    g_signal_connect(manager, "notify::name-owner", G_CALLBACK(on_owner), NULL);
    {
        char *owner = g_dbus_object_manager_client_get_name_owner(G_DBUS_OBJECT_MANAGER_CLIENT(manager));
        if (!owner)
            say("UDisks2 is not running (the Debian package udisks2): waiting for it");
        g_free(owner);
    }
    loop = g_main_loop_new(NULL, FALSE);
    /* The end of a login session sends SIGTERM and SIGHUP together. */
    g_unix_signal_add(SIGTERM, on_signal, NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);
    g_unix_signal_add(SIGHUP, on_signal, NULL);
    reconcile();
    g_main_loop_run(loop);
    close_all();
    return 0;
}
