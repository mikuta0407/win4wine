/* Ask for an administrator's password, over the screen faded to XP's grey
 * (dimmed as Windows 7's secure desktop in the Windows 7 shell).
 *
 *   xp-permission --assets DIR [--dpi N] [--lock-request PATH]
 *   xp-permission --assets DIR --preview OUT.png    draws it, without X
 *
 * The session's polkit agent (session/polkit-agent.c) runs it for one request,
 * a line of JSON on stdin: "cookie", "message", "action", "program" and "users"
 * ({"uid", "name", "fullname"}). It takes a picture of the screen, fades it,
 * draws the dialog on a window of its own, which the WM keeps on top
 * (_WIN4WINE_LOCK), and holds the keyboard and the pointer. The password box
 * takes input only while it has both. The password goes to
 * polkit-agent-helper-1, which asks PAM and tells polkit itself; no Wine and no
 * Microsoft code sees it.
 *
 * It answers with one line on stdout: "ok" (the helper said SUCCESS), "cancel"
 * (Escape, Cancel, SIGTERM, the end of stdin, 120 s without a key or a click,
 * another size of the screen, or a lock screen that shows) or "failed" (three
 * wrong passwords, no keyboard and pointer after 5 s, a helper that cannot be
 * asked, or an error). Each way out first lets go of the keyboard and the
 * pointer, then removes the window, then answers; the X server does the first
 * two for a prompt that is killed.
 *
 * Win+L: the prompt holds the keyboard, so the WM does not see it. With
 * --lock-request it cancels and asks the session to lock (session/screen.c).
 *
 * The dialog is our own layout in the shell's look: XP's (permission-xp.c),
 * ReactOS's (permission-classic.c) or Windows 7's (permission-w7.c), chosen by
 * the shell's files. Everything polkit passes on may come from any
 * program: it is drawn as plain text, without control and bidirectional
 * characters, and cut to what fits.
 *
 * The password goes into the helper's stdin and nowhere else: not onto a
 * command line, into the environment, a file or a message, and not into the
 * text of an error. Nothing here decides that anybody is an administrator:
 * polkit-agent-helper-1 asks PAM and tells polkit itself.
 *
 * For tests: --helper COMMAND asks another program than polkit's helper;
 * --state JSON gives a preview the prompt's state ("user", "password", "error",
 * "checking", "ready", "hover", "pressed", "caret"); --drive takes what happens
 * from lines on stdin after the request, with a clock of its own (shown,
 * grabbed, key NAME [CHARACTER], motion X Y, press X Y, release X Y, advance
 * SECONDS, tick, wait [SECONDS] for news of the helper, stop, state, preview
 * FILE, plain LENGTH TEXT, target X Y, size) and prints a line of JSON for
 * each.
 *
 * bridge-wm/build.sh builds it into .local/bridge/xp-permission. */
#define _GNU_SOURCE
#include "permission.h"

#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "luna.h"
#include "w4w.h"
#include "xwin.h"

#define NAME "xp-permission"
#define HELPER "/usr/lib/polkit-1/polkit-agent-helper-1"
/* polkit 126 and later: the helper is no longer setuid, systemd starts it as
 * root for each connection here (polkit-agent-helper@.service). */
#define HELPER_SOCKET "/run/polkit/agent-helper.socket"
#define CARET_BLINK 0.530   /* s, Windows' default */
#define LONGEST 127         /* characters of a password, as XP's box takes */
#define ATTEMPTS 3          /* wrong passwords until the prompt gives up */
#define IDLE 120            /* s without a key or a click until it ends */
#define GRAB_LIMIT 5        /* s to get the keyboard and the pointer */
#define GRAB_RETRY 0.1      /* s between tries to grab */

void permission_log(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs(NAME ": ", stderr);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
    fputc('\n', stderr);
    fflush(stderr);
}

static void say(const char *answer)
{
    char line[16];
    int length = snprintf(line, sizeof(line), "%s\n", answer);
    if (write(STDOUT_FILENO, line, length) < 0) {
        /* The agent is gone. */
    }
}

/* ---- words ---------------------------------------------------------------------------------- */

const char *session_language(void)
{
    static char language[16];
    const char *names[] = {"LC_ALL", "LC_MESSAGES", "LANG"}, *locale = "";
    for (int i = 0; i < 3 && !*locale; i++)
        if (g_getenv(names[i]) && *g_getenv(names[i]))
            locale = g_getenv(names[i]);
    g_strlcpy(language, locale, sizeof(language));
    language[strcspn(language, "_.")] = 0;
    return language;
}

const char *word(const char *text)
{
    /* "User Accounts" is the program that session/account.c names (Linux keeps
     * a process name of 15 bytes: too short for the Japanese name). */
    static const char *const japanese[][2] = {
        {TITLE, "管理者の許可"}, {HEADING, "続行するには Linux の管理者の許可が必要です"},
        {WRONG, "パスワードが正しくありません。もう一度入力してください。"}, {"Program:", "プログラム:"},
        {"Action:", "操作:"}, {"User name:", "ユーザー名:"}, {"Password:", "パスワード:"}, {"Cancel", "キャンセル"},
        {"User Accounts", "ユーザー アカウント"},
    };
    if (!strcmp(session_language(), "ja"))
        for (gsize i = 0; i < G_N_ELEMENTS(japanese); i++)
            if (!strcmp(japanese[i][0], text))
                return japanese[i][1];
    return text;
}

char *plain(const char *text, int length)
{
    GString *kept = g_string_new(NULL);
    gboolean gap = FALSE;
    int count = 0;
    char *valid = g_utf8_make_valid(text, -1);

    for (const char *p = valid; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        GUnicodeType type = g_unichar_type(c);
        if (type == G_UNICODE_CONTROL || type == G_UNICODE_SPACE_SEPARATOR || type == G_UNICODE_LINE_SEPARATOR ||
            type == G_UNICODE_PARAGRAPH_SEPARATOR) {
            gap = kept->len > 0;
            continue;
        }
        if (type == G_UNICODE_FORMAT || type == G_UNICODE_SURROGATE || type == G_UNICODE_PRIVATE_USE ||
            type == G_UNICODE_UNASSIGNED)
            continue;
        if (gap) {
            g_string_append_c(kept, ' ');
            count++;
        }
        gap = FALSE;
        g_string_append_unichar(kept, c);
        count++;
    }
    g_free(valid);
    if (count > length) {
        char *end = g_utf8_offset_to_pointer(kept->str, MAX(length - 1, 0));
        g_string_truncate(kept, end - kept->str);
        g_string_append(kept, "…");
    }
    return g_string_free(kept, FALSE);
}

/* ---- the request --------------------------------------------------------------------------- */

/* A member as Python's str() of it, cut as plain(); NULL when there is none. */
static char *member(const Json *data, const char *key, int length)
{
    Json *value = json_get(data, key);
    if (!value)
        return NULL;
    char *text = value->type == J_STRING ? g_strdup(value->string) : json_dump(value), *line = plain(text, length);
    g_free(text);
    return line;
}

