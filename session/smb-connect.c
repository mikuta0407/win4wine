/* Mount and unmount SMB shares with gvfs, for XP's network drives.
 *
 *   smb-connect REQUEST
 *
 * win4wine's network provider (xp-explorer/helpers/linuxnp.c) runs it as
 * C:\xp\bin\smb-connect, and so does the watch over the drives
 * (session/netdrive-watch.c). REQUEST is a file it wrote into the user's
 * runtime directory, of UTF-8 lines "key=value"; it is deleted as soon as it
 * is read, since it may hold a password, which so never is on a command line:
 *
 *   op=mount, op=unmount or op=list
 *   result=FILE            where the answer goes
 *   server=, share=        of \\server\share (a list has no share)
 *   user=, domain=         to connect as; without them, as a guest
 *   password=              without it, only the keyring's passwords are tried
 *   save=1                 keep the password in the keyring ("Reconnect at logon")
 *   force=1                unmount although files are open
 *
 * Unmounting is refused while a program has a file open on the share, unless
 * forced: gvfs unmounts all the same, and XP asks first.
 *
 * A mounted share is linked as $WINEPREFIX/dosdevices/unc/SERVER/SHARE, where
 * Wine resolves \\SERVER\SHARE. The result is written in one piece, either
 *
 *   ok                        or    error
 *   unc/SERVER/SHARE (mount)        a Windows error code
 *   name<TAB>comment... (list)      what went wrong
 *
 * For tests: --check reads calls of its functions as JSON lines on its input
 * ({"f": NAME, "a": [ARGUMENTS]}) and answers each with a JSON line; with
 * WIN4WINE_SMB_GVFS=PROGRAM no name is looked up and PROGRAM stands for gvfs:
 * it gets one argument, ["mount", URI, USER, DOMAIN, PASSWORD or null, SAVE],
 * ["list", ...the same] or ["unmount", PATH, FORCE], and prints {"path": ...},
 * {"shares": [[NAME, COMMENT], ...]}, {} or {"error": [CODE, MESSAGE]}.
 *
 * bridge-wm/build.sh builds it into .local/bridge/smb-connect. */
#define _GNU_SOURCE
#include "request.h"
#include "w4w.h"

#include <dirent.h>
#include <errno.h>
#include <gio/gio.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* Windows' error codes. */
#define ACCESS_DENIED 5
#define BAD_NETPATH 53
#define UNEXP_NET_ERR ERROR_UNEXP_NET_ERR
#define BAD_NET_NAME 67
#define INVALID_PARAMETER ERROR_INVALID_PARAMETER
#define NO_NETWORK 1222
#define SESSION_CREDENTIAL_CONFLICT 1219
#define LOGON_FAILURE 1326
#define NOT_CONNECTED 2250
#define OPEN_FILES 2401

/* Within the minute and a half linuxnp.dll waits. */
#define MOUNT_SECONDS 60
#define UNMOUNT_SECONDS 30
#define LIST_SECONDS 30
/* What linuxnp.dll reads of a list of shares. */
#define MAX_SHARES 200
#define COMMENT_CHARS 80
/* Who asks for a server's shares without a user name. Browsing has no anonymous
 * logon in gvfs, and takes no empty password: a server that lets guests in
 * (Samba's "map to guest = Bad User", Windows' Guest account) takes a name it
 * does not know for a guest. */
#define GUEST "win4wine-guest"
/* How long a share just mounted may take to answer: gvfsd-fuse gives I/O errors
 * for some 2 s after the same share was unmounted. */
#define SETTLE_SECONDS 5

/* NAME, a server or a share, is one component of a path. */
static bool check_name(const char *name, Refusal *why)
{
    bool bad = !*name || !strcmp(name, ".") || !strcmp(name, "..");
    for (const unsigned char *c = (const unsigned char *)name; *c && !bad; c++)
        bad = *c < 0x20 || strchr("\\/:*?\"<>|", *c);
    if (!bad)
        return true;
    char *shown = py_repr(name);
    refuse(why, BAD_NET_NAME, "Not a name of a server or share: %s", shown);
    g_free(shown);
    return false;
}

