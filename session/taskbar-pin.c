/* Pin shortcuts to Windows 7's taskbar, as Windows 7 pins its defaults at a
 * user's first logon.
 *   taskbar-pin.exe LINK...
 * Runs each LINK's "taskbarpin" verb (Windows 7's Taskband Pin handler, the
 * shell's "Pin to Taskbar"); the taskbar adds the item and keeps it like one
 * pinned by hand. w4w runs it once from HKCU's RunOnce, which Windows 7's
 * explorer runs after it has made its taskbar. Prints "ok LINK" or
 * "fail ERROR LINK" per link. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdio.h>

int wmain(int argc, WCHAR **argv)
{
    int i, failed = 0;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    for (i = 1; i < argc; i++)
    {
        SHELLEXECUTEINFOW info;

        ZeroMemory(&info, sizeof(info));
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
        info.lpVerb = L"taskbarpin";
        info.lpFile = argv[i];
        info.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&info))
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
