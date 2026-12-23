/*
 * The console of a program that was opened with a shortcut has the shortcut's
 * name as its title (the localized one, if its folder has that) and the icon
 * that the shortcut names. Its path was the title. Measured on XP SP3 and
 * Windows 7 SP1.
 *
 * It runs itself again, through shortcuts of its own and directly.
 */
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <stdio.h>

#define LINK_NAME_FLAG 0x800  /* STARTF_TITLEISLINKNAME */

static unsigned failures;
static WCHAR directory[MAX_PATH], log_path[MAX_PATH], self[MAX_PATH];

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

static DWORD icon_hash(HICON icon)
{
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = 32, .biHeight = -32, .biPlanes = 1, .biBitCount = 32}};
    HDC dc;
    HBITMAP bitmap;
    DWORD *bits, hash = 5381;
    unsigned i;

    if (!icon) return 0;
    dc = CreateCompatibleDC(NULL);
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    SelectObject(dc, bitmap);
    memset(bits, 0x80, 32 * 32 * 4);
    DrawIconEx(dc, 0, 0, icon, 32, 32, 0, NULL, DI_NORMAL);
    GdiFlush();
    for (i = 0; i < 32 * 32; ++i) hash = hash * 33 + (bits[i] & 0xffffff);
    DeleteDC(dc);
    DeleteObject(bitmap);
    return hash;
}

/* In the console: its title and icon go to the log. */
static int child(const WCHAR *log)
{
    WCHAR data[1024 + 1] = L"";
    HWND window = GetConsoleWindow();
    DWORD written, hash;
    DWORD_PTR icon = 0;
    HANDLE file;

    Sleep(500); /* the icon comes after the window */
    GetConsoleTitleW(data, 1024);
    SendMessageTimeoutW(window, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 3000, &icon);
    hash = icon_hash((HICON)icon);
    file = CreateFileW(log, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, &hash, sizeof(hash), &written, NULL);
    WriteFile(file, data, lstrlenW(data) * sizeof(WCHAR), &written, NULL);
    CloseHandle(file);
    return 0;
}

static BOOL result(WCHAR *title, DWORD *hash)
{
    DWORD read = 0;
    unsigned i;
    HANDLE file = INVALID_HANDLE_VALUE;
    for (i = 0; i < 80 && file == INVALID_HANDLE_VALUE; ++i)
    {
        Sleep(100);
        file = CreateFileW(log_path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    }
    title[0] = 0;
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(file, hash, sizeof(*hash), &read, NULL);
    ReadFile(file, title, 1023 * sizeof(WCHAR), &read, NULL);
    title[read / sizeof(WCHAR)] = 0;
    CloseHandle(file);
    DeleteFileW(log_path);
    return TRUE;
}

static void create_link(const WCHAR *path, const WCHAR *icon, int index)
{
    WCHAR arguments[MAX_PATH + 16];
    IPersistFile *file;
    IShellLinkW *link;

    swprintf(arguments, ARRAYSIZE(arguments), L"child \"%ls\"", log_path);
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) return;
    IShellLinkW_SetPath(link, self);
    IShellLinkW_SetArguments(link, arguments);
    IShellLinkW_SetDescription(link, L"A description");
    IShellLinkW_SetWorkingDirectory(link, L"C:\\");
    if (icon) IShellLinkW_SetIconLocation(link, icon, index);
    IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&file);
    IPersistFile_Save(file, path, TRUE);
    IPersistFile_Release(file);
    IShellLinkW_Release(link);
}

static void run(WCHAR *title, DWORD flags)
{
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpTitle = title, .dwFlags = flags};
    PROCESS_INFORMATION information;
    WCHAR command[2 * MAX_PATH + 32];
    swprintf(command, ARRAYSIZE(command), L"\"%ls\" child \"%ls\"", self, log_path);
    if (!CreateProcessW(self, command, NULL, NULL, FALSE, CREATE_NEW_CONSOLE, NULL, NULL, &startup, &information)) return;
    CloseHandle(information.hProcess);
    CloseHandle(information.hThread);
}

int main(void)
{
    WCHAR plain[MAX_PATH], with_icon[MAX_PATH], ini[MAX_PATH], title[1024], **arguments;
    DWORD hash = 0, expected, shell_icon = 0;
    HICON icon = NULL;
    int count;

    arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count > 2 && !wcscmp(arguments[1], L"child")) return child(arguments[2]);

    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitialize(NULL);
    GetModuleFileNameW(NULL, self, MAX_PATH);
    GetTempPathW(MAX_PATH, directory);
    lstrcatW(directory, L"w4w-console-link");
    CreateDirectoryW(directory, NULL);
    swprintf(log_path, MAX_PATH, L"%ls\\log", directory);
    swprintf(plain, MAX_PATH, L"%ls\\A link.v1.lnk", directory);
    swprintf(with_icon, MAX_PATH, L"%ls\\Icon link.lnk", directory);
    swprintf(ini, MAX_PATH, L"%ls\\desktop.ini", directory);
    DeleteFileW(log_path);
    create_link(plain, NULL, 0);
    create_link(with_icon, L"%SystemRoot%\\system32\\shell32.dll", 3);
    ExtractIconExW(L"C:\\windows\\system32\\shell32.dll", 3, &icon, NULL, 1);
    expected = icon_hash(icon);
    /* a 64-bit program's system32 is not that of a 32-bit shell, whose icon counts */
    if (ExtractIconExW(L"C:\\windows\\syswow64\\shell32.dll", 3, &icon, NULL, 1)) shell_icon = icon_hash(icon);

    ShellExecuteW(NULL, NULL, plain, NULL, NULL, SW_SHOWNORMAL);
    check(result(title, &hash) && !wcscmp(title, L"A link.v1"), "the title is the shortcut's name");
    check(!hash, "without an icon of its own, nor the program's");
    ShellExecuteW(NULL, NULL, with_icon, NULL, NULL, SW_SHOWNORMAL);
    check(result(title, &hash) && !wcscmp(title, L"Icon link"), "that of a shortcut with an icon too");
    check(expected && (hash == expected || hash == shell_icon), "and the icon is the shortcut's");
    run(with_icon, LINK_NAME_FLAG);
    check(result(title, &hash) && !wcscmp(title, L"Icon link") && (hash == expected || hash == shell_icon), "the same for another starter's STARTUPINFO");
    WritePrivateProfileStringW(L"LocalizedFileNames", L"Icon link.lnk", L"Local name", ini);
    run(with_icon, LINK_NAME_FLAG);
    check(result(title, &hash) && !wcscmp(title, L"Local name"), "a localized name in desktop.ini comes first");
    run(with_icon, 0);
    check(result(title, &hash) && !wcscmp(title, with_icon) && !hash, "a title is left alone without the flag");
    run(NULL, 0);
    check(result(title, &hash) && !lstrcmpiW(title, self), "without one it is the program's path");

    DeleteFileW(plain);
    DeleteFileW(with_icon);
    DeleteFileW(ini);
    RemoveDirectoryW(directory);
    printf("%u failures\n", failures);
    return failures != 0;
}
