/* Take XP's network drives off line while their computer cannot be reached.
 *
 *   netdrive-watch PREFIX
 *
 * The session runs it. A share that smb_connect.py mounted with gvfs is a link in
 * PREFIX/dosdevices/unc/SERVER/SHARE. When its server stops answering (it is
 * switched off or out of the Wi-Fi's reach), every access to the mount blocks for
 * 20 seconds before it fails, several times for what a program asks about a drive:
 * My Computer would hang for minutes. So the link is taken away, and the drive
 * fails at once, as a disconnected one does; when the server answers again, the
 * link is put back. gvfs's mount stays and reconnects by itself; where gvfs gave
 * it up, smb_connect.py (installed beside this program) mounts it again with
 * what the keyring has.
 *
 * Only a server that has answered since the watch began is taken for gone, and
 * only its SMB ports are looked at: nothing here touches the mount itself while
 * the server is away.
 *
 * For tests: --steps takes a step for each line on stdin and prints "stepped",
 * --hosts FILE looks names up in FILE's lines "NAME ADDRESS" instead of the
 * resolver, --ports A,B replaces 445 and 139, and --connect SCRIPT replaces
 * smb_connect.py.
 *
 * bridge-wm/build.sh builds it into .local/bridge/netdrive-watch.
 */
#include <errno.h>
#include <fcntl.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define INTERVAL 5
#define CONNECT_MS 3000
#define MOUNT_SECONDS 90 /* smb_connect.py itself gives gvfs 60 */

typedef struct {
    struct sockaddr_storage address;
    socklen_t length;
} Address;

typedef struct {
    char *target;
    guint letters; /* bit N: drive 'a' + N */
} Away;

static const char *prefix;
static char *hosts_file, *connect_script;
static int ports[2] = {445, 139};
static GHashTable *known; /* server: GArray of Address, when it last answered */
static GHashTable *away;  /* "SERVER/SHARE": Away */

static char *unc_path(const char *server, const char *share)
{
    return share ? g_strdup_printf("%s/dosdevices/unc/%s/%s", prefix, server, share)
                 : g_strdup_printf("%s/dosdevices/unc/%s", prefix, server);
}

static gboolean is_symlink(const char *path)
{
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
}

/* The addresses of HOST, without repeats; NULL if it is not found. */
static GArray *lookup(const char *host)
{
    GArray *found = g_array_new(FALSE, TRUE, sizeof(Address));

    if (hosts_file) {
        char *text = NULL, **lines;
        g_file_get_contents(hosts_file, &text, NULL, NULL);
        lines = g_strsplit(text ? text : "", "\n", -1);
        for (char **line = lines; *line; line++) {
            char **words = g_strsplit(*line, " ", 2);
            struct addrinfo hints = {.ai_flags = AI_NUMERICHOST, .ai_socktype = SOCK_STREAM}, *list;
            if (words[0] && words[1] && !strcmp(words[0], host) && !getaddrinfo(words[1], NULL, &hints, &list)) {
                Address a = {.length = list->ai_addrlen};
                memcpy(&a.address, list->ai_addr, list->ai_addrlen);
                g_array_append_val(found, a);
                freeaddrinfo(list);
            }
            g_strfreev(words);
        }
        g_strfreev(lines);
        g_free(text);
    } else {
        struct addrinfo hints = {.ai_socktype = SOCK_STREAM}, *list, *entry;
        if (!getaddrinfo(host, "445", &hints, &list)) {
            for (entry = list; entry; entry = entry->ai_next) {
                gboolean seen = FALSE;
                for (guint i = 0; i < found->len; i++) {
                    Address *a = &g_array_index(found, Address, i);
                    seen |= a->length == entry->ai_addrlen && !memcmp(&a->address, entry->ai_addr, a->length);
                }
                if (!seen) {
                    Address a = {.length = entry->ai_addrlen};
                    memcpy(&a.address, entry->ai_addr, entry->ai_addrlen);
                    g_array_append_val(found, a);
                }
            }
            freeaddrinfo(list);
        }
    }
    if (!found->len) {
        g_array_unref(found);
        return NULL;
    }
    return found;
}

/* The name to connect to SERVER by, as smb_connect.resolve() takes it: itself,
 * or its mDNS name SERVER.local where only that is found. */
