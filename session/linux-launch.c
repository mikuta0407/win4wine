/* Start a Linux program from an XP Start menu shortcut.
 * Usage: linux-launch.exe PROGRAM [ARGUMENTS...], quoted as a Windows command line.
 * A GUI-subsystem program, so that starting it opens no console. Wine runs a
 * Unix executable named in CreateProcess natively; /usr/bin/env receives the
 * Windows form of its own path as argv[0] and looks PROGRAM up in PATH. The
 * shortcut's working directory becomes the program's. Public Win32 APIs only.
 *
 * linux-launch.exe --unreachable NAME starts nothing: it says, as XP does, that
 * the computer NAME is not accessible (session/network-shortcuts.c's shortcuts of
 * computers with nothing to open).
 *
 * linux-launch.exe --terminal PATH opens a Linux terminal in the folder PATH,
 * XP's "Open in Linux Terminal" (the context menu handler in
 * xp-explorer/helpers/linuxcols.c). PATH
 * is the rest of the command line, with or without quotes around it: by the
 * rules of CommandLineToArgvW the closing quote of "C:\" would be escaped.
 * The folder becomes the terminal's working directory and nothing else, so its
 * name reaches no shell. A folder the terminal could not start in gets a
 * message box instead: Wine would start it in another directory.
 *
 * linux-launch.exe --mount-iso PATH mounts the disc image PATH, "Mount" on .iso
 * files (w4w extras), and opens the CD drive Wine makes of it, unless the
 * disc was mounted just now and AutoPlay takes it from there (xptray.exe starts
 * autoplay.exe for it; in the Windows 2000 shell, when the disc has an AutoRun,
 * autoplay.exe --watch runs it). PATH is the
 * rest of the command line, as for --terminal. iso-mount beside this program
 * (session/iso-mount.c) asks UDisks2 and writes what came of it into a file;
 * Wine's mountmgr.sys, which follows UDisks2, gives the disc a drive letter.
 *
 * linux-launch.exe --desktop PATH starts the .desktop file PATH, "Open" on such
 * files, through desktop-entry beside this program (session/linux-apps.c
 * --open). It shows the command and asks first when the file is neither
 * executable nor an installed application's: one from the web can run anything.
 *
 * linux-launch.exe --run NAME [ARGUMENTS...] starts the Linux command NAME, typed
 * into the Run dialog (xp-explorer/helpers/linuxrun.c), through run-command
 * beside this program (session/linux-apps.c --run), in a terminal if it needs
 * one. It exits with 3, and shows nothing, when there is no such program. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* The command line after the first argument, by the rules CommandLineToArgvW uses for it. */
static WCHAR *arguments(WCHAR *line)
{
    BOOL quoted = FALSE;
    for (; *line && (quoted || (*line != ' ' && *line != '\t')); line++)
        if (*line == '"') quoted = !quoted;
    while (*line == ' ' || *line == '\t') line++;
    return line;
}

/* win4wine's own words, which XP has not: in Japanese when the user interface
 * is (the prefix of Japanese XP), else in English. */
static BOOL japanese(void)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
}
#define T(english, japanese_text) (japanese() ? L"" japanese_text : L"" english)

/* XP's shell32.dll: "%2 is not accessible. ...\n\n%1", which XP shows for a
 * computer that does not answer, with the system's text of the error. */
#define IDS_NOT_ACCESSIBLE 4225

static int unreachable(const WCHAR *name)
{
    WCHAR title[96], message[1024], format[512], error[256];
    HMODULE shell32 = LoadLibraryExW(L"C:\\xp\\native\\shell32.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    DWORD_PTR inserts[2];

    _snwprintf(title, 96, L"\\\\%ls", name);
    title[95] = 0;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, ERROR_BAD_NETPATH, 0,
                        error, ARRAYSIZE(error), NULL))
        wcscpy(error, L"The network path was not found.");
    inserts[0] = (DWORD_PTR)error;
    inserts[1] = (DWORD_PTR)title;
    if (!shell32 || !LoadStringW(shell32, IDS_NOT_ACCESSIBLE, format, ARRAYSIZE(format)) ||
        !FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, format, 0, 0, message,
                        ARRAYSIZE(message), (va_list *)inserts))
    {
        _snwprintf(message, 1024, L"%ls is not accessible. You might not have permission to use this network "
                   L"resource. Contact the administrator of this server to find out if you have access "
                   L"permissions.\n\n%ls", title, error);
        message[1023] = 0;
    }
    if (shell32) FreeLibrary(shell32);
    MessageBoxW(NULL, message, title, MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 0;
}

