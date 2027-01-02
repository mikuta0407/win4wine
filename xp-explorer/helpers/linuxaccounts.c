/* win4wine's account provider: XP's User Accounts over the Linux users.
 *
 * XP's User Accounts (netplwiz.dll) lists, adds, removes and changes the
 * computer's accounts with netapi32's NetUser*, NetLocalGroup* and
 * NetUserGetLocalGroups, and names their SIDs with advapi32's LookupAccount*.
 * Wine's netapi32 passes those calls for the local computer to this DLL
 * (patch netapi32-local-accounts), named by the value AccountProvider of HKLM\Software\win4wine,
 * and advapi32 asks it for names of accounts (patch advapi32-local-account-names).
 *
 * An account is a Linux user with a uid from 1000 to 59999 and a login shell,
 * or nologin's, as those of earlier versions have: for sharing only
 * (session/account-root.c's rule). Its SID is S-1-5-21-0-0-0-UID, Wine's
 * computer SID with the uid; the session's user is always -1000, as Wine's
 * token says, and a Linux user with uid 1000 who is not the session's is left
 * out. Administrators are the members of sudo (wheel where there is no sudo,
 * as on Arch and Fedora; "sudo" in the requests names it), and Power Users every
 * other account, whether or not it is in the group users (Fedora's and Arch's
 * users are not); Users lists nobody (XP's "Standard user" is Power Users).
 * In Windows 7's shell (WIN4WINE_SHELL=win7) every account is in Users, as on
 * Windows, and Power Users lists nobody: its "Standard user" is anyone not in
 * sudo, and adding to or removing from Users or Power Users changes nothing
 * (its User Accounts adds to Users, then removes from Power Users).
 * Guests and Backup Operators have no Linux group, and refuse changes.
 *
 * Reading parses /etc/passwd and /etc/group (Z:) on each call, as they are
 * small. Changes are made by "account" beside this DLL (session/account.c), which runs
 * session/account-root.c through pkexec (session/account-setup.c), so that
 * no password goes on a command line. pkexec may first ask for an
 * administrator's password (the session's permission prompt), so a change gets
 * longer than other helpers.
 *
 * Public Win32 APIs, and Wine's path functions. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <lm.h>
#include <string.h>
#include "linuxhelper.h"

#define PASSWD_FILE L"Z:\\etc\\passwd"
#define GROUP_FILE L"Z:\\etc\\group"
#define FILE_BYTES 262144
#define LINE_CHARS 1024

/* Linux's and LAN Manager's limits of a name and a full name, and ours. */
#define LOGIN_CHARS 33
#define NAME_CHARS 33
#define FULL_CHARS 257
#define MAX_ACCOUNTS 256

#define FIRST_UID 1000
#define LAST_UID 59999
#define SESSION_RID 1000
/* The shell of an account for sharing only, which cannot log on. */
#define SHARING_SHELL "/usr/sbin/nologin"
/* S-1-5-21-0-0-0-RID, the length of which is 28. */
#define SID_BYTES 32
/* What a user or member structure takes beyond its own, at most. */
#define EXTRA_BYTES (2 * (NAME_CHARS + FULL_CHARS + 4 * NAME_CHARS + 8) + SID_BYTES + 16)

#define ALIAS_USERS L"users"
#define ALIAS_SUDO L"sudo"
#define USER_RID_USERS 513

struct account
{
    char login[LOGIN_CHARS];
    WCHAR name[NAME_CHARS];
    WCHAR full[FULL_CHARS];
    unsigned long uid, gid;
    BOOL session, admin, standard;
};

/* A group of XP's, with the Linux group that holds its accounts (none where
 * they have no Linux group). */
struct group_info
{
    const WCHAR *name;
    const WCHAR *comment;
    const WCHAR *linux_group;
};

static const struct group_info groups[] =
{
    {L"Administrators", L"Administrators have complete and unrestricted access to the computer/domain", ALIAS_SUDO},
    {L"Power Users", L"Power Users possess most administrative powers with some restrictions. Thus, Power Users can "
                     L"run legacy applications in addition to certified applications", ALIAS_USERS},
    {L"Users", L"Users are prevented from making accidental or intentional system-wide changes. Thus, Users can run "
               L"certified applications, but not most legacy applications", ALIAS_USERS},
    {L"Guests", L"Guests have the same access as members of the Users group by default, except for the Guest account "
                L"which is further restricted", NULL},
    {L"Backup Operators", L"Backup Operators can override security restrictions for the sole purpose of backing up or "
                          L"restoring files", NULL},
};
#define GROUPS (sizeof(groups) / sizeof(groups[0]))
#define GROUP_ADMINISTRATORS 0
#define GROUP_POWER_USERS 1
#define GROUP_USERS 2

/* Whether this is Windows 7's shell (see the top). */
static BOOL win7(void)
{
    WCHAR shell[8];
    DWORD size = GetEnvironmentVariableW(L"WIN4WINE_SHELL", shell, (DWORD)(sizeof(shell) / sizeof(shell[0])));
    return size && size < (DWORD)(sizeof(shell) / sizeof(shell[0])) && !wcscmp(shell, L"win7");
}

/* The Windows form of an SID S-1-5-21-0-0-0-RID. */
struct rid_sid
{
    BYTE revision, count;
    BYTE authority[6];
    DWORD sub[5];
};

