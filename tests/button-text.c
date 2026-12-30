/* button-text: where the ink of a button's text and box is, by style, alignment and height (Wine
 * patch 0493).
 *   button-text-test [plain]
 * With an argument the buttons have no visual style. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
static DWORD *q;
static HDC m;
static HWND d;
#include <uxtheme.h>
int main(int c, char **v)
{
    (void)v;
    setvbuf(stdout, 0, _IONBF, 0);
    INITCOMMONCONTROLSEX ic = {8, 0xffff};
    InitCommonControlsEx(&ic);
    d = CreateWindowExA(WS_EX_TOPMOST, "Static", "", WS_POPUP | WS_VISIBLE, 100, 100, 300, 200, 0, 0, 0, 0);
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = 120, .biHeight = -100, .biPlanes = 1, .biBitCount = 32}};
    HDC s = GetDC(0);
    m = CreateCompatibleDC(s);
    SelectObject(m, CreateDIBSection(m, &bi, 0, (void **)&q, 0, 0));
    static const int ty[] = {0,     1,     0x100, 0x101, 0x200,  0x201,  0x400, 0x401, 0x800, 0x801, 2,
                             0x202, 0x302, 0x402, 0x802, 0x1102, 0x2002, 0xc,   0xd,   0x10c, 0x20c, 0xe};
    static const int fs[] = {-12, -13};
    for (int F = 0; F < 2; F++) {
        HFONT f = CreateFontA(fs[F], 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, "Segoe UI");
        for (int i = 0; i < 22; i++)
            for (int j = 0; j < 2; j++) {
                printf("f%d type %x '%s':", fs[F], ty[i], j ? "HHH" : "HI");
                for (int w = 70; w < 74; w++) {
                    HWND b = CreateWindowA("Button", j ? "HHH" : "HI", WS_CHILD | WS_VISIBLE | (ty[i] & ~0x100000),
                                           10, 10, w, w - 20, d, 0, 0, 0);
                    if (c > 1) SetWindowTheme(b, L" ", L" ");
                    SendMessageA(b, WM_SETFONT, (WPARAM)f, 0);
                    SetFocus(j ? b : 0);
                    RECT r = {0, 0, 120, 100};
                    FillRect(m, &r, GetStockObject(WHITE_BRUSH));
                    SendMessageA(b, WM_PRINT, (WPARAM)m, PRF_CLIENT);
                    GdiFlush();
                    int L = 999, R = -1, T = 999, B = -1;
                    for (int y = 3; y < w - 23; y++)
                        for (int x = (ty[i] & 15) > 1 && !(ty[i] & 0x1000) ? 14 : 3;
                             x < w - 3 - (((ty[i] & 0x20) && 0) ? 14 : 0); x++) {
                            DWORD p = q[120 * y + x];
                            if (((p >> 16 & 255) + (p >> 8 & 255) + (p & 255)) / 3 < 140) {
                                if (x < L) L = x;
                                if (x > R) R = x;
                                if (y < T) T = y;
                                if (y > B) B = y;
                            }
                        }
                    int b0 = 999, b1 = -1, d0 = 999, d1 = -1;
                    for (int y = 0; y < w - 20; y++) {
                        DWORD p = q[120 * y + 3];
                        if ((p & 255) < 150 && (ty[i] & 15) > 1 && (ty[i] & 15) < 0xc) {
                            if (y < b0) b0 = y;
                            b1 = y;
                        }
                        p = q[120 * y + w - 15];
                        if ((p & 0xffffff) == 0x696969 && (ty[i] & 15) >= 0xc) {
                            if (y < d0) d0 = y;
                            d1 = y;
                        }
                    }
                    printf("  %d-%d,%d-%d b%d-%d d%d-%d", L, R, T, B, b0, b1, d0, d1);
                    DestroyWindow(b);
                }
                printf("\n");
            }
    }
    return 0;
}
