/* Network drives, as programs use them: mapping, listing, universal names,
 * passwords, open files, remembered connections. Needs the XP session with
 * win4wine's network provider (xp-explorer/helpers/linuxnp.c, Wine patch
 * mpr-persistent-connections) and a Samba server with the shares and the password the checks below
 * expect (LunaticOS's test container had one):
 *
 *   netdrive-test.exe [SERVER]          SERVER is "laptop" by default
 *   netdrive-test.exe time \\SERVER\SHARE [FOLDER]
 *
 * "time" runs none of the checks, on any server a guest can read: it maps V:,
 * and prints how long that, listing FOLDER (twice), asking for each file's
 * attributes, reading the files' contents (the first 20) and disconnecting
 * take.
 *
 * Run it with the session's D-Bus (DBUS_SESSION_BUS_ADDRESS), and with no saved
 * password for the server (secret-tool clear protocol smb).
 *
 * Uses drive V:, which must be free, and forgets what it remembered. No other
 * drive may be on the server's shares, which would stay mounted for it. Prints
 * PASS or FAIL for each check; the exit code is the number of failures. Not for
 * a real XP: the shares and the password are the test server's. */
#include <windows.h>
#include <winnetwk.h>
#include <stdio.h>
#include <string.h>

static int failures;
static char server[64] = "laptop";

static void check(int ok, const char *what, DWORD value)
{
    printf("%s %s (%lu)\n", ok ? "PASS" : "FAIL", what, value);
    if (!ok) failures++;
}

static WCHAR *path(WCHAR *out, const char *share)
{
    swprintf(out, MAX_PATH, L"\\\\%hs\\%hs", server, share);
    return out;
}

static DWORD map(const WCHAR *letter, const WCHAR *remote, const WCHAR *user, const WCHAR *password, DWORD flags)
{
    NETRESOURCEW resource = {.dwType = RESOURCETYPE_DISK, .lpLocalName = (WCHAR *)letter,
                             .lpRemoteName = (WCHAR *)remote};
    return WNetAddConnection3W(NULL, &resource, password, user, flags);
}

static BOOL exists(const WCHAR *file)
{
    return GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES;
}

static BOOL remembered(void)
{
    HKEY key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Network\\V", 0, KEY_READ, &key)) return FALSE;
    RegCloseKey(key);
    return TRUE;
}

/* A connection that should fail; taken down again if it does not. */
static DWORD refused(const WCHAR *remote, const WCHAR *user, const WCHAR *password)
{
    DWORD error = map(L"V:", remote, user, password, 0);

    if (!error) WNetCancelConnection2W(L"V:", 0, TRUE);
    return error;
}

/* Whether the connected drives list V: on REMOTE, by our provider. */
static BOOL listed(const WCHAR *remote)
{
    char buffer[16384];
    DWORD count, size, i;
    BOOL found = FALSE;
    HANDLE list;

    if (WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &list)) return FALSE;
    for (;;)
    {
        NETRESOURCEW *resource = (NETRESOURCEW *)buffer;

        count = -1;
        size = sizeof(buffer);
        if (WNetEnumResourceW(list, &count, buffer, &size) || !count) break;
        for (i = 0; i < count; i++)
            found |= resource[i].lpLocalName && !wcscmp(resource[i].lpLocalName, L"V:") &&
                     !_wcsicmp(resource[i].lpRemoteName, remote) &&
                     !wcscmp(resource[i].lpProvider, L"Microsoft Windows Network");
    }
    WNetCloseEnum(list);
    return found;
}

/* Whether any drive is connected to REMOTE. */
static BOOL mapped(const WCHAR *remote)
{
    WCHAR letter[] = L"A:", name[MAX_PATH];

    for (; letter[0] <= 'Z'; letter[0]++)
    {
        DWORD size = MAX_PATH;

        if (!WNetGetConnectionW(letter, name, &size) && !_wcsicmp(name, remote)) return TRUE;
    }
    return FALSE;
}

/* The files of V:\FOLDER; with READ, also opens each and reads it, up to
 * that many. Returns how many there are. */
