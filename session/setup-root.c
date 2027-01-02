/* What win4wine's settings tool (w4w setup-tool) does as root.
 *
 *   win4wine-setup-root broker
 *       Run by pkexec after an administrator's password, once for an update or
 *       a new shell. Its standard input is a socket of the program that asked:
 *       each message there is a command to run as root, with the files that are
 *       its standard input, output and error, its folder, and the socket that
 *       gets its exit status. It ends with that program, or when told to.
 *   sudo COMMAND [ARGUMENTS...]
 *       The same program under the name "sudo", first in the PATH of the
 *       scripts/setup.sh that the tool runs: it hands COMMAND to the broker,
 *       through the inherited socket $WIN4WINE_ROOT_FD, so that one password
 *       is enough for the whole run. sudo's own options are not known here.
 *   win4wine-setup-root login-screen SESSION
 *       Run by pkexec without a password: the next login starts SESSION
 *       (xp-shell, windows7-shell-wayland, ...), one that is installed, and
 *       where win4wine's login screens are used, that of its shell shows.
 *       The boot screen follows (below).
 *   win4wine-setup-root boot-screen [SHELL]
 *       Run by boot/install.sh and scripts/setup.sh: the boot and shutdown
 *       screens are those of the shell in login-session, or else of SHELL
 *       (xp, win7, win2k or reactos).
 *
 * The broker runs what it is given: whoever has the socket is root. Only the
 * tool's own children inherit it, and scripts/setup.sh is as trusted with sudo.
 *
 * account-setup (session/account-setup.c) installs it as
 * /usr/local/libexec/win4wine-setup-root with its polkit actions. Only the C
 * library, as the other root programs. For tests, WIN4WINE_TEST_ROOT stands
 * for / while it does not run as root. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define LONGEST 65536   /* a command with its arguments */
#define FDS 5           /* stdin, stdout, stderr, the folder, the answer's socket */

static int fail(const char *what)
{
    fprintf(stderr, "win4wine-setup-root: %s: %s\n", what, strerror(errno));
    return 1;
}

/* The client: sudo's place ---------------------------------------------------- */

static int client(int argc, char **argv)
{
    const char *number = getenv("WIN4WINE_ROOT_FD");
    int broker = number ? atoi(number) : -1, pair[2];
    static char text[LONGEST];
    size_t length = 0;
    if (argc < 2 || argv[1][0] == '-' || broker < 3) {
        fprintf(stderr, "sudo: only COMMAND [ARGUMENTS...], from win4wine's settings tool\n");
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        size_t n = strlen(argv[i]) + 1;
        if (length + n > sizeof(text)) {
            errno = E2BIG;
            return fail(argv[1]);
        }
        memcpy(text + length, argv[i], n);
        length += n;
    }
    int folder = open(".", O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (folder < 0 || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair))
        return fail("the command's socket");
    int fds[FDS] = { 0, 1, 2, folder, pair[1] };
    /* A closed one of the three stands for /dev/null. */
    for (int i = 0; i < 3; i++)
        if (fcntl(i, F_GETFD) < 0)
            fds[i] = open("/dev/null", O_RDWR | O_CLOEXEC);
    union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(fds))]; } control = { 0 };
    struct iovec data = { text, length };
    struct msghdr message = { .msg_iov = &data, .msg_iovlen = 1, .msg_control = control.bytes,
                              .msg_controllen = sizeof(control.bytes) };
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(fds));
    memcpy(CMSG_DATA(header), fds, sizeof(fds));
    if (sendmsg(broker, &message, MSG_NOSIGNAL) != (ssize_t)length)
        return fail("the administrator's program");
    close(pair[1]);
    int status;
    ssize_t got;
    while ((got = read(pair[0], &status, sizeof(status))) < 0 && errno == EINTR)
        ;
    if (got != sizeof(status)) {
        fprintf(stderr, "sudo: %s did not finish: the administrator's program ended\n", argv[1]);
        return 1;
    }
    return status;
}

/* The broker ------------------------------------------------------------------- */

static void clean_environment(void)
{
    const char *uid = getenv("PKEXEC_UID");
    char *asked = uid ? strdup(uid) : NULL;
    clearenv();
    setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("HOME", "/root", 1);
    setenv("USER", "root", 1);
    setenv("LOGNAME", "root", 1);
    setenv("LANG", "C.UTF-8", 1);
    setenv("TERM", "dumb", 1);
    if (asked) {
        struct passwd *user = getpwuid((uid_t)strtoul(asked, NULL, 10));
        setenv("SUDO_UID", asked, 1);
        if (user)
            setenv("SUDO_USER", user->pw_name, 1);
    }
}