static gint compare_names(gconstpointer a, gconstpointer b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The entry of FOLDER that is NAME in any case, as Windows reads names, or NAME. */
static char *existing(const char *folder, const char *name)
{
    GDir *dir = g_dir_open(folder, 0, NULL);
    if (!dir)
        return g_strdup(name);
    GPtrArray *entries = g_ptr_array_new_with_free_func(g_free);
    for (const char *entry; (entry = g_dir_read_name(dir));)
        g_ptr_array_add(entries, g_strdup(entry));
    g_dir_close(dir);
    g_ptr_array_sort(entries, compare_names);
    char *found = NULL;
    for (guint i = 0; i < entries->len && !found; i++)
        if (!strcmp(entries->pdata[i], name))
            found = g_strdup(name);
    for (guint i = 0; i < entries->len && !found; i++)
        if (same_folded(entries->pdata[i], name))
            found = g_strdup(entries->pdata[i]);
    g_ptr_array_free(entries, TRUE);
    return found ? found : g_strdup(name);
}

/* The link's path and "unc/SERVER/SHARE" of \\server\share in PREFIX, in the
 * spelling of what is there already. */
static void unc_names(const char *prefix, const char *server, const char *share, char **link, char **relative)
{
    char *unc = g_build_filename(prefix, "dosdevices/unc", NULL);
    char *there = existing(unc, server), *folder = g_build_filename(unc, there, NULL);
    char *name = existing(folder, share);
    *link = g_build_filename(folder, name, NULL);
    *relative = g_strdup_printf("unc/%s/%s", there, name);
    g_free(name);
    g_free(folder);
    g_free(there);
    g_free(unc);
}

/* The "user" or "domain" a gvfs mount's folder name holds ("" without one, as
 * for a guest). */
static char *link_login(const char *target, const char *key)
{
    char *pattern = g_strdup_printf("smb-share:(?:[^/]*,)?%s=([^,/]*)", key), *value = NULL;
    GRegex *regex = g_regex_new(pattern, G_REGEX_RAW, 0, NULL);
    GMatchInfo *match = NULL;
    if (regex && g_regex_match(regex, target, 0, &match)) {
        char *found = g_match_info_fetch(match, 1);
        char *plain = g_uri_unescape_string(found, NULL);
        /* A %00 or what is no UTF-8: as it stands. */
        value = plain && g_utf8_validate(plain, -1, NULL) ? g_strdup(plain) : g_strdup(found);
        g_free(plain);
        g_free(found);
    }
    if (match)
        g_match_info_free(match);
    if (regex)
        g_regex_unref(regex);
    g_free(pattern);
    return value ? value : g_strdup("");
}

/* Whether a process of the user's has a file below PATH open. Folders do not
 * count: Explorer holds the ones its windows show. */
static bool open_files(const char *path)
{
    size_t length = strlen(path);
    while (length && path[length - 1] == '/')
        length--;
    char *prefix = g_strdup_printf("%.*s/", (int)length, path);
    bool found = false;
    DIR *proc = opendir("/proc");
    for (struct dirent *process; !found && proc && (process = readdir(proc));) {
        if (!g_ascii_isdigit(process->d_name[0]) || strspn(process->d_name, "0123456789") != strlen(process->d_name))
            continue;
        char *folder = g_strdup_printf("/proc/%s/fd", process->d_name);
        DIR *descriptors = opendir(folder);   /* NULL: another user's, or gone */
        for (struct dirent *fd; !found && descriptors && (fd = readdir(descriptors));) {
            if (fd->d_name[0] == '.')
                continue;
            char *name = g_strdup_printf("%s/%s", folder, fd->d_name);
            char *target = g_file_read_link(name, NULL);
            struct stat st;
            found = target && g_str_has_prefix(target, prefix) && !stat(name, &st) && S_ISREG(st.st_mode);
            g_free(target);
            g_free(name);
        }
        if (descriptors)
            closedir(descriptors);
        g_free(folder);
    }
    if (proc)
        closedir(proc);
    g_free(prefix);
    return found;
}

static bool looked_up(const char *name, void *data)
{
    (void)data;
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM, .ai_flags = AI_IDN }, *found = NULL;
    if (getaddrinfo(name, "445", &hints, &found))
        return false;
    freeaddrinfo(found);
    return true;
}

/* The name to connect to SERVER by: itself, or its mDNS name (SERVER.local, as
 * Linux and macOS computers answer to) where only that is known. Names that
 * neither finds are left to Samba, which also asks by NetBIOS. */
static char *resolve(const char *server, bool (*lookup)(const char *name, void *data), void *data)
{
    if (lookup(server, data))
        return g_strdup(server);
    if (!strchr(server, '.')) {
        char *local = g_strconcat(server, ".local", NULL);
        if (lookup(local, data))
            return local;
        g_free(local);
    }
    return g_strdup(server);
}

static void quote(GString *out, const char *text)
{
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        if (g_ascii_isalnum(*c) || strchr("_.-~", *c))
            g_string_append_c(out, *c);
        else
            g_string_append_printf(out, "%%%02X", *c);
    }
}

static char *smb_uri(const char *host, const char *share, const char *user, const char *domain)
{
    GString *uri = g_string_new("smb://");
    if (*user) {
        if (*domain) {
            quote(uri, domain);
            g_string_append_c(uri, ';');
        }
        quote(uri, user);
        g_string_append_c(uri, '@');
    }
    quote(uri, host);
    g_string_append_c(uri, '/');
    quote(uri, share);
    return g_string_free(uri, FALSE);
}

/* The Windows error of a failed mount: GIO's error NAME (G_IO_ERROR's nick)
 * and MESSAGE, and whether the server had ASKED for a password. */
