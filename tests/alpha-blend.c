/* Print AlphaBlend's result for one premultiplied source pixel over one
 * destination pixel, over a grid of alpha, source and destination values; then
 * for sources brighter than their alpha, as icons in XP's image lists have
 * (wine/patches/wine-fixes/win32u-alpha-blend-saturate.patch).
 * Usage: alpha-blend [COM1|FILE]. Self-authored 1x1 bitmaps only. */
#include <windows.h>
#include "probe-output.h"

static HDC pixel(DWORD **bits)
{
    BITMAPINFO info = {0};
    HDC dc = CreateCompatibleDC(NULL);
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 1;
    info.bmiHeader.biHeight = 1;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0));
    return dc;
}

int wmain(int argc, WCHAR **argv)
{
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    DWORD *src_bits, *dst_bits;
    HDC src = pixel(&src_bits), dst = pixel(&dst_bits);
    char line[2048];

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    emit("ALPHABLEND\r\n");
    for (int a = 1; a < 255; a += 7)
    {
        /* blue = source s, green = s / 2, red = 0; destination d in every channel */
        for (int s = 0; s <= a; s += a / 3 + 1)
        {
            int n = sprintf(line, "a%d s%d:", a, s);
            for (int d = 0; d < 256; d += 15)
            {
                *src_bits = (a << 24) | ((s / 2) << 8) | s;
                *dst_bits = (d << 16) | (d << 8) | d;
                GdiAlphaBlend(dst, 0, 0, 1, 1, src, 0, 0, 1, 1, blend);
                GdiFlush();
                n += sprintf(line + n, " %06lx", *dst_bits & 0xffffff);
            }
            sprintf(line + n, "\r\n");
            emit(line);
        }
    }
    for (int a = 0; a < 255; a += 15)
    {
        static const int above[] = {1, 2, 8, 64};
        for (unsigned i = 0; i < ARRAYSIZE(above) && a + above[i] < 256; i++)
        {
            int s = a + above[i], n = sprintf(line, "a%d s%d:", a, s);
            for (int d = 0; d < 256; d += 15)
            {
                *src_bits = (a << 24) | (s << 16) | ((s / 2) << 8) | s;
                *dst_bits = (d << 16) | (d << 8) | d;
                GdiAlphaBlend(dst, 0, 0, 1, 1, src, 0, 0, 1, 1, blend);
                GdiFlush();
                n += sprintf(line + n, " %06lx", *dst_bits & 0xffffff);
            }
            sprintf(line + n, "\r\n");
            emit(line);
        }
    }
    emit("ALPHABLEND complete\r\n");
    return 0;
}
