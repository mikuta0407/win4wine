/* What GetForegroundWindow gives while a button is held on a window that
 * answers WM_MOUSEACTIVATE with MA_NOACTIVATE, with another program in front.
 * On the window's right half the press also takes the mouse capture.
 *
 *   noactivate-click.exe OUT SECONDS
 *
 * Click each half; OUT gets one line for each step. */
#include <windows.h>
#include <stdio.h>

static FILE *out;
static BOOL captured;

static void step(const char *what)
{
    GUITHREADINFO info = {sizeof(info)};
    GetGUIThreadInfo(0, &info);
    fprintf(out, "%-22s foreground %p active %p foreground thread's active %p focus %p\n",
            what, GetForegroundWindow(), GetActiveWindow(), info.hwndActive, info.hwndFocus);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_MOUSEACTIVATE:
        step("WM_MOUSEACTIVATE");
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
        captured = LOWORD(lp) >= 100;
        step(captured ? "down, right" : "down, left");
        if (captured) { SetCapture(hwnd); step("after SetCapture"); }
        SetTimer(hwnd, 1, 40, NULL);
        return 0;
    case WM_TIMER:
        KillTimer(hwnd, 1);
        step("held");
        return 0;
    case WM_LBUTTONUP:
        step("up");
        if (captured) { ReleaseCapture(); step("after ReleaseCapture"); }
        SetTimer(hwnd, 2, 200, NULL);
        return 0;
    case WM_ACTIVATE:
        fprintf(out, "WM_ACTIVATE %lx\n", (unsigned long)wp);
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSW cls = {0};
    char name[MAX_PATH];
    int seconds = 10;
    DWORD start = GetTickCount();
    HWND hwnd;

    if (sscanf(cmd, "%259s %d", name, &seconds) < 1 || !(out = fopen(name, "w"))) return 1;
    cls.lpfnWndProc = proc;
    cls.lpszClassName = L"noactivate-click";
    cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_HIGHLIGHT + 1);
    RegisterClassW(&cls);
    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP,
                           780, 300, 200, 100, NULL, NULL, instance, NULL);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    fprintf(out, "window %p\n", hwnd);
    while (GetTickCount() - start < seconds * 1000u)
    {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_TIMER && msg.wParam == 2) { KillTimer(hwnd, 2); step("200 ms later"); }
            else DispatchMessageW(&msg);
        }
        Sleep(1);
    }
    fclose(out);
    return 0;
}
