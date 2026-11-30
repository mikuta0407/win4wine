/* Access lists of files and folders as Windows programs set and read them, for tests/file_acl.py
 * (plans/acl-overhaul.md, task 3). Not a pass or fail test: the driver decides what the answers mean.
 *
 * Reads commands from stdin, one per line, fields separated by tabs, and answers each with one line:
 * "ok", "ok<TAB>SDDL" (the DACL) or "error<TAB>CODE" (a Win32 error). Paths are Windows paths.
 *
 *   get PATH                      SetNamedSecurityInfo's view: GetNamedSecurityInfoW, as SDDL
 *   set PATH HOW SDDL             SetNamedSecurityInfoW with the list of SDDL; HOW is plain, protected or
 *                                 unprotected (PROTECTED_DACL_SECURITY_INFORMATION and so on)
 *   roundtrip PATH N              N times: get, then set that list with DACL_SECURITY_INFORMATION only;
 *                                 answers as get after the last
 *   reset PATH SDDL               TreeResetNamedSecurityInfoW with the tab's flags (protected, KeepExplicit
 *                                 FALSE, no progress function)
 *   mkdir PATH, create PATH       CreateDirectoryW; CreateFileW with CREATE_NEW, closed again
 *   hold PATH, holdget, close     a handle with READ_CONTROL on PATH (backup semantics) kept open;
 *                                 holdget is GetSecurityInfo on it, as get
 *   quit                          ends
 *
 * Built as file-acl-test.exe:
 *   compile "$out/file-acl-test.exe" -municode "$root/tests/file-acl.c" -ladvapi32
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static HANDLE held = INVALID_HANDLE_VALUE;
static wchar_t line[65536];  /* a list of 200 entries is about 8000 characters */

static void reply(DWORD err, const wchar_t *text)
{
    if (err)
        fwprintf(stdout, L"error\t%lu\n", (unsigned long)err);
    else if (text)
        fwprintf(stdout, L"ok\t%ls\n", text);
    else
        fwprintf(stdout, L"ok\n");
    fflush(stdout);
}

/* Answers with the DACL of SD as SDDL, and frees SD. */
static void answer_sd(DWORD err, PSECURITY_DESCRIPTOR sd)
{
    wchar_t *text = NULL;
    if (!err && sd && !ConvertSecurityDescriptorToStringSecurityDescriptorW(sd, SDDL_REVISION_1,
            DACL_SECURITY_INFORMATION, &text, NULL))
        err = GetLastError();
    if (!err && !text)
        err = ERROR_INVALID_DATA;
    reply(err, text);
    if (text)
        LocalFree(text);
    if (sd)
        LocalFree(sd);
}

/* The DACL of an SDDL string. SD is LocalAlloc'ed: free it with LocalFree once DACL is used. */
static DWORD dacl_from_sddl(const wchar_t *sddl, PSECURITY_DESCRIPTOR *sd, PACL *dacl)
{
    BOOL present = FALSE, defaulted = FALSE;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, sd, NULL))
        return GetLastError();
    if (!GetSecurityDescriptorDacl(*sd, &present, dacl, &defaulted)) {
        DWORD err = GetLastError();
        LocalFree(*sd);
        *sd = NULL;
        return err;
    }
    if (!present)
        *dacl = NULL;
    return ERROR_SUCCESS;
}

static void do_get(const wchar_t *path)
{
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD err = GetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
        NULL, NULL, NULL, NULL, &sd);
    answer_sd(err, sd);
}

static void do_set(const wchar_t *path, const wchar_t *how, const wchar_t *sddl)
{
    SECURITY_INFORMATION info = DACL_SECURITY_INFORMATION;
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL dacl = NULL;
    DWORD err;

    if (!wcscmp(how, L"protected"))
        info |= PROTECTED_DACL_SECURITY_INFORMATION;
    else if (!wcscmp(how, L"unprotected"))
        info |= UNPROTECTED_DACL_SECURITY_INFORMATION;
    else if (wcscmp(how, L"plain")) {
        reply(ERROR_INVALID_PARAMETER, NULL);
        return;
    }
    err = dacl_from_sddl(sddl, &sd, &dacl);
    if (!err)
        err = SetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, info, NULL, NULL, dacl, NULL);
    if (sd)
        LocalFree(sd);
    reply(err, NULL);
}