static gboolean printable(gunichar c)
{
    GUnicodeType type = g_unichar_type(c);
    return c == ' ' || !(type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
                         type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
                         type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR ||
                         type == G_UNICODE_SPACE_SEPARATOR);
}

/* The request of a line of JSON, or NULL with *PROBLEM (static). */
static Request *request_parse(const char *line, const char **problem)
{
    Json *data = json_parse(line, NULL), *cookie, *users;
    Request *r = g_new0(Request, 1);

    *problem = NULL;
    if (!data || data->type != J_OBJECT)
        *problem = "no JSON object";
    else if (!(cookie = json_get(data, "cookie")) || !(users = json_get(data, "users")) ||
             !(r->message = member(data, "message", MAX_MESSAGE)) ||
             !(r->action = member(data, "action", MAX_ACTION)) || !(r->program = member(data, "program", MAX_PROGRAM)))
        *problem = "a part is missing";
    /* Both go to the helper as they are: a cookie as a line, a name as an argument. */
    else if (cookie->type != J_STRING || !*cookie->string || strchr(cookie->string, '\n'))
        *problem = "no usable cookie";
    else if (users->type != J_ARRAY || !users->items->len)
        *problem = "no usable user";
    else {
        r->cookie = g_strdup(cookie->string);
        r->users = g_new0(char *, users->items->len + 1);
        for (guint i = 0; i < users->items->len && !*problem; i++) {
            Json *name = json_get(users->items->pdata[i], "name");
            gboolean ok = name && name->type == J_STRING && *name->string && name->string[0] != '-' &&
                          g_utf8_validate(name->string, -1, NULL);
            for (const char *p = ok ? name->string : ""; *p && ok; p = g_utf8_next_char(p))
                ok = printable(g_utf8_get_char(p));
            if (!ok)
                *problem = "no usable user";
            else
                r->users[r->user_count++] = g_strdup(name->string);
        }
    }
    json_free(data);
    return *problem ? NULL : r;
}

/* ---- polkit's helper ------------------------------------------------------------------------ */

/* One attempt with polkit's helper, which is setuid root, asks PAM and tells
 * polkitd itself.
 *
 * Its lines: it is given the cookie; PAM_PROMPT_ECHO_OFF asks for the password;
 * SUCCESS or FAILURE ends it. PAM_ERROR_MSG and PAM_TEXT_INFO say something. A
 * question whose answer would be shown (PAM_PROMPT_ECHO_ON), a second one for a
 * password and anything else end the attempt as failed. What it writes to
 * stderr is discarded. */
struct Helper {
    char **command;
    char *user, *cookie, *password;
    gboolean use_socket;
    pid_t pid;
    int sock;       /* the socket's helper, -1 for none */
    gboolean stopped;
    pthread_mutex_t lock;
    pthread_t thread;
};

typedef struct {
    Helper *helper;
    char kind;      /* 's'aid, 'S'uccess, 'F'ailure, 'E'rror */
    char *text;
} News;

static GAsyncQueue *results;
static int news_fd[2] = {-1, -1};   /* readable when an attempt has news */

static void news(Helper *helper, char kind, const char *text)
{
    News *item = g_new0(News, 1);
    char byte = '.';
    item->helper = helper;
    item->kind = kind;
    item->text = g_strdup(text ? text : "");
    g_async_queue_push(results, item);
    if (write(news_fd[1], &byte, 1) < 0) {
        /* the prompt is ending */
    }
}

static gboolean write_line(int fd, const char *text)
{
    struct iovec parts[2] = {{(void *)text, strlen(text)}, {"\n", 1}};
    return writev(fd, parts, 2) == (ssize_t)(strlen(text) + 1);
}

/* A line of at most 4096 bytes with its end, as it comes ("" at the end of the output). */
static char *read_line_of(int fd)
{
    GString *line = g_string_new(NULL);
    char c;
    while (line->len < 4096) {
        ssize_t n = read(fd, &c, 1);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        g_string_append_c(line, c);
        if (c == '\n')
            break;
    }
    return g_string_free(line, FALSE);
}

/* polkit's socket, when it has one and takes us; -1: the setuid helper. */
static int helper_socket(void)
{
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    if (access(HELPER_SOCKET, F_OK))
        return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    g_strlcpy(address.sun_path, HELPER_SOCKET, sizeof(address.sun_path));
    if (fd >= 0 && connect(fd, (struct sockaddr *)&address, sizeof(address))) {
        permission_log("polkit's helper socket takes no connection (%s); the setuid helper instead", g_strerror(errno));
        close(fd);
        fd = -1;
    }
    return fd;
}

static void *attempt(void *data)
{
    Helper *h = data;
    int in[2], out[2];
    char kind = 'E';

    int sock = h->use_socket ? helper_socket() : -1;
    pthread_mutex_lock(&h->lock);
    if (h->stopped) {
        pthread_mutex_unlock(&h->lock);
        if (sock >= 0)
            close(sock);
        news(h, 'E', NULL);
        return NULL;
    }
    if (sock >= 0) {
        /* The same lines over one socket, the user's name first (the
         * setuid helper takes it as an argument). */
        h->sock = sock;
        pthread_mutex_unlock(&h->lock);
        in[0] = out[1] = -1;
        in[1] = sock;
        out[0] = dup(sock);
        if (out[0] < 0 || !write_line(sock, h->user)) {
            permission_log("cannot ask the helper (its socket took no name)");
            goto end;
        }
        goto ask;
    }
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC)) {
        pthread_mutex_unlock(&h->lock);
        news(h, 'E', NULL);
        return NULL;
    }
    h->pid = fork();
    if (!h->pid) {
        int null = open("/dev/null", O_WRONLY);
        dup2(in[0], 0);
        dup2(out[1], 1);
        if (null >= 0)
            dup2(null, 2);
        signal(SIGPIPE, SIG_DFL);
        execvp(h->command[0], h->command);
        _exit(127);
    }
    pthread_mutex_unlock(&h->lock);
    close(in[0]);
    close(out[1]);
ask:
    if (h->pid < 0) {
        permission_log("cannot ask the helper (%s)", g_strerror(errno));
    } else if (!write_line(in[1], h->cookie)) {
        permission_log("cannot ask the helper (it took no cookie)");
    } else {
        gboolean asked = FALSE;
        for (;;) {
            char *line = read_line_of(out[0]);
            if (g_str_has_prefix(line, "PAM_PROMPT_ECHO_OFF") && strchr(" \n", line[19] ? line[19] : '\n') && !asked) {
                asked = TRUE;
                if (!write_line(in[1], h->password)) {
                    g_free(line);
                    break;
                }
            } else if ((g_str_has_prefix(line, "PAM_ERROR_MSG") && strchr(" \n", line[13] ? line[13] : '\n')) ||
                       (g_str_has_prefix(line, "PAM_TEXT_INFO") && strchr(" \n", line[13] ? line[13] : '\n'))) {
                char *text = g_utf8_make_valid(line[13] == ' ' ? line + 14 : "", -1);
                text[strcspn(text, "\n")] = 0;
                news(h, 's', text);
                g_free(text);
            } else if (!strcmp(line, "SUCCESS\n")) {
                kind = 'S';
                g_free(line);
                break;
            } else if (!strcmp(line, "FAILURE\n")) {
                kind = 'F';
                g_free(line);
                break;
            } else {
                permission_log(*line ? "the helper said something unexpected" : "the helper ended without an answer");
                g_free(line);
                break;
            }
            g_free(line);
        }
    }