static int error_code(const char *name, const char *message, bool asked)
{
    static const struct { const char *name; int code; } gio[] = {
        { "permission-denied", ACCESS_DENIED },
        { "host-not-found", BAD_NETPATH },
        { "host-unreachable", BAD_NETPATH },
        { "network-unreachable", BAD_NETPATH },
        { "connection-refused", BAD_NETPATH },
        { "timed-out", BAD_NETPATH },
        { "cancelled", BAD_NETPATH },
        { "not-connected", BAD_NETPATH },
        { "not-found", BAD_NET_NAME },
        { "busy", OPEN_FILES },
        /* GIO without gvfs: no session bus, or gvfs-backends is not installed. */
        { "not-supported", NO_NETWORK },
    };
    /* What gvfsd-smb only says in words: errno's texts, in the session's
     * language. In another than English they fall through to the last line. */
    static const struct { const char *text; int code; } words[] = {
        { "Connection refused", BAD_NETPATH }, { "No route to host", BAD_NETPATH },
        /* A name nothing resolves. */
        { "Invalid argument", BAD_NETPATH },
        { "timed out", BAD_NETPATH }, { "Network is unreachable", BAD_NETPATH },
        { "Host is down", BAD_NETPATH }, { "No such file or directory", BAD_NET_NAME },
        { "Permission denied", ACCESS_DENIED },
    };
    if (!strcmp(name, "failed-handled") && asked)
        return LOGON_FAILURE;
    for (size_t i = 0; i < G_N_ELEMENTS(gio); i++)
        if (!strcmp(gio[i].name, name))
            return gio[i].code;
    for (size_t i = 0; i < G_N_ELEMENTS(words); i++)
        if (strstr(message, words[i].text))
            return words[i].code;
    return asked ? LOGON_FAILURE : BAD_NETPATH;
}

/* How wait_for_answer asks: the errno of a stat (0 when it answers), the time
 * and a pause. */
typedef struct {
    int (*stat)(const char *path, void *data);
    double (*clock)(void *data);
    void (*sleep)(double seconds, void *data);
    void *data;
} Asking;

static int real_stat(const char *path, void *data)
{
    (void)data;
    struct stat st;
    return stat(path, &st) ? errno : 0;
}

static double real_clock(void *data)
{
    (void)data;
    return monotonic();
}

static void real_sleep(double seconds, void *data)
{
    (void)data;
    g_usleep((gulong)(seconds * G_USEC_PER_SEC));
}

/* Wait until the share mounted at PATH answers. One whose server has gone
 * stays mounted ("already mounted"), and is not one to link. */
static bool wait_for_answer(const char *path, const Asking *ask, Refusal *why)
{
    char *probe = g_build_filename(path, ".win4wine-probe", NULL);
    double start = ask->clock(ask->data);
    for (;;) {
        /* The folder itself may be answered without the server: ask for a
         * file, first, so that a dead share costs one timeout. What the server
         * says of a name that is not on the share, or not to be seen, is an
         * answer all the same. */
        int failed = ask->stat(probe, ask->data);
        if (!failed || failed == ENOENT || failed == EACCES || failed == EPERM)
            failed = ask->stat(path, ask->data);
        if (!failed) {
            g_free(probe);
            return true;
        }
        if (ask->clock(ask->data) - start >= SETTLE_SECONDS) {
            g_free(probe);
            return refuse(why, BAD_NETPATH, "The share does not answer: %s", g_strerror(failed));
        }
        ask->sleep(0.25, ask->data);
    }
}

/* gvfs through GIO, one operation at a time in a main loop of its own ------------ */

typedef struct {
    GMainLoop *loop;
    GCancellable *cancellable;
    GAsyncResult *result;
    guint timer;
} Wait;

static gboolean wait_expired(gpointer data)
{
    Wait *wait = data;
    wait->timer = 0;
    g_cancellable_cancel(wait->cancellable);
    return G_SOURCE_REMOVE;
}

/* An operation that gets SECONDS: start it with wait->cancellable, wait_done
 * and the wait, then wait_run. */
static Wait *wait_new(int seconds)
{
    Wait *wait = g_new0(Wait, 1);
    wait->loop = g_main_loop_new(NULL, FALSE);
    wait->cancellable = g_cancellable_new();
    wait->timer = g_timeout_add_seconds(seconds, wait_expired, wait);
    return wait;
}

static void wait_done(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    Wait *wait = data;
    wait->result = g_object_ref(result);
    g_main_loop_quit(wait->loop);
}

static GAsyncResult *wait_run(Wait *wait)
{
    g_main_loop_run(wait->loop);
    if (wait->timer)
        g_source_remove(wait->timer);
    wait->timer = 0;
    return wait->result;
}

static void wait_free(Wait *wait)
{
    if (wait->result)
        g_object_unref(wait->result);
    g_object_unref(wait->cancellable);
    g_main_loop_unref(wait->loop);
    g_free(wait);
}

/* "connection-refused" and the like, of a GError. */
static const char *error_name(const GError *error)
{
    if (error->domain != G_IO_ERROR)
        return "";
    GEnumClass *names = g_type_class_ref(G_TYPE_IO_ERROR_ENUM);
    GEnumValue *value = g_enum_get_value(names, error->code);
    const char *name = value ? value->value_nick : "";
    g_type_class_unref(names);
    return name;
}

typedef struct {
    const char *user, *domain, *password;   /* password NULL: none given */
    GPasswordSave save;
    bool guest;
    int asked;
} Login;