/* A child of the broker for one command: runs it, and answers with its status. */
static void serve(char *text, size_t length, int fds[FDS])
{
    static char *argv[LONGEST / 2 + 1];
    size_t count = 0;
    for (char *p = text; p < text + length; p += strlen(p) + 1)
        argv[count++] = p;
    pid_t pid = fork();
    if (!pid) {
        if (fchdir(fds[3]))
            fail("the folder"); /* one that root may not enter: go on in / */
        /* Out of the way of 0 to 2 first. */
        int moved[3];
        for (int i = 0; i < 3; i++)
            if ((moved[i] = fcntl(fds[i], F_DUPFD_CLOEXEC, 10)) < 0)
                _exit(fail("the command's files"));
        for (int i = 0; i < 3; i++)
            dup2(moved[i], i);
        umask(022);
        execvp(argv[0], argv);
        fprintf(stderr, "sudo: %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    int status = 0, answer = 1;
    if (pid > 0) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
            ;
        answer = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    }
    if (send(fds[4], &answer, sizeof(answer), MSG_NOSIGNAL) < 0)
        _exit(1);
    _exit(0);
}

static int broker(void)
{
    struct ucred peer;
    socklen_t size = sizeof(peer);
    int type = 0;
    socklen_t type_size = sizeof(type);
    if (getsockopt(0, SOL_SOCKET, SO_TYPE, &type, &type_size) || type != SOCK_SEQPACKET ||
        getsockopt(0, SOL_SOCKET, SO_PEERCRED, &peer, &size)) {
        fprintf(stderr, "win4wine-setup-root: its standard input is not the settings tool's socket\n");
        return 2;
    }
    /* The program that made the socket: what it started may outlive it. */
    int asker = (int)syscall(SYS_pidfd_open, peer.pid, 0);
    if (asker < 0)
        return fail("the settings tool");
    fcntl(asker, F_SETFD, FD_CLOEXEC);
    clean_environment();
    signal(SIGCHLD, SIG_DFL);
    if (chdir("/"))
        return fail("/");
    /* The password was right: the tool goes on. */
    if (send(0, "ready", 5, MSG_NOSIGNAL) != 5)
        return fail("the settings tool");
    for (;;) {
        struct pollfd wait[2] = { { 0, POLLIN, 0 }, { asker, POLLIN, 0 } };
        if (poll(wait, 2, 1000) < 0 && errno != EINTR)
            return fail("poll");
        while (waitpid(-1, NULL, WNOHANG) > 0)
            ;
        if (wait[1].revents)
            break;
        if (!wait[0].revents)
            continue;
        static char text[LONGEST];
        int fds[FDS];
        union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(fds))]; } control;
        struct iovec data = { text, sizeof(text) };
        struct msghdr message = { .msg_iov = &data, .msg_iovlen = 1, .msg_control = control.bytes,
                                  .msg_controllen = sizeof(control.bytes) };
        ssize_t length = recvmsg(0, &message, MSG_CMSG_CLOEXEC);
        if (length < 0 && errno == EINTR)
            continue;
        if (length <= 0)
            break; /* all are gone, or an empty message: the work is done */
        struct cmsghdr *header = CMSG_FIRSTHDR(&message);
        int count = 0;
        if (header && header->cmsg_level == SOL_SOCKET && header->cmsg_type == SCM_RIGHTS) {
            count = (int)((header->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            memcpy(fds, CMSG_DATA(header), (size_t)(count < FDS ? count : FDS) * sizeof(int));
        }
        if (count == FDS && !text[length - 1] && text[0] && !(message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) && !fork())
            serve(text, (size_t)length, fds);
        for (int i = 0; i < count && i < FDS; i++)
            close(fds[i]);
    }
    /* A command that still runs ends by itself: a package half installed is worse. */
    while (wait(NULL) > 0 || errno == EINTR)
        ;
    return 0;
}

/* The login screen ------------------------------------------------------------- */

static const struct { const char *session, *greeter; } SHELLS[] = {
    { "xp-shell", "xp" }, { "windows7-shell", "win7" }, { "win2k-shell", "win2k" }, { "reactos-shell", "reactos" },
};

#define SEAT "/etc/lightdm/lightdm.conf.d/95-xp-greeter.conf"
#define GREETERS "/usr/share/xgreeters/"

/* login-screen's status when the session's shell has no login screen installed:
 * its files come with scripts/setup.sh, which this action, asked for without a
 * password, does not run. */
#define NO_SCREEN 3

static const char *root = "";

static bool exists(const char *path)
{
    char full[4096];
    snprintf(full, sizeof(full), "%s%s", root, path);
    return !access(full, F_OK);
}

