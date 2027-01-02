/* Change this computer's accounts for XP's and Windows 7's User Accounts. Runs as root,
 * through pkexec.
 *
 *   win4wine-account add NAME FULLNAME       the password on stdin, one line; an
 *                                            empty one where the account gets one
 *                                            later, as XP's and Windows 7's User
 *                                            Accounts make it
 *   win4wine-account delete NAME [files]     with "files" the home folder goes too
 *   win4wine-account password NAME           the password on stdin, one line
 *   win4wine-account nopassword NAME         take the password away; refused
 *                                            unless RETAIN_XP_INSECURE is there
 *   win4wine-account fullname NAME FULLNAME
 *   win4wine-account group add|remove sudo|users NAME
 *   win4wine-account picture NAME FILE       the logon screen's picture of NAME: FILE is
 *                                            the caller's own, a 48x48 24-bit bitmap
 *   win4wine-account logon on|off on|off     the Welcome screen, Fast User Switching
 *   win4wine-account cad on|off              Ctrl+Alt+Delete before the classic logon
 *
 * Installed as /usr/local/libexec/win4wine-account, a root-owned copy of
 * .local/bridge/win4wine-account (session/account-setup.c makes it). It runs
 * only from there, as pkexec's caller: it refuses to run otherwise, so that no
 * file the user can write ever runs as root. The caller (PKEXEC_UID) must be
 * an administrator: in the group sudo, or wheel where there is no sudo (Arch,
 * Fedora). "sudo" in the commands names that group either way.
 *
 * An account is a Linux user with a uid from 1000 to 59999 and a login shell,
 * or nologin's. A new one gets bash and can log on to Linux. (Those made by
 * earlier versions have nologin's: they are for sharing only.) One made without
 * a password stays locked, as useradd leaves it, until it gets one, and no
 * password can be taken away. With RETAIN_XP_INSECURE it is as on XP: an account
 * without a password logs on with none where PAM allows it (pam_unix's nullok,
 * as Debian, Arch and Fedora have it). Neither has a Samba entry, so that they
 * open no shared folder: XP takes no blank password over the network either. To
 * take a password away is an operation of its own: an empty line to "password" is
 * refused, so that a password that got lost on the way never clears one. Every
 * command is run with a list of arguments, never through a shell, and no
 * password goes on a command line or into a message.
 *
 * The result is on stdout: "ok", or "error", a Windows error code and what
 * went wrong, one line each. The exit code is 0 either way (as
 * session/smb-share.c's).
 *
 * Only the C library: nothing else is loaded into a program that runs as root.
 *
 * For tests, and only for a user who is not root (it then has no more rights
 * than its caller): with WIN4WINE_ACCOUNT_TEST=DIR the accounts are those of
 * DIR/passwd and DIR/group, and the commands are run as DIR/usr/sbin/useradd
 * and so on. tests/account_root.py uses it.
 *
 * bridge-wm/build.sh builds it into .local/bridge/win4wine-account. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <poll.h>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define INSTALLED "/usr/local/libexec/win4wine-account"
/* Keep XP behaviour that is insecure: accounts without a password can log on.
 * session/account-setup.c makes this file for scripts/setup.sh
 * --retain-xp-insecure-behaviors. */
#define RETAIN_XP_INSECURE "/etc/win4wine/retain-xp-insecure-behaviors"
/* The names of the accounts that are locked until they get their first password,
 * for the logon screens (greeter/greeter.c), which cannot read /etc/shadow (SHADOW). */
#define LOCKED_LIST "/etc/win4wine/no-password-yet"
#define FIRST_UID 1000
#define LAST_UID 59999
/* The shell of a new account. */
#define LOGIN_SHELL "/bin/bash"
/* The shell of an account for sharing only. LightDM hides it from the logon
 * screen (hidden-shells in /etc/lightdm/users.conf). */
#define SHARING_SHELL "/usr/sbin/nologin"
/* The commands, by their absolute paths: pkexec does not give a search path. */
#define USERADD "/usr/sbin/useradd"
#define USERDEL "/usr/sbin/userdel"
#define USERMOD "/usr/sbin/usermod"
#define CHPASSWD "/usr/sbin/chpasswd"
#define PASSWD "/usr/bin/passwd"
#define GPASSWD "/usr/bin/gpasswd"
#define SMBPASSWD "/usr/bin/smbpasswd"
/* Samba's entry is renamed and removed with pdbedit: smbpasswd cannot rename,
 * and its -x refuses once the Linux user is gone. */
#define PDBEDIT "/usr/bin/pdbedit"
/* Seconds a command may take, and userdel with a home folder to delete (less
 * than session/account.c waits). */
#define TIMEOUT 30
#define FILES_TIMEOUT 300

