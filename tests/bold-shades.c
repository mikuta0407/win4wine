/* bold-shades: the shades of artificially bold text (Wine patch 0458).
 *   bold-shades-test
 * Compare the output with the one of the reference machine. */
#include <windows.h>
#include <stdio.h>
#define W 400
#define H 300
int main(void)
{
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = W, .biHeight = -H, .biPlanes = 1, .biBitCount = 32}};
    DWORD *q;
    HDC s = GetDC(0), m = CreateCompatibleDC(s);
    SelectObject(m, CreateDIBSection(m, &bi, 0, (void **)&q, 0, 0));
    SetBkMode(m, 1);
    static const int hs[] = {12, 24, 40, 48, 50, 52, 56, 60, 70, 74, 76, 80, 90, 100, 110, 126, 150, 200};
    for (int f = 0; f < 2; f++)
        for (int k = 0; k < 18; k++) {
            printf("%d %d", f, hs[k]);
            for (int b = 0; b < 2; b++) {
                SelectObject(m, CreateFontA(-hs[k], 0, 0, 0, b ? 700 : 400, 0, 0, 0, 0, 0, 0, 0, 0,
                                            f ? "Lucida Sans Unicode" : "Microsoft Sans Serif"));
                for (const char *c = "lo"; *c; c++) {
                    for (int j = 0; j < W * H; j++) q[j] = 0xffffff;
                    TextOutA(m, 20, 4, c, 1);
                    GdiFlush();
                    int top = H, bot = 0;
                    for (int y = 0; y < H; y++)
                        for (int x = 0; x < W; x++)
                            if ((q[W * y + x] & 0xffffff) != 0xffffff) {
                                if (y < top) top = y;
                                bot = y;
                            }
                    int y = (top + bot) / 2;
                    double w = 0, pos = 0;
                    for (int x = 0; x < W; x++)
                        for (int p = 0; p < 3; p++) {
                            int v = 255 - (q[W * y + x] >> (16 - 8 * p) & 255);
                            w += v;
                            pos += v * (x + (p + .5) / 3);
                        }
                    SIZE z;
                    GetTextExtentPoint32A(m, c, 1, &z);
                    ABC a;
                    GetCharABCWidthsA(m, *c, *c, &a);
                    printf(" | %c w %.2f c %.2f h %d adv %ld abc %d %u %d", *c, w / 765, pos / w - 20,
                           bot - top + 1, z.cx, a.abcA, a.abcB, a.abcC);
                }
            }
            printf("\n");
        }
    return 0;
}
