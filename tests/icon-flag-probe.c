/* icon-flag-probe: which icon does a NULL-instance load of resource
 * 105 return in this session -- the genuine Windows 2000 flag or
 * Wine's own fallback?
 *
 * Windows 2000's explorer composes its Start button from
 * LoadImageW(NULL, MAKEINTRESOURCE(105), IMAGE_ICON). Resource 105 in
 * the genuine user32.dll is the four-colour flag: it contains fully
 * saturated green and blue pixels. Wine's substitute icon (a wine
 * glass) has neither. The probe loads the icon the same way, reads
 * its colour bitmap back, and reports which saturated primaries occur.
 */
#include <windows.h>
#include <stdio.h>

int wmain(void)
{
    HICON icon = (HICON)LoadImageW(NULL, MAKEINTRESOURCEW(105), IMAGE_ICON,
                                   16, 16, LR_SHARED);
    ICONINFO ii;
    BITMAP bm;
    HDC dc;
    BYTE *bits;
    int x, y, red = 0, green = 0, blue = 0, yellow = 0;

    if (!icon) { printf("load failed\n"); return 1; }
    if (!GetIconInfo(icon, &ii) || !ii.hbmColor) { printf("no colour bitmap\n"); return 1; }
    GetObjectW(ii.hbmColor, sizeof(bm), &bm);
    bits = (BYTE *)HeapAlloc(GetProcessHeap(), 0, bm.bmWidthBytes * bm.bmHeight);
    dc = GetDC(NULL);
    {
        BITMAPINFO bi = {0};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = bm.bmWidth;
        bi.bmiHeader.biHeight = -bm.bmHeight;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        GetDIBits(dc, ii.hbmColor, 0, bm.bmHeight, bits, &bi, DIB_RGB_COLORS);
    }
    for (y = 0; y < bm.bmHeight; y++)
        for (x = 0; x < bm.bmWidth; x++) {
            BYTE *p = bits + y * bm.bmWidthBytes + x * 4;   /* BGRA */
            if (p[2] > 200 && p[1] < 90 && p[0] < 90) red = 1;
            if (p[1] > 150 && p[2] < 90 && p[0] < 90) green = 1;
            if (p[0] > 150 && p[2] < 90 && p[1] < 90) blue = 1;
            if (p[2] > 200 && p[1] > 200 && p[0] < 90) yellow = 1;
        }
    printf("saturated primaries: red=%d green=%d blue=%d yellow=%d\n", red, green, blue, yellow);
    printf("%s\n", (green && blue) ? "FLAG (genuine Windows 2000 icon)" : "NOT THE FLAG");
    return 0;
}
