/* combo-states: the theme parts and states with which a combo box is painted, as an owner sees
 * them: normal, hot, pressed, focused and disabled (Wine patch 0500).
 *   combo-states-test */
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>
#define W 200
static HWND f, c, o;
static DWORD a[W * 40];
static HTHEME t;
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
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_DRAWITEM) {
        DRAWITEMSTRUCT *d = (void *)l;
        if (d->itemState & ODS_COMBOBOXEDIT) {
            extern RECT di;
            di = d->rcItem;
            extern int ds;
            ds = d->itemState;
        }
        COLORREF k = GetBkColor(d->hDC);
        extern COLORREF bk;
        bk = k;
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}
RECT di;
int ds;
COLORREF bk;
static HDC mem(DWORD *p, HBITMAP *bm, void **bits, int h)
{
    (void)p;
    BITMAPINFO i = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = W, .biHeight = -h, .biPlanes = 1, .biBitCount = 32}};
    HDC d = CreateCompatibleDC(0);
    *bm = CreateDIBSection(d, &i, 0, bits, 0, 0);
    SelectObject(d, *bm);
    return d;
}
static void test(const char *n)
{
    RECT r;
    GetClientRect(c, &r);
    int h = r.bottom, w = r.right;
    COMBOBOXINFO ci = {.cbSize = sizeof ci};
    GetComboBoxInfo(c, &ci);
    HBITMAP bm;
    void *bits;
    HDC d = mem(a, &bm, &bits, h), s = GetDC(0);
    POINT p = {0, 0};
    ClientToScreen(c, &p);
    pump(700);
    BitBlt(d, 0, 0, w, h, s, p.x, p.y, SRCCOPY);
    GdiFlush();
    memcpy(a, bits, W * h * 4);
    printf("%-22s draw %ld,%ld-%ld,%ld st %x bk %06lx item %ld,%ld-%ld,%ld button %ld,%ld-%ld,%ld frame %06lx %06lx "
           "%06lx btn "
           "%06lx\n",
           n, di.left, di.top, di.right, di.bottom, ds, bk, ci.rcItem.left, ci.rcItem.top, ci.rcItem.right,
           ci.rcItem.bottom, ci.rcButton.left, ci.rcButton.top, ci.rcButton.right, ci.rcButton.bottom,
           a[0] & 0xffffff, a[W * (h / 2)] & 0xffffff, a[W * (h / 2) + 1] & 0xffffff,
           a[W * (h / 2) + w - 4] & 0xffffff);
    int best = 1 << 30;
    for (int l = -1; l < 2; l++)
        for (int tt = 0; tt < 2; tt++)
            for (int rr = 0; rr < 2; rr++)
                for (int bb = 0; bb < 2; bb++)
                    for (int bp = 4; bp <= 5; bp++)
                        for (int bs = 1; bs <= 4; bs++)
                            for (int qs = 1; qs <= 4; qs++) {
                                RECT z = {0, 0, w, h};
                                FillRect(d, &z, GetSysColorBrush(COLOR_BTNFACE));
                                DrawThemeBackground(t, d, bp, bs, &z, 0);
                                RECT y = {ci.rcButton.left + l, tt, w - rr, h - bb};
                                DrawThemeBackground(t, d, 6, qs, &y, 0);
                                GdiFlush();
                                DWORD *v = bits;
                                int e = 0;
                                for (int j = 0; j < h; j++)
                                    for (int i = 0; i < w; i++) {
                                        POINT k = {i, j};
                                        if (PtInRect(&ci.rcItem, k)) continue;
                                        e += (v[j * W + i] ^ a[j * W + i]) & 0xffffff ? 1 : 0;
                                    }
                                if (e <= best) {
                                    if (e < best) printf("\n   ");
                                    best = e;
                                    printf(" %d.%d+6.%d l%d t%d r%d b%d:%d", bp, bs, qs, l, tt, rr, bb, e);
                                }
                            }
    printf("\n");
}
int main()
{
    INITCOMMONCONTROLSEX x = {8, ICC_USEREX_CLASSES};
    InitCommonControlsEx(&x);
    WNDCLASSW k = {0};
    k.lpfnWndProc = wp;
    k.hbrBackground = (void *)(COLOR_BTNFACE + 1);
    k.lpszClassName = L"cbt";
    RegisterClassW(&k);
    SetCursorPos(700, 700);
    f = CreateWindowExW(WS_EX_TOPMOST, L"cbt", L"cbt", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, 0, 0,
                        0, 0);
    o = CreateWindowW(L"Edit", L"other", WS_CHILD | WS_VISIBLE, 20, 20, 100, 20, f, 0, 0, 0);
    for (int ex = 0; ex < 3; ex++) {
        c = CreateWindowW(L"ComboBox", L"",
                          WS_CHILD | WS_VISIBLE |
                              (ex == 0   ? CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED
                               : ex == 1 ? CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS
                                         : CBS_DROPDOWN | CBS_OWNERDRAWFIXED),
                          20, 60, 180, 120, f, 0, 0, 0);
        SendMessageW(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 1);
        HWND old = c;
        SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"abc");
        SendMessageW(c, CB_SETCURSEL, 0, 0);
        printf("== kind %d\n", ex);
        t = OpenThemeData(c, L"ComboBox");
        COMBOBOXINFO ci = {.cbSize = sizeof ci};
        GetComboBoxInfo(c, &ci);
        SetForegroundWindow(f);
        POINT p = {30, 8}, q = {ci.rcButton.left + 5, 8};
        ClientToScreen(c, &p);
        ClientToScreen(c, &q);
        SetFocus(o);
        test("normal");
        SetCursorPos(p.x, p.y);
        test("mouse on text");
        SetCursorPos(q.x, q.y);
        test("mouse on arrow");
        SetCursorPos(700, 700);
        SetFocus(c);
        test("focus");
        SetCursorPos(p.x, p.y);
        test("focus, mouse on text");
        SetCursorPos(q.x, q.y);
        test("focus, mouse on arrow");
        SendMessageW(c, CB_SHOWDROPDOWN, 1, 0);
        test("open");
        SetCursorPos(700, 700);
        test("open, mouse away");
        SendMessageW(c, CB_SHOWDROPDOWN, 0, 0);
        SetFocus(o);
        EnableWindow(c, 0);
        test("disabled");
        EnableWindow(c, 1);
        SetActiveWindow(0);
        DestroyWindow(old);
    }
    return 0;
}
