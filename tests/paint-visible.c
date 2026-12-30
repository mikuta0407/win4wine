/* The DC for WM_ERASEBKGND and WM_PAINT has the window's visible region as it
 * is at that time. Wine gets it along with the update region; this compares it
 * with the region of another DC that is asked for, while child windows are
 * moved, shown, clipped and given other styles at random, some of them in
 * WM_NCPAINT, between the two. Usage: paint-visible [SEED [ROUNDS]] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef DCX_USESTYLE
#define DCX_USESTYLE 0x00010000
#endif
#define COUNT 14
static HWND top, wins[COUNT];
static int whole, nested, checks, equal_checks, failures;

static void change(int depth);

static void compare(HWND hwnd, HDC hdc, const char *what)
{
    HRGN given = CreateRectRgn(0, 0, 0, 0), asked = CreateRectRgn(0, 0, 0, 0), diff = CreateRectRgn(0, 0, 0, 0);
    HDC other = GetDCEx(hwnd, 0, DCX_USESTYLE | DCX_CACHE);
    POINT p, q;
    RECT r, a;
    int bad;

    GetRandomRgn(hdc, given, SYSRGN);
    GetRandomRgn(other, asked, SYSRGN);
    GetDCOrgEx(hdc, &p);
    GetDCOrgEx(other, &q);
    checks++;
    /* A part of the window may be all that has to be painted. The DC of a
     * CS_PARENTDC window reaches over all of its parent, the update region
     * does not. */
    if (whole && !nested && !(GetClassLongW(hwnd, GCL_STYLE) & CS_PARENTDC))
    {
        bad = !EqualRgn(given, asked);
        equal_checks++;
    }
    else bad = CombineRgn(diff, given, asked, RGN_DIFF) != NULLREGION;
    if (bad || p.x != q.x || p.y != q.y)
    {
        GetRgnBox(given, &r);
        GetRgnBox(asked, &a);
        if (failures++ < 12)
            printf("FAIL %s %p style %08lx: given %ld,%ld-%ld,%ld asked %ld,%ld-%ld,%ld origin %ld,%ld and %ld,%ld\n",
                   what, (void *)hwnd, GetWindowLongW(hwnd, GWL_STYLE), r.left, r.top, r.right, r.bottom,
                   a.left, a.top, a.right, a.bottom, p.x, p.y, q.x, q.y);
    }
    ReleaseDC(hwnd, other);
    DeleteObject(given);
    DeleteObject(asked);
    DeleteObject(diff);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;

    switch (msg)
    {
    case WM_NCPAINT:
        if (!nested && !whole && rand() % 4 == 0)
        {
            nested++;
            change(1);
            nested--;
        }
        break;
    case WM_ERASEBKGND:
        compare(hwnd, (HDC)wp, "erase");
        return rand() % 3 != 0;
    case WM_PAINT:
        if (BeginPaint(hwnd, &ps)) compare(hwnd, ps.hdc, "paint");
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void change(int depth)
{
    HWND hwnd = wins[rand() % COUNT];
    UINT flags = SWP_NOACTIVATE | (rand() % 3 ? SWP_NOZORDER : 0) | (rand() % 8 ? 0 : SWP_NOREDRAW);
    LONG style;

    switch (rand() % 9)
    {
    case 0:
        ShowWindow(hwnd, IsWindowVisible(hwnd) && rand() % 2 ? SW_HIDE : SW_SHOWNA);
        break;
    case 1:
        SetWindowRgn(hwnd, rand() % 2 ? CreateEllipticRgn(0, 0, 20 + rand() % 150, 20 + rand() % 120) : 0, rand() % 2);
        break;
    case 2:
        style = GetWindowLongW(hwnd, GWL_STYLE);
        SetWindowLongW(hwnd, GWL_STYLE, style ^ (rand() % 2 ? WS_CLIPSIBLINGS : WS_CLIPCHILDREN));
        break;
    case 3:
        if (depth) break;
        {
            HWND parent = rand() % 3 ? top : wins[rand() % COUNT];
            if (parent != hwnd && !IsChild(hwnd, parent)) SetParent(hwnd, parent);
        }
        break;
    case 4:
        if (depth) break;
        SetWindowPos(top, 0, rand() % 200, rand() % 100, 250 + rand() % 250, 200 + rand() % 200, flags | SWP_NOZORDER);
        break;
    default:
        SetWindowPos(hwnd, rand() % 2 ? HWND_TOP : HWND_BOTTOM, rand() % 300 - 30, rand() % 250 - 30,
                     10 + rand() % 200, 10 + rand() % 150, flags);
    }
}

int main(int argc, char **argv)
{
    static const WCHAR *names[] = {L"PaintVisible", L"PaintVisibleParentDC", L"PaintVisibleOwnDC"};
    static const UINT styles[] = {CS_HREDRAW | CS_VREDRAW, CS_PARENTDC, CS_OWNDC};
    int i, rounds = argc > 2 ? atoi(argv[2]) : 3000;
    MSG msg;

    srand(argc > 1 ? atoi(argv[1]) : 1);
    for (i = 0; i < 3; i++)
    {
        WNDCLASSW wc = {.style = styles[i], .lpfnWndProc = proc, .lpszClassName = names[i]};
        RegisterClassW(&wc);
    }
    top = CreateWindowExW(0, names[0], L"paint-visible", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN,
                          50, 50, 400, 350, 0, 0, 0, 0);
    for (i = 0; i < COUNT; i++)
        wins[i] = CreateWindowExW(0, names[i % 5 == 3 ? 1 : i % 5 == 4 ? 2 : 0], L"",
                                  WS_CHILD | WS_VISIBLE | (rand() % 2 ? WS_CLIPSIBLINGS : 0) |
                                  (rand() % 2 ? WS_CLIPCHILDREN : 0) | (rand() % 3 ? 0 : WS_BORDER) |
                                  (rand() % 6 ? 0 : WS_VSCROLL),
                                  rand() % 250, rand() % 200, 30 + rand() % 150, 30 + rand() % 120,
                                  i > 4 && rand() % 2 ? wins[rand() % i] : top, 0, 0, 0);
    for (i = 0; i < rounds; i++)
    {
        change(0);
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (i % 3) continue;
        /* all of each window has to be painted now */
        whole = 1;
        RedrawWindow(top, NULL, 0, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN |
                     (rand() % 2 ? RDW_ERASENOW : 0));
        RedrawWindow(top, NULL, 0, RDW_UPDATENOW | RDW_ALLCHILDREN);
        whole = 0;
    }
    DestroyWindow(top);
    printf("%d checks, %d of whole windows, %d failures\n", checks, equal_checks, failures);
    return failures != 0;
}
