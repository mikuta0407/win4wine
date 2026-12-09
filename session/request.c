/* Requests of the DLLs in the prefix to a Linux helper (request.h). */
#define _GNU_SOURCE
#include "request.h"

#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

bool refuse(Refusal *why, int code, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    if (why) {
        g_free(why->message);
        why->code = code;
        why->message = g_strdup_vprintf(format, arguments);
    }
    va_end(arguments);
    return false;
}

GHashTable *request_parse(const char *text)
{
    GHashTable *request = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    char **lines = g_strsplit(text, "\n", -1);
    for (char **line = lines; *line; line++) {
        char *equals = strchr(*line, '=');
        if (equals)
            g_hash_table_replace(request, g_strndup(*line, equals - *line), g_strdup(equals + 1));
    }
    g_strfreev(lines);
    return request;
}

const char *request_get(GHashTable *request, const char *key)
{
    return g_hash_table_lookup(request, key);
}

const char *request_text(GHashTable *request, const char *key)
{
    const char *value = g_hash_table_lookup(request, key);
    return value ? value : "";
}

char *request_answer(GHashTable *request, RequestAnswer answer)
{
    Refusal why = { 0, NULL };
    char *reply = NULL, *text;
    if (answer(request, &reply, &why))
        text = g_strdup_printf("ok\n%s\n", reply ? reply : "");
    else
        text = g_strdup_printf("error\n%d\n%s\n", why.code ? why.code : ERROR_UNEXP_NET_ERR,
                               why.message ? why.message : "");
    g_free(reply);
    g_free(why.message);
    return text;
}

GHashTable *request_read(const char *path)
{
    char *data = NULL;
    gsize length = 0;
    GError *error = NULL;
    if (!g_file_get_contents(path, &data, &length, &error)) {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        return NULL;
    }
    unlink(path);
    /* No value can hold a line break or a NUL; one that does is a name with a
     * control character, which is refused. */
    for (gsize i = 0; i < length; i++)
        if (!data[i])
            data[i] = 1;
    char *valid = g_utf8_make_valid(data, length);
    memset(data, 0, length);   /* it may hold a password */
    g_free(data);
    GHashTable *request = request_parse(valid);
    memset(valid, 0, strlen(valid));
    g_free(valid);
    return request;
}

void request_free(GHashTable *request)
{
    /* The password goes with the table. */
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, request);
    while (g_hash_table_iter_next(&it, NULL, &value))
        memset(value, 0, strlen(value));
    g_hash_table_destroy(request);
}

void request_log(GHashTable *request, const char *subject, const char *text)
{
    char *words = join_words(text), *end = words;
    const char *op = request_get(request, "op");
    /* At most 200 characters of the answer. */
    for (int i = 0; i < 200 && *end; i++)
        end = g_utf8_next_char(end);
    fprintf(stderr, "%s %s: %.*s\n", op ? op : "None", subject, (int)(end - words), words);
    fflush(stderr);
    g_free(words);
}

bool request_write_result(const char *result, const char *text, const char *suffix)
{
    if (!result || !*result)
        return true;
    char *temporary = g_strconcat(result, suffix, NULL);
    GError *error = NULL;
    bool ok = true;
    if (!g_file_set_contents(temporary, text, -1, &error)) {
        fprintf(stderr, "%s\n", error->message);
        g_error_free(error);
        ok = false;
    } else if (rename(temporary, result)) {
        fprintf(stderr, "%s: %s\n", result, g_strerror(errno));
        ok = false;
    }
    g_free(temporary);
    return ok;
}

int request_serve(const char *path, RequestAnswer answer, char *(*subject)(GHashTable *request))
{
    GHashTable *request = request_read(path);
    if (!request)
        return 1;
    char *text = request_answer(request, answer), *about = subject(request);
    request_log(request, about, text);
    g_free(about);
    int status = request_write_result(request_get(request, "result"), text, ".new") ? 0 : 1;
    g_free(text);
    request_free(request);
    return status;
}

char *py_repr(const char *text)
{
    if (!text)
        return g_strdup("None");
    char quote = strchr(text, '\'') && !strchr(text, '"') ? '"' : '\'';
    GString *out = g_string_new(NULL);
    g_string_append_c(out, quote);
    for (const char *p = text; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (c == (gunichar)quote || c == '\\')
            g_string_append_printf(out, "\\%c", (char)c);
        else if (c == '\n')
            g_string_append(out, "\\n");
        else if (c == '\r')
            g_string_append(out, "\\r");
        else if (c == '\t')
            g_string_append(out, "\\t");
        else if (c < 0x20 || c == 0x7f)
            g_string_append_printf(out, "\\x%02x", c);
        else if (c < 0x7f || g_unichar_isprint(c))
            g_string_append_unichar(out, c);
        else if (c < 0x100)
            g_string_append_printf(out, "\\x%02x", c);
        else if (c < 0x10000)
            g_string_append_printf(out, "\\u%04x", c);
        else
            g_string_append_printf(out, "\\U%08x", c);
    }
    g_string_append_c(out, quote);
    return g_string_free(out, FALSE);
}