/* Windows' error codes, and netapi32's (lmerr.h). */
enum {
    ACCESS_DENIED = 5, NOT_SUPPORTED = 50, UNEXP_NET_ERR = 59, INVALID_PARAMETER = 87, BUSY = 170,
    MEMBER_NOT_IN_ALIAS = 1377, MEMBER_IN_ALIAS = 1378, BAD_USERNAME = 2202, USER_NOT_FOUND = 2221,
    USER_EXISTS = 2224, PASSWORD_TOO_SHORT = 2245, LAST_ADMIN = 2452,
};

static int timeout = TIMEOUT;

/* Why a change is refused. */
static int refusal;
static char refusal_text[2048];

static bool refuse(int code, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    refusal = code;
    vsnprintf(refusal_text, sizeof(refusal_text), format, arguments);
    va_end(arguments);
    return false;
}

static void *allocate(size_t size)
{
    void *block = calloc(1, size ? size : 1);
    if (!block) {
        fputs("error\n59\nout of memory\n", stdout);
        exit(0);
    }
    return block;
}

static void *grow(void *block, size_t size)
{
    block = realloc(block, size);
    if (!block) {
        fputs("error\n59\nout of memory\n", stdout);
        exit(0);
    }
    return block;
}

static char *copy(const char *text)
{
    char *block = allocate(strlen(text) + 1);
    strcpy(block, text);
    return block;
}

/* The machine: its accounts ------------------------------------------------------ */

static const char *test_root;   /* WIN4WINE_ACCOUNT_TEST, for a user who is not root */

typedef struct {
    char *name, *shell, *home;
    uid_t uid;
    gid_t gid;
} User;

static User *users;
static size_t user_count;

typedef struct {
    char *name, **members;
    gid_t gid;
} Group;

static Group *groups;
static size_t group_count;

/* PATH, an absolute one, on this machine or the test's. */
static void path_on(char out[PATH_MAX], const char *path)
{
    snprintf(out, PATH_MAX, "%s%s", test_root ? test_root : "", path);
}

static FILE *test_file(const char *name)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", test_root, name);
    return fopen(path, "re");
}

/* The passwd and group entries as they are now: read again before each
 * question, since the commands change them. */
static void load(void)
{
    for (size_t i = 0; i < user_count; i++) {
        free(users[i].name);
        free(users[i].shell);
        free(users[i].home);
    }
    for (size_t i = 0; i < group_count; i++) {
        for (char **member = groups[i].members; *member; member++)
            free(*member);
        free(groups[i].members);
        free(groups[i].name);
    }
    free(users);
    free(groups);
    users = NULL;
    groups = NULL;
    user_count = group_count = 0;

    FILE *file = test_root ? test_file("passwd") : NULL;
    if (!test_root)
        setpwent();
    for (struct passwd *entry; (entry = file ? fgetpwent(file) : test_root ? NULL : getpwent());) {
        users = grow(users, (user_count + 1) * sizeof(*users));
        users[user_count].name = copy(entry->pw_name);
        users[user_count].shell = copy(entry->pw_shell ? entry->pw_shell : "");
        users[user_count].home = copy(entry->pw_dir ? entry->pw_dir : "");
        users[user_count].uid = entry->pw_uid;
        users[user_count++].gid = entry->pw_gid;
    }
    if (file)
        fclose(file);
    else if (!test_root)
        endpwent();

    file = test_root ? test_file("group") : NULL;
    if (!test_root)
        setgrent();
    for (struct group *entry; (entry = file ? fgetgrent(file) : test_root ? NULL : getgrent());) {
        size_t count = 0;
        while (entry->gr_mem && entry->gr_mem[count])
            count++;
        groups = grow(groups, (group_count + 1) * sizeof(*groups));
        groups[group_count].name = copy(entry->gr_name);
        groups[group_count].gid = entry->gr_gid;
        groups[group_count].members = allocate((count + 1) * sizeof(char *));
        for (size_t i = 0; i < count; i++)
            groups[group_count].members[i] = copy(entry->gr_mem[i]);
        group_count++;
    }
    if (file)
        fclose(file);
    else if (!test_root)
        endgrent();
}

static bool ends_with(const char *text, const char *end)
{
    size_t length = strlen(text), tail = strlen(end);
    return length >= tail && !strcmp(text + length - tail, end);
}

/* Whether the Linux user is an account: not the system's, and not one locked
 * with /bin/false. */
static bool is_account(const User *user)
{
    return user->uid >= FIRST_UID && user->uid <= LAST_UID && *user->shell &&
           (!strcmp(user->shell, SHARING_SHELL) ||
            !(ends_with(user->shell, "nologin") || ends_with(user->shell, "false")));
}

static bool logs_on(const User *user)
{
    return strcmp(user->shell, SHARING_SHELL) != 0;
}

/* The passwd entry of NAME, whatever its uid, or NULL. */
static const User *passwd_of(const char *name)
{
    load();
    for (size_t i = 0; i < user_count; i++)
        if (!strcmp(users[i].name, name))
            return &users[i];
    return NULL;
}

static const User *account_named(const char *name)
{
    load();
    for (size_t i = 0; i < user_count; i++)
        if (is_account(&users[i]) && !strcmp(users[i].name, name))
            return &users[i];
    return NULL;
}

