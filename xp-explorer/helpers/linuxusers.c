/* win4wine's stand-in for XP's User Accounts control panel (nusrmgr.cpl), for
 * a prefix without XP's own: one whose XP files were extracted before it was
 * among them, say (w4w extras, useraccounts.go).
 *
 * XP's Control Panel starts C:\windows\system32\nusrmgr.cpl for its User
 * Accounts category, and lists it in Classic View. This applet, built as
 * nusrmgr.cpl and put in its place, shows a dialog with two of XP's tasks:
 *
 * - the accounts themselves: netplwiz.dll's dialog, as "control userpasswords2"
 *   opens it, without its Advanced tab (stored passwords, the .NET Passport
 *   wizard, Local Users and Groups and Ctrl+Alt+Delete at logon, none of which
 *   does anything here);
 * - "Change the way users log on or off": the Welcome screen and Fast User
 *   Switching, which needs it, as in XP. They are written to
 *   /etc/win4wine/greeter.json through the account helper (session/account.c,
 *   "logon"), which asks for an administrator's password. The logon screen
 *   reads the file at each logon, and the running session watches it.
 *
 * Its name, description and icon are those of XP's shell32.dll, which is the
 * one loaded where XP's Control Panel runs applets, read when asked for: no
 * Microsoft file is in this one.
 *
 * Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <cpl.h>
#include <prsht.h>
#include <string.h>

#include "linuxhelper.h"
#include "logonoptions.h"
#include "linuxusers.h"

/* XP shell32.dll's "User Accounts", "Change user account settings and
 * passwords." and the icon of the two users. */
#define NAME_STRING 32002
#define INFO_STRING 32020
#define USERS_ICON 269

/* The Advanced tab's place in netplwiz's dialog. */
#define ADVANCED_PAGE 1
/* How long to wait for the dialog, and how often to look for it, in ms. */
#define DIALOG_WAIT 60000
#define LOOK_EVERY 20

static HINSTANCE module;

static void text(HMODULE shell32, UINT id, const WCHAR *otherwise, WCHAR *buffer, int chars)
{
    if (!shell32 || !LoadStringW(shell32, id, buffer, chars)) lstrcpynW(buffer, otherwise, chars);
}

static void inquire(NEWCPLINFOW *info)
{
    HMODULE shell32 = GetModuleHandleW(L"shell32.dll");

    ZeroMemory(info, sizeof(*info));
    info->dwSize = sizeof(*info);
    text(shell32, NAME_STRING, L"User Accounts", info->szName, ARRAYSIZE(info->szName));
    text(shell32, INFO_STRING, L"Change user account settings and passwords.", info->szInfo,
         ARRAYSIZE(info->szInfo));
    /* A shared icon: whoever destroys it does no harm. */
    if (shell32) info->hIcon = LoadIconW(shell32, MAKEINTRESOURCEW(USERS_ICON));
    if (!info->hIcon) info->hIcon = LoadIconW(NULL, (const WCHAR *)IDI_APPLICATION);
}

struct search
{
    DWORD process;
    BOOL found;
};

/* PSM_REMOVEPAGE carries no pointer, so it crosses processes. It is posted: the
 * dialog's own message loop then handles it when the dialog has set itself up,
 * and before it is first painted if it was found early enough. */
static BOOL CALLBACK remove_page(HWND window, LPARAM parameter)
{
    struct search *search = (struct search *)parameter;
    DWORD process = 0;

    GetWindowThreadProcessId(window, &process);
    if (process != search->process || !FindWindowExW(window, NULL, WC_TABCONTROLW, NULL)) return TRUE;
    search->found = PostMessageW(window, PSM_REMOVEPAGE, ADVANCED_PAGE, 0);
    return !search->found;
}

/* Waits for the dialog of the process just started, the one window of it with
 * tabs until the user opens another, and takes its Advanced tab away. Gives up
 * when the process ends, as after "You must be a member of the Administrators
 * group". */
static void hide_advanced_tab(const PROCESS_INFORMATION *started)
{
    struct search search = { started->dwProcessId, FALSE };
    DWORD since = GetTickCount();

    do
    {
        EnumWindows(remove_page, (LPARAM)&search);
    }
    while (!search.found && GetTickCount() - since < DIALOG_WAIT &&
           WaitForSingleObject(started->hProcess, LOOK_EVERY) == WAIT_TIMEOUT);
}

/* The dialog gets a rundll32 of its own, with the command line of Wine's
 * control.exe (patch control-external-userpasswords2). In this 32-bit process the system directory is the
 * 32-bit one, where XP's netplwiz.dll is. */
