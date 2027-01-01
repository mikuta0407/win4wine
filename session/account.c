/* Change this computer's accounts for XP's and Windows 7's User Accounts, through the
 * root helper.
 *
 *   account REQUEST
 *
 * win4wine's account provider (xp-explorer/helpers/linuxaccounts.c) runs it as
 * C:\xp\bin\account. REQUEST is a file of "key=value" lines, as
 * session/smb-connect.c's (request.h), with result=FILE; it is deleted as soon
 * as it is read, since it may hold a password, which never goes on a command
 * line:
 *
 *   op=add       name=, fullname=, password=
 *   op=delete    name=, files=delete (the home folder too; without it, it stays)
 *   op=password  name=, password=
 *   op=nopassword name=   (takes the password away, where scripts/setup.sh
 *                --retain-xp-insecure-behaviors allows it; an empty password= is refused)
 *   op=fullname  name=, fullname=
 *   op=group     action=add|remove, group=sudo|users, name=
 *   op=logon     welcome=on|off, switching=on|off (XP's logon options)
 *
 * The change is made by /usr/local/libexec/win4wine-account
 * (session/account-root.c, installed by session/account-setup.c), through
 * pkexec: polkit asks for an administrator's password first, in the session's
 * permission prompt. The result is written in one piece:
 *
 *   ok                        or    error
 *                                   a Windows error code
 *                                   what went wrong
 *
 * A name is taken in lower case, as XP's names have no case and Linux's are
 * lower case: "Anna" typed into XP's wizard is the account anna. It and the
 * full name are then checked as the helper checks them, so that a bad one is
 * refused at once, with the same code.
 *
 * One permission for a whole wizard. The end of XP's "Add" wizard makes four
 * changes, each with an "account" of its own, and polkit asks again for each
 * parent that runs pkexec. So the first one leaves a keeper behind (a fork of
 * itself), which runs pkexec for itself and for the processes that follow, one
 * at a time; polkit lets one parent through for a while after one password
 * (auth_admin_keep). The keeper listens on a socket in the user's runtime
 * directory (mode 0600, made under a lock file), takes requests from the user
 * alone and checks them as its own, and writes the results itself. It ends 10 s
 * after its last request, at most 60 s after its first (the time of that one,
 * with its prompt, not counted), and at once after a refusal, a cancelled
 * prompt or an error; the two answers XP counts as success ("in the group
 * already", "not in the group") are none. While it runs, any program of the
 * user can make account changes through it without another prompt, for at most
 * those 60 s: that is the price of one prompt for a wizard.
 *
 * The permission prompt names the program that asks: the process that runs
 * pkexec calls itself "User Accounts".
 *
 * A request is run at most once. The keeper says "taken" before it runs one,
 * and "done" after it has written the result. A process whose connection ends
 * before "taken" knows that its request was not started, and sends it again
 * (to a new keeper, which it starts). After "taken" it never does: if the
 * keeper is gone then, or does not finish in time, the answer is an error that
 * says that the change may have been made or may still happen.
 *
 * For tests: WIN4WINE_ACCOUNT_HELPER stands for the root helper's path,
 * WIN4WINE_ACCOUNT_ALLOW for /etc/win4wine/retain-xp-insecure-behaviors's, and
 * WIN4WINE_ACCOUNT_TIMEOUT, WIN4WINE_ACCOUNT_KEEP_IDLE and
 * WIN4WINE_ACCOUNT_KEEP_MOST for the times below, in seconds.
 *
 * bridge-wm/build.sh builds it into .local/bridge/account. */
#define _GNU_SOURCE
#include "request.h"
#include "w4w.h"
#include "lockpam.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *HELPER = "/usr/local/libexec/win4wine-account";
/* Accounts may have no password (session/account-setup.c). */
static const char *RETAIN_XP_INSECURE = "/etc/win4wine/retain-xp-insecure-behaviors";
/* Seconds a change may take, and this program waits for it: up to 120 s in the
 * permission prompt's queue, 120 s for the prompt without input, and the time
 * for typing and three attempts. The provider (linuxaccounts.c) waits longer. */
static double TIMEOUT = 400;
/* The keeper: seconds without a request, and at most after the first one. */
static double KEEP_IDLE = 10, KEEP_MOST = 60;
#define ATTEMPTS 20   /* keepers that may go without taking a request, before it is given up */
#define SOCKET "win4wine-account.sock"
#define LOCK "win4wine-account.lock"
/* The name of the process that runs pkexec, which the permission prompt shows
 * as the program (Linux keeps 15 characters). */