static const User *account_by_uid(uid_t uid)
{
    load();
    for (size_t i = 0; i < user_count; i++)
        if (is_account(&users[i]) && users[i].uid == uid)
            return &users[i];
    return NULL;
}

/* Whether USER is in GROUP: listed as a member, or its primary group. (No
 * load: USER points into what was loaded.) */
static bool in_group(const User *user, const char *group)
{
    for (size_t i = 0; i < group_count; i++) {
        if (strcmp(groups[i].name, group))
            continue;
        if (user->gid == groups[i].gid)
            return true;
        for (char **member = groups[i].members; *member; member++)
            if (!strcmp(*member, user->name))
                return true;
        return false;
    }
    return false;
}

/* The administrators' group: sudo (Debian, Ubuntu), else wheel (Arch, Fedora).
 * (No load: it looks at what was loaded.) */
static const char *admin_group(void)
{
    bool wheel = false;
    for (size_t i = 0; i < group_count; i++) {
        if (!strcmp(groups[i].name, "sudo"))
            return "sudo";
        wheel |= !strcmp(groups[i].name, "wheel");
    }
    return wheel ? "wheel" : "sudo";
}

/* Whether nobody else could administer the computer without USER: an
 * administrator who cannot log on does not count. */
static bool is_last_admin(const User *user)
{
    size_t admins = 0;
    bool among = false;
    for (size_t i = 0; i < user_count; i++)
        if (is_account(&users[i]) && in_group(&users[i], admin_group()) && logs_on(&users[i])) {
            admins++;
            among |= &users[i] == user;
        }
    return admins == 1 && among;
}

/* The commands that change them --------------------------------------------------- */

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* Run ARGV with INPUT on its stdin and wait TIMEOUT seconds: its exit status
 * (255 for a signal) with what it wrote, stderr before stdout, in OUTPUT; -1
 * when there is no such program, -2 when it did not end. */
static int run(char *const argv[], const char *input, char *output, size_t size)
{
    char program[PATH_MAX];
    int in[2], out[2], err[2], failed[2];
    char errors[1024] = "", written[1024] = "";
    size_t error_length = 0, written_length = 0;

    snprintf(program, sizeof(program), "%s%s", test_root ? test_root : "", argv[0]);
    output[0] = 0;
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC) || pipe2(err, O_CLOEXEC) || pipe2(failed, O_CLOEXEC))
        return -1;
    pid_t child = fork();
    if (child < 0)
        return -1;
    if (!child) {
        char *environment[] = { "LC_ALL=C.UTF-8", "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
        dup2(in[0], 0);
        dup2(out[1], 1);
        dup2(err[1], 2);
        signal(SIGPIPE, SIG_DFL);
        execve(program, argv, environment);
        int reason = errno;
        if (write(failed[1], &reason, sizeof(reason)) < 0)
            _exit(127);
        _exit(127);
    }
    close(in[0]);
    close(out[1]);
    close(err[1]);
    close(failed[1]);
    int reason = 0;
    bool missing = read(failed[0], &reason, sizeof(reason)) == sizeof(reason);
    close(failed[0]);

    size_t sent = 0, length = input ? strlen(input) : 0;
    double end = now() + timeout;
    bool timed_out = false;
    if (!length) {
        close(in[1]);
        in[1] = -1;
    }
    while (out[0] >= 0 || err[0] >= 0) {
        struct pollfd fds[3] = { { in[1], POLLOUT, 0 }, { out[0], POLLIN, 0 }, { err[0], POLLIN, 0 } };
        double left = end - now();
        if (left <= 0 || poll(fds, 3, (int)(left * 1000) + 1) == 0) {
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
        for (int i = 1; i <= 2; i++) {
            int *fd = i == 1 ? &out[0] : &err[0];
            char *buffer = i == 1 ? written : errors;
            size_t *used = i == 1 ? &written_length : &error_length;
            if (*fd < 0 || !(fds[i].revents & (POLLIN | POLLERR | POLLHUP)))
                continue;
            char chunk[512];
            ssize_t n = read(*fd, chunk, sizeof(chunk));
            if (n <= 0) {
                close(*fd);
                *fd = -1;
                continue;
            }
            size_t room = sizeof(written) - 1 - *used;
            memcpy(buffer + *used, chunk, (size_t)n < room ? (size_t)n : room);
            *used += (size_t)n < room ? (size_t)n : room;
            buffer[*used] = 0;
        }
    }
    if (in[1] >= 0)
        close(in[1]);
    if (out[0] >= 0)
        close(out[0]);
    if (err[0] >= 0)
        close(err[0]);
    if (timed_out)
        kill(child, SIGKILL);
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR)
        ;
    snprintf(output, size, "%s", errors[0] ? errors : written);
    if (missing)
        return reason == ENOENT ? -1 : 126;
    if (timed_out)
        return -2;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 255;
}

