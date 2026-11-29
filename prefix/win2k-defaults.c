/* Apply the AddReg-only INF assembled from the user's setup media. */
#include <stdio.h>
#include <windows.h>
#include <commctrl.h>
#include <setupapi.h>
#include <shlobj.h>

typedef void (WINAPI *shell_settings)(LPSHELLSTATE, DWORD, BOOL);

static BOOL set_web_view(BOOL restore)
{
    static const WCHAR explorer[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer";
    struct { DWORD size; SHELLSTATE state; } saved;
    DWORD size = sizeof(saved), enabled = TRUE;
    if (restore && RegGetValueW(HKEY_CURRENT_USER, explorer, L"ShellState", RRF_RT_REG_BINARY,
                               NULL, &saved, &size) == ERROR_SUCCESS &&
        size == sizeof(saved) && saved.size == sizeof(saved))
        enabled = !!saved.state.fWebView;

    HMODULE shell = LoadLibraryW(L"shell32.dll");
    if (!shell) return FALSE;
    /* The Windows 2000 shell exports SHGetSetSettings by ordinal. */
    shell_settings settings = (shell_settings)(void *)GetProcAddress(shell, MAKEINTRESOURCEA(68));
    BOOL applied = FALSE;
    if (settings)
    {
        SHELLSTATE state = {0};
        /* Persist ShellState even in a new profile where the selected
         * value already equals the native shell's in-memory default. */
        state.fWebView = !enabled;
        settings(&state, SSF_WEBVIEW, TRUE);
        state.fWebView = enabled;
        settings(&state, SSF_WEBVIEW, TRUE);
        /* The shell can skip persisting a value that equals its default. */
        if (RegSetKeyValueW(HKEY_CURRENT_USER,
                           L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                           L"WebView", REG_DWORD, &enabled, sizeof(enabled)) == ERROR_SUCCESS)
        {
            state.fWebView = !enabled;
            settings(&state, SSF_WEBVIEW, FALSE);
            applied = !!state.fWebView == enabled;
        }
    }
    FreeLibrary(shell);
    return applied;
}

static BOOL layout_taskbar(HWND rebar, LONG_PTR bands)
{
    RECT client, quick, tasks;
    HWND toolbar = FindWindowExW(rebar, NULL, TOOLBARCLASSNAMEW, NULL);
    HWND list = FindWindowExW(rebar, NULL, L"MSTaskSwWClass", NULL);
    if (!toolbar || !list || !GetWindowRect(toolbar, &quick) || !GetWindowRect(list, &tasks))
        return FALSE;
    if (quick.left < tasks.left) return TRUE;
    if (bands != 2 || !GetClientRect(rebar, &client) || !SendMessageW(rebar, RB_MOVEBAND, 1, 0))
        return FALSE;
    LPARAM size = MAKELPARAM(client.right, client.bottom);
    SendMessageW(rebar, WM_SIZE, SIZE_RESTORED, size);
    SendMessageW(rebar, RB_MINIMIZEBAND, 0, 0);
    SendMessageW(rebar, RB_MAXIMIZEBAND, 1, FALSE);
    SendMessageW(rebar, WM_SIZE, SIZE_RESTORED, size);
    return GetWindowRect(toolbar, &quick) && GetWindowRect(list, &tasks) && quick.left < tasks.left;
}

static BOOL wait_for_taskbar_menu(DWORD thread)
{
    ULONGLONG deadline = GetTickCount64() + 5000;
    do
    {
        GUITHREADINFO info = {.cbSize = sizeof(info)};
        if (GetGUIThreadInfo(thread, &info) && (info.flags & GUI_INMENUMODE)) return TRUE;
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return FALSE;
}

/* Only setup calls this, in a private Xvfb display and a new prefix. Let
 * Explorer create and save its own toolbar and taskbar layout. */
static BOOL set_quick_launch(void)
{
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION shell;
    if (!CreateProcessW(L"C:\\win2k\\w2k-explorer.exe", NULL, NULL, NULL, FALSE, 0,
                        NULL, NULL, &startup, &shell)) return FALSE;
    CloseHandle(shell.hThread);

    HWND taskbar = NULL, rebar = NULL;
    DWORD thread = 0;
    LONG_PTR bands = 0;
    ULONGLONG deadline = GetTickCount64() + 15000;
    do
    {
        DWORD owner = 0;
        taskbar = FindWindowW(L"Shell_TrayWnd", NULL);
        thread = GetWindowThreadProcessId(taskbar, &owner);
        if (owner == shell.dwProcessId)
        {
            rebar = FindWindowExW(taskbar, NULL, REBARCLASSNAMEW, NULL);
            if (rebar && (bands = SendMessageW(rebar, RB_GETBANDCOUNT, 0, 0))) break;
        }
    } while (GetTickCount64() < deadline && WaitForSingleObject(shell.hProcess, 25) == WAIT_TIMEOUT);
    CloseHandle(shell.hProcess);
    if (!bands) return FALSE;
    if (bands > 1) return TRUE;

    RECT rect;
    if (!GetWindowRect(taskbar, &rect) ||
        !PostMessageW(taskbar, WM_CONTEXTMENU, (WPARAM)taskbar,
                      MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2)) ||
        !wait_for_taskbar_menu(thread))
        return FALSE;

    /* T opens Toolbars and Q selects Quick Launch in both supported languages. */
    if (!PostMessageW(taskbar, WM_CHAR, L't', 0) || !PostMessageW(taskbar, WM_CHAR, L'q', 0))
        return FALSE;
    deadline = GetTickCount64() + 5000;
    do
    {
        bands = SendMessageW(rebar, RB_GETBANDCOUNT, 0, 0);
        if (bands > 1) return layout_taskbar(rebar, bands);
        Sleep(25);
    } while (GetTickCount64() < deadline);
    PostMessageW(taskbar, WM_CANCELMODE, 0, 0);
    return FALSE;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc != 2) return 2;
    if (!lstrcmpW(argv[1], L"--web-view"))
        return !set_web_view(FALSE);
    if (!lstrcmpW(argv[1], L"--restore-web-view"))
        return !set_web_view(TRUE);
    if (!lstrcmpW(argv[1], L"--quick-launch"))
    {
        if (set_quick_launch()) return 0;
        fprintf(stderr, "Could not enable Quick Launch in the Windows 2000 taskbar.\n");
        return 1;
    }
    HINF file = SetupOpenInfFileW(argv[1], NULL, INF_STYLE_WIN4, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "Cannot open the local setup defaults: %lu\n", GetLastError());
        return 1;
    }
    BOOL installed = SetupInstallFromInfSectionW(NULL, file, L"Win4WineDefaults", SPINST_REGISTRY,
                                                  NULL, NULL, 0, NULL, NULL, NULL, NULL);
    DWORD error = GetLastError();
    SetupCloseInfFile(file);
    if (!installed) fprintf(stderr, "Cannot apply the local setup defaults: %lu\n", error);
    return !installed;
}
