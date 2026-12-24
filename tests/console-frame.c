/* console-frame.c: the console window's frame.
 *
 * XP draws a console's frame, caption buttons and scroll bars in the classic
 * look also under Luna, and no other window's; Windows 7 and the rest draw
 * them as other windows'. The text has a sunken edge around it and is light
 * grey on black in all of them.
 *
 * Usage: start console-frame.exe SHELL RESULT.txt, SHELL one of xp, win7,
 * win2k, reactos (it needs a console window of its own). A visual style must
 * be on in xp and win7. The exit code is the number of failures.
 */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static FILE *result;
static int failures;

static void check(BOOL good, const char *what)
{
    fprintf(result, "%s: %s\n", good ? "ok" : "FAILED", what);
    if (!good) failures++;
}

static void pump(DWORD time)
{
    DWORD end = GetTickCount() + time;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
}

/* Whether the window is shown with the classic look's sizing frame: its
 * outer left edge is a 3D light line and a highlight line. */
static BOOL classic_frame(HWND hwnd)
{
    RECT rect;
    HDC dc;
    COLORREF outer, inner;

    GetWindowRect(hwnd, &rect);
    dc = GetDC(0);
    outer = GetPixel(dc, rect.left, (rect.top + rect.bottom) / 2);
    inner = GetPixel(dc, rect.left + 1, (rect.top + rect.bottom) / 2);
    ReleaseDC(0, dc);
    fprintf(result, "edge %06lx %06lx\n", outer, inner);
    return outer == GetSysColor(COLOR_3DLIGHT) && inner == GetSysColor(COLOR_3DHILIGHT);
}

/* The theme gives a captioned window rounded top corners by a region. */
static BOOL rounded(HWND hwnd)
{
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    int type = GetWindowRgn(hwnd, region);

    DeleteObject(region);
    return type != ERROR;
}

int wmain(int argc, WCHAR **argv)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    BOOL xp, themed;
    HWND console, other;
    RECT client;


    if (argc != 3 || !(result = _wfopen(argv[2], L"w"))) return 100;
    xp = !wcscmp(argv[1], L"xp");
    themed = xp || !wcscmp(argv[1], L"win7");

    console = GetConsoleWindow();
    check(console && IsWindowVisible(console), "a console window");
    if (!console) return 101;
    SetForegroundWindow(console);
    pump(1000);

    check(GetWindowLongW(console, GWL_EXSTYLE) & WS_EX_CLIENTEDGE, "sunken edge around the text");
    GetClientRect(console, &client);

    check(client.right > 0 && client.right % 8 == 0, "the client area is whole cells");
    check(GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info) && info.wAttributes == 7,
          "light grey on black");
    check(rounded(console) == (themed && !xp), "corners of the console");
    check(classic_frame(console) == (xp || !themed), "frame of the console");

    if (xp)
    {
        SendMessageW(console, WM_NCACTIVATE, FALSE, 0);
        pump(200);
        check(classic_frame(console), "frame of the inactive console");
        SendMessageW(console, WM_NCACTIVATE, TRUE, 0);
        ShowWindow(console, SW_MAXIMIZE);
        pump(700);
        check(!rounded(console), "corners of the maximized console");
        ShowWindow(console, SW_RESTORE);
        pump(700);
        check(classic_frame(console), "frame of the restored console");
        check(!rounded(console), "corners of the restored console");
    }

    /* Other windows keep the visual style's frame. */
    other = CreateWindowW(L"Static", L"other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 300, 300, 200, 0, 0, 0, 0);
    SetWindowPos(other, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    pump(1000);
    check(rounded(other) == themed, "corners of another window");
    check(classic_frame(other) == !themed, "frame of another window");
    DestroyWindow(other);

    fprintf(result, "failures: %d\n", failures);
    fclose(result);
    return failures;
}
