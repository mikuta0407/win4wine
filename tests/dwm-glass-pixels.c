/* What Windows 7's desktop window manager draws for a fully transparent
 * blur-behind window over known colours, for given colorization parameters.
 * Black box: its own two windows and pixels read back from the screen. The
 * parameters are changed in preview mode (not saved) and put back.
 *
 *   dwm-glass-pixels tint   one "bg params -> pixel" line per sample
 *   dwm-glass-pixels tint frame   the same through an extended window frame
 *   dwm-glass-pixels blur   pixels across a black/white edge behind the glass
 *
 * The window is clicked first, so the glass is an active window's.
 *
 * x86_64-w64-mingw32-gcc -O2 -Wall -o dwm-glass-pixels.exe dwm-glass-pixels.c -ldwmapi -lgdi32 */
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct { DWORD v[7]; } PARAMS;
static HRESULT (WINAPI *get_params)(PARAMS *);
static HRESULT (WINAPI *set_params)(PARAMS *, UINT);
static HWND back, glass;
static int split;
static COLORREF bg_color;
static DWORD paints;
#define GW 480
#define GH 240
static int sw, sh, gx, gy;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; HBRUSH b;
        GetClientRect(h, &r);
        if (h != glass) paints++;
        if (h == glass) FillRect(dc, &r, GetStockObject(BLACK_BRUSH));
        else if (split) {
            RECT half = r; half.right = sw / 2;
            FillRect(dc, &half, GetStockObject(BLACK_BRUSH));
            half.left = sw / 2; half.right = r.right;
            FillRect(dc, &half, GetStockObject(WHITE_BRUSH));
        } else {
            b = CreateSolidBrush(bg_color); FillRect(dc, &r, b); DeleteObject(b);
        }
        EndPaint(h, &ps);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static void settle(int ms)
{
    MSG msg; DWORD end = GetTickCount() + ms;
    DwmFlush();
    do { while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg); Sleep(10); }
    while ((int)(end - GetTickCount()) > 0);
    DwmFlush();
}

static void grab(int x, int y, int w, DWORD *out)
{
    HDC screen = GetDC(0), mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -1, 1, 32, BI_RGB}};
    void *bits; HBITMAP bm = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, 0, 0);
    HGDIOBJ old = SelectObject(mem, bm);
    BitBlt(mem, 0, 0, w, 1, screen, x, y, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    memcpy(out, bits, w * 4);
    SelectObject(mem, old); DeleteObject(bm); DeleteDC(mem); ReleaseDC(0, screen);
}