/* TEXT's words with one space between them, in place. */
static void join_words(char *text)
{
    char *to = text;
    bool gap = false;
    for (const char *from = text; *from; from++) {
        if (strchr(" \t\n\r\v\f", *from)) {
            gap = to != text;
            continue;
        }
        if (gap)
            *to++ = ' ';
        gap = false;
        *to++ = *from;
    }
    *to = 0;
}

/* Run ARGV (NULL at the end); its failure is refused with what the command said. */
static bool command(const char *input, ...)
{
    char *argv[16], output[1024];
    int count = 0;
    va_list arguments;
    va_start(arguments, input);
    while (count < 15 && (argv[count] = va_arg(arguments, char *)))
        count++;
    argv[count] = NULL;
    va_end(arguments);
    int status = run(argv, input, output, sizeof(output));
    if (status == -1)
        return refuse(NOT_SUPPORTED, "%s is not installed", argv[0]);
    if (status == -2)
        return refuse(UNEXP_NET_ERR, "%s did not end", argv[0]);
    if (!status)
        return true;
    join_words(output);
    if (!*output)
        snprintf(output, sizeof(output), "%s failed", argv[0]);
    return refuse(status == 8 && !strcmp(argv[0], USERDEL) ? BUSY : UNEXP_NET_ERR, "%s", output);
}

/* The same, where failing is harmless: nothing is said of it. */
static void attempt(char *const argv[])
{
    char output[64];
    run(argv, NULL, output, sizeof(output));
}

/* The changes ------------------------------------------------------------------- */

static bool check_name(const char *name)
{
    size_t length = strlen(name);
    bool ok = length >= 1 && length <= 32 && ((name[0] >= 'a' && name[0] <= 'z') || name[0] == '_');
    for (size_t i = 1; ok && i < length; i++)
        ok = (name[i] >= 'a' && name[i] <= 'z') || (name[i] >= '0' && name[i] <= '9') || name[i] == '_' ||
             name[i] == '-';
    return ok || refuse(BAD_USERNAME, "The user name is not valid");
}

static bool check_fullname(const char *fullname)
{
    size_t characters = 0;
    for (const unsigned char *c = (const unsigned char *)fullname; *c; c++)
        characters += (*c & 0xc0) != 0x80;
    if (characters > 256 || strpbrk(fullname, ":,\n\r"))
        return refuse(INVALID_PARAMETER, "The full name has a character that is not allowed");
    return true;
}

static bool check_password(const char *password)
{
    if (strpbrk(password, "\n\r"))
        return refuse(INVALID_PARAMETER, "The password has a line break");
    if (!*password)
        return refuse(PASSWORD_TOO_SHORT, "The password is empty");
    return true;
}

static const User *account_of(const char *name)
{
    const User *account = account_named(name);
    if (!account)
        refuse(USER_NOT_FOUND, "There is no account %s", name);
    return account;
}

static bool set_password(const char *name, const char *password)
{
    size_t size = strlen(name) + 2 * strlen(password) + 4;
    char *input = allocate(size);
    snprintf(input, size, "%s:%s\n", name, password);
    bool ok = command(input, CHPASSWD, NULL);
    if (ok) {
        snprintf(input, size, "%s\n%s\n", password, password);
        ok = command(input, SMBPASSWD, "-a", "-s", name, NULL);
    }
    explicit_bzero(input, size);
    free(input);
    return ok;
}

/* Take NAME's password away, and Samba's copy of it: the old one must not open
 * the shared folders any longer. */
static bool clear_password(const char *name)
{
    if (!command(NULL, PASSWD, "-d", name, NULL))
        return false;
    /* Failing there is harmless: no entry. */
    char *forget[] = { PDBEDIT, "-x", "-u", (char *)name, NULL };
    attempt(forget);
    return true;
}

static bool allows_no_password(void)
{
    char path[PATH_MAX];
    struct stat st;
    path_on(path, RETAIN_XP_INSECURE);
    return !lstat(path, &st) && S_ISREG(st.st_mode);
}

/* A home folder for NAME that is not there yet, below useradd's own HOME: an
 * account that was deleted with "Keep Files" may have left one of that name.
 * The next is NAME.000, as XP numbers a second profile of the same name. */
static bool new_home(const char *name, char home[PATH_MAX])
{
    char path[PATH_MAX], base[1024] = "/home", line[1024];
    struct stat st;

    path_on(path, "/etc/default/useradd");
    FILE *file = fopen(path, "re");
    while (file && fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "HOME=/", 6))
            snprintf(base, sizeof(base), "%s", line + 5);
    }
    if (file)
        fclose(file);
    for (int i = -1; i < 1000; i++) {
        if (i < 0)
            snprintf(home, PATH_MAX, "%s/%s", base, name);
        else
            snprintf(home, PATH_MAX, "%s/%s.%03d", base, name, i);
        path_on(path, home);
        if (lstat(path, &st) && errno == ENOENT)
            return true;
    }
    return refuse(UNEXP_NET_ERR, "There is no free home folder for %s", name);
}