static void ask_password(GMountOperation *operation, const char *message, const char *default_user,
                         const char *default_domain, GAskPasswordFlags flags, gpointer data)
{
    (void)message;
    (void)default_user;
    Login *login = data;
    GMountOperationResult reply = G_MOUNT_OPERATION_ABORTED;
    /* Asked again, what was given is wrong. */
    if (++login->asked == 1) {
        if (*login->user && login->password) {
            g_mount_operation_set_username(operation, login->user);
            g_mount_operation_set_domain(operation, *login->domain ? login->domain : default_domain);
            g_mount_operation_set_password(operation, login->password);
            g_mount_operation_set_password_save(operation, login->save);
            reply = G_MOUNT_OPERATION_HANDLED;
        } else if (!*login->user && !login->password && (flags & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED)) {
            g_mount_operation_set_anonymous(operation, TRUE);
            reply = G_MOUNT_OPERATION_HANDLED;
        } else if (!*login->user && !login->password && login->guest) {
            g_mount_operation_set_username(operation, GUEST);
            g_mount_operation_set_domain(operation, default_domain);
            g_mount_operation_set_password(operation, GUEST);
            g_mount_operation_set_password_save(operation, G_PASSWORD_SAVE_NEVER);
            reply = G_MOUNT_OPERATION_HANDLED;
        }
    }
    g_mount_operation_reply(operation, reply);
}

/* Mount what URI is on, unless it is mounted already; its GFile, or NULL. SAVE
 * is how long to keep a password. With GUEST, a server that asks who is there,
 * and takes no anonymous logon, is told GUEST. */
static GFile *attach(const char *uri, const char *user, const char *domain, const char *password,
                     GPasswordSave save, bool guest, Refusal *why)
{
    Login login = { user, domain, password, save, guest, 0 };
    GMountOperation *operation = g_mount_operation_new();
    g_signal_connect(operation, "ask-password", G_CALLBACK(ask_password), &login);
    GFile *file = g_file_new_for_uri(uri);
    Wait *wait = wait_new(MOUNT_SECONDS);
    g_file_mount_enclosing_volume(file, G_MOUNT_MOUNT_NONE, operation, wait->cancellable, wait_done, wait);
    GError *error = NULL;
    if (!g_file_mount_enclosing_volume_finish(file, wait_run(wait), &error) &&
        strcmp(error_name(error), "already-mounted")) {
        refuse(why, error_code(error_name(error), error->message, login.asked > 0), "%s", error->message);
        g_clear_object(&file);
    }
    g_clear_error(&error);
    wait_free(wait);
    g_object_unref(operation);
    return file;
}

static const Asking REAL = { real_stat, real_clock, real_sleep, NULL };

/* The local path of the share at URI, mounted now or already; NULL with WHY. */
static char *gvfs_mount(const char *uri, const char *user, const char *domain, const char *password, bool save,
                        Refusal *why)
{
    GFile *file = attach(uri, user, domain, password, save ? G_PASSWORD_SAVE_PERMANENTLY : G_PASSWORD_SAVE_NEVER,
                         false, why);
    if (!file)
        return NULL;
    GError *error = NULL;
    GMount *mount = g_file_find_enclosing_mount(file, NULL, &error);
    g_object_unref(file);
    if (!mount) {
        refuse(why, UNEXP_NET_ERR, "%s", error->message);
        g_error_free(error);
        return NULL;
    }
    GFile *root = g_mount_get_root(mount);
    char *path = g_file_get_path(root);
    g_object_unref(root);
    g_object_unref(mount);
    if (!path || !*path) {
        g_free(path);
        refuse(why, NO_NETWORK, "The share has no local path: is gvfs-fuse installed?");
        return NULL;
    }
    if (!wait_for_answer(path, &REAL, why)) {
        g_free(path);
        return NULL;
    }
    return path;
}

typedef struct {
    char *name, *comment;
} Share;

static void share_free(Share *share)
{
    g_free(share->name);
    g_free(share->comment);
    g_free(share);
}

/* The shares of the server at URI, or NULL with WHY. A password given is kept
 * for the session, so that opening a share asks for none. */
