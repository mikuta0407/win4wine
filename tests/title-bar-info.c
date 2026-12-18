/* title-bar-info: WM_GETTITLEBARINFOEX and GetTitleBarInfo in the Windows 7
 * shell, as Windows 7 SP1 answers them at 96 DPI for a 230x150 window
 * (linked for Windows 7, subsystem 6.1).
 * Windows 7 Basic: the title bar from the icon's right, a pixel less high
 * than the caption; the buttons as drawn (31x17, 2 px apart; a tool
 * window's close 16x16); states 0x8 for the buttons shown.
 * The classic look: GetTitleBarInfo's title bar and states, and each
 * button's SM_CXSIZE place a pixel larger on each side.
 * Run it in the Windows 7 shell session with Windows 7 Basic or the classic
 * look and the default metrics. Prints PASS or FAIL, or SKIP elsewhere. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>

#ifndef WM_GETTITLEBARINFOEX
#define WM_GETTITLEBARINFOEX 0x033F
#endif

static int failures;

struct expect
{
    const char *name;
    DWORD ex, style;
    RECT bar, tbi_bar;
    DWORD states[6];
    RECT rects[6];
};

/* window-relative, as measured on Windows 7 SP1 */
static const struct expect basic[] =
{
    {"overlapped", 0, WS_OVERLAPPEDWINDOW, {24, 8, 222, 29}, {29, 8, 222, 30},
     {0, 0x8000, 8, 8, 0x8000, 8}, {{0}, {0}, {123, 10, 154, 27}, {156, 10, 187, 27}, {0}, {189, 10, 220, 27}}},
    {"help", WS_EX_CONTEXTHELP, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, {24, 8, 222, 29}, {29, 8, 222, 30},
     {0, 0x8000, 0x8000, 0x8000, 8, 8}, {{0}, {0}, {0}, {0}, {156, 10, 187, 27}, {189, 10, 220, 27}}},
    {"minonly", 0, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, {24, 8, 222, 29}, {29, 8, 222, 30},
     {0, 0x8000, 8, 1, 0x8000, 8}, {{0}, {0}, {123, 10, 154, 27}, {156, 10, 187, 27}, {0}, {189, 10, 220, 27}}},
    {"nosysmenu", 0, WS_OVERLAPPED | WS_CAPTION, {8, 8, 222, 29}, {8, 8, 222, 30},
     {0, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000}, {{0}}},
    {"tool", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, {8, 8, 222, 28}, {8, 8, 222, 29},
     {0, 0x8000, 0x8000, 0x8000, 0x8000, 8}, {{0}, {0}, {0}, {0}, {0}, {204, 10, 220, 26}}},
};

static const struct expect classic[] =
{
    {"overlapped", 0, WS_OVERLAPPEDWINDOW, {22, 4, 226, 23}, {22, 4, 226, 23},
     {0x100000, 0x8000, 0, 0, 0x8000, 0}, {{0}, {0}, {171, 3, 191, 23}, {189, 3, 209, 23}, {0}, {207, 3, 227, 23}}},
    {"help", WS_EX_CONTEXTHELP, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, {21, 3, 227, 22}, {21, 3, 227, 22},
     {0x100000, 0x8000, 0x8000, 0x8000, 0, 0}, {{0}, {0}, {0}, {0}, {190, 2, 210, 22}, {208, 2, 228, 22}}},
    {"minonly", 0, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, {21, 3, 227, 22}, {21, 3, 227, 22},
     {0x100000, 0x8000, 0, 1, 0x8000, 0}, {{0}, {0}, {172, 2, 192, 22}, {190, 2, 210, 22}, {0}, {208, 2, 228, 22}}},
    {"nosysmenu", 0, WS_OVERLAPPED | WS_CAPTION, {3, 3, 227, 22}, {3, 3, 227, 22},
     {0x100000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000}, {{0}}},
    {"tool", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW, {4, 4, 226, 20}, {4, 4, 226, 20},
     {0x100000, 0x8000, 0, 0, 0x8000, 0}, {{0}, {0}, {189, 3, 203, 20}, {201, 3, 215, 20}, {0}, {213, 3, 227, 20}}},
};

static RECT relative(RECT r, const RECT *window)
{
    if (IsRectEmpty(&r) && !r.left && !r.top) return r;
    OffsetRect(&r, -window->left, -window->top);
    return r;
}

static void check(const struct expect *e)
{
    TITLEBARINFOEX info;
    TITLEBARINFO tbi;
    RECT window, r;
    HWND hwnd;
    LRESULT ret;
    int i, ok;
    char line[400];

    hwnd = CreateWindowExA(e->ex, "title-bar-info", e->name, e->style | WS_VISIBLE, 100, 100, 230, 150,
                           NULL, NULL, NULL, NULL);
    GetWindowRect(hwnd, &window);
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    ret = SendMessageA(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&info);
    memset(&tbi, 0, sizeof(tbi));
    tbi.cbSize = sizeof(tbi);
    GetTitleBarInfo(hwnd, &tbi);
    r = relative(info.rcTitleBar, &window);
    ok = ret == 1 && EqualRect(&r, &e->bar);
    snprintf(line, sizeof(line), "%s: returns %d, title bar %ld,%ld-%ld,%ld", e->name, (int)ret,
             r.left, r.top, r.right, r.bottom);
    r = relative(tbi.rcTitleBar, &window);
    ok = ok && EqualRect(&r, &e->tbi_bar);
    snprintf(line + strlen(line), sizeof(line) - strlen(line), ", GetTitleBarInfo's %ld,%ld-%ld,%ld, states",
             r.left, r.top, r.right, r.bottom);
    for (i = 0; i < 6; i++)
    {
        snprintf(line + strlen(line), sizeof(line) - strlen(line), " %lx", info.rgstate[i]);
        ok = ok && info.rgstate[i] == e->states[i];
    }
    for (i = 0; i < 6; i++)
    {
        r = relative(info.rgrect[i], &window);
        snprintf(line + strlen(line), sizeof(line) - strlen(line), " [%d]%ld,%ld-%ld,%ld", i,
                 r.left, r.top, r.right, r.bottom);
        ok = ok && EqualRect(&r, &e->rects[i]);
    }
    printf("%s %s\n", ok ? "PASS" : "FAIL", line);
    if (!ok) failures++;
    DestroyWindow(hwnd);
}

int main(void)
{
    WNDCLASSA wc = {0};
    char shell[16] = "";
    const struct expect *list;
    unsigned int i, count;

    GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell));
    if (lstrcmpiA(shell, "win7") || GetDpiForSystem() != 96)
    {
        printf("SKIP: not the Windows 7 shell session at 96 DPI\n");
        return 0;
    }
    if (IsThemeActive() && GetSystemMetrics(SM_CYCAPTION) == 22 && GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER) == 8)
        list = basic, count = sizeof(basic) / sizeof(basic[0]);
    else if (!IsThemeActive() && GetSystemMetrics(SM_CYCAPTION) == 19 && GetSystemMetrics(SM_CXFRAME) == 4)
        list = classic, count = sizeof(classic) / sizeof(classic[0]);
    else
    {
        printf("SKIP: neither Windows 7 Basic nor the classic look with the default metrics\n");
        return 0;
    }
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "title-bar-info";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassA(&wc);
    for (i = 0; i < count; i++) check(&list[i]);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