end:
    /* The end: its closed stdin ends it; it runs as root, so a kill may not. */
    pthread_mutex_lock(&h->lock);
    h->sock = -1;
    pthread_mutex_unlock(&h->lock);
    close(in[1]);
    if (h->pid > 0) {
        int status;
        for (int round = 0; round < 2; round++) {
            gboolean ended = FALSE;
            for (int i = 0; i < 200 && !ended; i++) {
                ended = waitpid(h->pid, &status, WNOHANG) != 0;
                if (!ended)
                    g_usleep(10000);
            }
            if (ended)
                break;
            if (round == 0)
                kill(h->pid, SIGKILL);
            else
                permission_log("the helper does not end");
        }
    }
    if (out[0] >= 0)
        close(out[0]);
    memset(h->password, 0, strlen(h->password));
    news(h, kind, NULL);
    return NULL;
}

/* From the prompt's thread: end the attempt. */
static void helper_stop(Helper *h)
{
    pthread_mutex_lock(&h->lock);
    h->stopped = TRUE;
    if (h->pid > 0)
        kill(h->pid, SIGKILL);
    if (h->sock >= 0)
        shutdown(h->sock, SHUT_RDWR);
    pthread_mutex_unlock(&h->lock);
}

/* ---- the keyboard, the pointer and the end ---------------------------------------------- */

static Prompt prompt;
static Dialog *dialog;
static char **helper_command;
static gboolean helper_given;   /* --helper: never polkit's socket */
static double idle_at, grab_by = -1, blink_at = -1;   /* < 0: not set */
static gboolean driven;
static double driven_now = 1000;

static double now(void)
{
    return driven ? driven_now : monotonic();
}

const char *prompt_name(const Prompt *p)
{
    return p->request->users[p->user];
}

static void changed(void)
{
    prompt.version++;
}

static void set_error(const char *text)
{
    g_free(prompt.error);
    prompt.error = g_strdup(text);
}

static void forget_password(void)
{
    memset(prompt.password->str, 0, prompt.password->allocated_len);
    g_string_truncate(prompt.password, 0);
}

static void end_prompt(const char *answer)
{
    if (!prompt.answer)
        prompt.answer = answer;
    if (prompt.checking)
        helper_stop(prompt.checking);
    forget_password();
}

/* The window is there; from now on it has GRAB_LIMIT s to grab. */
static void prompt_shown(void)
{
    grab_by = now() + GRAB_LIMIT;
}

static void prompt_grabbed(void)
{
    prompt.ready = TRUE;
    grab_by = -1;
    prompt.caret = TRUE;
    changed();
}

/* SIGTERM, the end of stdin, another size of the screen or a lock screen. */
static void prompt_stop(void)
{
    end_prompt("cancel");
}

/* The seconds until tick() has something to do. */
static double prompt_timeout(void)
{
    double first = idle_at;
    if (grab_by >= 0)
        first = MIN(first, grab_by);
    if (blink_at >= 0)
        first = MIN(first, blink_at);
    return MAX(0, first - now());
}

static void prompt_tick(void)
{
    double t = now();
    if (t >= idle_at)
        end_prompt("cancel");
    else if (grab_by >= 0 && t >= grab_by) {
        permission_log("no keyboard and pointer after %d s", GRAB_LIMIT);
        end_prompt("failed");
    }
    if (!(prompt.ready && !prompt.checking))
        blink_at = -1;
    else if (blink_at < 0)
        blink_at = t + CARET_BLINK;
    else if (t >= blink_at) {
        blink_at = t + CARET_BLINK;
        prompt.caret = !prompt.caret;
    }
}

static void select_user(int index)
{
    int count = prompt.request->user_count;
    index = ((index % count) + count) % count;
    if (index != prompt.user) {
        prompt.user = index;
        forget_password();
        set_error("");
        changed();
    }
}

static void submit(void)
{
    if (!prompt.password->len || prompt.checking)
        return;
    set_error("");
    g_free(prompt.said);
    prompt.said = g_strdup("");
    Helper *h = g_new0(Helper, 1);
    h->command = g_strdupv(helper_command);
    h->user = g_strdup(prompt_name(&prompt));
    strv_append(&h->command, h->user);
    h->use_socket = !helper_given;
    h->sock = -1;
    h->cookie = g_strdup(prompt.request->cookie);
    h->password = g_strdup(prompt.password->str);
    pthread_mutex_init(&h->lock, NULL);
    prompt.checking = h;
    if (pthread_create(&h->thread, NULL, attempt, h)) {
        permission_log("cannot ask the helper (no thread)");
        news(h, 'E', NULL);
    } else
        pthread_detach(h->thread);
    changed();
}

/* A key by its X keysym name, with the character it types (0 for none). */
static void prompt_key(const char *name, gunichar character)
{
    idle_at = now() + IDLE;
    if (!strcmp(name, "Escape"))
        end_prompt("cancel");
    if (prompt.answer || prompt.checking || !prompt.ready)
        return;
    if (!strcmp(name, "Return") || !strcmp(name, "KP_Enter") || !strcmp(name, "ISO_Enter")) {
        submit();
    } else if (!strcmp(name, "Up") || !strcmp(name, "Down")) {
        select_user(CLAMP(prompt.user + (!strcmp(name, "Down") ? 1 : -1), 0, prompt.request->user_count - 1));
    } else if (!strcmp(name, "BackSpace")) {
        if (prompt.password->len) {
            const char *last = g_utf8_prev_char(prompt.password->str + prompt.password->len);
            g_string_truncate(prompt.password, last - prompt.password->str);
        }
        changed();
    } else if (character && printable(character) && g_utf8_strlen(prompt.password->str, -1) < LONGEST) {
        g_string_append_unichar(prompt.password, character);
        set_error("");
        changed();
    }
    prompt.caret = TRUE;
    blink_at = -1;
}

/* The pointer is at X, Y from the dialog's corner. */
static void prompt_motion(int x, int y)
{
    Target target = dialog->target(dialog, &prompt, x, y);
    if (target != prompt.hover) {
        prompt.hover = target;
        changed();
    }
}

static void prompt_press(int x, int y)
{
    idle_at = now() + IDLE;
    prompt_motion(x, y);
    prompt.pressed = prompt.hover;
    changed();
}

