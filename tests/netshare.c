/* Folder sharing as XP's Sharing tab (ntshrui.dll) does it: shares through
 * netapi32 (Wine patch netapi32-local-shares) and win4wine's share provider
 * (xp-explorer/helpers/linuxshare.c), the firewall it asks about (hnetcfg-no-firewall-services),
 * the access it reads from a security descriptor (advapi32-effective-rights) and the class it asks
 * whether guests may come in. Needs the XP session with Samba set up
 * (session/samba-setup.c):
 *
 *   netshare-test.exe
 *
 * Shares C:\netshare-probe as "w4w probe" and removes it again; Samba is
 * started, and stopped unless something else is shared. Prints PASS or FAIL for
 * each check; the exit code is the number of failures. The checks of Wine's own
 * functions (names, firewall, effective rights) hold on a real XP too. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <lm.h>
#include <aclapi.h>
#include <netfw.h>
#include <stdio.h>
#include <string.h>

#define NAME L"w4w probe"
#define FOLDER L"C:\\netshare-probe"
#define NAMETYPE_SHARE 9

static const GUID class_firewall = {0x304ce942, 0x6e39, 0x40d8, {0x94, 0x3a, 0xb9, 0x13, 0xc4, 0x0c, 0x9c, 0xd4}};
static const GUID iid_firewall = {0xf7898af5, 0xcac4, 0x4632, {0xa2, 0xec, 0xda, 0x06, 0xe5, 0x11, 0x1a, 0xf2}};
static const GUID class_machine = {0x60664caf, 0xaf0d, 0x0005, {0xa3, 0x00, 0x5c, 0x7d, 0x25, 0xff, 0x22, 0xa0}};
static const GUID iid_machine = {0x60664caf, 0xaf0d, 0x1005, {0xa3, 0x00, 0x5c, 0x7d, 0x25, 0xff, 0x22, 0xa0}};

static int failures;
static BYTE world[SECURITY_MAX_SID_SIZE];

static void check(int ok, const char *what, DWORD value)
{
    printf("%s %s (%lu)\n", ok ? "PASS" : "FAIL", what, value);
    if (!ok) failures++;
}

/* A self-relative descriptor that gives Everyone MASK. */
static PSECURITY_DESCRIPTOR descriptor(DWORD mask, BYTE *buffer, DWORD size)
{
    static DWORD acl_buffer[24];
    ACL *acl = (ACL *)acl_buffer;
    SECURITY_DESCRIPTOR absolute;

    InitializeAcl(acl, sizeof(acl_buffer), ACL_REVISION);
    AddAccessAllowedAce(acl, ACL_REVISION, mask, world);
    InitializeSecurityDescriptor(&absolute, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&absolute, TRUE, acl, FALSE);
    return MakeSelfRelativeSD(&absolute, buffer, &size) ? buffer : NULL;
}

/* What DESCRIPTOR gives SID; ~0 if that cannot be told. */
static DWORD rights(PSECURITY_DESCRIPTOR sd, PSID sid)
{
    BOOL present, defaulted;
    ACCESS_MASK mask = 0;
    TRUSTEEW trustee;
    ACL *acl;

    if (!sd || !GetSecurityDescriptorDacl(sd, &present, &acl, &defaulted) || !present) return ~0u;
    BuildTrusteeWithSidW(&trustee, sid);
    return GetEffectiveRightsFromAclW(acl, &trustee, &mask) ? ~0u : mask;
}

/* Whether the list of shares at level 502 holds ours; its access into *MASK. */
static BOOL listed(DWORD *mask, WCHAR *path)
{
    SHARE_INFO_502 *shares = NULL;
    DWORD count = 0, total, i;
    BOOL found = FALSE;

    if (NetShareEnum(NULL, 502, (BYTE **)&shares, MAX_PREFERRED_LENGTH, &count, &total, NULL)) return FALSE;
    for (i = 0; i < count; i++)
    {
        if (_wcsicmp(shares[i].shi502_netname, NAME)) continue;
        found = TRUE;
        if (mask) *mask = rights(shares[i].shi502_security_descriptor, world);
        if (path) wcscpy(path, shares[i].shi502_path);
    }
    NetApiBufferFree(shares);
    return found;
}

