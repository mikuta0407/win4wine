/* combo-hint: the hint of combo boxes (CB_SETCUEBANNER): results, when it is shown, and its
 * colours (Wine patch 0500).
 *   combo-hint-test */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
static HWND f;
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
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
static void scan(HWND c, const char *n)
{
    BYTE *p = (BYTE *)GetWindowLongPtrW(c, 0);
    printf("%s data", n);
    if (!p) {
        printf(" none\n");
        return;
    }
    for (int o = 0; o < 0x180; o += 4) {
        WCHAR *q = *(WCHAR **)(p + o);
        if ((ULONG_PTR)q > 0x10000 && !IsBadReadPtr(q, 20) && !memcmp(q, L"Hint", 8)) printf(" text@%x", o);
    }
    printf("\n");
}
static void colours(HWND c, const char *n)
{
    RECT r;
    GetClientRect(c, &r);
    pump(500);
    HDC s = GetDC(0);
    POINT p = {0, 0};
    ClientToScreen(c, &p);
    HDC d = CreateCompatibleDC(0);
    BITMAPINFO i = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER),
                                  .biWidth = r.right,
                                  .biHeight = -r.bottom,
                                  .biPlanes = 1,
                                  .biBitCount = 32}};
    void *b;
    HBITMAP bm = CreateDIBSection(d, &i, 0, &b, 0, 0);
    SelectObject(d, bm);
    BitBlt(d, 0, 0, r.right, r.bottom, s, p.x, p.y, SRCCOPY);
    DWORD *x = b;
    int dark = 0x300, cnt = 0, l = 999, t = 999, R = 0, B = 0;
    DWORD dk = 0;
    DWORD bg = x[(r.bottom / 2) * r.right + r.right - 30] & 0xffffff;
    for (int y = 4; y < r.bottom - 4; y++)
        for (int z = 4; z < r.right - 22; z++) {
            DWORD v = x[y * r.right + z] & 0xffffff;
            if (v == bg) continue;
            int g = (v & 255) + ((v >> 8) & 255) + (v >> 16);
            cnt++;
            if (z < l) l = z;
            if (z > R) R = z;
            if (y < t) t = y;
            if (y > B) B = y;
            if (g < dark) {
                dark = g;
                dk = v;
            }
        }
    printf("%s pixels %d,%d-%d,%d count %d darkest %06lx bg %06lx\n", n, l, t, R, B, cnt, dk, bg);
    ReleaseDC(0, s);
    DeleteDC(d);
    DeleteObject(bm);
}
static void get(HWND c, const char *n)
{
    WCHAR b[64];
    for (int s = 0; s < 3; s++) {
        memset(b, 0x55, sizeof b);
        int sz[] = {64, 5, 0};
        LRESULT r = SendMessageW(c, CB_GETCUEBANNER, (WPARAM)b, sz[s]);
        printf("%s get(%d) %ld '%ls'\n", n, sz[s], (long)r,
               sz[s] ? (b[63] = 0, b[0] == 0x5555 ? L"untouched" : b) : L"-");
    }
}
int main()
{
    INITCOMMONCONTROLSEX x = {8, ICC_USEREX_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&x);
    WNDCLASSW k = {0};
    k.lpfnWndProc = wp;
    k.hbrBackground = (void *)(COLOR_BTNFACE + 1);
    k.lpszClassName = L"cuet";
    RegisterClassW(&k);
    SetCursorPos(900, 700);
    f = CreateWindowExW(WS_EX_TOPMOST, L"cuet", L"cue", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, 0, 0,
                        0, 0);
    HWND o = CreateWindowW(L"Edit", L"other", WS_CHILD | WS_VISIBLE, 20, 20, 100, 20, f, 0, 0, 0);
    HFONT fn = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    struct {
        const char *n;
        DWORD s;
    } v[] = {{"list", CBS_DROPDOWNLIST},
             {"edit", CBS_DROPDOWN},
             {"simple", CBS_SIMPLE},
             {"ownerdraw", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED},
             {"ownerstr", CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS}};
    for (int i = 0; i < 5; i++) {
        HWND c = CreateWindowW(L"ComboBox", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | v[i].s, 20, 60, 200, 120, f,
                               0, 0, 0);
        SendMessageW(c, WM_SETFONT, (WPARAM)fn, 0);
        const char *n = v[i].n;
        get(c, n);
        SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"Item one");
        SetForegroundWindow(f);
        SetFocus(o);
        WCHAR h[] = L"Hint text here";
        LRESULT r = SendMessageW(c, CB_SETCUEBANNER, 0, (LPARAM)h);
        printf("%s set %ld\n", n, (long)r);
        scan(c, n);
        h[0] = 'X';
        get(c, n);
        HWND e = GetWindow(c, GW_CHILD);
        if (e) {
            WCHAR b[64] = L"";
            LRESULT q = SendMessageW(e, EM_GETCUEBANNER, (WPARAM)b, 64);
            printf("%s edit %ld '%ls'\n", n, (long)q, b);
        }
        WCHAR w[64] = L"?";
        int tl = GetWindowTextW(c, w, 64);
        printf("%s window text %d '%ls'\n", n, tl, w);
        colours(c, n);
        SetFocus(c);
        colours(c, "  focus");
        SetFocus(o);
        EnableWindow(c, 0);
        colours(c, "  disabled");
        EnableWindow(c, 1);
        SendMessageW(c, CB_SETCURSEL, 0, 0);
        colours(c, "  selected");
        SendMessageW(c, CB_SETCURSEL, -1, 0);
        colours(c, "  unselected");
        r = SendMessageW(c, CB_SETCUEBANNER, 0, (LPARAM)L"");
        printf("%s set empty %ld\n", n, (long)r);
        colours(c, "  empty");
        r = SendMessageW(c, CB_SETCUEBANNER, 1, (LPARAM)L"Hint again");
        printf("%s set wparam 1 %ld\n", n, (long)r);
        if (e) {
            SetFocus(c);
            colours(c, "  focus w1");
            SetFocus(o);
        }
        r = SendMessageW(c, CB_SETCUEBANNER, 0, 0);
        printf("%s set null %ld\n", n, (long)r);
        get(c, n);
        DestroyWindow(c);
    }
    return 0;
}