static GPtrArray *gvfs_list(const char *uri, const char *user, const char *domain, const char *password, bool save,
                            Refusal *why)
{
    GFile *file = attach(uri, user, domain, password, save ? G_PASSWORD_SAVE_PERMANENTLY : G_PASSWORD_SAVE_FOR_SESSION,
                         true, why);
    if (!file)
        return NULL;
    GPtrArray *found = g_ptr_array_new_with_free_func((GDestroyNotify)share_free);
    GError *error = NULL;
    Wait *wait = wait_new(LIST_SECONDS);
    g_file_enumerate_children_async(file, "standard::display-name,smb::comment", G_FILE_QUERY_INFO_NONE,
                                    G_PRIORITY_DEFAULT, wait->cancellable, wait_done, wait);
    GFileEnumerator *children = g_file_enumerate_children_finish(file, wait_run(wait), &error);
    wait_free(wait);
    while (children) {
        wait = wait_new(LIST_SECONDS);
        g_file_enumerator_next_files_async(children, 100, G_PRIORITY_DEFAULT, wait->cancellable, wait_done, wait);
        GList *some = g_file_enumerator_next_files_finish(children, wait_run(wait), &error);
        wait_free(wait);
        if (!some)
            break;
        for (GList *item = some; item; item = item->next) {
            GFileInfo *info = item->data;
            Share *share = g_new0(Share, 1);
            const char *comment = g_file_info_get_attribute_string(info, "smb::comment");
            share->name = g_strdup(g_file_info_get_display_name(info));
            share->comment = g_strdup(comment ? comment : "");
            g_ptr_array_add(found, share);
        }
        g_list_free_full(some, g_object_unref);
    }
    if (children)
        g_object_unref(children);
    g_object_unref(file);
    if (error) {
        refuse(why, error_code(error_name(error), error->message, false), "%s", error->message);
        g_error_free(error);
        g_ptr_array_free(found, TRUE);
        return NULL;
    }
    return found;
}

static void show_processes(GMountOperation *operation, const char *message, GArray *processes, GStrv choices,
                           gpointer data)
{
    (void)message;
    (void)processes;
    (void)choices;
    (void)data;
    /* gvfs asks about the programs that keep it busy: leave it mounted. */
    g_mount_operation_reply(operation, G_MOUNT_OPERATION_ABORTED);
}

/* Unmount the gvfs mount of the local PATH, if there still is one. */
static bool gvfs_unmount(const char *path, bool force, Refusal *why)
{
    GFile *file = g_file_new_for_path(path);
    GMount *mount = g_file_find_enclosing_mount(file, NULL, NULL);
    g_object_unref(file);
    if (!mount)
        return true;
    GMountOperation *operation = g_mount_operation_new();
    g_signal_connect(operation, "show-processes", G_CALLBACK(show_processes), NULL);
    Wait *wait = wait_new(UNMOUNT_SECONDS);
    g_mount_unmount_with_operation(mount, force ? G_MOUNT_UNMOUNT_FORCE : G_MOUNT_UNMOUNT_NONE, operation,
                                   wait->cancellable, wait_done, wait);
    GError *error = NULL;
    bool ok = g_mount_unmount_with_operation_finish(mount, wait_run(wait), &error);
    if (!ok) {
        const char *name = error_name(error);
        if (!strcmp(name, "not-mounted"))
            ok = true;
        else
            refuse(why, !strcmp(name, "busy") || !strcmp(name, "failed-handled") ? OPEN_FILES : UNEXP_NET_ERR, "%s",
                   error->message);
        g_error_free(error);
    }
    wait_free(wait);
    g_object_unref(operation);
    g_object_unref(mount);
    return ok;
}

/* gvfs' stand-in for tests (WIN4WINE_SMB_GVFS): its answer, or NULL with WHY. */
static Json *stand_in(const char *program, const char *call, Refusal *why)
{
    char *argv[] = { (char *)program, (char *)call, NULL };
    char *out = NULL, *err = NULL;
    int status = run_capture(argv, 30, &out, &err);
    Json *answer = status == 0 ? json_parse(out, NULL) : NULL;
    Json *error = answer ? json_get(answer, "error") : NULL;
    if (!answer || answer->type != J_OBJECT)
        refuse(why, UNEXP_NET_ERR, "gvfs' stand-in: %s", err && *err ? err : "no answer");
    else if (error && error->type == J_ARRAY && error->items->len == 2) {
        Json *code = error->items->pdata[0], *message = error->items->pdata[1];
        refuse(why, (int)code->number, "%s", message->type == J_STRING ? message->string : "");
    } else {
        g_free(out);
        g_free(err);
        return answer;
    }
    json_free(answer);
    g_free(out);
    g_free(err);
    return NULL;
}

static char *login_call(const char *verb, const char *uri, const char *user, const char *domain,
                        const char *password, bool save)
{
    GString *call = g_string_new("[");
    json_quote(call, verb);
    g_string_append(call, ", ");
    json_quote(call, uri);
    g_string_append(call, ", ");
    json_quote(call, user);
    g_string_append(call, ", ");
    json_quote(call, domain);
    g_string_append(call, ", ");
    if (password)
        json_quote(call, password);
    else
        g_string_append(call, "null");
    g_string_append_printf(call, ", %s]", save ? "true" : "false");
    return g_string_free(call, FALSE);
}

/* Mounting, listing and unmounting, by gvfs or its stand-in. */

static const char *fake(void)
{
    const char *program = g_getenv("WIN4WINE_SMB_GVFS");
    return program && *program ? program : NULL;
}

static char *do_mount(const char *uri, const char *user, const char *domain, const char *password, bool save,
                      Refusal *why)
{
    if (!fake())
        return gvfs_mount(uri, user, domain, password, save, why);
    char *call = login_call("mount", uri, user, domain, password, save);
    Json *answer = stand_in(fake(), call, why);
    g_free(call);
    char *path = answer ? g_strdup(json_str(answer, "path", "")) : NULL;
    json_free(answer);
    return path;
}

