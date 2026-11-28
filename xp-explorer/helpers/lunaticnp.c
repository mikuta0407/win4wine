/* LunaticOS's network provider: "Microsoft Windows Network" over gvfs.
 *
 * Wine's mpr.dll passes WNetAddConnection, WNetCancelConnection and the list
 * of connections to the providers of HKLM\System\CurrentControlSet\Control\
 * NetworkProvider\Order; prefix/extras.py registers this one. XP's own,
 * ntlanman.dll, talks to the LanMan redirector, which Wine does not have.
 *
 * It also answers XP's shell about the network: the workgroup, its computers
 * (those that session/network_places.py saw announce SMB, listed in
 * C:\xp\network-places\computers.txt), a computer's shares (listed by
 * smb_connect.py), what a \\server\share name stands for and what holds it.
 * A connection to \\server alone logs on to it, for its list of shares; XP's
 * shell asks for one, and for one to a share it opens.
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

/* The one workgroup that computers are listed in, as Wine's
 * NetGetJoinInformation names this computer's. */
#define WORKGROUP L"Workgroup"
/* The computers that offer shares, as session/network_places.py lists them. */
#define COMPUTERS L"C:\\xp\\network-places\\computers.txt"
/* What smb_connect.py answers at most: a list of shares. */
#define ANSWER_BYTES 65536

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

/* Runs smb_connect.py with REQUEST. Returns 0 with what its answer says after
 * "ok", lines of UTF-8, in REPLY, or a Windows error. */
static DWORD run_helper(struct request *request, char *reply, size_t reply_size)
{
    static LONG serial;
    WCHAR script[MAX_PATH], path[MAX_PATH], answer[MAX_PATH], line[1024], *slash;
    char unix_path[128], unix_answer[136], *helper, *text, *second;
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

    if (!(text = HeapAlloc(GetProcessHeap(), 0, ANSWER_BYTES))) return WN_OUT_OF_MEMORY;
    /* The answer is written in one piece, under its name when complete. */
    for (waited = 0, done = 0; !done && waited < HELPER_MS; waited += 50, Sleep(50))
    {
        file = CreateFileW(answer, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(file, text, ANSWER_BYTES - 1, &done, NULL)) done = 0;
        CloseHandle(file);
    }
    DeleteFileW(answer);
    DeleteFileW(path);
    text[done] = 0;
    if (!done) size = ERROR_SEM_TIMEOUT;
    else if (!(second = strchr(text, '\n'))) size = ERROR_UNEXP_NET_ERR;
    else
    {
        *second++ = 0;
        if (!strcmp(text, "ok"))
        {
            if (reply) snprintf(reply, reply_size, "%s", second);
            size = 0;
        }
        else if (!(size = strtoul(second, NULL, 10))) size = ERROR_UNEXP_NET_ERR;
    }
    HeapFree(GetProcessHeap(), 0, text);
    return size;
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

/* SERVER and SHARE of "\\server\share\rest"; SHARE is empty for "\\server".
 * *REST points at what follows the share, from its backslash on, if anything
 * but that backslash does. */
static BOOL split_path(const WCHAR *remote, WCHAR *server, WCHAR *share, const WCHAR **rest)
{
    const WCHAR *name, *end;
    size_t length;

    if (!remote || remote[0] != '\\' || remote[1] != '\\') return FALSE;
    name = remote + 2;
    end = wcschr(name, '\\');
    length = end ? (size_t)(end - name) : wcslen(name);
    if (!valid_name(name, length)) return FALSE;
    memcpy(server, name, length * sizeof(WCHAR));
    server[length] = 0;
    share[0] = 0;
    *rest = NULL;
    if (!end || !end[1]) return TRUE;
    name = end + 1;
    end = wcschr(name, '\\');
    length = end ? (size_t)(end - name) : wcslen(name);
    if (!valid_name(name, length)) return FALSE;
    memcpy(share, name, length * sizeof(WCHAR));
    share[length] = 0;
    if (end && end[1]) *rest = end;
    return TRUE;
}

/* SERVER and SHARE of "\\server\share", with or without a backslash at the
 * end. Nothing deeper: XP maps shares, not folders in them. */
static BOOL split_remote(const WCHAR *remote, WCHAR *server, WCHAR *share)
{
    const WCHAR *rest;

    return split_path(remote, server, share, &rest) && share[0] && !rest;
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
    case WNNC_ENUMERATION: return WNNC_ENUM_LOCAL | WNNC_ENUM_GLOBAL;
    case WNNC_DIALOG:
        return WNNC_DLG_GETRESOURCEINFORMATION | WNNC_DLG_GETRESOURCEPARENT | WNNC_DLG_FORMATNETWORKNAME;
    case WNNC_START: return 0;
    default: return 0;
    }
}

