/* Shared by the session's programs in C: see w4w.h. */
#define _GNU_SOURCE
#include "w4w.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* JSON ------------------------------------------------------------------ */

typedef struct {
    const char *p;
    const char *error;
} Parser;

static void skip_space(Parser *ps)
{
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r')
        ps->p++;
}

static Json *json_new(JType type)
{
    Json *v = g_new0(Json, 1);
    v->type = type;
    return v;
}

static int hex4(const char *p)
{
    int value = 0;
    for (int i = 0; i < 4; i++) {
        int c = p[i], d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return -1;
        value = value * 16 + d;
    }
    return value;
}

static char *parse_string(Parser *ps)
{
    GString *out = g_string_new(NULL);
    ps->p++; /* the quote */
    for (;;) {
        unsigned char c = *ps->p;
        if (!c || c < 0x20) {
            ps->error = "unterminated string";
            g_string_free(out, TRUE);
            return NULL;
        }
        ps->p++;
        if (c == '"')
            break;
        if (c != '\\') {
            g_string_append_c(out, c);
            continue;
        }
        c = *ps->p++;
        switch (c) {
        case '"': case '\\': case '/': g_string_append_c(out, c); break;
        case 'b': g_string_append_c(out, '\b'); break;
        case 'f': g_string_append_c(out, '\f'); break;
        case 'n': g_string_append_c(out, '\n'); break;
        case 'r': g_string_append_c(out, '\r'); break;
        case 't': g_string_append_c(out, '\t'); break;
        case 'u': {
            int unit = hex4(ps->p);
            if (unit < 0) {
                ps->error = "bad \\u escape";
                g_string_free(out, TRUE);
                return NULL;
            }
            ps->p += 4;
            gunichar ch = unit;
            if (unit >= 0xd800 && unit < 0xdc00 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                int low = hex4(ps->p + 2);
                if (low >= 0xdc00 && low < 0xe000) {
                    ch = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
                    ps->p += 6;
                }
            }
            if (ch)
                g_string_append_unichar(out, ch);
            else
                /* U+0000 as two bytes (as Java's modified UTF-8): a C string
                 * would end there. */
                g_string_append(out, "\xc0\x80");
            break;
        }
        default:
            ps->error = "bad escape";
            g_string_free(out, TRUE);
            return NULL;
        }
    }
    return g_string_free(out, FALSE);
}

