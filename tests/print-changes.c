/*
 * print-changes CMD ARGS: the calls XP makes to change a printer or a job, one at a time
 * (Wine patch winspool-cups-changes).  It changes things, so use it only on queues made for the test.
 *
 *   print-changes pause|resume|purge QUEUE      SetPrinterW, level 0, PRINTER_CONTROL_*
 *   print-changes job CMD QUEUE NUMBER          SetJobW on CUPS's job NUMBER (as CUPS says it, the program
 *                                               adds 0x40000000; NUMBER 0 is allowed, to see that it fails
 *                                               and cancels nothing); CMD is pause, resume, cancel,
 *                                               restart or delete (JOB_CONTROL_*)
 *   print-changes default NAME                  SetDefaultPrinterW
 *   print-changes delete NAME                   OpenPrinterW and DeletePrinter
 *   print-changes open NAME                     OpenPrinterW and ClosePrinter ("\\COMPUTER\QUEUE" works too)
 *
 * It prints "ok" or "error N" (the Windows error), and exits with 0 only for "ok".  It also builds for a
 * real XP, where the same commands work on a printer made for the test.  Build as the other probes
 * (tests/build.sh, .claude/skills/bench/SKILL.md): print-changes-test.exe.
 */
#include <windows.h>
#include <winspool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CUPS_BIT 0x40000000

static int done(BOOL ok)
{
    if (ok) puts("ok");
    else printf("error %lu\n", GetLastError());
    return !ok;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    const char *name;
    HANDLE h;
    BOOL ok;

    if (!strcmp(cmd, "default") && argc == 3) return done(SetDefaultPrinterA(argv[2]));

    if (!strcmp(cmd, "job") && argc == 5)
    {
        static const struct { const char *name; DWORD code; } codes[] =
        {
            { "pause", JOB_CONTROL_PAUSE }, { "resume", JOB_CONTROL_RESUME }, { "cancel", JOB_CONTROL_CANCEL },
            { "restart", JOB_CONTROL_RESTART }, { "delete", JOB_CONTROL_DELETE },
        };
        DWORD code = 0xffff, i;

        for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++)
            if (!strcmp(argv[2], codes[i].name)) code = codes[i].code;
        if (code == 0xffff) { fprintf(stderr, "unknown job command %s\n", argv[2]); return 2; }
        if (!OpenPrinterA(argv[3], &h, NULL)) return done(FALSE);
        ok = SetJobW(h, CUPS_BIT | (DWORD)atoi(argv[4]), 0, NULL, code);
        if (!ok) { DWORD e = GetLastError(); ClosePrinter(h); SetLastError(e); }
        else ClosePrinter(h);
        return done(ok);
    }

    name = argc == 3 ? argv[2] : NULL;
    if (name && (!strcmp(cmd, "pause") || !strcmp(cmd, "resume") || !strcmp(cmd, "purge")))
    {
        DWORD code = !strcmp(cmd, "pause") ? PRINTER_CONTROL_PAUSE :
                     !strcmp(cmd, "resume") ? PRINTER_CONTROL_RESUME : PRINTER_CONTROL_PURGE;
        if (!OpenPrinterA((char *)name, &h, NULL)) return done(FALSE);
        ok = SetPrinterW(h, 0, NULL, code);
        if (!ok) { DWORD e = GetLastError(); ClosePrinter(h); SetLastError(e); }
        else ClosePrinter(h);
        return done(ok);
    }
    if (name && !strcmp(cmd, "open"))
    {
        ok = OpenPrinterA((char *)name, &h, NULL);
        if (ok) ClosePrinter(h);
        return done(ok);
    }
    if (name && !strcmp(cmd, "delete"))
    {
        if (!OpenPrinterA((char *)name, &h, NULL)) return done(FALSE);
        ok = DeletePrinter(h);
        if (!ok) { DWORD e = GetLastError(); ClosePrinter(h); SetLastError(e); }
        else ClosePrinter(h);
        return done(ok);
    }
    fprintf(stderr, "usage: print-changes pause|resume|purge|open|delete|default NAME, or job CMD QUEUE NUMBER\n");
    return 2;
}
