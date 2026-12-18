/* frame-hit-test: the whole WM_NCHITTEST map and GetTitleBarInfo's title bar
 * of eight 220x140 windows in the XP and Windows 7 shells, as the reference
 * machines answer at 96 DPI (linked for Windows NT 4.0, subsystem 4.0; the
 * maps are our own probe's output on XP SP3 with Luna Blue and Windows 7
 * SP1 with Windows 7 Basic).
 * Each line is a range of rows and the runs of hit codes along them. With a
 * visual style a captioned window sizes where XP's caption sizing template
 * covers the point (Windows 7: everywhere outside its content margins, a
 * tool window's template), the bottom's corners are 18 and 17 pixels wide,
 * a fixed frame is the caption beside the caption, and the title bar starts
 * past the icon (the caption's height less a pixel) only when there is one.
 * Run it in the XP shell session with Luna Blue or the Windows 7 shell
 * session with Windows 7 Basic, at the default metrics. Prints PASS or
 * FAIL, or SKIP elsewhere. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>

struct map
{
    const char *title_bar; /* window-relative, "" when not checked */
    const char *rows;
};

static const struct { const char *name; DWORD ex, style; } windows[] =
{
    {"Normal", 0, WS_OVERLAPPEDWINDOW},
    {"Fixed", 0, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU},
    {"NoSys", 0, WS_OVERLAPPED | WS_CAPTION | WS_THICKFRAME},
    {"Tool", WS_EX_TOOLWINDOW, WS_OVERLAPPEDWINDOW},
    {"ToolFixed", WS_EX_TOOLWINDOW, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU},
    {"Dialog", WS_EX_DLGMODALFRAME, WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME},
    {"PopupThick", 0, WS_POPUP | WS_THICKFRAME},
    {"PopupDlg", 0, WS_POPUP | WS_DLGFRAME},
};

static const struct map xp_maps[] =
{
    {"29,4-216,30",
     "0-0: 0-4=2 5-18=13 19-201=12 202-214=14 215-219=2\n"
     "1-1: 0-2=2 3-18=13 19-201=12 202-216=14 217-219=2\n"
     "2-2: 0-1=2 2-18=13 19-201=12 202-217=14 218-219=2\n"
     "3-3: 0-0=2 1-18=13 19-201=12 202-218=14 219-219=2\n"
     "4-4: 0-0=2 1-3=13 4-22=3 23-145=2 146-167=8 168-169=2 170-191=9 192-215=20 216-218=14 219-219=2\n"
     "5-26: 0-3=13 4-22=3 23-145=2 146-167=8 168-169=2 170-191=9 192-215=20 216-219=14\n"
     "27-28: 0-3=10 4-22=3 23-145=2 146-167=8 168-169=2 170-191=9 192-215=20 216-219=11\n"
     "29-29: 0-3=10 4-215=2 216-219=11\n"
     "30-135: 0-3=10 4-215=1 216-219=11\n"
     "136-139: 0-17=16 18-202=15 203-219=17\n"},
    {"28,3-217,29",
     "0-2: 0-219=2\n"
     "3-27: 0-2=2 3-21=3 22-192=2 193-216=20 217-219=2\n"
     "28-28: 0-219=2\n"
     "29-136: 0-2=18 3-217=1 218-219=18\n"
     "137-137: 0-5=18 6-214=1 215-219=18\n"
     "138-139: 0-219=18\n"},
    {"4,4-216,30",
     "0-0: 0-4=2 5-18=13 19-201=12 202-214=14 215-219=2\n"
     "1-1: 0-2=2 3-18=13 19-201=12 202-216=14 217-219=2\n"
     "2-2: 0-1=2 2-18=13 19-201=12 202-217=14 218-219=2\n"
     "3-3: 0-0=2 1-18=13 19-201=12 202-218=14 219-219=2\n"
     "4-4: 0-0=2 1-8=13 9-210=2 211-218=14 219-219=2\n"
     "5-5: 0-6=13 7-212=2 213-219=14\n"
     "6-6: 0-5=13 6-213=2 214-219=14\n"
     "7-8: 0-4=13 5-214=2 215-219=14\n"
     "9-26: 0-3=13 4-215=2 216-219=14\n"
     "27-29: 0-3=10 4-215=2 216-219=11\n"
     "30-135: 0-3=10 4-215=1 216-219=11\n"
     "136-139: 0-17=16 18-202=15 203-219=17\n"},
    {"4,4-216,22",
     "0-2: 0-14=13 15-205=12 206-219=14\n"
     "3-3: 0-4=13 5-214=2 215-219=14\n"
     "4-4: 0-3=13 4-199=2 200-215=20 216-219=14\n"
     "5-16: 0-2=13 3-199=2 200-215=20 216-216=2 217-219=14\n"
     "17-20: 0-2=10 3-199=2 200-215=20 216-216=2 217-219=11\n"
     "21-21: 0-2=10 3-216=2 217-219=11\n"
     "22-135: 0-3=10 4-215=1 216-219=11\n"
     "136-139: 0-17=16 18-202=15 203-219=17\n"},
    {"3,3-217,21",
     "0-2: 0-219=2\n"
     "3-19: 0-200=2 201-216=20 217-219=2\n"
     "20-20: 0-219=2\n"
     "21-136: 0-2=18 3-217=1 218-219=18\n"
     "137-137: 0-5=18 6-214=1 215-219=18\n"
     "138-139: 0-219=18\n"},
    {"3,3-217,29",
     "0-2: 0-219=2\n"
     "3-27: 0-192=2 193-216=20 217-219=2\n"
     "28-28: 0-219=2\n"
     "29-136: 0-2=18 3-217=1 218-219=18\n"
     "137-137: 0-5=18 6-214=1 215-219=18\n"
     "138-139: 0-219=18\n"},
    {"",
     "0-2: 0-20=13 21-198=12 199-219=14\n"
     "3-27: 0-2=13 3-216=1 217-219=14\n"
     "28-111: 0-2=10 3-216=1 217-219=11\n"
     "112-136: 0-2=16 3-216=1 217-219=17\n"
     "137-139: 0-20=16 21-198=15 199-219=17\n"},
    {"",
     "0-2: 0-219=18\n"
     "3-136: 0-2=18 3-216=1 217-219=18\n"
     "137-139: 0-219=18\n"},
};

