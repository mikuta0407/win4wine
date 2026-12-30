/* ncm-frames.exe: what happens to open windows when SPI_SETNONCLIENTMETRICS
 * makes the caption taller, as Windows 7's "Window Color and Appearance" does.
 * One window keeps WM_SETTINGCHANGE from DefWindowProc, one passes it on, a
 * third belongs to a child process (this program with "child").
 * Prints the window and client rectangles, then PASS/FAIL against the
 * reference Windows 7, XP and Windows 2000 (frames follow; the client size
 * stays). The caption height is restored at the end. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <stddef.h>

static LRESULT CALLBACK swallow_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SETTINGCHANGE) return 0;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(void)
{
    MSG msg;
    DWORD end = GetTickCount() + 500;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(20);
    }
}

static HWND other;

static void show(const char *when, HWND a, HWND b, SIZE *client_a, SIZE *window_a, int *other_height)
{
    RECT wa, ca, wb, cb, wo = { 0 };
    GetWindowRect(a, &wa); GetClientRect(a, &ca);
    GetWindowRect(b, &wb); GetClientRect(b, &cb);
    if (other) GetWindowRect(other, &wo);
    printf("%s: caption %d; swallowing window %ldx%ld client %ldx%ld; DefWindowProc window %ldx%ld client %ldx%ld; other process %ldx%ld\n",
           when, GetSystemMetrics(SM_CYCAPTION), wa.right - wa.left, wa.bottom - wa.top, ca.right, ca.bottom,
           wb.right - wb.left, wb.bottom - wb.top, cb.right, cb.bottom, wo.right - wo.left, wo.bottom - wo.top);
    if (client_a) { client_a->cx = ca.right; client_a->cy = ca.bottom; }
    if (window_a) { window_a->cx = wa.right - wa.left; window_a->cy = wa.bottom - wa.top; }
    if (other_height) *other_height = wo.bottom - wo.top;
}

int wmain(int argc, WCHAR **argv)
{
    WNDCLASSW cls;
    NONCLIENTMETRICSW ncm, bigger;
    HWND a, b;
    SIZE client0, window0, client1, window1, client2, window2;
    int failures = 0, other0 = 0, other1 = 0;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    WCHAR cmd[MAX_PATH + 16];

    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&cls, 0, sizeof(cls));
    cls.lpfnWndProc = swallow_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = L"ncm_swallow";
    RegisterClassW(&cls);
    cls.lpfnWndProc = DefWindowProcW;
    cls.lpszClassName = L"ncm_default";
    RegisterClassW(&cls);
    if (argc > 1 && !wcscmp(argv[1], L"child"))
    {
        MSG msg;
        HWND w = CreateWindowExW(0, L"ncm_default", L"ncm child", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                 50, 300, 400, 200, NULL, NULL, NULL, NULL);
        while (IsWindow(w) && GetMessageW(&msg, NULL, 0, 0) > 0) DispatchMessageW(&msg);
        return 0;
    }
    swprintf(cmd, ARRAYSIZE(cmd), L"\"%ls\" child", argv[0]);
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
    {
        int i;
        for (i = 0; i < 50 && !(other = FindWindowW(L"ncm_default", L"ncm child")); i++) Sleep(100);
    }
    a = CreateWindowExW(0, L"ncm_swallow", L"swallows WM_SETTINGCHANGE", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                        50, 50, 400, 200, NULL, NULL, NULL, NULL);
    b = CreateWindowExW(0, L"ncm_default", L"DefWindowProc", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                        500, 50, 400, 200, NULL, NULL, NULL, NULL);
    pump();

    /* XP and Windows 2000 take the structure without iPaddedBorderWidth. */
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = LOBYTE(LOWORD(GetVersion())) >= 6 ? sizeof(ncm) : offsetof(NONCLIENTMETRICSW, iPaddedBorderWidth);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);
    bigger = ncm;
    bigger.iCaptionHeight += 9;
    show("before", a, b, &client0, &window0, &other0);

    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, bigger.cbSize, &bigger, 0);
    pump();
    show("taller, no SPIF_SENDCHANGE", a, b, &client1, &window1, &other1);

    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, ncm.cbSize, &ncm, 0);
    pump();
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, bigger.cbSize, &bigger, SPIF_SENDCHANGE);
    pump();
    show("taller, SPIF_SENDCHANGE", a, b, &client2, &window2, NULL);

    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, ncm.cbSize, &ncm, SPIF_SENDCHANGE);
    pump();
    show("restored", a, b, NULL, NULL, NULL);

    if (client1.cx != client0.cx || client1.cy != client0.cy || window1.cy != window0.cy + 9)
    {
        printf("FAIL: the frame does not follow, or the client size changes\n");
        failures++;
    }
    if (client2.cx != client0.cx || client2.cy != client0.cy || window2.cy != window0.cy + 9)
    {
        printf("FAIL: with SPIF_SENDCHANGE the frame does not follow, or the client size changes\n");
        failures++;
    }
    if (!other || other1 != other0 + 9)
    {
        printf("FAIL: the other process's frame does not follow\n");
        failures++;
    }
    if (other) PostMessageW(other, WM_CLOSE, 0, 0);
    DestroyWindow(a);
    DestroyWindow(b);
    printf(failures ? "FAIL\n" : "PASS\n");
    return failures;
}
