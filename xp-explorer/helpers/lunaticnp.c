/* LunaticOS's network provider: "Microsoft Windows Network" over gvfs.
 *
 * Wine's mpr.dll passes WNetAddConnection, WNetCancelConnection and the list
 * of connections to the providers of HKLM\System\CurrentControlSet\Control\
 * NetworkProvider\Order; prefix/extras.py registers this one. XP's own,
 * ntlanman.dll, talks to the LanMan redirector, which Wine does not have.
 *
 * A share is mounted on the Linux side by smb_connect.py beside this DLL
 * (session/smb_connect.py), which links \\SERVER\share to the mount
 * (dosdevices/unc/SERVER/share, where Wine resolves UNC paths). The drive
 * letter is then defined through mountmgr as a network drive on that path,
 * so Wine's WNetGetConnection names the share. mpr remembers the drives that
 * are to be reconnected at logon (HKCU\Network).
 *
 * Wine gives a Linux program neither its standard input nor its exit status:
 * the request, with the password, goes into a file in the user's runtime
 * directory (/run/user/UID, which only they can enter), which the helper
 * deletes as soon as it has read it, and the answer comes back in another.
 *
 * Exports for xptray.exe: ReconnectNetworkDrives, run at logon.
 *
 * Every process that loads mpr.dll loads this DLL, so it imports no more than
 * kernel32. Public Win32 APIs, and Wine's mountmgr requests. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <winnetwk.h>
#include <npapi.h>
#include <shlobj.h>
#include <dbt.h>
#include <wincred.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* Where XP shows the provider, it shows this name. */
#define PROVIDER L"Microsoft Windows Network"

/* How long smb_connect.py gets; its own limit is shorter. */
#define HELPER_MS 90000

/* Wine's Unix code page, in which its Unix file names are. */
#define CP_UNIXCP 65010

/* Wine's own requests to mountmgr.sys (include/ddk/mountmgr.h). */
#define IOCTL_MOUNTMGR_DEFINE_UNIX_DRIVE CTL_CODE('m', 32, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define IOCTL_MOUNTMGR_QUERY_UNIX_DRIVE CTL_CODE('m', 33, METHOD_BUFFERED, FILE_READ_ACCESS)
struct unix_drive
{
    ULONG size, type, fs_type;
    DWORD serial;
    ULONGLONG unix_dev;
    WCHAR letter;
    USHORT mount_point_offset, device_offset, label_offset;
};

/* A name of a server or a share, and a \\server\share path. */
#define NAME_MAX_CHARS 256
#define REMOTE_MAX_CHARS (2 * NAME_MAX_CHARS + 4)

static HINSTANCE module;

/* ---- Drive letters ------------------------------------------------------ */