static const struct map win7_maps[] =
{
    {"29,8-212,30",
     "0-7: 0-18=13 19-201=12 202-219=14\n"
     "8-8: 0-7=13 8-26=3 27-111=12 112-143=8 144-145=12 146-177=9 178-211=20 212-219=14\n"
     "9-28: 0-7=10 8-26=3 27-111=2 112-143=8 144-145=2 146-177=9 178-211=20 212-219=11\n"
     "29-29: 0-18=10 19-201=2 202-219=11\n"
     "30-131: 0-7=10 8-211=1 212-219=11\n"
     "132-139: 0-17=16 18-202=15 203-219=17\n"},
    {"24,3-217,25",
     "0-2: 0-219=2\n"
     "3-23: 0-2=2 3-21=3 22-182=2 183-216=20 217-219=2\n"
     "24-24: 0-219=2\n"
     "25-91: 0-2=18 3-216=1 217-219=18\n"
     "92-137: 0-2=18 3-217=1 218-219=18\n"
     "138-139: 0-219=18\n"},
    {"8,8-212,30",
     "0-8: 0-18=13 19-201=12 202-219=14\n"
     "9-29: 0-18=10 19-201=2 202-219=11\n"
     "30-131: 0-7=10 8-211=1 212-219=11\n"
     "132-139: 0-17=16 18-202=15 203-219=17\n"},
    {"8,8-212,29",
     "0-2: 0-14=13 15-205=12 206-219=14\n"
     "3-3: 0-4=13 5-214=2 215-219=14\n"
     "4-4: 0-3=13 4-215=2 216-219=14\n"
     "5-7: 0-2=13 3-216=2 217-219=14\n"
     "8-16: 0-2=13 3-192=2 193-211=20 212-216=2 217-219=14\n"
     "17-27: 0-2=10 3-192=2 193-211=20 212-216=2 217-219=11\n"
     "28-28: 0-2=10 3-216=2 217-219=11\n"
     "29-131: 0-7=10 8-211=1 212-219=11\n"
     "132-139: 0-17=16 18-202=15 203-219=17\n"},
    {"3,3-217,24",
     "0-2: 0-219=2\n"
     "3-22: 0-197=2 198-216=20 217-219=2\n"
     "23-23: 0-219=2\n"
     "24-137: 0-2=18 3-217=1 218-219=18\n"
     "138-139: 0-219=18\n"},
    {"3,3-217,25",
     "0-2: 0-219=2\n"
     "3-23: 0-182=2 183-216=20 217-219=2\n"
     "24-24: 0-219=2\n"
     "25-91: 0-2=18 3-216=1 217-219=18\n"
     "92-137: 0-2=18 3-217=1 218-219=18\n"
     "138-139: 0-219=18\n"},
    {"",
     "0-6: 0-27=13 28-191=12 192-219=14\n"
     "7-27: 0-6=13 7-212=1 213-219=14\n"
     "28-111: 0-6=10 7-212=1 213-219=11\n"
     "112-132: 0-6=16 7-212=1 213-219=17\n"
     "133-139: 0-27=16 28-191=15 192-219=17\n"},
    {"",
     "0-2: 0-219=18\n"
     "3-136: 0-2=18 3-216=1 217-219=18\n"
     "137-139: 0-219=18\n"},
};

