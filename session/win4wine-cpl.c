/* Control Panel entries for Win4Wine and the Win2k shell. */
#include <windows.h>
#include <cpl.h>
#include <shellapi.h>
#include "win4wine-cpl.h"

static HINSTANCE module;

static const CPLINFO applets[] = {
    {IDI_W4W_SETTINGS, IDS_SETTINGS, IDS_SETTINGS_INFO, 0},
    {CPL_DYNAMIC_RES, IDS_SYSTEM, IDS_SYSTEM_INFO, 0},
    {CPL_DYNAMIC_RES, IDS_NETWORK, IDS_NETWORK_INFO, 0},
};

static HICON applet_icon(const CPLINFO *entry)
{
    if (entry->idIcon != CPL_DYNAMIC_RES)
        return LoadIconW(module, MAKEINTRESOURCEW(entry->idIcon));

    if (entry->idName == IDS_NETWORK)
    {
        /* The original Network Connections folder uses icon index 0 in netshell.dll. */
        HICON icon = NULL;
        if (ExtractIconExW(L"C:\\win2k\\res\\netshell.dll", 0, &icon, NULL, 1) == 1 && icon)
            return icon;
        return LoadIconW(module, MAKEINTRESOURCEW(IDI_W4W_NETWORK));
    }

    /* The Windows 2000 applet reports icon group 1 in CPL_INQUIRE.
     * Read that resource without loading the applet's code into Explorer. */
    HMODULE source = LoadLibraryExW(L"C:\\win2k\\native\\sysdm.cpl", NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!source) return NULL;
    HICON icon = LoadImageW(source, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    FreeLibrary(source);
    return icon;
}

HICON win4wine_icon(void)
{
    return LoadIconW(module, MAKEINTRESOURCEW(IDI_W4W_SETTINGS));
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}

__declspec(dllexport) LONG CALLBACK CPlApplet(HWND window, UINT message, LPARAM index, LPARAM data)
{
    if (message == CPL_INIT) return TRUE;
    if (message == CPL_GETCOUNT) return ARRAYSIZE(applets);
    if (index < 0 || (ULONG_PTR)index >= ARRAYSIZE(applets)) return 0;
    const CPLINFO *entry = &applets[index];
    switch (message)
    {
    case CPL_INQUIRE:
        *(CPLINFO *)data = *entry;
        break;
    case CPL_NEWINQUIRE:
    {
        /* Older shells can supply the ANSI structure. A zeroed buffer is
         * the legacy form; use Unicode when the host declares its size. */
        NEWCPLINFOW *wide = (NEWCPLINFOW *)data;
        if (wide->dwSize == sizeof(*wide))
        {
            ZeroMemory(wide, sizeof(*wide));
            wide->dwSize = sizeof(*wide);
            wide->hIcon = applet_icon(entry);
            LoadStringW(module, entry->idName, wide->szName, ARRAYSIZE(wide->szName));
            LoadStringW(module, entry->idInfo, wide->szInfo, ARRAYSIZE(wide->szInfo));
        }
        else
        {
            NEWCPLINFOA *ansi = (NEWCPLINFOA *)data;
            ZeroMemory(ansi, sizeof(*ansi));
            ansi->dwSize = sizeof(*ansi);
            ansi->hIcon = applet_icon(entry);
            LoadStringA(module, entry->idName, ansi->szName, ARRAYSIZE(ansi->szName));
            LoadStringA(module, entry->idInfo, ansi->szInfo, ARRAYSIZE(ansi->szInfo));
        }
        break;
    }
    case CPL_DBLCLK:
    case CPL_STARTWPARMSA:
    case CPL_STARTWPARMSW:
        if (index)
        {
            const WCHAR *target = index == 1 ? L"C:\\win2k\\win2k-system.exe" :
                                               L"C:\\win2k\\xptray.exe";
            ShellExecuteW(window, L"open", target, index == 2 ? L"connections" : NULL, NULL, SW_SHOWNORMAL);
        }
        else win4wine_properties(window, module);
        return message != CPL_DBLCLK;
    }
    return 0;
}