/* One attempt to connect to \\SERVER\SHARE as USER ("name" or "DOMAIN\name"):
 * mounts the share, and REPLY says where. Without a SHARE it lists the server's
 * shares into REPLY, lines of "name<TAB>comment". */
static DWORD connect_to(const WCHAR *server, const WCHAR *share, const WCHAR *user, const WCHAR *password,
                        BOOL save, char *reply, size_t size)
{
    WCHAR domain[NAME_MAX_CHARS];
    const WCHAR *backslash;
    struct request request = {0};
    DWORD error;

    request.length = sprintf(request.text, share ? "op=mount\n" : "op=list\n");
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
    error = run_helper(&request, reply, size);
    SecureZeroMemory(&request, sizeof(request));
    /* The end of the line that says where a share is mounted. */
    if (!error && share && reply) reply[strcspn(reply, "\n")] = 0;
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

/* connect_to, asking for another user name and password while the server
 * refuses those given, if FLAGS allow it. */
static DWORD connect_asking(HWND owner, const WCHAR *server, const WCHAR *share, const WCHAR *user,
                            const WCHAR *password, DWORD flags, char *reply, size_t size)
{
    WCHAR asked_user[CREDUI_MAX_USERNAME_LENGTH + 1] = {0}, asked_password[CREDUI_MAX_PASSWORD_LENGTH + 1] = {0};
    BOOL persistent = (flags & CONNECT_UPDATE_PROFILE) != 0, remember = FALSE, again;
    DWORD error;

    error = connect_to(server, share, user, password, persistent, reply, size);
    if (user) wcsncpy(asked_user, user, CREDUI_MAX_USERNAME_LENGTH);
    for (again = password != NULL;
         (flags & CONNECT_INTERACTIVE) && (error == ERROR_LOGON_FAILURE || error == ERROR_ACCESS_DENIED);
         again = TRUE)
    {
        if ((error = ask_password(owner, server, asked_user, asked_password, &remember, again))) break;
        error = connect_to(server, share, asked_user, asked_password, persistent || remember, reply, size);
        SecureZeroMemory(asked_password, sizeof(asked_password));
    }
    return error;
}

DWORD APIENTRY NPAddConnection3(HWND owner, NETRESOURCEW *resource, WCHAR *password, WCHAR *user, DWORD flags)
{
    WCHAR server[NAME_MAX_CHARS], share[NAME_MAX_CHARS], letter = 0;
    const WCHAR *rest;
    char mount_point[1024];
    DWORD error;

    if (!resource) return ERROR_INVALID_PARAMETER;
    if (resource->dwType != RESOURCETYPE_ANY && resource->dwType != RESOURCETYPE_DISK) return ERROR_BAD_DEV_TYPE;
    if (!split_path(resource->lpRemoteName, server, share, &rest) || rest) return ERROR_BAD_NET_NAME;
    /* A server, to log on to it: by its name, or its share of the same use. */
    if (!share[0] || !_wcsicmp(share, L"IPC$"))
    {
        if (resource->lpLocalName && resource->lpLocalName[0]) return ERROR_BAD_NET_NAME;
        return connect_asking(owner, server, NULL, user, password, flags, NULL, 0);
    }
    if (resource->lpLocalName && resource->lpLocalName[0])
    {
        if (!(letter = drive_letter(resource->lpLocalName))) return ERROR_BAD_DEVICE;
        /* A letter left on the share while it was gone is connected anew. */
        if (letter_used(letter) && !(letter_holds(letter, resource->lpRemoteName) && !reachable(letter)))
            return WN_ALREADY_CONNECTED;
    }

    error = connect_asking(owner, server, share, user, password, flags, mount_point, sizeof(mount_point));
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

/* ---- Lists: connections, computers, shares ------------------------------ */

/* A computer or a share, or the workgroup. */
struct item
{
    DWORD display;  /* RESOURCEDISPLAYTYPE_* */
    WCHAR *remote, *comment;
};

struct enumeration
{
    DWORD scope;
    WCHAR next;  /* connected drives: the next letter to look at */
    struct item *items;  /* the others: the list, and the next to give */
    unsigned int count, room, given;
};

static WCHAR *copy_string(const WCHAR *string)
{
    size_t size = (wcslen(string) + 1) * sizeof(WCHAR);
    WCHAR *copy = HeapAlloc(GetProcessHeap(), 0, size);

    if (copy) memcpy(copy, string, size);
    return copy;
}

static void free_enumeration(struct enumeration *enumeration)
{
    unsigned int i;

    for (i = 0; i < enumeration->count; i++)
    {
        HeapFree(GetProcessHeap(), 0, enumeration->items[i].remote);
        HeapFree(GetProcessHeap(), 0, enumeration->items[i].comment);
    }
    HeapFree(GetProcessHeap(), 0, enumeration->items);
    HeapFree(GetProcessHeap(), 0, enumeration);
}

static BOOL add_item(struct enumeration *enumeration, DWORD display, const WCHAR *remote, const WCHAR *comment)
{
    struct item *items = enumeration->items, *item;

    if (enumeration->count == enumeration->room)
    {
        unsigned int room = enumeration->room ? 2 * enumeration->room : 16;

        items = items ? HeapReAlloc(GetProcessHeap(), 0, items, room * sizeof(*items))
                      : HeapAlloc(GetProcessHeap(), 0, room * sizeof(*items));
        if (!items) return FALSE;
        enumeration->items = items;
        enumeration->room = room;
    }
    item = &items[enumeration->count];
    item->display = display;
    item->comment = comment && *comment ? copy_string(comment) : NULL;
    if (!(item->remote = copy_string(remote)))
    {
        HeapFree(GetProcessHeap(), 0, item->comment);
        return FALSE;
    }
    enumeration->count++;
    return TRUE;
}

/* Adds the items of LINES, "name<TAB>comment" in UTF-8, which it takes apart:
 * a computer \\name each, or with SERVER a share \\SERVER\name. */
static BOOL add_lines(struct enumeration *enumeration, char *lines, const WCHAR *server)
{
    WCHAR name[NAME_MAX_CHARS], comment[NAME_MAX_CHARS], remote[REMOTE_MAX_CHARS];
    char *line, *next, *tab, *end;

    for (line = lines; line && *line; line = next)
    {
        if ((next = strchr(line, '\n'))) *next++ = 0;
        if ((end = strchr(line, '\r'))) *end = 0;
        if ((tab = strchr(line, '\t'))) *tab++ = 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, line, -1, name, ARRAYSIZE(name)) || !valid_name(name, wcslen(name)))
            continue;
        if (!tab || !MultiByteToWideChar(CP_UTF8, 0, tab, -1, comment, ARRAYSIZE(comment))) comment[0] = 0;
        if (server) swprintf(remote, REMOTE_MAX_CHARS, L"\\\\%ls\\%ls", server, name);
        else swprintf(remote, REMOTE_MAX_CHARS, L"\\\\%ls", name);
        if (!add_item(enumeration, server ? RESOURCEDISPLAYTYPE_SHARE : RESOURCEDISPLAYTYPE_SERVER, remote, comment))
            return FALSE;
    }
    return TRUE;
}

