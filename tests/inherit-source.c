/* Where a folder's access rights come from, as XP's Sharing tab asks for a
 * folder that looks private (GetInheritanceSourceW, Wine patch advapi32-inheritance-source):
 *
 *   inherit-source-test.exe
 *
 * Makes C:\inherit-probe with a folder, a folder in that one and a file, gives
 * them access lists and removes them again. First it checks that a new folder
 * gives Administrators access, as XP's tab needs for one that is not private
 * (patch server-external-folder-admins). Prints PASS or FAIL for each check;
 * the exit code is the number of failures. Holds on a real XP too. In Wine it
 * needs the XP session, whose server keeps access lists (patch server-external-stored-dacl). */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <aclapi.h>
#include <stdio.h>
#include <wchar.h>

#define TOP L"C:\\inherit-probe"
#define CHILD TOP L"\\child"
#define GRAND CHILD L"\\grand"
#define DOCUMENT CHILD L"\\file.txt"

static GENERIC_MAPPING mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
static BYTE world[SECURITY_MAX_SID_SIZE], users[SECURITY_MAX_SID_SIZE], guests[SECURITY_MAX_SID_SIZE];
static BYTE user_buffer[256];
static PSID user;
static int failures;

static void check(int ok, const char *what, DWORD value)
{
    printf("%s %s (%lu)\n", ok ? "PASS" : "FAIL", what, value);
    if (!ok) failures++;
}

/* Gives PATH the COUNT entries of its own, with or without its folder's. */
static DWORD set_list(const WCHAR *path, BOOL protect, DWORD count, const PSID *sids,
                      const DWORD *masks, DWORD flags)
{
    static DWORD buffer[128];
    ACL *acl = (ACL *)buffer;
    DWORD i;

    InitializeAcl(acl, sizeof(buffer), ACL_REVISION);
    for (i = 0; i < count; i++) AddAccessAllowedAceEx(acl, ACL_REVISION, flags, masks[i], sids[i]);
    return SetNamedSecurityInfoW((WCHAR *)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION |
        (protect ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION),
        NULL, NULL, acl, NULL);
}

static BOOL same_folder(const WCHAR *a, const WCHAR *b)
{
    size_t length;

    if (!a) return FALSE;
    length = wcslen(a);
    if (length && a[length - 1] == '\\') length--;
    return length == wcslen(b) && !_wcsnicmp(a, b, length);
}

/* The two entries that only TOP has come to PATH from TOP, GENERATION folders
 * up, and the object's own entry from nowhere. What else PATH inherits depends
 * on the folders above TOP. */
static void sources(const WCHAR *path, BOOL container, LONG generation, const char *what)
{
    PSECURITY_DESCRIPTOR sd = NULL;
    INHERITED_FROMW from[16];
    DWORD error, i, marked = 0, own = 0, wrong = 0;
    ACL *acl = NULL;

    error = GetNamedSecurityInfoW((WCHAR *)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                  NULL, NULL, &acl, NULL, &sd);
    if (error || !acl || acl->AceCount > 16) { check(0, what, error); return; }
    error = GetInheritanceSourceW((WCHAR *)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, container,
                                  NULL, 0, acl, NULL, &mapping, from);
    if (error) { check(0, what, error); LocalFree(sd); return; }
    for (i = 0; i < acl->AceCount; i++)
    {
        ACCESS_ALLOWED_ACE *ace;

        GetAce(acl, i, (void **)&ace);
        if (!(ace->Header.AceFlags & INHERITED_ACE))
        {
            own++;
            if (from[i].GenerationGap || from[i].AncestorName) wrong++;
        }
        else if (EqualSid(&ace->SidStart, users) || EqualSid(&ace->SidStart, guests))
        {
            marked++;
            if (from[i].GenerationGap != generation || !same_folder(from[i].AncestorName, TOP)) wrong++;
        }
        printf("     ace %lu flags %#x: gap %ld from %ls\n", i, ace->Header.AceFlags,
               from[i].GenerationGap, from[i].AncestorName ? from[i].AncestorName : L"-");
    }
    check(marked == 2 && own >= 1 && !wrong, what, wrong);
    check(!FreeInheritedFromArray(from, acl->AceCount, NULL), "the names are freed", 0);
    LocalFree(sd);
}

