/*
 * What the Task Managers of Windows itself rely on: a taskmgr.exe that is not
 * Wine's gets the Linux processes among the others, with their own ids, and
 * opens and ends them as it does Windows processes. Other programs do not see
 * them. (This program runs itself again under that name.)
 *
 * Without the external shell (WIN4WINE_EXTERNAL_SHELL) no program does.
 */
#include <windows.h>
#include <stdio.h>

typedef struct
{
    ULONG NextEntryOffset, ThreadCount;
    LARGE_INTEGER PrivateWorkingSet;
    ULONG Reserved[2];
    ULONGLONG CycleTime;
    LARGE_INTEGER CreateTime, UserTime, KernelTime;
    USHORT Length, MaximumLength;
    WCHAR *Name;
    LONG BasePriority;
    HANDLE Id, ParentId;
    ULONG HandleCount, SessionId;
} PROCESS;

typedef struct { LARGE_INTEGER BootTime, SystemTime, Bias; ULONG Zone, Reserved; ULONGLONG BootBias, SleepBias; } TIMES;
typedef struct { ULONG Version, Magic, Class; void *Data; ULONG Length; } SUPERFETCH;
typedef struct { ULONG Version, Size, Nodes; ULONGLONG Node, Low, Medium, High, Free, Modified; } MEMORY_LISTS;

static LONG (WINAPI *query)(int, void *, ULONG, ULONG *);
static unsigned failures;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

/* The process NAME; its start and session too. */
static DWORD find(const WCHAR *name, PROCESS *found)
{
    ULONG size = 0x20000, length;
    BYTE *buffer;
    PROCESS *process;
    DWORD id = 0;
    LONG status;
    for (;;)
    {
        buffer = malloc(size);
        status = query(5, buffer, size, &length);
        if (status != (LONG)0xC0000004) break;
        free(buffer);
        size = length + 0x2000;
    }
    for (process = (PROCESS *)buffer; !status; process = (PROCESS *)((BYTE *)process + process->NextEntryOffset))
    {
        if (process->Name && !wcscmp(process->Name, name))
        {
            id = (DWORD)(DWORD_PTR)process->Id;
            *found = *process;
            break;
        }
        if (!process->NextEntryOffset) break;
    }
    free(buffer);
    return id;
}

static int task_manager(const WCHAR *name)
{
    PROCESS process, self;
#ifdef _WIN64
    SUPERFETCH request = {45, 0x6b756843, 16, NULL, 64};
    MEMORY_LISTS lists[1] = {{0}};
    MEMORYSTATUSEX memory = {.dwLength = sizeof(memory)};
    SYSTEM_INFO system;
#endif
    TIMES times;
    ULONGLONG up;
    HANDLE handle;
    WCHAR path[MAX_PATH];
    DWORD id = find(name, &process), other, size;
    unsigned i;

    check(id && find(L"taskmgr.exe", &self) == GetCurrentProcessId(), "Linux and Windows processes are in the list");
    check(process.SessionId == self.SessionId, "the user's are in the user's session");
    check(process.PrivateWorkingSet.QuadPart > 0 && self.PrivateWorkingSet.QuadPart > 0, "with their private memory");
    check(llabs(process.CreateTime.QuadPart - self.CreateTime.QuadPart) < 600000000, "and the time they started");

    handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, id);
    check(handle != NULL, "it can be opened");
    size = ARRAYSIZE(path);
    check(!QueryFullProcessImageNameW(handle, 0, path, &size), "it has no Windows program");
    check(TerminateProcess(handle, 1), "ended it");
    CloseHandle(handle);
    for (i = 0; i < 30 && find(name, &process); ++i) Sleep(100);
    check(i < 30, "it is gone");
    check(!OpenProcess(PROCESS_TERMINATE, FALSE, id), "and cannot be opened any more");

    other = find(L"systemd", &process);
    if (!other) other = find(L"init", &process);
    if (other && !process.SessionId)
        check(!OpenProcess(PROCESS_TERMINATE, FALSE, other) && GetLastError() == ERROR_ACCESS_DENIED,
              "the system's are refused");
    other = find(L"wineserver", &process);
    handle = OpenProcess(PROCESS_TERMINATE, FALSE, other);
    check(other && !TerminateProcess(handle, 1) && GetLastError() == ERROR_ACCESS_DENIED, "and so is wineserver");
    if (handle) CloseHandle(handle);

#ifdef _WIN64  /* only Windows 7's asks for it, which is 64-bit here */
    GetSystemInfo(&system);
    GlobalMemoryStatusEx(&memory);
    request.Data = lists;
    request.Length = sizeof(lists);
    check(!query(79, &request, sizeof(request), &size) && lists[0].Nodes == 1 && lists[0].Free &&
          (lists[0].Free + lists[0].Medium) * system.dwPageSize <= memory.ullTotalPhys, "cached and free memory");
#endif
    check(!query(3, &times, sizeof(times), NULL), "the time of day");
    up = (times.SystemTime.QuadPart - times.BootTime.QuadPart) / 10000;
    check(up + 5000 > GetTickCount64(), "the up time is the computer's");
    printf("%u failures\n", failures);
    return failures != 0;
}

int main(void)
{
    static const WCHAR started[] = L"w4w-linux-task-test";
    WCHAR directory[MAX_PATH], self[MAX_PATH], program[MAX_PATH], copy[MAX_PATH], command[MAX_PATH + 64];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION information, linux_process;
    PROCESS process;
    DWORD code = 1;

    setvbuf(stdout, NULL, _IONBF, 0);
    query = (void *)GetProcAddress(GetModuleHandleW(L"ntdll"), "NtQuerySystemInformation");
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if (!lstrcmpiW(wcsrchr(self, '\\') + 1, L"taskmgr.exe")) return task_manager(started);
    if (!GetEnvironmentVariableW(L"WIN4WINE_EXTERNAL_SHELL", copy, MAX_PATH))
    {
        printf("no external shell: skipped\n");
        return 0;
    }
    GetTempPathW(MAX_PATH, directory);
    lstrcatW(directory, L"w4w-task-manager");
    CreateDirectoryW(directory, NULL);
    swprintf(copy, MAX_PATH, L"%ls\\taskmgr.exe", directory);
    swprintf(program, MAX_PATH, L"\\\\?\\unix\\tmp\\%ls", started);
    CopyFileW(self, copy, FALSE);

    /* through a shell, as a copy made here would not be executable */
    swprintf(command, ARRAYSIZE(command), L"sh -c \"cp /bin/sleep /tmp/%ls && exec /tmp/%ls 60\"", started, started);
    check(CreateProcessW(L"\\\\?\\unix\\bin\\sh", command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &linux_process), "started a Linux program");
    Sleep(700);
    check(!find(started, &process) && find(L"wineserver", &process) == 0, "this program sees no Linux processes");
    swprintf(command, ARRAYSIZE(command), L"\"%ls\"", copy);
    if (CreateProcessW(copy, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &information))
    {
        WaitForSingleObject(information.hProcess, 30000);
        GetExitCodeProcess(information.hProcess, &code);
        CloseHandle(information.hProcess);
        CloseHandle(information.hThread);
    }
    check(!code, "a taskmgr.exe does");
    Sleep(200);
    DeleteFileW(copy);
    DeleteFileW(program);
    RemoveDirectoryW(directory);
    printf("%u failures\n", failures);
    return failures != 0;
}