/* A click where the button also went down. */
static void prompt_release(int x, int y)
{
    prompt_motion(x, y);
    Target pressed = prompt.pressed;
    prompt.pressed = T_NONE;
    changed();
    if (prompt.answer || pressed == T_NONE || pressed != prompt.hover)
        return;
    if (pressed == T_CANCEL || pressed == T_CLOSE)
        end_prompt("cancel");
    else if (prompt.ready && !prompt.checking) {
        if (pressed == T_OK)
            submit();
        else
            select_user(prompt.user + 1);
    }
}

/* Take what the attempts have to say; when news_fd is readable. */
static void prompt_read(void)
{
    char bytes[256];
    News *item;

    if (read(news_fd[0], bytes, sizeof(bytes)) < 0) {
        /* nothing yet */
    }
    while ((item = g_async_queue_try_pop(results))) {
        if (item->helper == prompt.checking && !prompt.answer) {
            if (item->kind == 's') {
                g_free(prompt.said);
                prompt.said = plain(item->text, MAX_NOTE);
                set_error(prompt.said);
            } else if (item->kind == 'S') {
                prompt.checking = NULL;
                end_prompt("ok");
            } else if (item->kind == 'F') {
                prompt.checking = NULL;
                if (++prompt.attempts >= ATTEMPTS)
                    end_prompt("failed");
                forget_password();
                set_error(prompt.said && *prompt.said ? prompt.said : word(WRONG));
                prompt.caret = TRUE;
                blink_at = -1;
            } else {
                prompt.checking = NULL;
                end_prompt("failed");
            }
            changed();
        }
        g_free(item->text);
        g_free(item);
    }
}

/* ---- what the looks share --------------------------------------------------------------------- */

void text_box(cairo_t *cr, const char *string, Rect rect, const TextBox *box)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *description = pango_font_description_from_string(box->family);
    int y = rect.y, height;

    if (box->options)
        pango_cairo_context_set_font_options(pango_layout_get_context(layout), box->options);
    pango_font_description_set_weight(description, box->bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_absolute_size(description, floor_div(box->points * box->dpi + 36, 72) * PANGO_SCALE);
    pango_layout_set_font_description(layout, description);
    pango_font_description_free(description);
    pango_layout_set_auto_dir(layout, FALSE);
    pango_layout_set_text(layout, string, -1);   /* never markup */
    pango_layout_set_width(layout, rect.w * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(layout, -(box->lines ? box->lines : 1));
    if (box->center)
        pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    if (box->center || box->middle) {
        pango_layout_get_pixel_size(layout, NULL, &height);
        y += floor_div(rect.h - height, 2);
    }
    cairo_save(cr);
    if (box->loose)
        cairo_rectangle(cr, rect.x, rect.y - 1, rect.w + 1, rect.h + 3);   /* whatever a font does, it stays here */
    else
        cairo_rectangle(cr, rect.x, rect.y, rect.w + 1, rect.h);
    cairo_clip(cr);
    if (box->shadow) {
        cairo_set_source_rgb(cr, box->shadow_color[0], box->shadow_color[1], box->shadow_color[2]);
        cairo_move_to(cr, rect.x + 1, y + 1);
        pango_cairo_show_layout(cr, layout);
    }
    cairo_set_source_rgb(cr, box->color[0], box->color[1], box->color[2]);
    cairo_move_to(cr, rect.x, y);
    pango_cairo_show_layout(cr, layout);
    cairo_restore(cr);
    g_object_unref(layout);
}

void password_dots(cairo_t *cr, const Prompt *p, Rect rect, int dpi)
{
    int step = dpi_px(8, dpi), count = g_utf8_strlen(p->password->str, -1);
    double radius = 2.6 * dpi / 96;
    /* A long one scrolls: its end stays in sight. */
    int shown = MIN(count, floor_div(rect.w - dpi_px(10, dpi), step));

    cairo_save(cr);
    if (p->checking)
        cairo_set_source_rgb(cr, .6, .6, .57);
    else
        cairo_set_source_rgb(cr, 0, 0, 0);
    for (int i = 0; i < shown; i++) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, rect.x + dpi_px(8, dpi) + step * i, rect.y + rect.h / 2.0, radius, 0, 2 * M_PI);
    }
    cairo_fill(cr);
    if (p->ready && !p->checking && p->caret) {
        cairo_rectangle(cr, rect.x + dpi_px(4, dpi) + step * shown, rect.y + dpi_px(4, dpi), 1,
                        rect.h - dpi_px(8, dpi));
        cairo_fill(cr);
    }
    cairo_restore(cr);
}

cairo_surface_t *padlock(const char *assets, const char *file, int size)
{
    char *path = g_build_filename(assets, file, NULL);
    Resources *resources = res_open(path);
    cairo_surface_t *icon = NULL;
    int count;

    g_free(path);
    if (!resources)
        return NULL;
    /* XP's padlock is the icon shell32.dll has at index 47 (Windows counts "shell32.dll,47" so). */
    ResName *names = res_names(resources, RT_GROUP_ICON, &count);
    if (count > 47)
        icon = res_icon(resources, names[47], size);
    res_names_free(names, count);
    res_free(resources);
    return icon;
}

/* The dialog over the part of BACKGROUND at X, Y: a surface of its size. */
static cairo_surface_t *render(cairo_surface_t *background, int x, int y)
{
    int width, height;
    dialog->size(dialog, &prompt, &width, &height);
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    cairo_set_source_surface(cr, background, -x, -y);   /* for the frame's round corners */
    cairo_paint(cr);
    dialog->draw(dialog, cr, &prompt);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return surface;
}

static gboolean preview(const char *path, int width, int height)
{
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
    cairo_t *cr = cairo_create(surface);
    int w, h;

    dialog->size(dialog, &prompt, &w, &h);
    cairo_set_source_rgb(cr, dialog->preview[0], dialog->preview[1], dialog->preview[2]);
    cairo_paint(cr);
    cairo_translate(cr, MAX(0, floor_div(width - w, 2)), MAX(0, floor_div(height - h, 2)));
    dialog->draw(dialog, cr, &prompt);
    cairo_destroy(cr);
    gboolean ok = cairo_surface_write_to_png(surface, path) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(surface);
    return ok;
}

/* ---- the window ------------------------------------------------------------------------------ */

static Display *d;
static Window root, window;
static Atom lock_atom;
static int width, height;

static int ignore_errors(Display *display, XErrorEvent *event)
{
    (void)display;
    (void)event;
    return 0;
}

/* Whether W is a lock screen that shows. */
static gboolean locks(Window w)
{
    Atom type = None;
    int format;
    unsigned long count, left;
    unsigned char *value = NULL;
    XWindowAttributes attributes;

    if (XGetWindowProperty(d, w, lock_atom, 0, 1, False, AnyPropertyType, &type, &format, &count, &left, &value) !=
        Success)
        return FALSE;
    if (value)
        XFree(value);
    return type != None && XGetWindowAttributes(d, w, &attributes) && attributes.map_state == IsViewable;
}

