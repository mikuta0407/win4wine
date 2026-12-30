/* font-widths: text metrics, character widths and the slash's ABC widths of the usual fonts,
 * sizes and qualities; Windows has the widths from the fonts' "hdmx" tables (Wine patch 0456).
 *   font-widths-test
 * Compare the output with that of the reference machine. */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    static const char *F[] = {
        "MS Shell Dlg", "MS Shell Dlg 2", "Microsoft Sans Serif", "Tahoma",  "Segoe UI", "Arial",         "Verdana",
        "Consolas",     "Courier New",    "Times New Roman",      "Calibri", "Marlett",  "MS Sans Serif", "System"};
    static const int H[] = {-11, -12, -13, -15, -16, -19, -21, -24, -32};
    static const BYTE Q[] = {0, 5, 4, 3};
    int f, h, q, i, b;
    HDC d = GetDC(0);
    for (f = 0; f < 14; f++)
        for (h = 0; h < 9; h++)
            for (b = 0; b < 2; b++)
                for (q = 0; q < 4; q++) {
                    HFONT o = CreateFontA(H[h], 0, 0, 0, b ? 700 : 400, 0, 0, 0, 0, 0, 0, Q[q], 0, F[f]);
                    TEXTMETRICA t;
                    int w[96];
                    ABC a;
                    SIZE z;
                    SelectObject(d, o);
                    GetTextMetricsA(d, &t);
                    GetCharWidth32A(d, 32, 127, w);
                    printf("%s %d %d q%d: h%ld a%ld d%ld il%ld ave%ld max%ld ovh%ld p%x |", F[f], H[h], b, Q[q],
                           t.tmHeight, t.tmAscent, t.tmDescent, t.tmInternalLeading, t.tmAveCharWidth,
                           t.tmMaxCharWidth, t.tmOverhang, t.tmPitchAndFamily);
                    for (i = 0; i < 95; i++) printf("%x%s", w[i], i % 16 == 15 ? " " : w[i] > 15 ? "," : "");
                    GetTextExtentPoint32A(d, "C:\\folder 12/24/2026", 20, &z);
                    GetCharABCWidthsA(d, '/', '/', &a);
                    printf("| %ld | %d %u %d\n", z.cx, a.abcA, a.abcB, a.abcC);
                    SelectObject(d, GetStockObject(SYSTEM_FONT));
                    DeleteObject(o);
                }
    return 0;
}