static bool add(const char *name, const char *fullname, const char *password)
{
    char home[PATH_MAX];
    if (!check_name(name) || !check_fullname(fullname) || (*password && !check_password(password)))
        return false;
    if (strpbrk(password, "\n\r"))
        return refuse(INVALID_PARAMETER, "The password has a line break");
    if (passwd_of(name))
        return refuse(USER_EXISTS, "The user %s already exists", name);
    if (!new_home(name, home) ||
        !command(NULL, USERADD, "-m", "-d", home, "-s", LOGIN_SHELL, "-G", "users", "-c", fullname, name, NULL))
        return false;
    /* useradd leaves it locked ("!"), and so it stays without a password: it
     * logs on once it gets one. */
    if (!(*password ? set_password(name, password) : !allows_no_password() || clear_password(name))) {
        /* Nothing is left half made: the account goes with its folder again,
         * which useradd made just now (new_home). */
        char *undo[] = { USERDEL, "-r", (char *)name, NULL };
        attempt(undo);
        return false;
    }
    return true;
}

/* The picture of the Welcome screen goes with the account: a new one of the
 * same name could not replace it. Most accounts have none. */
static void forget_picture(const char *name)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/var/lib/win4wine/pictures/%s", test_root ? test_root : "", name);
    unlink(path);
    /* and what its lock screen said there (greeter/xp-lock.c) */
    snprintf(path, sizeof(path), "%s/var/lib/win4wine/pictures/.programs-%s", test_root ? test_root : "", name);
    unlink(path);
}

#define PICTURE_SIDE 48
#define PICTURE_BYTES (54 + PICTURE_SIDE * PICTURE_SIDE * 3)

static unsigned long little(const unsigned char *at, int bytes)
{
    unsigned long value = 0;
    while (bytes--)
        value = value << 8 | at[bytes];
    return value;
}

/* The bitmap that XP's User Accounts writes (useraccounts.c), and nothing else:
 * the logon screen reads it before anyone has logged on. */
static bool is_picture(const unsigned char *data)
{
    return data[0] == 'B' && data[1] == 'M' && little(data + 2, 4) == PICTURE_BYTES && little(data + 10, 4) == 54 &&
           little(data + 14, 4) == 40 && little(data + 18, 4) == PICTURE_SIDE &&
           little(data + 22, 4) == PICTURE_SIDE && little(data + 26, 2) == 1 && little(data + 28, 2) == 24 &&
           little(data + 30, 4) == 0;
}

/* Gives NAME the picture FILE on the logon screen. FILE is opened with the
 * caller's rights and must be theirs, so that this shows nobody a file that
 * they could not read. What is written is NAME's own, as the logon screen wants
 * it, and so NAME can change it later. */
static bool picture(uid_t caller, const char *name, const char *file)
{
    const User *account;
    unsigned char data[PICTURE_BYTES + 1];
    char path[PATH_MAX], temporary[PATH_MAX];
    const char *root = test_root ? test_root : "";
    struct stat st;
    size_t length = 0;
    ssize_t n = 0;
    uid_t self = geteuid();

    if (!check_name(name) || !(account = account_of(name)))
        return false;
    if (file[0] != '/')
        return refuse(INVALID_PARAMETER, "The picture has no full path");
    if (!self && seteuid(caller))
        return refuse(UNEXP_NET_ERR, "The picture cannot be read");
    int fd = open(file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (!self && seteuid(0))
        _exit(1);
    bool ok = fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == (self ? self : caller);
    while (ok && length < sizeof(data) && (n = read(fd, data + length, sizeof(data) - length)) > 0)
        length += n;
    if (fd >= 0)
        close(fd);
    if (!ok || n < 0 || length != PICTURE_BYTES || !is_picture(data))
        return refuse(INVALID_PARAMETER, "Not an account's picture");

    /* Every user may write in the folder: a new file, under a name that is no
     * account's, takes the place of what is there without following it. */
    snprintf(path, sizeof(path), "%s/var/lib/win4wine/pictures/%s", root, name);
    snprintf(temporary, sizeof(temporary), "%s/var/lib/win4wine/pictures/.%s.%ld", root, name, (long)getpid());
    if ((fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)) < 0)
        return refuse(NOT_SUPPORTED, "The logon screen's pictures cannot be written (greeter/install.sh)");
    ok = write(fd, data, length) == (ssize_t)length && !fchmod(fd, 0644) &&
         (self || !fchown(fd, account->uid, account->gid));
    if (close(fd))
        ok = false;
    if (!ok || rename(temporary, path)) {
        unlink(temporary);
        return refuse(UNEXP_NET_ERR, "The logon screen's picture cannot be written");
    }
    return true;
}

/* The account's home folder, opened, when it is its own; else -1. */
static int open_home(const User *account)
{
    char path[PATH_MAX];
    struct stat st;
    if (account->home[0] != '/')
        return -1;
    path_on(path, account->home);
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd >= 0 && (fstat(fd, &st) || st.st_uid != (test_root ? geteuid() : account->uid))) {
        close(fd);
        return -1;
    }
    return fd;
}

