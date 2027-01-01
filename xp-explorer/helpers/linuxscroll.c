/* The Scrolling page of the shell's own Mouse Properties: whether touchpads and
 * mice scroll the other way ("natural scrolling"), and whether a touchpad's taps
 * click.
 *
 * Windows has no such setting; touchpad drivers add a page of their own to
 * Mouse Properties, and this is one: an IShellPropSheetExt that main.cpl takes
 * from Controls Folder\Mouse\shellex\PropertySheetHandlers. XP's, Windows
 * 2000's, Windows 7's (64-bit) and ReactOS's all do.
 *
 * Each check box has a value in HKCU\Software\win4wine\Input,
 * NaturalScrollTouchpad, NaturalScrollMouse and TapToClick (REG_DWORD, 0 or 1),
 * written only when the box was changed: without one the Linux system's own
 * scrolling direction stays and taps click, and the box shows what is set now.
 * OK and Apply give the changes to the session's settings helper
 * (session/settings.c, scroll), which also applies the values at logon and says
 * what the devices do now (scroll-status).
 *
 * Its pages are asked for before the window shows, so this also gives Windows the
 * pointer speed, precision and button swap that the Linux system has now: the
 * other pages read them from Windows, and Cancel sets them again.
 *
 * w4w extras registers it for the XP shell and session/shell-verbs.c for the
 * others. The texts are in linuxscroll.rc. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <prsht.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "linuxscroll.h"

DEFINE_GUID(CLSID_LinuxScroll, 0x7c2e5b90, 0x1d4a, 0x4f63, 0xb8, 0x07, 0x5a, 0xe9, 0x31, 0xc6, 0x4d, 0x72);

#define KEY L"Software\\win4wine\\Input"
/* How long the helper gets to say what the devices do; the page waits for it. */
#define STATUS_WAIT 3000

static const struct
{
    int check, hint;
    const WCHAR *value;
    const char *name; /* the helper's */
} kinds[] = {
    {IDC_TOUCHPAD, IDC_TOUCHPAD_HINT, L"NaturalScrollTouchpad", "touchpad"},
    {IDC_MOUSE, IDC_MOUSE_HINT, L"NaturalScrollMouse", "mouse"},
    {IDC_TAP, IDC_TOUCHPAD_HINT, L"TapToClick", "tap"},
};

static HINSTANCE module;

/* The session's settings helper with ARGUMENTS, which a shell takes. It runs on
 * by itself: Wine cannot wait for a Linux program. */
static BOOL run_settings(const WCHAR *arguments)
{
    WCHAR line[MAX_PATH + 160];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;

    _snwprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG -u WINEDLLOVERRIDES /bin/sh -c "
               L"\"exec \\\"$WIN4WINE_SETTINGS\\\" %ls\"", arguments);
    line[ARRAYSIZE(line) - 1] = 0;
    if (!CreateProcessW(L"Z:\\usr\\bin\\env", line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &startup,
                        &process)) return FALSE;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return TRUE;
}

/* What the devices do now, "touchpad=0\nmouse=1\ntap=1\n" (none: there is no such
 * device); empty when the helper does not say. */
static void read_status(char *text, DWORD size)
{
    WCHAR path[MAX_PATH], arguments[MAX_PATH + 32], *p;
    DWORD start = GetTickCount();
    HANDLE file;
    DWORD done = 0;

    *text = 0;
    if (!GetTempFileNameW(L"Z:\\tmp", L"w4s", 0, path)) return;
    _snwprintf(arguments, ARRAYSIZE(arguments), L"scroll-status '%ls'", path + 2);
    for (p = arguments; *p; p++)
        if (*p == '\\') *p = '/';
    if (run_settings(arguments))
        /* It replaces the empty file by the whole answer. */
        while (!done && GetTickCount() - start < STATUS_WAIT)
        {
            Sleep(20);
            file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, 0, NULL);
            if (file == INVALID_HANDLE_VALUE) continue;
            if (!ReadFile(file, text, size - 1, &done, NULL)) done = 0;
            CloseHandle(file);
        }
    text[done] = 0;
    DeleteFileW(path);
}

/* The value of NAME in STATUS: 0, 1, or -1 for a kind that is not there. */
static int status_value(const char *status, const char *name)
{
    char key[16];
    const char *line;

    snprintf(key, sizeof(key), "%s=", name);
    line = strstr(status, key);
    return line && line[strlen(key)] == '1' ? 1 : line && line[strlen(key)] == '0' ? 0 : -1;
}

