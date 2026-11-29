/* Extend only the Windows 2000 shell's taskbar thread. */
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include "taskbar-lock.h"

#define CMD_LOCK 0xe101

static const WCHAR grip_style[] = L"Win4Wine.Taskbar.OriginalGripStyle";
static WNDPROC original_proc;
static HWND taskbar;
static BOOL locked;
static HMENU lock_menu;
static HHOOK menu_filter;
static BOOL lock_selected;
static UINT update_grips_message;
static BOOL grip_update_pending;
static const RECT *taskbar_target;
static RECT taskbar_placement;
static BOOL repairing_region;
static UINT_PTR manual_placement;

static void update_grippers(HWND tray)
{
    const UINT grip_flags = RBBS_GRIPPERALWAYS | RBBS_NOGRIPPER;
    HWND rebar = FindWindowExW(tray, NULL, L"ReBarWindow32", NULL);
    if (!rebar) return;
    LRESULT count = SendMessageW(rebar, RB_GETBANDCOUNT, 0, 0);
    for (LRESULT i = 0; i < count; i++)
    {
        REBARBANDINFOW band = {.cbSize = REBARBANDINFO_V3_SIZE, .fMask = RBBIM_STYLE | RBBIM_CHILD};
        if (!SendMessageW(rebar, RB_GETBANDINFOW, i, (LPARAM)&band) || !band.hwndChild) continue;
        HWND child = band.hwndChild;
        UINT saved = (UINT)(UINT_PTR)GetPropW(child, grip_style);
        UINT style = band.fStyle & grip_flags;
        if (locked)
        {
            if (style == RBBS_NOGRIPPER) continue;
            if (!saved && !SetPropW(child, grip_style, (HANDLE)(UINT_PTR)(style | 1))) continue;
            style = RBBS_NOGRIPPER;
        }
        else
        {
            if (!saved) continue;
            style = saved & grip_flags;
        }
        band.fMask = RBBIM_STYLE;
        band.fStyle = (band.fStyle & ~grip_flags) | style;
        if (SendMessageW(rebar, RB_SETBANDINFOW, i, (LPARAM)&band) && !locked)
            RemovePropW(child, grip_style);
    }
}

static void schedule_grip_update(void)
{
    /* Rebar notifications can be sent during layout. Apply style changes
     * after that pass and coalesce the notifications from its children. */
    if (!grip_update_pending && taskbar && update_grips_message)
        grip_update_pending = PostMessageW(taskbar, update_grips_message, 0, 0);
}

static void reload_lock(void)
{
    DWORD value = 0, size = sizeof(value);
    locked = RegGetValueW(HKEY_CURRENT_USER, TASKBAR_LOCK_KEY, TASKBAR_LOCK_VALUE,
                          RRF_RT_REG_DWORD, NULL, &value, &size) == ERROR_SUCCESS && value;
    schedule_grip_update();
}

