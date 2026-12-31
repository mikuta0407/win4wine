/* What an ordinary window's frame looks like under Windows 7's desktop window
 * manager: the probe puts its own window over its own black or white backdrop
 * and saves the screen around it (only its two windows are in the picture).
 * Two backdrops give what the frame adds and how much it lets through.
 * Writes f<state>_<shade>.bmp in the current directory and prints metrics. */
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

static void metrics(HWND hwnd, const char *what)
{
    RECT w, c, bounds = {0}, buttons = {0};
    POINT origin = {0, 0};
    TITLEBARINFOEX bar = {sizeof(bar)};
    int i;

    GetWindowRect(hwnd, &w);
    GetClientRect(hwnd, &c);
    ClientToScreen(hwnd, &origin);
    DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds));
    DwmGetWindowAttribute(hwnd, DWMWA_CAPTION_BUTTON_BOUNDS, &buttons, sizeof(buttons));
    SendMessageW(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&bar);
    printf("%s: window %ldx%ld client at %ld,%ld %ldx%ld; frame bounds %ld,%ld,%ld,%ld; buttons %ld,%ld,%ld,%ld; active %d\n",
           what, w.right - w.left, w.bottom - w.top, origin.x - w.left, origin.y - w.top, c.right, c.bottom,
           bounds.left - w.left, bounds.top - w.top, bounds.right - w.left, bounds.bottom - w.top,
           buttons.left, buttons.top, buttons.right, buttons.bottom, GetForegroundWindow() == hwnd);
    for (i = 2; i <= 5; i++)
        if (!(bar.rgstate[i] & STATE_SYSTEM_INVISIBLE))
            printf("  button %d: %ld,%ld,%ld,%ld\n", i, bar.rgrect[i].left - w.left, bar.rgrect[i].top - w.top,
                   bar.rgrect[i].right - w.left, bar.rgrect[i].bottom - w.top);
}

int main(void)
{
    static const struct { const char *name; DWORD style; const WCHAR *title; int inactive, hot, maximize; } states[] =
    {
        {"plain", WS_OVERLAPPEDWINDOW, L""},
        {"inactive", WS_OVERLAPPEDWINDOW, L"", 1},
        {"hot", WS_OVERLAPPEDWINDOW, L"", 0, 1},
        {"title", WS_OVERLAPPEDWINDOW, L"Window title"},
        {"dialog", WS_CAPTION | WS_SYSMENU, L""},
        {"maximized", WS_OVERLAPPEDWINDOW, L"Window title", 0, 0, 1},
    };
    WNDCLASSW back = {0}, front = {0};
    char name[64];
    DWORD color = 0;
    BOOL opaque = 0;
    unsigned i;

    SetProcessDPIAware();
    back.lpfnWndProc = back_proc;
    back.lpszClassName = L"frameshots-back";
    back.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    RegisterClassW(&back);
    front.lpfnWndProc = DefWindowProcW;
    front.lpszClassName = L"frameshots";
    front.hbrBackground = GetStockObject(GRAY_BRUSH);
    front.hCursor = back.hCursor;
    front.hIcon = LoadIconW(NULL, (const WCHAR *)IDI_APPLICATION);
    RegisterClassW(&front);
    DwmGetColorizationColor(&color, &opaque);
    printf("screen %dx%d colorization %08lx opaque %d; frame %d padded %d caption %d size %dx%d smicon %d\n",
           GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), color, opaque,
           GetSystemMetrics(SM_CXFRAME), GetSystemMetrics(SM_CXPADDEDBORDER), GetSystemMetrics(SM_CYCAPTION),
           GetSystemMetrics(SM_CXSIZE), GetSystemMetrics(SM_CYSIZE), GetSystemMetrics(SM_CXSMICON));

    {
        HRESULT (WINAPI *get)(DWORD *) = (void *)GetProcAddress(GetModuleHandleW(L"dwmapi.dll"), (char *)127);
        DWORD p[7] = {0};
        if (get && get(p) == S_OK)
            printf("parameters %08lx %08lx %lu %lu %lu %lu %lu\n", p[0], p[1], p[2], p[3], p[4], p[5], p[6]);
    }

    for (i = 0; i < sizeof(states) / sizeof(*states); i++)
        for (shade = 0; shade < 2; shade++)
        {
            HWND behind, window, other = NULL;
            RECT r, shot;
            BOOL on = FALSE;

            behind = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, back.lpszClassName, L"", WS_POPUP, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), 0, 0, 0, 0);
            ShowWindow(behind, SW_SHOW);
            UpdateWindow(behind);
            window = CreateWindowExW(WS_EX_TOPMOST, front.lpszClassName, states[i].title, states[i].style,
                                     200, 150, 400, 200, 0, 0, 0, 0);
            DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &(BOOL){TRUE}, sizeof(BOOL));
            ShowWindow(window, states[i].maximize ? SW_MAXIMIZE : SW_SHOW);
            UpdateWindow(window);
            pump(200);
            click(window);
            if (states[i].inactive)
            {
                other = CreateWindowExW(WS_EX_TOPMOST, front.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                        700, 500, 150, 100, 0, 0, 0, 0);
                ShowWindow(other, SW_SHOW);
                pump(200);
                click(other);
            }
            SetCursorPos(5, 5);
            pump(700);
            GetWindowRect(window, &r);
            if (states[i].hot)
            {
                TITLEBARINFOEX bar = {sizeof(bar)};
                SendMessageW(window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&bar);
                SetCursorPos((bar.rgrect[5].left + bar.rgrect[5].right) / 2,
                             (bar.rgrect[5].top + bar.rgrect[5].bottom) / 2);
                pump(1500);
            }
            DwmIsCompositionEnabled(&on);
            DwmFlush();
            pump(500);
            if (!shade) metrics(window, states[i].name);
            shot = r;
            InflateRect(&shot, 30, 30);
            if (states[i].maximize) SetRect(&shot, 0, 0, GetSystemMetrics(SM_CXSCREEN), 80);
            sprintf(name, "f%u_%d.bmp", i, shade);
            save(name, &shot);
            if (other) DestroyWindow(other);
            DestroyWindow(window);
            DestroyWindow(behind);
            SetCursorPos(5, 5);
            pump(300);
        }
    return 0;
}
