/* size-grip [SHELL]: the scroll bar corner's size grip as on the reference
 * Windows 2000, XP and 7 machines. Checks DrawFrameControl's grip
 * (DFCS_SCROLLSIZEGRIP) from 4 to 48 pixels against the bands measured
 * there (the same on all three), and the corner's hit test in ten windows:
 * a sizable, a fixed, a popup with a sizing frame and a maximized window,
 * children at and off their parents' corners, and a window with
 * WS_EX_LEFTSCROLLBAR, whose corner is HTBOTTOMLEFT on Windows 7 and
 * HTHSCROLL on Windows 2000 and XP. Run it in the Windows 2000, XP or
 * Windows 7 shell session, or name the shell to expect (win2k, xp or win7).
 * Prints PASS or FAIL for each check, or SKIP elsewhere. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* from the bottom right pixel: blanks, then bands of shadow and highlight
 * diagonals with gaps between them (grip.exe on the reference machines) */
static const struct { int lead, gap, shadow, light, count; } grips[] =
{
    {0,0,2,1,1}, {0,0,3,1,1}, {0,0,1,1,3}, {0,0,1,1,3}, {0,0,1,1,3}, {0,0,1,1,3},
    {1,1,1,1,3}, {1,1,1,1,3}, {0,0,2,1,3}, {0,0,2,1,3}, {1,1,2,1,3}, {1,1,2,1,3},
    {1,1,2,1,3}, {1,1,2,1,3}, {1,2,2,1,3}, {2,2,2,1,3}, {1,1,3,1,3}, {1,1,3,1,3},
    {1,2,3,1,3}, {2,2,3,1,3}, {2,1,3,2,3}, {2,1,3,2,3}, {2,2,3,2,3}, {2,2,3,2,3},
    {2,1,4,2,3}, {2,1,4,2,3}, {2,2,4,2,3}, {2,2,4,2,3}, {3,2,4,2,3}, {3,2,4,2,3},
    {3,3,4,2,3}, {3,3,4,2,3}, {2,2,5,2,3}, {3,2,5,2,3}, {3,3,5,2,3}, {3,3,5,2,3},
    {3,2,5,3,3}, {3,2,5,3,3}, {4,3,5,3,3}, {4,3,5,3,3}, {3,2,6,3,3}, {3,2,6,3,3},
    {4,3,6,3,3}, {4,3,6,3,3}, {4,3,6,3,3},
};
static int failures;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void check_grip(int size)
{
    char pattern[64], what[64];
    int d = grips[size - 4].lead, band, i, x, y, ok = 1;
    COLORREF face = GetSysColor(COLOR_BTNFACE), shadow = GetSysColor(COLOR_BTNSHADOW),
             light = GetSysColor(COLOR_BTNHIGHLIGHT);
    BITMAPINFO info = {0};
    HDC dc = CreateCompatibleDC(NULL);
    void *bits;
    HBITMAP bitmap, old;
    RECT rect = {0, 0, size, size};

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    old = SelectObject(dc, bitmap);
    memset(pattern, '.', sizeof(pattern));
    for (band = 0; band < grips[size - 4].count; band++, d += grips[size - 4].gap)
        for (i = 0; i < grips[size - 4].shadow + grips[size - 4].light; i++, d++)
            pattern[d] = i < grips[size - 4].shadow ? 'g' : 'W';
    DrawFrameControl(dc, &rect, DFC_SCROLL, DFCS_SCROLLSIZEGRIP);
    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++)
        {
            int distance = (size - 1 - x) + (size - 1 - y);
            char want = distance < (int)sizeof(pattern) ? pattern[distance] : '.';
            COLORREF expect = want == 'g' ? shadow : want == 'W' ? light : face;
            if (GetPixel(dc, x, y) != expect) ok = 0;
        }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    snprintf(what, sizeof(what), "DrawFrameControl size grip %dx%d", size, size);
    check(ok, what);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