static Json *parse_value(Parser *ps, int depth)
{
    if (depth > 64) {
        ps->error = "too deep";
        return NULL;
    }
    skip_space(ps);
    char c = *ps->p;
    if (c == '{') {
        Json *v = json_new(J_OBJECT);
        v->items = g_ptr_array_new_with_free_func((GDestroyNotify)json_free);
        v->keys = g_ptr_array_new_with_free_func(g_free);
        ps->p++;
        skip_space(ps);
        if (*ps->p == '}') {
            ps->p++;
            return v;
        }
        for (;;) {
            skip_space(ps);
            if (*ps->p != '"') {
                ps->error = "expected a key";
                json_free(v);
                return NULL;
            }
            char *key = parse_string(ps);
            if (!key) {
                json_free(v);
                return NULL;
            }
            skip_space(ps);
            if (*ps->p != ':') {
                g_free(key);
                ps->error = "expected ':'";
                json_free(v);
                return NULL;
            }
            ps->p++;
            Json *item = parse_value(ps, depth + 1);
            if (!item) {
                g_free(key);
                json_free(v);
                return NULL;
            }
            /* A key given twice: the last one counts, as in Python. */
            for (guint i = 0; i < v->keys->len; i++)
                if (!strcmp(v->keys->pdata[i], key)) {
                    g_ptr_array_remove_index(v->keys, i);
                    g_ptr_array_remove_index(v->items, i);
                    break;
                }
            g_ptr_array_add(v->keys, key);
            g_ptr_array_add(v->items, item);
            skip_space(ps);
            if (*ps->p == ',') {
                ps->p++;
                continue;
            }
            if (*ps->p == '}') {
                ps->p++;
                return v;
            }
            ps->error = "expected ',' or '}'";
            json_free(v);
            return NULL;
        }
    }
    if (c == '[') {
        Json *v = json_new(J_ARRAY);
        v->items = g_ptr_array_new_with_free_func((GDestroyNotify)json_free);
        ps->p++;
        skip_space(ps);
        if (*ps->p == ']') {
            ps->p++;
            return v;
        }
        for (;;) {
            Json *item = parse_value(ps, depth + 1);
            if (!item) {
                json_free(v);
                return NULL;
            }
            g_ptr_array_add(v->items, item);
            skip_space(ps);
            if (*ps->p == ',') {
                ps->p++;
                continue;
            }
            if (*ps->p == ']') {
                ps->p++;
                return v;
            }
            ps->error = "expected ',' or ']'";
            json_free(v);
            return NULL;
        }
    }
    if (c == '"') {
        char *s = parse_string(ps);
        if (!s)
            return NULL;
        Json *v = json_new(J_STRING);
        v->string = s;
        return v;
    }
    if (!strncmp(ps->p, "true", 4) || !strncmp(ps->p, "false", 5)) {
        Json *v = json_new(J_BOOL);
        v->boolean = *ps->p == 't';
        ps->p += v->boolean ? 4 : 5;
        return v;
    }
    if (!strncmp(ps->p, "null", 4)) {
        ps->p += 4;
        return json_new(J_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end;
        double number = g_ascii_strtod(ps->p, &end);
        if (end == ps->p) {
            ps->error = "bad number";
            return NULL;
        }
        ps->p = end;
        Json *v = json_new(J_NUMBER);
        v->number = number;
        return v;
    }
    ps->error = "unexpected character";
    return NULL;
}

Json *json_parse(const char *text, char **error)
{
    Parser ps = { text, NULL };
    Json *v = parse_value(&ps, 0);
    if (v) {
        skip_space(&ps);
        if (*ps.p) {
            json_free(v);
            v = NULL;
            ps.error = "extra data";
        }
    }
    if (!v && error)
        *error = g_strdup_printf("%s at offset %ld", ps.error, (long)(ps.p - text));
    return v;
}

Json *json_read_file(const char *path, char **error)
{
    char *text = read_text(path);
    if (!text) {
        if (error)
            *error = g_strdup_printf("%s: %s", path, strerror(errno));
        return NULL;
    }
    Json *v = json_parse(text, error);
    g_free(text);
    return v;
}

void json_free(Json *value)
{
    if (!value)
        return;
    g_free(value->string);
    if (value->items)
        g_ptr_array_free(value->items, TRUE);
    if (value->keys)
        g_ptr_array_free(value->keys, TRUE);
    g_free(value);
}

Json *json_get(const Json *object, const char *key)
{
    if (!object || object->type != J_OBJECT)
        return NULL;
    for (guint i = 0; i < object->keys->len; i++)
        if (!strcmp(object->keys->pdata[i], key))
            return object->items->pdata[i];
    return NULL;
}

const char *json_str(const Json *object, const char *key, const char *fallback)
{
    Json *v = json_get(object, key);
    return v && v->type == J_STRING ? v->string : fallback;
}

bool json_is_true(const Json *v)
{
    switch (v->type) {
    case J_NULL: return false;
    case J_BOOL: return v->boolean;
    case J_NUMBER: return v->number != 0;
    case J_STRING: return v->string[0] != 0;
    default: return v->items->len > 0;
    }
}

bool json_truthy(const Json *object, const char *key, bool fallback)
{
    Json *v = json_get(object, key);
    return v ? json_is_true(v) : fallback;
}

void json_quote(GString *out, const char *text)
{
    g_string_append_c(out, '"');
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        switch (*p) {
        case '"': g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        case '\b': g_string_append(out, "\\b"); break;
        case '\f': g_string_append(out, "\\f"); break;
        default:
            if (*p < 0x20)
                g_string_append_printf(out, "\\u%04x", *p);
            else if (*p < 0x80)
                g_string_append_c(out, *p);
            else {
                /* Python's ensure_ascii: \uXXXX for what is not ASCII. */
                gunichar ch = g_utf8_get_char_validated((const char *)p, -1);
                if (ch == (gunichar)-1 || ch == (gunichar)-2) {
                    /* What parse_string keeps of \u0000 and of a lone surrogate. */
                    if (p[0] == 0xc0 && p[1] == 0x80) {
                        g_string_append(out, "\\u0000");
                        p++;
                    } else if (p[0] == 0xed && (p[1] & 0xe0) == 0xa0 && (p[2] & 0xc0) == 0x80) {
                        g_string_append_printf(out, "\\u%04x", 0xd000 | (p[1] & 0x3f) << 6 | (p[2] & 0x3f));
                        p += 2;
                    } else
                        g_string_append_c(out, *p);
                    continue;
                }
                if (ch >= 0x10000) {
                    ch -= 0x10000;
                    g_string_append_printf(out, "\\u%04x\\u%04x", 0xd800 + (ch >> 10), 0xdc00 + (ch & 0x3ff));
                } else
                    g_string_append_printf(out, "\\u%04x", ch);
                p = (const unsigned char *)g_utf8_next_char(p) - 1;
            }
        }
    }
    g_string_append_c(out, '"');
}

