/* Browsing the network, as XP's shell does it: the workgroup, its computers,
 * a computer's shares, what a \\server\share name stands for, and connections
 * without a drive letter. Needs the XP session with win4wine's network
 * provider (xp-explorer/helpers/linuxnp.c, Wine patch mpr-network-browsing) and a Samba
 * server with the shares and the password the checks below expect (LunaticOS's
 * test container had one):
 *
 *   netbrowse-test.exe [SERVER]          SERVER is "laptop" by default
 *
 * Run it with the session's D-Bus (DBUS_SESSION_BUS_ADDRESS), with no saved
 * password for the server (secret-tool clear protocol smb), no drive on its
 * shares and no folder window on them.
 *
 * The computers of the workgroup are those session/network-shortcuts.c lists; the
 * check writes its own list in place of that file and puts the old one back.
 * Prints PASS or FAIL for each check; the exit code is the number of failures.
 * Not for a real XP: the shares and the password are the test server's. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <winnetwk.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define PROVIDER L"Microsoft Windows Network"
#define COMPUTERS_DIR L"C:\\xp\\network-places"
#define COMPUTERS COMPUTERS_DIR L"\\computers.txt"
#define BACKUP COMPUTERS_DIR L"\\computers.netbrowse"

typedef DWORD (WINAPI *provider_type)(const WCHAR *, DWORD *);
typedef DWORD (WINAPI *format_name)(const WCHAR *, const WCHAR *, WCHAR *, DWORD *, DWORD, DWORD);

static int failures;
static char server[64] = "laptop";

static void check(int ok, const char *what, DWORD value)
{
    printf("%s %s (%lu)\n", ok ? "PASS" : "FAIL", what, value);
    if (!ok) failures++;
}

/* What an enumeration found of NAME: the resource with that remote name, in any
 * case of letters. Returns the enumeration's error; *FOUND is FALSE without it. */
struct found
{
    BOOL found, hidden;  /* a name ending in "$" was listed */
    DWORD display, usage, type;
    WCHAR comment[256];
};

static DWORD enumerate(const NETRESOURCEW *container, const WCHAR *name, DWORD buffer_size, struct found *found)
{
    NETRESOURCEW resource;
    static char buffer[16384];
    DWORD error, count, size, i;
    HANDLE list;

    memset(found, 0, sizeof(*found));
    if (container) resource = *container;
    error = WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, 0, container ? &resource : NULL, &list);
    if (error) return error;
    for (;;)
    {
        NETRESOURCEW *item = (NETRESOURCEW *)buffer;

        count = -1;
        size = buffer_size;
        if ((error = WNetEnumResourceW(list, &count, buffer, &size)) || !count) break;
        for (i = 0; i < count; i++)
        {
            const WCHAR *remote = item[i].lpRemoteName;

            if (!remote) continue;
            if (wcslen(remote) && remote[wcslen(remote) - 1] == '$') found->hidden = TRUE;
            if (_wcsicmp(remote, name)) continue;
            found->found = TRUE;
            found->display = item[i].dwDisplayType;
            found->usage = item[i].dwUsage;
            found->type = item[i].dwType;
            if (item[i].lpComment) wcsncpy(found->comment, item[i].lpComment, 255);
        }
    }
    WNetCloseEnum(list);
    return error == WN_NO_MORE_ENTRIES ? 0 : error;
}

static NETRESOURCEW container_of(const WCHAR *remote, DWORD display)
{
    NETRESOURCEW resource = {.dwScope = RESOURCE_GLOBALNET, .dwDisplayType = display,
                             .dwUsage = RESOURCEUSAGE_CONTAINER, .lpRemoteName = (WCHAR *)remote,
                             .lpProvider = (WCHAR *)PROVIDER};
    return resource;
}

/* WNetGetResourceParent of REMOTE; its name into PARENT. */
static DWORD parent_of(const WCHAR *remote, WCHAR *parent, DWORD *display)
{
    NETRESOURCEW resource = container_of(remote, 0);
    char buffer[2048];
    DWORD size = sizeof(buffer);
    DWORD error = WNetGetResourceParentW(&resource, buffer, &size);

    parent[0] = 0;
    if (!error)
    {
        wcsncpy(parent, ((NETRESOURCEW *)buffer)->lpRemoteName, MAX_PATH - 1);
        *display = ((NETRESOURCEW *)buffer)->dwDisplayType;
    }
    return error;
}

