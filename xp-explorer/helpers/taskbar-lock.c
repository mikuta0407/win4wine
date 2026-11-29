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
        grip_update_pending = FALSE;
        return CallWindowProcW(proc, hwnd, message, wp, lp);
    }
    case WM_SYSCOMMAND:
        if (locked && ((wp & 0xfff0) == SC_MOVE || (wp & 0xfff0) == SC_SIZE)) return 0;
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
            }
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}