static void dump(GString *out, const Json *v)
{
    switch (v->type) {
    case J_NULL: g_string_append(out, "null"); break;
    case J_BOOL: g_string_append(out, v->boolean ? "true" : "false"); break;
    case J_NUMBER:
        if (v->number == floor(v->number) && fabs(v->number) < 1e15)
            g_string_append_printf(out, "%.0f", v->number);
        else {
            char buffer[G_ASCII_DTOSTR_BUF_SIZE];
            g_string_append(out, g_ascii_dtostr(buffer, sizeof(buffer), v->number));
        }
        break;
    case J_STRING: json_quote(out, v->string); break;
    case J_ARRAY:
        g_string_append_c(out, '[');
        for (guint i = 0; i < v->items->len; i++) {
            if (i)
                g_string_append(out, ", ");
            dump(out, v->items->pdata[i]);
        }
        g_string_append_c(out, ']');
        break;
    case J_OBJECT:
        g_string_append_c(out, '{');
        for (guint i = 0; i < v->items->len; i++) {
            if (i)
                g_string_append(out, ", ");
            json_quote(out, v->keys->pdata[i]);
            g_string_append(out, ": ");
            dump(out, v->items->pdata[i]);
        }
        g_string_append_c(out, '}');
        break;
    }
}

char *json_dump(const Json *value)
{
    GString *out = g_string_new(NULL);
    dump(out, value);
    return g_string_free(out, FALSE);
}

/* Wine's registry files --------------------------------------------------- */

char *reg_unescape(const char *text, size_t length)
{
    GString *out = g_string_sized_new(length);
    for (size_t i = 0; i < length; i++) {
        if (text[i] != '\\' || i + 1 >= length) {
            g_string_append_c(out, text[i]);
            continue;
        }
        i++;
        if (text[i] == 'x' && i + 1 < length && g_ascii_isxdigit(text[i + 1])) {
            gunichar ch = 0;
            size_t j = i + 1;
            for (int n = 0; n < 4 && j < length && g_ascii_isxdigit(text[j]); n++, j++)
                ch = ch * 16 + g_ascii_xdigit_value(text[j]);
            g_string_append_unichar(out, ch);
            i = j - 1;
        } else
            g_string_append_c(out, text[i]);
    }
    return g_string_free(out, FALSE);
}

static void value_free(RegValue *v)
{
    g_free(v->string);
    if (v->binary)
        g_byte_array_free(v->binary, TRUE);
    g_free(v);
}

static void key_free(RegKey *k)
{
    g_free(k->name);
    g_hash_table_destroy(k->values);
    g_free(k);
}

void reg_keys_free(GPtrArray *keys)
{
    if (keys)
        g_ptr_array_free(keys, TRUE);
}

/* The end of a quoted text starting after its opening quote: the closing quote's index, or -1. */
static long quoted_end(const char *s, size_t length)
{
    for (size_t i = 0; i < length; i++) {
        if (s[i] == '\\')
            i++;
        else if (s[i] == '"')
            return i;
    }
    return -1;
}

