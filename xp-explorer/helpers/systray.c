/* systray.exe N: turn the notification area's icon N on (stobject's service
 * bits: 1 power, 2 removable hardware, 4 volume), as XP's Sounds and Audio
 * Devices runs it for "Place volume icon in the taskbar" ("SYSTRAY.EXE 4").
 * Turning one off it does itself, with WM_USER + 220 to the SystemTray_Main
 * window, xptray.exe's (xptray.c); this sends the same with TRUE. Without
 * xptray running it sets the bit in the registry, which xptray reads when it
 * starts. Installed in the 32-bit system directory (prefix/extras.py). */
#include <windows.h>
#include <stdlib.h>

#define SYSTRAY_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\SysTray"
#define ALL_SERVICES 0x7

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command_line, int show)
{
    DWORD service, services = ALL_SERVICES, size = sizeof(services);
    WCHAR *end;
    HWND systray;
    (void)instance; (void)previous; (void)show;

    service = wcstoul(command_line ? command_line : L"", &end, 0);
    if (!service || service > ALL_SERVICES) return 1;
    if ((systray = FindWindowW(L"SystemTray_Main", NULL)))
    {
        SendMessageW(systray, WM_USER + 220, service, TRUE);
        return 0;
    }
    RegGetValueW(HKEY_CURRENT_USER, SYSTRAY_KEY, L"Services", RRF_RT_REG_DWORD, NULL, &services, &size);
    services |= service;
    return RegSetKeyValueW(HKEY_CURRENT_USER, SYSTRAY_KEY, L"Services", REG_DWORD, &services, sizeof(services)) != 0;
}