static DWORD connect_path(const WCHAR *remote, const WCHAR *user, const WCHAR *password)
{
    NETRESOURCEW resource = {.dwType = RESOURCETYPE_ANY, .lpRemoteName = (WCHAR *)remote};

    return WNetUseConnectionW(NULL, &resource, password, user, 0, NULL, NULL, NULL);
}

static BOOL exists(const WCHAR *file)
{
    return GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES;
}

static void write_computers(void)
{
    char text[256];
    DWORD done;
    HANDLE file;

    CreateDirectoryW(COMPUTERS_DIR, NULL);
    MoveFileExW(COMPUTERS, BACKUP, MOVEFILE_REPLACE_EXISTING);
    file = CreateFileW(COMPUTERS, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    sprintf(text, "%s\tThe test's computer\nbad\\name\tnever listed\nsecond\t\n", server);
    WriteFile(file, text, strlen(text), &done, NULL);
    CloseHandle(file);
}

int main(int argc, char **argv)
{
    HMODULE mpr = LoadLibraryW(L"mpr.dll");
    /* Missing from MinGW's libraries, or from its headers. */
    provider_type type_of = (provider_type)(void *)GetProcAddress(mpr, "WNetGetProviderTypeW");
    format_name format = (format_name)(void *)GetProcAddress(mpr, "WNetFormatNetworkNameW");
    WCHAR computer[MAX_PATH], public[MAX_PATH], visitor[MAX_PATH], deeper[MAX_PATH], file[MAX_PATH];
    WCHAR name[MAX_PATH], parent[MAX_PATH], *rest = NULL;
    NETRESOURCEW resource;
    struct found found;
    char buffer[2048];
    DWORD r, size, display = 0, type = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1) snprintf(server, sizeof(server), "%s", argv[1]);
    swprintf(computer, MAX_PATH, L"\\\\%hs", server);
    swprintf(public, MAX_PATH, L"%ls\\Public", computer);
    swprintf(visitor, MAX_PATH, L"%ls\\Visitor", computer);
    swprintf(deeper, MAX_PATH, L"%ls\\Many Pictures", public);

    write_computers();

    r = enumerate(NULL, PROVIDER, 16384, &found);
    check(!r && found.found && found.display == RESOURCEDISPLAYTYPE_NETWORK, "the network is listed", r);
    resource = container_of(PROVIDER, RESOURCEDISPLAYTYPE_NETWORK);
    r = enumerate(&resource, L"Workgroup", 16384, &found);
    check(!r && found.found && found.display == RESOURCEDISPLAYTYPE_DOMAIN, "it holds the workgroup", r);
    resource = container_of(L"Workgroup", RESOURCEDISPLAYTYPE_DOMAIN);
    r = enumerate(&resource, computer, 16384, &found);
    check(!r && found.found && found.display == RESOURCEDISPLAYTYPE_SERVER &&
          found.usage == RESOURCEUSAGE_CONTAINER, "which holds the computer", r);
    check(!wcscmp(found.comment, L"The test's computer"), "with its comment", 0);
    r = enumerate(&resource, L"\\\\second", 200, &found);
    check(!r && found.found, "one computer at a time, in a small buffer", r);
    r = enumerate(&resource, L"\\\\bad\\name", 16384, &found);
    check(!r && !found.found, "a name that cannot be one is left out", r);

    resource = container_of(computer, RESOURCEDISPLAYTYPE_SERVER);
    r = enumerate(&resource, public, 16384, &found);
    check(!r && found.found && found.display == RESOURCEDISPLAYTYPE_SHARE && found.type == RESOURCETYPE_DISK &&
          found.usage == RESOURCEUSAGE_CONNECTABLE, "the computer's shares", r);
    check(!wcscmp(found.comment, L"Open to everyone") && !found.hidden, "comments, no hidden shares", 0);
    r = enumerate(&resource, visitor, 16384, &found);
    check(!r && found.found, "also one that wants a password", r);
    resource = container_of(public, RESOURCEDISPLAYTYPE_SHARE);
    r = enumerate(&resource, public, 16384, &found);
    check(r != 0, "a share holds no resources", r);
    resource = container_of(L"\\\\netbrowse-nowhere", RESOURCEDISPLAYTYPE_SERVER);
    r = enumerate(&resource, public, 16384, &found);
    check(r == ERROR_BAD_NETPATH, "a computer that is not there", r);

    memset(&resource, 0, sizeof(resource));
    resource.lpRemoteName = deeper;
    size = sizeof(buffer);
    r = WNetGetResourceInformationW(&resource, buffer, &size, &rest);
    check(!r && !_wcsicmp(((NETRESOURCEW *)buffer)->lpRemoteName, public) &&
          ((NETRESOURCEW *)buffer)->dwDisplayType == RESOURCEDISPLAYTYPE_SHARE &&
          !wcscmp(((NETRESOURCEW *)buffer)->lpProvider, PROVIDER), "what a path stands for: its share", r);
    check(rest && !wcscmp(rest, L"\\Many Pictures"), "and the rest of the path", 0);
    resource.lpRemoteName = computer;
    size = sizeof(buffer);
    r = WNetGetResourceInformationW(&resource, buffer, &size, &rest);
    check(!r && ((NETRESOURCEW *)buffer)->dwDisplayType == RESOURCEDISPLAYTYPE_SERVER && !rest,
          "a computer's name", r);
    size = sizeof(NETRESOURCEW);
    r = WNetGetResourceInformationW(&resource, buffer, &size, &rest);
    check(r == WN_MORE_DATA && size > sizeof(NETRESOURCEW), "a small buffer", r);

    r = parent_of(public, parent, &display);
    check(!r && !_wcsicmp(parent, computer) && display == RESOURCEDISPLAYTYPE_SERVER, "a share's computer", r);
    r = parent_of(computer, parent, &display);
    check(!r && !wcscmp(parent, L"Workgroup") && display == RESOURCEDISPLAYTYPE_DOMAIN, "its workgroup", r);
    r = parent_of(L"Workgroup", parent, &display);
    check(!r && !wcscmp(parent, PROVIDER) && display == RESOURCEDISPLAYTYPE_NETWORK, "its network", r);

    r = type_of ? type_of(PROVIDER, &type) : ERROR_PROC_NOT_FOUND;
    check(!r && type == WNNC_NET_LANMAN, "the provider's type", r);
    r = type_of ? type_of(L"No Such Network", &type) : ERROR_PROC_NOT_FOUND;
    check(r == ERROR_BAD_PROVIDER, "an unknown provider", r);
    size = MAX_PATH;
    r = format ? format(PROVIDER, public, name, &size, WNFMT_ABBREVIATED | WNFMT_INENUM, 12)
               : ERROR_PROC_NOT_FOUND;
    check(!r && !wcscmp(name, L"Public"), "a share's name in its computer's list", r);

    swprintf(file, MAX_PATH, L"%ls\\Welcome.txt", public);
    r = connect_path(public, NULL, NULL);
    check(r == NO_ERROR, "connect a share without a drive letter", r);
    check(exists(file), "its file by the UNC path", GetLastError());
    r = connect_path(public, NULL, NULL);
    check(r == NO_ERROR, "connect it again", r);
    r = WNetCancelConnection2W(public, 0, FALSE);
    check(r == NO_ERROR, "disconnect it", r);
    check(!exists(file), "the file is gone", 0);

    r = connect_path(visitor, NULL, NULL);
    check(r == ERROR_LOGON_FAILURE || r == ERROR_ACCESS_DENIED, "a share that wants a password", r);
    r = connect_path(computer, L"visitor", L"Visitor ^1");
    check(r == NO_ERROR, "log on to the computer", r);
    r = connect_path(visitor, L"visitor", L"Visitor ^1");
    check(r == NO_ERROR, "then to the share", r);
    swprintf(file, MAX_PATH, L"%ls\\Secret.txt", visitor);
    check(exists(file), "the visitor's file", GetLastError());
    r = WNetCancelConnection2W(visitor, 0, FALSE);
    check(r == NO_ERROR, "disconnect it too", r);

    DeleteFileW(COMPUTERS);
    MoveFileExW(BACKUP, COMPUTERS, MOVEFILE_REPLACE_EXISTING);
    printf("%d failures\n", failures);
    return failures;
}
