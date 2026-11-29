/* LunaticOS's account provider (xp-explorer/helpers/lunaticaccounts.c) called
 * directly, as Wine's netapi32 calls it (patch 0183): the lists, the
 * information, the groups, the SIDs and the changes, with PASS or FAIL for each
 * check. No netapi32 patch needed; the provider is loaded from C:\xp\bin, and
 * the changes go through session/account.py and the root helper (pkexec).
 *
 *   accounts-provider-test.exe           the reads (on the bench, "tester" is
 *                                        the administrator)
 *   WIN4WINE_ACCOUNT_TEST=1 ...          also creates lunatictest, changes it and
 *                                        removes it. Real accounts: bench only.
 *
 * The exit code is the number of failures. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <lm.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define PROVIDER L"C:\\xp\\bin\\lunaticaccounts.dll"
#define TEST_USER L"lunatictest"
/* The same account as a user may type it: names have no case in XP. */
#define TYPED_USER L"LunaticTest"

typedef NET_API_STATUS (WINAPI *user_enum)(DWORD, DWORD, BYTE **, DWORD, DWORD *, DWORD *, DWORD *);
typedef NET_API_STATUS (WINAPI *user_get_info)(const WCHAR *, DWORD, BYTE **);
typedef NET_API_STATUS (WINAPI *user_add)(DWORD, BYTE *, DWORD *);
typedef NET_API_STATUS (WINAPI *user_del)(const WCHAR *);
typedef NET_API_STATUS (WINAPI *user_set_info)(const WCHAR *, DWORD, BYTE *, DWORD *);
typedef NET_API_STATUS (WINAPI *user_local_groups)(const WCHAR *, DWORD, DWORD, BYTE **, DWORD, DWORD *, DWORD *);
typedef NET_API_STATUS (WINAPI *group_enum)(DWORD, BYTE **, DWORD, DWORD *, DWORD *, DWORD *);
typedef NET_API_STATUS (WINAPI *group_get_info)(const WCHAR *, DWORD, BYTE **);
typedef NET_API_STATUS (WINAPI *group_get_members)(const WCHAR *, DWORD, BYTE **, DWORD, DWORD *, DWORD *, DWORD *);
typedef NET_API_STATUS (WINAPI *group_change)(const WCHAR *, DWORD, BYTE *, DWORD);
typedef BOOL (WINAPI *lookup_sid)(PSID, WCHAR *, DWORD *, WCHAR *, DWORD *, SID_NAME_USE *);
typedef BOOL (WINAPI *lookup_name)(const WCHAR *, PSID, DWORD *, WCHAR *, DWORD *, SID_NAME_USE *);

static struct
{
    user_enum enum_users;
    user_get_info user_info;
    user_add add_user;
    user_del del_user;
    user_set_info set_user;
    user_local_groups user_groups;
    group_enum enum_groups;
    group_get_info group_info;
    group_get_members members;
    group_change add_members, del_members;
    lookup_sid by_sid;
    lookup_name by_name;
} api;

static int failures;

static void check(const char *what, BOOL ok)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static BOOL load(void)
{
    HMODULE module = LoadLibraryW(PROVIDER);
    if (!module) return FALSE;
#define GET(field, name) (api.field = (void *)GetProcAddress(module, name)) != NULL
    return GET(enum_users, "AccountProviderUserEnum") && GET(user_info, "AccountProviderUserGetInfo") &&
           GET(add_user, "AccountProviderUserAdd") && GET(del_user, "AccountProviderUserDel") &&
           GET(set_user, "AccountProviderUserSetInfo") && GET(user_groups, "AccountProviderUserGetLocalGroups") &&
           GET(enum_groups, "AccountProviderLocalGroupEnum") && GET(group_info, "AccountProviderLocalGroupGetInfo") &&
           GET(members, "AccountProviderLocalGroupGetMembers") &&
           GET(add_members, "AccountProviderLocalGroupAddMembers") &&
           GET(del_members, "AccountProviderLocalGroupDelMembers") && GET(by_sid, "AccountProviderLookupSid") &&
           GET(by_name, "AccountProviderLookupName");
#undef GET
}