static HWND make(DWORD ex_style, DWORD style, int x, int y, int w, int h, HWND parent)
{
    return CreateWindowExA(ex_style, "size-grip", "size-grip", style | WS_HSCROLL | WS_VSCROLL | WS_VISIBLE,
                           x, y, w, h, parent, NULL, NULL, NULL);
}

static void check_hit(HWND hwnd, LRESULT expect, const char *what)
{
    RECT client;
    POINT pt;
    char line[128];
    LRESULT hit;

    GetClientRect(hwnd, &client);
    if (GetWindowLongA(hwnd, GWL_EXSTYLE) & WS_EX_LEFTSCROLLBAR) pt.x = -GetSystemMetrics(SM_CXVSCROLL) / 2;
    else pt.x = client.right + GetSystemMetrics(SM_CXVSCROLL) / 2;
    pt.y = client.bottom + GetSystemMetrics(SM_CYHSCROLL) / 2;
    ClientToScreen(hwnd, &pt);
    hit = SendMessageA(hwnd, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y));
    snprintf(line, sizeof(line), "corner hit test of %s: %ld (expected %ld)", what, (long)hit, (long)expect);
    check(hit == expect, line);
}

int main(int argc, char **argv)
{
    char shell[16] = "xp";
    WNDCLASSA wc = {0};
    HWND parent, fixed, child;
    RECT r;
    int size, win7;

    if (argc > 1) lstrcpynA(shell, argv[1], sizeof(shell));
    else if (!GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0)) shell[0] = 0;
    else if (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) - 1 >= sizeof(shell) - 1) lstrcpyA(shell, "xp");
    if (lstrcmpiA(shell, "xp") && lstrcmpiA(shell, "win2k") && lstrcmpiA(shell, "win7"))
    {
        printf("SKIP: not the Windows 2000, XP or Windows 7 shell session\n");
        return 0;
    }
    win7 = !lstrcmpiA(shell, "win7");
    for (size = 4; size <= 48; size++) check_grip(size);

    wc.lpfnWndProc = proc;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "size-grip";
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    RegisterClassA(&wc);
    check_hit(make(0, WS_OVERLAPPEDWINDOW, 20, 20, 220, 150, NULL), HTBOTTOMRIGHT, "a sizable window");
    check_hit(make(0, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, 260, 20, 220, 150, NULL), HTSIZE, "a fixed window");
    check_hit(make(0, WS_POPUP | WS_THICKFRAME, 520, 400, 160, 100, NULL), HTBOTTOMRIGHT, "a popup with a sizing frame");
    check_hit(make(0, WS_OVERLAPPEDWINDOW | WS_MAXIMIZE, 0, 0, 300, 200, NULL), HTSIZE, "a maximized window");
    check_hit(make(WS_EX_LEFTSCROLLBAR, WS_OVERLAPPEDWINDOW, 700, 20, 200, 150, NULL),
              win7 ? HTBOTTOMLEFT : HTHSCROLL, "a window with its scroll bar on the left");
    parent = CreateWindowExA(0, "size-grip", "parent", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 200, 480, 300, NULL, NULL, NULL, NULL);
    GetClientRect(parent, &r);
    check_hit(make(WS_EX_CLIENTEDGE, WS_CHILD, r.right - 200, r.bottom - 120, 200, 120, parent), HTBOTTOMRIGHT,
              "a child at its parent's corner");
    check_hit(make(0, WS_CHILD, 10, 10, 200, 120, parent), HTSIZE, "a child away from the corner");
    check_hit(make(0, WS_CHILD, r.right - 201, 140, 200, 30, parent), HTSIZE, "a child a pixel left of the edge");
    check_hit(make(0, WS_CHILD, 230, r.bottom - 61, 60, 60, parent), HTSIZE, "a child a pixel above the edge");
    fixed = CreateWindowExA(0, "size-grip", "fixed parent", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                            520, 200, 200, 160, NULL, NULL, NULL, NULL);
    GetClientRect(fixed, &r);
    child = make(0, WS_CHILD, r.right - 100, r.bottom - 80, 100, 80, fixed);
    check_hit(child, HTSIZE, "a child at a fixed window's corner");
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
