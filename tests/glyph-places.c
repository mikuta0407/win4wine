/* glyph-places: where the ink of every character is in its cell, by font, size and quality:
 * the width, the darkness of each pixel column (red/green/blue), the total and the centre
 * (Wine patch 0456).
 *   glyph-places-test
 * Compare the output with that of the reference machine. */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    static const struct {
        const char *f;
        int h, w;
    } F[] = {{"MS Shell Dlg", -11, 400}, {"MS Shell Dlg", -13, 400}, {"Segoe UI", -12, 400},
             {"Segoe UI", -12, 700},     {"Segoe UI", -13, 400},     {"Segoe UI", -15, 400},
             {"Tahoma", -11, 400},       {"Tahoma", -11, 700},       {"Tahoma", -13, 400},
             {"Verdana", -11, 400},      {"Arial", -12, 400},        {"Consolas", -13, 400}};

    static const BYTE Q[] = {5, 4, 3};
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = 40, .biHeight = -32, .biPlanes = 1, .biBitCount = 32}};
    DWORD *p;
    HDC d = CreateCompatibleDC(0);
    HBITMAP b = CreateDIBSection(d, &bi, 0, (void **)&p, 0, 0);
    int f, q, c, x, y;
    SelectObject(d, b);
    SetBkMode(d, TRANSPARENT);
    for (f = 0; f < 12; f++)
        for (q = 0; q < 3; q++) {
            HFONT o = CreateFontA(F[f].h, 0, 0, 0, F[f].w, 0, 0, 0, 0, 0, 0, Q[q], 0, F[f].f);
            SelectObject(d, o);
            for (c = 33; c < 127; c++) {
                char s = c;
                int w;
                unsigned sum = 0, mx = 0;
                RECT r = {0, 0, 40, 32};
                FillRect(d, &r, GetStockObject(WHITE_BRUSH));
                TextOutA(d, 8, 4, &s, 1);
                GdiFlush();
                GetCharWidth32A(d, c, c, &w);
                printf("%s %d %d q%d %c w%d:", F[f].f, F[f].h, F[f].w, Q[q], c, w);
                for (x = 0; x < 40; x++) {
                    unsigned k[3] = {0};
                    for (y = 0; y < 32; y++) {
                        DWORD v = p[y * 40 + x];
                        k[0] += 255 - (v >> 16 & 255);
                        k[1] += 255 - (v >> 8 & 255);
                        k[2] += 255 - (v & 255);
                    }
                    for (y = 0; y < 3; y++) {
                        sum += k[y];
                        mx += k[y] * (x * 3 + y);
                    }
                    if (k[0] | k[1] | k[2]) printf(" %d=%u/%u/%u", x - 8, k[0], k[1], k[2]);
                }
                printf(" | %u %.2f\n", sum / 765, sum ? (double)mx / sum / 3 - 8 : 0.0);
            }
            SelectObject(d, GetStockObject(SYSTEM_FONT));
            DeleteObject(o);
        }
    return 0;
}
