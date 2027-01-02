/* Print where TrackPopupMenuEx puts a menu for points in the work area, at its
 * edges and on the taskbar (wine/patches/wine-fixes/win32u-popup-menu-position.patch).
 * Usage: menu-position [COM1|FILE]. Each menu is closed as soon as it shows. */
#include <windows.h>
#include "probe-output.h"

static RECT menu_rect;

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ENTERIDLE && wp == MSGF_MENU)
    {
        GetWindowRect((HWND)lp, &menu_rect);
        EndMenu();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int wmain(int argc, WCHAR **argv)
{
    static const UINT flags[] = {0, TPM_BOTTOMALIGN, TPM_VCENTERALIGN, TPM_RIGHTALIGN, TPM_CENTERALIGN};
    static const int counts[] = {3, 12, 100};
    WNDCLASSW wc = {.lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"menu-position"};
    MONITORINFO info = {.cbSize = sizeof(info)};
    char line[256];
    HWND hwnd;
    RECT w, m;

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 1, 1,
                           NULL, NULL, wc.hInstance, NULL);
    SetForegroundWindow(hwnd);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &info);
    w = info.rcWork;
    m = info.rcMonitor;
    sprintf(line, "MENUPOSITION monitor %ld,%ld,%ld,%ld work %ld,%ld,%ld,%ld\r\n", m.left, m.top, m.right, m.bottom,
            w.left, w.top, w.right, w.bottom);
    emit(line);
    for (unsigned c = 0; c < ARRAYSIZE(counts); c++)
    {
        HMENU menu = CreatePopupMenu();
        const POINT points[] = {
            {w.right / 2, w.bottom / 2}, {w.right / 2, w.bottom - 20}, {w.right / 2, w.bottom - 40}, {w.right / 2, w.bottom - 1},
            {w.right / 2, 5}, {w.right - 10, w.bottom / 2}, {w.right - 10, w.bottom - 10},
            {w.right / 2, m.bottom - 15}, {w.right - 10, m.bottom - 15}, {5, m.bottom - 1}};

        for (int i = 0; i < counts[c]; i++) AppendMenuW(menu, MF_STRING, i + 1, L"Menu item");
        for (unsigned f = 0; f < ARRAYSIZE(flags); f++)
            for (unsigned p = 0; p < ARRAYSIZE(points); p++)
            {
                SetRectEmpty(&menu_rect);
                TrackPopupMenuEx(menu, flags[f] | TPM_RETURNCMD, points[p].x, points[p].y, hwnd, NULL);
                sprintf(line, "items %d flags %05x at %ld,%ld: %ld,%ld,%ld,%ld from the point %ld,%ld,%ld,%ld\r\n",
                        counts[c], flags[f], points[p].x, points[p].y, menu_rect.left, menu_rect.top,
                        menu_rect.right, menu_rect.bottom, menu_rect.left - points[p].x, menu_rect.top - points[p].y,
                        menu_rect.right - points[p].x, menu_rect.bottom - points[p].y);
                emit(line);
            }
        DestroyMenu(menu);
    }
    emit("MENUPOSITION complete\r\n");
    return 0;
}