static char map[8192];

static void row_runs(HWND hwnd, const RECT *window, int y, char *out)
{
    int x, start = 0, width = window->right - window->left;
    LRESULT previous = -99, hit;

    *out = 0;
    for (x = 0; x <= width; x++)
    {
        hit = x == width ? -100 : SendMessageA(hwnd, WM_NCHITTEST, 0, MAKELPARAM(window->left + x, window->top + y));
        if (hit != previous)
        {
            if (previous != -99) out += sprintf(out, " %d-%d=%ld", start, x - 1, (long)previous);
            previous = hit;
            start = x;
        }
    }
}

static int check(int i, const struct map *expect)
{
    char line[1024], previous[1024], title_bar[64];
    TITLEBARINFO info;
    RECT window;
    HWND hwnd;
    int y, from = 0, height, ok;
    const char *a, *b;

    hwnd = CreateWindowExA(windows[i].ex, "frame-hit-test", windows[i].name, windows[i].style | WS_VISIBLE,
                           60, 60, 220, 140, NULL, NULL, NULL, NULL);
    GetWindowRect(hwnd, &window);
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    GetTitleBarInfo(hwnd, &info);
    sprintf(title_bar, "%ld,%ld-%ld,%ld", info.rcTitleBar.left - window.left, info.rcTitleBar.top - window.top,
            info.rcTitleBar.right - window.left, info.rcTitleBar.bottom - window.top);
    height = window.bottom - window.top;
    map[0] = previous[0] = 0;
    for (y = 0; y <= height; y++)
    {
        if (y < height) row_runs(hwnd, &window, y, line);
        else strcpy(line, "end");
        if (y && strcmp(line, previous))
            sprintf(map + strlen(map), "%d-%d:%s\n", from, y - 1, previous), from = y;
        strcpy(previous, line);
    }
    DestroyWindow(hwnd);
    ok = !strcmp(map, expect->rows) && (!*expect->title_bar || !strcmp(title_bar, expect->title_bar));
    printf("%s %s: title bar %s (expected %s)\n", ok ? "PASS" : "FAIL", windows[i].name, title_bar,
           *expect->title_bar ? expect->title_bar : "any");
    if (!ok)
    {
        for (a = map, b = expect->rows; *a && *a == *b; a++, b++);
        while (a > map && a[-1] != '\n') a--, b--;
        printf("  got      %.*s\n  expected %.*s\n", (int)strcspn(a, "\n"), a, (int)strcspn(b, "\n"), b);
    }
    return !ok;
}

int main(void)
{
    WNDCLASSA wc = {0};
    WCHAR file[MAX_PATH] = {0}, color[64] = {0};
    char shell[16] = "";
    const struct map *maps = NULL;
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSX), failures = 0;
    unsigned int i;

    ReleaseDC(NULL, dc);
    /* The XP shell's session may leave the variable unset */
    if (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) - 1 >= sizeof(shell) - 1)
        lstrcpyA(shell, "xp");
    GetCurrentThemeName(file, MAX_PATH, color, 64, NULL, 0);
    if (dpi == 96 && IsThemeActive())
    {
        if (!lstrcmpiA(shell, "xp") && GetSystemMetrics(SM_CYCAPTION) == 26 && GetSystemMetrics(SM_CXFRAME) == 4
            && wcsstr(file, L"una") && !lstrcmpiW(color, L"NormalColor"))
            maps = xp_maps;
        else if (!lstrcmpiA(shell, "win7") && GetSystemMetrics(SM_CYCAPTION) == 22
                 && GetSystemMetrics(SM_CXFRAME) == 8)
            maps = win7_maps;
    }
    if (!maps)
    {
        printf("SKIP: not the XP shell with Luna Blue or the Windows 7 shell with Windows 7 Basic, at 96 DPI\n");
        return 0;
    }
    wc.lpfnWndProc = DefWindowProcA;
    wc.lpszClassName = "frame-hit-test";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassA(&wc);
    for (i = 0; i < sizeof(windows) / sizeof(windows[0]); i++) failures += check(i, &maps[i]);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
