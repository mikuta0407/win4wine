/* Whether a themed frame ever reaches the screen as a classic one while its window
 * changes activation, title or icon (win32u paints the classic frame, user32 the
 * themed one over it). The window "Flash Test" keeps its thread busy longer than
 * Wine's 50 ms flush period before each change, so that anything that flushes
 * between the two paints does, and a second thread waits for messages all the time,
 * as other threads of XP's Explorer do: a waiting thread flushes every window of
 * the process.
 *
 * Run it in the session and watch it with tests/nc-activate-flash.py:
 *   nc-activate-flash-test.exe [ROUNDS] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static void busy(DWORD ms)
{
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms) {}
}

static volatile LONG stop;

static DWORD WINAPI idle_thread(void *unused)
{
    MSG msg;
    (void)unused;
    while (!stop)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 1, QS_ALLINPUT);
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 100, i;
    WNDCLASSA wc = {0};
    HWND hwnd;
    MSG msg;

    CreateThread(NULL, 0, idle_thread, NULL, 0, NULL);
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "NcFlash";
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
    hwnd = CreateWindowA("NcFlash", "Flash Test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 100, 500, 350,
                         NULL, NULL, NULL, NULL);
    Sleep(500);
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    for (i = 0; i < rounds; i++)
    {
        busy(60);
        if (i % 4 < 2) SendMessageA(hwnd, WM_NCACTIVATE, i % 4, 0);
        else SetWindowTextA(hwnd, i % 4 == 2 ? "Flash Test" : "Flash Test ");
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(30);
    }
    puts("done");
    return 0;
}