/* The boxes as they were filled or applied last: a bit each, in DWLP_USER. */
static void fill(HWND page)
{
    char status[128];
    LONG_PTR checked = 0;
    HCURSOR cursor = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
    int i;

    read_status(status, sizeof(status));
    SetCursor(cursor);
    for (i = 0; i < (int)ARRAYSIZE(kinds); i++)
    {
        int now = status_value(status, kinds[i].name);
        DWORD stored, size = sizeof(stored), type;
        HKEY key;

        /* A mouse may be plugged in later; without an answer nothing is known. */
        if (now < 0 && *status && kinds[i].check != IDC_MOUSE)
        {
            EnableWindow(GetDlgItem(page, kinds[i].check), FALSE);
            ShowWindow(GetDlgItem(page, kinds[i].hint), SW_HIDE);
            ShowWindow(GetDlgItem(page, IDC_NO_TOUCHPAD), SW_SHOW);
        }
        if (!*status && kinds[i].check == IDC_TAP) now = 1; /* the session's default */
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, KEY, 0, KEY_QUERY_VALUE, &key))
        {
            if (!RegQueryValueExW(key, kinds[i].value, NULL, &type, (BYTE *)&stored, &size) && type == REG_DWORD)
                now = stored != 0;
            RegCloseKey(key);
        }
        if (now > 0)
        {
            CheckDlgButton(page, kinds[i].check, BST_CHECKED);
            checked |= 1 << i;
        }
    }
    SetWindowLongPtrW(page, DWLP_USER, checked);
}

