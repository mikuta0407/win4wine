/* defer-window-pos: the order of the messages and the pixels that EndDeferWindowPos leaves when
 * several overlapping children move (Wine patch 0499).
 *   defer-window-pos-test */
#include <windows.h>
#include <stdio.h>
static int on;
static const COLORREF col[] = {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255)};
static LRESULT CALLBACK cp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int id = GetDlgCtrlID(h);
    if (on && (m == WM_WINDOWPOSCHANGING || m == WM_WINDOWPOSCHANGED || m == WM_NCCALCSIZE || m == WM_MOVE ||
               m == WM_SIZE || m == WM_ERASEBKGND || m == WM_PAINT || m == WM_NCPAINT || m == WM_CHILDACTIVATE)) {
        printf(" %d:%s", id,
               m == WM_WINDOWPOSCHANGING  ? "changing"
               : m == WM_WINDOWPOSCHANGED ? "changed"
               : m == WM_NCCALCSIZE       ? "calc"
               : m == WM_MOVE             ? "move"
               : m == WM_SIZE             ? "size"
               : m == WM_ERASEBKGND       ? "erase"
               : m == WM_PAINT            ? "paint"
               : m == WM_NCPAINT          ? "ncpaint"
                                          : "activate");
        if (m == WM_WINDOWPOSCHANGING || m == WM_WINDOWPOSCHANGED) printf("(%x)", ((WINDOWPOS *)l)->flags);
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT p;
        HDC d = BeginPaint(h, &p);
        RECT r;
        GetClientRect(h, &r);
        if (on) printf("[%ld,%ld-%ld,%ld]", p.rcPaint.left, p.rcPaint.top, p.rcPaint.right, p.rcPaint.bottom);
        HBRUSH b = CreateSolidBrush(col[id - 1]);
        FillRect(d, &r, b);
        DeleteObject(b);
        EndPaint(h, &p);
        return 0;
    }
    if (m == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)w, &r, GetStockObject(WHITE_BRUSH));
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}
static void pump(int ms)
{
    DWORD e = GetTickCount() + ms;
    MSG m;
    while ((int)(e - GetTickCount()) > 0) {
        while (PeekMessageW(&m, 0, 0, 0, 1)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(5);
    }
}
static LRESULT CALLBACK fp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (on && (m == WM_ERASEBKGND || m == WM_PAINT)) printf(" P:%s", m == WM_PAINT ? "paint" : "erase");
    return DefWindowProcW(h, m, w, l);
}
int main()
{
    static const struct {
        const char *n;
        int r[3][4], q[3][4];
        UINT f;
        DWORD cs;
    } t[] = {{"swap",
              {{0, 0, 50, 50}, {50, 0, 50, 50}, {0, 60, 50, 20}},
              {{50, 0, 50, 50}, {0, 0, 50, 50}, {60, 60, 50, 20}},
              0,
              0},
             {"grow over labels",
              {{0, 0, 100, 50}, {0, 60, 40, 20}, {50, 60, 40, 20}},
              {{0, 0, 100, 90}, {0, 100, 40, 20}, {50, 100, 40, 20}},
              0,
              0},
             {"grow, clipsiblings",
              {{0, 0, 100, 50}, {0, 60, 40, 20}, {50, 60, 40, 20}},
              {{0, 0, 100, 90}, {0, 100, 40, 20}, {50, 100, 40, 20}},
              0,
              WS_CLIPSIBLINGS},
             {"one by one",
              {{0, 0, 100, 50}, {0, 60, 40, 20}, {50, 60, 40, 20}},
              {{0, 0, 100, 90}, {0, 100, 40, 20}, {50, 100, 40, 20}},
              1,
              0},
             {"apart",
              {{0, 0, 40, 20}, {0, 30, 40, 20}, {0, 60, 40, 20}},
              {{100, 0, 40, 20}, {100, 30, 40, 20}, {100, 60, 40, 20}},
              0,
              0}};
    WNDCLASSW k = {0};
    k.lpfnWndProc = cp;
    k.lpszClassName = L"dwc";
    RegisterClassW(&k);
    k.lpfnWndProc = fp;
    k.lpszClassName = L"dwp";
    k.hbrBackground = GetStockObject(GRAY_BRUSH);
    RegisterClassW(&k);
    SetCursorPos(900, 700);
    for (int i = 0; i < 5; i++) {
        on = 0;
        HWND f = CreateWindowExW(WS_EX_TOPMOST, L"dwp", L"dw", WS_POPUP | WS_VISIBLE, 100, 100, 300, 200, 0, 0, 0,
                                 0),
             c[3];
        for (int j = 2; j >= 0; j--)
            c[j] = CreateWindowW(L"dwc", L"", WS_CHILD | WS_VISIBLE | t[i].cs, t[i].r[j][0], t[i].r[j][1],
                                 t[i].r[j][2], t[i].r[j][3], f, (HMENU)(INT_PTR)(j + 1), 0, 0);
        pump(400);
        printf("== %s\n", t[i].n);
        on = 1;
        if (t[i].f)
            for (int j = 0; j < 3; j++)
                SetWindowPos(c[j], 0, t[i].q[j][0], t[i].q[j][1], t[i].q[j][2], t[i].q[j][3],
                             SWP_NOZORDER | SWP_NOACTIVATE);
        else {
            HDWP d = BeginDeferWindowPos(3);
            for (int j = 0; j < 3; j++)
                d = DeferWindowPos(d, c[j], 0, t[i].q[j][0], t[i].q[j][1], t[i].q[j][2], t[i].q[j][3],
                                   SWP_NOZORDER | SWP_NOACTIVATE);
            printf(" end:");
            EndDeferWindowPos(d);
        }
        printf("\n returned\n");
        HDC s = GetDC(f);
        printf(" pixels");
        for (int j = 0; j < 3; j++) printf(" %06lx", GetPixel(s, t[i].q[j][0] + 5, t[i].q[j][1] + 5));
        printf("\n");
        pump(300);
        printf("\n later");
        for (int j = 0; j < 3; j++) printf(" %06lx", GetPixel(s, t[i].q[j][0] + 5, t[i].q[j][1] + 5));
        printf("\n");
        DestroyWindow(f);
    }
    return 0;
}
