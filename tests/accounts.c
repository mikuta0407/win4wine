/* XP's User Accounts' calls, as netplwiz makes them, through netapi32 and
 * advapi32 (Wine patches 0183 and 0184) into LunaticOS's account provider
 * (xp-explorer/helpers/lunaticaccounts.c). PASS or FAIL for each check; the
 * exit code is the number of failures.
 *
 *   accounts-test.exe                     the reads (the bench's "tester" is the
 *                                         administrator)
 *   WIN4WINE_ACCOUNT_TEST=1 accounts-test.exe
 *                                         also creates lunatictest, changes it and
 *                                         removes it: real accounts, bench only
 *
 * tests/accounts-provider.c checks the provider on its own. */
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

static int failures;

static void check(const char *what, BOOL ok)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static BOOL has_user(const BYTE *list, DWORD count, const WCHAR *name)
{
    DWORD i;

    for (i = 0; i < count; i++)
        if (!_wcsicmp(((USER_INFO_0 *)list)[i].usri0_name, name)) return TRUE;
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
    BYTE *buffer = NULL;
    DWORD entries = 0, total = 0, resume = 0;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], qualified[64];
    DWORD computer_size = ARRAYSIZE(computer);
    NET_API_STATUS status;

    GetComputerNameW(computer, &computer_size);
    _snwprintf(qualified, ARRAYSIZE(qualified), L"%ls\\tester", computer);

    status = NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, &resume);
    check("NetUserEnum lists tester", status == NERR_Success && has_user(buffer, entries, L"tester"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = NetUserGetInfo(NULL, L"tester", 23, &buffer);
    check("NetUserGetInfo level 23 gives tester's SID",
          status == NERR_Success && sid_is(((USER_INFO_23 *)buffer)->usri23_user_sid, L"S-1-5-21-0-0-0-1000"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = NetUserGetInfo(NULL, L"tester", 11, &buffer);
    check("NetUserGetInfo level 11 (Properties) succeeds", status == NERR_Success);
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("NetUserGetInfo of a name nobody has is NERR_UserNotFound",
          NetUserGetInfo(NULL, L"nobody-here", 1, &buffer) == NERR_UserNotFound);

    status = NetLocalGroupEnum(NULL, 1, &buffer, MAX_PREFERRED_LENGTH, &entries, &total, (PDWORD_PTR)&resume);
    check("NetLocalGroupEnum lists five groups", status == NERR_Success && entries == 5);
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = NetLocalGroupGetMembers(NULL, L"Administrators", 3, &buffer, MAX_PREFERRED_LENGTH, &entries, &total,
                                     (PDWORD_PTR)&resume);
    check("NetLocalGroupGetMembers of Administrators is COMPUTER\\tester",
          status == NERR_Success && entries == 1 &&
          !wcscmp(((LOCALGROUP_MEMBERS_INFO_3 *)buffer)->lgrmi3_domainandname, qualified));
    NetApiBufferFree(buffer);
    buffer = NULL;

    status = NetUserGetLocalGroups(NULL, L"tester", 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total);
    check("NetUserGetLocalGroups of tester is Administrators",
          status == NERR_Success && entries == 1 &&
          !wcscmp(((LOCALGROUP_USERS_INFO_0 *)buffer)->lgrui0_name, L"Administrators"));
    NetApiBufferFree(buffer);
    buffer = NULL;

    {
        BYTE sid_bytes[32];
        PSID sid = (PSID)sid_bytes;
        WCHAR name[64], domain[64];
        DWORD name_size = ARRAYSIZE(name), domain_size = ARRAYSIZE(domain), sid_size = sizeof(sid_bytes);
        SID_NAME_USE use;
        PSID tester = NULL;

        ConvertStringSidToSidW(L"S-1-5-21-0-0-0-1000", &tester);
        check("LookupAccountSidW of tester's SID gives tester",
              LookupAccountSidW(NULL, tester, name, &name_size, domain, &domain_size, &use) &&
              !_wcsicmp(name, L"tester"));
        LocalFree(tester);
        domain_size = ARRAYSIZE(domain);
        check("LookupAccountNameW of COMPUTER\\tester gives its SID",
              LookupAccountNameW(NULL, qualified, sid, &sid_size, domain, &domain_size, &use) &&
              sid_is(sid, L"S-1-5-21-0-0-0-1000"));
    }
}

static void changes(void)
{
    USER_INFO_1 add = {L"lunatictest", L"pw one", 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL};
    USER_INFO_1 bad = {L"Bad Name", L"pw", 0, USER_PRIV_USER, NULL, NULL, UF_SCRIPT, NULL};
    USER_INFO_1003 password = {L"pw two"};
    LOCALGROUP_MEMBERS_INFO_3 member;
    WCHAR computer[MAX_COMPUTERNAME_LENGTH + 1], qualified[64];
    DWORD computer_size = ARRAYSIZE(computer), parm = 0, entries = 0, total = 0;
    BYTE *buffer = NULL;

    GetComputerNameW(computer, &computer_size);
    _snwprintf(qualified, ARRAYSIZE(qualified), L"%ls\\lunatictest", computer);
    member.lgrmi3_domainandname = qualified;

    check("NetUserAdd of lunatictest succeeds", NetUserAdd(NULL, 1, (BYTE *)&add, &parm) == NERR_Success);
    check("NetUserAdd of lunatictest again is NERR_UserExists",
          NetUserAdd(NULL, 1, (BYTE *)&add, &parm) == NERR_UserExists);
    check("NetUserAdd of a bad name is NERR_BadUsername",
          NetUserAdd(NULL, 1, (BYTE *)&bad, &parm) == NERR_BadUsername);
    check("NetLocalGroupAddMembers of Administrators (level 3) succeeds",
          NetLocalGroupAddMembers(NULL, L"Administrators", 3, (BYTE *)&member, 1) == NERR_Success);
    check("NetUserGetLocalGroups lists Administrators for lunatictest",
          NetUserGetLocalGroups(NULL, L"lunatictest", 0, 0, &buffer, MAX_PREFERRED_LENGTH, &entries, &total) ==
          NERR_Success && entries == 1 && !wcscmp(((LOCALGROUP_USERS_INFO_0 *)buffer)->lgrui0_name, L"Administrators"));
    NetApiBufferFree(buffer);
    buffer = NULL;
    check("NetLocalGroupDelMembers takes it back",
          NetLocalGroupDelMembers(NULL, L"Administrators", 3, (BYTE *)&member, 1) == NERR_Success);
    check("NetUserSetInfo level 1003 changes the password",
          NetUserSetInfo(NULL, L"lunatictest", 1003, (BYTE *)&password, &parm) == NERR_Success);
    check("NetUserDel of tester is refused (ERROR_ACCESS_DENIED)",
          NetUserDel(NULL, L"tester") == ERROR_ACCESS_DENIED);
    check("NetUserDel of lunatictest succeeds", NetUserDel(NULL, L"lunatictest") == NERR_Success);
    check("NetUserDel of lunatictest again is NERR_UserNotFound",
          NetUserDel(NULL, L"lunatictest") == NERR_UserNotFound);
}

int wmain(void)
{
    const WCHAR *enabled = _wgetenv(L"WIN4WINE_ACCOUNT_TEST");

    reads();
    if (enabled && !wcscmp(enabled, L"1"))
        changes();
    else
        printf("SKIP the changes: WIN4WINE_ACCOUNT_TEST=1 creates real accounts\n");
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures;
}