/* Run LINE, a command of /usr/bin/env, in DIRECTORY (NULL: this one). */
static int start(WCHAR *line, const WCHAR *directory)
{
    static const WCHAR env[] = L"Z:\\usr\\bin\\env";
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    if (!CreateProcessW(env, line, NULL, NULL, FALSE, 0, NULL, directory, &startup, &process))
    {
        WCHAR message[160];
        DWORD error = GetLastError();
        _snwprintf(message, 160, T("The Linux program could not be started (error %lu).",
                                   "Linux のプログラムを起動できませんでした (エラー %lu)。"), error);
        message[159] = 0;
        MessageBoxW(NULL, message, L"Linux", MB_OK | MB_ICONERROR);
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

static int refuse(const WCHAR *path, const WCHAR *reason)
{
    WCHAR message[640];
    _snwprintf(message, 640, T("%.400ls %ls, so it cannot be opened in a Linux terminal.",
                               "%.400ls %ls。Linux の端末では開けません。"), path, reason);
    message[639] = 0;
    MessageBoxW(NULL, message, T("Open in Linux Terminal", "Linux の端末で開く"),
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

/* Whether Wine would give a Unix program another working directory than PATH:
 * it drops a dot at the end of a folder's name, and spaces and dots at the end
 * of the path ("." and ".." mean what they say). */
static BOOL changed_by_wine(const WCHAR *path)
{
    const WCHAR *part = path, *end;
    size_t length = wcslen(path);

    if (length && path[length - 1] == ' ') return TRUE;
    for (; *part; part = *end ? end + 1 : end)
    {
        for (end = part; *end && *end != '\\' && *end != '/'; end++) {}
        if (end == part || end[-1] != '.') continue;
        if (end - part == 1 || (end - part == 2 && part[0] == '.')) continue;
        return TRUE;
    }
    return FALSE;
}

/* Whether the Unix program can start in the folder (shorter than MAX_PATH).
 * To look a name up, Wine changes to the folder as it does for the program, so
 * a folder that cannot be entered denies the access. Opening it is not enough:
 * one that may be listed but not entered opens. */
static BOOL can_enter(const WCHAR *folder)
{
    WIN32_FIND_DATAW data;
    WCHAR name[MAX_PATH + 16];
    HANDLE find;

    wcscpy(name, folder);
    if (name[wcslen(name) - 1] != '\\') wcscat(name, L"\\");
    wcscat(name, L"w4w-probe");
    if ((find = FindFirstFileW(name, &data)) == INVALID_HANDLE_VALUE) return GetLastError() != ERROR_ACCESS_DENIED;
    FindClose(find);
    return TRUE;
}

/* PATH, the rest of the command line, without the blanks at its end and the quotes around it. */
static WCHAR *unquoted(WCHAR *path)
{
    size_t length = wcslen(path);

    while (length && (path[length - 1] == ' ' || path[length - 1] == '\t')) path[--length] = 0;
    if (length >= 2 && path[0] == '"' && path[length - 1] == '"')
    {
        path[length - 1] = 0;
        path++;
    }
    return path;
}

typedef char *(CDECL *unix_file_name)(const WCHAR *);

/* The Unix name of the Windows path, to be freed with HeapFree, or NULL. */
static char *unix_name(const WCHAR *path)
{
    unix_file_name get = (unix_file_name)(void *)
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "wine_get_unix_file_name");
    return get ? get(path) : NULL;
}

static int terminal(WCHAR *path)
{
    /* The session's debug channels and font configuration are not for the
     * user's shell. Its Wine variables stay, so that "wine" there starts
     * programs as the shell does (session/wine.c). */
    static const WCHAR clean[] = L"/usr/bin/env -u WINEDEBUG -u FONTCONFIG_FILE ";
    WCHAR folder[MAX_PATH], line[96];
    DWORD size, attributes;
    char *name;

    path = unquoted(path);
    if (!*path) return 2;
    if (changed_by_wine(path))
        return refuse(path, T("has a name that ends with a dot or a space", "は名前の最後がピリオドかスペースです"));
    /* A folder on a drive: Wine can start a Unix program in no other. */
    size = GetFullPathNameW(path, MAX_PATH, folder, NULL);
    if (!size || size >= MAX_PATH || folder[1] != ':')
        return refuse(path, T("is not on the Linux file system", "は Linux のファイル システムにありません"));
    attributes = GetFileAttributesW(folder);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        !(name = unix_name(folder)))
        return refuse(path, T("is not on the Linux file system", "は Linux のファイル システムにありません"));
    HeapFree(GetProcessHeap(), 0, name);
    if (!can_enter(folder))
        return refuse(path, T("does not let you in", "には入るアクセス許可がありません"));

    wcscpy(line, clean);
    wcscat(line, GetFileAttributesW(L"Z:\\usr\\bin\\x-terminal-emulator") != INVALID_FILE_ATTRIBUTES ?
                 L"x-terminal-emulator" : L"xterm");
    return start(line, folder);
}

/* How long XP's Explorer gets, after a new drive has its letter, to take it in
 * before a window of it is asked for. A window asked for too early shows "D:\"
 * without the disc's label and an empty address bar, and keeps them. On the
 * EeePC 0.3 s and 0.8 s were too short and 1.5 s enough. */
#define SETTLE_MS 2000

/* Wine's Unix code page, in which its Unix file names are. */
#define CP_UNIXCP 65010

/* Wine's own request to mountmgr.sys (include/ddk/mountmgr.h): what a drive letter stands for. */
#define IOCTL_MOUNTMGR_QUERY_UNIX_DRIVE CTL_CODE('m', 33, METHOD_BUFFERED, FILE_READ_ACCESS)
struct unix_drive
{
    ULONG size, type, fs_type;
    DWORD serial;
    ULONGLONG unix_dev;
    WCHAR letter;
    USHORT mount_point_offset, device_offset, label_offset;
};

static int not_mounted(const WCHAR *text)
{
    MessageBoxW(NULL, text, T("Mount", "マウント"), MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

/* Append NAME, a Unix file name, to the command line as one argument, quoted by
 * the rules Wine splits a command line with. */
static BOOL append_argument(WCHAR *line, size_t size, const char *name)
{
    WCHAR wide[4096], *in, *out = line + wcslen(line);
    size_t backslashes = 0, i;

    if (!MultiByteToWideChar(CP_UNIXCP, 0, name, -1, wide, 4096)) return FALSE;
    if (out - line + 2 * wcslen(wide) + 4 > size) return FALSE;
    *out++ = ' ';
    *out++ = '"';
    for (in = wide; *in; *out++ = *in++)
    {
        if (*in == '\\') backslashes++;
        else
        {
            if (*in == '"') for (i = 0; i <= backslashes; i++) *out++ = '\\';
            backslashes = 0;
        }
    }
    for (i = 0; i < backslashes; i++) *out++ = '\\';
    *out++ = '"';
    *out = 0;
    return TRUE;
}

/* Wait for iso-mount to put its result into FILE, and read it. */
static BOOL read_result(const WCHAR *file, char *text, DWORD size)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    DWORD waited, read = 0;
    HANDLE handle;

    for (waited = 0; waited < 60000; waited += 100, Sleep(100))
    {
        if (!GetFileAttributesExW(file, GetFileExInfoStandard, &data) || !data.nFileSizeLow) continue;
        handle = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (handle == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(handle, text, size - 1, &read, NULL)) read = 0;
        CloseHandle(handle);
        text[read] = 0;
        return read != 0;
    }
    return FALSE;
}

/* The drive letter mountmgr.sys has given DEVICE, mounted on MOUNT_POINT, within
 * five seconds; 0 if none. */
static WCHAR drive_of(const char *device, const char *mount_point)
{
    union { struct unix_drive drive; char bytes[1024]; } out;
    struct unix_drive in = {0};
    HANDLE manager;
    DWORD waited, read;
    WCHAR letter, found = 0;

    manager = CreateFileW(L"\\\\.\\MountPointManager", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                          OPEN_EXISTING, 0, NULL);
    if (manager == INVALID_HANDLE_VALUE) return 0;
    for (waited = 0; !found && waited < 5000; waited += 100, Sleep(100))
    {
        for (letter = 'D'; !found && letter <= 'Z'; letter++)
        {
            in.letter = letter;
            memset(&out, 0, sizeof(out));
            if (!DeviceIoControl(manager, IOCTL_MOUNTMGR_QUERY_UNIX_DRIVE, &in, sizeof(in), &out, sizeof(out),
                                 &read, NULL)) continue;
            if (out.drive.device_offset && out.drive.mount_point_offset &&
                !strcmp(out.bytes + out.drive.device_offset, device) &&
                !strcmp(out.bytes + out.drive.mount_point_offset, mount_point))
                found = letter;
        }
    }
    CloseHandle(manager);
    return found;
}

/* Why a mounted disc has no drive, for the session's log. */
static void log_no_drive(const char *device, const char *mount_point)
{
    typedef int (CDECL *debug_output)(const char *);
    debug_output output = (debug_output)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "__wine_dbg_output");
    char message[640];

    snprintf(message, sizeof(message), "linux-launch: mountmgr gave %.64s (%.480s) no drive letter within 5 s; "
             "opening the folder\n", device, mount_point);
    if (output) output(message);
}

/* Open an Explorer window of the folder PATH. By starting XP's Explorer: opening
 * the folder as a document goes over DDE, which fails from a program that is not
 * the shell ("DDE failure"), and "explorer.exe" would be Wine's. */
static void open_folder(const WCHAR *path)
{
    WCHAR argument[MAX_PATH + 8], program[MAX_PATH];
    DWORD size;

    /* The shell's folder windows: the session names its program (C:\xp\xp-explorer.exe,
     * C:\ros\ros-explorer.exe, C:\w7\w7-explorer.exe); XP's without a session. */
    size = GetEnvironmentVariableW(L"WIN4WINE_FOLDER_SHELL", program, MAX_PATH);
    if (!size || size >= MAX_PATH) wcscpy(program, L"C:\\xp\\xp-explorer.exe");
    /* Quotes only around a path with spaces (a mount point's folder, which ends
     * in no backslash): XP's Explorer takes "E:\" as it is, ReactOS's reads the
     * backslash as escaping the quote. */
    _snwprintf(argument, MAX_PATH + 8, wcschr(path, ' ') ? L"\"%ls\"" : L"%ls", path);
    argument[MAX_PATH + 7] = 0;
    ShellExecuteW(NULL, NULL, program, argument, NULL, SW_SHOWNORMAL);
}

/* Whether a drive that arrives gets XP's AutoPlay: xptray.exe is there to hear
 * of it, and autoplay.exe beside this program. */
static BOOL autoplay_runs(void)
{
    WCHAR path[MAX_PATH];
    DWORD size = GetModuleFileNameW(NULL, path, MAX_PATH);

    if (!size || size >= MAX_PATH - 16 || !wcsrchr(path, '\\')) return FALSE;
    wcscpy(wcsrchr(path, '\\') + 1, L"autoplay.exe");
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES && FindWindowW(L"XPTrayHelper", NULL);
}

/* Whether Windows 2000's AutoRun (autoplay.exe --watch) runs ROOT's: it is
 * there, and the disc has an AutoRun. */
static BOOL autorun_runs(const WCHAR *root)
{
    WCHAR inf[16], line[8];

    if (!FindWindowW(L"Win4WineAutoRun", NULL)) return FALSE;
    wcscpy(inf, root);
    wcscat(inf, L"autorun.inf");
    if (GetPrivateProfileStringW(L"autorun", L"open", L"", line, ARRAYSIZE(line), inf)) return TRUE;
    return GetPrivateProfileStringW(L"autorun", L"shellexecute", L"", line, ARRAYSIZE(line), inf) > 0;
}

static void open_disc(const char *device, const char *mount_point, BOOL new)
{
    typedef WCHAR *(CDECL *dos_file_name)(const char *);
    WCHAR root[] = L"D:\\", *folder;
    dos_file_name get;

    if ((root[0] = drive_of(device, mount_point)))
    {
        /* A new disc is AutoPlay's: its AutoRun, its dialog or its window. */
        if (new && (autoplay_runs() || autorun_runs(root))) return;
        if (new) Sleep(SETTLE_MS);
        open_folder(root);
        return;
    }
    log_no_drive(device, mount_point);
    get = (dos_file_name)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "wine_get_dos_file_name");
    if (get && (folder = get(mount_point)))
    {
        open_folder(folder);
        HeapFree(GetProcessHeap(), 0, folder);
    }
}

static int mount_iso(WCHAR *path)
{
    static WCHAR line[20000];
    static char result[8192];
    WCHAR full[MAX_PATH], script[MAX_PATH], temp[MAX_PATH], answer[MAX_PATH], message[2048], reason[1024], *name;
    char *image, *helper = NULL, *reply = NULL, *device, *mount_point, *end;
    DWORD size, attributes;
    BOOL new = FALSE;
    int started = 1;

    path = unquoted(path);
    if (!*path) return 2;
    size = GetFullPathNameW(path, MAX_PATH, full, NULL);
    attributes = size && size < MAX_PATH ? GetFileAttributesW(full) : INVALID_FILE_ATTRIBUTES;
    image = attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY) ?
            unix_name(full) : NULL;
    if (!image)
    {
        _snwprintf(message, 2048, T("%.400ls is not on the Linux file system, so it cannot be mounted.",
                                   "%.400ls は Linux のファイル システムにないので、マウントできません。"), path);
        message[2047] = 0;
        return not_mounted(message);
    }
    name = wcsrchr(full, '\\');
    name = name ? name + 1 : full;

    /* iso-mount lies beside this program; its result goes into a temporary file. */
    size = GetModuleFileNameW(NULL, script, MAX_PATH);
    if (size && size < MAX_PATH - 16 && wcsrchr(script, '\\'))
    {
        wcscpy(wcsrchr(script, '\\') + 1, L"iso-mount");
        helper = unix_name(script);
    }
    if (GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"iso", 0, answer))
        reply = unix_name(answer);
    wcscpy(line, L"/usr/bin/env -u WINEDEBUG");
    if (helper && reply && append_argument(line, 20000, helper) && append_argument(line, 20000, image) &&
        append_argument(line, 20000, reply))
        /* Not in the image's folder: that may be on a disc that is to be ejected. */
        started = start(line, L"C:\\");
    HeapFree(GetProcessHeap(), 0, image);
    if (started)
    {
        if (reply) DeleteFileW(answer);
        _snwprintf(message, 2048, T("%.400ls could not be mounted.", "%.400ls をマウントできませんでした。"), name);
        message[2047] = 0;
        return not_mounted(message);
    }

    if (!read_result(answer, result, sizeof(result))) strcpy(result, "error\nThere was no answer within a minute.\n");
    DeleteFileW(answer);
    if (!strncmp(result, "ok\n", 3) && (end = strchr(device = result + 3, '\n')))
    {
        *end = 0;
        mount_point = end + 1;
        if ((end = strchr(mount_point, '\n')))
        {
            *end = 0;
            new = !strncmp(end + 1, "new", 3);
        }
        open_disc(device, mount_point, new);
        return 0;
    }
    end = !strncmp(result, "error\n", 6) ? result + 6 : result;
    if (!MultiByteToWideChar(CP_UTF8, 0, end, -1, reason, 1024)) wcscpy(reason, T("The reason does not fit here.", "理由を表示できません。"));
    _snwprintf(message, 2048, T("%.400ls could not be mounted:\n\n%ls", "%.400ls をマウントできませんでした:\n\n%ls"), name, reason);
    message[2047] = 0;
    return not_mounted(message);
}

