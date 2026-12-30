/* The names XP's Computer Name tab (netid.dll) checks, as Windows XP SP3
 * answers them (measured on the reference VM): NetValidateName,
 * I_NetNameValidate and DnsNameCompareEx_W, and the workgroup the network
 * calls report (Wine patch dlls-computer-name-to-linux).
 *
 *   computer-name-test.exe [OUT]
 *
 * Prints each difference and PASS or FAIL. The names of 8 hiragana are
 * checked only with the Japanese OEM code page (932), where they are 16
 * bytes. OUT is a file for the output. It uses public APIs only, so it also
 * runs on a real XP. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <lm.h>
#include <dsrole.h>
#include <stdio.h>

static FILE *out;
static int failures;

typedef DWORD (WINAPI *validate_t)(const WCHAR *, const WCHAR *, const WCHAR *, const WCHAR *, DWORD);
typedef DWORD (WINAPI *nnv_t)(const WCHAR *, const WCHAR *, DWORD, DWORD);
typedef int (WINAPI *compare_t)(const WCHAR *, const WCHAR *, DWORD);
typedef const char *(__cdecl *status_t)(DWORD); /* cdecl on XP */

static void check(const char *what, const WCHAR *name, unsigned long got, unsigned long expected)
{
    if (got == expected) return;
    fprintf(out, "%s %ls: %lu, XP %lu\n", what, name, got, expected);
    failures++;
}

/* Shapes of names; the 8th and the 21st are hiragana. */
static const WCHAR *shapes[] = {L"-ab", L"ab-", L".ab", L"ab.", L" ab", L"ab ", L"a b", L"\x3042\x3044", L"123",
    L"1a", L"a1", L"_", L"-", L".", L"..", L"a..b", L"123456789012345", L"1234567890123456", L"abcdefghijklmno",
    L"abcdefghijklmnop", L"\x3042\x3042\x3042\x3042\x3042\x3042\x3042\x3042",
    L"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijk",
    L"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijkl", L"a.b.c", L"WORKGROUP", L"a\tb"};
/* NetValidateName types 1 (computer), 2 (workgroup) and 5 (DNS computer). */
static const DWORD validate_types[] = {1, 2, 5};
static const DWORD validate_errors[] = {2351, 2695, 9560};
static const char *validate_chars[] = {"\"*+,/:;<=>?[\\]|", "\"*+,/:;<=>?[\\]|", " !\"#$%&'()*+,/:;<=>?@[\\]^`{|}~"};
static const DWORD validate_shapes[][26] = {
    {0, 0, 0, 0, 2351, 2351, 0, 0, 0, 0, 0, 0, 0, 2351, 2351, 0, 0, 2351, 0, 2351, 0, 2351, 2351, 0, 0, 2351},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2695, 2695, 0, 0, 2695, 0, 2695, 2695, 2695, 2695, 0, 0, 2695},
    {0, 0, 123, 0, 9560, 9560, 9560, 0, 9561, 0, 0, 0, 0, 0, 123, 123, 9561, 9561, 0, 0, 0, 0, 123, 0, 0, 9560},
};

static const WCHAR *nnv_shapes_names[] = {L"-ab", L"ab-", L".ab", L"ab.", L" ab", L"ab ", L"a b", L"\x3042\x3044",
    L"123", L"_", L".", L"..", L"a..b", L"123456789012345", L"1234567890123456",
    L"\x3042\x3042\x3042\x3042\x3042\x3042\x3042\x3042", L"abcdefghijklmnopqrstuvwxyz", L"", L"a\tb",
    L"WIN4TEST", L"win4test"};
/* I_NetNameValidate types 4 (computer), 6 (domain) and 13 (workgroup); the
 * flags change nothing. */
static const DWORD nnv_types[] = {4, 6, 13};
static const char *nnv_chars[] = {"\"*+,/:;<=>?[\\]|", " \"*+,/:;<=>?[\\]|", "\"*+,/:;<=>?[\\]|"};
static const DWORD nnv_expected[][21] = {
    {0, 0, 0, 0, 123, 123, 0, 0, 0, 0, 123, 123, 0, 0, 0, 0, 0, 123, 123, 0, 0},
    {0, 0, 0, 0, 123, 123, 123, 0, 0, 0, 123, 123, 0, 0, 123, 123, 123, 123, 123, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 123, 123, 0, 0, 123, 123, 123, 123, 123, 0, 0},
};

