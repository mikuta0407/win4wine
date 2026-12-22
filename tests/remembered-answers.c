/* Answers that Wine remembers in an external shell must not go stale, also
 * when another process makes the change: registry keys that were missing,
 * registry values and
 * closed keys that are opened again, WinEvents nobody hooked, a window's owner, the shell hook
 * windows, the type of a drive. Prints FAIL lines and a count. Usage: remembered-answers */
#include <windows.h>
#include <winioctl.h>
#include <winternl.h>
#include <stdio.h>
#include <string.h>

#define BASE "win4wine-remembered"  /* not in Software, which has two views in some prefixes */

static int failures;
static HWND helper, mine;
static int events, redraws;
static UINT shell_message;

static void check(int ok, const char *what)
{
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok" : "FAIL", what);
    fflush(stdout);
}

/* what the helper process does, by WM_APP + number */
enum { CREATE_KEY, DELETE_KEY, HOOK, HOOK_COUNT, MAKE_WINDOW, NEW_OWNER, SHELL_HOOK, REDRAWS, SET_VALUE, DELETE_VALUE, QUIT };

static void CALLBACK on_event(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD tid, DWORD time)
{
    (void)hook; (void)event; (void)hwnd; (void)child; (void)tid; (void)time;
    if (object == 1234) events++;
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    do
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    } while ((LONG)(end - GetTickCount()) > 0);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    static HWND first, second, owned;
    HKEY key;

    if (shell_message && msg == shell_message && wp == 6 /* HSHELL_REDRAW */) redraws++;
    switch (msg - WM_APP)
    {
    case CREATE_KEY:
        if (RegCreateKeyA(HKEY_CURRENT_USER, BASE "\\other", &key)) return 0;
        RegCloseKey(key);
        return 1;
    case DELETE_KEY: return !RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\other");
    case HOOK: return !!SetWinEventHook(wp, wp, NULL, on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    case HOOK_COUNT: pump(300); return events;
    case MAKE_WINDOW:
        first = CreateWindowA("STATIC", "first", WS_POPUP, 0, 0, 9, 9, NULL, NULL, NULL, NULL);
        second = CreateWindowA("STATIC", "second", WS_POPUP, 0, 0, 9, 9, NULL, NULL, NULL, NULL);
        owned = CreateWindowA("STATIC", "owned", WS_POPUP, 0, 0, 9, 9, first, NULL, NULL, NULL);
        return (LRESULT)(wp == 0 ? owned : NULL);
    case NEW_OWNER:
        if (wp) SetWindowLongPtrA(owned, GWLP_HWNDPARENT, (LONG_PTR)(wp == 1 ? second : NULL));
        return (LRESULT)(wp == 1 ? second : first);
    case SHELL_HOOK: return RegisterShellHookWindow(hwnd);
    case REDRAWS: pump(300); return redraws;
    case SET_VALUE:
    {
        DWORD value = wp;
        return !RegSetKeyValueA(HKEY_CURRENT_USER, BASE "\\values", "number", REG_DWORD, &value, sizeof(value));
    }
    case DELETE_VALUE: return !RegDeleteKeyValueA(HKEY_CURRENT_USER, BASE "\\values", "number");
    case QUIT: DestroyWindow(owned); PostQuitMessage(0); return 1;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT ask(int what, WPARAM wp) { return SendMessageA(helper, WM_APP + what, wp, 0); }

static BOOL exists(HKEY root, const char *name, REGSAM view)
{
    HKEY key;
    if (RegOpenKeyExA(root, name, 0, KEY_READ | view, &key)) return FALSE;
    RegCloseKey(key);
    return TRUE;
}

static void test_registry(void)
{
    static const WCHAR new_name[] = L"renamed";
    NTSTATUS (WINAPI *rename_key)(HANDLE, UNICODE_STRING *) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtRenameKey");
    UNICODE_STRING name = { sizeof(new_name) - sizeof(WCHAR), sizeof(new_name), (WCHAR *)new_name };
    static const WCHAR target[] = L"\\Registry\\Machine\\Software\\win4wine-remembered-target";
    HKEY base, key, one, two;
    int i, same = 0, wrong = 0;

    RegCreateKeyA(HKEY_CURRENT_USER, BASE, &base);
    check(!exists(base, "sub", 0) && !exists(base, "sub", 0), "a missing key twice");
    RegCreateKeyA(base, "sub", &key);
    check(exists(base, "sub", 0) && exists(base, "SUB", 0), "it is there once this process made it");
    if (rename_key)
    {
        check(!exists(base, "renamed", 0), "the new name before");
        check(!rename_key(key, &name) && exists(base, "renamed", 0) && !exists(base, "sub", 0), "a renamed key");
    }
    RegCloseKey(key);
    RegDeleteKeyA(base, "renamed");
    RegDeleteKeyA(base, "sub");
    check(!exists(base, "renamed", 0) && !exists(base, "sub", 0), "a deleted key");

    for (i = 0; i < 3; i++)
    {
        if (exists(HKEY_CURRENT_USER, BASE "\\other", 0) || exists(base, "other", 0)) wrong++;
        ask(CREATE_KEY, 0);
        if (!exists(HKEY_CURRENT_USER, BASE "\\other", 0) || !exists(base, "other", 0)) wrong++;
        ask(DELETE_KEY, 0);
    }
    check(!wrong, "a key that another process makes and deletes");

    /* the handle of one key, then of another */
    RegCreateKeyA(base, "one", &one); RegCloseKey(one);
    RegCreateKeyA(base, "two\\deep", &two); RegCloseKey(two);
    for (i = wrong = 0; i < 50; i++)
    {
        RegCreateKeyA(base, "one", &one);  /* not set aside when it is closed */
        if (exists(one, "deep", 0)) wrong++;
        RegCloseKey(one);
        RegCreateKeyA(base, "two", &two);
        if (two == one) same++;
        if (!exists(two, "deep", 0)) wrong++;
        RegCloseKey(two);
    }
    check(!wrong && same, "a root handle that stands for another key");
    RegDeleteKeyA(base, "two\\deep"); RegDeleteKeyA(base, "two"); RegDeleteKeyA(base, "one");

    /* the 32-bit and the 64-bit view, and a link whose target comes later */
    exists(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", KEY_WOW64_32KEY);
    exists(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", KEY_WOW64_64KEY);
    if (!RegCreateKeyExA(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &key, NULL))
    {
        RegCloseKey(key);
        check(exists(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", KEY_WOW64_64KEY) &&
              !exists(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", KEY_WOW64_32KEY), "a key in one view only");
        RegDeleteKeyExA(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-view", KEY_WOW64_64KEY, 0);
    }
    if (!RegCreateKeyExA(base, "link", 0, NULL, REG_OPTION_VOLATILE | REG_OPTION_CREATE_LINK, KEY_ALL_ACCESS, NULL, &key, NULL))
    {
        HKEY t;
        check(!exists(base, "link", KEY_WOW64_64KEY), "a link without a value");
        RegSetValueExW(key, L"SymbolicLinkValue", 0, REG_LINK, (const BYTE *)target, sizeof(target) - sizeof(WCHAR));
        check(!exists(base, "link", KEY_WOW64_64KEY), "a link to a missing key");
        RegCreateKeyExA(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-target", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &t, NULL);
        check(exists(base, "link", KEY_WOW64_64KEY), "the link once its target is there");
        RegCloseKey(t);
        RegDeleteKeyExA(HKEY_LOCAL_MACHINE, "Software\\win4wine-remembered-target", KEY_WOW64_64KEY, 0);
        check(!exists(base, "link", KEY_WOW64_64KEY), "and gone again");
        { NTSTATUS (WINAPI *delete_key)(HANDLE) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtDeleteKey"); delete_key(key); }
        RegCloseKey(key);
    }
    RegCloseKey(base);
    RegDeleteKeyA(HKEY_CURRENT_USER, BASE);
}

static DWORD number(HKEY key)
{
    DWORD value = 0, type = 0, size = sizeof(value);
    LONG ret = RegQueryValueExA(key, "number", NULL, &type, (BYTE *)&value, &size);

    if (ret == ERROR_FILE_NOT_FOUND) return ~0u;
    return ret || type != REG_DWORD || size != sizeof(value) ? ~1u : value;
}

static void test_values(void)
{
    static const char longer[] = "a text of some length";
    char text[400], big[400];
    DWORD i, type, size, wrong = 0;
    HKEY key, again;

    RegCreateKeyA(HKEY_CURRENT_USER, BASE "\\values", &key); RegCloseKey(key);
    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\values", 0, KEY_ALL_ACCESS, &key);
    check(number(key) == ~0u && number(key) == ~0u, "a missing value twice");
    for (i = 1; i < 20; i++)
    {
        ask(SET_VALUE, i);
        if (number(key) != i || number(key) != i) wrong++;
        RegOpenKeyA(HKEY_CURRENT_USER, BASE "\\values", &again);
        if (number(again) != i) wrong++;
        RegCloseKey(again);
    }
    check(!wrong, "a value that another process changes");
    ask(DELETE_VALUE, 0);
    check(number(key) == ~0u, "and deletes");
    i = 7;
    RegSetValueExA(key, "number", 0, REG_DWORD, (BYTE *)&i, sizeof(i));
    check(number(key) == 7, "a value this process sets");

    RegSetValueExA(key, "text", 0, REG_SZ, (const BYTE *)longer, sizeof(longer));
    for (i = wrong = 0; i < 3; i++)
    {
        size = sizeof(text);
        if (RegQueryValueExA(key, "TEXT", NULL, &type, (BYTE *)text, &size) || type != REG_SZ ||
            size != sizeof(longer) || strcmp(text, longer)) wrong++;
        size = 4;
        if (RegQueryValueExA(key, "text", NULL, &type, (BYTE *)text, &size) != ERROR_MORE_DATA || size != sizeof(longer)) wrong++;
        if (RegQueryValueExA(key, "text", NULL, &type, NULL, &size) || size != sizeof(longer)) wrong++;
    }
    check(!wrong, "a text, with too small a buffer and with none");
    memset(big, 'b', sizeof(big));
    RegSetValueExA(key, "text", 0, REG_BINARY, (const BYTE *)big, sizeof(big));
    for (i = wrong = 0; i < 2; i++)
    {
        size = sizeof(text);
        if (RegQueryValueExA(key, "text", NULL, &type, (BYTE *)text, &size) || type != REG_BINARY ||
            size != sizeof(big) || memcmp(text, big, size)) wrong++;
    }
    check(!wrong, "long data in its place");
    RegSetValueExA(key, "text", 0, REG_SZ, (const BYTE *)"", 0);
    size = sizeof(text);
    check(!RegQueryValueExA(key, "text", NULL, &type, (BYTE *)text, &size) && !size &&
          !RegQueryValueExA(key, "text", NULL, &type, (BYTE *)text, &size) && !size, "a value without data");
    RegCloseKey(key);
    RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\values");
    RegDeleteKeyA(HKEY_CURRENT_USER, BASE);
}

static DWORD WINAPI open_and_close(void *arg)
{
    DWORD i, value, size, type, wrong = 0, want = (DWORD)(DWORD_PTR)arg;
    char name[64];
    HKEY key;

    for (i = 0; i < 3000; i++)
    {
        sprintf(name, BASE "\\thread%lu", (want + i) % 4);
        if (RegOpenKeyExA(HKEY_CURRENT_USER, name, 0, KEY_READ, &key)) { wrong++; continue; }
        size = sizeof(value);
        if (RegQueryValueExA(key, "number", NULL, &type, (BYTE *)&value, &size) || value != (want + i) % 4) wrong++;
        if (RegCloseKey(key)) wrong++;
    }
    return wrong;
}

static void test_closed_keys(void)
{
    LONG (WINAPI *close)(HANDLE) = (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtClose");
    HANDLE event, threads[4], copy;
    HKEY key, again, base;
    DWORD i, wrong, code;
    char name[64];

    RegCreateKeyA(HKEY_CURRENT_USER, BASE "\\closed\\sub", &key); RegCloseKey(key);
    code = RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_ALL_ACCESS, &key);
    if (code) printf("opening: error %lu\n", code);
    check(!close(key) && close(key) == (LONG)0xc0000008, "a key closes once only");

    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_ALL_ACCESS, &key);
    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_ALL_ACCESS, &again);
    check(key != again, "two open handles of a key differ");
    RegCloseKey(key); RegCloseKey(again);

    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_ALL_ACCESS, &key); RegCloseKey(key);
    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_QUERY_VALUE, &key);
    i = 1;
    check(RegSetValueExA(key, "number", 0, REG_DWORD, (BYTE *)&i, sizeof(i)) == ERROR_ACCESS_DENIED, "less access than before");
    RegCloseKey(key);

    /* closing the key signals the event of its notification */
    event = CreateEventA(NULL, TRUE, FALSE, NULL);
    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_ALL_ACCESS, &key);
    RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, event, TRUE);
    check(WaitForSingleObject(event, 0) == WAIT_TIMEOUT, "a notification waits");
    RegCloseKey(key);
    check(WaitForSingleObject(event, 1000) == WAIT_OBJECT_0, "until its key is closed");
    CloseHandle(event);

    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_READ, &key);
    SetHandleInformation(key, HANDLE_FLAG_PROTECT_FROM_CLOSE, HANDLE_FLAG_PROTECT_FROM_CLOSE);
    check(close(key), "a protected handle does not close");
    SetHandleInformation(key, HANDLE_FLAG_PROTECT_FROM_CLOSE, 0);
    check(!close(key), "and does without the protection");

    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_READ, &key);
    check(DuplicateHandle(GetCurrentProcess(), key, GetCurrentProcess(), &copy, 0, FALSE,
                          DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE) &&
          exists(copy, "sub", 0) && !close(copy), "a key that moved to another handle");

    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_READ, &key);
    close(key);
    check(!DuplicateHandle(GetCurrentProcess(), key, GetCurrentProcess(), &copy, 0, FALSE,
                           DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE), "a closed key is not moved");
    RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed", 0, KEY_READ, &key);
    check(!close((char *)key + 1) && close(key) == (LONG)0xc0000008, "the low bits of a handle do not matter");

    /* what was set aside is of the key that was deleted */
    exists(HKEY_CURRENT_USER, BASE "\\closed\\sub", 0);
    RegDeleteKeyA(HKEY_CURRENT_USER, BASE "\\closed\\sub");
    check(!exists(HKEY_CURRENT_USER, BASE "\\closed\\sub", 0), "a key deleted while set aside");
    RegCreateKeyA(HKEY_CURRENT_USER, BASE "\\closed\\sub\\new", &key); RegCloseKey(key);
    check(!RegOpenKeyExA(HKEY_CURRENT_USER, BASE "\\closed\\sub", 0, KEY_READ, &key) && exists(key, "new", 0),
          "and the new one of its name");
    RegCloseKey(key);

    RegCreateKeyA(HKEY_CURRENT_USER, BASE, &base);
    for (i = 0; i < 4; i++)
    {
        sprintf(name, "thread%lu", i);
        RegSetKeyValueA(base, name, "number", REG_DWORD, &i, sizeof(i));
    }
    for (i = 0; i < 4; i++) threads[i] = CreateThread(NULL, 0, open_and_close, (void *)(DWORD_PTR)i, 0, NULL);
    for (i = 0; i < 200; i++) { ask(CREATE_KEY, 0); ask(DELETE_KEY, 0); }
    for (i = wrong = 0; i < 4; i++)
    {
        WaitForSingleObject(threads[i], INFINITE);
        GetExitCodeThread(threads[i], &code);
        wrong += code;
        CloseHandle(threads[i]);
    }
    check(!wrong, "four threads that open, read and close");
    for (i = 0; i < 4; i++) { sprintf(name, "thread%lu", i); RegDeleteKeyA(base, name); }
    RegDeleteKeyA(base, "closed\\sub\\new"); RegDeleteKeyA(base, "closed\\sub"); RegDeleteKeyA(base, "closed");
    RegCloseKey(base);
    RegDeleteKeyA(HKEY_CURRENT_USER, BASE);
}

static void test_toplevel_events(void)
{
    /* the bridge's flag: nothing about children (0x8016 is an event nobody else hooks) */
    HWND child = CreateWindowA("STATIC", "", WS_CHILD, 0, 0, 9, 9, mine, NULL, NULL, NULL);
    HWINEVENTHOOK hook = SetWinEventHook(0x8016, 0x8016, NULL, on_event, 0, 0, WINEVENT_OUTOFCONTEXT | 0x1000), all;
    int before = events;

    NotifyWinEvent(0x8016, child, 1234, 0);
    NotifyWinEvent(0x8016, mine, 1234, 0);
    pump(200);
    check(events == before + 1, "a hook for toplevel windows only");
    all = SetWinEventHook(0x8016, 0x8016, NULL, on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    NotifyWinEvent(0x8016, child, 1234, 0);
    pump(200);
    check(events == before + 2, "and one for all next to it");
    UnhookWinEvent(hook);
    UnhookWinEvent(all);
    DestroyWindow(child);
}

static void test_events(void)
{
    HWINEVENTHOOK hook;

    /* 0x8017, 0x8019: object events that nothing in the session hooks; 0x7001: outside the known ranges */
    NotifyWinEvent(0x8017, mine, 1234, 0);
    hook = SetWinEventHook(0x8017, 0x8017, NULL, on_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    NotifyWinEvent(0x8017, mine, 1234, 0);
    pump(200);
    check(events == 1, "an event after this process hooked it");
    UnhookWinEvent(hook);
    NotifyWinEvent(0x8017, mine, 1234, 0);
    pump(100);
    check(events == 1, "no event after the hook is gone");
    NotifyWinEvent(0x8019, mine, 1234, 0);
    NotifyWinEvent(0x7001, mine, 1234, 0);
    ask(HOOK, 0x8019);
    ask(HOOK, 0x7001);
    NotifyWinEvent(0x8019, mine, 1234, 0);
    NotifyWinEvent(0x7001, mine, 1234, 0);
    check(ask(HOOK_COUNT, 0) == 2, "events that another process hooked later");
}

static void test_owner(void)
{
    HWND owned = (HWND)ask(MAKE_WINDOW, 0), first = (HWND)ask(NEW_OWNER, 0), second;

    check(owned && GetWindow(owned, GW_OWNER) == first, "the owner of another process's window");
    second = (HWND)ask(NEW_OWNER, 1);
    check(second != first && GetWindow(owned, GW_OWNER) == second, "its new owner");
    ask(NEW_OWNER, 2);
    check(!GetWindow(owned, GW_OWNER), "no owner any more");
    SetLastError(0);
    check(!GetWindow((HWND)0xdead, GW_OWNER) && GetLastError(), "a wrong window");
}

static void test_shell_hooks(void)
{
    HWND top = CreateWindowA("STATIC", "icon", WS_OVERLAPPEDWINDOW, 0, 0, 90, 90, NULL, NULL, NULL, NULL);
    HICON a = LoadIconA(NULL, (const char *)IDI_ERROR), b = LoadIconA(NULL, (const char *)IDI_WARNING);

    SendMessageA(top, WM_SETICON, ICON_BIG, (LPARAM)a);
    RegisterShellHookWindow(mine);
    SendMessageA(top, WM_SETICON, ICON_BIG, (LPARAM)b);
    pump(100);
    check(redraws == 1, "a shell hook window hears of a new icon");
    ask(SHELL_HOOK, 0);
    SendMessageA(top, WM_SETICON, ICON_BIG, (LPARAM)a);
    pump(100);
    check(redraws == 2 && ask(REDRAWS, 0) == 1, "so does one that another process registers later");
    DeregisterShellHookWindow(mine);
    SendMessageA(top, WM_SETICON, ICON_BIG, (LPARAM)b);
    pump(100);
    check(redraws == 2 && ask(REDRAWS, 0) == 2, "and not the one that left");
    DestroyWindow(top);
}

/* the mount manager's DEFINE_UNIX_DRIVE of Wine: struct mountmgr_unix_drive */
static BOOL define_drive(char letter, UINT type, const char *path)
{
    struct { ULONG size, type, fs_type, serial; ULONGLONG dev; WCHAR letter; USHORT mount_point_offset, device_offset, label_offset; char path[64]; } in = {0};
    HANDLE mgr = CreateFileA("\\\\.\\MountPointManager", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, 0);
    DWORD bytes;
    BOOL ret;

    in.size = sizeof(in); in.type = type; in.letter = letter;
    if (path) { in.mount_point_offset = (char *)in.path - (char *)&in; strcpy(in.path, path); }
    ret = DeviceIoControl(mgr, CTL_CODE('m', 32, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS), &in, sizeof(in), NULL, 0, &bytes, NULL);
    CloseHandle(mgr);
    return ret;
}

static void test_drives(void)
{
    check(GetDriveTypeA("Q:\\") == DRIVE_NO_ROOT_DIR && GetDriveTypeA("Q:\\") == DRIVE_NO_ROOT_DIR, "no drive Q:");
    if (!define_drive('q', DRIVE_FIXED, "/tmp")) { check(0, "defining drive Q:"); return; }
    check(GetDriveTypeA("Q:\\") == DRIVE_FIXED && GetDriveTypeA("q:\\") == DRIVE_FIXED, "a new hard disk Q:");
    define_drive('q', DRIVE_REMOTE, "/tmp");
    check(GetDriveTypeA("Q:\\") == DRIVE_REMOTE, "it became a network drive");
    define_drive('q', DRIVE_CDROM, "/tmp");
    check(GetDriveTypeA("Q:\\") == DRIVE_CDROM, "and a CD-ROM drive");
    define_drive('q', DRIVE_NO_ROOT_DIR, NULL);
    check(GetDriveTypeA("Q:\\") == DRIVE_NO_ROOT_DIR, "and is gone");
    check(GetDriveTypeA("C:\\") == DRIVE_FIXED, "C: is a hard disk");
}

int main(int argc, char **argv)
{
    WNDCLASSA wc = {0};
    MSG msg;

    (void)argv;
    wc.lpfnWndProc = proc;
    wc.lpszClassName = argc > 1 ? "w4w-remembered-helper" : "w4w-remembered";
    RegisterClassA(&wc);
    mine = CreateWindowA(wc.lpszClassName, "", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    shell_message = RegisterWindowMessageA("SHELLHOOK");
    if (argc > 1)
    {
        while (GetMessageA(&msg, NULL, 0, 0) > 0) DispatchMessageA(&msg);
        return 0;
    }
    else
    {
        STARTUPINFOA si = {0};
        PROCESS_INFORMATION pi;
        char line[MAX_PATH + 16];
        int i;

        si.cb = sizeof(si);
        line[0] = '"';
        GetModuleFileNameA(NULL, line + 1, MAX_PATH);
        strcat(line, "\" helper");
        if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("FAIL no helper\n"); return 1; }
        for (i = 0; i < 100 && !(helper = FindWindowA("w4w-remembered-helper", NULL)); i++) Sleep(50);
        check(helper != NULL, "the helper process");
        if (!helper) return 1;
    }
    test_registry();
    test_values();
    test_closed_keys();
    test_events();
    test_toplevel_events();
    test_owner();
    test_shell_hooks();
    test_drives();
    ask(QUIT, 0);
    printf("%d failures\n", failures);
    return failures != 0;
}
