/*
 * print-jobs QUEUE [COUNT]: what winspool says about a CUPS queue's jobs (Wine patch winspool-cups-jobs).
 *
 * EnumJobsW and EnumJobsA at levels 1 and 2 with no buffer, with the size they ask for and with one
 * byte less; a wrong level; FirstJob and NoJobs; GetJobW and GetJobA for every job; a job that is
 * not there; and SetJobW with Restart, which CUPS cannot do (the other commands: print-changes).  Prints PASS or FAIL for each, and
 * exits with 0 only if all pass.  COUNT, if given, is the number of jobs the queue must have.
 *
 * It also runs on a real XP for any printer (EnumJobs's sizes and levels), except the job numbers,
 * which it only checks for CUPS's bit with -c.  Build for both sizes (tests/build.sh, and see
 * .claude/skills/bench/SKILL.md): print-jobs-test.exe.
 */
#include <windows.h>
#include <winspool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CUPS_BIT 0x40000000

static int failures;

static void check(int ok, const char *what, ...)
{
    char text[256];
    va_list args;

    va_start(args, what);
    vsnprintf(text, sizeof(text), what, args);
    va_end(args);
    printf("%s: %s\n", ok ? "PASS" : "FAIL", text);
    if (!ok) failures++;
}

static int inside(const void *buf, DWORD size, const void *ptr)
{
    return ptr && (const BYTE *)ptr >= (const BYTE *)buf && (const BYTE *)ptr < (const BYTE *)buf + size;
}

