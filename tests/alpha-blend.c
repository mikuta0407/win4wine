/* Print AlphaBlend's result for one premultiplied source pixel over one
 * destination pixel, over a grid of alpha, source and destination values; then
 * for sources brighter than their alpha, as icons in XP's image lists have
 * (wine/patches/wine-fixes/win32u-alpha-blend-saturate.patch); then the same for
 * rows of different widths. XP SP3 stops at 255 in rows of 8 and 16 pixels, but
 * carries into the next channel in rows of 1 to 5.
 * Usage: alpha-blend [COM1|FILE]. Self-authored bitmaps only. */
#include <windows.h>
#include "probe-output.h"

/* The same blend over rows of different widths: Windows may treat a single
 * pixel in another way than a row. Prints each different run of results. */
static void widths(void)
{
    static const DWORD cases[][2] = { /* source, destination */
        {0x01020202, 0x00ffffff}, {0x01020202, 0xffffffff}, {0x08484848, 0x00ffffff}, {0x80c0c0c0, 0x00f0f0f0},
        {0x40202020, 0x00808080}, {0x00020202, 0x00808080}, {0x00ffffff, 0x00808080}};
    static const int counts[] = {1, 2, 3, 4, 5, 8, 16};
    static const BYTE flags[] = {0, 0x80}, constants[] = {255, 128};
    BITMAPINFO info = {.bmiHeader = {sizeof(info.bmiHeader), 20, -4, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
    HDC src = CreateCompatibleDC(NULL), dst = CreateCompatibleDC(NULL), screen = GetDC(NULL);
    HBITMAP section, device = CreateCompatibleBitmap(screen, 20, 4);
    HGDIOBJ none = GetCurrentObject(dst, OBJ_BITMAP);
    DWORD *src_bits, *dst_bits, read[80];
    char line[1024];

    SelectObject(src, CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&src_bits, NULL, 0));
    section = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&dst_bits, NULL, 0);
    for (int to_device = 0; to_device < 2; to_device++)
        for (unsigned f = 0; f < ARRAYSIZE(flags); f++)
            for (unsigned c = 0; c < ARRAYSIZE(constants); c++)
                for (unsigned i = 0; i < ARRAYSIZE(cases); i++)
                {
                    BLENDFUNCTION blend = {AC_SRC_OVER, flags[f], constants[c], AC_SRC_ALPHA};
                    int n = sprintf(line, "%s f%02x c%d %08lx over %08lx:", to_device ? "device" : "section",
                                    flags[f], constants[c], cases[i][0], cases[i][1]);
                    for (int p = 0; p < 80; p++) src_bits[p] = cases[i][0];
                    for (unsigned w = 0; w < ARRAYSIZE(counts); w++)
                    {
                        for (int p = 0; p < 80; p++) read[p] = cases[i][1];
                        SetDIBits(dst, to_device ? device : section, 0, 4, read, &info, DIB_RGB_COLORS);
                        SelectObject(dst, to_device ? device : section);
                        /* two rows high, from x = 1 */
                        GdiAlphaBlend(dst, 1, 1, counts[w], 2, src, 1, 1, counts[w], 2, blend);
                        GdiFlush();
                        SelectObject(dst, none);
                        GetDIBits(dst, to_device ? device : section, 0, 4, read, &info, DIB_RGB_COLORS);
                        n += sprintf(line + n, " w%d", counts[w]);
                        for (int p = 0; p < counts[w]; p++)
                            if (!p || read[21 + p] != read[20 + p]) n += sprintf(line + n, "%c%08lx", p ? '/' : '=', read[21 + p]);
                    }
                    sprintf(line + n, "\r\n");
                    emit(line);
                }
    ReleaseDC(NULL, screen);
}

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
    widths();
    emit("ALPHABLEND complete\r\n");
    return 0;
}
