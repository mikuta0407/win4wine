/* Mount a disc image with UDisks2, for the shells' "Mount" on .iso files.
 *
 *   iso-mount IMAGE RESULT
 *
 * linux-launch.exe --mount-iso (session/linux-launch.c) runs it from beside
 * itself (C:\xp\bin\iso-mount, C:\xp\linux-apps\iso-mount) and waits for the
 * file RESULT: Wine gives a Windows program neither the exit status of a Unix
 * program nor its output through a pipe. RESULT is written in one piece, either
 *
 *   ok            or    error
 *   /dev/loopN          what went wrong
 *   MOUNTPOINT
 *   new or old          mounted now, or already before
 *
 * The image is attached to a loop device read-only and mounted by udisksd, so
 * Wine's mountmgr.sys, which follows UDisks2, makes it a CD drive. An image that
 * already is on a loop device is not attached a second time.
 *
 * For tests, WIN4WINE_SYS_BLOCK and WIN4WINE_MOUNTS stand for /sys/block and
 * /proc/self/mounts. bridge-wm/build.sh builds it into .local/bridge/iso-mount. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <glib.h>
#include <glob.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static GQuark refused_quark(void)
{
    return g_quark_from_static_string("iso-mount-refused");
}

/* A reason as the error's message. */
static bool refuse(GError **error, const char *format, ...) G_GNUC_PRINTF(2, 3);
static bool refuse(GError **error, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    char *message = g_strdup_vprintf(format, args);
    va_end(args);
    g_set_error_literal(error, refused_quark(), 0, message);
    g_free(message);
    return false;
}

typedef struct {
    bool done;
    GBytes *out, *err;
    GError *error;
} Result;

static void communicated(GObject *source, GAsyncResult *result, gpointer data)
{
    Result *r = data;
    g_subprocess_communicate_finish(G_SUBPROCESS(source), result, &r->out, &r->err, &r->error);
    r->done = true;
}

static gboolean time_out(gpointer cancel)
{
    g_cancellable_cancel(cancel);
    return G_SOURCE_REMOVE;
}

static char *text_of(GBytes *bytes)
{
    gsize size = 0;
    const char *data = bytes ? g_bytes_get_data(bytes, &size) : NULL;
    return g_utf8_make_valid(data ? data : "", size);
}

/* Run udisksctl COMMAND --no-user-interaction ARGS..., its output; without
 * questions: there is nobody to answer them. */
static char *udisksctl(GError **error, const char *command, ...)
{
    char **argv = g_new0(char *, 16);
    int n = 0;
    argv[n++] = g_strdup("udisksctl");
    argv[n++] = g_strdup(command);
    argv[n++] = g_strdup("--no-user-interaction");
    va_list args;
    va_start(args, command);
    for (const char *a; n < 15 && (a = va_arg(args, const char *));)
        argv[n++] = g_strdup(a);
    va_end(args);
    char *program = g_find_program_in_path("udisksctl");
    if (!program) {
        g_strfreev(argv);
        refuse(error, "UDisks2 is not installed (the Debian package udisks2).");
        return NULL;
    }
    g_free(program);
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_setenv(launcher, "LC_ALL", "C.UTF-8", TRUE);
    GError *spawn_error = NULL;
    GSubprocess *process = g_subprocess_launcher_spawnv(launcher, (const char *const *)argv, &spawn_error);
    g_object_unref(launcher);
    char *output = NULL;
    if (!process) {
        refuse(error, "%s", spawn_error->message);
        g_error_free(spawn_error);
    } else {
        GCancellable *cancel = g_cancellable_new();
        guint timer = g_timeout_add_seconds(25, time_out, cancel);
        Result r = { 0 };
        /* Nothing on its stdin: there is nobody to answer. */
        GBytes *nothing = g_bytes_new_static("", 0);
        g_subprocess_communicate_async(process, nothing, cancel, communicated, &r);
        g_bytes_unref(nothing);
        while (!r.done)
            g_main_context_iteration(NULL, TRUE);
        if (!g_cancellable_is_cancelled(cancel))
            g_source_remove(timer);
        if (r.error) {
            g_subprocess_force_exit(process);
            g_subprocess_wait(process, NULL, NULL);
            refuse(error, "UDisks2 did not answer.");
            g_error_free(r.error);
        } else {
            g_subprocess_wait(process, NULL, NULL);
            char *out = text_of(r.out), *err = text_of(r.err);
            if (g_subprocess_get_successful(process))
                output = g_strdup(out);
            else {
                /* "Error ...: GDBus.Error:org.freedesktop.UDisks2.Error.Failed: reason" */
                char *text = g_strstrip(g_strdup(*g_strstrip(err) ? err : g_strstrip(out)));
                GRegex *gdbus = g_regex_new("GDBus\\.Error:[\\w.]+: ", 0, 0, NULL);
                char *clean = g_regex_replace_literal(gdbus, text, -1, 0, "", 0, NULL);
                g_regex_unref(gdbus);
                if (*clean)
                    refuse(error, "%s", clean);
                else
                    refuse(error, "udisksctl %s failed.", command);
                g_free(clean);
                g_free(text);
            }
            g_free(out);
            g_free(err);
        }
        if (r.out)
            g_bytes_unref(r.out);
        if (r.err)
            g_bytes_unref(r.err);
        g_object_unref(cancel);
        g_object_unref(process);
    }
    g_strfreev(argv);
    return output;
}

