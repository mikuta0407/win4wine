/* A stand-in for XP's devmgr.dll, from which main.cpl (Mouse and Keyboard)
 * imports the maker of its Hardware page by ordinal: without the DLL neither
 * dialog opens. XP x64's medium has no 32-bit devmgr.dll (`w4w extract`).
 * Without a page, main.cpl leaves its Hardware tab empty.
 *
 * Built by bridge-wm/build.sh; w4w extras puts it into the 32-bit system
 * directory only where XP's own is missing. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* By which w4w extras tells it from XP's. */
__declspec(dllexport) const WCHAR win4wine_stand_in[] = L"Not implemented yet.";

HWND WINAPI DeviceCreateHardwarePage(HWND parent, const GUID *class)
{
    (void)parent;
    (void)class;
    return NULL;
}

HWND WINAPI DeviceCreateHardwarePageEx(HWND parent, const GUID *classes, int count, DWORD tab)
{
    (void)parent;
    (void)classes;
    (void)count;
    (void)tab;
    return NULL;
}