/* What the screen shows, 32 bits per pixel, WIDTH x HEIGHT (to be freed). */
static guint8 *picture(void)
{
    XImage *image = XGetImage(d, window, 0, 0, width, height, AllPlanes, ZPixmap);
    guint8 *data = g_malloc0((gsize)4 * width * height);
    gboolean flat = TRUE;

    if (image && image->bits_per_pixel == 32) {
        for (int y = 0; y < height; y++)
            memcpy(data + (gsize)4 * width * y, image->data + (gsize)image->bytes_per_line * y, (gsize)4 * width);
        for (gsize i = 4; i < (gsize)4 * width * height && flat; i += 4)
            flat = !memcmp(data, data + i, 4);
    }
    if (image)
        XDestroyImage(image);
    if (!flat)
        return data;
    /* All one color: the driver did not keep the pixels. Stack each window's own image. */
    permission_log("the screen below was not kept: taking each window's image");
    image = XGetImage(d, root, 0, 0, width, height, AllPlanes, ZPixmap);
    if (image && image->bits_per_pixel == 32)
        for (int y = 0; y < height; y++)
            memcpy(data + (gsize)4 * width * y, image->data + (gsize)image->bytes_per_line * y, (gsize)4 * width);
    if (image)
        XDestroyImage(image);
    Window parent, *children = NULL, unused;
    unsigned int count = 0;
    if (XQueryTree(d, root, &unused, &parent, &children, &count)) {
        for (unsigned int i = 0; i < count; i++) {
            XWindowAttributes a;
            if (children[i] == window || !XGetWindowAttributes(d, children[i], &a) || a.map_state != IsViewable)
                continue;
            int left = MAX(a.x, 0), top = MAX(a.y, 0), right = MIN(a.x + a.width, width),
                bottom = MIN(a.y + a.height, height);
            if (right <= left || bottom <= top || (a.depth != 24 && a.depth != 32))
                continue;
            image = XGetImage(d, children[i], left - a.x, top - a.y, right - left, bottom - top, AllPlanes, ZPixmap);
            if (!image)
                continue;
            if (image->bits_per_pixel == 32)
                for (int y = 0; y < bottom - top; y++)
                    memcpy(data + ((gsize)(top + y) * width + left) * 4,
                           image->data + (gsize)image->bytes_per_line * y, (gsize)(right - left) * 4);
            XDestroyImage(image);
        }
        if (children)
            XFree(children);
    }
    return data;
}

/* The window, until the prompt has its answer. LOCK_REQUEST: the file that asks the session to lock. */
static void show(const char *lock_request, int signals)
{
    gboolean lock = FALSE;   /* Win+L */

    if (!(d = xwin_open())) {
        permission_log("failed: cannot open the display");
        end_prompt("failed");
        return;
    }
    XSetErrorHandler(ignore_errors);
    root = DefaultRootWindow(d);
    lock_atom = XInternAtom(d, "_WIN4WINE_LOCK", False);
    KeyCode lock_key = XKeysymToKeycode(d, XK_l);
    /* First hear of new windows, then look for those that are there. */
    XSelectInput(d, root, SubstructureNotifyMask | StructureNotifyMask);
    width = DisplayWidth(d, DefaultScreen(d));
    height = DisplayHeight(d, DefaultScreen(d));
    /* Never two windows that read a password; and the WM keeps the last one on
     * top that showed, so ours must not come at all. */
    Window parent, unused, *children = NULL;
    unsigned int count = 0;
    gboolean locked = FALSE;
    if (XQueryTree(d, root, &unused, &parent, &children, &count)) {
        for (unsigned int i = 0; i < count; i++)
            locked |= locks(children[i]);
        if (children)
            XFree(children);
    }
    if (locked) {
        permission_log("the screen is locked");
        prompt_stop();
        XCloseDisplay(d);
        return;
    }

    /* A window without a background leaves what is below it where it is. */
    XSetWindowAttributes attributes = {
        .override_redirect = True, .background_pixmap = None,
        .event_mask = KeyPressMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | VisibilityChangeMask};
    int depth = DefaultDepth(d, DefaultScreen(d));
    window = XCreateWindow(d, root, 0, 0, width, height, 0, depth, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixmap | CWEventMask, &attributes);
    XClassHint hint = {NAME, "Win4winePermission"};
    long one = 1;
    XStoreName(d, window, NAME);
    XSetClassHint(d, window, &hint);
    XChangeProperty(d, window, lock_atom, XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&one, 1);
    XMapRaised(d, window);
    XSync(d, False);

    guint8 *faded = picture();
    dialog->fade(dialog, faded, width, height);
    cairo_surface_t *background = cairo_image_surface_create_for_data(faded, CAIRO_FORMAT_RGB24, width, height,
                                                                      4 * width);
    Pixmap pixmap = XCreatePixmap(d, root, width, height, depth);
    GC gc = XCreateGC(d, pixmap, 0, NULL);
    cairo_surface_t *frames[2] = {NULL, NULL};
    int drawn_version = -1, drawn_caret = -1, x = 0, y = 0, placed[4] = {-1, -1, -1, -1};

#define PUT(surface, left, top, w, h) \
    do { \
        XImage *put = XCreateImage(d, DefaultVisual(d, DefaultScreen(d)), depth, ZPixmap, 0, \
                                   (char *)cairo_image_surface_get_data(surface), w, h, 32, \
                                   cairo_image_surface_get_stride(surface)); \
        XPutImage(d, pixmap, gc, put, 0, 0, left, top, w, h); \
        put->data = NULL; \
        XDestroyImage(put); \
        /* Set again: the server may have copied the pixmap. */ \
        XSetWindowBackgroundPixmap(d, window, pixmap); \
        XClearArea(d, window, left, top, w, h, False); \
    } while (0)

    for (gboolean first = TRUE, grabbing = TRUE; !prompt.answer || first;) {
        gboolean whole = first;
        if (!first) {
            if (grabbing && !prompt.ready) {
                int keyboard = XGrabKeyboard(d, window, True, GrabModeAsync, GrabModeAsync, CurrentTime);
                int pointer = XGrabPointer(d, window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                                           GrabModeAsync, GrabModeAsync, None, None, CurrentTime);
                XSetInputFocus(d, window, RevertToPointerRoot, CurrentTime);
                /* Another program may hold one, such as an open menu: it lets go when it
                 * notices that it lost the focus. */
                if (keyboard == GrabSuccess && pointer == GrabSuccess)
                    prompt_grabbed();
            }
            while (XPending(d) && !prompt.answer) {
                XEvent e;
                XNextEvent(d, &e);
                if (e.type == KeyPress && e.xkey.window == window) {
                    if (e.xkey.keycode == lock_key && (e.xkey.state & Mod4Mask) &&
                        !(e.xkey.state & (ShiftMask | ControlMask | Mod1Mask))) {
                        if (lock_request) {
                            prompt_stop();
                            lock = TRUE;
                        }
                    } else {
                        unsigned int character;
                        const char *name = xwin_key(d, &e.xkey, &character);
                        /* Alt, Ctrl and Windows key combinations do nothing (AltGr is Mod5). */
                        if (e.xkey.state & (ControlMask | Mod1Mask | Mod4Mask))
                            name = "";
                        if (*name || character)
                            prompt_key(name, character);
                    }
                } else if ((e.type == ButtonPress || e.type == ButtonRelease) && e.xbutton.button == 1) {
                    (e.type == ButtonPress ? prompt_press : prompt_release)(e.xbutton.x_root - x, e.xbutton.y_root - y);
                } else if (e.type == MotionNotify) {
                    prompt_motion(e.xmotion.x_root - x, e.xmotion.y_root - y);
                } else if (e.type == VisibilityNotify && e.xvisibility.state != VisibilityUnobscured) {
                    XRaiseWindow(d, window);
                } else if (e.type == ConfigureNotify && e.xconfigure.window == root) {
                    if (e.xconfigure.width != width || e.xconfigure.height != height) {
                        permission_log("the screen has another size");
                        prompt_stop();
                    }
                } else if (e.type == MapNotify && e.xmap.window != window && locks(e.xmap.window)) {
                    permission_log("a lock screen shows");
                    prompt_stop();
                }
            }
            prompt_tick();
            if (prompt.answer)
                break;
        }
        /* Draw: a blinking caret goes between two images. */
        if (whole || prompt.version != drawn_version || prompt.caret != drawn_caret) {
            int w, h;
            dialog->size(dialog, &prompt, &w, &h);
            /* Windows 7's grows for an error, and stays in the middle. */
            x = MAX(0, floor_div(width - w, 2));
            y = MAX(0, floor_div(height - h, 2));
            if (placed[0] >= 0 && (placed[0] != x || placed[1] != y || placed[2] != w || placed[3] != h))
                whole = TRUE;
            placed[0] = x, placed[1] = y, placed[2] = w, placed[3] = h;
            if (prompt.version != drawn_version)
                for (int i = 0; i < 2; i++)
                    g_clear_pointer(&frames[i], cairo_surface_destroy);
            if (!frames[prompt.caret])
                frames[prompt.caret] = render(background, x, y);
            if (whole) {
                /* At once, so that the screen goes from itself to the finished picture. */
                cairo_surface_t *all = cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height);
                cairo_t *cr = cairo_create(all);
                cairo_set_source_surface(cr, background, 0, 0);
                cairo_paint(cr);
                cairo_set_source_surface(cr, frames[prompt.caret], x, y);
                cairo_paint(cr);
                cairo_destroy(cr);
                cairo_surface_flush(all);
                PUT(all, 0, 0, width, height);
                cairo_surface_destroy(all);
            } else
                PUT(frames[prompt.caret], x, y, w, h);
            drawn_version = prompt.version;
            drawn_caret = prompt.caret;
        }
        XFlush(d);
        if (first) {
            first = FALSE;
            prompt_shown();
            continue;   /* grab at once: nothing typed at the dialog may reach another window */
        }
        if (XPending(d))
            continue;
        double wait = prompt_timeout();
        if (!prompt.ready)
            wait = MIN(wait, GRAB_RETRY);
        struct pollfd fds[4] = {{ConnectionNumber(d), POLLIN, 0}, {news_fd[0], POLLIN, 0}, {STDIN_FILENO, POLLIN, 0},
                                {signals, POLLIN, 0}};
        if (poll(fds, 4, (int)(wait * 1000) + 1) < 0)
            continue;
        if (fds[3].revents)
            prompt_stop();
        if (fds[2].revents) {
            char bytes[4096];
            if (read(STDIN_FILENO, bytes, sizeof(bytes)) <= 0)
                prompt_stop();
        }
        if (fds[1].revents)
            prompt_read();
    }