static void toggle_lock(void)
{
    DWORD value = !locked;
    if (RegSetKeyValueW(HKEY_CURRENT_USER, TASKBAR_LOCK_KEY, TASKBAR_LOCK_VALUE,
                        REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS)
        reload_lock();
}

static void finish_lock_menu(void)
{
    if (menu_filter) UnhookWindowsHookEx(menu_filter);
    if (lock_menu) DeleteMenu(lock_menu, CMD_LOCK, MF_BYCOMMAND);
    menu_filter = NULL;
    lock_menu = NULL;
    lock_selected = FALSE;
}

static LRESULT CALLBACK filter_lock_menu(int code, WPARAM wp, LPARAM lp)
{
    if (code == MSGF_MENU && lock_menu)
    {
        const MSG *message = (const MSG *)lp;
        BOOL activate = lock_selected && message->message == WM_KEYDOWN &&
                        (message->wParam == VK_RETURN || message->wParam == VK_SPACE);
        if (message->message == WM_LBUTTONUP || message->message == WM_RBUTTONUP)
        {
            RECT rect;
            int position = GetMenuItemCount(lock_menu) - 2;
            POINT point = {GET_X_LPARAM(message->lParam), GET_Y_LPARAM(message->lParam)};
            activate = GetMenuItemID(lock_menu, position) == CMD_LOCK &&
                       GetMenuItemRect(NULL, lock_menu, position, &rect) && PtInRect(&rect, point);
        }
        if (activate)
        {
            /* Explorer asks TrackPopupMenu to return the selected command.
             * Handle our own item before that command reaches Explorer. */
            toggle_lock();
            EndMenu();
            return 1;
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}

static void add_lock_item(HMENU menu)
{
    int count = GetMenuItemCount(menu);
    WCHAR properties[64], name[64];
    size_t length = 0;

    if (menu_filter || count < 4 || !GetSubMenu(menu, 0) ||
        !(GetMenuState(menu, count - 2, MF_BYPOSITION) & MF_SEPARATOR) ||
        GetMenuState(menu, CMD_LOCK, MF_BYCOMMAND) != (UINT)-1 ||
        !GetMenuStringW(menu, count - 1, properties, ARRAYSIZE(properties), MF_BYPOSITION))
        return;

    /* The taskbar menu starts with Toolbars and ends with Properties.
     * Ignore mnemonic markers in the English and Japanese captions. */
    for (const WCHAR *s = properties; *s && *s != L'\t'; ++s)
    {
        if (s[0] == L'(' && s[1] == L'&') break;
        if (*s != L'&') name[length++] = *s;
    }
    while (length && name[length - 1] == L' ') --length;
    name[length] = 0;
    if (lstrcmpiW(name, L"Properties") && lstrcmpW(name, L"プロパティ")) return;

    menu_filter = SetWindowsHookExW(WH_MSGFILTER, filter_lock_menu, NULL, GetCurrentThreadId());
    if (!menu_filter) return;
    const WCHAR *label = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ?
                         L"タスク バーを固定" : L"Lock the Taskbar";
    if (InsertMenuW(menu, count - 1, MF_BYPOSITION | MF_STRING | (locked ? MF_CHECKED : MF_UNCHECKED),
                    CMD_LOCK, label))
        lock_menu = menu;
    else
        finish_lock_menu();
}

static void repair_taskbar_region(HWND hwnd, const RECT *window)
{
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    RECT region, visible;
    HRGN corrected;
    BOOL horizontal = window->right - window->left >= window->bottom - window->top;
    int region_type = GetWindowRgnBox(hwnd, &region);

    if (repairing_region || region_type == ERROR || !IsWindowVisible(hwnd) ||
        !GetMonitorInfoW(MonitorFromRect(window, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !IntersectRect(&visible, window, &monitor.rcMonitor))
        return;

    OffsetRect(&visible, -window->left, -window->top);
    if (region_type == NULLREGION &&
        (horizontal ? visible.bottom - visible.top : visible.right - visible.left) <= 4)
        return; /* An auto-hidden bar can be almost entirely beyond the monitor. */
    /* The old monitor can clip only part of the new bar. Restore the length
     * along the docking edge and keep any auto-hide clip across that edge. */
    if (horizontal)
    {
        if (region.left <= visible.left && region.right >= visible.right) return;
        if (region.top < visible.bottom && region.bottom > visible.top)
        {
            visible.top = max(region.top, visible.top);
            visible.bottom = min(region.bottom, visible.bottom);
        }
    }
    else
    {
        if (region.top <= visible.top && region.bottom >= visible.bottom) return;
        if (region.left < visible.right && region.right > visible.left)
        {
            visible.left = max(region.left, visible.left);
            visible.right = min(region.right, visible.right);
        }
    }
    corrected = CreateRectRgnIndirect(&visible);
    repairing_region = TRUE;
    if (corrected && !SetWindowRgn(hwnd, corrected, TRUE))
        DeleteObject(corrected);
    repairing_region = FALSE;
}

static void begin_taskbar_move(HWND hwnd)
{
    SetRectEmpty(&taskbar_placement);
    SetPropW(hwnd, WIN4WINE_TASKBAR_MANUAL, (HANDLE)++manual_placement);
}

static void keep_taskbar_on_output(HWND hwnd, WINDOWPOS *position)
{
    const RECT *target = taskbar_target;
    RECT box;
    if (!target)
    {
        if (IsRectEmpty(&taskbar_placement) || (position->flags & SWP_NOMOVE) ||
            !GetWindowRect(hwnd, &box)) return;
        if (!(position->flags & SWP_NOSIZE))
        {
            box.right = box.left + position->cx;
            box.bottom = box.top + position->cy;
        }
        OffsetRect(&box, position->x - box.left, position->y - box.top);
        if (MonitorFromRect(&box, MONITOR_DEFAULTTONEAREST) ==
            MonitorFromRect(&taskbar_placement, MONITOR_DEFAULTTONEAREST)) return;
        LONG width = taskbar_placement.right - taskbar_placement.left;
        LONG height = taskbar_placement.bottom - taskbar_placement.top;
        /* An auto-hide slide may extend past an internal monitor edge. */
        if (width >= height ? box.left == taskbar_placement.left &&
                              labs(box.top - taskbar_placement.top) <= height
                           : box.top == taskbar_placement.top &&
                              labs(box.left - taskbar_placement.left) <= width) return;
        if (GetCapture() == hwnd && (GetKeyState(VK_LBUTTON) & 0x8000))
        {
            begin_taskbar_move(hwnd);
            return;
        }
        /* Explorer may process its own display notification after the
         * bridge has moved the bar. Keep it on the selected monitor while
         * letting the shell resize it, auto-hide it or change its edge. */
        target = &taskbar_placement;
    }
    position->x = target->left;
    position->y = target->top;
    position->cx = target->right - target->left;
    position->cy = target->bottom - target->top;
    position->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
}

static LRESULT CALLBACK taskbar_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    LRESULT result;
    if (message == update_grips_message && message)
    {
        grip_update_pending = FALSE;
        update_grippers(hwnd);
        return 0;
    }
    switch (message)
    {
    case WM_COPYDATA:
    {
        const COPYDATASTRUCT *copy = (const COPYDATASTRUCT *)lp;
        if (!copy || copy->dwData != WIN4WINE_TASKBAR_FIT ||
            copy->cbData != sizeof(RECT) || taskbar_target) break;
        const RECT *rect = copy->lpData;
        if (rect->right <= rect->left || rect->bottom <= rect->top) return FALSE;
        taskbar_target = rect;
        RECT current;
        result = GetWindowRect(hwnd, &current) && EqualRect(&current, rect);
        if (!result)
            result = SetWindowPos(hwnd, NULL, rect->left, rect->top, rect->right - rect->left,
                                  rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (result)
        {
            taskbar_placement = *rect;
            if (GetWindowRect(hwnd, &current)) repair_taskbar_region(hwnd, &current);
        }
        taskbar_target = NULL;
        return result;
    }
    case WM_ENTERSIZEMOVE:
        begin_taskbar_move(hwnd);
        break;
    case WM_WINDOWPOSCHANGING:
        result = CallWindowProcW(original_proc, hwnd, message, wp, lp);
        keep_taskbar_on_output(hwnd, (WINDOWPOS *)lp);
        return result;
    case WM_WINDOWPOSCHANGED:
    case WM_DISPLAYCHANGE:
    {
        RECT window, region;
        result = CallWindowProcW(original_proc, hwnd, message, wp, lp);
        /* Explorer can install an empty region after the move has already
         * finished. SetWindowRgn also sends WM_WINDOWPOSCHANGED. */
        if (!repairing_region && !taskbar_target && !IsRectEmpty(&taskbar_placement) &&
            GetWindowRgnBox(hwnd, &region) == NULLREGION && GetWindowRect(hwnd, &window))
            repair_taskbar_region(hwnd, &window);
        return result;
    }
    case WM_INITMENUPOPUP:
        result = CallWindowProcW(original_proc, hwnd, message, wp, lp);
        if (!lp) add_lock_item((HMENU)wp);
        return result;
    case WM_MENUSELECT:
        lock_selected = lock_menu && (HMENU)lp == lock_menu && !(HIWORD(wp) & MF_POPUP) && LOWORD(wp) == CMD_LOCK;
        break;
    case WM_EXITMENULOOP:
        finish_lock_menu();
        if (locked) schedule_grip_update();
        break;
    case WM_NCDESTROY:
    {
        WNDPROC proc = original_proc;
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)proc);
        finish_lock_menu();
        original_proc = NULL;
        taskbar = NULL;
        SetRectEmpty(&taskbar_placement);
        RemovePropW(hwnd, WIN4WINE_TASKBAR_ATTACHED);
        RemovePropW(hwnd, WIN4WINE_TASKBAR_MANUAL);
        grip_update_pending = FALSE;
        return CallWindowProcW(proc, hwnd, message, wp, lp);
    }
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_MOVE || (wp & 0xfff0) == SC_SIZE)
        {
            if (locked) return 0;
            begin_taskbar_move(hwnd);
        }
        break;
    case WM_NOTIFY:
        if (locked && lp)
        {
            UINT code = ((const NMHDR *)lp)->code;
            if (code == (UINT)RBN_BEGINDRAG) return TRUE;
            if (code == (UINT)RBN_LAYOUTCHANGED || code == (UINT)RBN_HEIGHTCHANGE || code == (UINT)RBN_CHILDSIZE)
                schedule_grip_update();
        }
        break;
    case WM_NCHITTEST:
        result = CallWindowProcW(original_proc, hwnd, message, wp, lp);
        if (locked && (result == HTGROWBOX || (result >= HTLEFT && result <= HTBOTTOMRIGHT))) return HTBORDER;
        return result;
    }
    return CallWindowProcW(original_proc, hwnd, message, wp, lp);
}

static void signal_taskbar_ready(HWND hwnd)
{
    WCHAR path[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"WIN4WINE_TASKBAR_READY", path, ARRAYSIZE(path));
    if (length && length < ARRAYSIZE(path) && SetPropW(hwnd, WIN4WINE_TASKBAR_ATTACHED, (HANDLE)1))
    {
        HANDLE event = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                                   FILE_ATTRIBUTE_NORMAL, NULL);
        if (event != INVALID_HANDLE_VALUE) CloseHandle(event);
    }
}

__declspec(dllexport) LRESULT CALLBACK taskbar_attach(int code, WPARAM wp, LPARAM lp)
{
    if (code == HC_ACTION && !original_proc)
    {
        const CWPSTRUCT *call = (const CWPSTRUCT *)lp;
        WCHAR name[32];
        HMODULE self;
        if (call->message == RegisterWindowMessageW(TASKBAR_LOCK_ATTACH) &&
            GetClassNameW(call->hwnd, name, ARRAYSIZE(name)) && !lstrcmpW(name, L"Shell_TrayWnd") &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                               (LPCWSTR)(ULONG_PTR)taskbar_proc, &self))
        {
            original_proc = (WNDPROC)SetWindowLongPtrW(call->hwnd, GWLP_WNDPROC, (LONG_PTR)taskbar_proc);
            if (original_proc)
            {
                taskbar = call->hwnd;
                update_grips_message = RegisterWindowMessageW(L"Win4Wine.Taskbar.UpdateGrippers");
                reload_lock();
                signal_taskbar_ready(taskbar);
            }
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}
