/* Show a window whose region has rows of 1 to 16 pixels, starting at each of 8
 * positions, and compare what the screen shows of it with the region
 * (wine/patches/wine-fixes/win32u-narrow-window-region.patch). Wants the window's place
 * on the screen uncovered. Exit code 0: every pixel is right. */
#include <windows.h>
#include <stdio.h>

#define SIZE 32

static void show(HWND hwnd)
{
    MSG msg;
    DWORD end = GetTickCount() + 500;

    while (GetTickCount() < end)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
    UpdateWindow(hwnd);
}

int wmain(void)
{
    WNDCLASSW back = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"narrow-back",
                      .hbrBackground = CreateSolidBrush(RGB(0, 0, 255))};
    WNDCLASSW front = back;
    int wrong = 0;
    HWND under;

    front.lpszClassName = L"narrow-front";
    front.hbrBackground = CreateSolidBrush(RGB(255, 0, 0));
    RegisterClassW(&back);
    RegisterClassW(&front);
    under = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, back.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 100, 100,
                            SIZE, SIZE, NULL, NULL, back.hInstance, NULL);
    show(under);
    for (int start = 0; start < 8; start++)
    {
        HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, front.lpszClassName, NULL, WS_POPUP, 100, 100,
                                    SIZE, SIZE, under, NULL, front.hInstance, NULL);
        HRGN region = CreateRectRgn(0, 0, 0, 0), row;
        int bad = 0;
        HDC hdc;

        for (int y = 0; y < 16; y++)
        {
            row = CreateRectRgn(start, y, start + y + 1, y + 1);
            CombineRgn(region, region, row, RGN_OR);
            DeleteObject(row);
        }
        SetWindowRgn(hwnd, region, FALSE);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        show(hwnd);
        hdc = GetDC(NULL);
        for (int y = 0; y < SIZE; y++)
            for (int x = 0; x < SIZE; x++)
            {
                int inside = y < 16 && x >= start && x <= start + y;
                if (GetPixel(hdc, 100 + x, 100 + y) != (inside ? RGB(255, 0, 0) : RGB(0, 0, 255))) bad++;
            }
        ReleaseDC(NULL, hdc);
        printf("start %d: %d wrong pixels\n", start, bad);
        wrong += bad;
        DestroyWindow(hwnd);
    }
    DestroyWindow(under);
    return wrong != 0;
}