/* Whether PATH's list lets Administrators do anything. */
static BOOL admins_may(const WCHAR *path)
{
    BYTE admins[SECURITY_MAX_SID_SIZE];
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD size = sizeof(admins), i;
    BOOL may = FALSE;
    ACL *acl = NULL;

    CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, admins, &size);
    if (GetNamedSecurityInfoW((WCHAR *)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              NULL, NULL, &acl, NULL, &sd)) return FALSE;
    for (i = 0; acl && i < acl->AceCount; i++)
    {
        ACCESS_ALLOWED_ACE *ace;

        if (GetAce(acl, i, (void **)&ace) && ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            ace->Mask && EqualSid(&ace->SidStart, admins)) may = TRUE;
    }
    LocalFree(sd);
    return may;
}

int main(void)
{
    static DWORD buffer[32];
    ACL *acl = (ACL *)buffer;
    INHERITED_FROMW from[1] = {{0, NULL}};
    DWORD size = sizeof(world), length, masks[3], error;
    PSID sids[3];
    HANDLE token, file;

    CreateWellKnownSid(WinWorldSid, NULL, world, &size);
    size = sizeof(users);
    CreateWellKnownSid(WinBuiltinUsersSid, NULL, users, &size);
    size = sizeof(guests);
    CreateWellKnownSid(WinBuiltinGuestsSid, NULL, guests, &size);
    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token);
    GetTokenInformation(token, TokenUser, user_buffer, sizeof(user_buffer), &length);
    user = ((TOKEN_USER *)user_buffer)->User.Sid;

    CreateDirectoryW(TOP, NULL);
    CreateDirectoryW(CHILD, NULL);
    CreateDirectoryW(GRAND, NULL);
    file = CreateFileW(DOCUMENT, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CloseHandle(file);
    check(admins_may(TOP), "a new folder gives Administrators access", 0);

    sids[0] = user; sids[1] = users; sids[2] = guests;
    masks[0] = FILE_ALL_ACCESS;
    masks[1] = FILE_GENERIC_READ;
    masks[2] = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
    error = set_list(TOP, TRUE, 3, sids, masks, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE);
    check(!error, "the top folder gets its list", error);
    sids[0] = world; masks[0] = FILE_GENERIC_READ;
    error = set_list(CHILD, FALSE, 1, sids, masks, 0);
    check(!error, "the folder in it gets an entry of its own", error);
    error = set_list(GRAND, FALSE, 1, sids, masks, 0);
    check(!error, "the folder in that one too", error);
    error = set_list(DOCUMENT, FALSE, 1, sids, masks, 0);
    check(!error, "and the file", error);

    sources(CHILD, TRUE, 1, "a folder's entries come from the folder above");
    sources(GRAND, TRUE, 2, "or from the one two above");
    sources(DOCUMENT, FALSE, 2, "a file's too");

    /* An entry said to be inherited that no folder above has. */
    InitializeAcl(acl, sizeof(buffer), ACL_REVISION);
    AddAccessAllowedAceEx(acl, ACL_REVISION, INHERITED_ACE, FILE_GENERIC_WRITE, world);
    error = GetInheritanceSourceW((WCHAR *)CHILD, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, TRUE,
                                  NULL, 0, acl, NULL, &mapping, from);
    check(!error && from[0].GenerationGap == -1 && !from[0].AncestorName,
          "an entry no folder above has is from nowhere", error ? error : (DWORD)from[0].GenerationGap);

    DeleteFileW(DOCUMENT);
    RemoveDirectoryW(GRAND);
    RemoveDirectoryW(CHILD);
    RemoveDirectoryW(TOP);
    return failures;
}
