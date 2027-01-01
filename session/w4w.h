/* Shared by the session's programs in C (session/supervisor.c and the
 * others): session.json, Wine's registry files, child processes, files.
 * Built into each program that needs it (bridge-wm/build.sh). */
#ifndef W4W_H
#define W4W_H

#include <glib.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

/* JSON ------------------------------------------------------------------ */

typedef enum { J_NULL, J_BOOL, J_NUMBER, J_STRING, J_ARRAY, J_OBJECT } JType;

typedef struct Json Json;
struct Json {
    JType type;
    bool boolean;
    double number;
    char *string;          /* J_STRING */
    GPtrArray *items;      /* J_ARRAY: Json *; J_OBJECT: Json * values */
    GPtrArray *keys;       /* J_OBJECT: char * keys, in order */
};

/* NULL on a syntax error (with *error set when ERROR is not NULL). */
Json *json_parse(const char *text, char **error);
Json *json_read_file(const char *path, char **error);
void json_free(Json *value);
/* The member KEY of an object, or NULL (also for a value that is not an object). */
Json *json_get(const Json *object, const char *key);
/* The member's text, or FALLBACK when it is missing or not a string. */
const char *json_str(const Json *object, const char *key, const char *fallback);
/* The member as a boolean: FALLBACK when missing; false for false/null/0/"" as Python's truth. */
bool json_truthy(const Json *object, const char *key, bool fallback);
bool json_is_true(const Json *value);
/* VALUE as JSON text (compact, as Python's json.dumps with separators ", " and ": "). */
char *json_dump(const Json *value);
/* Text with JSON's escapes, in quotes, appended to OUT. */
void json_quote(GString *out, const char *text);

/* Wine's registry files (user.reg, system.reg) ---------------------------- */

typedef enum { REG_NONE, REG_DWORD_V, REG_STRING_V, REG_BINARY_V } RegType;

typedef struct {
    RegType type;
    uint32_t dword;
    char *string;          /* REG_STRING_V (str: and str(2): alike) */
    GByteArray *binary;    /* REG_BINARY_V (hex:) */
} RegValue;

typedef struct {
    char *name;            /* the key's path as written, unescaped, lower case */
    GHashTable *values;    /* lower-case value name -> RegValue * */
} RegKey;

/* All keys of HIVE whose lower-case path is KEY or (with PREFIX_MATCH) starts
 * with KEY followed by a backslash; NULL when the file cannot be read. KEY is
 * as Windows writes it (single backslashes). */
GPtrArray *reg_read(const char *hive, const char *key, bool prefix_match);
void reg_keys_free(GPtrArray *keys);
/* The value NAME (any case) of the first key in KEYS named KEY, or NULL. */
const RegValue *reg_find(GPtrArray *keys, const char *key, const char *name);
/* Wine's text escapes (\\, \", \xNNNN) undone. */
char *reg_unescape(const char *text, size_t length);

/* Child processes --------------------------------------------------------- */

typedef struct {
    pid_t pid;
    int pidfd;             /* -1 once closed */
    bool done;
    int status;            /* as Python's returncode: the exit status, or -signal */
    int in;                /* the write end of its stdin, or -1 */
    int out;               /* the read end of its stdout, or -1 */
} Proc;

typedef struct {
    const char *log;       /* append stdout and stderr (or only stderr with pipe_out) here */
    const char *banner;    /* written to the log first */
    bool pipe_in, pipe_out;
    bool new_session;      /* setsid */
    bool devnull_out;      /* stdout and stderr to /dev/null (without a log) */
    char **env;            /* NULL: this process's */
} SpawnOptions;

/* NULL when the program cannot be started (errno set). */
Proc *proc_spawn(char *const argv[], const SpawnOptions *options);
/* Whether it has ended (it is reaped then); its status in p->status. */
bool proc_poll(Proc *p);
/* Wait up to TIMEOUT seconds (< 0: for ever); whether it has ended. */
bool proc_wait(Proc *p, double timeout);
void proc_close_pipes(Proc *p);
void proc_free(Proc *p);
/* Run ARGV and wait at most TIMEOUT seconds (< 0: for ever); its status, or
 * -1000 when it could not start, -1001 when it timed out (then killed). */
int run_command(char *const argv[], char **env, const char *log, bool quiet, double timeout);
/* Run ARGV and return its stdout (NULL when it fails or times out). */
char *run_output(char *const argv[], char **env, double timeout);

/* Odds and ends ----------------------------------------------------------- */

double monotonic(void);
double wall_time(void);
/* TEXT into PATH through PATH.tmp (or TEMPORARY when given) and a rename. */
bool write_atomic(const char *path, const char *text, const char *temporary);
char *read_text(const char *path);
bool is_file(const char *path);
bool is_executable(const char *path);
/* PATH's program found in $PATH, or NULL. */
char *which(const char *program);
/* "Z:\\path\\with\\backslashes" for a Unix path. */
char *windows_path(const char *path);
/* The checkout this program belongs to: its directory's parent, from
 * /proc/self/exe (.local/bridge/NAME -> the checkout). */
const char *checkout_root(void);
/* Whether CONFIG, a shell's session.json or NAME-session.json by any path, has
 * its like in an install for all users (scripts/system-install.sh), what a new
 * user's one is made from: that file below checkout_root(), to be freed, or NULL. */
char *system_config(const char *config);
/* The checkout that the settings tool updates (w4w setup-tool finds the same one):
 * for an install for all users the one it was copied from, where that is this
 * user's; else checkout_root(). To be freed. */
char *settings_root(void);
/* Whether both files can be read and have the same bytes. */
bool same_contents(const char *a, const char *b);
/* ARGS as one Windows command line (Python's subprocess.list2cmdline). */
char *list2cmdline(char **args);
/* A NULL-terminated argv of the given strings (copied). */
char **strv_new(const char *first, ...) G_GNUC_NULL_TERMINATED;
void strv_append(char ***strv, const char *item);
void strv_extend(char ***strv, char *const *items);

#endif
