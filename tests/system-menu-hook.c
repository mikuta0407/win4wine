/* The shell is told when the taskbar's request (0x0313) opens the system menu of
 * a window: HSHELL_SYSMENU. Without it Windows 2000's taskbar puts a menu of its
 * own over it after two seconds, as if the program did not respond.
 *
 * On Wine: win32u-external-shell-hook-system-menu. Also runs on Windows 2000, XP
 * and 7. Prints the shell hooks, then PASS or FAIL. */
#define _WIN32_WINNT 0x0500
#include <windows.h>
#include <stdio.h>

#ifndef HSHELL_SYSMENU
#define HSHELL_SYSMENU 9
#endif
#define POPUP_SYSTEM_MENU 0x0313

static HWND window;
static UINT shell_hook;
static DWORD opened;
static int requested, other;
static const char *step;

static void CALLBACK close_menu(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    (void)msg;
    (void)time;
    KillTimer(hwnd, id);
    EndMenu();
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_ENTERMENULOOP)
    {
        opened = GetTickCount();
        SetTimer(hwnd, 1, 600, close_menu);
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK shell_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == shell_hook)
    {
        printf("%s: hook %d for %s, %d ms after the menu opened\n", step, (int)wp,
               (HWND)lp == window ? "the window" : lp ? "another window" : "none", opened ? (int)(GetTickCount() - opened) : -1);
        if (wp == HSHELL_SYSMENU && (HWND)lp == window) *(strcmp(step, "request") ? &other : &requested) += 1;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static DWORD WINAPI window_thread(void *ready)
{
    MSG msg;

    window = CreateWindowA("SystemMenuHook", "menu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300, 200, 0, 0, 0, 0);
    SetForegroundWindow(window);
    SetEvent(ready);
    while (GetMessageA(&msg, 0, 0, 0) > 0) DispatchMessageA(&msg);
    return 0;
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
}

int main(void)
{
    BOOL (WINAPI *register_hook)(HWND) = (void *)GetProcAddress(GetModuleHandleA("user32"), "RegisterShellHookWindow");
    HANDLE ready = CreateEventA(NULL, FALSE, FALSE, NULL);
    WNDCLASSA class = {0};
    HWND shell;
    DWORD id;

    class.lpfnWndProc = window_proc;
    class.lpszClassName = "SystemMenuHook";
    RegisterClassA(&class);
    class.lpfnWndProc = shell_proc;
    class.lpszClassName = "SystemMenuShell";
    RegisterClassA(&class);
    if (!register_hook) register_hook = (void *)GetProcAddress(GetModuleHandleA("user32"), (char *)181);
    shell_hook = RegisterWindowMessageA("SHELLHOOK");
    shell = CreateWindowA("SystemMenuShell", "shell", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, 0, 0, 0, 0);
    if (!register_hook || !register_hook(shell))
    {
        printf("SKIP: no RegisterShellHookWindow\n");
        return 2;
    }
    step = "start";
    CloseHandle(CreateThread(NULL, 0, window_thread, ready, 0, &id));
    WaitForSingleObject(ready, 5000);
    pump(500);
    step = "request";
    PostMessageA(window, POPUP_SYSTEM_MENU, 0, MAKELONG(100, 100));
    pump(1200);
    step = "Alt+Space";
    opened = 0;
    PostMessageA(window, WM_SYSCOMMAND, SC_KEYMENU, ' ');
    pump(1200);
    printf("%s: %d for the taskbar's request, %d for Alt+Space\n", requested == 1 ? "PASS" : "FAIL", requested, other);
    return requested != 1;
}