#undef PUT
    XUngrabKeyboard(d, CurrentTime);
    XUngrabPointer(d, CurrentTime);
    XDestroyWindow(d, window);
    XSync(d, False);
    if (lock && lock_request) {
        char *temporary = g_strconcat(lock_request, ".tmp", NULL);
        if (g_file_set_contents(temporary, "lock\n", -1, NULL))
            rename(temporary, lock_request);
        g_free(temporary);
    }
}

/* ---- tests: the prompt driven by lines ---------------------------------------------------- */

static const char *target_name(Target t)
{
    return t == T_OK ? "\"ok\"" : t == T_CANCEL ? "\"cancel\"" : t == T_USER ? "\"user\"" : t == T_CLOSE ? "\"close\""
                                                                                                         : "null";
}

static Target target_of(const char *name)
{
    return !g_strcmp0(name, "ok") ? T_OK : !g_strcmp0(name, "cancel") ? T_CANCEL : !g_strcmp0(name, "user") ? T_USER
           : !g_strcmp0(name, "close") ? T_CLOSE : T_NONE;
}

static void print_state(void)
{
    GString *out = g_string_new("{\"user\": ");
    int w, h;
    dialog->size(dialog, &prompt, &w, &h);
    g_string_append_printf(out, "%d, \"name\": ", prompt.user);
    json_quote(out, prompt_name(&prompt));
    g_string_append(out, ", \"password\": ");
    json_quote(out, prompt.password->str);
    g_string_append(out, ", \"error\": ");
    json_quote(out, prompt.error ? prompt.error : "");
    g_string_append_printf(out, ", \"attempts\": %d, \"checking\": %s, \"ready\": %s, \"hover\": %s, \"pressed\": %s, "
                                "\"caret\": %s, \"version\": %d, \"answer\": ",
                           prompt.attempts, prompt.checking ? "true" : "false", prompt.ready ? "true" : "false",
                           target_name(prompt.hover), target_name(prompt.pressed), prompt.caret ? "true" : "false",
                           prompt.version);
    if (prompt.answer)
        json_quote(out, prompt.answer);
    else
        g_string_append(out, "null");
    g_string_append_printf(out, ", \"timeout\": %.3f, \"size\": [%d, %d]}", prompt_timeout(), w, h);
    puts(out->str);
    fflush(stdout);
    g_string_free(out, TRUE);
}