static DWORD walk(const WCHAR *folder, BOOL attributes, DWORD read, ULONGLONG *bytes)
{
    WCHAR pattern[MAX_PATH], name[MAX_PATH];
    static char buffer[65536];
    WIN32_FIND_DATAW data;
    DWORD files = 0, done;
    HANDLE find, file;

    swprintf(pattern, MAX_PATH, L"V:\\%ls\\*", folder);
    if ((find = FindFirstFileW(pattern, &data)) == INVALID_HANDLE_VALUE) return 0;
    do
    {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        files++;
        swprintf(name, MAX_PATH, L"V:\\%ls\\%ls", folder, data.cFileName);
        if (attributes) GetFileAttributesW(name);
        if (files > read) continue;
        file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        while (file != INVALID_HANDLE_VALUE && ReadFile(file, buffer, sizeof(buffer), &done, NULL) && done)
            *bytes += done;
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return files;
}

static int timing(const char *share, const char *folder)
{
    WCHAR remote[MAX_PATH], sub[MAX_PATH];
    ULONGLONG bytes = 0;
    DWORD t, r, files;

    swprintf(remote, MAX_PATH, L"%hs", share);
    swprintf(sub, MAX_PATH, L"%hs", folder);
    t = GetTickCount();
    r = map(L"V:", remote, NULL, NULL, 0);
    printf("map: %lu ms (%lu)\n", GetTickCount() - t, r);
    if (r) return 1;
    for (r = 0; r < 2; r++)
    {
        t = GetTickCount();
        files = walk(sub, FALSE, 0, &bytes);
        printf("list: %lu files in %lu ms\n", files, GetTickCount() - t);
    }
    t = GetTickCount();
    files = walk(sub, TRUE, 0, &bytes);
    printf("list with each file's attributes: %lu ms\n", GetTickCount() - t);
    t = GetTickCount();
    walk(sub, FALSE, 20, &bytes);
    printf("list and read 20 files: %lu bytes in %lu ms\n", (DWORD)bytes, GetTickCount() - t);
    t = GetTickCount();
    r = WNetCancelConnection2W(L"V:", 0, TRUE);
    printf("disconnect: %lu ms (%lu)\n", GetTickCount() - t, r);
    return files ? 0 : 1;
}

int main(int argc, char **argv)
{
    typedef DWORD (WINAPI *connection3)(LPCWSTR, LPCWSTR, DWORD, LPVOID, LPDWORD);
    HMODULE mpr = LoadLibraryA("mpr.dll");
    connection3 state_of = (connection3)(void *)GetProcAddress(mpr, "WNetGetConnection3W");
    /* Missing from MinGW's libraries. */
    DWORD (WINAPI *restore)(HWND, LPCWSTR) = (void *)GetProcAddress(mpr, "WNetRestoreConnectionW");
    WCHAR public[MAX_PATH], visitor[MAX_PATH], nothing[MAX_PATH], name[MAX_PATH], expected[MAX_PATH];
    char buffer[2048], text[32] = {0};
    DWORD r, size, state = 9, done;
    HANDLE file;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 2 && !strcmp(argv[1], "time")) return timing(argv[2], argc > 3 ? argv[3] : "");
    if (argc > 1) snprintf(server, sizeof(server), "%s", argv[1]);
    path(public, "Public");
    path(visitor, "Visitor");
    path(nothing, "NoSuchShare");
    if (GetDriveTypeW(L"V:\\") != DRIVE_NO_ROOT_DIR)
    {
        printf("V: is taken\n");
        return 1;
    }
    if (mapped(public) || mapped(visitor))
    {
        printf("disconnect the drives of %s first\n", server);
        return 1;
    }

    r = map(L"V:", public, NULL, NULL, 0);
    check(r == NO_ERROR, "map a guest share", r);
    check(GetDriveTypeW(L"V:\\") == DRIVE_REMOTE, "the drive is remote", GetDriveTypeW(L"V:\\"));
    size = MAX_PATH;
    r = WNetGetConnectionW(L"V:", name, &size);
    check(!r && !_wcsicmp(name, public), "WNetGetConnection names the share", r);
    check(exists(L"V:\\Welcome.txt"), "a file on the drive", GetLastError());
    swprintf(expected, MAX_PATH, L"%ls\\Welcome.txt", public);
    check(exists(expected), "the same file by its UNC path", GetLastError());
    check(listed(public), "listed with the connected drives", 0);

    size = sizeof(buffer);
    r = WNetGetUniversalNameW(L"V:\\Welcome.txt", UNIVERSAL_NAME_INFO_LEVEL, buffer, &size);
    check(!r && !_wcsicmp(((UNIVERSAL_NAME_INFOW *)buffer)->lpUniversalName, expected), "universal name", r);
    size = sizeof(buffer);
    r = WNetGetUniversalNameW(L"V:\\Welcome.txt", REMOTE_NAME_INFO_LEVEL, buffer, &size);
    check(!r && !_wcsicmp(((REMOTE_NAME_INFOW *)buffer)->lpConnectionName, public) &&
          !wcscmp(((REMOTE_NAME_INFOW *)buffer)->lpRemainingPath, L"\\Welcome.txt"), "remote name", r);
    size = 4;
    r = WNetGetUniversalNameW(L"V:\\", UNIVERSAL_NAME_INFO_LEVEL, buffer, &size);
    check(r == WN_MORE_DATA && size > 4, "universal name, small buffer", r);
    size = sizeof(buffer);
    r = WNetGetUniversalNameW(L"C:\\", UNIVERSAL_NAME_INFO_LEVEL, buffer, &size);
    check(r == WN_NOT_CONNECTED, "universal name of a local drive", r);

    size = sizeof(state);
    r = state_of ? state_of(L"V:", NULL, 1, &state, &size) : ERROR_PROC_NOT_FOUND;
    check(!r && state == 0, "WNetGetConnection3 says connected", r);

    r = map(L"V:", public, NULL, NULL, 0);
    check(r == ERROR_ALREADY_ASSIGNED, "the letter is taken", r);

    DeleteFileW(L"V:\\netdrive-test.txt");
    file = CreateFileW(L"V:\\netdrive-test.txt", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
    check(file != INVALID_HANDLE_VALUE && WriteFile(file, "written", 7, &done, NULL), "write a file", GetLastError());
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    check(r == ERROR_OPEN_FILES, "disconnecting with a file open is refused", r);
    check(exists(L"V:\\Welcome.txt"), "and the drive stays", GetLastError());
    CloseHandle(file);
    file = CreateFileW(L"V:\\netdrive-test.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    done = 0;
    ReadFile(file, text, sizeof(text) - 1, &done, NULL);
    CloseHandle(file);
    check(!strcmp(text, "written"), "read it back", done);
    DeleteFileW(L"V:\\netdrive-test.txt");
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    check(r == NO_ERROR, "disconnect", r);
    check(GetDriveTypeW(L"V:\\") == DRIVE_NO_ROOT_DIR, "the letter is free", GetDriveTypeW(L"V:\\"));
    check(!exists(expected), "the UNC path is gone", 0);
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    check(r == WN_NOT_CONNECTED, "disconnect again", r);

    r = refused(visitor, NULL, NULL);
    check(r == ERROR_LOGON_FAILURE || r == ERROR_ACCESS_DENIED, "a share that wants a password", r);
    r = refused(visitor, L"visitor", L"wrong");
    check(r == ERROR_LOGON_FAILURE || r == ERROR_ACCESS_DENIED, "a wrong password", r);
    r = map(L"V:", visitor, L"visitor", L"Visitor ^1", 0);
    check(r == NO_ERROR, "the right password", r);
    check(exists(L"V:\\Secret.txt"), "the visitor's file", GetLastError());
    r = map(NULL, visitor, L"somebody", L"else", 0);
    check(r == ERROR_SESSION_CREDENTIAL_CONFLICT, "a second user for the share", r);
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    check(r == NO_ERROR, "disconnect it", r);

    r = refused(nothing, NULL, NULL);
    check(r == ERROR_BAD_NET_NAME || r == ERROR_BAD_NETPATH, "no such share", r);
    r = refused(L"\\\\no-such-computer\\Public", NULL, NULL);
    check(r == ERROR_BAD_NETPATH, "no such computer", r);
    r = refused(L"\\\\laptop", NULL, NULL);
    check(r == ERROR_BAD_NET_NAME, "no share named", r);

    r = map(NULL, public, NULL, NULL, 0);
    check(r == NO_ERROR && exists(expected), "a connection without a letter", r);
    r = WNetCancelConnection2W(public, 0, FALSE);
    check(r == NO_ERROR && !exists(expected), "and its end", r);

    r = map(L"V:", public, NULL, NULL, CONNECT_UPDATE_PROFILE | CONNECT_INTERACTIVE);
    check(r == NO_ERROR && remembered(), "a connection to be reconnected at logon", r);
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    check(r == NO_ERROR && remembered(), "disconnected, still remembered", r);
    size = sizeof(state);
    r = state_of ? state_of(L"V:", NULL, 1, &state, &size) : ERROR_PROC_NOT_FOUND;
    check(!r && state == 1, "WNetGetConnection3 says disconnected", r);
    r = restore(NULL, L"V:");
    check(r == NO_ERROR && exists(L"V:\\Welcome.txt"), "WNetRestoreConnection", r);
    r = WNetCancelConnection2W(L"V:", 0, FALSE);
    r = WNetCancelConnection2W(L"V:", CONNECT_UPDATE_PROFILE, FALSE);
    check(r == NO_ERROR && !remembered(), "forgotten while not connected", r);

    printf("%d failures\n", failures);
    return failures;
}
