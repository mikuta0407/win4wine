/* button-ideal-size: BCM_GETIDEALSIZE and the theme's part sizes for buttons of all kinds, texts
 * and fonts (Wine patch 0493).
 *   button-ideal-size-test */
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    INITCOMMONCONTROLSEX ic = {8, 0xffff};
    InitCommonControlsEx(&ic);
    HWND w = CreateWindowA("Static", "", WS_POPUP, 0, 0, 10, 10, 0, 0, 0, 0);
    HTHEME h = OpenThemeData(w, L"Button");
    HDC d = GetDC(w);
    for (int p = 1; p <= 7; p++)
        for (int s = 1; s <= (p == 1 ? 6 : 1); s += 5) {
            RECT c = {0, 0, 100, 20}, e = {0}, cr = {0};
            HRESULT a = GetThemeBackgroundExtent(h, d, p, s, &c, &e);
            HRESULT b = GetThemeBackgroundContentRect(h, d, p, s, &c, &cr);
            MARGINS m = {0}, z = {0};
            HRESULT q = GetThemeMargins(h, d, p, s, 3602, 0, &m);
            HRESULT q2 = GetThemeMargins(h, d, p, s, 3601, 0, &z);
            SIZE t[3] = {0};
            for (int k = 0; k < 3; k++) GetThemePartSize(h, d, p, s, 0, k, &t[k]);
            printf("part %d.%d ext %lx %ld,%ld,%ld,%ld content %lx %ld,%ld,%ld,%ld cm %lx %d,%d,%d,%d sm %lx "
                   "%d,%d,%d,%d size %ldx%ld %ldx%ld %ldx%ld\n",
                   p, s, a, e.left, e.top, e.right, e.bottom, b, cr.left, cr.top, cr.right, cr.bottom, q,
                   m.cxLeftWidth, m.cxRightWidth, m.cyTopHeight, m.cyBottomHeight, q2, z.cxLeftWidth,
                   z.cxRightWidth, z.cyTopHeight, z.cyBottomHeight, t[0].cx, t[0].cy, t[1].cx, t[1].cy, t[2].cx,
                   t[2].cy);
        }
    HWND par = CreateWindowA("Static", "", WS_POPUP, 0, 0, 400, 400, 0, 0, 0, 0);
    HFONT f[2] = {CreateFontA(-12, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI"),
                  CreateFontA(-11, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "MS Shell Dlg")};
    static const int ty[] = {0, 1, 2, 3, 4, 7, 9, 0xc, 0xe, 0x2000};
    static const char *tx[] = {"Disable inheritance", "OK", "", "Two\r\nlines"};
    for (int F = 0; F < 2; F++)
        for (int i = 0; i < 10; i++) {
            printf("font %d type %x:", F, ty[i]);
            for (int j = 0; j < 4; j++) {
                HWND b = CreateWindowA("Button", tx[j], WS_CHILD | ty[i], 0, 0, 75, 23, par, 0, 0, 0);
                SendMessageA(b, WM_SETFONT, (WPARAM)f[F], 0);
                SIZE s = {0};
                BOOL r = SendMessageA(b, BCM_GETIDEALSIZE, 0, (LPARAM)&s);
                SIZE s2 = {60, 0};
                SendMessageA(b, BCM_GETIDEALSIZE, 0, (LPARAM)&s2);
                RECT m = {9, 9, 9, 9};
                SendMessageA(b, BCM_GETTEXTMARGIN, 0, (LPARAM)&m);
                printf("  %d %ldx%ld w60 %ldx%ld tm %ld", r, s.cx, s.cy, s2.cx, s2.cy, m.left);
                DestroyWindow(b);
            }
            printf("\n");
        }
    return 0;
}