/* The text of our usershare file contains NEEDLE. */
static BOOL usershare_says(const char *needle)
{
    char text[2048] = {0};
    DWORD done = 0;
    HANDLE file = CreateFileW(L"Z:\\var\\lib\\samba\\usershares\\" NAME, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, 0, NULL);

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(file, text, sizeof(text) - 1, &done, NULL);
    CloseHandle(file);
    return strstr(text, needle) != NULL;
}

static void check_access(void)
{
    static BYTE buffer[256];
    BYTE guests[SECURITY_MAX_SID_SIZE], acl_buffer[256];
    DWORD size = sizeof(guests), mask;
    ACL *acl = (ACL *)acl_buffer;
    TRUSTEEW trustee;
    ACCESS_MASK granted = 0;

    CreateWellKnownSid(WinBuiltinGuestsSid, NULL, guests, &size);
    mask = rights(descriptor(FILE_GENERIC_READ, buffer, sizeof(buffer)), world);
    check(mask == FILE_GENERIC_READ, "effective rights: Everyone's entry", mask);
    mask = rights(descriptor(FILE_ALL_ACCESS, buffer, sizeof(buffer)), guests);
    check(mask == FILE_ALL_ACCESS, "effective rights: also another trustee's", mask);
    InitializeAcl(acl, sizeof(acl_buffer), ACL_REVISION);
    AddAccessDeniedAce(acl, ACL_REVISION, FILE_WRITE_DATA, guests);
    AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, world);
    BuildTrusteeWithSidW(&trustee, guests);
    mask = GetEffectiveRightsFromAclW(acl, &trustee, &granted);
    check(!mask && granted == (FILE_ALL_ACCESS & ~FILE_WRITE_DATA), "effective rights: a denial first", granted);
}

static void check_firewall(void)
{
    INetFwMgr *manager = NULL;
    INetFwPolicy *policy = NULL;
    INetFwProfile *profile = NULL;
    INetFwServices *services = NULL;
    INetFwService *service = NULL;
    VARIANT_BOOL enabled = VARIANT_FALSE;
    NET_FW_SCOPE scope = 99;
    HRESULT hr;

    hr = CoCreateInstance(&class_firewall, NULL, CLSCTX_INPROC_SERVER, &iid_firewall, (void **)&manager);
    if (SUCCEEDED(hr)) hr = INetFwMgr_get_LocalPolicy(manager, &policy);
    if (SUCCEEDED(hr)) hr = INetFwPolicy_get_CurrentProfile(policy, &profile);
    if (SUCCEEDED(hr)) hr = INetFwProfile_get_Services(profile, &services);
    if (SUCCEEDED(hr)) hr = INetFwServices_Item(services, NET_FW_SERVICE_FILE_AND_PRINT, &service);
    if (SUCCEEDED(hr)) hr = INetFwService_get_Enabled(service, &enabled);
    check(hr == S_OK && enabled == VARIANT_TRUE, "the firewall allows file and printer sharing", hr);
    if (service) hr = INetFwService_get_Scope(service, &scope);
    check(hr == S_OK && scope < NET_FW_SCOPE_MAX, "and tells its scope", scope);
}

/* Shell.LocalMachine's isGuestEnabled, the ninth method (IDispatch's seven,
 * then MachineName). */
static void check_guests(void)
{
    typedef HRESULT (WINAPI *guest_enabled)(IUnknown *, int, VARIANT_BOOL *);
    VARIANT_BOOL enabled = VARIANT_FALSE;
    IUnknown *machine = NULL;
    HRESULT hr = CoCreateInstance(&class_machine, NULL, CLSCTX_INPROC_SERVER, &iid_machine, (void **)&machine);

    check(hr == S_OK, "Shell.LocalMachine", hr);
    if (hr != S_OK) return;
    hr = ((guest_enabled)(*(void ***)machine)[8])(machine, 1, &enabled);
    check(hr == S_OK && enabled == VARIANT_TRUE, "guests may come in", hr);
    IUnknown_Release(machine);
}