static const struct { const WCHAR *left, *right; int expected; } compares[] = {
    {L"a.example.com", L"a.example.com", 1},
    {L"A.Example.COM", L"a.example.com.", 1},
    {L"example.com", L"a.example.com", 2},
    {L"a.example.com", L"example.com", 3},
    {L"a.example.com", L"b.example.com", 0},
    {L"", L"", 4},
    {L"", L"com", 4},
    {L"a..b", L"a.b", 4},
    {L"xp", L"XP", 1},
    {L"a.b.c", L"c", 3},
    {L"bad name", L"bad name", 4},
    {L".", L"com", 0},
};

static const struct { DWORD type; const WCHAR *name; DWORD expected; } validates[] = {
    {1, L"NEWPC", 0},
    {1, L"new-pc", 0},
    {1, L"NEWPC12345678901", 2351},
    {1, L"bad name", 0},
    {1, L"a*b", 2351},
    {1, L"", 2351},
    {1, L"WORKGROUP", 0},
    {1, L"1234", 0},
    {1, L"a.b", 0},
    {1, L"MSHOME", 0},
    {1, L"x_y", 0},
    {2, L"NEWPC", 0},
    {2, L"new-pc", 0},
    {2, L"NEWPC12345678901", 2695},
    {2, L"bad name", 0},
    {2, L"a*b", 2695},
    {2, L"", 2695},
    {2, L"WORKGROUP", 0},
    {2, L"1234", 0},
    {2, L"a.b", 0},
    {2, L"MSHOME", 0},
    {2, L"x_y", 0},
    {3, L"NEWPC", 1355},
    {3, L"new-pc", 1355},
    {3, L"NEWPC12345678901", 1355},
    {3, L"bad name", 9560},
    {3, L"a*b", 9560},
    {3, L"", 123},
    {3, L"WORKGROUP", 1355},
    {3, L"1234", 1355},
    {3, L"a.b", 1355},
    {3, L"MSHOME", 1355},
    {3, L"x_y", 1355},
    {4, L"NEWPC", 1231},
    {4, L"new-pc", 1231},
    {4, L"NEWPC12345678901", 1212},
    {4, L"bad name", 9560},
    {4, L"a*b", 9560},
    {4, L"", 123},
    {4, L"WORKGROUP", 1231},
    {4, L"1234", 1231},
    {4, L"a.b", 1231},
    {4, L"MSHOME", 1231},
    {4, L"x_y", 1231},
    {5, L"NEWPC", 0},
    {5, L"new-pc", 0},
    {5, L"NEWPC12345678901", 0},
    {5, L"bad name", 9560},
    {5, L"a*b", 9560},
    {5, L"", 123},
    {5, L"WORKGROUP", 0},
    {5, L"1234", 9561},
    {5, L"a.b", 0},
    {5, L"MSHOME", 0},
    {5, L"x_y", 0},
};

static BOOL hiragana_counts(const WCHAR *name)
{
    return GetOEMCP() == 932 || !wcschr(name, 0x3042) || wcslen(name) < 8;
}

