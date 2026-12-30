/* A new title, a new icon or an activation paints only what it changes. The
 * frame must then look as if all of it was painted again. In a session of any
 * shell; the last line has a hash of all the frames, to compare two builds.
 * Usage: caption-change [N]: lists the hashes, writes frame N to frame.raw. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define WIDTH 420
#define HEIGHT 240
static int checks, failures, list;
static DWORD all = 2166136261u;
static HDC memory;
static DWORD *bits;

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void pump(void)
{
    MSG msg;
    while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}

static void take(HWND hwnd, DWORD *copy)
{
    HRGN shape = CreateRectRgn(0, 0, 0, 0), outside = CreateRectRgn(0, 0, WIDTH, HEIGHT);
    HDC hdc = GetWindowDC(hwnd);
    RECT rect;
    int i;

    PatBlt(memory, 0, 0, WIDTH, HEIGHT, BLACKNESS);
    BitBlt(memory, 0, 0, WIDTH, HEIGHT, hdc, 0, 0, SRCCOPY);
    /* nor are the round corners outside the window's region ever shown */
    if (GetWindowRgn(hwnd, shape) != ERROR)
    {
        CombineRgn(shape, outside, shape, RGN_DIFF);
        FillRgn(memory, shape, GetStockObject(BLACK_BRUSH));
    }
    DeleteObject(shape);
    DeleteObject(outside);
    GdiFlush();
    ReleaseDC(hwnd, hdc);
    /* a maximized window's frame is outside the screen and not always painted */
    GetWindowRect(hwnd, &rect);
    for (i = 0; i < WIDTH * HEIGHT; i++)
        copy[i] = rect.left + i % WIDTH < 0 || rect.top + i / WIDTH < 0 ? 0 : bits[i] & 0xffffff;
}

static void check(HWND hwnd, int kind, const char *what)
{
    static DWORD now[WIDTH * HEIGHT], again[WIDTH * HEIGHT];
    int i, bad = 0, first = -1;

    take(hwnd, now);
    RedrawWindow(hwnd, NULL, 0, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_UPDATENOW);
    take(hwnd, again);
    for (i = 0; i < WIDTH * HEIGHT; i++)
    {
        all = (all ^ now[i]) * 16777619u;
        if (now[i] != again[i] && !bad++) first = i;
    }
    checks++;
    if (list)
    {
        DWORD one = 2166136261u;
        for (i = 0; i < WIDTH * HEIGHT; i++) one = (one ^ now[i]) * 16777619u;
        printf("%d window %d %s %08lx\n", checks, kind, what, one);
        if (checks == list)
        {
            FILE *file = fopen("frame.raw", "wb");
            fwrite(now, sizeof(now), 1, file);
            fclose(file);
        }
    }
    if (!bad) return;
    if (failures++ < 12)
        printf("FAIL window %d after %s: %d pixels, first at %d,%d\n", kind, what, bad, first % WIDTH, first / WIDTH);
}

int main(int argc, char **argv)
{
    static const struct { DWORD style, ex; int menu, zoom; } kinds[] =
    {
        {WS_OVERLAPPEDWINDOW, 0, 0, 0}, {WS_OVERLAPPEDWINDOW, 0, 1, 0},
        {WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL, WS_EX_CLIENTEDGE, 1, 0},
        {WS_OVERLAPPEDWINDOW, 0, 1, 1}, {WS_CAPTION, 0, 0, 0}, {WS_CAPTION | WS_SYSMENU, WS_EX_DLGMODALFRAME, 0, 0},
        {WS_CAPTION | WS_SYSMENU, WS_EX_CONTEXTHELP, 0, 0}, {WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, 0, 0},
        {WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, 0, 1, 0}, {WS_POPUP | WS_BORDER, 0, 0, 0},
        {WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, WS_EX_STATICEDGE, 1, 0},
    };
    static const WCHAR *titles[] = {L"a much longer title than before, which does not fit into the window at all, never",
                                    L"b", L"", L"\x65e5\x672c\x8a9e title"};
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0}}};
    WNDCLASSW cls = {.lpfnWndProc = proc, .lpszClassName = L"Win4WineCaptionChange", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1)};
    HWND hwnd;
    int k, i;

    if (argc > 1) list = atoi(argv[1]);
    RegisterClassW(&cls);
    memory = CreateCompatibleDC(0);
    SelectObject(memory, CreateDIBSection(memory, &info, 0, (void **)&bits, 0, 0));
    /* the pointer must not make a button hot */
    SetCursorPos(2, 2);
    for (k = 0; k < (int)(sizeof(kinds) / sizeof(kinds[0])); k++)
    {
        hwnd = CreateWindowExW(kinds[k].ex | WS_EX_TOPMOST, cls.lpszClassName, L"first", kinds[k].style, 60, 60, 400, 220,
                               0, 0, 0, 0);
        if (kinds[k].menu)
        {
            HMENU own = CreateMenu();
            AppendMenuW(own, MF_STRING, 1, L"&File");
            AppendMenuW(own, MF_STRING, 2, L"&Edit");
            SetMenu(hwnd, own);
        }
        SetWindowTextW(hwnd, L"named before it is shown");
        ShowWindow(hwnd, kinds[k].zoom ? SW_SHOWMAXIMIZED : SW_SHOW);
        for (i = 0; i < 20; i++) { pump(); Sleep(10); }
        RedrawWindow(hwnd, NULL, 0, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_UPDATENOW);
        for (i = 0; i < 8; i++)
        {
            SetWindowTextW(hwnd, titles[i % 4]);
            check(hwnd, k, "a title");
            if (i == 3) SetWindowTextA(hwnd, "ansi");
            if (i == 3) check(hwnd, k, "an ANSI title");
            SendMessageW(hwnd, WM_NCACTIVATE, i & 1, 0);
            check(hwnd, k, "an activation");
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, i % 3 ? (LPARAM)LoadIconW(0, (LPCWSTR)IDI_WARNING) : 0);
            check(hwnd, k, "a small icon");
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, i % 3 == 1 ? (LPARAM)LoadIconW(0, (LPCWSTR)IDI_ERROR) : 0);
            check(hwnd, k, "a big icon");
        }
        DestroyWindow(hwnd);
        pump();
    }
    printf("%d checks, %d failures, frames %08lx\n", checks, failures, all);
    return failures != 0;
}