static GPtrArray *do_list(const char *uri, const char *user, const char *domain, const char *password, bool save,
                          Refusal *why)
{
    if (!fake())
        return gvfs_list(uri, user, domain, password, save, why);
    char *call = login_call("list", uri, user, domain, password, save);
    Json *answer = stand_in(fake(), call, why);
    g_free(call);
    if (!answer)
        return NULL;
    GPtrArray *found = g_ptr_array_new_with_free_func((GDestroyNotify)share_free);
    Json *shares = json_get(answer, "shares");
    for (guint i = 0; shares && shares->type == J_ARRAY && i < shares->items->len; i++) {
        Json *pair = shares->items->pdata[i];
        if (pair->type != J_ARRAY || pair->items->len != 2)
            continue;
        Json *name = pair->items->pdata[0], *comment = pair->items->pdata[1];
        Share *share = g_new0(Share, 1);
        share->name = g_strdup(name->type == J_STRING ? name->string : "");
        share->comment = g_strdup(comment->type == J_STRING ? comment->string : "");
        g_ptr_array_add(found, share);
    }
    json_free(answer);
    return found;
}

static bool do_unmount(const char *path, bool force, Refusal *why)
{
    if (!fake())
        return gvfs_unmount(path, force, why);
    GString *call = g_string_new("[\"unmount\", ");
    json_quote(call, path);
    g_string_append_printf(call, ", %s]", force ? "true" : "false");
    Json *answer = stand_in(fake(), call->str, why);
    g_string_free(call, TRUE);
    bool ok = answer != NULL;
    json_free(answer);
    return ok;
}

static char *server_name(const char *server)
{
    return fake() ? g_strdup(server) : resolve(server, looked_up, NULL);
}

/* The requests -------------------------------------------------------------------- */

static bool replace_link(const char *link, const char *target, Refusal *why)
{
    char *folder = g_path_get_dirname(link), *name = g_path_get_basename(link);
    char *temporary = g_strdup_printf("%s/.%s.new", folder, name);
    g_mkdir_with_parents(folder, 0777);
    unlink(temporary);
    bool ok = !symlink(target, temporary) && !rename(temporary, link);
    if (!ok)
        refuse(why, UNEXP_NET_ERR, "OSError: %s: %s", link, g_strerror(errno));
    g_free(temporary);
    g_free(name);
    g_free(folder);
    return ok;
}

/* Mount the request's share and link it; "unc/SERVER/SHARE". */
static bool mount_share(GHashTable *request, const char *prefix, char **reply, Refusal *why)
{
    const char *server = request_text(request, "server"), *share = request_text(request, "share");
    const char *user = request_text(request, "user"), *domain = request_text(request, "domain");
    if (!check_name(server, why) || !check_name(share, why))
        return false;
    char *link, *relative;
    unc_names(prefix, server, share, &link, &relative);
    /* One user per share: the link is the same for all of them. */
    char *target = g_file_read_link(link, NULL);
    bool ok = true;
    if (target && g_file_test(link, G_FILE_TEST_EXISTS) && *user) {
        char *login = link_login(target, "user");
        if (!same_folded(login, user))
            ok = refuse(why, SESSION_CREDENTIAL_CONFLICT, "\\\\%s\\%s is connected with another user name.", server,
                        share);
        g_free(login);
    }
    g_free(target);
    if (ok) {
        char *host = server_name(server), *uri = smb_uri(host, share, user, domain);
        char *path = do_mount(uri, user, domain, request_get(request, "password"),
                              !strcmp(request_text(request, "save"), "1"), why);
        ok = path && replace_link(link, path, why);
        g_free(path);
        g_free(uri);
        g_free(host);
    }
    if (ok)
        *reply = g_strdup(relative);
    g_free(relative);
    g_free(link);
    return ok;
}

static gint compare_shares(gconstpointer a, gconstpointer b)
{
    char *x = fold((*(Share *const *)a)->name), *y = fold((*(Share *const *)b)->name);
    int order = strcmp(x, y);
    g_free(x);
    g_free(y);
    return order;
}

/* The result's lines "name<TAB>comment" of SHARES, without what cannot be a
 * share's name or is hidden ("$" at the end). */
static char *share_lines(GPtrArray *shares)
{
    GString *lines = g_string_new(NULL);
    int count = 0;
    g_ptr_array_sort(shares, compare_shares);
    for (guint i = 0; i < shares->len && count < MAX_SHARES; i++) {
        Share *share = shares->pdata[i];
        if (!check_name(share->name, NULL) || g_str_has_suffix(share->name, "$"))
            continue;
        /* What can be printed of the comment, on one line. */
        GString *kept = g_string_new(NULL);
        for (const char *p = share->comment; *p; p = g_utf8_next_char(p)) {
            gunichar c = g_utf8_get_char(p);
            GUnicodeType t = g_unichar_type(c);
            bool printable = c == ' ' || !(t == G_UNICODE_CONTROL || t == G_UNICODE_FORMAT ||
                                           t == G_UNICODE_SURROGATE || t == G_UNICODE_PRIVATE_USE ||
                                           t == G_UNICODE_UNASSIGNED || t == G_UNICODE_SPACE_SEPARATOR ||
                                           t == G_UNICODE_LINE_SEPARATOR || t == G_UNICODE_PARAGRAPH_SEPARATOR);
            if (printable || py_space(c))
                g_string_append_unichar(kept, c);
        }
        char *comment = join_words(kept->str), *end = comment;
        g_string_free(kept, TRUE);
        for (int n = 0; n < COMMENT_CHARS && *end; n++)
            end = g_utf8_next_char(end);
        g_string_append_printf(lines, "%s%s\t%.*s", count++ ? "\n" : "", share->name, (int)(end - comment), comment);
        g_free(comment);
    }
    return g_string_free(lines, FALSE);
}