/* The names in a list of USER_INFO_0 (or LOCALGROUP_INFO_0), one line each. */
static BOOL has_name(const BYTE *list, DWORD count, DWORD size, const WCHAR *name)
{
    DWORD i;

    for (i = 0; i < count; i++)
    {
        const WCHAR *found = *(const WCHAR *const *)(list + i * size);
        if (found && !_wcsicmp(found, name)) return TRUE;
    }
    return FALSE;
}

static BOOL sid_is(PSID sid, const WCHAR *text)
{
    WCHAR *string = NULL;
    BOOL same = ConvertSidToStringSidW(sid, &string) && !wcscmp(string, text);

    LocalFree(string);
    return same;
}

static void reads(void)
{
    BYTE *buffer = NULL, *info = NULL;
    DWORD entries = 0, total = 0, resume = 0;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], qualified[64];
    DWORD computer_size = ARRAYSIZE(computer);
    PSID sid;
    NET_API_STATUS status;

    GetComputerNameW(computer, &computer_size);
    _snwprintf(qualified, ARRAYSIZE(qualified), L"%ls\\tester", computer);

    status = api.enum_users(0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("UserEnum level 0 succeeds", status == NERR_Success && entries >= 1);
    check("UserEnum lists tester and not the system's daemon",
          status == NERR_Success && has_name(buffer, entries, sizeof(USER_INFO_0), L"tester") &&
          !has_name(buffer, entries, sizeof(USER_INFO_0), L"daemon"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = api.enum_users(1, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("UserEnum level 1 gives the administrator's privilege",
          status == NERR_Success && ((USER_INFO_1 *)buffer)[0].usri1_priv == USER_PRIV_ADMIN);
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("UserEnum level 2 is refused", api.enum_users(2, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total,
                                                         &resume) == ERROR_INVALID_LEVEL);

    status = api.user_info(L"tester", 23, &info);
    sid = status == NERR_Success ? ((USER_INFO_23 *)info)->usri23_user_sid : NULL;
    check("UserGetInfo level 23 gives tester's SID S-1-5-21-0-0-0-1000", sid && sid_is(sid, L"S-1-5-21-0-0-0-1000"));
    NetApiBufferFree(info);
    info = NULL;

    status = api.user_info(L"tester", 11, &info);
    check("UserGetInfo level 11 (netplwiz's Properties) succeeds", status == NERR_Success);
    NetApiBufferFree(info);
    info = NULL;
    status = api.user_info(L"tester", 2, &info);
    check("UserGetInfo level 2 gives no password", status == NERR_Success && !((USER_INFO_2 *)info)->usri2_password);
    NetApiBufferFree(info);
    info = NULL;
    check("UserGetInfo of a name nobody has is NERR_UserNotFound (2221)",
          api.user_info(L"nobody-here", 1, &info) == NERR_UserNotFound);

    status = api.enum_groups(1, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("LocalGroupEnum lists the five groups",
          status == NERR_Success && entries == 5 && has_name(buffer, entries, sizeof(LOCALGROUP_INFO_1),
                                                              L"Administrators") &&
          has_name(buffer, entries, sizeof(LOCALGROUP_INFO_1), L"Backup Operators"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = api.members(L"Administrators", 3, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("LocalGroupGetMembers level 3 of Administrators names COMPUTER\\tester",
          status == NERR_Success && entries == 1 &&
          !wcscmp(((LOCALGROUP_MEMBERS_INFO_3 *)buffer)[0].lgrmi3_domainandname, qualified));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = api.members(L"Administrators", 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("LocalGroupGetMembers level 0 gives the SID",
          status == NERR_Success && entries == 1 &&
          sid_is(((LOCALGROUP_MEMBERS_INFO_0 *)buffer)[0].lgrmi0_sid, L"S-1-5-21-0-0-0-1000"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = api.members(L"Guests", 1, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("LocalGroupGetMembers of Guests is empty", status == NERR_Success && entries == 0);
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("LocalGroupGetMembers of a group nobody has is NERR_GroupNotFound (2220)",
          api.members(L"Nobody", 1, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume) == NERR_GroupNotFound);

    status = api.user_groups(L"tester", 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total);
    check("UserGetLocalGroups of tester is Administrators",
          status == NERR_Success && entries == 1 && !wcscmp(((LOCALGROUP_USERS_INFO_0 *)buffer)[0].lgrui0_name,
                                                             L"Administrators"));
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("UserGetLocalGroups of a name nobody has is NERR_UserNotFound (2221)",
          api.user_groups(L"nobody-here", 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total) ==
          NERR_UserNotFound);

    {
        BYTE sid_bytes[32];
        WCHAR name[64], domain[64];
        DWORD name_chars = ARRAYSIZE(name), domain_chars = ARRAYSIZE(domain), sid_size = sizeof(sid_bytes);
        SID_NAME_USE use;
        PSID found = NULL;

        ConvertStringSidToSidW(L"S-1-5-21-0-0-0-1000", &found);
        check("LookupSid of S-1-5-21-0-0-0-1000 gives tester",
              found && api.by_sid(found, name, &name_chars, domain, &domain_chars, &use) && !_wcsicmp(name, L"tester") &&
              use == SidTypeUser);
        LocalFree(found);
        check("LookupName of COMPUTER\\tester gives its SID",
              api.by_name(qualified, (PSID)sid_bytes, &sid_size, domain, &domain_chars, &use) &&
              sid_is((PSID)sid_bytes, L"S-1-5-21-0-0-0-1000"));
        found = NULL;
        ConvertStringSidToSidW(L"S-1-5-21-0-0-0-4242", &found);
        check("LookupSid of an unknown account fails with ERROR_NONE_MAPPED",
              !api.by_sid(found, name, &name_chars, domain, &domain_chars, &use) &&
              GetLastError() == ERROR_NONE_MAPPED);
        LocalFree(found);
    }

    {
        LOCALGROUP_MEMBERS_INFO_3 tester_member;
        WCHAR tester_name[64];

        _snwprintf(tester_name, ARRAYSIZE(tester_name), L"%ls\\tester", computer);
        tester_member.lgrmi3_domainandname = tester_name;
        status = api.add_members(L"Guests", 3, (BYTE *)&tester_member, 1);
        check("a member of Guests is refused (ERROR_ACCESS_DENIED)", status == ERROR_ACCESS_DENIED);
    }
    check("UserEnum of level 99 is refused", api.enum_users(99, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total,
                                                             &resume) == ERROR_INVALID_LEVEL);
}

static void changes(void)
{
    USER_INFO_1 add = {(WCHAR *)TYPED_USER, L"pw one", 0, USER_PRIV_USER, NULL, NULL, 0, NULL};
    USER_INFO_1 bad = {(WCHAR *)L"Bad Name", L"pw", 0, USER_PRIV_USER, NULL, NULL, 0, NULL};
    USER_INFO_1003 password = {L"pw two"};
    USER_INFO_1011 full = {L"Lunatic Test"};
    USER_INFO_1011 recapitalized = {L"lunatic TEST"};
    USER_INFO_11 *info = NULL;
    LOCALGROUP_MEMBERS_INFO_3 qualified;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], qualified_name[64], typed_qualified[64];
    DWORD computer_size = ARRAYSIZE(computer);
    BYTE *buffer = NULL;
    DWORD parm = 0, entries = 0, total = 0;

    GetComputerNameW(computer, &computer_size);
    _snwprintf(qualified_name, ARRAYSIZE(qualified_name), L"%ls\\%ls", computer, TEST_USER);
    qualified.lgrmi3_domainandname = qualified_name;
    _snwprintf(typed_qualified, ARRAYSIZE(typed_qualified), L"%ls\\%ls", computer, TYPED_USER);

    check("UserAdd of LunaticTest succeeds", api.add_user(1, (BYTE *)&add, &parm) == NERR_Success);
    check("UserAdd of lunatictest again is NERR_UserExists (2224)",
          api.add_user(1, (BYTE *)&add, &parm) == 2224);
    check("UserAdd of a bad name is NERR_BadUsername (2202)", api.add_user(1, (BYTE *)&bad, &parm) == 2202);
    check("UserGetInfo of it finds the account lunatictest, in lower case",
          api.user_info(TYPED_USER, 11, (BYTE **)&info) == NERR_Success && !wcscmp(info->usri11_name, TEST_USER));
    NetApiBufferFree(info);
    info = NULL;

    check("Administrators gets lunatictest (level 3)",
          api.add_members(L"Administrators", 3, (BYTE *)&qualified, 1) == NERR_Success);
    check("lunatictest is then an administrator",
          api.user_groups(TEST_USER, 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total) == NERR_Success &&
          entries == 1 && !wcscmp(((LOCALGROUP_USERS_INFO_0 *)buffer)[0].lgrui0_name, L"Administrators"));
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("Administrators loses lunatictest again", api.del_members(L"Administrators", 3, (BYTE *)&qualified, 1) ==
          NERR_Success);
    check("Power Users already has lunatictest: success, not 1378",
          api.add_members(L"Power Users", 3, (BYTE *)&qualified, 1) == NERR_Success);
    check("Power Users has lunatictest as a standard user",
          api.user_groups(TEST_USER, 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total) == NERR_Success &&
          entries == 1 && !wcscmp(((LOCALGROUP_USERS_INFO_0 *)buffer)[0].lgrui0_name, L"Power Users"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    check("SetInfo 1003 changes the password", api.set_user(TYPED_USER, 1003, (BYTE *)&password, &parm) ==
          NERR_Success);
    check("SetInfo 1011 changes the full name", api.set_user(TEST_USER, 1011, (BYTE *)&full, &parm) == NERR_Success);
    check("the full name is the new one", api.user_info(TEST_USER, 11, (BYTE **)&info) == NERR_Success &&
          !wcscmp(info->usri11_full_name, L"Lunatic Test"));
    NetApiBufferFree(info);
    info = NULL;
    check("SetInfo 1011 changes the full name's capitals",
          api.set_user(TYPED_USER, 1011, (BYTE *)&recapitalized, &parm) == NERR_Success);
    check("the full name has the new capitals", api.user_info(TEST_USER, 11, (BYTE **)&info) == NERR_Success &&
          !wcscmp(info->usri11_full_name, L"lunatic TEST"));
    NetApiBufferFree(info);
    info = NULL;
    check("SetInfo level 0 (a rename) is ERROR_NOT_SUPPORTED",
          api.set_user(TEST_USER, 0, (BYTE *)&add, &parm) == ERROR_NOT_SUPPORTED);
    check("tester cannot be deleted (ERROR_ACCESS_DENIED)", api.del_user(L"tester") == ERROR_ACCESS_DENIED);
    check("UserDel of COMPUTER\\LunaticTest succeeds", api.del_user(typed_qualified) == NERR_Success);
    check("UserGetInfo of lunatictest is gone", api.user_info(TEST_USER, 1, (BYTE **)&info) == NERR_UserNotFound);
    check("UserDel of lunatictest again is NERR_UserNotFound (2221)", api.del_user(TEST_USER) == NERR_UserNotFound);
}

int wmain(void)
{
    if (!load())
    {
        printf("FAIL the provider does not load from %ls (%lu)\n", PROVIDER, GetLastError());
        return 1;
    }
    reads();
    if (_wgetenv(L"WIN4WINE_ACCOUNT_TEST") && !wcscmp(_wgetenv(L"WIN4WINE_ACCOUNT_TEST"), L"1"))
        changes();
    else
        printf("SKIP the changes: WIN4WINE_ACCOUNT_TEST=1 creates real accounts\n");
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures;
}