/* The computers of the workgroup: what network_places.py last wrote. */
static DWORD list_computers(struct enumeration *enumeration)
{
    HANDLE file = CreateFileW(COMPUTERS, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                              0, NULL);
    DWORD done = 0, error = 0;
    char *text;

    /* None announced themselves, or My Network Places' scan is off. */
    if (file == INVALID_HANDLE_VALUE) return 0;
    if ((text = HeapAlloc(GetProcessHeap(), 0, ANSWER_BYTES)))
    {
        if (!ReadFile(file, text, ANSWER_BYTES - 1, &done, NULL)) done = 0;
        text[done] = 0;
        if (!add_lines(enumeration, text, NULL)) error = WN_OUT_OF_MEMORY;
        HeapFree(GetProcessHeap(), 0, text);
    }
    else error = WN_OUT_OF_MEMORY;
    CloseHandle(file);
    return error;
}

static DWORD list_shares(struct enumeration *enumeration, const WCHAR *server)
{
    char *reply = HeapAlloc(GetProcessHeap(), 0, ANSWER_BYTES);
    DWORD error;

    if (!reply) return WN_OUT_OF_MEMORY;
    /* As a guest, or with a password the keyring has: asking for one is
     * NPAddConnection3's. */
    error = connect_to(server, NULL, NULL, NULL, FALSE, reply, ANSWER_BYTES);
    if (!error && !add_lines(enumeration, reply, server)) error = WN_OUT_OF_MEMORY;
    HeapFree(GetProcessHeap(), 0, reply);
    return error;
}

