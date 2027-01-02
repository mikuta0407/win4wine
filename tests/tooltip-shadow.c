/* A tooltip that shows over a taskbar when a menu opens, or over the menu when a balloon does, leaves
 * nothing in the drop shadow of the menu or the balloon once it is gone (wine/patches/display/winex11-external-drop-shadow-refresh.patch).
 * All windows are the test's own, with the class names that the shell's have. Wants the top left
 * of the screen uncovered, and WIN4WINE_EXTERNAL_SHELL=1 on Wine. Exit code 0: every pixel is right. */
#include <windows.h>
#include <stdio.h>

#define BAR_TOP 300
#define BALLOON_BOTTOM 280
#define WIDTH   210
#define HEIGHT  8

static void wait(DWORD time)
{
    MSG msg;
    DWORD end = GetTickCount() + time;

    while (GetTickCount() < end)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
}

static HWND create(const WCHAR *class, COLORREF color, UINT style, int x, int y, int cx, int cy)
{
    WNDCLASSW wc = {.style = style, .lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL),
                    .lpszClassName = class, .hbrBackground = CreateSolidBrush(color)};

    RegisterClassW(&wc);
    return CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, class, NULL, WS_POPUP, x, y, cx, cy, NULL, NULL,
                           wc.hInstance, NULL);
}

static void show(HWND hwnd, HWND after)
{
    SetWindowPos(hwnd, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    UpdateWindow(hwnd);
    wait(300);
}

static void hide(HWND hwnd)
{
    ShowWindow(hwnd, SW_HIDE);
    wait(300);
}

static void read_strip(int top, COLORREF *pixels)
{
    HDC hdc = GetDC(NULL), mem = CreateCompatibleDC(hdc);
    HBITMAP bitmap = CreateCompatibleBitmap(hdc, WIDTH, HEIGHT);

    SelectObject(mem, bitmap);
    BitBlt(mem, 0, 0, WIDTH, HEIGHT, hdc, 0, top, SRCCOPY | CAPTUREBLT); /* XP's shadows are layered windows */
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) pixels[y * WIDTH + x] = GetPixel(mem, x, y);
    DeleteDC(mem);
    DeleteObject(bitmap);
    ReleaseDC(NULL, hdc);
}

static int compare(const char *name, int top, const COLORREF *clean)
{
    static COLORREF now[WIDTH * HEIGHT];
    int bad = 0;

    read_strip(top, now);
    for (int i = 0; i < WIDTH * HEIGHT; i++) bad += now[i] != clean[i];
    printf("%s: %d wrong pixels\n", name, bad);
    return bad;
}

int wmain(void)
{
    static COLORREF clean[WIDTH * HEIGHT];
    HWND bar = create(L"Shell_TrayWnd", RGB(40, 90, 220), 0, 0, BAR_TOP, 400, 30);
    HWND menu = create(L"shadow-menu", RGB(0, 128, 0), CS_DROPSHADOW, 0, 100, 200, BAR_TOP - 100);
    /* one ends where the taskbar starts, so that only its shadow is over it; the other covers a part of it */
    HWND above = create(L"tooltips_class32", RGB(255, 255, 255), CS_DROPSHADOW, 50, BAR_TOP - 17, 97, 17);
    HWND over = create(L"tooltips_class32", RGB(255, 255, 255), CS_DROPSHADOW, 50, BAR_TOP - 14, 97, 17);
    HWND low = create(L"tooltips_class32", RGB(255, 255, 255), CS_DROPSHADOW, 105, BALLOON_BOTTOM - 10, 60, 17);
    HWND balloon = create(L"shadow-balloon", RGB(255, 255, 225), CS_DROPSHADOW, 120, BALLOON_BOTTOM - 40, 80, 40);
    int wrong = 0;

    SystemParametersInfoW(SPI_SETDROPSHADOW, 0, (void *)TRUE, 0);
    show(bar, HWND_TOPMOST);
    show(menu, HWND_TOPMOST);
    read_strip(BAR_TOP, clean);
    if (clean[WIDTH + 100] == clean[(HEIGHT - 1) * WIDTH + 100])
    {
        printf("the menu has no shadow\n");
        return 2;
    }
    hide(menu);

    for (int i = 0; i < 2; i++)
    {
        HWND tip = i ? over : above;

        show(tip, HWND_TOPMOST);
        show(menu, HWND_TOPMOST);
        hide(tip);
        wrong += compare(i ? "tooltip over the taskbar, there before the menu" : "tooltip above the taskbar, there before the menu", BAR_TOP, clean);
        hide(menu);
    }

    show(menu, HWND_TOPMOST);
    show(over, menu);
    hide(over);
    wrong += compare("tooltip over the taskbar, drawn under the menu", BAR_TOP, clean);

    /* the menu is under the shadow here, not the taskbar */
    show(balloon, HWND_TOPMOST);
    read_strip(BALLOON_BOTTOM, clean);
    hide(balloon);
    show(low, HWND_TOPMOST);
    show(balloon, HWND_TOPMOST);
    hide(low);
    wrong += compare("tooltip over the menu, there before a balloon", BALLOON_BOTTOM, clean);
    return wrong != 0;
}