static RegValue *parse_data(const char *data)
{
    RegValue *v = g_new0(RegValue, 1);
    if (g_str_has_prefix(data, "dword:")) {
        const char *hex = data + 6;
        if (strlen(hex) != 8)
            goto bad;
        for (int i = 0; i < 8; i++)
            if (!g_ascii_isxdigit(hex[i]))
                goto bad;
        v->type = REG_DWORD_V;
        v->dword = strtoul(hex, NULL, 16);
        return v;
    }
    if (g_str_has_prefix(data, "str(2):"))
        data += 7;
    else if (g_str_has_prefix(data, "str:"))
        data += 4;
    if (*data == '"') {
        size_t length = strlen(data + 1);
        long end = quoted_end(data + 1, length);
        if (end < 0 || (size_t)end != length - 1)
            goto bad;
        v->type = REG_STRING_V;
        v->string = reg_unescape(data + 1, end);
        return v;
    }
    if (g_str_has_prefix(data, "hex:")) {
        v->type = REG_BINARY_V;
        v->binary = g_byte_array_new();
        char **parts = g_strsplit(data + 4, ",", -1);
        for (char **p = parts; *p; p++) {
            char *part = g_strstrip(*p);
            if (!*part)
                continue;
            char *end;
            unsigned long byte = strtoul(part, &end, 16);
            if (*end || byte > 255) {
                g_strfreev(parts);
                goto bad;
            }
            guint8 b = byte;
            g_byte_array_append(v->binary, &b, 1);
        }
        g_strfreev(parts);
        return v;
    }
bad:
    value_free(v);
    return NULL;
}

GPtrArray *reg_read(const char *hive, const char *key, bool prefix_match)
{
    char *text = read_text(hive);
    if (!text)
        return NULL;
    char *wanted = g_ascii_strdown(key, -1);
    size_t wanted_length = strlen(wanted);
    GPtrArray *keys = g_ptr_array_new_with_free_func((GDestroyNotify)key_free);
    RegKey *current = NULL;
    char **lines = g_strsplit(text, "\n", -1);
    g_free(text);
    GString *pending = NULL; /* a value going on over lines */
    for (char **l = lines; *l; l++) {
        char *line = *l;
        size_t n = strlen(line);
        if (n && line[n - 1] == '\r')
            line[--n] = 0;
        if (pending) {
            char *part = g_strstrip(line);
            g_string_append(pending, part);
            if (pending->len && pending->str[pending->len - 1] == '\\') {
                g_string_truncate(pending, pending->len - 1);
                continue;
            }
            line = pending->str;
            n = pending->len;
        } else if (line[0] == '[') {
            current = NULL;
            char *close = strrchr(line, ']');
            if (!close)
                continue;
            /* The key's name, with Wine's doubled backslashes, then its time. */
            char *name = reg_unescape(line + 1, close - line - 1);
            char *lower = g_ascii_strdown(name, -1);
            g_free(name);
            bool match = !strcmp(lower, wanted) ||
                (prefix_match && !strncmp(lower, wanted, wanted_length) && lower[wanted_length] == '\\');
            if (match) {
                current = g_new0(RegKey, 1);
                current->name = lower;
                current->values = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                                        (GDestroyNotify)value_free);
                g_ptr_array_add(keys, current);
            } else
                g_free(lower);
            continue;
        }
        if (current && (line[0] == '"' || line[0] == '@')) {
            char *name;
            const char *rest;
            if (line[0] == '@') {
                name = g_strdup("");
                rest = line + 1;
            } else {
                long end = quoted_end(line + 1, n - 1);
                if (end < 0) {
                    if (pending)
                        g_string_free(pending, TRUE), pending = NULL;
                    continue;
                }
                char *raw = reg_unescape(line + 1, end);
                name = g_ascii_strdown(raw, -1);
                g_free(raw);
                rest = line + 1 + end + 1;
            }
            if (*rest == '=') {
                rest++;
                if (!pending && g_str_has_prefix(rest, "hex") && n && line[n - 1] == '\\') {
                    pending = g_string_new(line);
                    g_string_truncate(pending, pending->len - 1);
                    g_free(name);
                    continue;
                }
                RegValue *v = parse_data(rest);
                if (v && !g_hash_table_contains(current->values, name))
                    g_hash_table_insert(current->values, name, v), name = NULL;
                else if (v)
                    value_free(v);
            }
            g_free(name);
        }
        if (pending) {
            g_string_free(pending, TRUE);
            pending = NULL;
        }
    }
    if (pending)
        g_string_free(pending, TRUE);
    g_strfreev(lines);
    g_free(wanted);
    return keys;
}