/* What is in CONTAINER: the network holds the workgroup, which holds the
 * computers, which hold their shares. */
static DWORD list_container(struct enumeration *enumeration, const WCHAR *container)
{
    WCHAR server[NAME_MAX_CHARS], share[NAME_MAX_CHARS];
    const WCHAR *rest;

    if (!container || !*container || !_wcsicmp(container, PROVIDER))
        return add_item(enumeration, RESOURCEDISPLAYTYPE_DOMAIN, WORKGROUP, NULL) ? 0 : WN_OUT_OF_MEMORY;
    if (!_wcsicmp(container, WORKGROUP)) return list_computers(enumeration);
    if (!split_path(container, server, share, &rest)) return WN_BAD_NETNAME;
    if (share[0]) return WN_NOT_CONTAINER;
    return list_shares(enumeration, server);
}

DWORD APIENTRY NPOpenEnum(DWORD scope, DWORD type, DWORD usage, NETRESOURCEW *resource, HANDLE *handle)
{
    struct enumeration *enumeration;
    DWORD error = 0;

    if (scope != RESOURCE_CONNECTED && scope != RESOURCE_GLOBALNET) return WN_NOT_SUPPORTED;
    /* Printers are not shared with this provider. */
    if (type != RESOURCETYPE_ANY && !(type & RESOURCETYPE_DISK)) return WN_NOT_SUPPORTED;
    if (!handle) return ERROR_INVALID_PARAMETER;
    if (!(enumeration = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*enumeration))))
        return WN_OUT_OF_MEMORY;
    enumeration->scope = scope;
    enumeration->next = 'A';
    if (scope == RESOURCE_GLOBALNET) error = list_container(enumeration, resource ? resource->lpRemoteName : NULL);
    /* A caller who wants only one kind: shares connect, the rest contain. */
    if (!error && usage && enumeration->count &&
        !(usage & (enumeration->items[0].display == RESOURCEDISPLAYTYPE_SHARE
                   ? RESOURCEUSAGE_CONNECTABLE : RESOURCEUSAGE_CONTAINER)))
        enumeration->given = enumeration->count;
    if (error)
    {
        free_enumeration(enumeration);
        return error;
    }
    *handle = enumeration;
    return WN_SUCCESS;
}

/* Puts STRING at the end of the free space, which ends at *END. */
static WCHAR *put_string(WCHAR **end, const WCHAR *string)
{
    *end -= wcslen(string) + 1;
    return wcscpy(*end, string);
}

