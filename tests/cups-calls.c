/*
 * cups-calls CMD [QUEUE [JOB]]: the CUPS requests Wine's winspool patches (wine/patches/printing) make,
 * made as Wine's Unix side makes them, over a connection of its own with a limit of 2 s (never
 * CUPS_HTTP_DEFAULT, which can wait for ever).
 *
 *   cups-calls dests                 the printers: name, default, state (3 idle, 4 printing, 5 paused)
 *   cups-calls jobs QUEUE            the active jobs of a queue
 *   cups-calls pause|resume|purge|default|delete QUEUE
 *   cups-calls hold|release|cancel QUEUE JOB
 *
 * The changes of a printer need the group lpadmin; it never asks for a password.
 *
 * Built in the Wine build image (wine/container-build.sh makes it, with libcups2-dev) and copied into
 * a bench container, from the checkout's top folder:
 *
 *   docker run --rm --network none -v "$PWD:/w" -w /w win4wine-wine-build:trixie \
 *       sh -c 'gcc -Wall -o .local/cups-calls tests/cups-calls.c -lcups && chown --reference=/w .local/cups-calls'
 *   docker cp .local/cups-calls NAME:/usr/local/bin/cups-calls
 *   docker exec -u tester NAME cups-calls dests
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/socket.h>
#include <cups/cups.h>

static const char *no_password(const char *prompt, http_t *http, const char *method, const char *resource, void *data)
{ fprintf(stderr, "password callback: refused\n"); return NULL; }

/* A connection of its own with a 2 s limit: never CUPS_HTTP_DEFAULT on the UI thread */
static int timed_out(http_t *http, void *data) { return 0; /* give up */ }
static http_t *http;

static int request(ipp_op_t op, const char *printer, int job, const char *path)
{
    char uri[1024];
    ipp_t *req = ippNewRequest(op), *resp;
    ipp_status_t st;
    httpAssembleURIf(HTTP_URI_CODING_ALL, uri, sizeof(uri), "ipp", NULL, "localhost", 0, "/printers/%s", printer);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_URI, "printer-uri", NULL, uri);
    if (job) ippAddInteger(req, IPP_TAG_OPERATION, IPP_TAG_INTEGER, "job-id", job);
    ippAddString(req, IPP_TAG_OPERATION, IPP_TAG_NAME, "requesting-user-name", NULL, cupsUser());
    resp = cupsDoRequest(http, req, path);
    ippDelete(resp);
    st = cupsLastError();
    printf("status 0x%04x %s (%s)\n", st, ippErrorString(st), cupsLastErrorString());
    httpClose(http);
    return st > IPP_STATUS_OK_CONFLICTING;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "", *a = argc > 2 ? argv[2] : NULL;
    int id = argc > 3 ? atoi(argv[3]) : 0;
    if (strcmp(cmd, "dests") && !a) { fprintf(stderr, "usage: cups-calls CMD [QUEUE [JOB]]\n"); return 2; }
    /* To CUPS, job 0 is the current job: never send what is not a number */
    if ((!strcmp(cmd, "hold") || !strcmp(cmd, "release") || !strcmp(cmd, "cancel")) && id < 1)
    { fprintf(stderr, "cups-calls: %s needs a job number\n", cmd); return 2; }
    cupsSetPasswordCB2(no_password, NULL);
    http = httpConnect2(cupsServer(), ippPort(), NULL, AF_UNSPEC, cupsEncryption(), 1, 2000, NULL);
    if (!http) { printf("no connection: 0x%04x %s\n", cupsLastError(), cupsLastErrorString()); return 1; }
    {   /* with a full backlog connect() gives EAGAIN, which libcups takes for success: its requests loop */
        struct sockaddr_storage peer;
        socklen_t len = sizeof(peer);
        if (getpeername(httpGetFd(http), (struct sockaddr *)&peer, &len))
        { printf("not connected: %s\n", strerror(errno)); httpClose(http); return 1; }
    }
    httpSetTimeout(http, 2.0, timed_out, NULL);
    if (!strcmp(cmd, "dests"))
    {
        cups_dest_t *d; cups_job_t *j; int i, n;
        /* one request first: cupsGetDests2 makes two, and reconnects when the first gets no answer */
        n = cupsGetJobs2(http, &j, NULL, 0, CUPS_WHICHJOBS_ACTIVE);
        if (n > 0) cupsFreeJobs(n, j);
        if (n < 0 && (cupsLastError() & 0xff00) == IPP_STATUS_ERROR_INTERNAL)
        { printf("no answer: 0x%04x\n", cupsLastError()); httpClose(http); return 1; }
        n = cupsGetDests2(http, &d);
        printf("%d dests, last error 0x%04x %s\n", n, cupsLastError(), cupsLastErrorString());
        for (i = 0; i < n; i++)
            printf("  %s default=%d state=%s accepting=%s reasons=%s type=%s\n", d[i].name, d[i].is_default,
                   cupsGetOption("printer-state", d[i].num_options, d[i].options),
                   cupsGetOption("printer-is-accepting-jobs", d[i].num_options, d[i].options),
                   cupsGetOption("printer-state-reasons", d[i].num_options, d[i].options),
                   cupsGetOption("printer-type", d[i].num_options, d[i].options));
        cupsFreeDests(n, d);
        httpClose(http);
        return 0;
    }
    if (!strcmp(cmd, "jobs"))
    {
        cups_job_t *j; int i, n = cupsGetJobs2(http, &j, a, 0, CUPS_WHICHJOBS_ACTIVE);
        printf("%d jobs, last error 0x%04x %s\n", n, cupsLastError(), cupsLastErrorString());
        for (i = 0; i < n; i++)
            printf("  id=%d dest=%s title=%s user=%s state=%d size=%dK prio=%d created=%ld\n", j[i].id, j[i].dest,
                   j[i].title, j[i].user, j[i].state, j[i].size, j[i].priority, (long)j[i].creation_time);
        if (n > 0) cupsFreeJobs(n, j);
        httpClose(http);
        return 0;
    }
    if (!strcmp(cmd, "pause")) return request(IPP_OP_PAUSE_PRINTER, a, 0, "/admin/");
    if (!strcmp(cmd, "resume")) return request(IPP_OP_RESUME_PRINTER, a, 0, "/admin/");
    if (!strcmp(cmd, "purge")) return request(IPP_OP_CANCEL_JOBS, a, 0, "/admin/");
    if (!strcmp(cmd, "default")) return request(IPP_OP_CUPS_SET_DEFAULT, a, 0, "/admin/");
    if (!strcmp(cmd, "delete")) return request(IPP_OP_CUPS_DELETE_PRINTER, a, 0, "/admin/");
    if (!strcmp(cmd, "hold")) return request(IPP_OP_HOLD_JOB, a, id, "/jobs");
    if (!strcmp(cmd, "release")) return request(IPP_OP_RELEASE_JOB, a, id, "/jobs");
    if (!strcmp(cmd, "cancel"))
    {
        printf("status 0x%04x", cupsCancelJob2(http, a, id, 0));
        printf(" %s\n", cupsLastErrorString());
        httpClose(http);
        return 0;
    }
    httpClose(http);
    return 2;
}
