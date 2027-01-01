/* Windows of several kinds, to look at their frames: one with a menu bar and a
 * scroll bar (inactive), a long title, and a message box (active). */
#include <windows.h>
static DWORD WINAPI box(void *arg)
{
    Sleep(2000);
    MessageBoxW(NULL, L"A message box", L"Message", MB_OKCANCEL | MB_ICONINFORMATION);
    return 0;
}
int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmdline, int show)
{
    WNDCLASSW cls = {0};
    HMENU menu = CreateMenu(), popup = CreatePopupMenu();
    HWND window;
    MSG msg;

    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"framekinds";
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    RegisterClassW(&cls);
    AppendMenuW(popup, MF_STRING, 1, L"Open");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)popup, L"File");
    AppendMenuW(menu, MF_STRING, 2, L"Edit");
    window = CreateWindowW(cls.lpszClassName, L"A window with a menu and a rather long title that does not fit",
                           WS_OVERLAPPEDWINDOW | WS_VSCROLL, 40, 40, 420, 240, 0, menu, 0, 0);
    ShowWindow(window, SW_SHOW);
    CreateThread(NULL, 0, box, NULL, 0, NULL);
    SetTimer(window, 1, 60000, NULL);
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_TIMER) break;
        DispatchMessageW(&msg);
    }
    return 0;
}
