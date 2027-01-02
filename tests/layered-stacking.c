/* A window keeps its place in the Z order when it becomes layered with alpha, and when it stops being so
 * (Wine patch winex11-external-visual-stacking-place): a blue window is in front of a red one, which
 * changes; the screen stays blue where both are.
 *
 *     x86_64-w64-mingw32-gcc -O2 -o layered-stacking.exe layered-stacking.c -lgdi32
 *     layered-stacking.exe        exit status: the number of failures
 *
 * On Windows and in a win4wine session. */
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

static int failures;

static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_ERASEBKGND)
    {
        HBRUSH brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        RECT rect;

        GetClientRect(hwnd, &rect);
        FillRect((HDC)wparam, &rect, brush);
        DeleteObject(brush);
        return 1;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void wait(DWORD time)
{
    DWORD end = GetTickCount() + time;
    MSG msg;

    while ((LONG)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
}

static HWND window(int x, int y, COLORREF color)
{
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"layered-stacking", L"", WS_POPUP, x, y, 200, 200, NULL, NULL,
                                GetModuleHandleW(NULL), NULL);

    SetWindowLongPtrW(hwnd, GWLP_USERDATA, color);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    return hwnd;
}

static COLORREF on_screen(int x, int y)
{
    HDC screen = GetDC(NULL);
    COLORREF color = GetPixel(screen, x, y);

    ReleaseDC(NULL, screen);
    return color;
}

static void expect(const char *when, const char *where, int x, int y, COLORREF wanted)
{
    COLORREF color = on_screen(x, y);

    printf("%s %s, %s: %06lx\n", color == wanted ? "ok  " : "FAIL", when, where, color);
    failures += color != wanted;
}

static void layered(HWND hwnd, DWORD pixel)
{
    BITMAPINFO info = { { sizeof(info.bmiHeader), 200, -200, 1, 32 } };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC dc = CreateCompatibleDC(NULL);
    SIZE size = { 200, 200 };
    POINT zero = { 0, 0 };
    DWORD *bits;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    int i;

    for (i = 0; i < 200 * 200; i++) bits[i] = pixel;
    SetWindowLongW(hwnd, GWL_EXSTYLE, GetWindowLongW(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);
    if (!UpdateLayeredWindow(hwnd, NULL, NULL, &size, dc, &zero, 0, &blend, ULW_ALPHA))
        printf("FAIL UpdateLayeredWindow: %lu\n", GetLastError()), failures++;
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

int main(void)
{
    WNDCLASSW class = { .lpfnWndProc = procedure, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"layered-stacking" };
    const COLORREF red = RGB(255, 0, 0), green = RGB(0, 255, 0), blue = RGB(0, 0, 255);
    HWND back, front;

    SetProcessDPIAware();
    RegisterClassW(&class);
    back = window(300, 200, red);
    front = window(400, 200, blue);
    wait(700);
    expect("at first", "the back window alone", 350, 300, red);
    expect("at first", "both", 450, 300, blue);
    layered(back, 0xff00ff00);
    wait(700);
    expect("layered", "the back window alone", 350, 300, green);
    expect("layered", "both", 450, 300, blue);
    SetWindowLongW(back, GWL_EXSTYLE, GetWindowLongW(back, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    RedrawWindow(back, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    wait(700);
    expect("not layered", "the back window alone", 350, 300, red);
    expect("not layered", "both", 450, 300, blue);
    DestroyWindow(back);
    DestroyWindow(front);
    return failures;
}
