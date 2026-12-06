/* Stand-ins for the XP programs the prefix does not have.
 *
 * One source, built under four names by bridge-wm/build.sh and installed into
 * the 32-bit system directory (prefix/extras.py) only where XP's own file is
 * missing:
 *   hnetwiz.dll   "Set up a home or small office network" (HomeNetWizardRunDll)
 *   wzcdlg.dll    "Set up a wireless network ..." (FlashConfigCreateNetwork)
 *   powercfg.cpl  Power Options, which Display Properties' Power button runs
 *   ncpa.cpl      Network Connections, Properties of My Network Places
 * What it does depends on the file's own name (see "programs"): it says "Not
 * implemented yet." in an information box, or, where a Linux program does the
 * job, starts that through /usr/bin/env, as iexplore.exe does, and says it only
 * when the program is not installed. As a control panel item it takes its
 * icon from the XP files in C:\xp\tray, when there. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cpl.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

static HINSTANCE module;

static const struct
{
    const WCHAR *file;      /* this file's name without its extension */
    const WCHAR *title;     /* the entry's name */
    const WCHAR *info;      /* the control panel item's description */
    const WCHAR *program;   /* the Linux program that does it, or NULL */
    const WCHAR *icons;     /* XP's file with the icon (icon 0), or NULL */
} programs[] = {
    {L"hnetwiz", L"Network Setup", L"", NULL, NULL},
    {L"wzcdlg", L"Wireless Network Setup", L"", NULL, NULL},
    {L"powercfg", L"Power Options", L"Configure energy-saving settings for your computer.", NULL,
     L"C:\\xp\\tray\\powercfg.cpl"},
    {L"ncpa", L"Network Connections", L"Connect to other computers, networks and the Internet.",
     L"nm-connection-editor", L"C:\\xp\\tray\\netshell.dll"},
};

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

static int which(void)
{
    WCHAR path[MAX_PATH], *name, *dot;
    GetModuleFileNameW(module, path, MAX_PATH);
    name = wcsrchr(path, '\\');
    name = name ? name + 1 : path;
    if ((dot = wcsrchr(name, '.'))) *dot = 0;
    for (int i = 0; i < (int)ARRAYSIZE(programs); i++)
        if (!_wcsicmp(name, programs[i].file)) return i;
    return 0;
}

/* Run "/usr/bin/env -u WINEDEBUG -u WINEDLLOVERRIDES /bin/sh -c SCRIPT"; wait for it if WAIT. */
static BOOL sh(const WCHAR *script, BOOL wait, DWORD *code)
{
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    WCHAR line[512];
    swprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG -u WINEDLLOVERRIDES /bin/sh -c \"%ls\"", script);
    if (!CreateProcessW(L"Z:\\usr\\bin\\env", line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup, &process))
        return FALSE;
    CloseHandle(process.hThread);
    if (wait)
    {
        WaitForSingleObject(process.hProcess, 10000);
        if (code && !GetExitCodeProcess(process.hProcess, code)) *code = 1;
    }
    CloseHandle(process.hProcess);
    return TRUE;
}

static void run(HWND owner)
{
    int i = which();
    WCHAR script[256];
    DWORD code = 1;
    if (programs[i].program)
    {
        swprintf(script, ARRAYSIZE(script), L"command -v %ls >/dev/null", programs[i].program);
        if (sh(script, TRUE, &code) && !code)
        {
            swprintf(script, ARRAYSIZE(script), L"exec %ls", programs[i].program);
            if (sh(script, FALSE, NULL)) return;
        }
    }
    MessageBoxW(owner, L"Not implemented yet.", programs[i].title, MB_OK | MB_ICONINFORMATION);
}

/* rundll32's entry points: void CALLBACK Entry(HWND, HINSTANCE, LPSTR, int) */
void CALLBACK HomeNetWizardRunDll(HWND owner, HINSTANCE instance, LPSTR line, int show)
{
    (void)instance; (void)line; (void)show;
    run(owner);
}

void CALLBACK FlashConfigCreateNetwork(HWND owner, HINSTANCE instance, LPSTR line, int show)
{
    (void)instance; (void)line; (void)show;
    run(owner);
}

LONG APIENTRY CPlApplet(HWND owner, UINT message, LPARAM param1, LPARAM param2)
{
    int i = which();
    (void)param1;
    switch (message)
    {
    case CPL_INIT:
        return TRUE;
    case CPL_GETCOUNT:
        return 1;
    case CPL_INQUIRE:
    {
        CPLINFO *info = (CPLINFO *)param2;
        info->idIcon = CPL_DYNAMIC_RES;
        info->idName = CPL_DYNAMIC_RES;
        info->idInfo = CPL_DYNAMIC_RES;
        info->lData = 0;
        return TRUE;
    }
    case CPL_NEWINQUIRE:
    {
        NEWCPLINFOW *info = (NEWCPLINFOW *)param2;
        memset(info, 0, sizeof(*info));
        info->dwSize = sizeof(*info);
        if (programs[i].icons) info->hIcon = ExtractIconW(module, programs[i].icons, 0);
        wcsncpy(info->szName, programs[i].title, ARRAYSIZE(info->szName) - 1);
        wcsncpy(info->szInfo, programs[i].info, ARRAYSIZE(info->szInfo) - 1);
        return TRUE;
    }
    case CPL_DBLCLK:
        run(owner);
        return TRUE;
    }
    return 0;
}