/* every call as the plan has it: needed, then the size, then one byte less */
static void enum_level(HANDLE h, const char *queue, DWORD level, BOOL ansi, DWORD expected)
{
    BOOL (WINAPI *call)(HANDLE, DWORD, DWORD, DWORD, LPBYTE, DWORD, LPDWORD, LPDWORD) =
        ansi ? EnumJobsA : EnumJobsW;
    const char *name = ansi ? "EnumJobsA" : "EnumJobsW";
    DWORD needed = 0xdead, returned = 0xdead, error, i;
    BYTE *buf;
    BOOL ret;

    SetLastError(0);
    ret = call(h, 0, 0xffffffff, level, NULL, 0, &needed, &returned);
    error = GetLastError();
    if (expected == 0)
    {
        check(ret && needed == 0 && returned == 0, "%s level %lu, no jobs: success, 0 bytes (ret %d, needed %lu, returned %lu, error %lu)",
              name, level, ret, needed, returned, error);
        return;
    }
    check(!ret && error == ERROR_INSUFFICIENT_BUFFER && needed > 0 && returned == 0,
          "%s level %lu with no buffer: ERROR_INSUFFICIENT_BUFFER and the size (ret %d, error %lu, needed %lu, returned %lu)",
          name, level, ret, error, needed, returned);
    if (ret || needed == 0 || needed == 0xdead) return;

    buf = malloc(needed);
    memset(buf, 0xcc, needed);
    returned = 0xdead;
    ret = call(h, 0, 0xffffffff, level, buf, needed, &needed, &returned);
    check(ret && returned == expected, "%s level %lu with the size: %lu jobs (ret %d, error %lu, returned %lu)",
          name, level, expected, ret, GetLastError(), returned);
    if (ret && returned == expected)
    {
        for (i = 0; i < returned; i++)
        {
            /* the first five members are the same in both levels, and the strings are the same size
             * in W and A: only their characters differ */
            JOB_INFO_1A *job1 = (JOB_INFO_1A *)(buf + i * sizeof(JOB_INFO_1A));
            JOB_INFO_2A *job2 = (JOB_INFO_2A *)(buf + i * sizeof(JOB_INFO_2A));
            DWORD id = level == 1 ? job1->JobId : job2->JobId;
            DWORD position = level == 1 ? job1->Position : job2->Position;
            DWORD size = level == 1 ? 0 : job2->Size;
            const char *printer = level == 1 ? job1->pPrinterName : job2->pPrinterName;
            const char *user = level == 1 ? job1->pUserName : job2->pUserName;
            const char *doc = level == 1 ? job1->pDocument : job2->pDocument;

            /* the same layout in W and A: the strings are at the same places, the characters differ */
            check((id & CUPS_BIT) && position == i + 1, "%s level %lu job %lu: number %#lx has CUPS's bit, position %lu",
                  name, level, i, id, position);
            check(inside(buf, needed, printer) && inside(buf, needed, user) && inside(buf, needed, doc),
                  "%s level %lu job %lu: the strings are in the buffer", name, level, i);
            if (ansi) check(printer && !strcmp(printer, queue), "%s level %lu job %lu: queue %s", name, level, i, printer);
            else
            {
                char narrow[128] = "";
                WideCharToMultiByte(CP_ACP, 0, (const WCHAR *)printer, -1, narrow, sizeof(narrow), NULL, NULL);
                check(!strcmp(narrow, queue), "%s level %lu job %lu: queue %s", name, level, i, narrow);
            }
            if (ansi) printf("      job %#lx '%s' of '%s', %lu bytes\n", id, doc, user, size);
        }
        /* FirstJob and NoJobs */
        returned = 0xdead;
        ret = call(h, 1, 1, level, buf, needed, &needed, &returned);
        check(expected < 2 ? (ret && returned == 0) : (ret && returned == 1),
              "%s level %lu, FirstJob 1 and NoJobs 1: %d job(s) (ret %d, returned %lu, error %lu)", name, level,
              expected < 2 ? 0 : 1, ret, returned, GetLastError());
        ret = call(h, expected, 0xffffffff, level, buf, needed, &needed, &returned);
        check(ret && returned == 0 && needed == 0, "%s level %lu, FirstJob past the end: 0 jobs (ret %d, returned %lu, needed %lu)",
              name, level, ret, returned, needed);
    }
    free(buf);

    /* one byte less */
    ret = call(h, 0, 0xffffffff, level, NULL, 0, &needed, &returned);
    buf = malloc(needed);
    SetLastError(0);
    returned = 0xdead;
    ret = call(h, 0, 0xffffffff, level, buf, needed - 1, &needed, &returned);
    error = GetLastError();
    check(!ret && error == ERROR_INSUFFICIENT_BUFFER && returned == 0,
          "%s level %lu with one byte less: fails (ret %d, error %lu, returned %lu)", name, level, ret, error, returned);
    free(buf);
}

static void get_jobs(HANDLE h, const char *queue)
{
    DWORD needed = 0, returned = 0, level, i;
    JOB_INFO_2W *jobs;
    BYTE *buf;
    BOOL ret;

    (void)queue;
    EnumJobsW(h, 0, 0xffffffff, 2, NULL, 0, &needed, &returned);
    if (!needed) return;
    buf = malloc(needed);
    ret = EnumJobsW(h, 0, 0xffffffff, 2, buf, needed, &needed, &returned);
    if (!ret) { check(0, "GetJobW: the list could not be read"); free(buf); return; }
    jobs = (JOB_INFO_2W *)buf;

    for (i = 0; i < returned; i++)
    {
        for (level = 1; level <= 2; level++)
        {
            DWORD need = 0, size;
            BYTE *one;
            JOB_INFO_2W *info;

            SetLastError(0);
            ret = GetJobW(h, jobs[i].JobId, level, NULL, 0, &need);
            check(!ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER && need > 0,
                  "GetJobW %#lx level %lu with no buffer: the size (ret %d, error %lu, need %lu)", jobs[i].JobId, level,
                  ret, GetLastError(), need);
            size = need;
            one = malloc(size + 1);
            memset(one, 0xcc, size + 1);
            info = (JOB_INFO_2W *)one;
            ret = GetJobW(h, jobs[i].JobId, level, one, size, &need);
            check(ret && info->JobId == jobs[i].JobId && !wcscmp(info->pDocument, jobs[i].pDocument) &&
                  info->Position >= 1 && one[size] == 0xcc,
                  "GetJobW %#lx level %lu: the same job as the list (ret %d, error %lu)", jobs[i].JobId, level, ret,
                  GetLastError());
            ret = GetJobA(h, jobs[i].JobId, level, one, size, &need);
            check(ret && ((JOB_INFO_2A *)one)->JobId == jobs[i].JobId, "GetJobA %#lx level %lu (ret %d, error %lu)",
                  jobs[i].JobId, level, ret, GetLastError());
            free(one);
        }
        SetLastError(0);
        ret = SetJobW(h, jobs[i].JobId, 0, NULL, JOB_CONTROL_RESTART);
        check(!ret && GetLastError() == ERROR_NOT_SUPPORTED, "SetJobW %#lx, restart, is refused with ERROR_NOT_SUPPORTED (ret %d, error %lu)",
              jobs[i].JobId, ret, GetLastError());
    }
    free(buf);
}

