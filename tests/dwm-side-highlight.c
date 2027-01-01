/* Where Windows 7's highlight down the sides of an active window's frame ends,
 * for windows of several heights, with and without a title bar: the probe's
 * own window over its own black backdrop. Prints the brightest row of the
 * fourth column from the left. */
#define _WIN32_WINNT 0x0601
#include <stdio.h>
#include <windows.h>
#include <dwmapi.h>

static int shade;
static LRESULT CALLBACK back_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_ERASEBKGND)
    {
        RECT r;
        GetClientRect(hwnd, &r);
        FillRect((HDC)wparam, &r, GetStockObject(shade ? WHITE_BRUSH : BLACK_BRUSH));
        return 1;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(20);
    }
}

/* a scheduled task may not take the foreground, but a click gives it */
static void click(HWND hwnd)
{
    RECT r;
    GetWindowRect(hwnd, &r);
    SetCursorPos((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    pump(200);
}

static void save(const char *name, const RECT *r)
{
    int w = r->right - r->left, h = r->bottom - r->top;
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    BITMAPFILEHEADER file = {0x4d42, 54 + w * h * 4, 0, 0, 54};
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    void *bits;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    FILE *f;

    BitBlt(dc, 0, 0, w, h, screen, r->left, r->top, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    if ((f = fopen(name, "wb")))
    {
        fwrite(&file, sizeof(file), 1, f);
        fwrite(&info.bmiHeader, sizeof(info.bmiHeader), 1, f);
        fwrite(bits, 4, (size_t)w * h, f);
        fclose(f);
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

int main(void)
{
    static const int heights[] = {80, 120, 160, 200, 300, 450, 700};
    WNDCLASSW back = {0}, front = {0};
    int caption, i;

    SetProcessDPIAware();
    back.lpfnWndProc = back_proc;
    back.lpszClassName = L"frameshots-back";
    RegisterClassW(&back);
    front.lpfnWndProc = DefWindowProcW;
    front.lpszClassName = L"frameshots";
    front.hbrBackground = GetStockObject(BLACK_BRUSH);
    RegisterClassW(&front);
    shade = 0;
    for (caption = 0; caption < 2; caption++)
        for (i = 0; i < sizeof(heights) / sizeof(*heights); i++)
        {
            HWND behind, window;
            HDC screen, dc;
            HBITMAP bitmap;
            int y, best = 0, value = 0, h = heights[i];

            behind = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, back.lpszClassName, L"", WS_POPUP, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), 0, 0, 0, 0);
            ShowWindow(behind, SW_SHOW);
            UpdateWindow(behind);
            window = CreateWindowExW(WS_EX_TOPMOST, front.lpszClassName, L"",
                                     caption ? WS_OVERLAPPEDWINDOW : WS_POPUP | WS_THICKFRAME | WS_BORDER,
                                     200, 50, 260, h, 0, 0, 0, 0);
            DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &(BOOL){TRUE}, sizeof(BOOL));
            ShowWindow(window, SW_SHOW);
            UpdateWindow(window);
            pump(200);
            click(window);
            SetCursorPos(5, 5);
            pump(500);
            DwmFlush();
            pump(300);
            screen = GetDC(NULL);
            dc = CreateCompatibleDC(screen);
            bitmap = CreateCompatibleBitmap(screen, 1, h);
            SelectObject(dc, bitmap);
            BitBlt(dc, 0, 0, 1, h, screen, 203, 50, SRCCOPY | CAPTUREBLT);
            for (y = 4; y < h - 10; y++)
                if (GetRValue(GetPixel(dc, 0, y)) > value) value = GetRValue(GetPixel(dc, 0, y)), best = y;
            printf("%s height %3d: brightest row %3d (%d); rows:", caption ? "caption" : "popup  ", h, best, value);
            for (y = best - 12; y <= best + 4; y += 4) printf(" %d=%d", y, GetRValue(GetPixel(dc, 0, y)));
            printf("\n");
            DeleteDC(dc);
            DeleteObject(bitmap);
            ReleaseDC(NULL, screen);
            DestroyWindow(window);
            DestroyWindow(behind);
            pump(200);
        }
    return 0;
}