/* DATA as the file PATH, in one piece. */
static bool put_bytes(const char *path, const void *data, size_t length)
{
    char full[4096], temporary[4200];
    snprintf(full, sizeof(full), "%s%s", root, path);
    snprintf(temporary, sizeof(temporary), "%s.new", full);
    char *slash = strrchr(full, '/');
    *slash = 0;
    if (mkdir(full, 0755) && errno != EEXIST)
        return false;
    *slash = '/';
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0)
        return false;
    bool ok = write(fd, data, length) == (ssize_t)length && !fchmod(fd, 0644);
    ok = !close(fd) && ok;
    if (ok && !rename(temporary, full))
        return true;
    unlink(temporary);
    return false;
}

static bool put(const char *path, const char *text)
{
    return put_bytes(path, text, strlen(text));
}

/* LightDM's file as it is, with win4wine's screen and SESSION in [Seat:*]: the
 * other lines are those of greeter/install.sh (last-picture) or the user's. */
static bool seat_with(const char *session, char *text, size_t size)
{
    char full[4096], old[16384];
    snprintf(full, sizeof(full), "%s" SEAT, root);
    FILE *file = fopen(full, "re");
    if (!file)
        return false;
    size_t length = fread(old, 1, sizeof(old), file);
    bool ok = !ferror(file);
    fclose(file);
    if (!ok)
        return false;
    if (length == sizeof(old)) {
        errno = EFBIG;
        return false;
    }
    old[length] = 0;
    FILE *out = fmemopen(text, size, "w");
    if (!out)
        return false;
    bool done = false;
    char *rest = old, *line;
    while ((line = strsep(&rest, "\n"))) {
        if (!strncmp(line, "greeter-session=", 16) || !strncmp(line, "user-session=", 13) || (!rest && !*line))
            continue;
        fprintf(out, "%s\n", line);
        if (!done && !strcmp(line, "[Seat:*]")) {
            fprintf(out, "greeter-session=win4wine-greeter\nuser-session=%s\n", session);
            done = true;
        }
    }
    if (!done)
        fprintf(out, "[Seat:*]\ngreeter-session=win4wine-greeter\nuser-session=%s\n", session);
    return !fclose(out);
}

/* The boot screen -------------------------------------------------------------- */

/* Plymouth's theme (boot/win4wine-xp.script) cannot read text, only pictures:
 * MARKS has one that is named after the shell. */
#define MARKS "/etc/win4wine/boot-screen/"
/* The same for the first seconds, when an encrypted disk is still locked and
 * only /boot can be read (boot/initramfs/init-top). boot/install.sh makes it. */
#define BOOT_SHELL "/boot/win4wine-shell"
/* The shutdown screen is that of the session that runs, which at a switch is still the old shell's: one named
 * after it, until that session ends (greeter/last-picture.c) or the computer does. */
#define RUNNING "/run/win4wine-shutdown-"

/* No boot screens of win4wine: nothing to do. Their loss does not stop a
 * switch of shells, so a failure is only told. */
static bool boot_screen(const char *shell)
{
    static const unsigned char png[] = {   /* 1x1 */
        0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0,
        0x1f, 0x15, 0xc4, 0x89, 0, 0, 0, 11, 'I', 'D', 'A', 'T', 0x78, 0x9c, 0x63, 0x60, 0, 2, 0, 0, 5, 0, 1, 0x7a,
        0x5e, 0xab, 0x3f, 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82,
    };
    char path[256], text[64];
    const char *before = NULL;
    bool ok = true, running = false;
    if (!exists(MARKS))
        return true;
    for (size_t i = 0; i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++) {
        snprintf(path, sizeof(path), MARKS "%s.png", SHELLS[i].greeter);
        if (exists(path))
            before = SHELLS[i].greeter;
        snprintf(path, sizeof(path), RUNNING "%s.png", SHELLS[i].greeter);
        running = running || exists(path);
    }
    if (before && !running && strcmp(before, shell)) {
        snprintf(path, sizeof(path), RUNNING "%s.png", before);
        if (!put_bytes(path, png, sizeof(png))) {
            fail(path);
            ok = false;
        }
    }
    snprintf(path, sizeof(path), MARKS "%s.png", shell);
    if (!put_bytes(path, png, sizeof(png))) {
        fail(path);
        ok = false;
    } else
        for (size_t i = 0; i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++) {
            char other[4096];
            snprintf(other, sizeof(other), "%s" MARKS "%s.png", root, SHELLS[i].greeter);
            if (strcmp(SHELLS[i].greeter, shell))
                unlink(other);
        }
    snprintf(text, sizeof(text), "%s\n", shell);
    if (exists(BOOT_SHELL) && !put(BOOT_SHELL, text)) {
        fail(BOOT_SHELL);
        ok = false;
    }
    return ok;
}