static HINSTANCE module;

/* More than the helper's own limit (TIMEOUT): the time the prompt may wait for
 * its turn and for the password. The window that waits does not answer, which
 * the faded screen behind the prompt hides. */
#define ACCOUNT_MS 420000

static DWORD run_account(struct request *request)
{
    return run_helper_for(module, L"account", request, NULL, 0, ACCOUNT_MS);
}

/* ---- Reading the files -------------------------------------------------- */

/* The text of the file PATH, in a heap block to be freed with HeapFree; NULL
 * if it cannot be read. */
static char *read_file(const WCHAR *path)
{
    char *text = HeapAlloc(GetProcessHeap(), 0, FILE_BYTES + 1);
    DWORD done = 0, got;
    HANDLE file;

    if (!text) return NULL;
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
    {
        HeapFree(GetProcessHeap(), 0, text);
        return NULL;
    }
    while (done < FILE_BYTES && ReadFile(file, text + done, FILE_BYTES - done, &got, NULL) && got)
        done += got;
    CloseHandle(file);
    text[done] = 0;
    return text;
}

/* The next line of TEXT from *position, copied into LINE without its end of
 * line; FALSE at the end. */
static BOOL next_line(const char **position, char line[LINE_CHARS])
{
    size_t length = 0;

    if (!**position) return FALSE;
    while (**position && **position != '\n')
    {
        if (length < LINE_CHARS - 1) line[length++] = **position;
        (*position)++;
    }
    line[length] = 0;
    if (**position == '\n') (*position)++;
    return TRUE;
}

/* Splits LINE at its colons into FIELDS (up to MAX): how many there are. */
static int split(char *line, char *fields[], int max)
{
    int count = 0;

    fields[count++] = line;
    for (; *line && count < max; line++)
        if (*line == ':')
        {
            *line = 0;
            fields[count++] = line + 1;
        }
    return count;
}

/* Whether the comma-separated list MEMBERS names LOGIN. */
static BOOL listed(const char *members, const char *login)
{
    size_t length = strlen(login);

    while (members && *members)
    {
        const char *end = strchr(members, ',');
        size_t size = end ? (size_t)(end - members) : strlen(members);

        if (size == length && !strncmp(members, login, size)) return TRUE;
        if (!end) break;
        members = end + 1;
    }
    return FALSE;
}

/* The group NAME of /etc/group's TEXT: its gid and its comma-separated
 * members (none: an empty string). */
static BOOL group_line(const char *text, const char *name, unsigned long *gid, char members[LINE_CHARS])
{
    const char *position = text;
    char line[LINE_CHARS], *fields[4];

    *gid = 0;
    members[0] = 0;
    while (next_line(&position, line))
    {
        if (split(line, fields, 4) < 4 || strcmp(fields[0], name)) continue;
        *gid = strtoul(fields[2], NULL, 10);
        strcpy(members, fields[3]);
        return TRUE;
    }
    return FALSE;
}

static BOOL ends_with(const char *text, const char *end)
{
    size_t length = strlen(text), size = strlen(end);

    return length >= size && !strcmp(text + length - size, end);
}

static BOOL utf16(const char *text, WCHAR *out, size_t chars)
{
    return MultiByteToWideChar(CP_UTF8, 0, text, -1, out, (int)chars) > 0;
}

static void computer_name(WCHAR name[MAX_COMPUTERNAME_LENGTH + 1])
{
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;

    if (!GetComputerNameW(name, &size)) name[0] = 0;
}

/* The accounts, in a heap block to be freed with HeapFree; the count in
 * *count. NULL when the files cannot be read. */
static struct account *load_accounts(DWORD *count)
{
    char *passwd = read_file(PASSWD_FILE), *group = read_file(GROUP_FILE);
    struct account *accounts = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, MAX_ACCOUNTS * sizeof(*accounts));
    const char *position;
    char sudo_members[LINE_CHARS];
    unsigned long sudo_gid;
    WCHAR user[256];
    char session[LOGIN_CHARS] = "", line[LINE_CHARS];
    DWORD size = sizeof(user) / sizeof(user[0]);

    *count = 0;
    if (!passwd || !group || !accounts)
    {
        HeapFree(GetProcessHeap(), 0, passwd);
        HeapFree(GetProcessHeap(), 0, group);
        HeapFree(GetProcessHeap(), 0, accounts);
        return NULL;
    }
    /* The administrators' group: sudo, or wheel where there is none (Arch, Fedora). */
    if (!group_line(group, "sudo", &sudo_gid, sudo_members))
        group_line(group, "wheel", &sudo_gid, sudo_members);
    if (GetUserNameW(user, &size)) WideCharToMultiByte(CP_UTF8, 0, user, -1, session, sizeof(session), NULL, NULL);

    position = passwd;
    while (next_line(&position, line) && *count < MAX_ACCOUNTS)
    {
        char *fields[7];
        struct account *account = &accounts[*count];
        unsigned long uid, gid;
        char *gecos;

        if (split(line, fields, 7) < 7) continue;
        uid = strtoul(fields[2], NULL, 10);
        gid = strtoul(fields[3], NULL, 10);
        if (uid < FIRST_UID || uid > LAST_UID || !fields[6][0] || strlen(fields[0]) >= LOGIN_CHARS ||
            (strcmp(fields[6], SHARING_SHELL) &&
             (ends_with(fields[6], "nologin") || ends_with(fields[6], "false"))))
            continue;
        account->session = !strcmp(fields[0], session);
        /* Wine's token says the session's user is -1000: another uid 1000 is left out. */
        if (uid == FIRST_UID && !account->session) continue;
        strcpy(account->login, fields[0]);
        if (!utf16(fields[0], account->name, NAME_CHARS)) continue;
        gecos = fields[4];
        if (strchr(gecos, ',')) *strchr(gecos, ',') = 0;
        if (!utf16(gecos, account->full, FULL_CHARS)) account->full[0] = 0;
        account->uid = uid;
        account->gid = gid;
        account->admin = listed(sudo_members, account->login) || (sudo_gid && gid == sudo_gid);
        account->standard = !account->admin;
        (*count)++;
    }
    HeapFree(GetProcessHeap(), 0, passwd);
    HeapFree(GetProcessHeap(), 0, group);
    return accounts;
}

