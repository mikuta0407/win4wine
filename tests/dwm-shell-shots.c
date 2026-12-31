/* Windows 7's taskbar and Start menu over a black and a white backdrop of the
 * probe's own, to see how much of the backdrop their glass lets through.
 * Writes t_<shade>.bmp (a strip of the taskbar) and s_<shade>.bmp (the Start
 * menu's corner of the screen). */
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

static void save(const char *name, int left, int top, int w, int h)
{
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    BITMAPFILEHEADER file = {0x4d42, 54 + w * h * 4, 0, 0, 54};
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    void *bits;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    FILE *f;

    BitBlt(dc, 0, 0, w, h, screen, left, top, SRCCOPY | CAPTUREBLT);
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

static void key(BYTE vk)
{
    keybd_event(vk, 0, 0, 0);
    keybd_event(vk, 0, KEYEVENTF_KEYUP, 0);
}

int main(void)
{
    WNDCLASSW back = {0};
    int width, height;

    SetProcessDPIAware();
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
    back.lpfnWndProc = back_proc;
    back.lpszClassName = L"shellshots-back";
    RegisterClassW(&back);
    for (shade = 0; shade < 2; shade++)
    {
        char name[32];
        /* one row short of the screen, so the shell does not take it for a full-screen program */
        HWND behind = CreateWindowExW(WS_EX_TOOLWINDOW, back.lpszClassName, L"", WS_POPUP, 0, 0, width, height - 1,
                                      0, 0, 0, 0);
        ShowWindow(behind, SW_SHOW);
        SetWindowPos(behind, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetWindowPos(behind, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        UpdateWindow(behind);
        SetCursorPos(width / 2, height / 2);
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
        SetCursorPos(width - 5, 5);
        pump(1500);
        DwmFlush();
        sprintf(name, "t_%d.bmp", shade);
        save(name, 0, height - 48, width, 48);
        key(VK_LWIN);
        pump(2000);
        DwmFlush();
        sprintf(name, "s_%d.bmp", shade);
        save(name, 0, height - 640, 460, 640);
        key(VK_ESCAPE);
        pump(800);
        DestroyWindow(behind);
        pump(300);
    }
    return 0;
}
