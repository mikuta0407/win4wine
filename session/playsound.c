/* Play an event of the sound scheme: playsound.exe EVENT (SystemStart,
 * WindowsLogon, WindowsLogoff, SystemExit, ...), as XP and Windows 7 play them
 * at logon, log off and shut down. The scheme is the user's (Control Panel,
 * Sounds and Audio Devices or Sound), and an event without a sound plays
 * nothing. playsound.exe --startup: Windows 7's startup sound, which is not an
 * event of the scheme but imageres.dll's WAVE 5080, unless the Sound dialog's
 * "Play Windows Startup sound" is off. Waits until the sound ends. Public Win32
 * APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>

#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif

/* Windows 7's startup sound, from the 64-bit imageres.dll (this program is 32-bit). */
static BOOL startup_sound(void)
{
    static const WCHAR *paths[] = { L"C:\\windows\\sysnative\\imageres.dll", L"C:\\windows\\system32\\imageres.dll" };
    DWORD disabled = 0, size = sizeof(disabled);
    HMODULE module = NULL;
    BOOL played;

    if (!RegGetValueW(HKEY_LOCAL_MACHINE,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Authentication\\LogonUI\\BootAnimation",
                      L"DisableStartupSound", RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &disabled, &size)
        && disabled)
        return TRUE;
    for (int i = 0; i < 2 && !module; i++)
        module = LoadLibraryExW(paths[i], NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!module) return FALSE;
    played = PlaySoundW(MAKEINTRESOURCEW(5080), module, SND_RESOURCE | SND_SYNC | SND_NODEFAULT);
    FreeLibrary(module);
    return played;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command, int show)
{
    int argc;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    (void)instance; (void)previous; (void)command; (void)show;
    if (!argv || argc < 2) return 2;
    if (!lstrcmpW(argv[1], L"--startup")) return startup_sound() ? 0 : 1;
    return PlaySoundW(argv[1], NULL, SND_ALIAS | SND_SYNC | SND_NODEFAULT) ? 0 : 1;
}
