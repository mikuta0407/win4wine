/* Tell the session's Windows programs that the system is going down, so that
 * they save what they hold: WM_QUERYENDSESSION and WM_ENDSESSION, as Windows
 * sends them.
 *
 * session/logind-watch.c runs this when Linux shuts down or restarts by other
 * means than the shell (the power button, "reboot", an update), which waits for
 * nobody: systemd would end Wine's processes at once. At the shell's own "Shut
 * down" wineboot asks the programs, one after the other, and each may refuse
 * (Wine patch user32-wineboot-external-ask-before-session-end). Here all are
 * told at the same time, and a question that one of them asks holds up only
 * that one. No program is ended: the system does that next.
 *
 * ENDSESSION_CRITICAL says that a refusal does not count, by the public
 * documentation of both messages.
 *
 * bridge-wm/build.sh builds it into .local/bridge/end-programs.exe. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <wchar.h>

#ifndef ENDSESSION_CRITICAL
#define ENDSESSION_CRITICAL 0x40000000
#endif

/* What a program gets for each of the two messages; logind-watch waits for both and the start. */
#define ANSWER_MS 1500
/* For the program in front to notice that it no longer is. */
#define LEAVE_MS 200
#define PROGRAMS MAXIMUM_WAIT_OBJECTS
#define WINDOWS 512

struct window { HWND hwnd; DWORD pid; };
static struct window windows[WINDOWS];
static int count;

static BOOL CALLBACK found(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if (count == WINDOWS)
        return FALSE;
    windows[count].hwnd = hwnd;
    GetWindowThreadProcessId(hwnd, &windows[count++].pid);
    return TRUE;
}

static int by_process(const void *a, const void *b)
{
    DWORD first = ((const struct window *)a)->pid, second = ((const struct window *)b)->pid;
    return (first > second) - (first < second);
}

/* The desktop, the shell and the session's own programs: the supervisor would start them again. */
static BOOL is_session(const struct window *w, int n)
{
    HWND session[] = { GetDesktopWindow(), GetShellWindow(), FindWindowW(L"Shell_TrayWnd", NULL) };
    WCHAR name[64];

    for (int i = 0; i < 3; i++) {
        DWORD pid = 0;
        GetWindowThreadProcessId(session[i], &pid);
        if (pid == w->pid)
            return TRUE;
    }
    for (int i = 0; i < n; i++)
        if (GetClassNameW(w[i].hwnd, name, 64) && (!wcsncmp(name, L"Win4Wine", 8) || !wcscmp(name, L"XPTrayHelper")))
            return TRUE;
    return w->pid == GetCurrentProcessId();
}

/* MESSAGE to all windows of the program W; whether all answered in time. */
static BOOL tell(const struct window *w, UINT message, WPARAM ending)
{
    DWORD start = GetTickCount(), pid = w->pid;
    DWORD_PTR answer;

    for (; w < windows + count && w->pid == pid; w++) {
        DWORD gone = GetTickCount() - start;
        if (gone >= ANSWER_MS)
            return FALSE;
        if (!SendMessageTimeoutW(w->hwnd, message, ending, ENDSESSION_CRITICAL, SMTO_ABORTIFHUNG, ANSWER_MS - gone,
                                 &answer) && IsWindow(w->hwnd))
            return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI end_program(void *first)
{
    if (tell(first, WM_QUERYENDSESSION, 0))
        tell(first, WM_ENDSESSION, TRUE);
    return 0;
}

int wmain(void)
{
    HANDLE threads[PROGRAMS];
    int programs = 0;

    /* Windows 7's Sticky Notes takes what is typed into its data when its note
     * is no longer active, and writes only that at WM_ENDSESSION. */
    SetForegroundWindow(GetDesktopWindow());
    Sleep(LEAVE_MS);
    EnumWindows(found, 0);
    qsort(windows, count, sizeof(*windows), by_process);
    for (int i = 0, n; i < count && programs < PROGRAMS; i += n) {
        for (n = 1; i + n < count && windows[i + n].pid == windows[i].pid; n++)
            ;
        if (!is_session(windows + i, n) && (threads[programs] = CreateThread(NULL, 0, end_program, windows + i, 0, NULL)))
            programs++;
    }
    if (programs)
        WaitForMultipleObjects(programs, threads, TRUE, 2 * ANSWER_MS);
    return 0;
}