static void background(COLORREF c)
{
    /* hidden and shown again: a repaint alone does not always reach the
     * screen in a virtual machine */
    bg_color = c;
    ShowWindow(back, SW_HIDE);
    ShowWindow(back, SW_SHOWNOACTIVATE);
    SetWindowPos(glass, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    InvalidateRect(back, 0, FALSE); UpdateWindow(back);
}

static const BYTE bgs[][3] = {
    {0,0,0}, {255,255,255}, {255,0,0}, {0,255,0}, {0,0,255}, {128,128,128}, {64,160,208}, {200,100,30}, {20,40,60},
};
#define NBG (sizeof(bgs) / sizeof(bgs[0]))

static void sample(const PARAMS *p)
{
    PARAMS set = *p, now; unsigned i; int k; DWORD px, ref;
    set_params(&set, 1);
    for (i = 0; i < NBG; i++) {
        background(RGB(bgs[i][0], bgs[i][1], bgs[i][2]));
        /* wait until the screen shows the new background, then once more */
        for (k = 0; k < 40; k++) {
            settle(30);
            grab(20, gy + GH / 2, 1, &ref);
            if ((ref & 0xffffff) == (DWORD)((bgs[i][0] << 16) | (bgs[i][1] << 8) | bgs[i][2])) break;
        }
        settle(30);
        grab(gx + GW / 2, gy + GH / 2, 1, &px);
        get_params(&now);
        printf("%06lx", (unsigned long)((bgs[i][0] << 16) | (bgs[i][1] << 8) | bgs[i][2]));
        for (k = 0; k < 7; k++) printf(" %lx", set.v[k]);
        printf(" %06lx %06lx%s\n", px & 0xffffff, ref & 0xffffff,
               memcmp(&now.v[2], &set.v[2], 12) ? " changed-under-us" : "");
    }
}

static unsigned rnd(void) { static unsigned s = 12345; s = s * 1103515245 + 12345; return s >> 16; }

int main(int argc, char **argv)
{
    WNDCLASSA wc = {0};
    DWM_BLURBEHIND bb = {DWM_BB_ENABLE, TRUE, 0, FALSE};
    HMODULE dwm = GetModuleHandleA("dwmapi.dll");
    PARAMS saved, p;
    BOOL on = FALSE;
    int i, j, frame;

    setvbuf(stdout, NULL, _IONBF, 0);
    SetProcessDPIAware();
    get_params = (void *)GetProcAddress(dwm, (LPCSTR)127);
    set_params = (void *)GetProcAddress(dwm, (LPCSTR)131);
    if (!get_params || !set_params || DwmIsCompositionEnabled(&on) || !on) { puts("no composition"); return 1; }
    if (get_params(&saved)) { puts("cannot read parameters"); return 1; }
    if (argc == 9 && !strcmp(argv[1], "restore")) {
        /* after a run that was stopped: the values its first line printed */
        for (i = 0; i < 7; i++) p.v[i] = strtoul(argv[2 + i], 0, 16);
        set_params(&p, 1);
        get_params(&saved);
        printf("restored %s\n", memcmp(&p, &saved, sizeof(p)) ? "NO" : "yes");
        return 0;
    }
    printf("# saved");
    for (i = 0; i < 7; i++) printf(" %lx", saved.v[i]);
    printf("\n");

    sw = GetSystemMetrics(SM_CXSCREEN); sh = GetSystemMetrics(SM_CYSCREEN);
    gx = (sw - GW) / 2; gy = (sh - GH) / 2;
    wc.lpfnWndProc = proc; wc.lpszClassName = "glasspixels"; wc.hCursor = 0;
    RegisterClassA(&wc);
    back = CreateWindowExA(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "glasspixels", "", WS_POPUP, 0, 0, sw, sh, 0, 0, 0, 0);
    /* "tint frame": an ordinary window whose whole client area is its frame */
    frame = argc > 2 && !strcmp(argv[2], "frame");
    glass = CreateWindowExA(WS_EX_TOPMOST | (frame ? 0 : WS_EX_TOOLWINDOW), "glasspixels", "",
                            frame ? WS_OVERLAPPEDWINDOW : WS_POPUP, gx, gy, GW, GH, 0, 0, 0, 0);
    { BOOL off = TRUE;
      DwmSetWindowAttribute(back, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off));
      DwmSetWindowAttribute(glass, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off)); }
    ShowWindow(back, SW_SHOW);
    if (frame) {
        MARGINS all = {-1, -1, -1, -1};
        DwmExtendFrameIntoClientArea(glass, &all);
    }
    else DwmEnableBlurBehindWindow(glass, &bb);
    ShowWindow(glass, SW_SHOW);
    /* DWM draws an active window's glass differently, and a scheduled task may
     * not take the foreground: a click gives it */
    settle(200);
    SetCursorPos(sw / 2, sh / 2);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    settle(300);
    printf("# active %d\n", GetForegroundWindow() == glass);
    SetCursorPos(sw / 2, 4);   /* not the bottom right corner: that is Aero Peek */
    printf("# screen %dx%d\n", sw, sh);
    settle(800);

    if (argc > 1 && !strcmp(argv[1], "blur")) {
        DWORD line[121];
        split = 1;
        InvalidateRect(back, 0, FALSE); UpdateWindow(back);
        p = saved; p.v[0] = 0xff000000; p.v[1] = 0; p.v[2] = 0; p.v[3] = 0; p.v[4] = 100; p.v[5] = 0; p.v[6] = 0;
        set_params(&p, 1);
        settle(500);
        grab(sw / 2 - 60, gy + GH / 2, 121, line);
        printf("edge");
        for (i = 0; i < 121; i++) printf(" %06lx", line[i] & 0xffffff);
        printf("\n");
    } else if (argc > 1 && !strcmp(argv[1], "hold")) {
        DWORD a, b;
        p = saved; set_params(&p, 1);
        background(RGB(255, 0, 0));
        settle(500);
        grab(20, gy + GH / 2, 1, &a); grab(gx + GW / 2, gy + GH / 2, 1, &b);
        printf("outside %06lx glass %06lx paint-color %06lx\n", a & 0xffffff, b & 0xffffff, (unsigned long)bg_color);
        settle(20000);
    } else if (argc > 1 && !strcmp(argv[1], "dbg")) {
        unsigned n; int t;
        for (n = 1; n < 5; n++) {
            DWORD a; HDC dc; COLORREF w; DWORD before = paints;
            background(RGB(bgs[n][0], bgs[n][1], bgs[n][2]));
            printf("%02x%02x%02x: painted %lu", bgs[n][0], bgs[n][1], bgs[n][2], (unsigned long)(paints - before));
            for (t = 0; t < 3; t++) {
                settle(t == 2 ? 2000 : 300);
                grab(20, gy + GH / 2, 1, &a);
                dc = GetDC(back); w = GetPixel(dc, 20, gy + GH / 2); ReleaseDC(back, dc);
                printf("  screen %06lx window %06lx", a & 0xffffff, (unsigned long)w);
            }
            {
                POINT pt = {20, gy + GH / 2};
                HWND at = WindowFromPoint(pt); RECT r = {0};
                if (at) GetWindowRect(at, &r);
                printf("  at-ref: ours %d rect %ld,%ld,%ld,%ld topmost %d\n", at == back, r.left, r.top, r.right, r.bottom,
                       at && (GetWindowLongA(at, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
            }
        }
    } else if (argc > 1 && !strcmp(argv[1], "where")) {
        /* which parts of a row show the painted colour, at several settings */
        static const PARAMS sets[] = {{{0xff409efe, 0, 27, 0, 73, 0, 0}}, {{0xff409efe, 0xfff08020, 0, 0, 100, 0, 0}},
                                      {{0xff409efe, 0xfff08020, 0, 0, 0, 0, 0}}};
        int s, x;
        for (s = 0; s < 3; s++) {
            PARAMS q = sets[s];
            set_params(&q, 1);
            background(RGB(255, 255, 255));
            settle(600);
            printf("set %d:", s);
            for (x = 20; x < sw; x += 160) { DWORD px; grab(x, gy + GH / 2, 1, &px); printf(" %d=%06lx", x, px & 0xffffff); }
            printf("\n");
        }
    } else {
        static const DWORD levels[] = {0, 8, 27, 50, 73, 100, 120};
        /* one layer at a time */
        for (j = 4; j >= 2; j--)
            for (i = 0; i < 7; i++) {
                PARAMS one = {{0xff409efe, 0xfff08020, 0, 0, 0, 0, 0}};
                one.v[j] = levels[i];
                sample(&one);
            }
        /* mixtures */
        for (i = 0; i < 60; i++) {
            PARAMS r = {{0, 0, 0, 0, 0, 0, 0}};
            r.v[0] = 0xff000000 | (rnd() & 0xff) << 16 | (rnd() & 0xff) << 8 | (rnd() & 0xff);
            r.v[1] = 0xff000000 | (rnd() & 0xff) << 16 | (rnd() & 0xff) << 8 | (rnd() & 0xff);
            r.v[2] = rnd() % 101; r.v[3] = rnd() % 101; r.v[4] = rnd() % 101;
            r.v[5] = 0; r.v[6] = i % 10 == 9;
            sample(&r);
        }
    }
    set_params(&saved, 1);
    get_params(&p);
    printf("# restored %s\n", memcmp(&p, &saved, sizeof(p)) ? "NO" : "yes");
    return 0;
}
