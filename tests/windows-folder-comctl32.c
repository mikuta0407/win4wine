/* windows-folder-comctl32: whether a program with a Common Controls 6 manifest
 * gets that version and its controls, wherever it is run from (Wine patches
 * ntdll-external-xp-comctl32-beside-exe, user32-external-xp-plain-comctl32-classes: the Windows folder holds
 * XP's 32-bit comctl32.dll for rundll32).
 *   windows-folder-comctl32-test
 * Copy it to C:\windows and to another folder and run both; each prints PASS. */
#include <windows.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <stdio.h>
int wmain(void)
{
    static const WCHAR *classes[] = { L"Edit", STATUSCLASSNAMEW, WC_TREEVIEWW };
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES | ICC_STANDARD_CLASSES };
    DLLVERSIONINFO info = { 0 };
    DLLGETVERSIONPROC get_version;
    WCHAR program[MAX_PATH], path[MAX_PATH];
    HMODULE comctl32;
    HWND parent;
    unsigned int i;
    int failed = 0;

    info.cbSize = sizeof(info);
    InitCommonControlsEx(&icc);
    GetModuleFileNameW(NULL, program, MAX_PATH);
    comctl32 = GetModuleHandleW(L"comctl32.dll");
    GetModuleFileNameW(comctl32, path, MAX_PATH);
    get_version = (DLLGETVERSIONPROC)(void *)GetProcAddress(comctl32, "DllGetVersion");
    if (get_version) get_version(&info);
    printf("%ls (%u-bit)\n  %ls, version %lu.%lu\n", program, (unsigned int)sizeof(void *) * 8, path,
           info.dwMajorVersion, info.dwMinorVersion);
    if (info.dwMajorVersion != 6) failed = 1;
    parent = CreateWindowW(L"Static", L"", WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    for (i = 0; i < ARRAYSIZE(classes); i++)
    {
        HWND child = CreateWindowExW(0, classes[i], L"", WS_CHILD, 0, 0, 100, 50, parent, NULL, NULL, NULL);
        printf("  %ls: %s\n", classes[i], child ? "created" : "not created");
        if (!child) failed = 1;
    }
    puts(failed ? "FAIL" : "PASS");
    return failed;
}