static bool delete(uid_t caller, const char *name, bool files)
{
    const User *account;
    if (!check_name(name) || !(account = account_of(name)))
        return false;
    if (account->uid == caller)
        return refuse(ACCESS_DENIED, "The account in use cannot be deleted");
    if (is_last_admin(account))
        return refuse(LAST_ADMIN, "The last administrator cannot be removed");
    /* The home folder stays unless its files are to go, but as root's: Linux
     * gives the uid to the next account, which must not read it. (userdel itself leaves
     * a folder that is not the user's own, or that holds another user's.)
     * Samba's entry goes after the account, so that a busy one keeps its
     * password. Failing there is harmless: no entry. */
    if (files)
        timeout = FILES_TIMEOUT;
    int home = open_home(account);
    bool ok = files ? command(NULL, USERDEL, "-r", name, NULL) : command(NULL, USERDEL, name, NULL);
    /* userdel can fail with the account gone: its folder could not be deleted. */
    if (!ok && passwd_of(name)) {
        if (home >= 0)
            close(home);
        return false;
    }
    /* (Where the folder was deleted, this changes nothing any more.) */
    if (home >= 0) {
        if ((fchmod(home, 0700) || (!test_root && fchown(home, 0, 0))) && ok)
            ok = refuse(UNEXP_NET_ERR, "The home folder of %s could not be closed to other accounts", name);
        close(home);
    }
    forget_picture(name);
    char *forget[] = { PDBEDIT, "-x", "-u", (char *)name, NULL };
    attempt(forget);
    return ok;
}

static bool password(const char *name, const char *new)
{
    return check_name(name) && account_of(name) && check_password(new) && set_password(name, new);
}

static bool no_password(const char *name)
{
    if (!check_name(name) || !account_of(name))
        return false;
    if (!allows_no_password())
        return refuse(PASSWORD_TOO_SHORT, "An account needs a password here");
    return clear_password(name);
}

/* Writes LOCKED_LIST again from SHADOW: useradd's "!" (Fedora: "!!") is an
 * account without a password yet; one that an administrator locked keeps its
 * password behind the "!". The logon screens take the list only while it is
 * newer than SHADOW, so that a password set without this program does not leave
 * a wrong one. Failing is harmless: they then say what they say otherwise. */
static void list_locked(void)
{
    char path[PATH_MAX], temporary[PATH_MAX + 8], shadow[PATH_MAX];
    path_on(shadow, SHADOW);
    path_on(path, LOCKED_LIST);
    snprintf(temporary, sizeof(temporary), "%s.new", path);
    FILE *from = fopen(shadow, "re");
    if (!from)
        return;
    unlink(temporary);
    int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    FILE *to = fd >= 0 ? fdopen(fd, "w") : NULL;
    if (to) {
        load();
        for (struct spwd *entry; (entry = fgetspent(from));) {
            if (!entry->sp_pwdp || (strcmp(entry->sp_pwdp, "!") && strcmp(entry->sp_pwdp, "!!")))
                continue;
            for (size_t i = 0; i < user_count; i++)
                if (is_account(&users[i]) && logs_on(&users[i]) && !strcmp(users[i].name, entry->sp_namp))
                    fprintf(to, "%s\n", entry->sp_namp);
        }
        bool ok = !ferror(to) && !fchmod(fd, 0644);
        if (fclose(to) || !ok || rename(temporary, path))
            unlink(temporary);
    }
    fclose(from);
}

static bool fullname(const char *name, const char *new)
{
    if (!check_name(name) || !check_fullname(new) || !account_of(name) ||
        !command(NULL, USERMOD, "-c", new, name, NULL))
        return false;
    /* Samba keeps the full name it found when it made the entry. Failing here
     * is harmless: an account without an entry has no copy to change. */
    size_t size = strlen(new) + 16;
    char *option = allocate(size);
    snprintf(option, size, "--fullname=%s", new);
    char *rename[] = { PDBEDIT, "-r", "-u", (char *)name, option, NULL };
    attempt(rename);
    free(option);
    return true;
}

static bool group(const char *action, const char *group_name, const char *name)
{
    const User *account;
    if (!check_name(name))
        return false;
    /* The groups XP's accounts may be in: Power Users and Users are both "users". */
    if (strcmp(group_name, "sudo") && strcmp(group_name, "users"))
        return refuse(INVALID_PARAMETER, "Not a group win4wine manages: %s", group_name);
    if (!(account = account_of(name)))
        return false;
    if (!strcmp(group_name, "sudo"))
        group_name = admin_group();
    if (!strcmp(action, "add")) {
        if (in_group(account, group_name))
            return refuse(MEMBER_IN_ALIAS, "%s is in %s already", name, group_name);
        return command(NULL, GPASSWD, "-a", name, group_name, NULL);
    }
    if (!strcmp(action, "remove")) {
        if (!in_group(account, group_name))
            return refuse(MEMBER_NOT_IN_ALIAS, "%s is not in %s", name, group_name);
        if (!strcmp(group_name, admin_group()) && is_last_admin(account))
            return refuse(LAST_ADMIN, "The last administrator cannot be removed");
        return command(NULL, GPASSWD, "-d", name, group_name, NULL);
    }
    return refuse(INVALID_PARAMETER, "Unknown action: %s", action);
}

