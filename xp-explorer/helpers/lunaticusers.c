/* LunaticOS's stand-in for XP's User Accounts control panel (nusrmgr.cpl).
 *
 * XP's Control Panel starts C:\windows\system32\nusrmgr.cpl for its User
 * Accounts category, and lists it in Classic View. XP's own file is an HTML
 * application that does not work here yet (plans/samba.md, part C), so this
 * applet, built as nusrmgr.cpl and put in its place (prefix/extras.py), opens
 * XP's other User Accounts dialog, netplwiz.dll's, as "control
 * userpasswords2" does, and takes its Advanced tab away: stored passwords, the
 * .NET Passport wizard, Local Users and Groups and Ctrl+Alt+Delete at logon,
 * none of which does anything here.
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
 * control.exe (patch 0186). In this 32-bit process the system directory is the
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
        open_accounts(window);
        return 0;
    }
    /* CPL_STARTWPARMS among them: 0 has the caller send CPL_DBLCLK. */
    return 0;
}
