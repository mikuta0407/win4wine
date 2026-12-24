/* console-frame.c: the console window's frame.
 *
 * XP draws a console's frame, caption buttons and scroll bars in the classic
 * look also under Luna, and no other window's; Windows 7 and the rest draw
 * them as other windows'. The text has a sunken edge around it and is light
 * grey on black in all of them. The window is never larger than its buffer,
 * maximized neither.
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

/* Whether the console shows so many columns and rows (0: any number) of its
 * buffer, and its client area is that large. */
static BOOL sized(HWND console, int cols, int rows)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    CONSOLE_FONT_INFO font;
    RECT client;
    int w, h;

    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info) ||
        !GetCurrentConsoleFont(GetStdHandle(STD_OUTPUT_HANDLE), FALSE, &font)) return FALSE;
    GetClientRect(console, &client);
    w = info.srWindow.Right - info.srWindow.Left + 1;
    h = info.srWindow.Bottom - info.srWindow.Top + 1;
    fprintf(result, "buffer %dx%d window %dx%d client %ldx%ld\n", info.dwSize.X, info.dwSize.Y, w, h,
            client.right, client.bottom);
    return w == cols && info.dwSize.X == cols && (!rows || h == rows) && client.right % w == 0 &&
           client.bottom % h == 0;
}

int wmain(int argc, WCHAR **argv)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    BOOL xp, themed;
    HWND console, other;
    RECT client, before, rect, work;
    SMALL_RECT window;
    COORD size;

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

    /* A maximized console is as wide as its buffer, and whole rows high. */
    check(sized(console, 80, 0), "size before");
    GetWindowRect(console, &before);
    ShowWindow(console, SW_MAXIMIZE);
    pump(700);
    check(IsZoomed(console) && sized(console, 80, 0), "maximized: the buffer's width");
    GetWindowRect(console, &rect);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    GetClientRect(console, &client);
    check(rect.left < 0 && rect.top < 0, "maximized: at the top left corner");
    check(rect.bottom <= work.bottom + GetSystemMetrics(SM_CYFRAME) && rect.bottom > work.bottom - 32,
          "maximized: as high as the work area has room for");
    ShowWindow(console, SW_RESTORE);
    pump(700);
    GetWindowRect(console, &rect);
    check(EqualRect(&rect, &before), "restored: the place and size before");

    /* It does not grow over the buffer, but does with it. */
    SetWindowPos(console, 0, 0, 0, before.right - before.left + 100, before.bottom - before.top, SWP_NOMOVE | SWP_NOZORDER);
    pump(500);
    check(sized(console, 80, 0), "not wider than the buffer");
    size.X = 100;
    size.Y = 300;
    check(SetConsoleScreenBufferSize(GetStdHandle(STD_OUTPUT_HANDLE), size), "a wider buffer");
    window.Left = window.Top = 0;
    window.Right = 99;
    window.Bottom = 19;
    check(SetConsoleWindowInfo(GetStdHandle(STD_OUTPUT_HANDLE), TRUE, &window), "a wider window");
    pump(500);
    check(sized(console, 100, 20), "100 columns, 20 rows");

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
