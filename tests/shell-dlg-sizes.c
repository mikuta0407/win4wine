/* shell-dlg-sizes: the size (em/cell) that MS Shell Dlg and related faces get for every height
 * asked for; "r" is a bitmap font (Wine patch 0457).
 *   shell-dlg-sizes-test
 * On Vista to 10 MS Shell Dlg gives 11/13 for -9 to -12 and 13/16 for -13 to -15. */
#include <windows.h>
#include <stdio.h>

static void one(HDC d, const char *f, int h, int w, int b, int it, int cs, int q)
{
    HFONT o = CreateFontA(h, w, 0, 0, b, it, 0, 0, cs, 0, 0, q, 0, f);
    TEXTMETRICA t;
    char n[64];
    HGDIOBJ p = SelectObject(d, o);
    GetTextMetricsA(d, &t);
    GetTextFaceA(d, 64, n);
    printf(" %d:%ld/%ld%s", h, t.tmHeight - t.tmInternalLeading, t.tmHeight, t.tmPitchAndFamily & 4 ? "" : "r");
    SelectObject(d, p);
    DeleteObject(o);
}

int main(void)
{
    static const char *F[] = {"MS Shell Dlg", "MS Shell Dlg 2", "Microsoft Sans Serif", "Helv", "MS Sans Serif"};
    int f, h;
    HDC d = GetDC(0);
    for (f = 0; f < 5; f++) {
        printf("%s neg:", F[f]);
        for (h = -6; h >= -42; h--) one(d, F[f], h, 0, 400, 0, 0, 0);
        printf("\n%s pos:", F[f]);
        for (h = 7; h <= 45; h++) one(d, F[f], h, 0, 400, 0, 0, 0);
        printf("\n");
    }
    printf("bold:");
    for (h = -10; h >= -20; h--) one(d, "MS Shell Dlg", h, 0, 700, 0, 0, 0);
    printf("\nitalic:");
    for (h = -10; h >= -20; h--) one(d, "MS Shell Dlg", h, 0, 400, 1, 0, 0);
    printf("\ncharset 1:");
    for (h = -10; h >= -20; h--) one(d, "MS Shell Dlg", h, 0, 400, 0, 1, 0);
    printf("\nq5:");
    for (h = -10; h >= -20; h--) one(d, "MS Shell Dlg", h, 0, 400, 0, 1, 5);
    printf("\nwidth 5:");
    for (h = -10; h >= -20; h--) one(d, "MS Shell Dlg", h, 5, 400, 0, 1, 5);
    printf("\n");
    return 0;
}