static void drive(void)
{
    char *line = NULL;
    size_t size = 0;

    driven = TRUE;
    idle_at = now() + IDLE;
    while (getline(&line, &size, stdin) > 0) {
        line[strcspn(line, "\n")] = 0;
        char **words = g_strsplit(line, " ", 3);
        const char *command = words[0] ? words[0] : "", *a = words[0] && words[1] ? words[1] : "",
                   *b = words[0] && words[1] && words[2] ? words[2] : "";
        if (!strcmp(command, "shown"))
            prompt_shown();
        else if (!strcmp(command, "grabbed"))
            prompt_grabbed();
        else if (!strcmp(command, "key"))
            prompt_key(a, *b ? g_utf8_get_char(b) : 0);
        else if (!strcmp(command, "motion"))
            prompt_motion(atoi(a), atoi(b));
        else if (!strcmp(command, "press"))
            prompt_press(atoi(a), atoi(b));
        else if (!strcmp(command, "release"))
            prompt_release(atoi(a), atoi(b));
        else if (!strcmp(command, "advance"))
            driven_now += g_ascii_strtod(a, NULL);
        else if (!strcmp(command, "tick"))
            prompt_tick();
        else if (!strcmp(command, "wait")) {
            /* News of the helper, for at most so many (real) seconds. */
            struct pollfd fd = {news_fd[0], POLLIN, 0};
            if (poll(&fd, 1, (int)((*a ? g_ascii_strtod(a, NULL) : 10) * 1000)) > 0)
                prompt_read();
        } else if (!strcmp(command, "stop"))
            prompt_stop();
        else if (!strcmp(command, "preview")) {
            printf("%s\n", preview(a, 1024, 600) ? "true" : "false");
            fflush(stdout);
            g_strfreev(words);
            continue;
        } else if (!strcmp(command, "plain")) {
            char *text = plain(b, atoi(a));
            GString *out = g_string_new(NULL);
            json_quote(out, text);
            puts(out->str);
            fflush(stdout);
            g_string_free(out, TRUE);
            g_free(text);
            g_strfreev(words);
            continue;
        } else if (!strcmp(command, "place")) {
            /* Where a part is, from the preview's corner too. */
            Rect r;
            int w, h;
            dialog->size(dialog, &prompt, &w, &h);
            if (dialog->place && dialog->place(dialog, &prompt, a, &r))
                printf("{\"rect\": [%d, %d, %d, %d], \"origin\": [%d, %d]}\n", r.x, r.y, r.w, r.h,
                       MAX(0, floor_div(1024 - w, 2)), MAX(0, floor_div(600 - h, 2)));
            else
                puts("null");
            fflush(stdout);
            g_strfreev(words);
            continue;
        } else if (!strcmp(command, "fade")) {
            /* The screen behind the dialog: a row of pixels in hexadecimal, and what becomes of it. */
            gsize length = strlen(a) / 8 * 4;
            guint8 *data = g_malloc(length + 1);
            for (gsize i = 0; i < length; i++)
                data[i] = (guint8)(g_ascii_xdigit_value(a[2 * i]) << 4 | g_ascii_xdigit_value(a[2 * i + 1]));
            dialog->fade(dialog, data, (int)(length / 4), 1);
            putchar('"');
            for (gsize i = 0; i < length; i++)
                printf("%02x", data[i]);
            puts("\"");
            fflush(stdout);
            g_free(data);
            g_strfreev(words);
            continue;
        } else if (!strcmp(command, "target")) {
            printf("%s\n", target_name(dialog->target(dialog, &prompt, atoi(a), atoi(b))));
            fflush(stdout);
            g_strfreev(words);
            continue;
        }
        g_strfreev(words);
        print_state();
    }
    free(line);
}

/* ---- the program ----------------------------------------------------------------------------- */

static void too_early(int number)
{
    (void)number;
    say("cancel");   /* nothing to let go of yet */
    _exit(0);
}

static int signal_pipe[2] = {-1, -1};

static void wake(int number)
{
    char byte = '.';
    (void)number;
    if (write(signal_pipe[1], &byte, 1) < 0) {
        /* full: it is awake */
    }
}

/* The fonts of Windows 95's, 98's and Me's files, or of those before (3.11,
 * 2.11, 1.01); NULL for all others'. */
static char *older_fonts(const char *assets)
{
    static const char *const files[][2] = {{"drive_c/win2k/res/user32-win2k.dll", "drive_c/windows/Fonts"},
                                           {"resources/user32-win2k.dll", "fonts"}};
    for (gsize i = 0; i < G_N_ELEMENTS(files); i++) {
        char *file = g_build_filename(assets, files[i][0], NULL);
        gboolean there = g_file_test(file, G_FILE_TEST_IS_REGULAR);
        g_free(file);
        if (there)
            return g_build_filename(assets, files[i][1], NULL);
    }
    return NULL;
}

/* Whose files ASSETS are: "reactos" (w4w extract-reactos's manifest names it),
 * "win7" (w4w extract-win7's, with aero.msstyles) or "xp". */
static const char *shell_of(const char *assets)
{
    char *manifest = g_build_filename(assets, "manifest.json", NULL), *text = NULL;
    char *aero = g_build_filename(assets, "themes/Aero/aero.msstyles", NULL);
    const char *shell = "xp";

    if (g_file_get_contents(manifest, &text, NULL, NULL)) {
        Json *data = json_parse(text, NULL);
        if (data && data->type == J_OBJECT && json_get(data, "reactos"))
            shell = "reactos";
        json_free(data);
    }
    if (!strcmp(shell, "xp") && g_file_test(aero, G_FILE_TEST_IS_REGULAR))
        shell = "win7";
    /* Windows 2000's files (w4w extract-win2k): its msgina.dll, and no logonui.exe, which came with XP. */
    char *msgina = g_build_filename(assets, "system32/msgina.dll", NULL);
    char *logonui = g_build_filename(assets, "system32/logonui.exe", NULL);
    if (!strcmp(shell, "xp") && g_file_test(msgina, G_FILE_TEST_IS_REGULAR) &&
        !g_file_test(logonui, G_FILE_TEST_IS_REGULAR))
        shell = "win2k";
    /* The older ones' files have neither (w4w extract-winme, extract-wfw311, ...). */
    char *older = older_fonts(assets);
    if (!strcmp(shell, "xp") && older)
        shell = "win2k";
    g_free(older);
    g_free(msgina);
    g_free(logonui);
    g_free(text);
    g_free(aero);
    g_free(manifest);
    return shell;
}