int main(void)
{
    typedef DWORD (WINAPI *name_validate)(const WCHAR *, WCHAR *, DWORD, DWORD);
    name_validate validate = (name_validate)(void *)GetProcAddress(LoadLibraryW(L"netapi32.dll"),
                                                                   "I_NetNameValidate");
    static BYTE read_only[256], full[256];
    DWORD size = sizeof(world), r, mask = 0, count = 0, total;
    SHARE_INFO_502 info = {0}, *got = NULL;
    SHARE_INFO_1004 remark = {(WCHAR *)L"changed comment"};
    SHARE_INFO_1501 access = {0};
    WCHAR path[MAX_PATH] = L"";
    void *buffer = NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    CreateWellKnownSid(WinWorldSid, NULL, world, &size);
    CoInitialize(NULL);

    r = validate(NULL, (WCHAR *)L"Holiday Photos", NAMETYPE_SHARE, 0);
    check(r == NERR_Success, "a share's name", r);
    r = validate(NULL, (WCHAR *)L"a/b", NAMETYPE_SHARE, 0);
    check(r != NERR_Success, "a slash is none", r);
    r = validate(NULL, (WCHAR *)L"", NAMETYPE_SHARE, 0);
    check(r != NERR_Success, "nor is nothing", r);
    check_access();
    check_firewall();
    check_guests();

    NetShareDel(NULL, (WCHAR *)NAME, 0);  /* left by an earlier run */
    CreateDirectoryW(FOLDER, NULL);
    info.shi502_netname = (WCHAR *)NAME;
    info.shi502_type = STYPE_DISKTREE;
    info.shi502_remark = (WCHAR *)L"a probe";
    info.shi502_path = (WCHAR *)FOLDER;
    info.shi502_security_descriptor = descriptor(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, read_only,
                                                 sizeof(read_only));
    r = NetShareAdd(NULL, 502, (BYTE *)&info, NULL);
    check(r == NERR_Success, "share a folder", r);
    check(listed(&mask, path), "listed", 0);
    check(!_wcsicmp(path, FOLDER), "with the path it was shared by", 0);
    check(!(mask & FILE_WRITE_DATA) && (mask & FILE_READ_DATA), "for reading", mask);
    check(usershare_says("usershare_acl=S-1-1-0:R") && usershare_says("guest_ok=y"), "a usershare for guests", 0);
    r = NetShareAdd(NULL, 502, (BYTE *)&info, NULL);
    check(r == NERR_DuplicateShare, "not twice", r);

    r = NetShareGetInfo(NULL, (WCHAR *)L"W4W PROBE", 502, (BYTE **)&got);
    check(!r && !wcscmp(got->shi502_remark, L"a probe") && got->shi502_type == STYPE_DISKTREE,
          "its description, by a name in any case", r);
    NetApiBufferFree(got);
    r = NetShareSetInfo(NULL, (WCHAR *)NAME, 1004, (BYTE *)&remark, NULL);
    check(r == NERR_Success && usershare_says("comment=changed comment") && usershare_says(":R"),
          "change the comment alone", r);
    access.shi1501_security_descriptor = descriptor(FILE_ALL_ACCESS, full, sizeof(full));
    r = NetShareSetInfo(NULL, (WCHAR *)NAME, 1501, (BYTE *)&access, NULL);
    check(r == NERR_Success && listed(&mask, NULL) && (mask & FILE_WRITE_DATA) && usershare_says(":F"),
          "let visitors change files", r);

    r = NetConnectionEnum(NULL, (WCHAR *)NAME, 1, (BYTE **)&buffer, MAX_PREFERRED_LENGTH, &count, &total, NULL);
    check(!r && !count, "nobody connected", r);
    r = NetShareDel(NULL, (WCHAR *)NAME, 0);
    check(r == NERR_Success && !listed(NULL, NULL), "stop sharing", r);
    r = NetShareDel(NULL, (WCHAR *)NAME, 0);
    check(r == NERR_NetNameNotFound, "stop again", r);
    r = NetShareGetInfo(NULL, (WCHAR *)NAME, 502, (BYTE **)&got);
    check(r == NERR_NetNameNotFound, "nothing to describe", r);
    info.shi502_path = (WCHAR *)L"C:\\netshare-nowhere";
    r = NetShareAdd(NULL, 502, (BYTE *)&info, NULL);
    check(r == NERR_UnknownDevDir, "a folder that is not there", r);
    info.shi502_path = (WCHAR *)FOLDER;
    info.shi502_netname = (WCHAR *)L"bad%name";
    r = NetShareAdd(NULL, 502, (BYTE *)&info, NULL);
    check(r == ERROR_INVALID_NAME, "a name Samba refuses", r);

    RemoveDirectoryW(FOLDER);
    printf("%d failures\n", failures);
    return failures;
}