const RegValue *reg_find(GPtrArray *keys, const char *key, const char *name)
{
    if (!keys)
        return NULL;
    char *k = g_ascii_strdown(key, -1), *v = g_ascii_strdown(name, -1);
    const RegValue *found = NULL;
    for (guint i = 0; i < keys->len && !found; i++) {
        RegKey *rk = keys->pdata[i];
        if (!strcmp(rk->name, k))
            found = g_hash_table_lookup(rk->values, v);
    }
    g_free(k);
    g_free(v);
    return found;
}

/* Child processes --------------------------------------------------------- */

static int pidfd_open_(pid_t pid)
{
    return syscall(SYS_pidfd_open, pid, 0);
}

Proc *proc_spawn(char *const argv[], const SpawnOptions *o)
{
    int in[2] = { -1, -1 }, out[2] = { -1, -1 }, status[2];
    if (o->pipe_in && pipe2(in, O_CLOEXEC))
        return NULL;
    if (o->pipe_out && pipe2(out, O_CLOEXEC)) {
        int e = errno;
        if (in[0] >= 0) close(in[0]), close(in[1]);
        errno = e;
        return NULL;
    }
    /* The child reports a failed exec through this pipe, as subprocess does. */
    if (pipe2(status, O_CLOEXEC)) {
        int e = errno;
        if (in[0] >= 0) close(in[0]), close(in[1]);
        if (out[0] >= 0) close(out[0]), close(out[1]);
        errno = e;
        return NULL;
    }
    int log = -1;
    if (o->log) {
        log = open(o->log, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0644);
        if (log >= 0 && o->banner)
            (void)!write(log, o->banner, strlen(o->banner));
    }
    pid_t pid = fork();
    if (pid == 0) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        for (int s = 1; s < NSIG; s++)
            if (s != SIGKILL && s != SIGSTOP)
                signal(s, SIG_DFL);
        if (o->new_session)
            setsid();
        int null = open("/dev/null", O_RDWR);
        dup2(o->pipe_in ? in[0] : null, 0);
        if (o->pipe_out)
            dup2(out[1], 1);
        else if (log >= 0)
            dup2(log, 1);
        else if (o->devnull_out)
            dup2(null, 1);
        if (log >= 0)
            dup2(log, 2);
        else if (o->devnull_out)
            dup2(null, 2);
        if (o->env)
            execvpe(argv[0], argv, o->env);
        else
            execvp(argv[0], argv);
        int e = errno;
        (void)!write(status[1], &e, sizeof(e));
        _exit(127);
    }
    int e = errno;
    close(status[1]);
    if (log >= 0)
        close(log);
    if (in[0] >= 0)
        close(in[0]);
    if (out[1] >= 0)
        close(out[1]);
    if (pid < 0) {
        close(status[0]);
        if (in[1] >= 0) close(in[1]);
        if (out[0] >= 0) close(out[0]);
        errno = e;
        return NULL;
    }
    int child_errno = 0;
    ssize_t got = read(status[0], &child_errno, sizeof(child_errno));
    close(status[0]);
    if (got == sizeof(child_errno)) {
        waitpid(pid, NULL, 0);
        if (in[1] >= 0) close(in[1]);
        if (out[0] >= 0) close(out[0]);
        errno = child_errno;
        return NULL;
    }
    Proc *p = g_new0(Proc, 1);
    p->pid = pid;
    p->pidfd = pidfd_open_(pid);
    p->in = in[1];
    p->out = out[0];
    if (p->out >= 0)
        fcntl(p->out, F_SETFL, fcntl(p->out, F_GETFL) | O_NONBLOCK);
    return p;
}

