/*
 * What Task Manager relies on in the session's Wine:
 *
 * - a maximized window with a menu is where one without it is, also a WS_POPUP
 *   one (Task Manager's), whose title bar was above the screen;
 * - the Linux processes: SystemWineUnixProcessInformation lists them without
 *   the Wine ones, and setting it ends one, but not another that has its id by
 *   now, nor those the session needs.
 *
 * Without the external shell (WIN4WINE_EXTERNAL_SHELL) there is no such list.
 */
#include <windows.h>
#include <stdio.h>

#define SystemWineUnixProcessInformation 1001

typedef struct
{
    ULONGLONG StartTime, KernelTime, UserTime, WorkingSetSize, VirtualSize;
    ULONG ProcessId, ParentProcessId, ThreadCount, BasePriority, PageFaultCount, OwnUser;
    WCHAR UserName[32], ImageName[64];
} UNIX_PROCESS;

static LONG (WINAPI *query)(int, void *, ULONG, ULONG *);
static LONG (WINAPI *set)(int, void *, ULONG);
static unsigned failures;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

static RECT maximized(DWORD style, BOOL with_menu)
{
    HMENU menu = NULL;
    HWND window;
    RECT rect;
    if (with_menu)
    {
        menu = CreateMenu();
        AppendMenuW(menu, MF_STRING, 1, L"File");
    }
    window = CreateWindowExW(0, L"Win4WineTaskTest", L"task-manager test", style | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME |
                             WS_MAXIMIZEBOX | WS_MINIMIZEBOX, 80, 80, 300, 200, NULL, menu, GetModuleHandleW(NULL), NULL);
    ShowWindow(window, SW_SHOWNORMAL);
    ShowWindow(window, SW_MAXIMIZE);
    GetWindowRect(window, &rect);
    DestroyWindow(window);
    return rect;
}

static UNIX_PROCESS *list(ULONG *count)
{
    ULONG size = 0x10000, length;
    UNIX_PROCESS *processes;
    LONG status;
    for (;;)
    {
        processes = malloc(size);
        status = query(SystemWineUnixProcessInformation, processes, size, &length);
        if (status != (LONG)0xC0000004) break;
        free(processes);
        size = length + 0x2000;
    }
    *count = status ? 0 : length / sizeof(*processes);
    return processes;
}

static BOOL find(const WCHAR *name, UNIX_PROCESS *found)
{
    ULONG count, i;
    UNIX_PROCESS *processes = list(&count);
    for (i = 0; i < count; ++i) if (!wcscmp(processes[i].ImageName, name)) break;
    if (i < count) *found = processes[i];
    free(processes);
    return i < count;
}

int main(void)
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    WNDCLASSW class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"Win4WineTaskTest"};
    /* a name of its own, longer than the 15 bytes the kernel keeps */
    static const WCHAR name[] = L"win4wine-task-manager-test";
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION info;
    UNIX_PROCESS process, *processes;
    WCHAR program[64], command[160];
    ULONG count, i, wine = 0, own = 0;
    RECT plain, menu, popup;
    BOOL started;

    RegisterClassW(&class);
    plain = maximized(0, FALSE);
    menu = maximized(0, TRUE);
    popup = maximized(WS_POPUP, TRUE);
    check(EqualRect(&plain, &menu), "a menu does not move a maximized window");
    check(EqualRect(&plain, &popup), "nor a maximized WS_POPUP window");

    query = (void *)GetProcAddress(ntdll, "NtQuerySystemInformation");
    set = (void *)GetProcAddress(ntdll, "NtSetSystemInformation");
    processes = list(&count);
    for (i = 0; i < count; ++i)
    {
        own += processes[i].OwnUser != 0;
        wine += !wcscmp(processes[i].ImageName, L"services.exe");
    }
    free(processes);
    printf("%lu Linux processes, %lu of this user\n", count, own);
    check(count && own && own < count, "Linux processes of this user and of others");
    check(!wine, "no Wine process among them");

    wcscpy(program, L"\\\\?\\unix\\tmp\\");
    wcscat(program, name);
    /* through a shell, as a copy made here would not be executable */
    swprintf(command, ARRAYSIZE(command), L"sh -c \"cp /bin/sleep /tmp/%ls && exec /tmp/%ls 60\"", name, name);
    started = CreateProcessW(L"\\\\?\\unix\\bin\\sh", command, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &info);
    check(started, "started a Linux program");
    for (i = 0; started && i < 30 && !find(name, &process); ++i) Sleep(100);
    if (started && i < 30)
    {
        Sleep(300); /* it has just taken the shell's place */
        find(name, &process);
        check(process.OwnUser && process.WorkingSetSize && process.ThreadCount == 1 && process.UserName[0],
              "it is listed by its whole name, with its user and memory");
        ++process.StartTime;
        check(set(SystemWineUnixProcessInformation, &process, sizeof(process)) == (LONG)0xC000000B,
              "another process with its id is left alone");
        --process.StartTime;
        check(find(name, &process), "it still runs");
        check(!set(SystemWineUnixProcessInformation, &process, sizeof(process)), "ended it");
        for (i = 0; i < 30 && find(name, &process); ++i) Sleep(100);
        check(i < 30, "it is gone");
    }
    else check(FALSE, "it is listed by its whole name");
    DeleteFileW(program);

    check(find(L"wineserver", &process), "wineserver is listed");
    check(set(SystemWineUnixProcessInformation, &process, sizeof(process)) == (LONG)0xC0000022,
          "but not ended, as the session needs it");

    printf("%u failures\n", failures);
    return failures != 0;
}