/* Run the operation in ARGV (without the program's name), with what was on stdin. */
/* XP's "Change the way users log on or off": XP's greeter configuration, which
 * the logon screen reads at each logon and the session watches. */
#define LOGON_CONFIG "/etc/win4wine/greeter.json"
#define WIN2K_CONFIG "/etc/win4wine/win2k-greeter.json"
#define CLASSIC_GREETER "/usr/local/libexec/win4wine-xp-classic-greeter"

/* TEXT, a JSON object, with KEY at true or false; NULL if KEY holds something else. */
static char *with_flag(const char *text, const char *key, bool value)
{
    char quoted[64];
    snprintf(quoted, sizeof(quoted), "\"%s\"", key);
    const char *flag = value ? "true" : "false", *found = strstr(text, quoted), *start, *end;
    if (found) {
        start = found + strlen(quoted);
        start += strspn(start, " \t\r\n");
        if (*start != ':')
            return NULL;
        start++;
        start += strspn(start, " \t\r\n");
        if (!strncmp(start, "true", 4))
            end = start + 4;
        else if (!strncmp(start, "false", 5))
            end = start + 5;
        else
            return NULL;
    } else {
        if (!(start = strchr(text, '{')))
            return NULL;
        end = ++start;
    }
    size_t size = strlen(text) + strlen(quoted) + 16;
    char *out = allocate(size);
    if (found)
        snprintf(out, size, "%.*s%s%s", (int)(start - text), text, flag, end);
    else {
        const char *rest = end + strspn(end, " \t\r\n");
        snprintf(out, size, "%.*s%s: %s%s%s", (int)(start - text), text, quoted, flag, *rest == '}' ? "" : ", ", end);
    }
    return out;
}

/* LOGON_CONFIG's text, to be freed; NULL (refused) without XP's logon screen. */
static char *read_logon_config(const char *config)
{
    char text[8192];
    FILE *file = fopen(config, "re");
    if (!file) {
        refuse(NOT_SUPPORTED, "XP's logon screen is not installed (scripts/setup.sh --shell xp --greeter)");
        return NULL;
    }
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = 0;
    if (length == sizeof(text) - 1) {
        refuse(UNEXP_NET_ERR, "%s cannot be changed", LOGON_CONFIG);
        return NULL;
    }
    return copy(text);
}

/* Writes TEXT, which it frees, in one piece: the logon screen may be reading. */
static bool write_logon_config(const char *config, char *text)
{
    char temporary[PATH_MAX + 8];
    if (!text)
        return refuse(UNEXP_NET_ERR, "%s cannot be changed", LOGON_CONFIG);
    snprintf(temporary, sizeof(temporary), "%s.new", config);
    FILE *file = fopen(temporary, "we");
    bool written = file && fputs(text, file) >= 0 && !fchmod(fileno(file), 0644);
    if (file && fclose(file))
        written = false;
    free(text);
    if (!written || rename(temporary, config)) {
        unlink(temporary);
        return refuse(UNEXP_NET_ERR, "%s cannot be written", LOGON_CONFIG);
    }
    return true;
}

/* XP's "Require users to press Ctrl+Alt+Delete"; Windows 2000's logon screen follows it where it is installed. */
static bool ctrl_alt_delete(const char *wanted)
{
    char config[PATH_MAX], *text;
    if (strcmp(wanted, "on") && strcmp(wanted, "off"))
        return refuse(INVALID_PARAMETER, "Not a logon option");
    snprintf(config, sizeof(config), "%s%s", test_root ? test_root : "", LOGON_CONFIG);
    if (!(text = read_logon_config(config)))
        return false;
    char *changed = with_flag(text, "ctrl_alt_del", !strcmp(wanted, "on"));
    free(text);
    if (!write_logon_config(config, changed))
        return false;
    snprintf(config, sizeof(config), "%s%s", test_root ? test_root : "", WIN2K_CONFIG);
    if (access(config, F_OK))
        return true;
    if (!(text = read_logon_config(config)))
        return false;
    changed = with_flag(text, "ctrl_alt_del", !strcmp(wanted, "on"));
    free(text);
    return write_logon_config(config, changed);
}