/* Run HELPER beside this program for the Unix file IMAGE (NULL: none), with OPTION
 * or the arguments REST, which are quoted already; its answer in RESULT. */
static BOOL ask_helper(const WCHAR *helper_name, const char *image, const char *option, const WCHAR *rest,
                       char *result, DWORD size)
{
    static WCHAR line[20000];
    WCHAR script[MAX_PATH], temp[MAX_PATH], answer[MAX_PATH];
    char *helper = NULL, *reply = NULL;
    DWORD length = GetModuleFileNameW(NULL, script, MAX_PATH);
    BOOL done = FALSE;

    if (length && length < MAX_PATH - 24 && wcsrchr(script, '\\'))
    {
        wcscpy(wcsrchr(script, '\\') + 1, helper_name);
        helper = unix_name(script);
    }
    if (GetTempPathW(MAX_PATH, temp) && GetTempFileNameW(temp, L"w4w", 0, answer)) reply = unix_name(answer);
    wcscpy(line, L"/usr/bin/env -u WINEDEBUG");
    if (helper && reply && append_argument(line, 20000, helper) &&
        (!image || append_argument(line, 20000, image)) && append_argument(line, 20000, reply) &&
        (!option || append_argument(line, 20000, option)) && (!rest || wcslen(line) + wcslen(rest) + 2 < 20000))
    {
        if (rest) wcscat(wcscat(line, L" "), rest);
        done = !start(line, L"C:\\") && read_result(answer, result, size);
    }
    if (reply) DeleteFileW(answer);
    return done;
}

