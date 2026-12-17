/* stretch-centres: which source pixel StretchBlt takes for each destination
 * pixel with COLORONCOLOR, when stretching and when shrinking. The
 * reference Windows 2000, XP and 7 machines take the one under the centre
 * of the destination pixel, ((2x + 1) s) / 2d, for 16 pixels to 12, 20,
 * 22, 24 and 28 and 32 to 20, 24 and 40 (in both directions), which the
 * XP, Windows 7 and Windows 2000 shells follow. Prints PASS or FAIL, or
 * SKIP outside those shells' sessions. */
#include <windows.h>
#include <stdio.h>

static HDC dib(int w, int h, DWORD **bits)
{
    BITMAPINFO info = {0};
    HDC dc = CreateCompatibleDC(NULL);

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0));
    return dc;
}

int main(void)
{
    static const int cases[][2] = { {16, 12}, {16, 20}, {16, 22}, {16, 24}, {16, 28}, {32, 20}, {32, 24}, {32, 40} };
    int failures = 0;
    unsigned int c;
    char shell[16];

    if (!GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0) ||
        (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) &&
         lstrcmpiA(shell, "win2k") && lstrcmpiA(shell, "win7")))
    {
        printf("SKIP: not the Windows 2000, XP or Windows 7 shell session\n");
        return 0;
    }

    for (c = 0; c < sizeof(cases) / sizeof(cases[0]); c++)
    {
        int s = cases[c][0], d = cases[c][1], i, ok_x = 1, ok_y = 1;
        DWORD *src_bits, *row_bits, *col_bits;
        HDC src = dib(s, s, &src_bits), row = dib(d, 1, &row_bits), col = dib(1, d, &col_bits);

        for (i = 0; i < s * s; i++) src_bits[i] = (DWORD)((i % s) << 8 | (i / s));
        SetStretchBltMode(row, COLORONCOLOR);
        SetStretchBltMode(col, COLORONCOLOR);
        StretchBlt(row, 0, 0, d, 1, src, 0, 0, s, 1, SRCCOPY);
        StretchBlt(col, 0, 0, 1, d, src, 0, 0, 1, s, SRCCOPY);
        GdiFlush();
        for (i = 0; i < d; i++)
        {
            int want = (2 * i + 1) * s / (2 * d);
            if ((int)((row_bits[i] >> 8) & 0xff) != want) ok_x = 0;
            if ((int)(col_bits[i] & 0xff) != want) ok_y = 0;
        }
        printf("%s %d to %d across\n%s %d to %d down\n", ok_x ? "PASS" : "FAIL", s, d, ok_y ? "PASS" : "FAIL", s, d);
        failures += !ok_x + !ok_y;
        DeleteDC(src);
        DeleteDC(row);
        DeleteDC(col);
    }
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
