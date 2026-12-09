/* Clear a network interface's neighbour (ARP) cache for Windows XP's Network
 * Connections' Repair. Runs as root, through pkexec.
 *
 *   win4wine-network neigh-flush NAME
 *
 * Installed as /usr/local/libexec/win4wine-network, a root-owned copy of
 * .local/bridge/win4wine-network (session/account-setup.c makes it). It runs
 * only from there, as pkexec's caller: it refuses to run otherwise, so that no
 * file the user can write ever runs as root. polkit asks for an
 * administrator's password first (the action org.win4wine.network), as
 * Windows asks an administrator for a repair.
 *
 * The session's settings helper (session/settings.c neigh-flush) runs it for
 * Wine's FlushIpNetTable. Exit status 0 when the cache was cleared.
 *
 * Only the C library: nothing else is loaded into a program that runs as root.
 *
 * bridge-wm/build.sh builds it into .local/bridge/win4wine-network. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define INSTALLED "/usr/local/libexec/win4wine-network"
#define TIMEOUT 30

/* Refuse to run unless this is the installed copy, as root, from pkexec. */
static void check_setup(void)
{
    char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    const char *problem = NULL;
    if (geteuid() != 0)
        problem = "win4wine-network runs as root (through pkexec)";
    else if (length < 0 || (self[length] = 0, strcmp(self, INSTALLED)))
        problem = "win4wine-network runs only from " INSTALLED;
    else if (!getenv("PKEXEC_UID"))
        problem = "win4wine-network runs only through pkexec";
    if (problem) {
        fprintf(stderr, "%s\n", problem);
        exit(1);
    }
}

/* A Linux network interface's name: up to 15 bytes, no slash or white space,
 * and one that there is. */
static int is_interface(const char *name)
{
    char path[64];
    struct stat st;
    size_t length = strlen(name);
    if (length < 1 || length > 15 || !strcmp(name, ".") || !strcmp(name, ".."))
        return 0;
    for (const char *c = name; *c; c++)
        if (*c == '/' || strchr(" \t\n\r\v\f", *c))
            return 0;
    snprintf(path, sizeof(path), "/sys/class/net/%s", name);
    return !stat(path, &st) && S_ISDIR(st.st_mode);
}

/* The interface's IPv4 neighbours removed, as Windows' FlushIpNetTable removes
 * an interface's ARP entries. */
static int neigh_flush(const char *name)
{
    /* ip, by its absolute path: pkexec does not give a search path. */
    static const char *const places[] = { "/usr/sbin/ip", "/usr/bin/ip", "/sbin/ip", "/bin/ip" };
    const char *ip = places[0];
    struct stat st;
    if (!is_interface(name)) {
        fprintf(stderr, "No interface '%s'\n", name);
        return 2;
    }
    for (size_t i = 0; i < sizeof(places) / sizeof(*places); i++)
        if (!stat(places[i], &st) && S_ISREG(st.st_mode)) {
            ip = places[i];
            break;
        }
    pid_t child = fork();
    if (child < 0)
        return 1;
    if (!child) {
        char *argv[] = { (char *)ip, "-4", "neigh", "flush", "dev", (char *)name, NULL };
        char *environment[] = { "LC_ALL=C.UTF-8", "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0)
            dup2(null, 1);
        execve(ip, argv, environment);
        fprintf(stderr, "%s: %s\n", ip, strerror(errno));
        _exit(127);
    }
    int status = 0;
    for (int waited = 0;; waited++) {
        pid_t done = waitpid(child, &status, WNOHANG);
        if (done == child)
            break;
        if (done < 0 && errno != EINTR)
            return 1;
        if (waited >= TIMEOUT * 20) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            fprintf(stderr, "%s did not end\n", ip);
            return 1;
        }
        nanosleep(&(struct timespec){ 0, 50000000 }, NULL);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int main(int argc, char **argv)
{
    check_setup();
    if (argc == 3 && !strcmp(argv[1], "neigh-flush"))
        return neigh_flush(argv[2]);
    fputs("Usage: win4wine-network neigh-flush NAME\n", stderr);
    return 2;
}