bool proc_poll(Proc *p)
{
    if (p->done)
        return true;
    int status;
    pid_t r = waitpid(p->pid, &status, WNOHANG);
    if (r == p->pid) {
        p->done = true;
        p->status = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
        if (p->pidfd >= 0) {
            close(p->pidfd);
            p->pidfd = -1;
        }
    } else if (r < 0 && errno == ECHILD) {
        p->done = true;
        p->status = 0;
    }
    return p->done;
}

bool proc_wait(Proc *p, double timeout)
{
    double end = monotonic() + timeout;
    while (!proc_poll(p)) {
        double left = end - monotonic();
        if (timeout >= 0 && left <= 0)
            return false;
        if (p->pidfd >= 0) {
            struct pollfd fd = { p->pidfd, POLLIN, 0 };
            poll(&fd, 1, timeout < 0 ? -1 : (int)ceil(left * 1000));
        } else
            usleep(10000);
    }
    return true;
}

void proc_close_pipes(Proc *p)
{
    if (p->in >= 0) {
        close(p->in);
        p->in = -1;
    }
    if (p->out >= 0) {
        close(p->out);
        p->out = -1;
    }
}

void proc_free(Proc *p)
{
    if (!p)
        return;
    proc_close_pipes(p);
    if (p->pidfd >= 0)
        close(p->pidfd);
    g_free(p);
}

int run_command(char *const argv[], char **env, const char *log, bool quiet, double timeout)
{
    SpawnOptions o = { .log = log, .env = env, .devnull_out = quiet };
    Proc *p = proc_spawn(argv, &o);
    if (!p)
        return -1000;
    int status;
    if (!proc_wait(p, timeout)) {
        kill(p->pid, SIGKILL);
        proc_wait(p, -1);
        status = -1001;
    } else
        status = p->status;
    proc_free(p);
    return status;
}

char *run_output(char *const argv[], char **env, double timeout)
{
    SpawnOptions o = { .pipe_out = true, .env = env };
    Proc *p = proc_spawn(argv, &o);
    if (!p)
        return NULL;
    GString *out = g_string_new(NULL);
    double end = monotonic() + timeout;
    bool ok = true;
    for (;;) {
        char buffer[4096];
        ssize_t n = read(p->out, buffer, sizeof(buffer));
        if (n > 0) {
            g_string_append_len(out, buffer, n);
            continue;
        }
        if (n == 0)
            break;
        if (errno != EAGAIN && errno != EINTR)
            break;
        double left = end - monotonic();
        if (left <= 0) {
            ok = false;
            break;
        }
        struct pollfd fd = { p->out, POLLIN, 0 };
        poll(&fd, 1, (int)ceil(left * 1000));
    }
    if (!ok)
        kill(p->pid, SIGKILL);
    double left = end - monotonic();
    if (!proc_wait(p, left > 0 ? left : 0)) {
        kill(p->pid, SIGKILL);
        proc_wait(p, -1);
        ok = false;
    }
    if (ok && p->status != 0)
        ok = false;
    proc_free(p);
    return g_string_free(out, !ok);
}

/* Odds and ends ----------------------------------------------------------- */