static char *resolve(const char *server)
{
    GArray *found;
    char *local;

    if (strchr(server, '.'))
        return g_strdup(server);
    if ((found = lookup(server))) {
        g_array_unref(found);
        return g_strdup(server);
    }
    local = g_strconcat(server, ".local", NULL);
    if ((found = lookup(local))) {
        g_array_unref(found);
        return local;
    }
    g_free(local);
    return g_strdup(server);
}

static gboolean answers(const Address *a, int port)
{
    struct sockaddr_storage address = a->address;
    struct pollfd p;
    int fd, error = 0;
    socklen_t size = sizeof error;

    if (address.ss_family == AF_INET)
        ((struct sockaddr_in *)&address)->sin_port = htons(port);
    else if (address.ss_family == AF_INET6)
        ((struct sockaddr_in6 *)&address)->sin6_port = htons(port);
    else
        return FALSE;
    fd = socket(address.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return FALSE;
    if (connect(fd, (struct sockaddr *)&address, a->length) < 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return FALSE;
        }
        p.fd = fd;
        p.events = POLLOUT;
        if (poll(&p, 1, CONNECT_MS) != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error) {
            close(fd);
            return FALSE;
        }
    }
    close(fd);
    return TRUE;
}

/* 1 when SERVER answers, 0 when it does not, -1 where that was never seen. */
static int reachable(const char *server)
{
    char *name = resolve(server);
    GArray *candidates = lookup(name), *last = g_hash_table_lookup(known, server);

    g_free(name);
    if (!candidates && last)
        candidates = g_array_ref(last); /* its name may go away with it (mDNS) */
    for (int round = 0; round < 2; round++) { /* a single lost packet is no reason */
        for (guint i = 0; candidates && i < candidates->len; i++) {
            for (int p = 0; p < 2; p++) {
                if (answers(&g_array_index(candidates, Address, i), ports[p])) {
                    g_hash_table_replace(known, g_strdup(server), candidates);
                    return 1;
                }
            }
        }
        if (!g_hash_table_contains(known, server)) {
            if (candidates)
                g_array_unref(candidates);
            return -1;
        }
    }
    if (candidates)
        g_array_unref(candidates);
    return 0;
}

/* The drive letters that are on the share. */
static guint letters(const char *server, const char *share)
{
    char *expected = g_strdup_printf("unc/%s/%s", server, share);
    guint found = 0;

    for (int letter = 0; letter < 26; letter++) {
        char *path = g_strdup_printf("%s/dosdevices/%c:", prefix, 'a' + letter);
        char *target = g_file_read_link(path, NULL);
        if (target && !strcmp(target, expected))
            found |= 1u << letter;
        g_free(target);
        g_free(path);
    }
    g_free(expected);
    return found;
}

/* One at a time: smb_connect.py's connections and this watch must not race on a link. */
static int take_lock(void)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *path = g_strdup_printf("%s/win4wine-smb-%u.lock", runtime && *runtime ? runtime : g_get_tmp_dir(),
                                 (unsigned)getuid());
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);

    g_free(path);
    if (fd >= 0)
        flock(fd, LOCK_EX);
    return fd;
}

static void drop_lock(int fd)
{
    if (fd >= 0)
        close(fd);
}

static void replace_link(const char *link, const char *target)
{
    char *parent = g_path_get_dirname(link), *base = g_path_get_basename(link);
    char *temporary = g_strdup_printf("%s/.%s.new", parent, base);

    g_mkdir_with_parents(parent, 0777);
    unlink(temporary);
    if (symlink(target, temporary) == 0 && rename(temporary, link) != 0)
        unlink(temporary);
    g_free(temporary);
    g_free(base);
    g_free(parent);
}

static void take_away(const char *server, const char *share, const char *target)
{
    char *link = unc_path(server, share), *now;
    int lock = take_lock();
    Away *entry;

    now = g_file_read_link(link, NULL);
    if (!now || strcmp(now, target) || unlink(link)) { /* disconnected meanwhile */
        g_free(now);
        g_free(link);
        drop_lock(lock);
        return;
    }
    drop_lock(lock);
    g_free(now);
    g_free(link);
    entry = g_new(Away, 1);
    entry->target = g_strdup(target);
    entry->letters = letters(server, share);
    g_hash_table_replace(away, g_strdup_printf("%s/%s", server, share), entry);
    printf("\\\\%s\\%s: the computer does not answer; disconnected\n", server, share);
    fflush(stdout);
}