/* The RID that an account's SID has: the session's user's is always 1000. */
static DWORD rid_of(const struct account *account)
{
    return account->session ? SESSION_RID : (DWORD)account->uid;
}

/* The account whose RID is RID, or NULL. */
static const struct account *by_rid(const struct account *accounts, DWORD count, DWORD rid)
{
    DWORD i;

    for (i = 0; i < count; i++)
        if (rid_of(&accounts[i]) == rid) return &accounts[i];
    return NULL;
}

/* The account named NAME, which may be COMPUTER\name, or NULL. */
static const struct account *by_name(const struct account *accounts, DWORD count, const WCHAR *name)
{
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD i;
    size_t length;

    computer_name(computer);
    length = wcslen(computer);
    if (length && !_wcsnicmp(name, computer, length) && name[length] == '\\') name += length + 1;
    for (i = 0; i < count; i++)
        if (!_wcsicmp(accounts[i].name, name)) return &accounts[i];
    return NULL;
}

/* The RID of the SID S-1-5-21-0-0-0-RID, or FALSE for any other SID. */
static BOOL rid_from_sid(PSID sid, DWORD *rid)
{
    SID_IDENTIFIER_AUTHORITY *authority;
    static const BYTE nt[6] = {0, 0, 0, 0, 0, 5};
    DWORD *sub;

    if (!sid || !IsValidSid(sid) || *GetSidSubAuthorityCount(sid) != 5) return FALSE;
    authority = GetSidIdentifierAuthority(sid);
    if (memcmp(authority->Value, nt, sizeof(nt))) return FALSE;
    sub = GetSidSubAuthority(sid, 0);
    if (sub[0] != 21 || sub[1] || sub[2] || sub[3]) return FALSE;
    *rid = GetSidSubAuthority(sid, 4)[0];
    return TRUE;
}

/* S-1-5-21-0-0-0-RID into OUT, of SID_BYTES; its length. */
static DWORD sid_of(DWORD rid, BYTE *out)
{
    struct rid_sid sid = {1, 5, {0, 0, 0, 0, 0, 5}, {21, 0, 0, 0, 0}};

    sid.sub[4] = rid;
    memcpy(out, &sid, sizeof(sid));
    return sizeof(sid);
}

/* Aligns a pointer for a structure. */
static BYTE *align4(BYTE *p)
{
    return (BYTE *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);
}

/* Copies STRING after *end, which moves past it. */
static WCHAR *put(BYTE **end, const WCHAR *string)
{
    WCHAR *copy = (WCHAR *)*end;

    if (!string) string = L"";
    wcscpy(copy, string);
    *end += (wcslen(string) + 1) * sizeof(WCHAR);
    return copy;
}

/* The SID of RID after *end, which moves past it. */
static PSID put_sid(BYTE **end, DWORD rid)
{
    BYTE *sid;

    *end = align4(*end);
    sid = *end;
    *end += sid_of(rid, sid);
    return sid;
}

/* ---- Users -------------------------------------------------------------- */

static size_t user_size(DWORD level)
{
    switch (level)
    {
    case 0: return sizeof(USER_INFO_0);
    case 1: return sizeof(USER_INFO_1);
    case 2: return sizeof(USER_INFO_2);
    case 3: return sizeof(USER_INFO_3);
    case 10: return sizeof(USER_INFO_10);
    case 11: return sizeof(USER_INFO_11);
    case 20: return sizeof(USER_INFO_20);
    case 23: return sizeof(USER_INFO_23);
    case 1008: return sizeof(USER_INFO_1008);
    default: return 0;
    }
}

static DWORD user_flags(void)
{
    return UF_SCRIPT | UF_NORMAL_ACCOUNT | UF_DONT_EXPIRE_PASSWD;
}