static void open_accounts(HWND owner)
{
    static const WCHAR program[] = L"\\rundll32.exe";
    WCHAR path[MAX_PATH], line[MAX_PATH + 40];
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    UINT length = GetSystemDirectoryW(path, ARRAYSIZE(path));

    if (!length || length + ARRAYSIZE(program) > ARRAYSIZE(path)) return;
    lstrcatW(path, program);
    ZeroMemory(&startup, sizeof(startup));
    startup.cb = sizeof(startup);
    wsprintfW(line, L"\"%s\" netplwiz.dll,UsersRunDll", path);
    if (!CreateProcessW(path, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        MessageBoxW(owner, L"User Accounts could not be opened.", L"User Accounts", MB_OK | MB_ICONERROR);
        return;
    }
    hide_advanced_tab(&process);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

/* ---- Change the way users log on or off ---------------------------------- */

/* Writes OPTIONS; FALSE when they are not written, said if not by choice. */
static BOOL write_options(HWND dialog, const struct options *options)
{
    DWORD error;

    SetCursor(LoadCursorW(NULL, (const WCHAR *)IDC_WAIT));
    error = save_options(options);
    if (!error) return TRUE;
    if (error == ERROR_ACCESS_DENIED)
        MessageBoxW(dialog, L"You must be an administrator to change how users log on or off.",
                    L"User Accounts", MB_OK | MB_ICONERROR);
    else if (error != ERROR_CANCELLED)
        MessageBoxW(dialog, L"The logon options could not be changed. Run win4wine's scripts/setup.sh "
                    L"for the XP shell with --greeter, then try again.", L"User Accounts", MB_OK | MB_ICONERROR);
    return FALSE;
}

/* The dialog's check boxes, Fast User Switching only with the Welcome screen. */
static struct options chosen(HWND dialog)
{
    struct options options;

    options.welcome = IsDlgButtonChecked(dialog, IDC_WELCOME) == BST_CHECKED;
    options.switching = options.welcome && IsDlgButtonChecked(dialog, IDC_SWITCHING) == BST_CHECKED;
    return options;
}

static void show_options(HWND dialog, const struct options *options)
{
    CheckDlgButton(dialog, IDC_WELCOME, options->welcome ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dialog, IDC_SWITCHING, options->switching ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(dialog, IDC_SWITCHING), options->welcome);
}

/* Writes what was chosen if it differs from WRITTEN. */
static BOOL apply(HWND dialog, struct options *written)
{
    struct options options = chosen(dialog);

    if (options.welcome == written->welcome && options.switching == written->switching) return TRUE;
    EnableWindow(dialog, FALSE);
    if (write_options(dialog, &options)) *written = options;
    EnableWindow(dialog, TRUE);
    SetForegroundWindow(dialog);
    return options.welcome == written->welcome && options.switching == written->switching;
}

static void update_apply(HWND dialog, const struct options *written)
{
    struct options options = chosen(dialog);
    BOOL changed = options.welcome != written->welcome || options.switching != written->switching;

    /* The default button must not be left disabled with the focus. */
    if (!changed && GetFocus() == GetDlgItem(dialog, IDC_APPLY))
        SendMessageW(dialog, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(dialog, IDOK), TRUE);
    EnableWindow(GetDlgItem(dialog, IDC_APPLY), changed);
}

static INT_PTR CALLBACK accounts_dialog(HWND dialog, UINT message, WPARAM first, LPARAM second)
{
    static struct options written;
    struct options options;
    HMODULE shell32;
    HICON icon;

    (void)second;
    switch (message)
    {
    case WM_INITDIALOG:
        shell32 = GetModuleHandleW(L"shell32.dll");
        if (shell32 && (icon = LoadIconW(shell32, MAKEINTRESOURCEW(USERS_ICON))))
            SendMessageW(dialog, WM_SETICON, ICON_BIG, (LPARAM)icon);
        if (!read_options(&written))
        {
            EnableWindow(GetDlgItem(dialog, IDC_WELCOME), FALSE);
            show_options(dialog, &written);
            EnableWindow(GetDlgItem(dialog, IDC_SWITCHING), FALSE);
        }
        else show_options(dialog, &written);
        update_apply(dialog, &written);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(first))
        {
        case IDC_MANAGE:
            open_accounts(dialog);
            return TRUE;
        case IDC_WELCOME:
            options = chosen(dialog);
            /* As XP: unchecking the Welcome screen unchecks switching too. */
            show_options(dialog, &options);
            update_apply(dialog, &written);
            return TRUE;
        case IDC_SWITCHING:
            update_apply(dialog, &written);
            return TRUE;
        case IDC_APPLY:
            apply(dialog, &written);
            update_apply(dialog, &written);
            return TRUE;
        case IDOK:
            if (apply(dialog, &written)) EndDialog(dialog, IDOK);
            else update_apply(dialog, &written);
            return TRUE;
        case IDCANCEL:
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

/* The dialog with this file's manifest, whatever the host process has. */
static void show_accounts(HWND owner)
{
    WCHAR path[MAX_PATH];
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES };
    ACTCTXW context = {0};
    HANDLE handle = INVALID_HANDLE_VALUE;
    ULONG_PTR cookie = 0;

    if (GetModuleFileNameW(module, path, ARRAYSIZE(path)))
    {
        context.cbSize = sizeof(context);
        context.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
        context.lpSource = path;
        context.lpResourceName = MAKEINTRESOURCEW(123);
        handle = CreateActCtxW(&context);
        if (handle != INVALID_HANDLE_VALUE && !ActivateActCtx(handle, &cookie)) cookie = 0;
    }
    InitCommonControlsEx(&controls);
    DialogBoxParamW(module, MAKEINTRESOURCEW(IDD_ACCOUNTS), owner, accounts_dialog, 0);
    if (cookie) DeactivateActCtx(0, cookie);
    if (handle != INVALID_HANDLE_VALUE) ReleaseActCtx(handle);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}

LONG CALLBACK CPlApplet(HWND window, UINT message, LPARAM first, LPARAM second)
{
    (void)first;
    switch (message)
    {
    case CPL_INIT:
        return TRUE;
    case CPL_GETCOUNT:
        return 1;
    case CPL_INQUIRE:
    {
        /* Everything is asked for again with CPL_NEWINQUIRE, as the resources
         * are not in this file. */
        CPLINFO *info = (CPLINFO *)second;

        info->idIcon = CPL_DYNAMIC_RES;
        info->idName = CPL_DYNAMIC_RES;
        info->idInfo = CPL_DYNAMIC_RES;
        info->lData = 0;
        return 0;
    }
    case CPL_NEWINQUIRE:
        inquire((NEWCPLINFOW *)second);
        return 0;
    case CPL_DBLCLK:
        show_accounts(window);
        return 0;
    }
    /* CPL_STARTWPARMS among them: 0 has the caller send CPL_DBLCLK. */
    return 0;
}