#define PROGRAM_NAME "User Accounts"
#define MAY_HAPPEN "The change may have been made, or may still be made: look before trying again"

/* Windows' error codes, as session/account-root.c has them. */
enum {
    ACCESS_DENIED = 5, NOT_SUPPORTED = 50, UNEXP_NET_ERR = ERROR_UNEXP_NET_ERR,
    INVALID_PARAMETER = ERROR_INVALID_PARAMETER, CANCELLED = 1223, MEMBER_NOT_IN_ALIAS = 1377,
    LOGON_FAILURE = 1326, ACCOUNT_RESTRICTION = 1327,
    MEMBER_IN_ALIAS = 1378, BAD_USERNAME = 2202, PASSWORD_TOO_SHORT = 2245,
};
/* pkexec's own answers: the prompt was cancelled (126), or not allowed (127,
 * which it says for a program it cannot find too). */
enum { PKEXEC_CANCELLED = 126, PKEXEC_REFUSED = 127 };

static bool check_name(const char *name, Refusal *why)
{
    size_t length = strlen(name);
    bool ok = length >= 1 && length <= 32 && ((name[0] >= 'a' && name[0] <= 'z') || name[0] == '_');
    for (size_t i = 1; ok && i < length; i++)
        ok = (name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_' ||
             name[i] == '-';
    return ok || refuse(why, BAD_USERNAME, "The user name is not valid");
}

static bool check_fullname(const char *fullname, Refusal *why)
{
    if (g_utf8_strlen(fullname, -1) > 256 || strpbrk(fullname, ":,\n\r"))
        return refuse(why, INVALID_PARAMETER, "The full name has a character that is not allowed");
    return true;
}

static bool check_password(const char *password, Refusal *why)
{
    if (strpbrk(password, "\n\r"))
        return refuse(why, INVALID_PARAMETER, "The password has a line break");
    if (!*password)
        return refuse(why, PASSWORD_TOO_SHORT, "The password is empty");
    return true;
}

/* The helper's arguments for a request, and the password for its stdin (NULL
 * without one, and a pointer into the request); NULL with WHY for a bad one. */
static char **arguments(GHashTable *request, const char **input, Refusal *why)
{
    const char *op = request_get(request, "op"), *fullname = request_text(request, "fullname");
    const char *password = request_text(request, "password");
    char *name = g_utf8_strdown(request_text(request, "name"), -1), **argv = NULL;
    *input = NULL;
    if (!g_strcmp0(op, "logon")) {   /* names no account */
        const char *welcome = request_text(request, "welcome"), *switching = request_text(request, "switching");
        if ((strcmp(welcome, "on") && strcmp(welcome, "off")) || (strcmp(switching, "on") && strcmp(switching, "off")))
            refuse(why, INVALID_PARAMETER, "Not a logon option");
        else
            argv = strv_new("logon", welcome, switching, NULL);
    } else if (!g_strcmp0(op, "cad")) {   /* nor does Ctrl+Alt+Delete */
        const char *wanted = request_text(request, "wanted");
        if (strcmp(wanted, "on") && strcmp(wanted, "off"))
            refuse(why, INVALID_PARAMETER, "Not a logon option");
        else
            argv = strv_new("cad", wanted, NULL);
    } else if (!check_name(name, why))
        ;
    else if (!g_strcmp0(op, "picture")) {
        const char *file = request_text(request, "file");
        if (*file != '/')
            refuse(why, INVALID_PARAMETER, "The picture has no full path");
        else
            argv = strv_new("picture", name, file, NULL);
    }
    else if (!g_strcmp0(op, "add")) {
        /* an empty password: an account that gets one later (session/account-root.c) */
        if (check_fullname(fullname, why) && (!*password || check_password(password, why))) {
            argv = strv_new("add", name, fullname, NULL);
            *input = password;
        }
    } else if (!g_strcmp0(op, "delete"))
        argv = strv_new("delete", name, !strcmp(request_text(request, "files"), "delete") ? "files" : NULL, NULL);
    else if (!g_strcmp0(op, "nopassword")) {
        /* The helper refuses it too; this saves the permission prompt. XP's page
         * says for this code that the password policy requires a password. */
        if (access(RETAIN_XP_INSECURE, F_OK))
            refuse(why, PASSWORD_TOO_SHORT, "An account needs a password here");
        else
            argv = strv_new("nopassword", name, NULL);
    }
    else if (!g_strcmp0(op, "password")) {
        if (check_password(password, why)) {
            argv = strv_new("password", name, NULL);
            *input = password;
        }
    } else if (!g_strcmp0(op, "fullname")) {
        if (check_fullname(fullname, why))
            argv = strv_new("fullname", name, fullname, NULL);
    } else if (!g_strcmp0(op, "group")) {
        const char *action = request_text(request, "action"), *group = request_text(request, "group");
        if ((strcmp(action, "add") && strcmp(action, "remove")) || (strcmp(group, "sudo") && strcmp(group, "users"))) {
            char *a = py_repr(action), *g = py_repr(group);
            refuse(why, INVALID_PARAMETER, "Not a group change: %s %s", a, g);
            g_free(a);
            g_free(g);
        } else
            argv = strv_new("group", action, group, name, NULL);
    } else {
        char *shown = py_repr(op);
        refuse(why, INVALID_PARAMETER, "Unknown request: %s", shown);
        g_free(shown);
    }
    g_free(name);
    return argv;
}

/* The helper's answer, through pkexec: its stdout, or NULL with WHY for
 * pkexec's own failures. */
static char *run_pkexec(char **argv, const char *input, Refusal *why)
{
    char **command = strv_new("pkexec", "--disable-internal-agent", HELPER, NULL);
    strv_extend(&command, argv);
    int in[2], out[2], failed[2];
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || pipe2(failed, O_CLOEXEC)) {
        refuse(why, UNEXP_NET_ERR, "OSError: %s", g_strerror(errno));
        g_strfreev(command);
        return NULL;
    }
    pid_t child = fork();
    if (!child) {
        int null = open("/dev/null", O_WRONLY);
        dup2(in[0], 0);
        dup2(out[1], 1);
        if (null >= 0)
            dup2(null, 2);
        signal(SIGPIPE, SIG_DFL);
        execvp(command[0], command);
        int reason = errno;
        if (write(failed[1], &reason, sizeof(reason)) < 0)
            _exit(127);
        _exit(127);
    }
    g_strfreev(command);
    close(in[0]);
    close(out[1]);
    close(failed[1]);
    int reason = 0;
    bool missing = child > 0 && read(failed[0], &reason, sizeof(reason)) == sizeof(reason);
    close(failed[0]);
    if (child < 0) {
        close(in[1]);
        close(out[0]);
        refuse(why, UNEXP_NET_ERR, "OSError: %s", g_strerror(errno));
        return NULL;
    }

    GString *answer = g_string_new(NULL);
    size_t sent = 0, length = input ? strlen(input) : 0;
    double end = monotonic() + TIMEOUT;
    bool timed_out = false;
    if (!length) {
        close(in[1]);
        in[1] = -1;
    }
    while (out[0] >= 0) {
        struct pollfd fds[2] = { { in[1], POLLOUT, 0 }, { out[0], POLLIN, 0 } };
        double left = end - monotonic();
        if (left <= 0 || poll(fds, 2, (int)MIN(left * 1000 + 1, 3600000)) == 0) {
            timed_out = true;
            break;
        }
        if (in[1] >= 0 && (fds[0].revents & (POLLOUT | POLLERR | POLLHUP))) {
            ssize_t n = write(in[1], input + sent, length - sent);
            if (n > 0)
                sent += n;
            if (n < 0 || sent == length) {
                close(in[1]);
                in[1] = -1;
            }
        }
        if (fds[1].revents & (POLLIN | POLLERR | POLLHUP)) {
            char chunk[1024];
            ssize_t n = read(out[0], chunk, sizeof(chunk));
            if (n > 0)
                g_string_append_len(answer, chunk, n);
            else if (n == 0 || errno != EINTR) {
                close(out[0]);
                out[0] = -1;
            }
        }
    }
    if (in[1] >= 0)
        close(in[1]);
    if (out[0] >= 0)
        close(out[0]);
    int status = 0;
    if (timed_out)
        kill(child, SIGKILL);
    else {
        /* Its output is closed: its end comes now, within the time all the same. */
        for (pid_t done; (done = waitpid(child, &status, WNOHANG)) != child;) {
            if ((done < 0 && errno != EINTR) || monotonic() >= end) {
                timed_out = true;
                kill(child, SIGKILL);
                break;
            }
            g_usleep(10000);
        }
    }
    if (timed_out)
        while (waitpid(child, &status, 0) < 0 && errno == EINTR)
            ;
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : 255;
    char *text = NULL;
    if (missing && reason == ENOENT)
        refuse(why, NOT_SUPPORTED, "pkexec is not installed (scripts/setup.sh installs it)");
    else if (missing)
        refuse(why, UNEXP_NET_ERR, "OSError: pkexec: %s", g_strerror(reason));
    else if (timed_out)
        refuse(why, UNEXP_NET_ERR, "The account helper did not end. " MAY_HAPPEN);
    else if (code == PKEXEC_CANCELLED)
        refuse(why, CANCELLED, "The permission prompt was cancelled");
    else if (code == PKEXEC_REFUSED) {
        /* pkexec says 127 for a refusal (no agent, or not allowed), and for a program it cannot find. */
        if (access(HELPER, F_OK))
            refuse(why, NOT_SUPPORTED, "The account helper is not installed (session/account-setup.c)");
        else
            refuse(why, ACCESS_DENIED, "Not authorised: polkit refused");
    } else
        text = g_utf8_make_valid(answer->str, answer->len);
    g_string_free(answer, TRUE);
    return text;
}