/* ACCOUNT as a structure of LEVEL at SLOT, with what it points to at *end. */
static void fill_user(DWORD level, const struct account *account, void *slot, BYTE **end)
{
    USER_INFO_3 *info = slot;  /* levels 1 to 3 begin alike */
    DWORD priv = account->admin ? USER_PRIV_ADMIN : USER_PRIV_USER;

    switch (level)
    {
    case 0:
        ((USER_INFO_0 *)slot)->usri0_name = put(end, account->name);
        return;
    case 1008:
        ((USER_INFO_1008 *)slot)->usri1008_flags = user_flags();
        return;
    case 10:
    {
        USER_INFO_10 *u = slot;
        u->usri10_name = put(end, account->name);
        u->usri10_comment = put(end, L"");
        u->usri10_usr_comment = put(end, L"");
        u->usri10_full_name = put(end, account->full);
        return;
    }
    case 20:
    {
        USER_INFO_20 *u = slot;
        u->usri20_name = put(end, account->name);
        u->usri20_full_name = put(end, account->full);
        u->usri20_comment = put(end, L"");
        u->usri20_flags = user_flags();
        u->usri20_user_id = rid_of(account);
        return;
    }
    case 23:
    {
        USER_INFO_23 *u = slot;
        u->usri23_name = put(end, account->name);
        u->usri23_full_name = put(end, account->full);
        u->usri23_flags = user_flags();
        u->usri23_user_sid = put_sid(end, rid_of(account));
        return;
    }
    case 11:
    {
        USER_INFO_11 *u = slot;
        u->usri11_name = put(end, account->name);
        u->usri11_comment = put(end, L"");
        u->usri11_usr_comment = put(end, L"");
        u->usri11_full_name = put(end, account->full);
        u->usri11_priv = priv;
        u->usri11_auth_flags = 0;
        u->usri11_password_age = 0;
        u->usri11_home_dir = put(end, L"");
        u->usri11_parms = put(end, L"");
        u->usri11_last_logon = 0;
        u->usri11_last_logoff = 0;
        u->usri11_bad_pw_count = 0;
        u->usri11_num_logons = 0;
        u->usri11_logon_server = put(end, L"\\\\*");
        u->usri11_country_code = 0;
        u->usri11_workstations = put(end, L"");
        u->usri11_max_storage = USER_MAXSTORAGE_UNLIMITED;
        u->usri11_units_per_week = 0;
        u->usri11_logon_hours = NULL;
        u->usri11_code_page = 0;
        return;
    }
    default:
        break;
    }
    /* Levels 1 to 3: the password is never given back. */
    info->usri3_name = put(end, account->name);
    info->usri3_password = NULL;
    info->usri3_password_age = 0;
    info->usri3_priv = priv;
    info->usri3_home_dir = put(end, L"");
    info->usri3_comment = put(end, L"");
    info->usri3_flags = user_flags();
    info->usri3_script_path = put(end, L"");
    if (level == 1) return;
    info->usri3_auth_flags = 0;
    info->usri3_full_name = put(end, account->full);
    info->usri3_usr_comment = put(end, L"");
    info->usri3_parms = put(end, L"");
    info->usri3_workstations = put(end, L"");
    info->usri3_last_logon = 0;
    info->usri3_last_logoff = 0;
    info->usri3_acct_expires = TIMEQ_FOREVER;
    info->usri3_max_storage = USER_MAXSTORAGE_UNLIMITED;
    info->usri3_units_per_week = 0;
    info->usri3_logon_hours = NULL;
    info->usri3_bad_pw_count = 0;
    info->usri3_num_logons = 0;
    info->usri3_logon_server = put(end, L"\\\\*");
    info->usri3_country_code = 0;
    info->usri3_code_page = 0;
    if (level == 2) return;
    info->usri3_user_id = rid_of(account);
    info->usri3_primary_group_id = USER_RID_USERS;
    info->usri3_profile = put(end, L"");
    info->usri3_home_dir_drive = put(end, L"");
    info->usri3_password_expired = 0;
}

/* Loads the accounts, or answers why not. */
static NET_API_STATUS accounts_of(struct account **accounts, DWORD *count)
{
    *accounts = load_accounts(count);
    return *accounts ? NERR_Success : ERROR_NOT_ENOUGH_MEMORY;
}

static NET_API_STATUS find_account(const WCHAR *name, struct account *found)
{
    struct account *accounts;
    DWORD count;
    NET_API_STATUS ret;
    const struct account *account;

    if (!name) return ERROR_INVALID_PARAMETER;
    if ((ret = accounts_of(&accounts, &count))) return ret;
    account = by_name(accounts, count, name);
    if (account) *found = *account;
    HeapFree(GetProcessHeap(), 0, accounts);
    return account ? NERR_Success : NERR_UserNotFound;
}

NET_API_STATUS WINAPI AccountProviderUserEnum(DWORD level, DWORD filter, BYTE **buffer, DWORD preferred,
                                              DWORD *entries, DWORD *total, DWORD *resume)
{
    struct account *accounts;
    NET_API_STATUS ret;
    size_t size = user_size(level);
    DWORD count, i;
    BYTE *end;

    (void)filter;
    (void)preferred;
    if (!buffer || !entries || !total) return ERROR_INVALID_PARAMETER;
    if (level != 0 && level != 1 && level != 10 && level != 20) return ERROR_INVALID_LEVEL;
    if ((ret = accounts_of(&accounts, &count))) return ret;
    if (!(ret = NetApiBufferAllocate(count * (size + EXTRA_BYTES) + 1, (void **)buffer)))
    {
        memset(*buffer, 0, count * size);
        end = *buffer + count * size;
        for (i = 0; i < count; i++) fill_user(level, &accounts[i], *buffer + i * size, &end);
        *entries = *total = count;
        if (resume) *resume = 0;
    }
    HeapFree(GetProcessHeap(), 0, accounts);
    return ret;
}

