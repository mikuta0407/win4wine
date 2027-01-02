/* Asking a Linux helper beside the calling DLL, as win4wine's network
 * provider (linuxnp.c) and share provider (linuxshare.c) do.
 *
 * Wine gives a Linux program neither its standard input nor its exit status:
 * the request, which may hold a password, goes into a file in the user's
 * runtime directory (/run/user/UID, which only they can enter), which the
 * helper deletes as soon as it has read it, and the answer comes back in
 * another (session/request.c's request_serve()).
 *
 * Only kernel32 and the C runtime. */
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* Wine's Unix code page, in which its Unix file names are. */
#define CP_UNIXCP 65010

/* How long a helper gets, unless it is given another time; its own limits are shorter. */
#define HELPER_MS 90000
/* What a helper answers at most: a list of shares. */
#define ANSWER_BYTES 65536

typedef char *(CDECL *unix_file_name)(const WCHAR *);

/* The Unix name of a Windows file, in the Unix code page, to be freed with
 * HeapFree; NULL if there is none. */
static char *unix_name(const WCHAR *path)
{
    unix_file_name get = (unix_file_name)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                                "wine_get_unix_file_name");

    return get ? get(path) : NULL;
}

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

/* Runs the helper NAME beside the Windows file BESIDE with REQUEST, and waits MS for it.
 * Returns 0 with what its answer says after "ok", lines of UTF-8, in REPLY, or
 * a Windows error. */
static DWORD run_helper_beside(const WCHAR *beside, const WCHAR *name, struct request *request, char *reply, size_t reply_size,
                               DWORD ms)
{
    static LONG serial;
    WCHAR script[MAX_PATH], path[MAX_PATH], answer[MAX_PATH], line[1024], *slash;
    char unix_path[128], unix_answer[136], *helper, *text, *second;
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    unsigned long uid;
    DWORD done, waited, size;
    HANDLE file;
    int length;

    if (wcslen(beside) >= MAX_PATH || !(slash = wcsrchr(wcscpy(script, beside), '\\')) ||
        slash + 1 - script + wcslen(name) >= MAX_PATH || !user_id(&uid))
        return ERROR_NO_NETWORK;
    wcscpy(slash + 1, name);

    snprintf(unix_path, sizeof(unix_path), "/run/user/%lu/win4wine-%lu-%lu-%ld", uid, GetCurrentProcessId(),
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
    if (!(helper = unix_name(script))) return ERROR_NO_NETWORK;
    length = _snwprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG \"");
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

    if (!(text = HeapAlloc(GetProcessHeap(), 0, ANSWER_BYTES))) return ERROR_NOT_ENOUGH_MEMORY;
    /* The answer is written in one piece, under its name when complete. */
    for (waited = 0, done = 0; !done && waited < ms; waited += 50, Sleep(50))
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

/* The same beside OWNER's file. */
static inline DWORD run_helper_for(HMODULE owner, const WCHAR *name, struct request *request, char *reply,
                                   size_t reply_size, DWORD ms)
{
    WCHAR file[MAX_PATH];
    DWORD size = GetModuleFileNameW(owner, file, MAX_PATH);

    if (!size || size >= MAX_PATH) return ERROR_NO_NETWORK;
    return run_helper_beside(file, name, request, reply, reply_size, ms);
}

static inline DWORD run_helper(HMODULE owner, const WCHAR *name, struct request *request, char *reply,
                               size_t reply_size)
{
    return run_helper_for(owner, name, request, reply, reply_size, HELPER_MS);
}