static HANDLE open_mountmgr(DWORD access)
{
    return CreateFileW(L"\\\\.\\MountPointManager", access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

/* The share of drive LETTER, as \\server\share, if it is one of ours: a drive
 * on a path under dosdevices/unc. */
static BOOL drive_share(WCHAR letter, WCHAR remote[REMOTE_MAX_CHARS])
{
    union { struct unix_drive drive; char bytes[2048]; } out;
    struct unix_drive in = {0};
    const char *point;
    HANDLE manager;
    DWORD read;
    BOOL ok;
    WCHAR *p;

    if ((manager = open_mountmgr(GENERIC_READ)) == INVALID_HANDLE_VALUE) return FALSE;
    in.letter = letter;
    memset(&out, 0, sizeof(out));
    ok = DeviceIoControl(manager, IOCTL_MOUNTMGR_QUERY_UNIX_DRIVE, &in, sizeof(in), &out, sizeof(out) - 1, &read, NULL);
    CloseHandle(manager);
    if (!ok || !out.drive.mount_point_offset) return FALSE;
    point = out.bytes + out.drive.mount_point_offset;
    if (strncmp(point, "unc/", 4)) return FALSE;
    remote[0] = remote[1] = '\\';
    if (!MultiByteToWideChar(CP_UNIXCP, 0, point + 4, -1, remote + 2, REMOTE_MAX_CHARS - 2)) return FALSE;
    for (p = remote + 2; *p; p++)
        if (*p == '/') *p = '\\';
    return TRUE;
}

/* Makes LETTER a network drive on MOUNT_POINT ("unc/server/share"), or with
 * NULL removes it. */
static BOOL define_drive(WCHAR letter, const char *mount_point)
{
    struct { struct unix_drive drive; char point[1024]; } in = {0};
    HANDLE manager;
    DWORD read;
    BOOL ok;

    in.drive.size = sizeof(in);
    in.drive.letter = letter;
    in.drive.type = mount_point ? DRIVE_REMOTE : DRIVE_NO_ROOT_DIR;
    if (mount_point)
    {
        if (strlen(mount_point) >= sizeof(in.point)) return FALSE;
        strcpy(in.point, mount_point);
        in.drive.mount_point_offset = offsetof(__typeof__(in), point);
    }
    if ((manager = open_mountmgr(GENERIC_READ | GENERIC_WRITE)) == INVALID_HANDLE_VALUE) return FALSE;
    ok = DeviceIoControl(manager, IOCTL_MOUNTMGR_DEFINE_UNIX_DRIVE, &in, sizeof(in), NULL, 0, &read, NULL);
    CloseHandle(manager);
    return ok;
}

/* Tells Explorer and the programs that drive LETTER came or went: mountmgr
 * says so only for the drives it finds itself. */
static void announce(WCHAR letter, BOOL arrived)
{
    DEV_BROADCAST_VOLUME volume = {.dbcv_size = sizeof(volume), .dbcv_devicetype = DBT_DEVTYP_VOLUME,
                                   .dbcv_flags = DBTF_NET, .dbcv_unitmask = 1u << (letter - 'A')};
    typedef void (WINAPI *change_notify)(LONG, UINT, LPCVOID, LPCVOID);
    typedef LONG (WINAPI *broadcast)(DWORD, LPDWORD, UINT, WPARAM, LPARAM);
    HMODULE shell32 = LoadLibraryW(L"shell32.dll"), user32 = LoadLibraryW(L"user32.dll");
    WCHAR root[] = {letter, ':', '\\', 0};
    change_notify notify;
    broadcast send;

    if (shell32 && (notify = (change_notify)(void *)GetProcAddress(shell32, "SHChangeNotify")))
        notify(arrived ? SHCNE_DRIVEADD : SHCNE_DRIVEREMOVED, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, root, NULL);
    if (user32 && (send = (broadcast)(void *)GetProcAddress(user32, "BroadcastSystemMessageW")))
        /* As mountmgr.sys sends it: XP's Explorer, whose list of drives is
         * made at logon, takes no notice of BSM_APPLICATIONS with BSF_NOHANG. */
        send(BSF_FORCEIFHUNG | BSF_QUERY, NULL, WM_DEVICECHANGE,
             arrived ? DBT_DEVICEARRIVAL : DBT_DEVICEREMOVECOMPLETE, (LPARAM)&volume);
    if (user32) FreeLibrary(user32);
    if (shell32) FreeLibrary(shell32);
}

/* ---- The Linux helper --------------------------------------------------- */

typedef char *(CDECL *unix_file_name)(const WCHAR *);

/* The user's ID, from the Linux side. */
static BOOL user_id(unsigned long *uid)
{
    char text[1024], *line;
    DWORD done = 0;
    HANDLE file = CreateFileW(L"Z:\\proc\\self\\status", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(file, text, sizeof(text) - 1, &done, NULL);
    CloseHandle(file);
    text[done] = 0;
    if (!(line = strstr(text, "\nUid:"))) return FALSE;
    *uid = strtoul(line + 5, NULL, 10);
    return TRUE;
}

/* A request's lines, "key=value" in UTF-8. */
struct request
{
    char text[4096];
    size_t length;
    BOOL overflow;
};

static void add_line(struct request *request, const char *key, const WCHAR *value)
{
    char utf8[1536];
    int size;

    if (!value) return;
    size = WideCharToMultiByte(CP_UTF8, 0, value, -1, utf8, sizeof(utf8), NULL, NULL);
    if (size <= 0 || strpbrk(utf8, "\r\n") ||
        request->length + strlen(key) + size + 2 > sizeof(request->text)) request->overflow = TRUE;
    else request->length += sprintf(request->text + request->length, "%s=%s\n", key, utf8);
    SecureZeroMemory(utf8, sizeof(utf8));
}

/* Runs smb_connect.py with REQUEST. Returns 0 with the second line of its
 * answer in REPLY, or a Windows error. */
static DWORD run_helper(struct request *request, char *reply, size_t reply_size)
{
    static LONG serial;
    WCHAR script[MAX_PATH], path[MAX_PATH], answer[MAX_PATH], line[1024], *slash;
    char unix_path[128], unix_answer[136], *helper, text[2048], *second, *end;
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    unix_file_name get;
    unsigned long uid;
    DWORD done, waited, size;
    HANDLE file;
    int length;

    get = (unix_file_name)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "wine_get_unix_file_name");
    size = GetModuleFileNameW(module, script, MAX_PATH);
    if (!get || !size || size >= MAX_PATH - 20 || !(slash = wcsrchr(script, '\\')) || !user_id(&uid))
        return ERROR_NO_NETWORK;
    wcscpy(slash + 1, L"smb_connect.py");

    snprintf(unix_path, sizeof(unix_path), "/run/user/%lu/lunaticnp-%lu-%lu-%ld", uid, GetCurrentProcessId(),
             GetTickCount(), InterlockedIncrement(&serial));
    snprintf(unix_answer, sizeof(unix_answer), "%s.result", unix_path);
    swprintf(path, MAX_PATH, L"Z:%hs", unix_path);
    swprintf(answer, MAX_PATH, L"Z:%hs", unix_answer);
    for (slash = path; *slash; slash++)
        if (*slash == '/') *slash = '\\';
    for (slash = answer; *slash; slash++)
        if (*slash == '/') *slash = '\\';

    request->length += snprintf(request->text + request->length, sizeof(request->text) - request->length,
                                "result=%s\n", unix_answer);
    if (request->overflow || request->length >= sizeof(request->text)) return ERROR_INVALID_PARAMETER;
    if (!(helper = get(script))) return ERROR_NO_NETWORK;
    length = _snwprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG python3 -I \"");
    if (!MultiByteToWideChar(CP_UNIXCP, 0, helper, -1, line + length, ARRAYSIZE(line) - length - 160))
    {
        HeapFree(GetProcessHeap(), 0, helper);
        return ERROR_NO_NETWORK;
    }
    HeapFree(GetProcessHeap(), 0, helper);
    length = wcslen(line);
    _snwprintf(line + length, ARRAYSIZE(line) - length, L"\" %hs", unix_path);
    line[ARRAYSIZE(line) - 1] = 0;

    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return ERROR_NO_NETWORK;
    done = 0;
    WriteFile(file, request->text, request->length, &done, NULL);
    CloseHandle(file);
    if (done != request->length ||
        !CreateProcessW(L"Z:\\usr\\bin\\env", line, NULL, NULL, FALSE, 0, NULL, L"C:\\", &startup, &process))
    {
        DeleteFileW(path);
        return ERROR_NO_NETWORK;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);

    /* The answer is written in one piece, under its name when complete. */
    for (waited = 0, done = 0; !done && waited < HELPER_MS; waited += 50, Sleep(50))
    {
        file = CreateFileW(answer, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(file, text, sizeof(text) - 1, &done, NULL)) done = 0;
        CloseHandle(file);
    }
    DeleteFileW(answer);
    DeleteFileW(path);
    if (!done) return ERROR_SEM_TIMEOUT;
    text[done] = 0;
    if (!(second = strchr(text, '\n'))) return ERROR_UNEXP_NET_ERR;
    *second++ = 0;
    if ((end = strchr(second, '\n'))) *end = 0;
    if (!strcmp(text, "ok"))
    {
        if (reply) snprintf(reply, reply_size, "%s", second);
        return 0;
    }
    size = strtoul(second, NULL, 10);
    return size ? size : ERROR_UNEXP_NET_ERR;
}

/* ---- Connections -------------------------------------------------------- */

static BOOL valid_name(const WCHAR *name, size_t length)
{
    size_t i;

    if (!length || length >= NAME_MAX_CHARS) return FALSE;
    if (name[0] == '.' && (length == 1 || (length == 2 && name[1] == '.'))) return FALSE;
    for (i = 0; i < length; i++)
        if (name[i] < 32 || wcschr(L"\\/:*?\"<>|", name[i])) return FALSE;
    return TRUE;
}

/* SERVER and SHARE of "\\server\share", with or without a backslash at the
 * end. Nothing deeper: XP maps shares, not folders in them. */
static BOOL split_remote(const WCHAR *remote, WCHAR *server, WCHAR *share)
{
    const WCHAR *end, *name;
    size_t length;

    if (!remote || remote[0] != '\\' || remote[1] != '\\' || !(end = wcschr(remote + 2, '\\'))) return FALSE;
    length = end - remote - 2;
    if (!valid_name(remote + 2, length)) return FALSE;
    memcpy(server, remote + 2, length * sizeof(WCHAR));
    server[length] = 0;
    name = end + 1;
    length = wcslen(name);
    if (length && name[length - 1] == '\\') length--;
    if (!valid_name(name, length)) return FALSE;
    memcpy(share, name, length * sizeof(WCHAR));
    share[length] = 0;
    return TRUE;
}

/* The letter NAME stands for, "Z:" or "Z:\", in upper case; 0 for none. */
static WCHAR drive_letter(const WCHAR *name)
{
    WCHAR letter;

    if (!name || !name[0] || name[1] != ':' || (name[2] && (name[2] != '\\' || name[3]))) return 0;
    letter = name[0] >= 'a' && name[0] <= 'z' ? name[0] - 'a' + 'A' : name[0];
    return letter >= 'A' && letter <= 'Z' ? letter : 0;
}

/* Whether the share of drive LETTER can be reached. */
static BOOL reachable(WCHAR letter)
{
    WCHAR root[] = {letter, ':', '\\', 0};

    return GetFileAttributesW(root) != INVALID_FILE_ATTRIBUTES;
}

static BOOL letter_used(WCHAR letter)
{
    return (GetLogicalDrives() & (1u << (letter - 'A'))) != 0;
}

/* Whether drive LETTER is on REMOTE already. */
static BOOL letter_holds(WCHAR letter, const WCHAR *remote)
{
    WCHAR other[REMOTE_MAX_CHARS];

    return drive_share(letter, other) && !_wcsicmp(other, remote);
}

/* Whether a drive letter other than EXCEPT is connected to REMOTE. */
static BOOL share_in_use(const WCHAR *remote, WCHAR except)
{
    WCHAR other[REMOTE_MAX_CHARS], letter;
    DWORD drives = GetLogicalDrives();

    for (letter = 'A'; letter <= 'Z'; letter++)
        if (letter != except && (drives & (1u << (letter - 'A'))) && drive_share(letter, other) &&
            !_wcsicmp(other, remote)) return TRUE;
    return FALSE;
}

DWORD APIENTRY NPGetCaps(DWORD index)
{
    switch (index)
    {
    case WNNC_SPEC_VERSION: return WNNC_SPEC_VERSION51;
    case WNNC_NET_TYPE: return WNNC_NET_LANMAN;
    case WNNC_CONNECTION:
        return WNNC_CON_ADDCONNECTION | WNNC_CON_ADDCONNECTION3 | WNNC_CON_CANCELCONNECTION | WNNC_CON_GETCONNECTIONS;
    case WNNC_ENUMERATION: return WNNC_ENUM_LOCAL;
    case WNNC_START: return 0;
    default: return 0;
    }
}

/* One attempt to mount \\SERVER\SHARE as USER ("name" or "DOMAIN\name"). */
static DWORD mount_share(const WCHAR *server, const WCHAR *share, const WCHAR *user, const WCHAR *password,
                         BOOL save, char *mount_point, size_t size)
{
    WCHAR domain[NAME_MAX_CHARS];
    const WCHAR *backslash;
    struct request request = {0};
    DWORD error;

    request.length = sprintf(request.text, "op=mount\n");
    add_line(&request, "server", server);
    add_line(&request, "share", share);
    /* "DOMAIN\user" is two names to Samba. */
    if (user && *user)
    {
        if ((backslash = wcschr(user, '\\')) && backslash - user < NAME_MAX_CHARS)
        {
            memcpy(domain, user, (backslash - user) * sizeof(WCHAR));
            domain[backslash - user] = 0;
            add_line(&request, "domain", domain);
            add_line(&request, "user", backslash + 1);
        }
        else add_line(&request, "user", user);
    }
    add_line(&request, "password", password);
    if (save) add_line(&request, "save", L"1");
    error = run_helper(&request, mount_point, size);
    SecureZeroMemory(&request, sizeof(request));
    return error;
}

/* Asks for the user name and password of SERVER, as XP does ("Connect to
 * SERVER"); AGAIN says that the last ones were wrong. */
static DWORD ask_password(HWND owner, const WCHAR *server, WCHAR *user, WCHAR *password, BOOL *save, BOOL again)
{
    typedef DWORD (WINAPI *prompt)(CREDUI_INFOW *, const WCHAR *, void *, DWORD, WCHAR *, ULONG, WCHAR *, ULONG,
                                   BOOL *, DWORD);
    CREDUI_INFOW info = {.cbSize = sizeof(info), .hwndParent = owner};
    HMODULE credui = LoadLibraryW(L"credui.dll");
    DWORD error = ERROR_NO_NETWORK;
    prompt ask;

    if (credui && (ask = (prompt)(void *)GetProcAddress(credui, "CredUIPromptForCredentialsW")))
        error = ask(&info, server, NULL, 0, user, CREDUI_MAX_USERNAME_LENGTH, password, CREDUI_MAX_PASSWORD_LENGTH,
                    save, CREDUI_FLAGS_GENERIC_CREDENTIALS | CREDUI_FLAGS_ALWAYS_SHOW_UI |
                    CREDUI_FLAGS_DO_NOT_PERSIST | CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX |
                    (again ? CREDUI_FLAGS_INCORRECT_PASSWORD : 0));
    if (credui) FreeLibrary(credui);
    return error;
}

DWORD APIENTRY NPAddConnection3(HWND owner, NETRESOURCEW *resource, WCHAR *password, WCHAR *user, DWORD flags)
{
    WCHAR server[NAME_MAX_CHARS], share[NAME_MAX_CHARS], letter = 0;
    WCHAR asked_user[CREDUI_MAX_USERNAME_LENGTH + 1] = {0}, asked_password[CREDUI_MAX_PASSWORD_LENGTH + 1] = {0};
    BOOL persistent = (flags & CONNECT_UPDATE_PROFILE) != 0, remember = FALSE, again;
    char mount_point[1024];
    DWORD error;

    if (!resource) return ERROR_INVALID_PARAMETER;
    if (resource->dwType != RESOURCETYPE_ANY && resource->dwType != RESOURCETYPE_DISK) return ERROR_BAD_DEV_TYPE;
    if (!split_remote(resource->lpRemoteName, server, share)) return ERROR_BAD_NET_NAME;
    if (resource->lpLocalName && resource->lpLocalName[0])
    {
        if (!(letter = drive_letter(resource->lpLocalName))) return ERROR_BAD_DEVICE;
        /* A letter left on the share while it was gone is connected anew. */
        if (letter_used(letter) && !(letter_holds(letter, resource->lpRemoteName) && !reachable(letter)))
            return WN_ALREADY_CONNECTED;
    }

    error = mount_share(server, share, user, password, persistent, mount_point, sizeof(mount_point));
    if (user) wcsncpy(asked_user, user, CREDUI_MAX_USERNAME_LENGTH);
    for (again = password != NULL;
         (flags & CONNECT_INTERACTIVE) && (error == ERROR_LOGON_FAILURE || error == ERROR_ACCESS_DENIED);
         again = TRUE)
    {
        if ((error = ask_password(owner, server, asked_user, asked_password, &remember, again))) break;
        error = mount_share(server, share, asked_user, asked_password, persistent || remember,
                            mount_point, sizeof(mount_point));
        SecureZeroMemory(asked_password, sizeof(asked_password));
    }
    if (error || !letter) return error;

    /* Another program may have taken the letter in the meantime. */
    if (letter_used(letter) && !letter_holds(letter, resource->lpRemoteName)) return WN_ALREADY_CONNECTED;
    if (!define_drive(letter, mount_point)) return ERROR_UNEXP_NET_ERR;
    announce(letter, TRUE);
    return WN_SUCCESS;
}

DWORD APIENTRY NPAddConnection(NETRESOURCEW *resource, WCHAR *password, WCHAR *user)
{
    return NPAddConnection3(NULL, resource, password, user, 0);
}

DWORD APIENTRY NPCancelConnection(WCHAR *name, BOOL force)
{
    WCHAR remote[REMOTE_MAX_CHARS], server[NAME_MAX_CHARS], share[NAME_MAX_CHARS], letter = drive_letter(name);
    struct request request = {0};
    DWORD error;

    if (!name) return ERROR_INVALID_PARAMETER;
    if (letter)
    {
        if (!drive_share(letter, remote)) return WN_NOT_CONNECTED;
        if (!split_remote(remote, server, share)) share[0] = 0;
    }
    else
    {
        /* A connection without a letter: \\server\share by name. */
        if (!split_remote(name, server, share) || share_in_use(name, 0)) return WN_NOT_CONNECTED;
        wcsncpy(remote, name, REMOTE_MAX_CHARS - 1);
        remote[REMOTE_MAX_CHARS - 1] = 0;
    }
    /* The share is unmounted when no other letter uses it. */
    if (share[0] && !share_in_use(remote, letter))
    {
        request.length = sprintf(request.text, "op=unmount\n");
        add_line(&request, "server", server);
        add_line(&request, "share", share);
        if (force) add_line(&request, "force", L"1");
        error = run_helper(&request, NULL, 0);
        /* A letter goes when its mount already is gone, and when forced
         * whatever became of the mount. */
        if (error && !(letter && (force || error == ERROR_NOT_CONNECTED))) return error;
    }
    if (letter)
    {
        if (!define_drive(letter, NULL)) return ERROR_UNEXP_NET_ERR;
        announce(letter, FALSE);
    }
    return WN_SUCCESS;
}

DWORD APIENTRY NPGetConnection(WCHAR *local, WCHAR *remote, DWORD *length)
{
    WCHAR share[REMOTE_MAX_CHARS], letter = drive_letter(local);
    DWORD needed;

    if (!length) return ERROR_INVALID_PARAMETER;
    if (!letter) return ERROR_BAD_DEVICE;
    if (!drive_share(letter, share)) return WN_NOT_CONNECTED;
    needed = wcslen(share) + 1;
    if (!remote || *length < needed)
    {
        *length = needed;
        return WN_MORE_DATA;
    }
    wcscpy(remote, share);
    return WN_SUCCESS;
}

/* ---- The list of connections -------------------------------------------- */

struct enumeration
{
    WCHAR next;  /* the next letter to look at */
};

DWORD APIENTRY NPOpenEnum(DWORD scope, DWORD type, DWORD usage, NETRESOURCEW *resource, HANDLE *handle)
{
    struct enumeration *enumeration;

    (void)usage;
    (void)resource;
    if (scope != RESOURCE_CONNECTED) return WN_NOT_SUPPORTED;
    if (type != RESOURCETYPE_ANY && !(type & RESOURCETYPE_DISK)) return WN_NOT_SUPPORTED;
    if (!handle) return ERROR_INVALID_PARAMETER;
    if (!(enumeration = HeapAlloc(GetProcessHeap(), 0, sizeof(*enumeration)))) return WN_OUT_OF_MEMORY;
    enumeration->next = 'A';
    *handle = enumeration;
    return WN_SUCCESS;
}

/* Puts STRING at the end of the free space, which ends at *END. */
static WCHAR *put_string(WCHAR **end, const WCHAR *string)
{
    *end -= wcslen(string) + 1;
    return wcscpy(*end, string);
}

DWORD APIENTRY NPEnumResource(HANDLE handle, DWORD *count, void *buffer, DWORD *size)
{
    struct enumeration *enumeration = handle;
    NETRESOURCEW *next = buffer;
    WCHAR remote[REMOTE_MAX_CHARS], local[] = L"A:", *end;
    DWORD wanted, found = 0, drives = GetLogicalDrives();
    size_t needed, room;

    if (!enumeration || !count || !buffer || !size) return ERROR_INVALID_PARAMETER;
    wanted = *count;
    room = *size;
    end = (WCHAR *)((char *)buffer + (*size & ~1u));
    for (; found < wanted && enumeration->next <= 'Z'; enumeration->next++)
    {
        local[0] = enumeration->next;
        if (!(drives & (1u << (local[0] - 'A'))) || !drive_share(local[0], remote) || !reachable(local[0]))
            continue;
        needed = sizeof(NETRESOURCEW) + (wcslen(local) + wcslen(remote) + wcslen(PROVIDER) + 3) * sizeof(WCHAR);
        if (needed > room) break;
        room -= needed;
        memset(next, 0, sizeof(*next));
        next->dwScope = RESOURCE_CONNECTED;
        next->dwType = RESOURCETYPE_DISK;
        next->dwDisplayType = RESOURCEDISPLAYTYPE_SHARE;
        next->dwUsage = RESOURCEUSAGE_CONNECTABLE;
        next->lpLocalName = put_string(&end, local);
        next->lpRemoteName = put_string(&end, remote);
        next->lpProvider = put_string(&end, PROVIDER);
        next++;
        found++;
    }
    *count = found;
    if (found) return WN_SUCCESS;
    if (enumeration->next > 'Z') return WN_NO_MORE_ENTRIES;
    *size = sizeof(NETRESOURCEW) + (REMOTE_MAX_CHARS + 32) * sizeof(WCHAR);
    return WN_MORE_DATA;
}

DWORD APIENTRY NPCloseEnum(HANDLE handle)
{
    HeapFree(GetProcessHeap(), 0, handle);
    return WN_SUCCESS;
}

/* ---- At logon ----------------------------------------------------------- */

/* For xptray.exe, at logon: drops the network drives whose mount is gone (they
 * outlive the session), then connects the ones to be reconnected. Returns what
 * WNetRestoreConnection does. Takes as long as the servers do. */
DWORD WINAPI ReconnectNetworkDrives(void)
{
    typedef DWORD (WINAPI *restore)(HWND, LPCWSTR);
    WCHAR remote[REMOTE_MAX_CHARS], letter;
    DWORD drives = GetLogicalDrives();
    restore connect;
    HMODULE mpr;

    for (letter = 'A'; letter <= 'Z'; letter++)
    {
        if ((drives & (1u << (letter - 'A'))) && drive_share(letter, remote) && !reachable(letter) &&
            define_drive(letter, NULL))
            announce(letter, FALSE);
    }
    if (!(mpr = LoadLibraryW(L"mpr.dll")) ||
        !(connect = (restore)(void *)GetProcAddress(mpr, "WNetRestoreConnectionW"))) return ERROR_NO_NETWORK;
    return connect(NULL, NULL);
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}