/* The text of the result file. */
static char *answer(GHashTable *request)
{
    Refusal why = { 0, NULL };
    const char *input;
    char **argv = arguments(request, &input, &why), *text = argv ? run_pkexec(argv, input, &why) : NULL;
    char *result = NULL;
    g_strfreev(argv);
    if (text) {
        /* The helper's answer, as the result file says it. */
        char **lines = g_strsplit(text, "\n", -1);
        guint count = g_strv_length(lines);
        bool digits = count >= 2 && *lines[1];
        for (const char *c = count >= 2 ? lines[1] : ""; *c && digits; c++)
            digits = g_ascii_isdigit(*c);
        if (count && !strcmp(lines[0], "ok"))
            result = g_strdup("ok\n");
        else if (count && !strcmp(lines[0], "error") && digits)
            result = g_strdup_printf("error\n%s\n%s\n", lines[1], count > 2 ? lines[2] : "");
        else
            refuse(&why, UNEXP_NET_ERR, "The account helper answered something else");
        g_strfreev(lines);
        g_free(text);
    }
    if (!result)
        result = g_strdup_printf("error\n%d\n%s\n", why.code, why.message ? why.message : "");
    g_free(why.message);
    return result;
}

/* A password check (op=verify), for LogonUser in the prefix: the session's
 * user's password with PAM, as the lock screens check it. A blank password
 * that PAM takes is refused as Windows refuses it outside the console
 * (ERROR_ACCOUNT_RESTRICTION): Windows 7's User Accounts asks that way whether
 * an account has a password. Other users' passwords take root, so they are
 * all "wrong" (ERROR_LOGON_FAILURE): such an account is shown with one. A
 * wrong blank password is answered at once, a wrong other one after PAM's delay. */
