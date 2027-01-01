/* The room that a menu gives an owner-drawn item next to items it draws itself
 * (check mark, shortcuts), and what a status bar repaints when it moves.
 *
 * On Wine: win32u-external-owner-draw-menu-width and
 * comctl32-status-bar-move-repaint. Also runs on Windows 2000, XP and 7.
 * Prints PASS or FAIL (with the Windows 7 shell, FAIL for the shortcuts). */
#define _WIN32_WINNT 0x0500
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

static HWND window;
static int menu_width, failures;

static void check(const char *name, int value, int expected)
{
    printf("%s: %s %d, expected %d\n", value == expected ? "PASS" : "FAIL", name, value, expected);
    if (value != expected) failures++;
}

static void CALLBACK measure(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    HWND popup = FindWindowA("#32768", NULL);
    RECT rect;

    (void)msg;
    (void)time;
    KillTimer(hwnd, id);
    if (popup && GetWindowRect(popup, &rect)) menu_width = rect.right - rect.left;
    EndMenu();
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MEASUREITEM && !wp)
    {
        MEASUREITEMSTRUCT *item = (MEASUREITEMSTRUCT *)lp;
        item->itemWidth = 60;
        item->itemHeight = 20;
        return TRUE;
    }
    if (msg == WM_DRAWITEM && !wp) return TRUE;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
}

/* The width of a menu with an owner-drawn item of 60 pixels and TEXT. */
static int width_with(const char *text)
{
    HMENU menu = CreatePopupMenu();

    AppendMenuA(menu, MF_OWNERDRAW, 1, NULL);
    if (text) AppendMenuA(menu, MF_STRING, 2, text);
    menu_width = -1;
    SetForegroundWindow(window);
    SetTimer(window, 1, 250, measure);
    TrackPopupMenu(menu, 0, 60, 60, 0, window, NULL);
    pump(50);
    DestroyMenu(menu);
    return menu_width;
}

static void check_menus(void)
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    NONCLIENTMETRICSA metrics = {.cbSize = sizeof(metrics)};
    int alone = width_with(NULL), room;
    HDC dc = GetDC(0);
    HFONT font;
    SIZE size;

    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    font = SelectObject(dc, CreateFontIndirectA(&metrics.lfMenuFont));
    GetTextExtentPoint32A(dc, letters, 52, &size);
    DeleteObject(SelectObject(dc, font));
    ReleaseDC(0, dc);
    room = GetSystemMetrics(SM_CXMENUCHECK) + (size.cx / 26 + 1) / 2;
    check("room for the check mark next to a text item", width_with("x") - alone, room);
    check("more room next to an item with a shortcut", width_with("a\tb") - alone > room, TRUE);
}

static void check_status_bar(void)
{
    HWND parent = CreateWindowExA(WS_EX_TOPMOST, "OwnerDrawMenu", "status", WS_OVERLAPPEDWINDOW | WS_VISIBLE |
                                  WS_CLIPCHILDREN, 50, 50, 300, 200, 0, 0, 0, 0);
    HWND status = CreateWindowExA(0, STATUSCLASSNAMEA, "text", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, parent, 0, 0, 0);
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    RECT old;

    pump(300);
    GetWindowRect(status, &old);
    MapWindowPoints(0, parent, (POINT *)&old, 2);
    SetWindowPos(parent, 0, 0, 0, 340, 260, SWP_NOMOVE | SWP_NOZORDER);
    ValidateRect(parent, NULL);
    SendMessageA(status, WM_SIZE, 0, 0);
    GetUpdateRgn(parent, region, FALSE);
    check("the parent repaints the status bar's old place",
          PtInRegion(region, old.left + 5, old.top + 5) && PtInRegion(region, old.right - 5, old.bottom - 5), TRUE);
    DeleteObject(region);
    DestroyWindow(parent);
}

int main(void)
{
    WNDCLASSA class = {0};

    InitCommonControls();
    class.lpfnWndProc = window_proc;
    class.lpszClassName = "OwnerDrawMenu";
    class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassA(&class);
    window = CreateWindowExA(WS_EX_TOPMOST, "OwnerDrawMenu", "menu", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             20, 20, 300, 200, 0, 0, 0, 0);
    pump(300);
    check_menus();
    check_status_bar();
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