/* The shares of the request's server, as share_lines gives them. */
static bool browse(GHashTable *request, const char *prefix, char **reply, Refusal *why)
{
    (void)prefix;
    const char *server = request_text(request, "server");
    if (!check_name(server, why))
        return false;
    /* The user is not part of the address: the next listing, asked for without
     * one, then finds this mount of the server. */
    char *host = server_name(server), *uri = smb_uri(host, "", "", "");
    GPtrArray *shares = do_list(uri, request_text(request, "user"), request_text(request, "domain"),
                                request_get(request, "password"), !strcmp(request_text(request, "save"), "1"), why);
    g_free(uri);
    g_free(host);
    if (!shares)
        return false;
    *reply = share_lines(shares);
    g_ptr_array_free(shares, TRUE);
    return true;
}

/* Unmount the request's share and remove its link. */
static bool unmount_share(GHashTable *request, const char *prefix, char **reply, Refusal *why)
{
    (void)reply;
    const char *server = request_text(request, "server"), *share = request_text(request, "share");
    if (!check_name(server, why) || !check_name(share, why))
        return false;
    char *link, *relative;
    unc_names(prefix, server, share, &link, &relative);
    g_free(relative);
    char *target = g_file_read_link(link, NULL);
    bool force = !strcmp(request_text(request, "force"), "1"), ok = true;
    if (!target)
        ok = refuse(why, NOT_CONNECTED, "\\\\%s\\%s is not connected.", server, share);
    else if (!force && open_files(target))
        ok = refuse(why, OPEN_FILES, "Files are open on \\\\%s\\%s.", server, share);
    else if (!do_unmount(target, force, why) && !force)
        ok = false;
    if (ok) {
        unlink(link);
        char *folder = g_path_get_dirname(link);
        rmdir(folder);   /* stays with other shares of the server */
        g_free(folder);
    }
    g_free(target);
    g_free(link);
    return ok;
}

static bool answer(GHashTable *request, char **reply, Refusal *why)
{
    const char *op = request_get(request, "op"), *prefix = g_getenv("WINEPREFIX");
    bool (*operation)(GHashTable *, const char *, char **, Refusal *) =
        !g_strcmp0(op, "mount") ? mount_share : !g_strcmp0(op, "unmount") ? unmount_share
        : !g_strcmp0(op, "list") ? browse : NULL;
    if (!operation) {
        char *shown = py_repr(op);
        refuse(why, INVALID_PARAMETER, "Unknown request: %s", shown);
        g_free(shown);
        return false;
    }
    if (!prefix || !*prefix)
        return refuse(why, INVALID_PARAMETER, "WINEPREFIX is not set.");
    /* One at a time: two connections to one share, or one and the watch over
     * them (session/netdrive-watch.c), must not race on its link. A listing
     * touches no link: a server slow to answer holds up no drive. */
    int lock = operation == browse ? -1 : lock_runtime("win4wine-smb");
    bool ok = operation(request, prefix, reply, why);
    unlock_runtime(lock);
    return ok;
}

static char *subject(GHashTable *request)
{
    const char *server = request_get(request, "server"), *share = request_get(request, "share");
    return g_strdup_printf("\\\\%s%s%s", server ? server : "None", share ? "\\" : "", share ? share : "");
}

/* Checks: the functions as JSON ------------------------------------------------------ */

static const char *arg_str(const Json *args, guint i)
{
    const Json *v = args && args->type == J_ARRAY && i < args->items->len ? args->items->pdata[i] : NULL;
    return v && v->type == J_STRING ? v->string : "";
}

static const Json *arg(const Json *args, guint i)
{
    return args && args->type == J_ARRAY && i < args->items->len ? args->items->pdata[i] : NULL;
}

static bool known_name(const char *name, void *data)
{
    const Json *known = data;
    for (guint i = 0; known && known->type == J_ARRAY && i < known->items->len; i++) {
        Json *item = known->items->pdata[i];
        if (item->type == J_STRING && !strcmp(item->string, name))
            return true;
    }
    return false;
}

/* A share that gives each stat the next of the outcomes (the last for ever),
 * each taking some seconds. */
typedef struct {
    const Json *outcomes;
    double seconds, now;
    int asked;
} Pretend;

