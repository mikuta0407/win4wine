/* Change this computer's accounts for XP's and Windows 7's User Accounts. Runs as root,
 * through pkexec.
 *
 *   win4wine-account add NAME FULLNAME       the password on stdin, one line; an empty
 *                                            one leaves the account locked (Windows 7's
 *                                            User Accounts makes it without one)
 *   win4wine-account delete NAME
 *   win4wine-account password NAME           the password on stdin, one line
 *   win4wine-account fullname NAME FULLNAME
 *   win4wine-account group add|remove sudo|users NAME
 *
 * Installed as /usr/local/libexec/win4wine-account, a root-owned copy of
 * .local/bridge/win4wine-account (session/account-setup.c makes it). It runs
 * only from there, as pkexec's caller: it refuses to run otherwise, so that no
 * file the user can write ever runs as root. The caller (PKEXEC_UID) must be
 * an administrator: in the group sudo, or wheel where there is no sudo (Arch,
 * Fedora). "sudo" in the commands names that group either way.
 *
 * An account is a Linux user with a uid from 1000 to 59999 and a login shell,
 * or nologin's. A new one gets nologin's: it is for sharing only. It opens the
 * shared folders with its password, but cannot log on, at the logon screen
 * (which leaves it out) or elsewhere: an account of its own has no XP desktop
 * yet. Every command is run with a list of arguments, never through a shell,
 * and no password goes on a command line or into a message.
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
#define FIRST_UID 1000
#define LAST_UID 59999
/* The shell of an account for sharing only. LightDM hides it from the logon
 * screen (hidden-shells in /etc/lightdm/users.conf). */
#define SHARING_SHELL "/usr/sbin/nologin"
/* The commands, by their absolute paths: pkexec does not give a search path. */
#define USERADD "/usr/sbin/useradd"
#define USERDEL "/usr/sbin/userdel"
#define USERMOD "/usr/sbin/usermod"
#define CHPASSWD "/usr/sbin/chpasswd"
#define GPASSWD "/usr/bin/gpasswd"
#define SMBPASSWD "/usr/bin/smbpasswd"
/* Samba's entry is renamed and removed with pdbedit: smbpasswd cannot rename,
 * and its -x refuses once the Linux user is gone. */
#define PDBEDIT "/usr/bin/pdbedit"
#define TIMEOUT 30

/* Windows' error codes, and netapi32's (lmerr.h). */
enum {
    ACCESS_DENIED = 5, NOT_SUPPORTED = 50, UNEXP_NET_ERR = 59, INVALID_PARAMETER = 87, BUSY = 170,
    MEMBER_NOT_IN_ALIAS = 1377, MEMBER_IN_ALIAS = 1378, BAD_USERNAME = 2202, USER_NOT_FOUND = 2221,
    USER_EXISTS = 2224, PASSWORD_TOO_SHORT = 2245, LAST_ADMIN = 2452,
};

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
    char *name, *shell;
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
    double end = now() + TIMEOUT;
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

static bool add(const char *name, const char *fullname, const char *password)
{
    if (!check_name(name) || !check_fullname(fullname) || (*password && !check_password(password)))
        return false;
    if (strpbrk(password, "\n\r"))
        return refuse(INVALID_PARAMETER, "The password has a line break");
    if (passwd_of(name))
        return refuse(USER_EXISTS, "The user %s already exists", name);
    if (!command(NULL, USERADD, "-m", "-s", SHARING_SHELL, "-G", "users", "-c", fullname, name, NULL))
        return false;
    /* Without a password useradd leaves it locked ("!"): nobody opens it
     * until one is made for it. */
    if (*password && !set_password(name, password)) {
        /* Nothing is left half made: the account goes with its folder again. */
        char *undo[] = { USERDEL, "-r", (char *)name, NULL };
        attempt(undo);
        return false;
    }
    return true;
}

static bool delete(uid_t caller, const char *name)
{
    const User *account;
    if (!check_name(name) || !(account = account_of(name)))
        return false;
    if (account->uid == caller)
        return refuse(ACCESS_DENIED, "The account in use cannot be deleted");
    if (is_last_admin(account))
        return refuse(LAST_ADMIN, "The last administrator cannot be removed");
    /* The home folder stays. Samba's entry goes after the account, so that a
     * busy one keeps its password. Failing there is harmless: no entry. */
    if (!command(NULL, USERDEL, name, NULL))
        return false;
    char *forget[] = { PDBEDIT, "-x", "-u", (char *)name, NULL };
    attempt(forget);
    return true;
}

static bool password(const char *name, const char *new)
{
    return check_name(name) && account_of(name) && check_password(new) && set_password(name, new);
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
        return delete(caller_uid, argv[1]);
    if (!strcmp(op, "password") && argc == 2)
        return password(argv[1], input);
    if (!strcmp(op, "fullname") && argc == 3)
        return fullname(argv[1], argv[2]);
    if (!strcmp(op, "group") && argc == 4)
        return group(argv[1], argv[2], argv[3]);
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
    if (ok)
        fputs("ok\n", stdout);
    else
        printf("error\n%d\n%s\n", refusal, refusal_text);
    return 0;
}
