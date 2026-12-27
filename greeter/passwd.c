/* SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * passwd is setuid and asks PAM; without a terminal it reads its answers from
 * standard input, one at each of its prompts ("...password: "). Each answer is
 * written only when its prompt is there, so that none is read with another. */
#define _GNU_SOURCE
#include <glib.h>
#include <poll.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "passwd.h"

static void own_session(gpointer unused)
{
    (void)unused;
    setsid();   /* no terminal to ask on */
}

/* The last line of TEXT that says something (not a prompt), without "passwd: ". */
static char *complaint(const char *text)
{
    char **lines = g_strsplit(text, "\n", -1), *result = NULL;
    for (char **line = lines; *line; line++) {
        char *l = g_strstrip(*line), *prompt;
        while ((prompt = strstr(l, "password: ")))
            l = prompt + strlen("password: ");
        if (g_str_has_prefix(l, "passwd: "))
            l += strlen("passwd: ");
        if (*l && !g_str_has_suffix(l, "password:") && !g_str_equal(l, "password unchanged") &&
            !g_str_has_prefix(l, "Changing password for") && !g_str_equal(l, "Password change has been aborted.")) {
            g_free(result);
            result = g_strdup(l);
        }
    }
    g_strfreev(lines);
    return result ? result : g_strdup("The password was not changed.");
}

gboolean password_change(const char *old_password, const char *new_password, char **problem)
{
    char *argv[] = {"passwd", NULL};
    char **env = g_environ_setenv(g_get_environ(), "LC_ALL", "C", TRUE);
    const char *answers[3] = {old_password, new_password, new_password};
    GPid pid;
    int in, out, err;
    GError *error = NULL;

    *problem = NULL;
    signal(SIGPIPE, SIG_IGN);
    if (!g_spawn_async_with_pipes(NULL, argv, env, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD, own_session,
                                  NULL, &pid, &in, &out, &err, &error)) {
        *problem = g_strdup(error->message);
        g_error_free(error);
        g_strfreev(env);
        return FALSE;
    }
    g_strfreev(env);

    GString *said = g_string_new(NULL);
    gsize seen = 0;
    int asked = 0, open = 2;
    struct pollfd fds[2] = {{out, POLLIN, 0}, {err, POLLIN, 0}};
    gint64 deadline = g_get_monotonic_time() + 30 * G_USEC_PER_SEC;
    while (open && g_get_monotonic_time() < deadline) {
        if (poll(fds, 2, 200) <= 0)
            continue;
        for (int i = 0; i < 2; i++) {
            char buffer[512];
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            ssize_t n = read(fds[i].fd, buffer, sizeof(buffer));
            if (n <= 0) {
                fds[i].fd = -1;
                open--;
            } else
                g_string_append_len(said, buffer, n);
        }
        const char *prompt;
        while (in >= 0 && (prompt = strstr(said->str + seen, "password: "))) {
            seen = prompt - said->str + strlen("password: ");
            if (asked < 3) {
                char *line = g_strconcat(answers[asked++], "\n", NULL);
                if (write(in, line, strlen(line)) < 0)
                    asked = 3;
                memset(line, 0, strlen(line));
                g_free(line);
            } else {
                close(in);   /* it asks again: give up */
                in = -1;
            }
        }
    }
    if (open)
        kill(pid, SIGKILL);
    if (in >= 0)
        close(in);
    close(out);
    close(err);
    int status = 0;
    waitpid(pid, &status, 0);
    g_spawn_close_pid(pid);
    gboolean done = !open && WIFEXITED(status) && !WEXITSTATUS(status);
    if (!done)
        *problem = complaint(said->str);
    g_string_free(said, TRUE);
    return done;
}
