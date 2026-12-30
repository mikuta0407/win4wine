/* hook-bitness: who runs the hook functions that a program set for all programs (Wine patch 0517).
 *   hook-bitness-test OTHER.EXE [nopump]
 * OTHER.EXE is this program built for the other processor (64-bit for the 32-bit one). It is run as
 * the target of one hook after the other: a window that gets mouse, keyboard and other messages.
 * The functions are in hook-bitness-test.dll next to this program (the same source with HOOK_DLL).
 * Windows runs WH_KEYBOARD and WH_MOUSE functions in the thread that set them when the target is of
 * the other kind, and leaves out all others; with a target of the same kind they all run there. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

struct entry {
    DWORD pid, tid;
    int id, code;
    DWORD wp, data[6];
};
struct shared {
    LONG count;
    struct entry entry[4000];
};

#ifdef HOOK_DLL

static struct shared *shared;

static LRESULT put(int id, int code, WPARAM wp, LPARAM lp, int words)
{
    if (!shared) {
        HANDLE map = OpenFileMappingA(FILE_MAP_WRITE, 0, "hook-bitness-test");
        if (map) shared = MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 0);
    }
    LONG i = shared ? InterlockedIncrement(&shared->count) - 1 : 4000;
    if (i < 4000) {
        struct entry *e = &shared->entry[i];
        e->pid = GetCurrentProcessId();
        e->tid = GetCurrentThreadId();
        e->id = id;
        e->code = code;
        e->wp = (DWORD)wp;
        if (words)
            memcpy(e->data, (void *)lp, words * sizeof(DWORD));
        else
            e->data[0] = (DWORD)lp;
    }
    return CallNextHookEx(0, code, wp, lp);
}

#define HOOK(name, id, words)                                                                                      \
    __declspec(dllexport) LRESULT CALLBACK name(int code, WPARAM wp, LPARAM lp)                                    \
    {                                                                                                              \
        return put(id, code, wp, lp, words);                                                                       \
    }
HOOK(hook_keyboard, WH_KEYBOARD, 0)
HOOK(hook_getmessage, WH_GETMESSAGE, 4)
HOOK(hook_callwndproc, WH_CALLWNDPROC, 4)
HOOK(hook_cbt, WH_CBT, 0)
HOOK(hook_sysmsgfilter, WH_SYSMSGFILTER, 4)
HOOK(hook_mouse, WH_MOUSE, 6)
HOOK(hook_shell, WH_SHELL, 0)
HOOK(hook_foregroundidle, WH_FOREGROUNDIDLE, 0)
HOOK(hook_callwndprocret, WH_CALLWNDPROCRET, 4)

#else

static const struct {
    int id;
    const char *name;
} hooks[] = {
    {WH_KEYBOARD, "hook_keyboard"},
    {WH_GETMESSAGE, "hook_getmessage"},
    {WH_CALLWNDPROC, "hook_callwndproc"},
    {WH_CBT, "hook_cbt"},
    {WH_SYSMSGFILTER, "hook_sysmsgfilter"},
    {WH_MOUSE, "hook_mouse"},
    {WH_SHELL, "hook_shell"},
    {WH_FOREGROUNDIDLE, "hook_foregroundidle"},
    {WH_CALLWNDPROCRET, "hook_callwndprocret"},
};

static void pump(DWORD ms)
{
    DWORD start = GetTickCount();
    MSG msg;

    while (GetTickCount() - start < ms) {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        Sleep(5);
    }
}

static void target(void)
{
    WNDCLASSA class = {.lpfnWndProc = DefWindowProcA,
                       .hInstance = GetModuleHandleA(0),
                       .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1),
                       .lpszClassName = "hook-target"};
    RegisterClassA(&class);
    HWND hwnd = CreateWindowExA(WS_EX_TOPMOST, "hook-target", "hook target", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300,
                                300, 300, 200, 0, 0, 0, 0);
    SetForegroundWindow(hwnd);
    pump(200);
    for (int i = 0; i < 3; i++) {
        SetCursorPos(400 + i * 7, 420 + i * 5);
        pump(40);
    }
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    pump(60);
    keybd_event('A', 0, 0, 0);
    keybd_event('A', 0, KEYEVENTF_KEYUP, 0);
    pump(60);
    SendMessageA(hwnd, WM_APP, 1, 2);
    PostMessageA(hwnd, WM_APP + 1, 3, 4);
    pump(60);
    DestroyWindow(hwnd);
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "target")) {
        target();
        return 0;
    }
    if (argc < 2) {
        printf("usage: hook-bitness-test OTHER.EXE [nopump]\n");
        return 2;
    }
    char path[MAX_PATH], command[MAX_PATH + 20];
    GetModuleFileNameA(0, path, MAX_PATH);
    strcpy(strrchr(path, '.'), ".dll");
    HMODULE dll = LoadLibraryA(path);
    HANDLE map =
        CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, sizeof(struct shared), "hook-bitness-test");
    struct shared *shared = MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 0);
    if (!dll || !shared) {
        printf("no hook-bitness-test.dll\n");
        return 2;
    }
    snprintf(command, sizeof(command), "\"%s\" target", argv[1]);
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); i++) {
        STARTUPINFOA startup = {.cb = sizeof(startup)};
        PROCESS_INFORMATION process;
        int there = 0, here = 0, elsewhere = 0, shown = 0;
        MSG msg;

        shared->count = 0;
        HHOOK hook = SetWindowsHookExA(hooks[i].id, (HOOKPROC)(void *)GetProcAddress(dll, hooks[i].name), dll, 0);
        DWORD start = GetTickCount();
        if (!CreateProcessA(0, command, 0, 0, 0, 0, 0, 0, &startup, &process)) {
            printf("cannot start %s\n", argv[1]);
            return 2;
        }
        while ((argc < 3 ? MsgWaitForMultipleObjects(1, &process.hProcess, 0, 15000, QS_ALLINPUT)
                         : WaitForSingleObject(process.hProcess, 15000)) == WAIT_OBJECT_0 + 1)
            while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        start = GetTickCount() - start;
        if (hook) UnhookWindowsHookEx(hook);
        LONG count = min(shared->count, 4000);
        for (LONG k = 0; k < count; k++) {
            const struct entry *e = &shared->entry[k];
            if (e->pid == process.dwProcessId)
                there++;
            else if (e->pid == GetCurrentProcessId())
                here++;
            else
                elsewhere++;
        }
        printf("%-20s %s %4d in the target %4d here %4d elsewhere %5lu ms\n", hooks[i].name,
               hook ? "set" : "NOT SET", there, here, elsewhere, start);
        for (LONG k = 0; k < count && shown < 6; k++) {
            const struct entry *e = &shared->entry[k];
            if (e->pid != GetCurrentProcessId()) continue;
            shown++;
            printf("    code %d %lx: %lx %lx %lx %lx, %s thread\n", e->code, e->wp, e->data[0], e->data[1],
                   e->data[2], e->data[3], e->tid == GetCurrentThreadId() ? "the setting" : "another");
        }
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    return 0;
}
#endif
