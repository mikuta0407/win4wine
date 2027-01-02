/* Pin shortcuts to Windows 7's taskbar, as Windows 7 pins its defaults at a
 * user's first logon.
 *   taskbar-pin.exe LINK...
 * Runs each LINK's "taskbarpin" verb (Windows 7's Taskband Pin handler, the
 * shell's "Pin to Taskbar"); the taskbar adds the item and keeps it like one
 * pinned by hand. w4w runs it once from HKCU's RunOnce, which Windows 7's
 * explorer runs after it has made its taskbar. The items end up in the order
 * of the arguments, also those that were pinned before. Prints "ok LINK" or
 * "fail ERROR LINK" per link. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdio.h>

static BOOL run_verb(const WCHAR *verb, const WCHAR *link)
{
    SHELLEXECUTEINFOW info;

    ZeroMemory(&info, sizeof(info));
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = verb;
    info.lpFile = link;
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}

int wmain(int argc, WCHAR **argv)
{
    int i, failed = 0;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    for (i = 1; i < argc; i++)
    {
        /* A pinned item has the unpin verb only. At a user's first logon the
         * shell has already pinned Windows Media Player, but not the others. */
        if (run_verb(L"taskbarpin", argv[i]) ||
            (run_verb(L"taskbarunpin", argv[i]) && run_verb(L"taskbarpin", argv[i])))
            wprintf(L"ok %ls\n", argv[i]);
        else
        {
            wprintf(L"fail %lu %ls\n", GetLastError(), argv[i]);
            failed = 1;
        }
    }
    CoUninitialize();
    return failed;
}