NET_API_STATUS WINAPI AccountProviderUserGetInfo(const WCHAR *name, DWORD level, BYTE **buffer)
{
    struct account account;
    size_t size = user_size(level);
    NET_API_STATUS ret;
    BYTE *end;

    if (!buffer) return ERROR_INVALID_PARAMETER;
    if (!size) return ERROR_INVALID_LEVEL;
    if ((ret = find_account(name, &account))) return ret;
    if ((ret = NetApiBufferAllocate(size + EXTRA_BYTES, (void **)buffer))) return ret;
    memset(*buffer, 0, size);
    end = *buffer + size;
    fill_user(level, &account, *buffer, &end);
    return NERR_Success;
}

/* Notes whether ACCOUNT has a password, for useraccounts.c: only root can read
 * that from Linux. */
static void note_password(const struct account *account, BOOL has_password)
{
    WCHAR path[64];

    swprintf(path, (sizeof(path) / sizeof(path[0])), L"Software\\win4wine\\SAM\\%lu", rid_of(account));
    if (has_password) RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, path, L"NoPassword");
    else RegSetKeyValueW(HKEY_LOCAL_MACHINE, path, L"NoPassword", REG_SZ, L"1", 2 * sizeof(WCHAR));
}

/* The name and the password of USER_INFO_1 and of the levels after it; the
 * full name is at level 2 and up. */
NET_API_STATUS WINAPI AccountProviderUserAdd(DWORD level, BYTE *buffer, DWORD *parm_err)
{
    USER_INFO_2 *info = (USER_INFO_2 *)buffer;
    struct request request = {0};
    struct account account;
    NET_API_STATUS ret;

    if (parm_err) *parm_err = 0;
    if (level < 1 || level > 4) return ERROR_INVALID_LEVEL;
    if (!info || !info->usri2_name || !info->usri2_name[0]) return ERROR_INVALID_PARAMETER;
    request.length = sprintf(request.text, "op=add\n");
    add_line(&request, "name", info->usri2_name);
    add_line(&request, "fullname", level >= 2 ? info->usri2_full_name : L"");
    add_line(&request, "password", info->usri2_password);
    if ((ret = run_account(&request))) return ret;
    if (!find_account(info->usri2_name, &account))
        note_password(&account, info->usri2_password && info->usri2_password[0]);
    return NERR_Success;
}

static NET_API_STATUS delete_account(const WCHAR *name, BOOL files)
{
    struct account account;
    struct request request = {0};
    NET_API_STATUS ret;
    WCHAR path[64];

    if (!name) return ERROR_INVALID_PARAMETER;
    if ((ret = find_account(name, &account))) return ret;
    request.length = sprintf(request.text, files ? "op=delete\nfiles=delete\n" : "op=delete\n");
    add_line(&request, "name", account.name);
    if ((ret = run_account(&request))) return ret;
    /* What Wine's samlib keeps of it (a picture, a password's hint) goes too,
     * so that another account with its uid does not find it. */
    swprintf(path, (sizeof(path) / sizeof(path[0])), L"Software\\win4wine\\SAM\\%lu", rid_of(&account));
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, path);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, path);
    return NERR_Success;
}

/* NetUserDel, which leaves the home folder, as on Windows. */
NET_API_STATUS WINAPI AccountProviderUserDel(const WCHAR *name)
{
    return delete_account(name, FALSE);
}

/* The same with the home folder and all its files (useraccounts.c's "Delete
 * Files"). */
NET_API_STATUS WINAPI AccountProviderUserDelFiles(const WCHAR *name)
{
    return delete_account(name, TRUE);
}

/* The changes SetInfo makes: the password, and the full name. An empty
 * password is no change, except at level 1003, where it takes the password
 * away. */
NET_API_STATUS WINAPI AccountProviderUserSetInfo(const WCHAR *name, DWORD level, BYTE *buffer, DWORD *parm_err)
{
    struct account account;
    struct request request;
    const WCHAR *password = NULL, *full = NULL;
    NET_API_STATUS ret;

    if (parm_err) *parm_err = 0;
    if (!buffer || !name) return ERROR_INVALID_PARAMETER;
    if (level == 0) return ERROR_NOT_SUPPORTED;  /* a rename */
    if (level != 1003 && level != 1008 && level != 1011 && (level < 1 || level > 4)) return ERROR_INVALID_LEVEL;
    if ((ret = find_account(name, &account))) return ret;
    switch (level)
    {
    case 1008:
        /* Windows 7's User Accounts sets the flags after a password: the bits
         * that Linux has no such thing for are no change; others (a disabled
         * account, say) are not supported. */
        if ((((USER_INFO_1008 *)buffer)->usri1008_flags ^ user_flags()) &
            ~(UF_SCRIPT | UF_PASSWD_NOTREQD | UF_PASSWD_CANT_CHANGE | UF_DONT_EXPIRE_PASSWD))
            return ERROR_NOT_SUPPORTED;
        return NERR_Success;
    case 1003:
        password = ((USER_INFO_1003 *)buffer)->usri1003_password;
        if (!password) return ERROR_INVALID_PARAMETER;
        break;
    case 1011:
        full = ((USER_INFO_1011 *)buffer)->usri1011_full_name;
        break;
    default:
        if (((USER_INFO_1 *)buffer)->usri1_name && _wcsicmp(((USER_INFO_1 *)buffer)->usri1_name, account.name))
            return ERROR_NOT_SUPPORTED;
        password = ((USER_INFO_1 *)buffer)->usri1_password;
        if (level >= 2) full = ((USER_INFO_2 *)buffer)->usri2_full_name;
        if (password && !password[0]) password = NULL;
        break;
    }
    if (full && !wcscmp(full, account.full)) full = NULL;
    if (password)
    {
        memset(&request, 0, sizeof(request));
        request.length = sprintf(request.text, password[0] ? "op=password\n" : "op=nopassword\n");
        add_line(&request, "name", account.name);
        if (password[0]) add_line(&request, "password", password);
        if ((ret = run_account(&request))) return ret;
        note_password(&account, password[0] != 0);
    }
    if (full)
    {
        memset(&request, 0, sizeof(request));
        request.length = sprintf(request.text, "op=fullname\n");
        add_line(&request, "name", account.name);
        add_line(&request, "fullname", full);
        if ((ret = run_account(&request))) return ret;
    }
    return NERR_Success;
}

