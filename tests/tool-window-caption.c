/* tool-window-caption: a tool window's themed caption in the XP and Windows 7
 * shells, as the reference machines answer at 96 DPI for a 220x140 window
 * (linked for Windows NT 4.0, subsystem 4.0).
 * XP (Luna) and Windows 7 Basic draw the small caption and only the small
 * close button: WM_NCHITTEST gives HTCLOSE around that button (Luna's 13x13,
 * Windows 7's 16x16) and HTCAPTION for the rest of the caption, its bottom
 * row included; the window keeps square corners.
 * Run it in the XP shell session with Luna or the Windows 7 shell session
 * with Windows 7 Basic, at the default metrics. Prints PASS or FAIL, or SKIP
 * elsewhere. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

static int failures;

struct expect
{
    const char *name;
    DWORD style;
    RECT close;          /* the HTCLOSE run, inclusive, window-relative */
    POINT caption[3];    /* points that are HTCAPTION */
};

/* XP SP3, Luna Blue: SM_CYSMCAPTION 18, frames 4 and 3 */
static const struct expect xp[] =
{
    {"sizable", WS_OVERLAPPEDWINDOW, {200, 4, 215, 20}, {{199, 9}, {208, 21}, {110, 21}}},
    {"fixed", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, {201, 3, 216, 19}, {{200, 8}, {208, 20}, {110, 20}}},
};

/* Windows 7 SP1, Windows 7 Basic: SM_CYSMCAPTION 21, frames 8 and 3 */
static const struct expect win7[] =
{
    {"sizable", WS_OVERLAPPEDWINDOW, {193, 8, 211, 27}, {{192, 15}, {208, 28}, {110, 28}}},
    {"fixed", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, {198, 3, 216, 22}, {{197, 13}, {208, 23}, {110, 23}}},
};

static LRESULT hit(HWND hwnd, const RECT *window, int x, int y)
{
    return SendMessageA(hwnd, WM_NCHITTEST, 0, MAKELPARAM(window->left + x, window->top + y));
}

static void check(const struct expect *e)
{
    RECT window, close = {-1, -1, -1, -1};
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    HWND hwnd;
    MSG msg;
    int x, y, i, ok, square;

    hwnd = CreateWindowExA(WS_EX_TOOLWINDOW, "tool-window-caption", e->name, e->style | WS_VISIBLE,
                           100, 100, 220, 140, NULL, NULL, NULL, NULL);
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    GetWindowRect(hwnd, &window);
    for (y = 0; y < 40; y++)
        for (x = 150; x < window.right - window.left; x++)
        {
            if (hit(hwnd, &window, x, y) != HTCLOSE) continue;
            if (close.left < 0 || x < close.left) close.left = x;
            if (close.top < 0) close.top = y;
            if (x > close.right) close.right = x;
            close.bottom = y;
        }
    ok = EqualRect(&close, &e->close);
    for (i = 0; i < 3; i++)
        ok = ok && hit(hwnd, &window, e->caption[i].x, e->caption[i].y) == HTCAPTION;
    /* No region, or one that keeps the corners */
    square = GetWindowRgn(hwnd, region) == ERROR
        || (PtInRegion(region, 0, 0) && PtInRegion(region, window.right - window.left - 1, 0));
    ok = ok && square;
    printf("%s %s: close %ld,%ld-%ld,%ld, caption %ld %ld %ld, square corners %d\n", ok ? "PASS" : "FAIL",
           e->name, close.left, close.top, close.right, close.bottom,
           (long)hit(hwnd, &window, e->caption[0].x, e->caption[0].y),
           (long)hit(hwnd, &window, e->caption[1].x, e->caption[1].y),
           (long)hit(hwnd, &window, e->caption[2].x, e->caption[2].y), square);
    if (!ok) failures++;
    DeleteObject(region);
    DestroyWindow(hwnd);
}

int main(void)
{
    WNDCLASSA wc = {0};
    char shell[16] = "";
    const struct expect *list = NULL;
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    unsigned int i;

    ReleaseDC(NULL, dc);
    /* The XP shell's session may leave the variable unset */
    if (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) - 1 >= sizeof(shell) - 1)
        lstrcpyA(shell, "xp");
    if (dpi == 96 && IsThemeActive())
    {
        if (!lstrcmpiA(shell, "xp") && GetSystemMetrics(SM_CYSMCAPTION) == 18
            && GetSystemMetrics(SM_CXSMSIZE) == 17 && GetSystemMetrics(SM_CXFRAME) == 4)
            list = xp;
        else if (!lstrcmpiA(shell, "win7") && GetSystemMetrics(SM_CYSMCAPTION) == 21
                 && GetSystemMetrics(SM_CXSMSIZE) == 20 && GetSystemMetrics(SM_CXFRAME) == 8)
            list = win7;
    }
    if (!list)
    {
        printf("SKIP: not the XP shell with Luna or the Windows 7 shell with Windows 7 Basic, at 96 DPI\n");
        return 0;
    }
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "tool-window-caption";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassA(&wc);
    for (i = 0; i < 2; i++) check(&list[i]);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
