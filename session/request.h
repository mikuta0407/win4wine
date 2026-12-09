/* Requests of the DLLs in the prefix to a Linux helper beside them
 * (xp-explorer/helpers/linuxhelper.h): a file of "key=value" lines in the
 * user's runtime directory, which may hold a password and goes as soon as it
 * is read, and the answer in the file its result= names. Shared by
 * session/smb-connect.c and session/smb-share.c (bridge-wm/build.sh builds it
 * into each). */
#ifndef REQUEST_H
#define REQUEST_H

#include <glib.h>
#include <stdbool.h>

/* Why something is refused: a Windows error code and what went wrong. */
typedef struct {
    int code;
    char *message;
} Refusal;

#define ERROR_UNEXP_NET_ERR 59
#define ERROR_INVALID_PARAMETER 87

/* Always false, so that "return refuse(why, ...)" reads as it works. */
bool refuse(Refusal *why, int code, const char *format, ...) G_GNUC_PRINTF(3, 4);

/* {key: value} of a request's lines. */
GHashTable *request_parse(const char *text);
/* The value of KEY, or NULL. */
const char *request_get(GHashTable *request, const char *key);
/* The value of KEY, or "". */
const char *request_text(GHashTable *request, const char *key);

/* The answer to REQUEST: the text after "ok" (may be NULL), or false with WHY. */
typedef bool (*RequestAnswer)(GHashTable *request, char **reply, Refusal *why);
/* The text of the result file for REQUEST. */
char *request_answer(GHashTable *request, RequestAnswer answer);
/* Read the request in the file PATH, which goes at once, and write what ANSWER
 * makes of it into the file it names. SUBJECT is what the log line says it was
 * about; never the password. The exit code. */
int request_serve(const char *path, RequestAnswer answer, char *(*subject)(GHashTable *request));

/* The parts of request_serve: the request in the file PATH, which goes at once
 * (NULL when it cannot be read); the log's line about it, "OP SUBJECT: the
 * answer's words"; TEXT into the result file in one piece, through
 * RESULT + SUFFIX (nothing without a RESULT); and the table freed, its values
 * wiped first. */
GHashTable *request_read(const char *path);
void request_log(GHashTable *request, const char *subject, const char *text);
bool request_write_result(const char *result, const char *text, const char *suffix);
void request_free(GHashTable *request);

/* TEXT as Python's repr() shows a string ("None" for NULL). */
char *py_repr(const char *text);
/* Python's str.isspace, for one character. */
bool py_space(gunichar c);
/* Python's ' '.join(TEXT.split()): the words with one space between them. */
char *join_words(const char *text);
/* TEXT in the form to compare names by, whatever their case. */
char *fold(const char *text);
bool same_folded(const char *a, const char *b);

/* The lock NAME-UID.lock in the user's runtime directory, held until
 * unlock_runtime (or the end of the program); -1 if there is none to have. */
int lock_runtime(const char *name);
void unlock_runtime(int lock);

/* Run ARGV with LC_ALL=C.UTF-8 and wait SECONDS for it: its exit status with
 * its output in *OUT and *ERR; RUN_MISSING when there is no such program,
 * RUN_TIMEOUT when it did not end, RUN_FAILED for another failure (*ERR says
 * which). */
enum { RUN_MISSING = -1, RUN_TIMEOUT = -2, RUN_FAILED = -3 };
int run_capture(char **argv, int seconds, char **out, char **err);

#endif