/* LogonUser's check of a password (Wine's advapi32): 0 for the session's
 * user's own password; else ERROR_LOGON_FAILURE, or ERROR_ACCOUNT_RESTRICTION
 * for a blank password that the account has (as Windows refuses it outside the
 * console), which is how Windows 7's User Accounts asks whether an account has
 * a password. The helper ("account", op=verify) checks it with PAM. */
DWORD WINAPI AccountProviderLogonUser(const WCHAR *name, const WCHAR *password)
{
    struct request request = {0};

    if (!name || !name[0]) return ERROR_INVALID_PARAMETER;
    request.length = sprintf(request.text, "op=verify\n");
    add_line(&request, "name", name);
    add_line(&request, "password", password ? password : L"");
    return run_helper_for(module, L"account", &request, NULL, 0, HELPER_MS);
}

/* The groups of an account: Administrators or Power Users; in Windows 7's
 * shell Administrators and Users, or Users. */
NET_API_STATUS WINAPI AccountProviderUserGetLocalGroups(const WCHAR *name, DWORD level, DWORD flags, BYTE **buffer,
                                                        DWORD preferred, DWORD *entries, DWORD *total)
{
    struct account account;
    const WCHAR *names[2];
    DWORD count = 0, i;
    NET_API_STATUS ret;
    BYTE *end;

    (void)flags;
    (void)preferred;
    if (!buffer || !entries || !total) return ERROR_INVALID_PARAMETER;
    if (level != 0) return ERROR_INVALID_LEVEL;
    if ((ret = find_account(name, &account))) return ret;
    if (account.admin) names[count++] = groups[GROUP_ADMINISTRATORS].name;
    if (win7()) names[count++] = groups[GROUP_USERS].name;
    else if (!account.admin && account.standard) names[count++] = groups[GROUP_POWER_USERS].name;
    if ((ret = NetApiBufferAllocate(count * (sizeof(LOCALGROUP_USERS_INFO_0) + EXTRA_BYTES) + 1, (void **)buffer)))
        return ret;
    memset(*buffer, 0, count * sizeof(LOCALGROUP_USERS_INFO_0));
    end = *buffer + count * sizeof(LOCALGROUP_USERS_INFO_0);
    for (i = 0; i < count; i++)
        ((LOCALGROUP_USERS_INFO_0 *)*buffer + i)->lgrui0_name = put(&end, names[i]);
    *entries = *total = count;
    return NERR_Success;
}

/* ---- Groups ------------------------------------------------------------- */

static size_t group_size(DWORD level)
{
    switch (level)
    {
    case 0: return sizeof(LOCALGROUP_INFO_0);
    case 1: return sizeof(LOCALGROUP_INFO_1);
    default: return 0;
    }
}

static int find_group(const WCHAR *name)
{
    DWORD i;

    if (!name) return -1;
    for (i = 0; i < GROUPS; i++)
        if (!_wcsicmp(groups[i].name, name)) return (int)i;
    return -1;
}

/* Whether ACCOUNT is in group I. */
static BOOL in_group(const struct account *account, DWORD i)
{
    switch (i)
    {
    case GROUP_ADMINISTRATORS: return account->admin;
    case GROUP_POWER_USERS: return !win7() && account->standard;
    case GROUP_USERS: return win7();
    default: return FALSE;  /* Users lists nobody but in Windows 7's shell (see the top) */
    }
}

NET_API_STATUS WINAPI AccountProviderLocalGroupEnum(DWORD level, BYTE **buffer, DWORD preferred, DWORD *entries,
                                                    DWORD *total, DWORD *resume)
{
    LOCALGROUP_INFO_1 *info;
    NET_API_STATUS ret;
    size_t size = group_size(level);
    DWORD i;
    BYTE *end;

    (void)preferred;
    if (!buffer || !entries || !total) return ERROR_INVALID_PARAMETER;
    if (!size) return ERROR_INVALID_LEVEL;
    if ((ret = NetApiBufferAllocate(GROUPS * (size + EXTRA_BYTES) + 1, (void **)buffer))) return ret;
    memset(*buffer, 0, GROUPS * size);
    end = *buffer + GROUPS * size;
    for (i = 0; i < GROUPS; i++)
    {
        info = (LOCALGROUP_INFO_1 *)(*buffer + i * size);
        ((LOCALGROUP_INFO_0 *)info)->lgrpi0_name = put(&end, groups[i].name);
        if (level == 1) info->lgrpi1_comment = put(&end, groups[i].comment);
    }
    *entries = *total = GROUPS;
    if (resume) *resume = 0;
    return NERR_Success;
}