/* "user" or "domain" from a gvfs mount's folder name, as smb_connect.link_login() reads it. */
static char *link_login(const char *target, const char *key)
{
    const char *at = strstr(target, "smb-share:"), *end;
    char *pattern = g_strconcat(key, "=", NULL), *value = NULL;
    size_t length = strlen(pattern);

    if (at) {
        at += strlen("smb-share:");
        end = at + strcspn(at, "/");
        for (const char *field = at; field < end;) {
            const char *stop = field + strcspn(field, ",/");
            if ((size_t)(stop - field) >= length && !strncmp(field, pattern, length)) {
                char *raw = g_strndup(field + length, stop - field - length);
                value = g_uri_unescape_string(raw, NULL);
                g_free(raw);
                break;
            }
            field = *stop == ',' ? stop + 1 : end;
        }
    }
    g_free(pattern);
    return value ? value : g_strdup("");
}

/* gvfs gave the mount up: mount it again with smb_connect.py, with what the keyring has. */
static gboolean mount_again(const char *server, const char *share, const char *target)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *directory = g_strdup(runtime && *runtime ? runtime : g_get_tmp_dir());
    char *request = g_strdup_printf("%s/win4wine-netdrive-%u.request", directory, (unsigned)getpid());
    char *result = g_strdup_printf("%s/win4wine-netdrive-%u.result", directory, (unsigned)getpid());
    char *user = link_login(target, "user"), *domain = link_login(target, "domain");
    char *text = g_strdup_printf("op=mount\nresult=%s\nserver=%s\nshare=%s\nuser=%s\ndomain=%s\n", result, server,
                                 share, user, domain);
    char *reply = NULL, *argv[] = {"python3", connect_script, request, NULL};
    GError *error = NULL;
    gboolean ok = FALSE;
    char **environment = g_environ_setenv(g_get_environ(), "WINEPREFIX", prefix, TRUE);
    GPid child;
    int status;

    unlink(result);
    if (!g_file_set_contents_full(request, text, -1, G_FILE_SET_CONTENTS_NONE, 0600, &error)) {
        fprintf(stderr, "netdrive-watch: %s\n", error->message);
        g_clear_error(&error);
    } else if (!g_spawn_async(NULL, argv, environment, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, NULL,
                              NULL, &child, &error)) {
        fprintf(stderr, "netdrive-watch: %s\n", error->message);
        g_clear_error(&error);
        unlink(request);
    } else {
        gint64 deadline = g_get_monotonic_time() + MOUNT_SECONDS * G_USEC_PER_SEC;
        while (waitpid(child, &status, WNOHANG) == 0) {
            if (g_get_monotonic_time() > deadline) {
                kill(child, SIGKILL);
                waitpid(child, &status, 0);
                break;
            }
            g_usleep(100000);
        }
        g_spawn_close_pid(child);
        if (g_file_get_contents(result, &reply, NULL, NULL))
            ok = g_str_has_prefix(reply, "ok\n");
        unlink(result);
    }
    g_strfreev(environment);
    g_free(reply);
    g_free(text);
    g_free(domain);
    g_free(user);
    g_free(result);
    g_free(request);
    g_free(directory);
    return ok;
}

static void bring_back(const char *key)
{
    Away *entry = g_hash_table_lookup(away, key);
    char *server = g_strdup(key), *share = strchr(server, '/'), *link;
    int lock;

    *share++ = 0;
    link = unc_path(server, share);
    if (is_symlink(link) || (entry->letters && !(entry->letters & letters(server, share)))) {
        g_hash_table_remove(away, key); /* connected anew, or its drive disconnected */
    } else if (g_file_test(entry->target, G_FILE_TEST_IS_DIR)) {
        lock = take_lock();
        if (!is_symlink(link))
            replace_link(link, entry->target);
        drop_lock(lock);
        g_hash_table_remove(away, key);
        printf("\\\\%s\\%s: the computer answers again; connected\n", server, share);
    } else if (mount_again(server, share, entry->target)) {
        g_hash_table_remove(away, key);
        printf("\\\\%s\\%s: the computer answers again; connected\n", server, share);
    }
    fflush(stdout);
    g_free(link);
    g_free(server);
}

static void free_away(gpointer data)
{
    Away *entry = data;
    g_free(entry->target);
    g_free(entry);
}

