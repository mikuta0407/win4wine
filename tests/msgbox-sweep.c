/* msgbox-sweep: the layout of several hundred message boxes: type, icon, the text's measured
 * size, the client area, the text's and the buttons' rectangles (Wine patch 0461).
 *   msgbox-sweep-test
 * Compare the output with that of the reference machine. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
static HHOOK hook;
static wchar_t text[4000];
static int icon, tw, th, type;

static void at(HWND h, HWND c, RECT *r)
{
    GetWindowRect(c, r);
    MapWindowPoints(0, h, (POINT *)r, 2);
}

static LRESULT CALLBACK cbt(int code, WPARAM w, LPARAM l)
{
    if (code == HCBT_ACTIVATE) {
        HWND h = (HWND)w, c;
        RECT cl, r, t = {0}, b[4];
        int n = 0, i;
        wchar_t cls[32];
        GetClassNameW(h, cls, 32);
        if (!wcscmp(cls, L"#32770")) {
            GetClientRect(h, &cl);
            at(h, GetDlgItem(h, 65535), &t);
            for (c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
                GetClassNameW(c, cls, 32);
                if (!wcsicmp(cls, L"Button") && (GetWindowLongW(c, GWL_STYLE) & WS_VISIBLE)) {
                    at(h, c, &r);
                    if (n < 4) b[n++] = r;
                }
            }
            printf("%d %d %d %d  %ld %ld  %ld %ld %ld %ld ", type, icon, tw, th, cl.right, cl.bottom, t.left, t.top,
                   t.right - t.left, t.bottom - t.top);
            for (i = 0; i < n; i++)
                printf(" %ld,%ld,%ld,%ld", b[i].left, b[i].top, b[i].right - b[i].left, b[i].bottom - b[i].top);
            printf("\n");
            PostMessageW(h, WM_COMMAND, type == 4 ? 7 : type == 2 ? 4 : 2, 0);
            PostMessageW(h, WM_COMMAND, 1, 0);
        }
    }
    return CallNextHookEx(hook, code, w, l);
}

static HDC dc;

static void box(int ty, int ic)
{
    RECT r = {0, 0, 100000, 0};
    DrawTextW(dc, text, -1, &r, DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS);
    tw = r.right;
    th = r.bottom;
    type = ty;
    icon = !!ic;
    MessageBoxW(0, text, L"s", ty | ic);
}

int main(void)
{
    NONCLIENTMETRICSW m = {.cbSize = sizeof(m)};
    int i, n;
    dc = GetDC(0);
    if (!SystemParametersInfoW(41, sizeof(m), &m, 0)) {
        m.cbSize -= 4;
        SystemParametersInfoW(41, m.cbSize, &m, 0);
    }
    SelectObject(dc, CreateFontIndirectW(&m.lfMessageFont));
    hook = SetWindowsHookExW(WH_CBT, cbt, 0, GetCurrentThreadId());
    for (n = 0; n < 2; n++)
        for (i = 30; i < 160; i++) {
            int k = 0;
            SIZE s; /* build a text of about i pixels */
            text[0] = 0;
            while (k < 100) {
                text[k] = 'i';
                text[k + 1] = 0;
                GetTextExtentPoint32W(dc, text, k + 1, &s);
                if (s.cx > i) break;
                k++;
            }
            text[k] = 0;
            if (i % 3 == 1 && k) text[k - 1] = 'r';
            if (i % 3 == 2 && k) text[k - 1] = 't';
            box(0, n ? 0x40 : 0);
        }
    printf("wrap\n");
    for (i = 1; i < 130; i++) {
        int k;
        text[0] = 0;
        for (k = 0; k < i; k++) wcscat(text, k % 7 == 3 ? L"ab " : L"i ");
        text[wcslen(text) - 1] = 0;
        if (i > 40) box(0, i & 1 ? 0x40 : 0);
    }
    for (i = 1; i < 60; i += 7) {
        int k;
        text[0] = 0;
        for (k = 0; k < i; k++) wcscat(text, L"line\n");
        wcscat(text, L"end");
        box(i % 5, 0x30);
    }
    for (i = 0; i < 7; i++) {
        wcscpy(text, L"wide");
        box(i, 0x40);
        box(i, 0);
        wcscpy(text, L"a text a bit wider than the buttons are when there are three of them, or thereabouts");
        box(i, 0x40);
        box(i, 0);
    }
    return 0;
}