static void do_roundtrip(const wchar_t *path, long n)
{
    long i;
    DWORD err = ERROR_SUCCESS;
    for (i = 0; i < n && !err; i++) {
        PSECURITY_DESCRIPTOR sd = NULL;
        PACL dacl = NULL;
        BOOL present = FALSE, defaulted = FALSE;
        err = GetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
            NULL, NULL, NULL, NULL, &sd);
        if (!err && !GetSecurityDescriptorDacl(sd, &present, &dacl, &defaulted))
            err = GetLastError();
        if (!err)
            err = SetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                NULL, NULL, present ? dacl : NULL, NULL);
        if (sd)
            LocalFree(sd);
    }
    if (err) {
        reply(err, NULL);
        return;
    }
    do_get(path);
}

static void do_reset(const wchar_t *path, const wchar_t *sddl)
{
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL dacl = NULL;
    DWORD err = dacl_from_sddl(sddl, &sd, &dacl);
    if (!err)
        err = TreeResetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT,
            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
            NULL, NULL, dacl, NULL, FALSE, NULL, ProgressInvokeNever, NULL);
    if (sd)
        LocalFree(sd);
    reply(err, NULL);
}

static void do_create(const wchar_t *path, int folder)
{
    DWORD err = ERROR_SUCCESS;
    if (folder) {
        if (!CreateDirectoryW(path, NULL))
            err = GetLastError();
    } else {
        HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
        if (file == INVALID_HANDLE_VALUE)
            err = GetLastError();
        else
            CloseHandle(file);
    }
    reply(err, NULL);
}

static void do_hold(const wchar_t *path)
{
    HANDLE handle;
    DWORD err = ERROR_SUCCESS;
    if (held != INVALID_HANDLE_VALUE)
        CloseHandle(held);
    held = INVALID_HANDLE_VALUE;
    handle = CreateFileW(path, READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (handle == INVALID_HANDLE_VALUE)
        err = GetLastError();
    else
        held = handle;
    reply(err, NULL);
}

static void do_holdget(void)
{
    PSECURITY_DESCRIPTOR sd = NULL;
    DWORD err = held == INVALID_HANDLE_VALUE ? ERROR_INVALID_HANDLE :
        GetSecurityInfo(held, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, NULL, NULL, &sd);
    answer_sd(err, sd);
}

static void do_close(void)
{
    if (held != INVALID_HANDLE_VALUE)
        CloseHandle(held);
    held = INVALID_HANDLE_VALUE;
    reply(ERROR_SUCCESS, NULL);
}

/* Splits LINE in place at its tabs: at most MAX fields. Returns their number. */
static int split(wchar_t *text, wchar_t **fields, int max)
{
    int n = 0;
    wchar_t *p = text;
    fields[n++] = p;
    while (n < max && (p = wcschr(p, L'\t')) != NULL) {
        *p++ = L'\0';
        fields[n++] = p;
    }
    return n;
}

/* Runs one command. Returns 0 for quit. */
static int dispatch(int n, wchar_t **f)
{
    if (n < 1)
        return 1;
    if (!wcscmp(f[0], L"quit"))
        return 0;
    if (!wcscmp(f[0], L"get") && n == 2)
        do_get(f[1]);
    else if (!wcscmp(f[0], L"set") && n == 4)
        do_set(f[1], f[2], f[3]);
    else if (!wcscmp(f[0], L"roundtrip") && n == 3)
        do_roundtrip(f[1], wcstol(f[2], NULL, 10));
    else if (!wcscmp(f[0], L"reset") && n == 3)
        do_reset(f[1], f[2]);
    else if (!wcscmp(f[0], L"mkdir") && n == 2)
        do_create(f[1], 1);
    else if (!wcscmp(f[0], L"create") && n == 2)
        do_create(f[1], 0);
    else if (!wcscmp(f[0], L"hold") && n == 2)
        do_hold(f[1]);
    else if (!wcscmp(f[0], L"holdget") && n == 1)
        do_holdget();
    else if (!wcscmp(f[0], L"close") && n == 1)
        do_close();
    else
        reply(ERROR_INVALID_FUNCTION, NULL);
    return 1;
}

int wmain(int argc, wchar_t **argv)
{
    wchar_t *fields[4];
    size_t len;
    (void)argc;
    (void)argv;
    while (fgetws(line, (int)(sizeof(line) / sizeof(line[0])), stdin)) {
        len = wcslen(line);
        while (len && (line[len - 1] == L'\n' || line[len - 1] == L'\r'))
            line[--len] = L'\0';
        if (!dispatch(split(line, fields, 4), fields))
            break;
    }
    if (held != INVALID_HANDLE_VALUE)
        CloseHandle(held);
    return 0;
}
