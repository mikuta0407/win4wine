/* Request an orderly session end through Wine's existing ExitWindowsEx hook. */
#include <windows.h>
#include <wchar.h>

int wmain(int argc, WCHAR **argv)
{
    UINT flags;
    if (argc != 2) return 2;
    if (!wcscmp(argv[1], L"logoff")) flags = EWX_LOGOFF;
    else if (!wcscmp(argv[1], L"shutdown")) flags = EWX_POWEROFF;
    else if (!wcscmp(argv[1], L"reboot")) flags = EWX_REBOOT;
    else return 2;
    return ExitWindowsEx(flags, SHTDN_REASON_FLAG_PLANNED) ? 0 : 1;
}