NET_API_STATUS WINAPI AccountProviderLocalGroupGetInfo(const WCHAR *name, DWORD level, BYTE **buffer)
{
    LOCALGROUP_INFO_1 *info;
    NET_API_STATUS ret;
    size_t size = group_size(level);
    int i = find_group(name);
    BYTE *end;

    if (!buffer) return ERROR_INVALID_PARAMETER;
    if (!size) return ERROR_INVALID_LEVEL;
    if (i < 0) return NERR_GroupNotFound;
    if ((ret = NetApiBufferAllocate(size + EXTRA_BYTES, (void **)buffer))) return ret;
    memset(*buffer, 0, size);
    end = *buffer + size;
    info = (LOCALGROUP_INFO_1 *)*buffer;
    ((LOCALGROUP_INFO_0 *)info)->lgrpi0_name = put(&end, groups[i].name);
    if (level == 1) info->lgrpi1_comment = put(&end, groups[i].comment);
    return NERR_Success;
}

static size_t member_size(DWORD level)
{
    switch (level)
    {
    case 0: return sizeof(LOCALGROUP_MEMBERS_INFO_0);
    case 1: return sizeof(LOCALGROUP_MEMBERS_INFO_1);
    case 2: return sizeof(LOCALGROUP_MEMBERS_INFO_2);
    case 3: return sizeof(LOCALGROUP_MEMBERS_INFO_3);
    default: return 0;
    }
}

/* ACCOUNT as a member of LEVEL at SLOT. Levels 2 and 3 name it COMPUTER\name. */
static void fill_member(DWORD level, const struct account *account, void *slot, BYTE **end, const WCHAR *computer)
{
    WCHAR qualified[MAX_COMPUTERNAME_LENGTH + NAME_CHARS + 2];
    LOCALGROUP_MEMBERS_INFO_1 *info = slot;

    _snwprintf(qualified, ARRAYSIZE(qualified), L"%ls\\%ls", computer, account->name);
    qualified[ARRAYSIZE(qualified) - 1] = 0;
    switch (level)
    {
    case 0:
        ((LOCALGROUP_MEMBERS_INFO_0 *)slot)->lgrmi0_sid = put_sid(end, rid_of(account));
        break;
    case 1:
        info->lgrmi1_sid = put_sid(end, rid_of(account));
        info->lgrmi1_sidusage = SidTypeUser;
        info->lgrmi1_name = put(end, account->name);
        break;
    case 2:
        ((LOCALGROUP_MEMBERS_INFO_2 *)slot)->lgrmi2_sid = put_sid(end, rid_of(account));
        ((LOCALGROUP_MEMBERS_INFO_2 *)slot)->lgrmi2_sidusage = SidTypeUser;
        ((LOCALGROUP_MEMBERS_INFO_2 *)slot)->lgrmi2_domainandname = put(end, qualified);
        break;
    case 3:
        ((LOCALGROUP_MEMBERS_INFO_3 *)slot)->lgrmi3_domainandname = put(end, qualified);
        break;
    default:
        break;
    }
}

NET_API_STATUS WINAPI AccountProviderLocalGroupGetMembers(const WCHAR *name, DWORD level, BYTE **buffer,
                                                          DWORD preferred, DWORD *entries, DWORD *total,
                                                          DWORD *resume)
{
    struct account *accounts;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1];
    NET_API_STATUS ret;
    size_t size = member_size(level);
    int group;
    DWORD count, i, members = 0;
    BYTE *end;

    (void)preferred;
    if (!buffer || !entries || !total) return ERROR_INVALID_PARAMETER;
    if (!size) return ERROR_INVALID_LEVEL;
    if ((group = find_group(name)) < 0) return NERR_GroupNotFound;
    if ((ret = accounts_of(&accounts, &count))) return ret;
    computer_name(computer);
    for (i = 0; i < count; i++)
        if (in_group(&accounts[i], (DWORD)group)) members++;
    if ((ret = NetApiBufferAllocate(members * (size + EXTRA_BYTES) + 1, (void **)buffer))) goto done;
    memset(*buffer, 0, members * size);
    end = *buffer + members * size;
    members = 0;
    for (i = 0; i < count; i++)
        if (in_group(&accounts[i], (DWORD)group))
            fill_member(level, &accounts[i], *buffer + members++ * size, &end, computer);
    *entries = *total = members;
    if (resume) *resume = 0;
done:
    HeapFree(GetProcessHeap(), 0, accounts);
    return ret;
}

/* Changes the members of a group: each member goes to session/account.c.
 * Power Users and Users are both Linux's "users", so a member who is there
 * already is no failure for them. */