bool py_space(gunichar c)
{
    if ((c >= 0x09 && c <= 0x0d) || (c >= 0x1c && c <= 0x20) || c == 0x85)
        return true;
    GUnicodeType t = g_unichar_type(c);
    return t == G_UNICODE_SPACE_SEPARATOR || t == G_UNICODE_LINE_SEPARATOR || t == G_UNICODE_PARAGRAPH_SEPARATOR;
}

char *join_words(const char *text)
{
    GString *out = g_string_new(NULL);
    bool gap = false;
    for (const char *p = text; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (py_space(c)) {
            gap = out->len > 0;
            continue;
        }
        if (gap)
            g_string_append_c(out, ' ');
        gap = false;
        g_string_append_unichar(out, c);
    }
    return g_string_free(out, FALSE);
}

char *fold(const char *text)
{
    return g_utf8_casefold(text, -1);
}

bool same_folded(const char *a, const char *b)
{
    char *x = fold(a), *y = fold(b);
    bool same = !strcmp(x, y);
    g_free(x);
    g_free(y);
    return same;
}

int lock_runtime(const char *name)
{
    const char *runtime = g_getenv("XDG_RUNTIME_DIR");
    char *path = g_strdup_printf("%s/%s-%u.lock", runtime && *runtime ? runtime : g_get_tmp_dir(), name,
                                 (unsigned)getuid());
    int lock = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    g_free(path);
    if (lock >= 0)
        while (flock(lock, LOCK_EX) && errno == EINTR)
            ;
    return lock;
}

void unlock_runtime(int lock)
{
    if (lock >= 0)
        close(lock);
}

typedef struct {
    bool done;
    GBytes *out, *err;
} Capture;

static void captured(GObject *source, GAsyncResult *result, gpointer data)
{
    Capture *c = data;
    g_subprocess_communicate_finish(G_SUBPROCESS(source), result, &c->out, &c->err, NULL);
    c->done = true;
}

/* BYTES as text, with U+FFFD for what is not UTF-8. */
static char *text_of(GBytes *bytes)
{
    gsize size = 0;
    const char *data = bytes ? g_bytes_get_data(bytes, &size) : NULL;
    char *text = g_utf8_make_valid(data ? data : "", size);
    if (bytes)
        g_bytes_unref(bytes);
    return text;
}

static gboolean capture_time_out(gpointer cancel)
{
    g_cancellable_cancel(cancel);
    return G_SOURCE_REMOVE;
}

int run_capture(char **argv, int seconds, char **out, char **err)
{
    *out = *err = NULL;
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_INHERIT |
                                                              G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                              G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_setenv(launcher, "LC_ALL", "C.UTF-8", TRUE);
    GError *error = NULL;
    GSubprocess *process = g_subprocess_launcher_spawnv(launcher, (const char *const *)argv, &error);
    g_object_unref(launcher);
    if (!process) {
        int status = g_error_matches(error, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT) ? RUN_MISSING : RUN_FAILED;
        *err = g_strdup(error->message);
        g_error_free(error);
        return status;
    }
    /* A context of its own: the caller may run a main loop of GIO's. */
    GMainContext *context = g_main_context_new();
    g_main_context_push_thread_default(context);
    GCancellable *cancel = g_cancellable_new();
    GSource *timer = g_timeout_source_new_seconds(seconds);
    g_source_set_callback(timer, capture_time_out, cancel, NULL);
    g_source_attach(timer, context);
    Capture c = { false, NULL, NULL };
    g_subprocess_communicate_async(process, NULL, cancel, captured, &c);
    while (!c.done)
        g_main_context_iteration(context, TRUE);
    g_source_destroy(timer);
    g_source_unref(timer);
    int status;
    if (g_cancellable_is_cancelled(cancel)) {
        g_subprocess_force_exit(process);
        g_subprocess_wait(process, NULL, NULL);
        status = RUN_TIMEOUT;
    } else {
        g_subprocess_wait(process, NULL, NULL);
        status = g_subprocess_get_if_exited(process) ? g_subprocess_get_exit_status(process) : 255;
    }
    g_main_context_pop_thread_default(context);
    g_main_context_unref(context);
    g_object_unref(cancel);
    g_object_unref(process);
    *out = text_of(c.out);
    *err = text_of(c.err);
    return status;
}
