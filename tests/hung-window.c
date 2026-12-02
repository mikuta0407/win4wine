/* A window whose thread stops answering, to see what a hung program does to
 * the rest of the session (the taskbar, the desktop, Alt+Tab, moving it).
 *
 *   hung-window-test.exe MODE [SECONDS] [TITLE]
 *
 * MODE says when it stops taking messages:
 *   start   two seconds after it opens
 *   click   at a left click in its client area, with the mouse captured
 *   key     at a key
 *   move    while its title bar is dragged (in Wine's move loop)
 *   menu    while its menu is open
 *   close   when it is asked to close
 *   busy    as start, but computing instead of sleeping
 *   dialog  as start, with a modal dialog over a second window
 * SECONDS is how long it hangs (0, the default: for good). Afterwards it
 * answers again, and its window says so. Each step is printed.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static const WCHAR *mode = L"start";
static unsigned seconds;
static WCHAR text[128] = L"Ready.";
static int hung;

static void hang(HWND window, const char *where)
{
    DWORD start = GetTickCount();
    if (hung) return;
    hung = 1;
    printf("%lu: %p hangs (%s)\n", GetTickCount(), (void *)window, where);
    fflush(stdout);
    while (!seconds || GetTickCount() - start < seconds * 1000)
        if (wcscmp(mode, L"busy")) Sleep(50);
    printf("%lu: %p answers again\n", GetTickCount(), (void *)window);
    fflush(stdout);
    wcscpy(text, L"Ready again.");
    InvalidateRect(window, NULL, TRUE);
}

static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_TIMER:
        KillTimer(window, 1);
        hang(window, "timer");
        return 0;
    case WM_LBUTTONDOWN:
        if (wcscmp(mode, L"click")) break;
        SetCapture(window);
        hang(window, "click");
        ReleaseCapture();
        return 0;
    case WM_KEYDOWN:
        if (!wcscmp(mode, L"key")) hang(window, "key");
        break;
    case WM_MOVING:
        if (!wcscmp(mode, L"move")) hang(window, "move");
        break;
    case WM_ENTERIDLE:
        if (!wcscmp(mode, L"menu")) hang(window, "menu");
        break;
    case WM_CLOSE:
        if (!wcscmp(mode, L"close")) hang(window, "close");
        break;
    case WM_MOVE:
    case WM_SIZE:
        printf("%lu: %p %s %d,%d\n", GetTickCount(), (void *)window, msg == WM_MOVE ? "moved to" : "is now",
               (short)LOWORD(lp), (short)HIWORD(lp));
        fflush(stdout);
        break;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        RECT rect;
        HDC dc = BeginPaint(window, &ps);
        GetClientRect(window, &rect);
        DrawTextW(dc, text, -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

int wmain(int argc, WCHAR **argv)
{
    const WCHAR *title = argc > 3 ? argv[3] : L"Hung window test";
    WNDCLASSW cls = {0};
    HMENU menu = CreateMenu(), file = CreatePopupMenu();
    HWND window, dialog = NULL;
    MSG msg;

    if (argc > 1) mode = argv[1];
    if (argc > 2) seconds = wcstoul(argv[2], NULL, 10);
    cls.lpfnWndProc = proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_WARNING);
    cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = L"HungWindowTest";
    RegisterClassW(&cls);
    AppendMenuW(file, MF_STRING, 1, L"&Nothing");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)file, L"&File");
    window = CreateWindowExW(0, cls.lpszClassName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             200, 120, 360, 220, NULL, menu, cls.hInstance, NULL);
    if (!wcscmp(mode, L"dialog"))
    {
        dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, cls.lpszClassName, L"Its dialog",
                                 WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 260, 200, 260, 120,
                                 window, NULL, cls.hInstance, NULL);
        EnableWindow(window, FALSE);
    }
    if (!wcscmp(mode, L"start") || !wcscmp(mode, L"busy") || dialog) SetTimer(window, 1, 2000, NULL);
    printf("%lu: %p \"%ls\" open, process %lu\n", GetTickCount(), (void *)window, title, GetCurrentProcessId());
    fflush(stdout);
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