static int desktop_entry(WCHAR *path)
{
    static char result[8192];
    static WCHAR text[6000], message[7000];
    WCHAR full[MAX_PATH], *name;
    char *image = NULL, *rest, *end;
    DWORD size;
    BOOL answered;

    path = unquoted(path);
    if (!*path) return 2;
    size = GetFullPathNameW(path, MAX_PATH, full, NULL);
    if (size && size < MAX_PATH && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES) image = unix_name(full);
    name = image && wcsrchr(full, '\\') ? wcsrchr(full, '\\') + 1 : path;
    answered = image && ask_helper(L"desktop-entry", image, NULL, NULL, result, sizeof(result));
    if (answered && !strncmp(result, "ask\n", 4))
    {
        rest = result + 4;
        if ((end = strrchr(rest, '\n'))) *end = 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, rest, -1, text, 4000)) wcscpy(text, L"?");
        _snwprintf(message, 7000, T("%.400ls is not marked as a program. If you did not make it yourself or do not trust "
                                    "where it comes from, do not start it.\n\nIt runs:\n%.3000ls\n\nStart it?",
                                    "%.400ls には実行の許可が付いていません。自分で作ったものでない場合や、入手元を信頼できない"
                                    "場合は、起動しないでください。\n\n実行する内容:\n%.3000ls\n\n起動しますか?"), name, text);
        message[6999] = 0;
        if (MessageBoxW(NULL, message, T("Linux Application", "Linux アプリケーション"),
                        MB_YESNO | MB_DEFBUTTON2 | MB_ICONWARNING | MB_SETFOREGROUND) != IDYES)
        {
            HeapFree(GetProcessHeap(), 0, image);
            return 0;
        }
        answered = ask_helper(L"desktop-entry", image, "trusted", NULL, result, sizeof(result));
    }
    if (image) HeapFree(GetProcessHeap(), 0, image);
    if (answered && !strncmp(result, "ok\n", 3)) return 0;
    rest = answered && !strncmp(result, "error\n", 6) ? result + 6 : NULL;
    if (!rest || !MultiByteToWideChar(CP_UTF8, 0, rest, -1, text, 4000))
        wcscpy(text, T("There was no answer.", "応答がありませんでした。"));
    _snwprintf(message, 7000, T("%.400ls could not be started:\n\n%ls", "%.400ls を起動できませんでした:\n\n%ls"), name, text);
    message[6999] = 0;
    MessageBoxW(NULL, message, T("Linux Application", "Linux アプリケーション"), MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

static int run_command(const WCHAR *command)
{
    static char result[8192];
    static WCHAR text[4000];
    BOOL answered = *command && ask_helper(L"run-command", NULL, NULL, command, result, sizeof(result));

    if (answered && !strncmp(result, "ok\n", 3)) return 0;
    if (!*command || (answered && !strncmp(result, "none\n", 5))) return 3;
    if (!answered || strncmp(result, "error\n", 6) || !MultiByteToWideChar(CP_UTF8, 0, result + 6, -1, text, 4000))
        wcscpy(text, T("There was no answer.", "応答がありませんでした。"));
    MessageBoxW(NULL, text, T("Linux Application", "Linux アプリケーション"), MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *unused, int show)
{
    static const WCHAR unreachable_option[] = L"--unreachable ";
    static const WCHAR terminal_option[] = L"--terminal ";
    static const WCHAR mount_option[] = L"--mount-iso ";
    static const WCHAR desktop_option[] = L"--desktop ";
    static const WCHAR run_option[] = L"--run ";
    /* The XP session's debug channels are for its own logs, not for Linux programs. */
    static const WCHAR prefix[] = L"/usr/bin/env -u WINEDEBUG ";
    WCHAR *rest = arguments(GetCommandLineW()), *line;
    size_t length = wcslen(prefix) + wcslen(rest) + 1;
    int result;
    (void)instance; (void)previous; (void)unused; (void)show;
    if (!wcsncmp(rest, unreachable_option, wcslen(unreachable_option)))
        return unreachable(rest + wcslen(unreachable_option));
    if (!wcsncmp(rest, terminal_option, wcslen(terminal_option)))
        return terminal(rest + wcslen(terminal_option));
    if (!wcsncmp(rest, mount_option, wcslen(mount_option)))
        return mount_iso(rest + wcslen(mount_option));
    if (!wcsncmp(rest, desktop_option, wcslen(desktop_option)))
        return desktop_entry(rest + wcslen(desktop_option));
    if (!wcsncmp(rest, run_option, wcslen(run_option)))
        return run_command(rest + wcslen(run_option));
    if (!*rest || !(line = malloc(length * sizeof(WCHAR)))) return 2;
    wcscpy(line, prefix);
    wcscat(line, rest);
    result = start(line, NULL);
    free(line);
    return result;
}
