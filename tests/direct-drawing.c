/* What a program draws with GDI into a window that also has OpenGL reaches the
 * screen when the program goes idle. Wine draws straight to such a window
 * (without a window surface), and its requests waited in the X11 connection's
 * buffer until something else sent them: the captions of Direct3D windows,
 * such as WPF's, stayed half painted.
 * The window fills a square of its client area and a strip of its frame with a
 * new colour and waits for messages; a second process then reads the screen,
 * as its own connection sees only what was sent.
 * Usage: direct-drawing-test.exe [ROUNDS]; prints PASS or FAIL. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WM_ROUND (WM_APP + 1) /* wparam: the colour; draw and go idle */

static const COLORREF colors[] = {RGB(255, 0, 0), RGB(0, 0, 255), RGB(0, 128, 0)};

static void fill(HDC dc, int x, int y, int width, int height, COLORREF color)
{
    RECT rect = {x, y, x + width, y + height};
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_ROUND)
    {
        HDC dc = GetDC(hwnd);
        fill(dc, 40, 40, 30, 30, wparam);
        ReleaseDC(hwnd, dc);
        dc = GetWindowDC(hwnd);
        fill(dc, 60, 8, 30, 10, wparam);
        ReleaseDC(hwnd, dc);
        return 0;
    }
    if (msg == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

/* The second process: post a round, let the window go idle, read the screen. */
static int check(HWND hwnd, int rounds)
{
    int client = 0, frame = 0;
    POINT origin = {55, 55};
    RECT window;

    ClientToScreen(hwnd, &origin);
    GetWindowRect(hwnd, &window);
    for (int i = 0; i < rounds; i++)
    {
        COLORREF color = colors[i % ARRAYSIZE(colors)];
        HDC screen;

        PostMessageA(hwnd, WM_ROUND, color, 0);
        Sleep(150);
        screen = GetDC(NULL);
        if (GetPixel(screen, origin.x, origin.y) != color) client++;
        if (GetPixel(screen, window.left + 75, window.top + 13) != color) frame++;
        ReleaseDC(NULL, screen);
    }
    printf("%s: %d rounds, not on the screen when idle: client area %d, frame %d\n",
           client || frame ? "FAIL" : "PASS", rounds, client, frame);
    fflush(stdout);
    PostMessageA(hwnd, WM_CLOSE, 0, 0);
    return client || frame;
}

int main(int argc, char **argv)
{
    WNDCLASSA wc = {.lpfnWndProc = proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "direct-drawing-test",
                    .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW)};
    PIXELFORMATDESCRIPTOR pfd = {.nSize = sizeof(pfd), .nVersion = 1,
                                 .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 .iPixelType = PFD_TYPE_RGBA, .cColorBits = 24};
    PROCESS_INFORMATION pi;
    STARTUPINFOA si = {.cb = sizeof(si)};
    char path[MAX_PATH], command[MAX_PATH + 64];
    DWORD code = 1;
    HGLRC context;
    HWND hwnd;
    HDC dc;
    MSG msg;

    if (argc > 3 && !strcmp(argv[1], "check"))
        return check((HWND)(ULONG_PTR)strtoul(argv[2], NULL, 0), atoi(argv[3]));

    RegisterClassA(&wc);
    hwnd = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "Direct drawing", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 500, 200, 300, 200,
                           NULL, NULL, wc.hInstance, NULL);
    dc = GetDC(hwnd);
    if (!SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd) || !(context = wglCreateContext(dc)) ||
        !wglMakeCurrent(dc, context))
    {
        printf("FAIL: no OpenGL context (%lu)\n", GetLastError());
        return 1;
    }
    SwapBuffers(dc);
    wglMakeCurrent(NULL, NULL);
    ReleaseDC(hwnd, dc);
    for (DWORD end = GetTickCount() + 1000; (int)(end - GetTickCount()) > 0; Sleep(10))
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);

    GetModuleFileNameA(NULL, path, sizeof(path));
    sprintf(command, "\"%s\" check 0x%lx %d", path, (unsigned long)(ULONG_PTR)hwnd, argc > 1 ? atoi(argv[1]) : 20);
    if (!CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) return 1;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) DispatchMessageA(&msg);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &code);
    wglDeleteContext(context);
    return code;
}