static void step(void)
{
    GHashTable *mounted = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free); /* "S/S": target */
    GHashTable *servers = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);  /* server: 1 + state */
    char *unc = g_strdup_printf("%s/dosdevices/unc", prefix);
    GDir *top = g_dir_open(unc, 0, NULL), *inner;
    const char *server, *share;
    GHashTableIter iter;
    gpointer key, value;
    GPtrArray *keys;

    while (top && (server = g_dir_read_name(top))) {
        char *folder = unc_path(server, NULL);
        if ((inner = g_dir_open(folder, 0, NULL))) {
            while ((share = g_dir_read_name(inner))) {
                char *link, *target;
                if (share[0] == '.')
                    continue; /* a link being replaced */
                link = unc_path(server, share);
                if ((target = g_file_read_link(link, NULL)))
                    g_hash_table_replace(mounted, g_strdup_printf("%s/%s", server, share), target);
                g_free(link);
            }
            g_dir_close(inner);
        }
        g_free(folder);
    }
    if (top)
        g_dir_close(top);
    g_free(unc);

    keys = g_ptr_array_new_with_free_func(g_free);
    g_hash_table_iter_init(&iter, mounted);
    while (g_hash_table_iter_next(&iter, &key, NULL))
        g_ptr_array_add(keys, g_strdup(key));
    g_hash_table_iter_init(&iter, away);
    while (g_hash_table_iter_next(&iter, &key, NULL))
        g_ptr_array_add(keys, g_strdup(key));
    for (guint i = 0; i < keys->len; i++) {
        char *name = g_strndup(keys->pdata[i], strchr(keys->pdata[i], '/') - (char *)keys->pdata[i]);
        if (!g_hash_table_contains(servers, name))
            g_hash_table_insert(servers, g_strdup(name), GINT_TO_POINTER(2 + reachable(name)));
        g_free(name);
    }

    g_hash_table_iter_init(&iter, mounted);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        char *name = g_strdup(key), *slash = strchr(name, '/');
        *slash = 0;
        if (GPOINTER_TO_INT(g_hash_table_lookup(servers, name)) == 2)
            take_away(name, slash + 1, value);
        g_free(name);
    }
    g_ptr_array_set_size(keys, 0);
    g_hash_table_iter_init(&iter, away);
    while (g_hash_table_iter_next(&iter, &key, NULL))
        g_ptr_array_add(keys, g_strdup(key));
    for (guint i = 0; i < keys->len; i++) {
        char *name = g_strndup(keys->pdata[i], strchr(keys->pdata[i], '/') - (char *)keys->pdata[i]);
        if (GPOINTER_TO_INT(g_hash_table_lookup(servers, name)) == 3)
            bring_back(keys->pdata[i]);
        g_free(name);
    }
    g_ptr_array_unref(keys);
    g_hash_table_unref(servers);
    g_hash_table_unref(mounted);
}

int main(int argc, char **argv)
{
    gboolean steps = FALSE;
    char *port_list = NULL, *here;
    GOptionEntry options[] = {
        {"steps", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &steps, NULL, NULL},
        {"hosts", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &hosts_file, NULL, NULL},
        {"ports", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &port_list, NULL, NULL},
        {"connect", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_FILENAME, &connect_script, NULL, NULL},
        {NULL}};
    GOptionContext *context = g_option_context_new("PREFIX");
    GError *error = NULL;

    g_option_context_add_main_entries(context, options, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 2) {
        fprintf(stderr, "usage: netdrive-watch PREFIX\n");
        return 2;
    }
    prefix = argv[1];
    if (port_list && sscanf(port_list, "%d,%d", &ports[0], &ports[1]) != 2) {
        fprintf(stderr, "netdrive-watch: --ports A,B\n");
        return 2;
    }
    if (!connect_script) {
        here = g_file_read_link("/proc/self/exe", NULL);
        connect_script = g_build_filename(here ? g_path_get_dirname(here) : ".", "smb_connect.py", NULL);
        g_free(here);
    }
    known = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_array_unref);
    away = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, free_away);
    for (;;) {
        if (steps) {
            char line[64];
            if (!fgets(line, sizeof line, stdin))
                return 0;
        }
        step();
        if (steps) {
            printf("stepped\n");
            fflush(stdout);
        } else {
            sleep(INTERVAL);
        }
    }
}
