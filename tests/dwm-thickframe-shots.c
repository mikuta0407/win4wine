/* The frame Windows 7's desktop window manager draws around a window with a
 * thick border and no title bar (the style of the taskbar's jump lists), and
 * what blur behind does to a layered one: the probe's own window over its own
 * black or white backdrop, its client area painted black by GDI (which leaves
 * alpha 0). Writes t<layered>_<shade>.bmp and prints where the client is. */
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
    WNDCLASSW back = {0}, front = {0};
    char name[64];
    int layered;

    SetProcessDPIAware();
    back.lpfnWndProc = back_proc;
    back.lpszClassName = L"frameshots-back";
    back.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    RegisterClassW(&back);
    front.lpfnWndProc = DefWindowProcW;
    front.lpszClassName = L"frameshots";
    front.hbrBackground = GetStockObject(BLACK_BRUSH);
    front.hCursor = back.hCursor;
    RegisterClassW(&front);

    for (layered = 0; layered < 2; layered++)
        for (shade = 0; shade < 2; shade++)
        {
            DWM_BLURBEHIND bb = {DWM_BB_ENABLE, TRUE};
            HWND behind, window;
            RECT r, c, shot;
            POINT origin = {0, 0};

            behind = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, back.lpszClassName, L"", WS_POPUP, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), 0, 0, 0, 0);
            ShowWindow(behind, SW_SHOW);
            UpdateWindow(behind);
            window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | (layered ? WS_EX_LAYERED : 0), front.lpszClassName, L"",
                                     WS_POPUP | WS_THICKFRAME | WS_BORDER, 200, 150, 260, 120, 0, 0, 0, 0);
            DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &(BOOL){TRUE}, sizeof(BOOL));
            if (layered) SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
            DwmEnableBlurBehindWindow(window, &bb);
            ShowWindow(window, SW_SHOW);
            UpdateWindow(window);
            pump(200);
            click(window);
            SetCursorPos(5, 5);
            pump(700);
            DwmFlush();
            pump(500);
            GetWindowRect(window, &r);
            GetClientRect(window, &c);
            ClientToScreen(window, &origin);
            if (!shade)
                printf("layered %d: window %ldx%ld client at %ld,%ld %ldx%ld; active %d\n", layered, r.right - r.left,
                       r.bottom - r.top, origin.x - r.left, origin.y - r.top, c.right, c.bottom,
                       GetForegroundWindow() == window);
            shot = r;
            InflateRect(&shot, 30, 30);
            sprintf(name, "t%d_%d.bmp", layered, shade);
            save(name, &shot);
            DestroyWindow(window);
            DestroyWindow(behind);
            pump(300);
        }
    return 0;
}