double monotonic(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

double wall_time(void)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

bool write_atomic(const char *path, const char *text, const char *temporary)
{
    char *tmp = temporary ? g_strdup(temporary) : g_strconcat(path, ".tmp", NULL);
    bool ok = g_file_set_contents_full(tmp, text, -1, G_FILE_SET_CONTENTS_NONE, 0644, NULL) &&
              rename(tmp, path) == 0;
    if (!ok)
        unlink(tmp);
    g_free(tmp);
    return ok;
}

char *read_text(const char *path)
{
    char *text;
    GError *error = NULL;
    if (!g_file_get_contents(path, &text, NULL, &error)) {
        errno = error->domain == G_FILE_ERROR && error->code == G_FILE_ERROR_NOENT ? ENOENT : EIO;
        g_error_free(error);
        return NULL;
    }
    return text;
}

bool is_file(const char *path)
{
    struct stat s;
    return stat(path, &s) == 0 && S_ISREG(s.st_mode);
}

bool is_executable(const char *path)
{
    return access(path, X_OK) == 0;
}

char *which(const char *program)
{
    return g_find_program_in_path(program);
}

char *windows_path(const char *path)
{
    char *s = g_strconcat("Z:", path, NULL);
    for (char *p = s; *p; p++)
        if (*p == '/')
            *p = '\\';
    return s;
}

const char *checkout_root(void)
{
    static char *root;
    if (!root) {
        char *exe = g_file_read_link("/proc/self/exe", NULL);
        char *bridge = g_path_get_dirname(exe ? exe : ".");
        char *local = g_path_get_dirname(bridge);
        root = g_path_get_dirname(local);
        g_free(exe);
        g_free(bridge);
        g_free(local);
    }
    return root;
}

char *system_config(const char *config)
{
    char *name = g_path_get_basename(config);
    char *file = g_build_filename(checkout_root(), ".local", name, NULL);
    g_free(name);
    if (is_file(file))
        return file;
    g_free(file);
    return NULL;
}

char *settings_root(void)
{
    /* Each shell's names the same checkout. */
    static const char *const configs[] = { "session.json", "win7-session.json", "win2k-session.json",
                                           "reactos-session.json" };
    char *file = NULL, *problem = NULL;
    for (size_t i = 0; i < G_N_ELEMENTS(configs) && !file; i++)
        file = system_config(configs[i]);
    Json *config = file ? json_read_file(file, &problem) : NULL;
    const char *checkout = config ? json_str(config, "checkout", NULL) : NULL;
    char *w4w = checkout ? g_build_filename(checkout, ".local/bin/w4w", NULL) : NULL;
    struct stat st;
    char *root = g_strdup(w4w && !stat(w4w, &st) && st.st_uid == getuid() ? checkout : checkout_root());
    g_free(w4w);
    json_free(config);
    g_free(problem);
    g_free(file);
    return root;
}

bool same_contents(const char *a, const char *b)
{
    char *x = NULL, *y = NULL;
    gsize nx, ny;
    bool same = g_file_get_contents(a, &x, &nx, NULL) && g_file_get_contents(b, &y, &ny, NULL) && nx == ny &&
                !memcmp(x, y, nx);
    g_free(x);
    g_free(y);
    return same;
}

char *list2cmdline(char **args)
{
    GString *out = g_string_new(NULL);
    for (char **a = args; *a; a++) {
        if (a != args)
            g_string_append_c(out, ' ');
        bool needquote = strchr(*a, ' ') || strchr(*a, '\t') || !**a;
        if (needquote)
            g_string_append_c(out, '"');
        size_t backslashes = 0;
        for (const char *c = *a; *c; c++) {
            if (*c == '\\')
                backslashes++;
            else if (*c == '"') {
                for (size_t i = 0; i < backslashes * 2; i++)
                    g_string_append_c(out, '\\');
                backslashes = 0;
                g_string_append(out, "\\\"");
            } else {
                for (; backslashes; backslashes--)
                    g_string_append_c(out, '\\');
                g_string_append_c(out, *c);
            }
        }
        for (size_t i = 0; i < backslashes * (needquote ? 2 : 1); i++)
            g_string_append_c(out, '\\');
        if (needquote)
            g_string_append_c(out, '"');
    }
    return g_string_free(out, FALSE);
}

char **strv_new(const char *first, ...)
{
    GPtrArray *a = g_ptr_array_new();
    va_list ap;
    va_start(ap, first);
    for (const char *s = first; s; s = va_arg(ap, const char *))
        g_ptr_array_add(a, g_strdup(s));
    va_end(ap);
    g_ptr_array_add(a, NULL);
    return (char **)g_ptr_array_free(a, FALSE);
}

void strv_append(char ***strv, const char *item)
{
    guint n = *strv ? g_strv_length(*strv) : 0;
    *strv = g_renew(char *, *strv, n + 2);
    (*strv)[n] = g_strdup(item);
    (*strv)[n + 1] = NULL;
}

void strv_extend(char ***strv, char *const *items)
{
    for (; items && *items; items++)
        strv_append(strv, *items);
}
