/* An ordinary window with a title, to look at its frame. argv: seconds */
#include <windows.h>
#include <stdlib.h>
int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdline, int show)
{
    WNDCLASSW cls = {0};
    HWND window;
    MSG msg;

    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"framewindow";
    cls.hbrBackground = GetStockObject(GRAY_BRUSH);
    cls.hIcon = LoadIconW(NULL, (const WCHAR *)IDI_APPLICATION);
    cls.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    RegisterClassW(&cls);
    window = CreateWindowW(cls.lpszClassName, L"Window title", WS_OVERLAPPEDWINDOW, 200, 150, 400, 200, 0, 0, 0, 0);
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetTimer(window, 1, (atoi(cmdline) ? atoi(cmdline) : 60) * 1000, NULL);
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_TIMER) break;
        DispatchMessageW(&msg);
    }
    return 0;
}