/* Keep the boxes that were changed, and give them to the Linux system. */
static void apply(HWND page)
{
    LONG_PTR checked = GetWindowLongPtrW(page, DWLP_USER);
    WCHAR arguments[64] = L"scroll";
    BOOL changed = FALSE;
    HKEY key;
    int i;

    for (i = 0; i < (int)ARRAYSIZE(kinds); i++)
    {
        DWORD value = IsDlgButtonChecked(page, kinds[i].check) == BST_CHECKED;
        size_t length = wcslen(arguments);

        if (value == (DWORD)(checked >> i & 1)) continue;
        changed = TRUE;
        checked ^= 1 << i;
        _snwprintf(arguments + length, ARRAYSIZE(arguments) - length, L" %hs=%lu", kinds[i].name, value);
        if (!RegCreateKeyExW(HKEY_CURRENT_USER, KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
        {
            RegSetValueExW(key, kinds[i].value, 0, REG_DWORD, (BYTE *)&value, sizeof(value));
            RegCloseKey(key);
        }
    }
    if (changed) run_settings(arguments);
    SetWindowLongPtrW(page, DWLP_USER, checked);
}

/* The template is as narrow as the narrowest shell's pages (ReactOS's); the sheet
 * makes the page as wide as its others, and each control keeps its distance on
 * the right too. */
static BOOL CALLBACK stretch(HWND control, LPARAM width)
{
    RECT rect;

    GetWindowRect(control, &rect);
    MapWindowPoints(NULL, GetParent(control), (POINT *)&rect, 2);
    SetWindowPos(control, NULL, 0, 0, width - 2 * rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    return TRUE;
}

static INT_PTR CALLBACK page_proc(HWND page, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_INITDIALOG:
        fill(page);
        return TRUE;
    case WM_SIZE:
        EnumChildWindows(page, stretch, LOWORD(lparam));
        break;
    case WM_COMMAND:
        if (HIWORD(wparam) == BN_CLICKED && (LOWORD(wparam) == IDC_TOUCHPAD || LOWORD(wparam) == IDC_MOUSE
                                             || LOWORD(wparam) == IDC_TAP))
            SendMessageW(GetParent(page), PSM_CHANGED, (WPARAM)page, 0);
        break;
    case WM_NOTIFY:
        if (((NMHDR *)lparam)->code != (UINT)PSN_APPLY) break;
        apply(page);
        SetWindowLongPtrW(page, DWLP_MSGRESULT, PSNRET_NOERROR);
        return TRUE;
    }
    return FALSE;
}

/* One object with two interfaces; it and its factory are static and hold nothing. */
static HRESULT object_query(REFIID riid, void **out);

static ULONG WINAPI init_AddRef(IShellExtInit *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI init_Release(IShellExtInit *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI init_QueryInterface(IShellExtInit *iface, REFIID riid, void **out)
{
    (void)iface;
    return object_query(riid, out);
}

static HRESULT WINAPI init_Initialize(IShellExtInit *iface, LPCITEMIDLIST folder, IDataObject *data, HKEY key)
{
    (void)iface;
    (void)folder;
    (void)data;
    (void)key;
    return S_OK;
}

static ULONG WINAPI sheet_AddRef(IShellPropSheetExt *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI sheet_Release(IShellPropSheetExt *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI sheet_QueryInterface(IShellPropSheetExt *iface, REFIID riid, void **out)
{
    (void)iface;
    return object_query(riid, out);
}

/* The number of NAME in STATUS, or -1. */
static int status_number(const char *status, const char *name)
{
    const char *line = strstr(status, name);
    int value;

    return line && sscanf(line + strlen(name), "%d", &value) == 1 ? value : -1;
}

/* Windows' pointer settings follow the Linux system's, where those were changed
 * outside Windows. Not written to the registry: nobody has chosen them here. The
 * helper is told too, and leaves the devices as they are. */
static void read_pointer(void)
{
    static const int precise[3] = {6, 10, 1};
    int speed, accel, swap, old_speed = 0, mouse[3] = {0};
    char status[128];

    if (!GetEnvironmentVariableW(L"WIN4WINE_SETTINGS", NULL, 0)) return;
    read_status(status, sizeof(status));
    speed = status_number(status, "speed=");
    accel = status_number(status, "accel=");
    swap = status_number(status, "swap=");
    if (speed > 0 && SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &old_speed, 0) && speed != old_speed)
        SystemParametersInfoW(SPI_SETMOUSESPEED, 0, (void *)(LONG_PTR)speed, 0);
    if (accel >= 0 && SystemParametersInfoW(SPI_GETMOUSE, 0, mouse, 0) && accel != (mouse[2] != 0))
    {
        memset(mouse, 0, sizeof(mouse));
        SystemParametersInfoW(SPI_SETMOUSE, 0, accel ? (void *)precise : mouse, 0);
    }
    if (swap >= 0 && swap != (GetSystemMetrics(SM_SWAPBUTTON) != 0))
        SystemParametersInfoW(SPI_SETMOUSEBUTTONSWAP, swap, NULL, 0);
}

static HRESULT WINAPI sheet_AddPages(IShellPropSheetExt *iface, LPFNSVADDPROPSHEETPAGE add, LPARAM lparam)
{
    PROPSHEETPAGEW page = {.dwSize = PROPSHEETPAGEW_V1_SIZE, .hInstance = module, .pfnDlgProc = page_proc};
    HPROPSHEETPAGE handle;

    (void)iface;
    read_pointer();
    page.pszTemplate = MAKEINTRESOURCEW(IDD_SCROLL);
    handle = CreatePropertySheetPageW(&page);
    if (handle && !add(handle, lparam)) DestroyPropertySheetPage(handle);
    return S_OK;
}

static HRESULT WINAPI sheet_ReplacePage(IShellPropSheetExt *iface, EXPPS id, LPFNSVADDPROPSHEETPAGE replace,
                                        LPARAM lparam)
{
    (void)iface;
    (void)id;
    (void)replace;
    (void)lparam;
    return E_NOTIMPL;
}

static IShellExtInitVtbl init_vtbl = {init_QueryInterface, init_AddRef, init_Release, init_Initialize};
static IShellExtInit init = {&init_vtbl};
static IShellPropSheetExtVtbl sheet_vtbl = {sheet_QueryInterface, sheet_AddRef, sheet_Release, sheet_AddPages,
    sheet_ReplacePage};
static IShellPropSheetExt sheet = {&sheet_vtbl};

static HRESULT object_query(REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IShellExtInit)) *out = &init;
    else if (IsEqualIID(riid, &IID_IShellPropSheetExt)) *out = &sheet;
    else *out = NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    *out = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    (void)iface;
    *out = NULL;
    return outer ? CLASS_E_NOAGGREGATION : object_query(riid, out);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    (void)iface;
    (void)lock;
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = {factory_QueryInterface, factory_AddRef, factory_Release,
    factory_CreateInstance, factory_LockServer};
static IClassFactory factory = {&factory_vtbl};

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID *out)
{
    *out = NULL;
    if (!IsEqualCLSID(clsid, &CLSID_LinuxScroll)) return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&factory, riid, out);
}

/* The object is not counted, so it stays. */
STDAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