static char *verify(GHashTable *request)
{
    const char *name = request_text(request, "name"), *password = request_text(request, "password");
    if (g_ascii_strcasecmp(name, g_get_user_name()) || strpbrk(password, "\n\r"))
        return g_strdup_printf("error\n%d\nNot the session's user's password\n", LOGON_FAILURE);
    if (!pam_check_delay(g_get_user_name(), password, *password != 0))
        return g_strdup_printf("error\n%d\nWrong password\n", LOGON_FAILURE);
    if (!*password)
        return g_strdup_printf("error\n%d\nBlank password\n", ACCOUNT_RESTRICTION);
    return g_strdup("ok\n");
}

/* The keeper ---------------------------------------------------------------------- */

/* Say what became of REQUEST. The log names the account, never the password. */
static bool finish(GHashTable *request, const char *text)
{
    char *name = py_repr(request_get(request, "name"));
    request_log(request, name, text);
    g_free(name);
    return request_write_result(request_get(request, "result"), text, ".new");
}

/* Whether the keeper may go on after this answer. */
static bool goes_on(const char *text)
{
    return g_str_has_prefix(text, "ok\n") || g_str_has_prefix(text, "error\n1378\n") ||
           g_str_has_prefix(text, "error\n1377\n");
}

/* The user's own runtime directory, which nobody else can enter, or NULL. */
static char *runtime_directory(void)
{
    const char *given = g_getenv("XDG_RUNTIME_DIR");
    char *path = given && *given ? g_strdup(given) : g_strdup_printf("/run/user/%u", (unsigned)getuid());
    struct stat st;
    if (stat(path, &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) {
        g_free(path);
        return NULL;
    }
    return path;
}

/* Held while a keeper is looked for, started or ended; closed to let go. */
static int lock_directory(const char *directory)
{
    char *path = g_build_filename(directory, LOCK, NULL);
    int fd = open(path, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    g_free(path);
    if (fd >= 0)
        while (flock(fd, LOCK_EX) && errno == EINTR)
            ;
    return fd;
}

/* Call this process PROGRAM_NAME, for the permission prompt. */
static void name_process(void)
{
    prctl(PR_SET_NAME, PROGRAM_NAME, 0, 0, 0);
}

static bool readable(int fd, double seconds)
{
    struct pollfd wait = { fd, POLLIN, 0 };
    int ms = seconds <= 0 ? 0 : (int)MIN(seconds * 1000 + 1, 3600000);
    int ready;
    while ((ready = poll(&wait, 1, ms)) < 0 && errno == EINTR)
        ;
    return ready > 0;
}

static bool send_all(int fd, const char *text)
{
    size_t length = strlen(text);
    while (length) {
        ssize_t n = send(fd, text, length, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        text += n;
        length -= n;
    }
    return true;
}

/* The request a connection of the user's own brings, or NULL. */
static GHashTable *receive(int connection)
{
    struct ucred peer;
    socklen_t size = sizeof(peer);
    if (getsockopt(connection, SOL_SOCKET, SO_PEERCRED, &peer, &size) || peer.uid != getuid()) {
        fprintf(stderr, "refused a request of uid %ld\n", size ? (long)peer.uid : -1L);
        fflush(stderr);
        return NULL;
    }
    GString *data = g_string_new(NULL);
    double end = monotonic() + 5;
    while (!(data->len && data->str[data->len - 1] == '\n') && data->len < 65536) {
        char chunk[4096];
        ssize_t n = readable(connection, end - monotonic()) ? recv(connection, chunk, sizeof(chunk), 0) : -1;
        if (n <= 0) {
            g_string_free(data, TRUE);
            return NULL;
        }
        g_string_append_len(data, chunk, n);
    }
    Json *given = strlen(data->str) == data->len ? json_parse(data->str, NULL) : NULL;
    GHashTable *request = NULL;
    if (given && given->type == J_OBJECT) {
        request = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
        for (guint i = 0; request && i < given->keys->len; i++) {
            Json *value = given->items->pdata[i];
            if (value->type != J_STRING) {
                g_hash_table_destroy(request);
                request = NULL;
            } else
                g_hash_table_replace(request, g_strdup(given->keys->pdata[i]), g_strdup(value->string));
        }
    }
    json_free(given);
    memset(data->str, 0, data->len);
    g_string_free(data, TRUE);
    return request;
}

/* Run the requests that come to SERVER, until it is time to end. */
static void keep(int server, const char *directory)
{
    name_process();
    double limit = 0;   /* KEEP_MOST after the first request */
    double idle = monotonic() + KEEP_IDLE;
    char *path = g_build_filename(directory, SOCKET, NULL);
    struct stat st;
    ino_t inode = stat(path, &st) ? 0 : st.st_ino;
    for (;;) {
        double end = limit ? MIN(idle, limit) : idle;
        if (!readable(server, end - monotonic()) || (limit && monotonic() >= limit)) {
            int lock = lock_directory(directory);
            /* One that came just now is served, if there is still time for it. */
            bool more = readable(server, 0) && !(limit && monotonic() >= limit);
            close(lock);
            if (!more)
                break;
            idle = monotonic() + KEEP_IDLE;
            continue;
        }
        int connection = accept4(server, NULL, NULL, SOCK_CLOEXEC);
        if (connection < 0)
            continue;
        GHashTable *request = receive(connection);
        /* Not run if its sender has gone. */
        if (!request || !send_all(connection, "taken\n")) {
            if (request)
                request_free(request);
            close(connection);
            continue;
        }
        char *text = answer(request);
        if (!finish(request, text) || !send_all(connection, "done\n")) {
            fprintf(stderr, "cannot answer: %s\n", g_strerror(errno));
            fflush(stderr);
        }
        close(connection);
        request_free(request);
        idle = monotonic() + KEEP_IDLE;
        if (!limit)
            limit = monotonic() + KEEP_MOST;
        bool on = goes_on(text);
        g_free(text);
        if (!on)
            break;
    }
    /* Under the lock nobody connects meanwhile; those who wait see the
     * connection end before "taken", and start another keeper. */
    int lock = lock_directory(directory);
    if (!stat(path, &st) && st.st_ino == inode)
        unlink(path);
    close(server);
    close(lock);
    g_free(path);
}

/* A connection to the keeper, which is started if none listens; -1 with errno. */
static int connect_keeper(const char *directory)
{
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    char *path = g_build_filename(directory, SOCKET, NULL);
    if (strlen(path) >= sizeof(address.sun_path)) {
        g_free(path);
        errno = ENAMETOOLONG;
        return -1;
    }
    strcpy(address.sun_path, path);
    int lock = lock_directory(directory), failed = 0;
    int connection = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (connection >= 0 && connect(connection, (struct sockaddr *)&address, sizeof(address))) {
        failed = errno;
        if (failed == ENOENT || failed == ECONNREFUSED) {
            failed = 0;
            unlink(path);   /* one that was killed left it */
            int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
            mode_t mask = umask(0177);
            bool bound = server >= 0 && !bind(server, (struct sockaddr *)&address, sizeof(address));
            if (!bound)
                failed = errno;
            umask(mask);
            if (bound && listen(server, 16))
                failed = errno;
            fflush(stderr);
            pid_t child = failed ? -1 : fork();
            if (!failed && child < 0)
                failed = errno;
            if (child == 0) {
                /* The keeper. The lock stays with the parent; it leaves the caller:
                 * its own session, and none of its files but stderr. */
                close(lock);
                close(connection);
                setsid();
                int null = open("/dev/null", O_RDWR);
                dup2(null, 0);
                dup2(null, 1);
                for (int fd = 3; fd < 65536; fd++)
                    if (fd != server)
                        close(fd);
                keep(server, directory);
                _exit(0);
            }
            if (server >= 0)
                close(server);
            if (!failed && connect(connection, (struct sockaddr *)&address, sizeof(address)))
                failed = errno;
        }
    } else if (connection < 0)
        failed = errno;
    if (lock >= 0)
        close(lock);
    g_free(path);
    if (failed) {
        if (connection >= 0)
            close(connection);
        errno = failed;
        return -1;
    }
    return connection;
}

typedef enum { DONE, NOT_TAKEN, LOST, LATE } Outcome;

/* Give REQUEST to the keeper on CONNECTION and wait for it. DONE; NOT_TAKEN,
 * so that it was not started and may be sent again; LOST, the keeper took it
 * and is gone; or LATE, the time is up; with whether it was taken. */
static Outcome hand_over(int connection, GHashTable *request, double deadline, bool *taken)
{
    GString *line = g_string_new("{"), *heard = g_string_new(NULL);
    GHashTableIter it;
    gpointer key, value;
    g_hash_table_iter_init(&it, request);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        if (line->len > 1)
            g_string_append(line, ", ");
        json_quote(line, key);
        g_string_append(line, ": ");
        json_quote(line, value);
    }
    g_string_append(line, "}\n");
    bool sent = send_all(connection, line->str);
    memset(line->str, 0, line->len);
    g_string_free(line, TRUE);
    Outcome outcome = NOT_TAKEN;
    *taken = false;
    while (sent) {
        char chunk[64];
        ssize_t n;
        if (!readable(connection, MAX(0.01, deadline - monotonic()))) {
            /* From now on the keeper cannot say "taken", so it will not start
             * it; unless it has said so already. */
            shutdown(connection, SHUT_RD);
            n = recv(connection, chunk, sizeof(chunk), MSG_DONTWAIT);
            if (n > 0)
                g_string_append_len(heard, chunk, n);
            outcome = LATE;
            *taken = strstr(heard->str, "taken") != NULL;
            break;
        }
        n = recv(connection, chunk, sizeof(chunk), 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n > 0)
            g_string_append_len(heard, chunk, n);
        *taken = strstr(heard->str, "taken") != NULL;
        if (strstr(heard->str, "done\n")) {
            outcome = DONE;
            break;
        }
        if (n <= 0) {   /* the end, or the connection reset */
            outcome = *taken ? LOST : NOT_TAKEN;
            break;
        }
    }
    g_string_free(heard, TRUE);
    close(connection);
    return outcome;
}

/* Have the keeper make the change REQUEST asks for. */
static void deliver(GHashTable *request)
{
    char *directory = runtime_directory();
    if (!directory) {   /* no safe place for a socket: each change asks for itself */
        name_process();
        char *text = answer(request);
        finish(request, text);
        g_free(text);
        return;
    }
    double deadline = monotonic() + TIMEOUT;
    char *problem = g_strdup("The account helper did not start");
    for (int i = 0; i < ATTEMPTS; i++) {
        int connection = connect_keeper(directory);
        if (connection < 0) {
            g_free(problem);
            problem = g_strdup_printf("cannot reach the account keeper: %s", g_strerror(errno));
            break;
        }
        bool taken;
        Outcome outcome = hand_over(connection, request, deadline, &taken);
        if (outcome == DONE) {
            g_free(problem);
            g_free(directory);
            return;
        }
        if (outcome != NOT_TAKEN) {
            const char *reason = outcome == LOST ? "The account helper ended in the middle"
                                                 : "The account helper did not end";
            g_free(problem);
            problem = taken ? g_strdup_printf("%s. " MAY_HAPPEN, reason)
                            : g_strdup_printf("%s; nothing was changed", reason);
            break;
        }
        g_usleep(50000);
    }
    const char *result = request_get(request, "result");
    /* The keeper may have written the result just before it was gone. */
    if (!(result && *result && !access(result, F_OK))) {
        char *text = g_strdup_printf("error\n%d\n%s\n", UNEXP_NET_ERR, problem), *name = py_repr(request_get(request, "name"));
        request_log(request, name, problem);
        request_write_result(result, text, ".late");
        g_free(name);
        g_free(text);
    }
    g_free(problem);
    g_free(directory);
}

static double seconds_of(const char *variable, double fallback)
{
    const char *text = g_getenv(variable);
    return text && *text ? g_ascii_strtod(text, NULL) : fallback;
}

int main(int argc, char **argv)
{
    if (argc != 2 || argv[1][0] == '-') {
        fputs("usage: account REQUEST\n\n"
              "Change this computer's accounts for XP's and Windows 7's User Accounts, through the root helper\n"
              "(/usr/local/libexec/win4wine-account, with pkexec). REQUEST is a file of\n"
              "\"key=value\" lines (op=add, delete, password, fullname, group or verify; name=, fullname=,\n"
              "password=, action=, group=, result=), deleted as soon as it is read.\n", stderr);
        return 2;
    }
    const char *helper = g_getenv("WIN4WINE_ACCOUNT_HELPER");
    if (helper && *helper)
        HELPER = helper;
    if (g_getenv("WIN4WINE_ACCOUNT_ALLOW"))
        RETAIN_XP_INSECURE = g_getenv("WIN4WINE_ACCOUNT_ALLOW");
    TIMEOUT = seconds_of("WIN4WINE_ACCOUNT_TIMEOUT", TIMEOUT);
    KEEP_IDLE = seconds_of("WIN4WINE_ACCOUNT_KEEP_IDLE", KEEP_IDLE);
    KEEP_MOST = seconds_of("WIN4WINE_ACCOUNT_KEEP_MOST", KEEP_MOST);
    signal(SIGPIPE, SIG_IGN);
    /* Read the request, which goes at once, and see to it. */
    GHashTable *request = request_read(argv[1]);
    if (!request)
        return 1;
    Refusal why = { 0, NULL };
    const char *input;
    if (!g_strcmp0(request_get(request, "op"), "verify")) {   /* no root helper, no keeper */
        char *text = verify(request);
        request_write_result(request_get(request, "result"), text, ".new");
        g_free(text);
        request_free(request);
        return 0;
    }
    char **arguments_ = arguments(request, &input, &why);
    if (!arguments_) {   /* a bad request is answered at once, without a keeper */
        char *text = g_strdup_printf("error\n%d\n%s\n", why.code, why.message);
        finish(request, text);
        g_free(text);
        g_free(why.message);
    } else {
        g_strfreev(arguments_);
        deliver(request);
    }
    request_free(request);
    return 0;
}
