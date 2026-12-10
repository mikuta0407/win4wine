/* Check the session's user's password with PAM (lockpam.h). */
#include "lockpam.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* PAM, through dlopen (no headers needed) */
struct pam_message {
    int msg_style;
    const char *msg;
};
struct pam_response {
    char *resp;
    int resp_retcode;
};
struct pam_conv {
    int (*conv)(int, const struct pam_message **, struct pam_response **, void *);
    void *appdata_ptr;
};

/* What the conversation answers: the password, and the user's name where a module asks for it. */
typedef struct {
    const char *user, *password;
} Answers;

static int converse(int count, const struct pam_message **messages, struct pam_response **responses, void *data)
{
    const Answers *given = data;
    struct pam_response *answers = calloc(count, sizeof *answers);

    if (!answers)
        return 5; /* PAM_BUF_ERR */
    for (int i = 0; i < count; i++)
        if (messages[i]->msg_style == 1 || messages[i]->msg_style == 2) { /* PAM_PROMPT_ECHO_OFF, _ON */
            answers[i].resp = strdup(messages[i]->msg_style == 1 ? given->password : given->user);
            if (!answers[i].resp) {
                for (int k = 0; k < i; k++)
                    free(answers[k].resp);
                free(answers);
                return 19; /* PAM_CONV_ERR */
            }
        }
    *responses = answers;
    return 0;
}

/* PAM_FAIL_DELAY's function: no delay. */
static void no_delay(int status, unsigned int microseconds, void *data)
{
    (void)status;
    (void)microseconds;
    (void)data;
}

gboolean pam_check(const char *user, const char *password)
{
    return pam_check_delay(user, password, TRUE);
}

/* Whether PASSWORD is the user's. A wrong one takes about two seconds (pam_unix's delay) with DELAY. */
gboolean pam_check_delay(const char *user, const char *password, gboolean delay)
{
    static void *library;
    int (*start)(const char *, const char *, const struct pam_conv *, void **);
    int (*authenticate)(void *, int), (*account)(void *, int), (*end)(void *, int);
    Answers given = {user, password};
    struct pam_conv conversation = {converse, &given};
    void *handle = NULL;
    int status;

    if (!library && !(library = dlopen("libpam.so.0", RTLD_NOW))) {
        fputs("no libpam.so.0\n", stderr);
        return FALSE;
    }
    start = dlsym(library, "pam_start");
    authenticate = dlsym(library, "pam_authenticate");
    account = dlsym(library, "pam_acct_mgmt");
    end = dlsym(library, "pam_end");
    if (!start || !authenticate || !account || !end)
        return FALSE;
    if (start(LOCK_SERVICE, user, &conversation, &handle) != 0)
        return FALSE;
    if (!delay) {
        int (*set_item)(void *, int, const void *) = dlsym(library, "pam_set_item");
        if (set_item)
            set_item(handle, 10 /* PAM_FAIL_DELAY */, (const void *)no_delay);
    }
    status = authenticate(handle, 0);
    if (status == 0) {
        status = account(handle, 0);
        /* An expired password must still unlock: it cannot be changed here. */
        if (status == 12) /* PAM_NEW_AUTHTOK_REQD */
            status = 0;
    }
    end(handle, status);
    return status == 0;
}