/* The shell of SESSION's name, also of its Wayland one, or NULL. */
static const char *shell_of(const char *session)
{
    for (size_t i = 0; i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++) {
        size_t length = strlen(SHELLS[i].session);
        if (!strncmp(session, SHELLS[i].session, length) &&
            (!session[length] || session[length] == '\n' || !strncmp(session + length, "-wayland", 8)))
            return SHELLS[i].greeter;
    }
    return NULL;
}

static int boot_screen_again(const char *otherwise)
{
    char full[4096], session[64] = "";
    const char *shell = NULL;
    snprintf(full, sizeof(full), "%s/etc/win4wine/login-session", root);
    FILE *file = fopen(full, "re");
    if (file) {
        if (fgets(session, sizeof(session), file))
            shell = shell_of(session);
        fclose(file);
    }
    for (size_t i = 0; !shell && otherwise && i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++)
        if (!strcmp(otherwise, SHELLS[i].greeter))
            shell = SHELLS[i].greeter;
    if (!shell) {
        fprintf(stderr, "win4wine-setup-root: no shell is chosen\n");
        return 2;
    }
    printf("%s\n", shell);
    return boot_screen(shell) ? 0 : 1;
}

static int login_screen(const char *session)
{
    char base[64], path[256], text[4096], seat[17000];
    const char *greeter = NULL;
    snprintf(base, sizeof(base), "%s", session);
    size_t length = strlen(base);
    bool wayland = length > 8 && !strcmp(base + length - 8, "-wayland");
    if (wayland)
        base[length - 8] = 0;
    for (size_t i = 0; i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++)
        if (!strcmp(base, SHELLS[i].session))
            greeter = SHELLS[i].greeter;
    if (greeter)
        snprintf(path, sizeof(path), "/usr/share/%s/%s%s.desktop", wayland ? "wayland-sessions" : "xsessions", base,
                 wayland ? "-wayland" : "");
    if (!greeter || !exists(path)) {
        fprintf(stderr, "win4wine-setup-root: no session %s\n", session);
        return 2;
    }
    if (!exists(SEAT))
        return 0; /* another login screen, which has its own list of sessions */
    if (!seat_with(session, seat, sizeof(seat)))
        return fail(SEAT);
    snprintf(text, sizeof(text), "%s\n", session);
    if (!put("/etc/win4wine/login-session", text))
        return fail("/etc/win4wine/login-session");
    boot_screen(greeter);
    snprintf(path, sizeof(path), GREETERS "%s-greeter.desktop", greeter);
    if (!exists(path))
        return NO_SCREEN; /* the present one stays, and starts this session */
    snprintf(text, sizeof(text),
             "[Desktop Entry]\nName=win4wine logon screen\nComment=LightDM greeter drawn like the shell in use\n"
             "Exec=/usr/local/libexec/win4wine-%s-greeter\nType=Application\n", greeter);
    if (!put(GREETERS "win4wine-greeter.desktop", text))
        return fail(GREETERS "win4wine-greeter.desktop");
    /* Up to v0.20 greeter-session named a shell's own file. A LightDM started
     * then, and not since the update, still reads that one: which of them is
     * not known here, so all those present say the same. Their presence, not
     * their contents, tells which login screens are installed. */
    for (size_t i = 0; i < sizeof(SHELLS) / sizeof(SHELLS[0]); i++) {
        snprintf(path, sizeof(path), GREETERS "%s-greeter.desktop", SHELLS[i].greeter);
        if (exists(path) && !put(path, text))
            return fail(path);
    }
    /* What LightDM reads when it starts. */
    return put(SEAT, seat) ? 0 : fail(SEAT);
}

int main(int argc, char **argv)
{
    const char *name = strrchr(argv[0], '/');
    if (!strcmp(name ? name + 1 : argv[0], "sudo"))
        return client(argc, argv);
    if (geteuid() && getenv("WIN4WINE_TEST_ROOT"))
        root = getenv("WIN4WINE_TEST_ROOT");
    if (argc == 2 && !strcmp(argv[1], "broker"))
        return broker();
    if (argc == 3 && !strcmp(argv[1], "login-screen"))
        return login_screen(argv[2]);
    if ((argc == 2 || argc == 3) && !strcmp(argv[1], "boot-screen"))
        return boot_screen_again(argv[2]);
    fprintf(stderr, "usage: win4wine-setup-root broker | login-screen SESSION | boot-screen [SHELL]\n");
    return 2;
}