static bool logon_options(const char *welcome, const char *switching)
{
    if ((strcmp(welcome, "on") && strcmp(welcome, "off")) || (strcmp(switching, "on") && strcmp(switching, "off")))
        return refuse(INVALID_PARAMETER, "Not a logon option");
    bool use_welcome = !strcmp(welcome, "on");
    /* As XP: Fast User Switching needs the Welcome screen. */
    bool use_switching = use_welcome && !strcmp(switching, "on");
    char config[PATH_MAX], greeter[PATH_MAX], *text;
    snprintf(config, sizeof(config), "%s%s", test_root ? test_root : "", LOGON_CONFIG);
    snprintf(greeter, sizeof(greeter), "%s%s", test_root ? test_root : "", CLASSIC_GREETER);
    if (!use_welcome && access(greeter, X_OK))
        return refuse(NOT_SUPPORTED, "The classic logon is not installed (scripts/setup.sh --shell xp --greeter)");
    if (!(text = read_logon_config(config)))
        return false;
    char *first = with_flag(text, "classic_logon", !use_welcome);
    char *second = first ? with_flag(first, "fast_user_switching", use_switching) : NULL;
    free(text);
    free(first);
    return write_logon_config(config, second);
}

static bool operate(uid_t caller_uid, int argc, char **argv, char *input)
{
    /* The account that asks: it must be an administrator. */
    const User *caller = account_by_uid(caller_uid);
    if (!caller || !in_group(caller, admin_group()))
        return refuse(ACCESS_DENIED, "Only members of %s may change accounts", admin_group());
    const char *op = argc ? argv[0] : "";
    /* A password is the one line on stdin, and nothing may follow it. */
    char *line_end = strchr(input, '\n');
    if (line_end && line_end[1])
        return refuse(INVALID_PARAMETER, "Only the password goes on stdin");
    if (line_end)
        *line_end = 0;
    if (!strcmp(op, "add") && argc == 3)
        return add(argv[1], argv[2], input);
    if (!strcmp(op, "delete") && argc == 2)
        return delete(caller_uid, argv[1], false);
    if (!strcmp(op, "delete") && argc == 3 && !strcmp(argv[2], "files"))
        return delete(caller_uid, argv[1], true);
    if (!strcmp(op, "password") && argc == 2)
        return password(argv[1], input);
    if (!strcmp(op, "nopassword") && argc == 2)
        return no_password(argv[1]);
    if (!strcmp(op, "fullname") && argc == 3)
        return fullname(argv[1], argv[2]);
    if (!strcmp(op, "group") && argc == 4)
        return group(argv[1], argv[2], argv[3]);
    if (!strcmp(op, "picture") && argc == 3)
        return picture(caller_uid, argv[1], argv[2]);
    if (!strcmp(op, "cad") && argc == 2)
        return ctrl_alt_delete(argv[1]);
    if (!strcmp(op, "logon") && argc == 3)
        return logon_options(argv[1], argv[2]);
    return refuse(INVALID_PARAMETER, "Not an operation of win4wine-account");
}

/* Refuse to run unless this is the installed copy, as root, from pkexec. */
static void check_setup(void)
{
    char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    const char *problem = NULL;
    if (geteuid() != 0)
        problem = "win4wine-account runs as root (through pkexec)";
    else if (length < 0 || (self[length] = 0, strcmp(self, INSTALLED)))
        problem = "win4wine-account runs only from " INSTALLED;
    else if (!getenv("PKEXEC_UID"))
        problem = "win4wine-account runs only through pkexec";
    if (problem) {
        fprintf(stderr, "%s\n", problem);
        exit(1);
    }
}

int main(int argc, char **argv)
{
    static char input[4096];
    const char *test = getenv("WIN4WINE_ACCOUNT_TEST"), *caller = getenv("PKEXEC_UID");
    if (test && *test && geteuid() != 0 && getuid() != 0)
        test_root = test;
    else
        check_setup();
    if (!caller) {
        fputs("win4wine-account runs only through pkexec\n", stderr);
        return 1;
    }
    char *end;
    errno = 0;
    unsigned long uid = strtoul(caller, &end, 10);
    if (errno || !*caller || *end || uid > 0xfffffffeul) {
        fputs("win4wine-account: PKEXEC_UID is not a user\n", stderr);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    bool too_long = false;
    if (argc > 1 && (!strcmp(argv[1], "add") || !strcmp(argv[1], "password"))) {
        size_t length = 0;
        ssize_t n;
        while ((n = read(0, input + length, sizeof(input) - 1 - length)) > 0)
            length += n;
        too_long = length == sizeof(input) - 1;
        input[length] = 0;
        /* A line's end as Windows writes it is the end of the line all the same. */
        if (length >= 2 && !strcmp(input + length - 2, "\r\n"))
            strcpy(input + length - 2, "\n");
    }
    bool ok = too_long ? refuse(INVALID_PARAMETER, "Only the password goes on stdin")
                       : operate((uid_t)uid, argc - 1, argv + 1, input);
    explicit_bzero(input, sizeof(input));
    list_locked();   /* also after a failure: Linux may have the password, and only Samba not */
    if (ok)
        fputs("ok\n", stdout);
    else
        printf("error\n%d\n%s\n", refusal, refusal_text);
    return 0;
}