static int pretend_stat(const char *path, void *data)
{
    (void)path;
    Pretend *p = data;
    guint index = MIN((guint)p->asked, p->outcomes->items->len - 1);
    p->asked++;
    p->now += p->seconds;
    return (int)((Json *)p->outcomes->items->pdata[index])->number;
}

static double pretend_clock(void *data)
{
    return ((Pretend *)data)->now;
}

static void pretend_sleep(double seconds, void *data)
{
    ((Pretend *)data)->now += seconds;
}

static void check_call(const Json *call, GString *out)
{
    const char *f = json_str(call, "f", "");
    const Json *args = json_get(call, "a");
    Refusal why = { 0, NULL };
    if (!strcmp(f, "parse_request")) {
        GHashTable *request = request_parse(arg_str(args, 0));
        GList *keys = g_list_sort(g_hash_table_get_keys(request), (GCompareFunc)strcmp);
        g_string_append_c(out, '{');
        for (GList *key = keys; key; key = key->next) {
            if (key != keys)
                g_string_append(out, ", ");
            json_quote(out, key->data);
            g_string_append(out, ": ");
            json_quote(out, request_get(request, key->data));
        }
        g_string_append_c(out, '}');
        g_list_free(keys);
        g_hash_table_destroy(request);
    } else if (!strcmp(f, "check_name")) {
        if (check_name(arg_str(args, 0), &why))
            g_string_append(out, "null");
        else
            g_string_append_printf(out, "%d", why.code);
    } else if (!strcmp(f, "smb_uri")) {
        char *uri = smb_uri(arg_str(args, 0), arg_str(args, 1), arg_str(args, 2), arg_str(args, 3));
        json_quote(out, uri);
        g_free(uri);
    } else if (!strcmp(f, "resolve")) {
        char *name = resolve(arg_str(args, 0), known_name, (void *)arg(args, 1));
        json_quote(out, name);
        g_free(name);
    } else if (!strcmp(f, "error_code")) {
        g_string_append_printf(out, "%d", error_code(arg_str(args, 0), arg_str(args, 1), json_is_true(arg(args, 2))));
    } else if (!strcmp(f, "link_login")) {
        char *value = link_login(arg_str(args, 0), *arg_str(args, 1) ? arg_str(args, 1) : "user");
        json_quote(out, value);
        g_free(value);
    } else if (!strcmp(f, "share_lines")) {
        GPtrArray *shares = g_ptr_array_new_with_free_func((GDestroyNotify)share_free);
        const Json *list = arg(args, 0);
        for (guint i = 0; list && list->type == J_ARRAY && i < list->items->len; i++) {
            Share *share = g_new0(Share, 1);
            share->name = g_strdup(arg_str(list->items->pdata[i], 0));
            share->comment = g_strdup(arg_str(list->items->pdata[i], 1));
            g_ptr_array_add(shares, share);
        }
        char *lines = share_lines(shares);
        json_quote(out, lines);
        g_free(lines);
        g_ptr_array_free(shares, TRUE);
    } else if (!strcmp(f, "wait_for_answer")) {
        const Json *seconds = arg(args, 1);
        Pretend pretend = { arg(args, 0), seconds && seconds->type == J_NUMBER ? seconds->number : 0.25, 0, 0 };
        Asking asking = { pretend_stat, pretend_clock, pretend_sleep, &pretend };
        if (!pretend.outcomes || pretend.outcomes->type != J_ARRAY || !pretend.outcomes->items->len)
            g_string_append(out, "null");
        else if (wait_for_answer("/share", &asking, &why))
            g_string_append_printf(out, "{\"asked\": %d, \"error\": null}", pretend.asked);
        else
            g_string_append_printf(out, "{\"asked\": %d, \"error\": %d}", pretend.asked, why.code);
    } else if (!strcmp(f, "open_files")) {
        g_string_append(out, open_files(arg_str(args, 0)) ? "true" : "false");
    } else
        g_string_append(out, "null");
    g_free(why.message);
}

static int check(void)
{
    char *line = NULL;
    size_t size = 0;
    while (getline(&line, &size, stdin) > 0) {
        Json *call = json_parse(line, NULL);
        GString *out = g_string_new(NULL);
        if (call)
            check_call(call, out);
        else
            g_string_append(out, "null");
        printf("%s\n", out->str);
        fflush(stdout);
        g_string_free(out, TRUE);
        json_free(call);
    }
    free(line);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2 || !strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
        fputs("usage: smb-connect REQUEST\n\n"
              "Mount and unmount SMB shares with gvfs, for XP's network drives. REQUEST is a\n"
              "file of \"key=value\" lines (op=mount, unmount or list; result=, server=, share=,\n"
              "user=, domain=, password=, save=1, force=1), deleted as soon as it is read.\n", stderr);
        return 2;
    }
    if (!strcmp(argv[1], "--check"))
        return check();
    /* Only the mounts themselves are of interest: without this the first call
     * starts gvfs's monitors for phones, cameras and online accounts (50 MB). */
    g_setenv("GIO_USE_VOLUME_MONITOR", "unix", FALSE);
    return request_serve(argv[1], answer, subject);
}
