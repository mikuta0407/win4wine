/*
 * scroll-bar-repaint [FILE]: what SetScrollInfo draws when nothing changed (patch
 * win32u-scroll-bar-arrows-when-changed). Paints magenta over a scroll bar, calls, and prints how much magenta is left
 * along its middle and the WinEvents that came. On Windows XP the same values with redraw leave the arrows only (9% of
 * the window's bar here, 13% of the control); without redraw everything stays; enabling and disabling draw all of it.
 * Build as the other probes (tests/build.sh): scroll-bar-repaint-test.exe.
 */
#include <windows.h>
#include <stdio.h>
static HWND w, ctl; static int isctl; static int val, ch;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b)
{ return DefWindowProcA(h, m, a, b); }
static void CALLBACK ev(HWINEVENTHOOK k, DWORD e, HWND h, LONG o, LONG c, DWORD t, DWORD tm) { (void)k; (void)o; (void)c; (void)t; (void)tm; if (h == w || h == ctl) { if (e == EVENT_OBJECT_VALUECHANGE) val++; else ch++; } }
static void pump(void){ MSG m; DWORD t = GetTickCount(); while (GetTickCount() - t < 60) { while (PeekMessageA(&m,0,0,0,PM_REMOVE)) DispatchMessageA(&m); Sleep(5);} }
static void rect(RECT *r)
{
    RECT wr; HWND h = isctl ? ctl : w; GetWindowRect(h, &wr);
    if (isctl) SetRect(r, 0, 0, wr.right - wr.left, wr.bottom - wr.top);
    else { SCROLLBARINFO i = {.cbSize = sizeof(i)}; GetScrollBarInfo(w, OBJID_VSCROLL, &i); *r = i.rcScrollBar; OffsetRect(r, -wr.left, -wr.top); }
}
static void fill(void)
{
    HWND h = isctl ? ctl : w; HDC dc = GetWindowDC(h); RECT r; HBRUSH b = CreateSolidBrush(RGB(255,0,255));
    rect(&r); FillRect(dc, &r, b); DeleteObject(b); ReleaseDC(h, dc); GdiFlush();
}
static int left(void)
{
    HWND h = isctl ? ctl : w; HDC dc = GetWindowDC(h); RECT r; int x, y, n = 0, all = 0; rect(&r);
    x = (r.left + r.right) / 2; for (y = r.top; y < r.bottom; y++) { all++; if (GetPixel(dc, x, y) == RGB(255,0,255)) n++; }
    ReleaseDC(h, dc); return all ? n * 100 / all : -1;
}
static FILE *out;
#define T(name, call) do { int now; val = ch = 0; fill(); call; now = left(); pump(); fprintf(out, "%-34s left now %3d%% later %3d%%  value events %d other %d\n", name, now, left(), val, ch); } while (0)
static void run(const char *what, HWND h, int bar)
{
    SCROLLINFO s = { sizeof(s), SIF_ALL, 0, 100, 10, 20, 0 }, r;
    fprintf(out, "-- %s\n", what);
    SetScrollInfo(h, bar, &s, TRUE); pump();
    T("nothing", (void)0);
    T("same all", SetScrollInfo(h, bar, &s, TRUE));
    r = s; r.fMask = SIF_POS; T("same pos", SetScrollInfo(h, bar, &r, TRUE));
    r = s; r.fMask = SIF_RANGE; T("same range", SetScrollInfo(h, bar, &r, TRUE));
    r = s; r.fMask = SIF_PAGE; T("same page", SetScrollInfo(h, bar, &r, TRUE));
    r = s; r.fMask = SIF_RANGE|SIF_PAGE; T("same range+page", SetScrollInfo(h, bar, &r, TRUE));
    r = s; r.fMask |= SIF_DISABLENOSCROLL; T("same all+disablenoscroll", SetScrollInfo(h, bar, &r, TRUE));
    T("same again", SetScrollInfo(h, bar, &r, TRUE));
    T("same SetScrollPos", SetScrollPos(h, bar, 20, TRUE));
    T("same SetScrollRange", SetScrollRange(h, bar, 0, 100, TRUE));
    T("same all, no redraw", SetScrollInfo(h, bar, &s, FALSE));
    r = s; r.nPos = 40; T("new pos, no redraw", SetScrollInfo(h, bar, &r, FALSE));
    T("then same, redraw", SetScrollInfo(h, bar, &r, TRUE));
    T("then same, redraw 2", SetScrollInfo(h, bar, &r, TRUE));
    r.nPos = 500; T("pos over the end", SetScrollInfo(h, bar, &r, TRUE));
    T("over the end again", SetScrollInfo(h, bar, &r, TRUE));
    r.nPos = 20; T("back", SetScrollInfo(h, bar, &r, TRUE));
    r = s; r.nMax = 101; T("max +1", SetScrollInfo(h, bar, &r, TRUE));
    r.nMax = 5; r.fMask |= SIF_DISABLENOSCROLL; T("disable", SetScrollInfo(h, bar, &r, TRUE));
    T("disable again", SetScrollInfo(h, bar, &r, TRUE));
    T("enable", SetScrollInfo(h, bar, &s, TRUE));
}
int main(int argc, char **argv)
{
    WNDCLASSA c = {.hInstance = 0}; HWINEVENTHOOK k; LARGE_INTEGER f, a, b; int i; SCROLLINFO s = { sizeof(s), SIF_ALL, 0, 100, 10, 20, 0 };
    out = argc > 1 ? fopen(argv[1], "w") : stdout;
    c.lpfnWndProc = proc; c.lpszClassName = "sb"; c.hbrBackground = (HBRUSH)(COLOR_WINDOW+1); c.hCursor = LoadCursor(0, IDC_ARROW); RegisterClassA(&c);
    w = CreateWindowA("sb", "sb", WS_OVERLAPPEDWINDOW|WS_VSCROLL|WS_VISIBLE, 60, 60, 400, 400, 0, 0, 0, 0);
    ctl = CreateWindowA("SCROLLBAR", "", WS_CHILD|WS_VISIBLE|SBS_VERT, 20, 20, 17, 250, w, 0, 0, 0);
    SetForegroundWindow(w); SetWindowPos(w, HWND_TOPMOST, 0,0,0,0, SWP_NOMOVE|SWP_NOSIZE); pump(); pump(); pump();
    k = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_ACCELERATORCHANGE, 0, ev, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    run("window bar", w, SB_VERT); isctl = 1; run("control", ctl, SB_CTL);
    QueryPerformanceFrequency(&f); SetScrollInfo(w, SB_VERT, &s, TRUE); QueryPerformanceCounter(&a);
    for (i = 0; i < 1000; i++) SetScrollInfo(w, SB_VERT, &s, TRUE);
    GdiFlush();
    QueryPerformanceCounter(&b); fprintf(out, "1000 same calls: %.1f ms\n", (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
    UnhookWinEvent(k); fclose(out); return 0;
}
