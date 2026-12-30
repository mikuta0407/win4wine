/* In a session: the bridge tells the taskbar about new titles, and only about
 * them. Windows whose styles changed without being shown again get or lose
 * their button with the next title, as before. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <stdio.h>

#define MANY 24
static UINT shell_message;
static struct { UINT event; HWND hwnd; WCHAR title[64]; } seen[512];
static int seen_count, checks, failures;

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == shell_message && msg && seen_count < 512)
    {
        seen[seen_count].event = (UINT)wp & 0x7fff;
        seen[seen_count].hwnd = (HWND)lp;
        GetWindowTextW((HWND)lp, seen[seen_count++].title, 64);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(DWORD milliseconds)
{
    ULONGLONG until = GetTickCount64() + milliseconds;
    MSG msg;

    while (GetTickCount64() < until)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
}

static int count(UINT event, HWND hwnd)
{
    int i, n = 0;
    for (i = 0; i < seen_count; i++) if (seen[i].event == event && seen[i].hwnd == hwnd) n++;
    return n;
}

static void expect(int ok, const char *what)
{
    checks++;
    if (ok) return;
    failures++;
    printf("FAIL %s\n", what);
}

static HWND window(DWORD ex, DWORD style, int n)
{
    return CreateWindowExW(ex, L"Win4WineTaskTitles", L"first", style, 40 + n * 12, 40 + n * 10, 260, 90, 0, 0, 0, 0);
}

int wmain(void)
{
    WNDCLASSW cls = {.lpfnWndProc = proc, .lpszClassName = L"Win4WineTaskTitles"};
    HWND listener, many[MANY], tool, hidden, late;
    WCHAR title[64];
    int i, ok;

    RegisterClassW(&cls);
    listener = CreateWindowW(cls.lpszClassName, L"listener", 0, 0, 0, 1, 1, 0, 0, 0, 0);
    if (!RegisterShellHookWindow(listener)) return 2;
    shell_message = RegisterWindowMessageW(L"SHELLHOOK");
    /* the bridge looks for listeners every two seconds at most */
    pump(2300);
    for (i = 0; i < MANY; i++)
    {
        many[i] = window(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, i);
        pump(20);
    }
    tool = window(WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 3);
    hidden = window(0, WS_OVERLAPPEDWINDOW, 4);
    pump(2500);
    for (ok = 1, i = 0; i < MANY; i++)
    {
        int n = count(HSHELL_WINDOWCREATED, many[i]);
        if (n == 1) continue;
        printf("window %d was created %d times\n", i, n);
        ok = 0;
    }
    expect(ok, "each new window is a task once");
    expect(!count(HSHELL_WINDOWCREATED, tool) && !count(HSHELL_WINDOWCREATED, hidden), "no task for others");

    seen_count = 0;
    SetWindowTextW(many[0], L"second");
    pump(500);
    expect(count(HSHELL_REDRAW, many[0]) == 1, "a new title is told once");
    seen_count = 0;
    SetWindowTextW(many[0], L"second");
    SetWindowTextW(tool, L"second");
    SetWindowTextW(hidden, L"second");
    pump(500);
    /* other programs' windows may be reported at any time */
    for (ok = 1, i = 0; i < seen_count; i++)
    {
        if (seen[i].hwnd != many[0] && seen[i].hwnd != tool && seen[i].hwnd != hidden) continue;
        printf("event %u for window %p\n", seen[i].event, (void *)seen[i].hwnd);
        if (seen[i].event != HSHELL_WINDOWACTIVATED) ok = 0;
    }
    expect(ok, "nothing for the same title or for windows without a button");

    seen_count = 0;
    for (i = 0; i < MANY; i++)
    {
        swprintf(title, 64, L"many %d", i);
        SetWindowTextW(many[i], title);
    }
    pump(1000);
    for (ok = 1, i = 0; i < MANY; i++) ok &= count(HSHELL_REDRAW, many[i]) == 1;
    expect(ok, "many titles at once");

    seen_count = 0;
    for (i = 0; i < 200; i++)
    {
        swprintf(title, 64, L"fast %d", i);
        SetWindowTextW(many[i % 2], title);
        pump(3);
    }
    pump(500);
    for (ok = 0, i = 0; i < seen_count; i++)
        ok |= (seen[i].hwnd == many[0] && !wcscmp(seen[i].title, L"fast 198")) |
              (seen[i].hwnd == many[1] && !wcscmp(seen[i].title, L"fast 199")) << 1;
    expect(ok == 3, "the last of many titles is told");
    expect(!count(HSHELL_WINDOWCREATED, many[0]) && !count(HSHELL_WINDOWDESTROYED, many[0]), "the task stays");

    seen_count = 0;
    SetWindowLongW(tool, GWL_EXSTYLE, 0);
    SetWindowTextW(tool, L"now a task");
    SetWindowLongW(many[2], GWL_EXSTYLE, WS_EX_TOOLWINDOW);
    SetWindowTextW(many[2], L"no longer a task");
    pump(700);
    expect(count(HSHELL_WINDOWCREATED, tool) == 1, "a window that became a task");
    expect(count(HSHELL_WINDOWDESTROYED, many[2]) == 1, "a window that is no task any more");

    seen_count = 0;
    SetWindowTextW(many[3], L"renamed and gone");
    DestroyWindow(many[3]);
    late = window(0, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 5);
    SetWindowTextW(late, L"named at once");
    pump(700);
    expect(count(HSHELL_WINDOWDESTROYED, many[3]) == 1, "renamed and destroyed");
    expect(count(HSHELL_WINDOWCREATED, late) == 1, "created and renamed");
    DeregisterShellHookWindow(listener);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
