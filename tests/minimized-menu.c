/* The system menu of a window: which items can be chosen and which one is the
 * default, when it is normal, maximized or minimized.
 *
 * On Wine: win32u-external-minimized-system-menu. Also runs on Windows 2000, XP
 * and 7, which give the same answers. Prints PASS or FAIL. */
#define _WIN32_WINNT 0x0500
#include <windows.h>
#include <stdio.h>

#define POPUP_SYSTEM_MENU 0x0313 /* what the taskbar sends */

static HWND window;
static const char *state;
static UINT expected_default;
static const char *expected_items; /* restore, move, size, minimize, maximize, close: 1 = can be chosen */
static int failures, shown;

static void CALLBACK check_menu(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    static const UINT commands[] = {SC_RESTORE, SC_MOVE, SC_SIZE, SC_MINIMIZE, SC_MAXIMIZE, SC_CLOSE};
    HMENU menu = GetSystemMenu(window, FALSE);
    UINT item = GetMenuDefaultItem(menu, FALSE, GMDI_USEDISABLED);
    char items[7] = "";
    int i;
    BOOL ok;

    (void)msg;
    (void)time;
    KillTimer(hwnd, id);
    for (i = 0; i < 6; i++)
        items[i] = GetMenuState(menu, commands[i], MF_BYCOMMAND) & (MF_GRAYED | MF_DISABLED) ? '0' : '1';
    ok = item == expected_default && !strcmp(items, expected_items);
    printf("%s: %s: default %x items %s, expected %x %s\n", ok ? "PASS" : "FAIL", state, item, items,
           expected_default, expected_items);
    if (!ok) failures++;
    shown++;
    EndMenu();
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

static void check(const char *name, int show, UINT item, const char *items)
{
    state = name;
    expected_default = item;
    expected_items = items;
    ShowWindow(window, show);
    pump(300);
    /* until this makes the window's own copy, Windows shows the standard menu, not that copy */
    GetSystemMenu(window, FALSE);
    SetTimer(window, 1, 300, check_menu);
    SendMessageA(window, POPUP_SYSTEM_MENU, 0, MAKELONG(100, 100));
    pump(100);
}

static void create(DWORD style)
{
    if (window) DestroyWindow(window);
    window = CreateWindowExA(0, "MinimizedMenu", "menu", style | WS_VISIBLE, 50, 50, 400, 300, 0, 0, 0, 0);
    SetForegroundWindow(window);
    pump(300);
}

int main(void)
{
    WNDCLASSA class = {0};

    class.lpfnWndProc = DefWindowProcA;
    class.lpszClassName = "MinimizedMenu";
    RegisterClassA(&class);
    create(WS_OVERLAPPEDWINDOW);
    check("normal", SW_SHOW, SC_CLOSE, "011111");
    check("maximized", SW_SHOWMAXIMIZED, SC_CLOSE, "100101");
    check("minimized from maximized", SW_SHOWMINIMIZED, SC_RESTORE, "100011");
    create(WS_OVERLAPPEDWINDOW);
    check("minimized", SW_SHOWMINIMIZED, SC_RESTORE, "100011");
    check("restored", SW_RESTORE, SC_CLOSE, "011111");
    create(WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
    check("fixed size, minimized", SW_SHOWMINIMIZED, SC_RESTORE, "100001");
    if (shown != 6) failures++;
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
