/*
 * With Aero, repaints only a part of a window's frame, as a new title or an
 * exposed border does, and checks that the part stays glass.
 *
 * Copyright 2026 win4wine contributors
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
#include <windows.h>
#include <stdio.h>

static void pump(DWORD time)
{
    DWORD end = GetTickCount() + time;
    MSG msg;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
}

/* Of the title bar, the left, the right and the bottom border */
static void sample(HWND hwnd, COLORREF colors[4])
{
    HDC dc = GetWindowDC(hwnd);
    RECT rect;

    GetWindowRect(hwnd, &rect);
    OffsetRect(&rect, -rect.left, -rect.top);
    colors[0] = GetPixel(dc, rect.right / 4, 12); /* neither the title nor a button */
    colors[1] = GetPixel(dc, 3, rect.bottom / 2);
    colors[2] = GetPixel(dc, rect.right - 4, rect.bottom / 2);
    colors[3] = GetPixel(dc, rect.right / 2, rect.bottom - 4);
    ReleaseDC(hwnd, dc);
}

static int check(HWND hwnd, const char *name, const COLORREF expect[4])
{
    static const char *const parts[] = {"title bar", "left", "right", "bottom"};
    COLORREF colors[4];
    int i, failed = 0;

    pump(300);
    sample(hwnd, colors);
    for (i = 0; i < 4; i++)
        if (colors[i] != expect[i])
        {
            printf("FAIL %s: %s is %06lx, was %06lx\n", name, parts[i], colors[i], expect[i]);
            failed++;
        }
    if (!failed) printf("ok %s\n", name);
    return failed;
}

int main(void)
{
    WNDCLASSW class = {0};
    COLORREF expect[4];
    RECT rect;
    HRGN region;
    HWND hwnd;
    int failed = 0;

    class.lpfnWndProc = DefWindowProcW;
    class.hInstance = GetModuleHandleW(NULL);
    class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    class.lpszClassName = L"glass-partial-paint";
    RegisterClassW(&class);
    hwnd = CreateWindowW(class.lpszClassName, L"A", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 300, 200, 700, 400, 0, 0, 0, 0);
    SetForegroundWindow(hwnd);
    pump(1000);
    RedrawWindow(hwnd, NULL, 0, RDW_INVALIDATE | RDW_FRAME);
    pump(300);
    sample(hwnd, expect);

    GetWindowRect(hwnd, &rect);
    ScreenToClient(hwnd, (POINT *)&rect.left);
    ScreenToClient(hwnd, (POINT *)&rect.right);
    region = CreateRectRgn(rect.left, 10, rect.right, rect.bottom);
    RedrawWindow(hwnd, NULL, region, RDW_INVALIDATE | RDW_FRAME);
    DeleteObject(region);
    failed += check(hwnd, "borders exposed", expect);

    SetWindowTextW(hwnd, L"T");
    failed += check(hwnd, "new title", expect);
    DestroyWindow(hwnd);
    printf("%d failed\n", failed);
    return !!failed;
}
