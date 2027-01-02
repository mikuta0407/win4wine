/* mshta.exe of the 32-bit system directory, where XP's User Accounts
 * (nusrmgr.cpl) starts it: runs XP's own, which is beside Internet Explorer 6,
 * whose engine it loads from its own folder (Wine's is in the system directory).
 * w4w extras installs it only with XP's. It passes its command line on, waits
 * and ends with the same code.
 *
 * A page out of a program's resources starts in the Windows help folder: User
 * Accounts' help names ntshared.chm without a folder, which Wine's itss.dll
 * looks for in the current one alone.
 *
 * Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#define PROGRAM L"\\Internet Explorer\\mshta.exe"

/* What follows the program's name on the command line. */
static const WCHAR *arguments(const WCHAR *line)
{
    if (*line == '"')
    {
        line++;
        while (*line && *line != '"') line++;
        if (*line) line++;
    }
    else while (*line && *line != ' ' && *line != '\t') line++;
    return line;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command_line, int show)
{
    const WCHAR *rest = arguments(GetCommandLineW());
    WCHAR path[MAX_PATH], help[MAX_PATH + 5], *line;
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    DWORD length = GetEnvironmentVariableW(L"ProgramFiles", path, ARRAYSIZE(path)), code = 1;
    BOOL started, resources;
    (void)instance; (void)previous; (void)command_line; (void)show;

    if (!length || length + ARRAYSIZE(PROGRAM) > ARRAYSIZE(path)) return 1;
    lstrcatW(path, PROGRAM);
    if (!(line = HeapAlloc(GetProcessHeap(), 0, (lstrlenW(path) + lstrlenW(rest) + 3) * sizeof(WCHAR)))) return 1;
    lstrcpyW(line, L"\"");
    lstrcatW(line, path);
    lstrcatW(line, L"\"");
    lstrcatW(line, rest);
    while (*rest == ' ' || *rest == '\t' || *rest == '"') rest++;
    length = GetWindowsDirectoryW(help, MAX_PATH);
    resources = !_wcsnicmp(rest, L"res://", 6) && length && length < MAX_PATH;
    if (resources) lstrcatW(help, L"\\help");
    resources = resources && GetFileAttributesW(help) != INVALID_FILE_ATTRIBUTES;
    GetStartupInfoW(&startup);
    started = CreateProcessW(path, line, NULL, NULL, FALSE, 0, NULL, resources ? help : NULL, &startup, &process);
    HeapFree(GetProcessHeap(), 0, line);
    if (!started) return 1;
    /* It is the one that may come to the front. */
    AllowSetForegroundWindow(process.dwProcessId);
    WaitForSingleObject(process.hProcess, INFINITE);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code;
}