int wmain(int argc, WCHAR **argv)
{
    HMODULE netapi = LoadLibraryW(L"netapi32.dll"), dnsapi = LoadLibraryW(L"dnsapi.dll");
    validate_t validate = (validate_t)(void *)GetProcAddress(netapi, "NetValidateName");
    nnv_t nnv = (nnv_t)(void *)GetProcAddress(netapi, "I_NetNameValidate");
    compare_t compare = (compare_t)(void *)GetProcAddress(dnsapi, "DnsNameCompareEx_W");
    status_t status = (status_t)(void *)GetProcAddress(dnsapi, "DnsStatusString");
    static const DWORD flags[] = {0x80000000, 0};
    WCHAR name[4] = L"a?b";
    unsigned i, t, f;
    WCHAR c;

    out = argc > 1 ? _wfopen(argv[1], L"w") : stdout;
    if (!out) return 2;
    setvbuf(out, NULL, _IONBF, 0);
    if (!validate || !nnv || !compare || !status)
    {
        fprintf(out, "missing: %s%s%s%s\nFAIL\n", validate ? "" : "NetValidateName ", nnv ? "" : "I_NetNameValidate ",
                compare ? "" : "DnsNameCompareEx_W ", status ? "" : "DnsStatusString");
        return 1;
    }
    for (t = 0; t < ARRAYSIZE(validate_types); t++)
    {
        char what[32];
        sprintf(what, "NetValidateName %lu", validate_types[t]);
        for (c = 0x20; c < 0x7f; c++)
        {
            if (iswalnum(c)) continue;
            name[1] = c;
            check(what, name, validate(NULL, name, NULL, NULL, validate_types[t]),
                  strchr(validate_chars[t], c) ? validate_errors[t] : 0);
        }
        for (i = 0; i < ARRAYSIZE(shapes); i++)
            if (hiragana_counts(shapes[i]))
                check(what, shapes[i], validate(NULL, shapes[i], NULL, NULL, validate_types[t]), validate_shapes[t][i]);
    }
    for (i = 0; i < ARRAYSIZE(validates); i++)
    {
        char what[32];
        sprintf(what, "NetValidateName %lu", validates[i].type);
        check(what, validates[i].name, validate(NULL, validates[i].name, NULL, NULL, validates[i].type),
              validates[i].expected);
    }
    for (f = 0; f < ARRAYSIZE(flags); f++)
        for (t = 0; t < ARRAYSIZE(nnv_types); t++)
        {
            char what[48];
            sprintf(what, "I_NetNameValidate %lu %lx", nnv_types[t], flags[f]);
            for (c = 0x20; c < 0x7f; c++)
            {
                if (iswalnum(c)) continue;
                name[1] = c;
                check(what, name, nnv(NULL, name, nnv_types[t], flags[f]),
                      strchr(nnv_chars[t], c) ? ERROR_INVALID_NAME : 0);
            }
            for (i = 0; i < ARRAYSIZE(nnv_shapes_names); i++)
                if (hiragana_counts(nnv_shapes_names[i]))
                    check(what, nnv_shapes_names[i], nnv(NULL, nnv_shapes_names[i], nnv_types[t], flags[f]),
                          nnv_expected[t][i]);
        }
    for (i = 0; i < ARRAYSIZE(compares); i++)
        check("DnsNameCompareEx_W", compares[i].left, compare(compares[i].left, compares[i].right, 0),
              compares[i].expected);
    for (i = 0; i < 2; i++)
    {
        const char *text = status(i ? 9560 : 0);
        if (!text || strcmp(text, "UNKNOWN"))
        {
            fprintf(out, "DnsStatusString: %s, XP UNKNOWN\n", text ? text : "(null)");
            failures++;
        }
    }
    {
        WCHAR *joined = NULL;
        NETSETUP_JOIN_STATUS type = NetSetupUnknownStatus;
        DWORD ret = NetGetJoinInformation(NULL, &joined, &type);
        DSROLE_PRIMARY_DOMAIN_INFO_BASIC *basic = NULL;
        BYTE *other = NULL;

        fprintf(out, "workgroup %ls\n", joined ? joined : L"(null)");
        check("NetGetJoinInformation", L"status", ret, 0);
        check("NetGetJoinInformation", L"type", type, NetSetupWorkgroupName);
        ret = DsRoleGetPrimaryDomainInformation(NULL, DsRolePrimaryDomainInfoBasic, (BYTE **)&basic);
        check("DsRoleGetPrimaryDomainInformation", L"1", ret, 0);
        if (!ret)
        {
            check("DsRoleGetPrimaryDomainInformation", L"role", basic->MachineRole, DsRole_RoleStandaloneWorkstation);
            if (!joined || !basic->DomainNameFlat || lstrcmpW(joined, basic->DomainNameFlat) || basic->DomainNameDns
                || basic->DomainForestName)
            {
                fprintf(out, "DsRoleGetPrimaryDomainInformation 1: %ls %ls %ls, XP the workgroup only\n",
                        basic->DomainNameFlat, basic->DomainNameDns, basic->DomainForestName);
                failures++;
            }
            DsRoleFreeMemory(basic);
        }
        for (i = 2; i <= 3; i++)
        {
            ret = DsRoleGetPrimaryDomainInformation(NULL, i, &other);
            check("DsRoleGetPrimaryDomainInformation", i == 2 ? L"2" : L"3", ret, 0);
            if (!ret)
            {
                check("DsRoleGetPrimaryDomainInformation", L"zeros", ((DWORD *)other)[0] | ((DWORD *)other)[1], 0);
                DsRoleFreeMemory(other);
            }
        }
        if (joined) NetApiBufferFree(joined);
    }
    fprintf(out, failures ? "FAIL\n" : "PASS\n");
    return failures != 0;
}
