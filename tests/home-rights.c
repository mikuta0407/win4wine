/* Whether the user's home folder can be opened to others (Wine patch server-external-home-closed).
 * XP's Sharing tab gives Everyone rights on a folder even when the share is
 * refused, and sshd takes no keys from a home folder that others may write to,
 * nor from one its group may write to when the group has other members.
 *
 *   home-rights-test.exe H:\ Z:\home\NAME     (names of the home folder)
 *
 * Adds Everyone to the access list of each, which must be refused, and to that
 * of a new folder in it, which must not. Prints PASS or FAIL for each check;
 * the exit code is the number of failures. Needs the XP session's server, the
 * home folder closed to others (mode 0700), and no file home-rights-probe in
 * it. WITHOUT THE PATCH IT OPENS THE HOME FOLDER: run it only in a container or
 * virtual machine, and "chmod 700" the home folder there if it fails. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <aclapi.h>
#include <stdio.h>
#include <wchar.h>

static int failures;

static void check(BOOL ok, const char *what, const WCHAR *path, DWORD value)
{
    printf("%s %s: %ls (%lu)\n", ok ? "PASS" : "FAIL", what, path, value);
    if (!ok) failures++;
}

/* Gives Everyone full control of PATH, beside what its list has. */
static DWORD open_up(WCHAR *path)
{
    BYTE world[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof(world), ret;
    PSECURITY_DESCRIPTOR sd = NULL;
    EXPLICIT_ACCESSW entry = {0};
    ACL *old, *acl = NULL;

    if (!CreateWellKnownSid(WinWorldSid, NULL, world, &size)) return GetLastError();
    if ((ret = GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &old, NULL, &sd)))
        return ret;
    entry.grfAccessPermissions = FILE_ALL_ACCESS;
    entry.grfAccessMode = GRANT_ACCESS;
    entry.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    entry.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    entry.Trustee.ptstrName = (WCHAR *)world;
    if (!(ret = SetEntriesInAclW(1, &entry, old, &acl)))
        ret = SetNamedSecurityInfoW(path, SE_FILE_OBJECT,
                                    DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                    NULL, NULL, acl, NULL);
    LocalFree(acl);
    LocalFree(sd);
    return ret;
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR folder[MAX_PATH];
    DWORD ret;
    int i;

    if (argc < 2)
    {
        printf("home-rights-test.exe HOME...\n");
        return 1;
    }
    for (i = 1; i < argc; i++)
    {
        size_t length = wcslen(argv[i]);

        ret = open_up(argv[i]);
        check(ret == ERROR_ACCESS_DENIED, "the home folder stays closed", argv[i], ret);

        if (!length || length > MAX_PATH - 32) continue;
        wcscpy(folder, argv[i]);
        if (folder[length - 1] != '\\') wcscat(folder, L"\\");
        wcscat(folder, L"home-rights-probe");
        if (!CreateDirectoryW(folder, NULL))
        {
            check(FALSE, "make a folder in it", folder, GetLastError());
            continue;
        }
        ret = open_up(folder);
        check(!ret, "a folder in it can be opened", folder, ret);
        RemoveDirectoryW(folder);
    }
    return failures;
}