/* The bytes a NETRESOURCE with these strings takes. */
static size_t resource_size(const WCHAR *local, const WCHAR *remote, const WCHAR *comment)
{
    size_t chars = wcslen(PROVIDER) + 1;

    if (local) chars += wcslen(local) + 1;
    if (remote) chars += wcslen(remote) + 1;
    if (comment) chars += wcslen(comment) + 1;
    return sizeof(NETRESOURCEW) + chars * sizeof(WCHAR);
}

/* Fills RESOURCE, with its strings before *END. */
static void put_resource(NETRESOURCEW *resource, WCHAR **end, DWORD scope, DWORD display, const WCHAR *local,
                         const WCHAR *remote, const WCHAR *comment)
{
    BOOL share = display == RESOURCEDISPLAYTYPE_SHARE;

    memset(resource, 0, sizeof(*resource));
    resource->dwScope = scope;
    resource->dwType = share ? RESOURCETYPE_DISK : RESOURCETYPE_ANY;
    resource->dwDisplayType = display;
    resource->dwUsage = share ? RESOURCEUSAGE_CONNECTABLE : RESOURCEUSAGE_CONTAINER;
    if (local) resource->lpLocalName = put_string(end, local);
    if (remote) resource->lpRemoteName = put_string(end, remote);
    if (comment) resource->lpComment = put_string(end, comment);
    resource->lpProvider = put_string(end, PROVIDER);
}

DWORD APIENTRY NPEnumResource(HANDLE handle, DWORD *count, void *buffer, DWORD *size)
{
    struct enumeration *enumeration = handle;
    NETRESOURCEW *next = buffer;
    WCHAR remote[REMOTE_MAX_CHARS] = {0}, local[] = L"A:", *end;
    DWORD wanted, found = 0, drives;
    size_t needed = 0, room;

    if (!enumeration || !count || !buffer || !size) return ERROR_INVALID_PARAMETER;
    wanted = *count;
    room = *size;
    end = (WCHAR *)((char *)buffer + (*size & ~1u));
    if (enumeration->scope == RESOURCE_CONNECTED)
    {
        drives = GetLogicalDrives();
        for (; found < wanted && enumeration->next <= 'Z'; enumeration->next++)
        {
            local[0] = enumeration->next;
            if (!(drives & (1u << (local[0] - 'A'))) || !drive_share(local[0], remote) || !reachable(local[0]))
                continue;
            needed = resource_size(local, remote, NULL);
            if (needed > room) break;
            room -= needed;
            put_resource(next++, &end, RESOURCE_CONNECTED, RESOURCEDISPLAYTYPE_SHARE, local, remote, NULL);
            found++;
        }
        if (!found && enumeration->next <= 'Z') needed = resource_size(local, remote, NULL);
        else needed = 0;
    }
    else
    {
        for (; found < wanted && enumeration->given < enumeration->count; enumeration->given++)
        {
            struct item *item = &enumeration->items[enumeration->given];

            needed = resource_size(NULL, item->remote, item->comment);
            if (needed > room) break;
            room -= needed;
            put_resource(next++, &end, RESOURCE_GLOBALNET, item->display, NULL, item->remote, item->comment);
            found++;
        }
        if (found || enumeration->given >= enumeration->count) needed = 0;
    }
    *count = found;
    if (found) return WN_SUCCESS;
    if (!needed) return WN_NO_MORE_ENTRIES;
    *size = needed;
    return WN_MORE_DATA;
}

DWORD APIENTRY NPCloseEnum(HANDLE handle)
{
    if (!handle) return WN_BAD_HANDLE;
    free_enumeration(handle);
    return WN_SUCCESS;
}

/* ---- What a name stands for --------------------------------------------- */

