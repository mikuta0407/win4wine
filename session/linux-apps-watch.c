/* Keep the Start menu's Linux applications up to date: run a command at the
 * start and again after every change to the application directories.
 *
 *   linux-apps-watch -- COMMAND [ARGS...]
 *
 * The session runs it with .local/bridge/linux-apps (session/linux-apps.c) as
 * COMMAND, which brings the shortcuts up to date and ends; only this small
 * watch stays for the session.
 * It follows, with inotify, the "applications" directories of the XDG data
 * directories ($XDG_DATA_HOME, $XDG_DATA_DIRS) and their subdirectories, and for
 * one that does not exist yet its nearest existing parent. Package managers
 * write several files: COMMAND runs once two seconds pass without another
 * change. A COMMAND that fails is logged and run again at the next change.
 *
 * bridge-wm/build.sh builds it into .local/bridge/linux-apps-watch.
 */
#include <errno.h>
#include <glib.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/wait.h>
#include <unistd.h>

#define QUIET_MS 2000
#define EVENTS (IN_ATTRIB | IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO | IN_CREATE | IN_DELETE | \
                IN_DELETE_SELF | IN_MOVE_SELF)

static int fd;
static GHashTable *watches; /* path: watch descriptor */

/* PATH and the directories under it; a link to a directory is watched, not followed. */
static void add_tree(GHashTable *wanted, const char *path)
{
    GDir *dir = g_dir_open(path, 0, NULL);
    const char *name;

    g_hash_table_add(wanted, g_strdup(path));
    while (dir && (name = g_dir_read_name(dir))) {
        char *child = g_build_filename(path, name, NULL);
        if (g_file_test(child, G_FILE_TEST_IS_SYMLINK)) {
            if (g_file_test(child, G_FILE_TEST_IS_DIR))
                g_hash_table_add(wanted, g_strdup(child));
        } else if (g_file_test(child, G_FILE_TEST_IS_DIR)) {
            add_tree(wanted, child);
        }
        g_free(child);
    }
    if (dir)
        g_dir_close(dir);
}

/* Watch what is there now: the application directories, or their nearest parents. */
static void refresh(void)
{
    GHashTable *wanted = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    const char *home = g_getenv("XDG_DATA_HOME"), *rest = g_getenv("XDG_DATA_DIRS");
    char *own = home && *home ? g_strdup(home) : g_build_filename(g_get_home_dir(), ".local/share", NULL);
    char **bases = g_strsplit(rest && *rest ? rest : "/usr/local/share:/usr/share", ":", -1);
    GHashTableIter iter;
    gpointer key, value;
    GPtrArray *gone = g_ptr_array_new_with_free_func(g_free);

    for (int i = -1; i < 0 || bases[i]; i++) {
        const char *base = i < 0 ? own : bases[i];
        char *apps;
        if (!*base || !g_path_is_absolute(base))
            continue;
        apps = g_build_filename(base, "applications", NULL);
        if (g_file_test(apps, G_FILE_TEST_IS_DIR)) {
            add_tree(wanted, apps);
        } else {
            char *parent = g_strdup(apps);
            while (!g_file_test(parent, G_FILE_TEST_IS_DIR) && strcmp(parent, "/")) {
                char *up = g_path_get_dirname(parent);
                g_free(parent);
                parent = up;
            }
            g_hash_table_add(wanted, parent);
        }
        g_free(apps);
    }
    g_hash_table_iter_init(&iter, wanted);
    while (g_hash_table_iter_next(&iter, &key, NULL)) {
        if (!g_hash_table_contains(watches, key)) {
            int descriptor = inotify_add_watch(fd, key, EVENTS);
            if (descriptor >= 0)
                g_hash_table_insert(watches, g_strdup(key), GINT_TO_POINTER(descriptor));
        }
    }
    g_hash_table_iter_init(&iter, watches);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        if (!g_hash_table_contains(wanted, key)) {
            inotify_rm_watch(fd, GPOINTER_TO_INT(value));
            g_ptr_array_add(gone, g_strdup(key));
        }
    }
    for (guint i = 0; i < gone->len; i++)
        g_hash_table_remove(watches, gone->pdata[i]);
    g_ptr_array_unref(gone);
    g_strfreev(bases);
    g_free(own);
    g_hash_table_unref(wanted);
}

static void drain(void)
{
    char buffer[65536];
    while (read(fd, buffer, sizeof buffer) > 0)
        ;
}

/* Block until a change, then until QUIET_MS pass without another. */
static void wait_for_changes(void)
{
    struct pollfd p = {.fd = fd, .events = POLLIN};

    while (poll(&p, 1, -1) < 0 && errno == EINTR)
        ;
    drain();
    while (poll(&p, 1, QUIET_MS) > 0)
        drain();
}

static void run(char **command)
{
    GError *error = NULL;
    int status;

    if (!g_spawn_sync(NULL, command, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_CHILD_INHERITS_STDIN, NULL, NULL, NULL,
                      NULL, &status, &error)) {
        fprintf(stderr, "linux-apps-watch: %s\n", error->message);
        g_error_free(error);
    } else if (!g_spawn_check_wait_status(status, &error)) {
        fprintf(stderr, "linux-apps-watch: %s: %s\n", command[0], error->message);
        g_error_free(error);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3 || strcmp(argv[1], "--")) {
        fprintf(stderr, "usage: linux-apps-watch -- COMMAND [ARGS...]\n");
        return 2;
    }
    setvbuf(stderr, NULL, _IONBF, 0);
    fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0) {
        perror("linux-apps-watch: inotify");
        return 1;
    }
    watches = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    refresh();
    for (;;) {
        run(argv + 2);
        wait_for_changes();
        refresh();
    }
}
