/*
 * A child window from another process, as a screen saver's preview in
 * Windows 7's Screen Saver Settings (scrnsave.scr /p HWND): what it painted
 * shows on the screen, and stays there when its parent, which has
 * WS_CLIPCHILDREN, paints again.
 *
 * The child (this program run with "child HWND") is green and paints only on
 * WM_PAINT; the parent is grey. The screen is read in the middle of the
 * child after the child painted, after the parent repainted
 * (InvalidateRect, RedrawWindow) and after the parent drew through GetDC.
 * Measured on the reference Windows 7 and on real XP: green each time. Run it in
 * a Windows 7 or XP session (win32u-win7-other-process-children). PASS/FAIL.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GREEN RGB(0, 255, 0)
#define GREY  RGB(128, 128, 128)

static void pump(DWORD ms)
{
    MSG msg;
    DWORD end = GetTickCount() + ms;

    while ((int)(end - GetTickCount()) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

static COLORREF sample(HWND child)
{
    RECT r;
    HDC dc = GetDC(NULL);
    COLORREF c;

    GetWindowRect(child, &r);
    c = GetPixel(dc, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    ReleaseDC(NULL, dc);
    return c;
}

static int check(const char *stage, HWND child)
{
    COLORREF c = sample(child);

    printf("%s: %06lx %s\n", stage, (unsigned long)c, c == GREEN ? "ok" : "FAIL");
    return c != GREEN;
}

int main(int argc, char **argv)
{
    WNDCLASSW wc = {0};
    char cmd[MAX_PATH + 64], self[MAX_PATH];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HWND parent, child;
    int failures = 0;

    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);

    if (argc > 2 && !strcmp(argv[1], "child"))
    {
        wc.hbrBackground = CreateSolidBrush(GREEN);
        wc.lpszClassName = L"foreign_child";
        RegisterClassW(&wc);
        CreateWindowExW(0, L"foreign_child", L"", WS_CHILD | WS_VISIBLE, 20, 20, 100, 80,
                        (HWND)(ULONG_PTR)strtoull(argv[2], NULL, 0), NULL, wc.hInstance, NULL);
        pump(20000);
        return 0;
    }

    wc.hbrBackground = CreateSolidBrush(GREY);
    wc.lpszClassName = L"foreign_parent";
    RegisterClassW(&wc);
    parent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"foreign_parent", L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
                             100, 100, 200, 150, NULL, NULL, wc.hInstance, NULL);
    pump(500);

    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    GetModuleFileNameA(NULL, self, MAX_PATH);
    sprintf(cmd, "\"%s\" child %llu", self, (unsigned long long)(ULONG_PTR)parent);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        printf("FAIL: CreateProcess %lu\n", GetLastError());
        return 1;
    }
    pump(2000);
    if (!(child = FindWindowExW(parent, NULL, L"foreign_child", NULL)))
    {
        printf("FAIL: no child window\n");
        TerminateProcess(pi.hProcess, 0);
        return 1;
    }

    failures += check("child painted", child);

    InvalidateRect(parent, NULL, TRUE);
    pump(1500);
    failures += check("parent invalidated", child);

    RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    pump(1500);
    failures += check("parent redrawn", child);

    {
        HDC dc = GetDC(parent);
        RECT r = {0, 0, 200, 150};
        HBRUSH brush = CreateSolidBrush(GREY);

        FillRect(dc, &r, brush);
        ReleaseDC(parent, dc);
        DeleteObject(brush);
    }
    pump(1500);
    failures += check("parent drew through GetDC", child);

    TerminateProcess(pi.hProcess, 0);
    DestroyWindow(parent);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