/* One resource into BUFFER, with REST copied behind it for *SYSTEM. */
static DWORD give_resource(void *buffer, DWORD *size, DWORD display, const WCHAR *remote, const WCHAR *rest,
                           WCHAR **system)
{
    size_t needed = resource_size(NULL, remote, NULL);
    WCHAR *end;

    if (rest) needed += (wcslen(rest) + 1) * sizeof(WCHAR);
    if (!buffer || *size < needed)
    {
        *size = needed;
        return WN_MORE_DATA;
    }
    end = (WCHAR *)((char *)buffer + (*size & ~1u));
    if (system) *system = rest ? put_string(&end, rest) : NULL;
    put_resource(buffer, &end, RESOURCE_GLOBALNET, display, NULL, remote, NULL);
    return WN_SUCCESS;
}

/* XP's shell asks it about a name typed or browsed to. Nothing is looked up on
 * the network: a computer that is not there shows when it is opened. */
DWORD APIENTRY NPGetResourceInformation(NETRESOURCEW *resource, void *buffer, DWORD *size, WCHAR **system)
{
    WCHAR server[NAME_MAX_CHARS], share[NAME_MAX_CHARS], remote[REMOTE_MAX_CHARS];
    const WCHAR *name, *rest;

    if (!resource || !size) return ERROR_INVALID_PARAMETER;
    if (!(name = resource->lpRemoteName)) return WN_BAD_NETNAME;
    if (!_wcsicmp(name, PROVIDER))
        return give_resource(buffer, size, RESOURCEDISPLAYTYPE_NETWORK, PROVIDER, NULL, system);
    if (!_wcsicmp(name, WORKGROUP))
        return give_resource(buffer, size, RESOURCEDISPLAYTYPE_DOMAIN, WORKGROUP, NULL, system);
    if (!split_path(name, server, share, &rest)) return WN_BAD_NETNAME;
    if (share[0]) swprintf(remote, REMOTE_MAX_CHARS, L"\\\\%ls\\%ls", server, share);
    else swprintf(remote, REMOTE_MAX_CHARS, L"\\\\%ls", server);
    return give_resource(buffer, size, share[0] ? RESOURCEDISPLAYTYPE_SHARE : RESOURCEDISPLAYTYPE_SERVER,
                         remote, rest, system);
}

DWORD APIENTRY NPGetResourceParent(NETRESOURCEW *resource, void *buffer, DWORD *size)
{
    WCHAR server[NAME_MAX_CHARS], share[NAME_MAX_CHARS], remote[REMOTE_MAX_CHARS];
    const WCHAR *name, *rest;

    if (!resource || !size) return ERROR_INVALID_PARAMETER;
    if (!(name = resource->lpRemoteName)) return WN_BAD_NETNAME;
    if (!_wcsicmp(name, WORKGROUP))
        return give_resource(buffer, size, RESOURCEDISPLAYTYPE_NETWORK, PROVIDER, NULL, NULL);
    if (!split_path(name, server, share, &rest)) return WN_BAD_NETNAME;
    if (!share[0]) return give_resource(buffer, size, RESOURCEDISPLAYTYPE_DOMAIN, WORKGROUP, NULL, NULL);
    swprintf(remote, REMOTE_MAX_CHARS, L"\\\\%ls", server);
    return give_resource(buffer, size, RESOURCEDISPLAYTYPE_SERVER, remote, NULL, NULL);
}

/* A name for a list: in the list of what holds it, the last part of the path. */
DWORD APIENTRY NPFormatNetworkName(WCHAR *remote, WCHAR *formatted, DWORD *length, DWORD flags,
                                   DWORD chars_per_line)
{
    const WCHAR *name = remote, *slash;
    DWORD needed;

    (void)chars_per_line;
    if (!remote || !length) return ERROR_INVALID_PARAMETER;
    if ((flags & WNFMT_INENUM) && (slash = wcsrchr(remote, '\\')) && slash[1]) name = slash + 1;
    needed = wcslen(name) + 1;
    if (!formatted || *length < needed)
    {
        *length = needed;
        return WN_MORE_DATA;
    }
    wcscpy(formatted, name);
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