int main(int argc, char **argv)
{
    int dpi = 96;
    char *assets = NULL, *preview_file = NULL, *lock_request = NULL, *helper = NULL, *state = NULL;
    gboolean driving = FALSE;
    GOptionEntry entries[] = {
        {"dpi", 0, 0, G_OPTION_ARG_INT, &dpi, "the shell's LogPixels", "N"},
        {"assets", 0, 0, G_OPTION_ARG_FILENAME, &assets, "the shell's extracted files; without it, the greeter's", "DIR"},
        {"preview", 0, 0, G_OPTION_ARG_FILENAME, &preview_file, "draw the dialog over a plain screen, without X",
         "OUT.png"},
        {"lock-request", 0, 0, G_OPTION_ARG_FILENAME, &lock_request,
         "the file that asks the session to lock, for Win+L", "PATH"},
        {"helper", 0, 0, G_OPTION_ARG_STRING, &helper, "instead of polkit's helper (tests)", "COMMAND"},
        {"state", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_STRING, &state, NULL, NULL},
        {"drive", 0, G_OPTION_FLAG_HIDDEN, G_OPTION_ARG_NONE, &driving, NULL, NULL},
        {NULL, 0, 0, 0, NULL, NULL, NULL},
    };
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;

    g_option_context_set_summary(context, "Ask for an administrator's password, over the faded screen.");
    g_option_context_add_main_entries(context, entries, NULL);
    if (!g_option_context_parse(context, &argc, &argv, &error) || argc != 1) {
        fprintf(stderr, "%s\nusage: " NAME " --assets DIR [--dpi N] [--lock-request PATH] [--preview OUT.png]\n",
                error ? error->message : "");
        return 2;
    }
    signal(SIGTERM, too_early);
    signal(SIGPIPE, SIG_IGN);
    /* The session's language, by which Pango chooses the fonts of what the dialog's own lack. */
    setlocale(LC_CTYPE, "");

    /* The request: one line on stdin. */
    GString *line = g_string_new(NULL);
    while (!(line->len && line->str[line->len - 1] == '\n')) {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);   /* not past the line: --drive reads on */
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            say("cancel");
            return 0;
        }
        g_string_append_c(line, c);
    }

    if (!assets) {
        char *config = NULL;
        if (g_file_get_contents(WELCOME_CONFIG, &config, NULL, NULL))
            assets = json_value(config, "assets");
        g_free(config);
    }
    char *problem = NULL;
    const char *why = NULL;
    const char *shell = assets ? shell_of(assets) : "xp";
    if (!assets)
        why = WELCOME_CONFIG " names no files";
    Request *request = why ? NULL : request_parse(line->str, &why);
    if (request) {
        /* Before any text is drawn: fontconfig pointed at the XP fonts. */
        char *logonui = g_build_filename(assets, "system32/logonui.exe", NULL), *fonts = g_build_filename(assets, "fonts", NULL);
        char *cache = g_build_filename(g_get_user_cache_dir(), "win4wine", "welcome", NULL);
        Resources *resources = res_open(logonui);
        gboolean english = TRUE;
        char *older = older_fonts(assets);
        if (older) {
            g_free(fonts);
            fonts = older;
        }
        if (!strcmp(shell, "win2k")) {
            /* Windows 2000's Tahoma and MS UI Gothic; its msgina's strings tell the media's language. */
            char *msgina = g_build_filename(assets, "system32/msgina.dll", NULL);
            Resources *w2k = res_open(msgina);
            gboolean japanese = FALSE;
            if (w2k) {
                GArray *languages = res_languages(w2k, RT_STRING);
                for (guint i = 0; i < languages->len; i++)
                    japanese |= g_array_index(languages, guint32, i) == 0x411;
                g_array_unref(languages);
                res_free(w2k);
            }
            g_free(msgina);
            if (resources)
                res_free(resources);
            char *file = welcome_fontconfig(fonts, cache, FALSE);
            g_setenv("FONTCONFIG_FILE", file, TRUE);
            g_free(file);
            dialog = w2k_permission_dialog(assets, dpi, japanese, &problem);
        } else if (strcmp(shell, "xp")) {
            /* ReactOS's shell: its Tahoma and the LiveCD's CJK fallback; Windows 7's: Segoe UI and Meiryo. */
            char *file = welcome_fontconfig(fonts, cache, FALSE);
            g_setenv("FONTCONFIG_FILE", file, TRUE);
            g_free(file);
            dialog = !strcmp(shell, "reactos") ? classic_dialog(assets, dpi, &problem) : w7_dialog(assets, dpi, &problem);
        } else if (resources) {
            GArray *languages = res_languages(resources, RT_STRING);
            for (guint i = 0; i < languages->len; i++)
                english &= g_array_index(languages, guint32, i) != 0x411;
            g_array_unref(languages);
            res_free(resources);
            if (english)
                g_setenv("FREETYPE_PROPERTIES", "truetype:interpreter-version=35", FALSE);
            char *file = welcome_fontconfig(fonts, cache, english);
            g_setenv("FONTCONFIG_FILE", file, TRUE);
            g_free(file);
            dialog = xp_dialog(assets, dpi, &problem);
        } else
            problem = g_strdup_printf("%s is no PE file", logonui);
    }
    if (!request || !dialog) {
        /* Only what kind: nothing was typed yet. */
        permission_log("failed: %s", why ? why : problem);
        say("failed");
        return 0;
    }

    prompt.request = request;
    prompt.password = g_string_new(NULL);
    prompt.error = g_strdup("");
    prompt.said = g_strdup("");
    prompt.caret = TRUE;
    results = g_async_queue_new();
    if (pipe2(news_fd, O_CLOEXEC | O_NONBLOCK) || pipe2(signal_pipe, O_CLOEXEC | O_NONBLOCK)) {
        permission_log("failed: no pipe");
        say("failed");
        return 0;
    }
    if (helper) {
        if (!g_shell_parse_argv(helper, NULL, &helper_command, NULL)) {
            permission_log("failed: --helper is no command");
            say("failed");
            return 0;
        }
        helper_given = TRUE;
    } else
        helper_command = strv_new(HELPER, NULL);
    idle_at = now() + IDLE;

    if (state) {
        Json *given = json_parse(state, NULL);
        Json *user = json_get(given, "user");
        static Helper busy;
        if (user && user->type == J_NUMBER)
            prompt.user = CLAMP((int)user->number, 0, request->user_count - 1);
        g_string_assign(prompt.password, json_str(given, "password", ""));
        set_error(json_str(given, "error", ""));
        prompt.checking = json_truthy(given, "checking", FALSE) ? &busy : NULL;
        prompt.ready = json_truthy(given, "ready", TRUE);
        prompt.hover = target_of(json_str(given, "hover", NULL));
        prompt.pressed = target_of(json_str(given, "pressed", NULL));
        prompt.caret = json_truthy(given, "caret", TRUE);
        json_free(given);
    } else if (preview_file)
        prompt.ready = TRUE;
    if (driving) {
        drive();
        return 0;
    }
    if (preview_file) {
        gboolean ok = preview(preview_file, 1024, 600);
        const char *missing = dialog->problem ? dialog->problem(dialog) : NULL;
        if (missing)
            permission_log("failed: %s", missing);
        if (!ok || missing)
            say("failed");
        return 0;
    }
    /* Signals wake the loop through a pipe. */
    struct sigaction action = {.sa_handler = wake};
    sigaction(SIGTERM, &action, NULL);
    show(lock_request, signal_pipe[0]);
    const char *missing = dialog->problem ? dialog->problem(dialog) : NULL;
    if (missing && g_strcmp0(prompt.answer, "ok")) {
        permission_log("failed: %s", missing);
        prompt.answer = "failed";
    }
    say(prompt.answer ? prompt.answer : "failed");
    return 0;
}