static NET_API_STATUS change_members(const WCHAR *name, DWORD level, BYTE *buffer, DWORD count, const WCHAR *action)
{
    struct account *accounts;
    DWORD total, i;
    NET_API_STATUS ret = NERR_Success;
    int group = find_group(name);
    const WCHAR *linux_group;

    if (!buffer) return ERROR_INVALID_PARAMETER;
    if (level != 0 && level != 3) return ERROR_INVALID_LEVEL;
    if (group < 0) return NERR_GroupNotFound;
    linux_group = groups[group].linux_group;
    /* Nobody is in a group without a Linux group: taking an account out of it
     * is no change (Windows 7's User Accounts does so before a deletion). */
    if (!linux_group) return wcscmp(action, L"remove") ? ERROR_ACCESS_DENIED : NERR_Success;
    if (win7() && (group == GROUP_USERS || group == GROUP_POWER_USERS)) return NERR_Success;
    if ((ret = accounts_of(&accounts, &total))) return ret;
    for (i = 0; i < count && !ret; i++)
    {
        const struct account *account;
        struct request request = {0};
        DWORD rid = 0;
        const WCHAR *member;

        if (level == 0)
        {
            PSID sid = ((LOCALGROUP_MEMBERS_INFO_0 *)buffer)[i].lgrmi0_sid;
            account = rid_from_sid(sid, &rid) ? by_rid(accounts, total, rid) : NULL;
        }
        else
        {
            member = ((LOCALGROUP_MEMBERS_INFO_3 *)buffer)[i].lgrmi3_domainandname;
            account = member ? by_name(accounts, total, member) : NULL;
        }
        if (!account)
        {
            ret = NERR_UserNotFound;
            break;
        }
        /* Taking out an account that is not in the group asks for no password. */
        if (!wcscmp(action, L"remove") && !in_group(account, group)) continue;
        request.length = sprintf(request.text, "op=group\n");
        add_line(&request, "action", action);
        add_line(&request, "group", linux_group);
        add_line(&request, "name", account->name);
        ret = run_account(&request);
        /* netplwiz removes an account from every group it is not in, and adds it
         * to Power Users when it is in Users already: both are no failure. */
        if (ret == ERROR_MEMBER_IN_ALIAS && group != GROUP_ADMINISTRATORS) ret = NERR_Success;
        if (ret == ERROR_MEMBER_NOT_IN_ALIAS && !wcscmp(action, L"remove")) ret = NERR_Success;
    }
    HeapFree(GetProcessHeap(), 0, accounts);
    return ret;
}

NET_API_STATUS WINAPI AccountProviderLocalGroupAddMembers(const WCHAR *name, DWORD level, BYTE *buffer, DWORD count)
{
    return change_members(name, level, buffer, count, L"add");
}

NET_API_STATUS WINAPI AccountProviderLocalGroupDelMembers(const WCHAR *name, DWORD level, BYTE *buffer, DWORD count)
{
    return change_members(name, level, buffer, count, L"remove");
}

/* ---- Names -------------------------------------------------------------- */

/* The name of an account's SID, its domain (the computer) and what it is. */
BOOL WINAPI AccountProviderLookupSid(PSID sid, WCHAR *name, DWORD *name_chars, WCHAR *domain, DWORD *domain_chars,
                                     SID_NAME_USE *use)
{
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1];
    struct account *accounts;
    const struct account *account;
    DWORD count, rid = 0;
    BOOL found = FALSE;

    if (!name_chars || !domain_chars || !use || !rid_from_sid(sid, &rid))
    {
        SetLastError(ERROR_NONE_MAPPED);
        return FALSE;
    }
    if (!accounts_of(&accounts, &count) && (account = by_rid(accounts, count, rid)))
    {
        computer_name(computer);
        if (wcslen(account->name) + 1 > *name_chars || wcslen(computer) + 1 > *domain_chars)
        {
            *name_chars = (DWORD)wcslen(account->name) + 1;
            *domain_chars = (DWORD)wcslen(computer) + 1;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
        }
        else
        {
            wcscpy(name, account->name);
            wcscpy(domain, computer);
            *use = SidTypeUser;
            found = TRUE;
        }
    }
    else
        SetLastError(ERROR_NONE_MAPPED);
    HeapFree(GetProcessHeap(), 0, accounts);
    return found;
}

/* The SID of an account named NAME (COMPUTER\name too), its domain and use. */
BOOL WINAPI AccountProviderLookupName(const WCHAR *name, PSID sid, DWORD *sid_bytes, WCHAR *domain,
                                      DWORD *domain_chars, SID_NAME_USE *use)
{
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1];
    struct account *accounts;
    const struct account *account;
    DWORD count, length;
    BOOL found = FALSE;
    BYTE copy[SID_BYTES];

    if (!name || !sid_bytes || !domain_chars || !use)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (accounts_of(&accounts, &count))
    {
        SetLastError(ERROR_NONE_MAPPED);
        return FALSE;
    }
    account = by_name(accounts, count, name);
    if (!account)
    {
        SetLastError(ERROR_NONE_MAPPED);
    }
    else
    {
        computer_name(computer);
        length = sid_of(rid_of(account), copy);
        if (*sid_bytes < length || *domain_chars < wcslen(computer) + 1)
        {
            *sid_bytes = length;
            *domain_chars = (DWORD)wcslen(computer) + 1;
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
        }
        else
        {
            memcpy(sid, copy, length);
            *sid_bytes = length;
            wcscpy(domain, computer);
            *use = SidTypeUser;
            found = TRUE;
        }
    }
    HeapFree(GetProcessHeap(), 0, accounts);
    return found;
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