static int loop_number(const char *path)
{
    const char *at = strstr(path, "/loop");
    const char *last = NULL;
    for (; at; at = strstr(at + 1, "/loop"))
        if (g_ascii_isdigit(at[5]))
            last = at;
    return last ? atoi(last + 5) : 0;
}

static int compare_loops(const void *a, const void *b)
{
    return loop_number(*(char *const *)a) - loop_number(*(char *const *)b);
}

static bool same_file(const char *a, const char *b)
{
    struct stat x, y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/* The loop device that already holds IMAGE, or NULL. */
static char *loop_device(const char *image)
{
    const char *base = g_getenv("WIN4WINE_SYS_BLOCK") ? g_getenv("WIN4WINE_SYS_BLOCK") : "/sys/block";
    char *pattern = g_strdup_printf("%s/loop*/loop/backing_file", base);
    glob_t found;
    char *device = NULL;
    if (glob(pattern, 0, NULL, &found) == 0) {
        qsort(found.gl_pathv, found.gl_pathc, sizeof(char *), compare_loops);
        for (size_t i = 0; i < found.gl_pathc && !device; i++) {
            char *backing;
            gsize length;
            if (!g_file_get_contents(found.gl_pathv[i], &backing, &length, NULL))
                continue;
            if (length && backing[length - 1] == '\n')
                backing[length - 1] = 0;
            if (!strcmp(backing, image) || same_file(backing, image)) {
                char **parts = g_strsplit(found.gl_pathv[i], "/", -1);
                guint count = g_strv_length(parts);
                device = g_strconcat("/dev/", parts[count - 3], NULL);
                g_strfreev(parts);
            }
            g_free(backing);
        }
        globfree(&found);
    }
    g_free(pattern);
    return device;
}

/* Spaces and the like are written as \ooo in the list of mounts. */
static char *unoctal(const char *field)
{
    GString *out = g_string_new(NULL);
    for (const char *p = field; *p; p++) {
        if (p[0] == '\\' && p[1] >= '0' && p[1] <= '7' && p[2] >= '0' && p[2] <= '7' && p[3] >= '0' && p[3] <= '7') {
            g_string_append_c(out, (char)((p[1] - '0') * 64 + (p[2] - '0') * 8 + (p[3] - '0')));
            p += 3;
        } else
            g_string_append_c(out, *p);
    }
    return g_string_free(out, FALSE);
}

/* Whether DEVICE is mounted; its mount point and file system type then. */
static bool mounted(const char *device, char **point, char **type)
{
    const char *path = g_getenv("WIN4WINE_MOUNTS") ? g_getenv("WIN4WINE_MOUNTS") : "/proc/self/mounts";
    char *text;
    if (!g_file_get_contents(path, &text, NULL, NULL))
        return false;
    char **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    bool found = false;
    for (char **l = lines; *l && !found; l++) {
        char **fields = g_strsplit_set(*l, " \t", -1);
        char *words[3];
        int n = 0;
        for (char **f = fields; *f && n < 3; f++)
            if (**f)
                words[n++] = *f;
        if (n == 3 && !strcmp(words[0], device)) {
            *point = unoctal(words[1]);
            *type = g_strdup(words[2]);
            found = true;
        }
        g_strfreev(fields);
    }
    g_strfreev(lines);
    return found;
}

static bool mount_device(const char *device, GError **error)
{
    /* Straight after loop-setup udisksd may not have looked at the disc yet. */
    for (int attempt = 0; attempt < 5; attempt++) {
        GError *failure = NULL;
        char *out = udisksctl(&failure, "mount", "-b", device, NULL);
        if (out) {
            g_free(out);
            return true;
        }
        if (!strstr(failure->message, "not a mountable filesystem")) {
            g_propagate_error(error, failure);
            return false;
        }
        g_error_free(failure);
        if (attempt == 4)
            return refuse(error, "It is not a disc image (ISO 9660 or UDF).");
        g_usleep(200000);
    }
    return false;
}

/* IMAGE mounted now or already: its device, mount point and "new" or "old". */
static bool mount(const char *path, char **device, char **point, const char **age, GError **error)
{
    char *real = realpath(path, NULL);
    char *image = real ? real : g_strdup(path);
    struct stat st;
    if (stat(image, &st)) {
        refuse(error, "%s.", g_strerror(errno));
        g_free(image);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        g_free(image);
        return refuse(error, "It is not a file.");
    }
    char *type = NULL;
    bool made = false;
    *device = loop_device(image);
    if (*device) {
        if (mounted(*device, point, &type)) {
            g_free(type);
            g_free(image);
            *age = "old";
            return true;
        }
    } else {
        /* No partitions: a hybrid image (a Linux live CD) would become several drives. */
        char *output = udisksctl(error, "loop-setup", "-r", "--no-partition-scan", "-f", image, NULL);
        if (!output) {
            g_free(image);
            return false;
        }
        GRegex *loop = g_regex_new("(/dev/loop\\d+)\\.?\\s*$", 0, 0, NULL);
        GMatchInfo *match;
        if (g_regex_match(loop, output, 0, &match))
            *device = g_match_info_fetch(match, 1);
        g_match_info_free(match);
        g_regex_unref(loop);
        if (!*device) {
            char *stripped = g_strstrip(g_strdup(output));
            refuse(error, "udisksctl did not name a loop device: %s", stripped);
            g_free(stripped);
            g_free(output);
            g_free(image);
            return false;
        }
        g_free(output);
        made = true;
    }
    g_free(image);
    bool ok = mount_device(*device, error);
    if (ok && !mounted(*device, point, &type))
        ok = refuse(error, "%s was mounted, but is not in the list of mounts.", *device);
    if (ok && strcmp(type, "iso9660") && strcmp(type, "udf")) {
        char *out = udisksctl(error, "unmount", "-b", *device, NULL);
        g_clear_pointer(point, g_free);
        ok = out ? refuse(error, "It is not a disc image (ISO 9660 or UDF).") : false;
        g_free(out);
    }
    g_free(type);
    if (!ok && made) {
        GError *failure = NULL;
        char *out = udisksctl(&failure, "loop-delete", "-b", *device, NULL);
        if (!out) {
            fprintf(stderr, "%s stays: %s\n", *device, failure->message);
            g_error_free(failure);
        }
        g_free(out);
    }
    *age = "new";
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fputs("usage: iso-mount IMAGE RESULT\n\nMount a disc image with UDisks2 and write what came of it into RESULT.\n",
              stderr);
        return 1;
    }
    /* One at a time: two double clicks must not make two drives. */
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *name = g_strdup_printf("win4wine-iso-%u.lock", (unsigned)getuid());
    char *lock_path = g_build_filename(runtime && *runtime ? runtime : g_get_tmp_dir(), name, NULL);
    int lock = open(lock_path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (lock >= 0)
        flock(lock, LOCK_EX);
    char *device = NULL, *point = NULL, *text;
    const char *age = NULL;
    GError *error = NULL;
    if (mount(argv[1], &device, &point, &age, &error))
        text = g_strdup_printf("ok\n%s\n%s\n%s\n", device, point, age);
    else
        text = g_strdup_printf("error\n%s\n", error->message);
    if (lock >= 0)
        close(lock);
    fprintf(stderr, "%s: %s", argv[1], text);
    char *temporary = g_strconcat(argv[2], ".new", NULL);
    int status = g_file_set_contents_full(temporary, text, -1, G_FILE_SET_CONTENTS_NONE, 0666, NULL) &&
                 rename(temporary, argv[2]) == 0 ? 0 : 1;
    g_free(temporary);
    g_free(text);
    g_free(device);
    g_free(point);
    g_free(lock_path);
    g_free(name);
    if (error)
        g_error_free(error);
    return status;
}
