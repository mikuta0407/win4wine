/* font-shades: the shades of ClearType text for several colours, in a bitmap and in a window,
 * and the contrast that applies (Wine patch 0456).
 *   font-shades-test
 * Vista to 10 without a contrast of the user's own (FontSmoothingGamma 0): contrast 1200, and
 * black on white gives 0 58 102 144 182 219 255. */
#include <windows.h>
#include <stdio.h>

int main(void)
{
    static const COLORREF P[][2] = {{0, 0xffffff},        {0xffffff, 0},        {0, 0x808080},
                                    {0xffffff, 0x808080}, {0x808080, 0xffffff}, {0x808080, 0},
                                    {0xcc6600, 0xffffff}, {0xffffff, 0xff9933}};
    static const BYTE Q[] = {0, 5, 6};
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = 400, .biHeight = -24, .biPlanes = 1, .biBitCount = 32}};
    DWORD *p;
    HDC d = CreateCompatibleDC(0), sd = GetDC(0);
    HBITMAP b = CreateDIBSection(d, &bi, 0, (void **)&p, 0, 0);
    int i, q, x, s;
    UINT c = 0;
    DWORD k = 0, n = 4, ty = 0;
    HWND w;
    SystemParametersInfoA(0x200c, 0, &c, 0);
    SystemParametersInfoA(0x200a, 0, &ty, 0);
    RegGetValueA(HKEY_CURRENT_USER, "Control Panel\\Desktop", "FontSmoothingGamma", 0x10, 0, &k, &n);
    printf("contrast %u type %lu registry %lu bpp %d\n", c, ty, k, GetDeviceCaps(sd, BITSPIXEL));
    SelectObject(d, b);
    w = CreateWindowExA(8, "static", "", WS_POPUP | WS_VISIBLE, 300, 300, 400, 24, 0, 0, 0, 0);
    UpdateWindow(w);
    sd = GetDC(w);
    for (s = 0; s < 2; s++)
        for (q = 0; q < 3; q++)
            for (i = 0; i < 8; i++) {
                HFONT f = CreateFontA(-19, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, Q[q], 0, "Arial");
                BYTE h[3][256] = {{0}};
                int j;
                HDC t = s ? sd : d;
                HGDIOBJ of = SelectObject(t, f);
                RECT r = {0, 0, 400, 24};
                HBRUSH br = CreateSolidBrush(P[i][1]);
                FillRect(t, &r, br);
                DeleteObject(br);
                SetTextColor(t, P[i][0]);
                SetBkMode(t, TRANSPARENT);
                TextOutA(t, 3, 0, "Wvilm/\\WAVkxyzw248", 18);
                GdiFlush();
                if (s) BitBlt(d, 0, 0, 400, 24, sd, 0, 0, SRCCOPY);
                GdiFlush();
                for (x = 0; x < 400 * 24; x++) {
                    h[0][p[x] >> 16 & 255] = 1;
                    h[1][p[x] >> 8 & 255] = 1;
                    h[2][p[x] & 255] = 1;
                }
                printf("%s q%d %06lx on %06lx:", s ? "win" : "mem", Q[q], P[i][0], P[i][1]);
                for (j = 0; j < 3; j++) {
                    for (x = 0; x < 256; x++)
                        if (h[j][x]) printf(" %d", x);
                    printf(j < 2 ? " |" : "\n");
                    if (i < 6) {
                        printf("\n");
                        break;
                    }
                }
                SelectObject(t, of);
                DeleteObject(f);
            }
    return 0;
}