int main(int argc, char **argv)
{
    const char *queue = argc > 1 ? argv[1] : "Laser";
    int expected = argc > 2 ? atoi(argv[2]) : -1;
    DWORD needed = 0, returned = 0, level, count;
    BYTE *buf = NULL;
    HANDLE h = NULL;
    BOOL ret;

    if (!OpenPrinterA((char *)queue, &h, NULL))
    {
        printf("FAIL: OpenPrinterA(%s): error %lu\n", queue, GetLastError());
        return 1;
    }

    /* how many there are, as the level 1 list says */
    ret = EnumJobsW(h, 0, 0xffffffff, 1, NULL, 0, &needed, &returned);
    count = 0;
    if (needed)
    {
        buf = malloc(needed);
        ret = EnumJobsW(h, 0, 0xffffffff, 1, buf, needed, &needed, &returned);
        count = ret ? returned : 0;
    }
    free(buf);
    printf("%s has %lu job(s)\n", queue, count);
    if (expected >= 0) check((int)count == expected, "the queue has the %d job(s) it should (%lu)", expected, count);

    for (level = 1; level <= 2; level++)
    {
        enum_level(h, queue, level, FALSE, count);
        enum_level(h, queue, level, TRUE, count);
    }

    SetLastError(0);
    needed = returned = 0xdead;
    ret = EnumJobsW(h, 0, 0xffffffff, 9, NULL, 0, &needed, &returned);
    check(!ret && GetLastError() == ERROR_INVALID_LEVEL, "EnumJobsW level 9: ERROR_INVALID_LEVEL (ret %d, error %lu)", ret, GetLastError());
    SetLastError(0);
    ret = EnumJobsA(h, 0, 0xffffffff, 9, NULL, 0, &needed, &returned);
    check(!ret && GetLastError() == ERROR_INVALID_LEVEL, "EnumJobsA level 9: ERROR_INVALID_LEVEL (ret %d, error %lu)", ret, GetLastError());
    SetLastError(0);
    ret = EnumJobsW((HANDLE)0x7777, 0, 0xffffffff, 1, NULL, 0, &needed, &returned);
    check(!ret && GetLastError() == ERROR_INVALID_HANDLE, "EnumJobsW with a wrong handle: ERROR_INVALID_HANDLE (ret %d, error %lu)", ret, GetLastError());

    get_jobs(h, queue);

    /* a number that is not a job */
    {
        BYTE tiny[512];
        SetLastError(0);
        ret = GetJobW(h, CUPS_BIT | 0xfffff, 2, tiny, sizeof(tiny), &needed);
        check(!ret && GetLastError() == ERROR_INVALID_PARAMETER, "GetJobW of a job that is not there: ERROR_INVALID_PARAMETER (ret %d, error %lu)",
              ret, GetLastError());
    }

    ClosePrinter(h);
    printf(failures ? "FAIL: %d check(s) failed\n" : "PASS: all checks\n", failures);
    return failures != 0;
}
