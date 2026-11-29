/* Play an event of the user's sound scheme: playsound.exe EVENT [--current].
 * An event without a sound plays nothing. The helper exits when playback ends. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

static int play_current(const WCHAR *event)
{
    static const WCHAR key_format[] = L"AppEvents\\Schemes\\Apps\\.Default\\%ls\\%ls";
    const DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    WCHAR key[128], value[MAX_PATH], expanded[MAX_PATH], windows[MAX_PATH], file[MAX_PATH];
    const WCHAR *path = expanded;
    DWORD size = sizeof(value), length;
    LONG status;
    if (swprintf(key, ARRAYSIZE(key), key_format, event, L".Current") < 0)
        return 1;
    /* WinMM's alias lookup can prefer .Default. Honor .Current, including
     * an explicitly empty event, before consulting the default scheme. */
    status = RegGetValueW(HKEY_CURRENT_USER, key, NULL, flags, NULL, value, &size);
    if (status == ERROR_FILE_NOT_FOUND)
    {
        if (swprintf(key, ARRAYSIZE(key), key_format, event, L".Default") < 0)
            return 1;
        size = sizeof(value);
        status = RegGetValueW(HKEY_CURRENT_USER, key, NULL, flags, NULL, value, &size);
    }
    if (status == ERROR_FILE_NOT_FOUND || (status == ERROR_SUCCESS && !*value)) return 0;
    if (status != ERROR_SUCCESS) return 1;
    length = ExpandEnvironmentStringsW(value, expanded, ARRAYSIZE(expanded));
    if (!length || length > ARRAYSIZE(expanded)) return 1;
    /* Stock Win2k schemes can store only the filename from Windows\\Media. */
    if (expanded[0] != L'\\' && expanded[0] != L'/' && expanded[1] != L':')
    {
        length = GetWindowsDirectoryW(windows, ARRAYSIZE(windows));
        if (!length || length >= ARRAYSIZE(windows) ||
            swprintf(file, ARRAYSIZE(file), L"%ls\\Media\\%ls", windows, expanded) < 0)
            return 1;
        path = file;
    }
    if (PlaySoundW(path, NULL, SND_FILENAME | SND_SYNC | SND_NODEFAULT)) return 0;
    fwprintf(stderr, L"Could not play the configured sound for %ls.\n", event);
    return 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command, int show)
{
    int argc;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    (void)instance; (void)previous; (void)command; (void)show;
    if (!argv || argc < 2)
    {
        if (argv) LocalFree(argv);
        return 2;
    }
    int result = argc == 3 && !lstrcmpW(argv[2], L"--current") ? play_current(argv[1]) :
                 PlaySoundW(argv[1], NULL, SND_ALIAS | SND_SYNC | SND_NODEFAULT) ? 0 : 1;
    LocalFree(argv);
    return result;
}
