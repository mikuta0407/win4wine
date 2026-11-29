/* icon-alpha-probe: does DrawIconEx keep straight alpha when drawing
 * an alpha icon unscaled into a 32bpp DIB section?
 *
 * Creates an icon whose every pixel is straight (R=255,G=0,B=0,A=36),
 * draws it with DrawIconEx(DI_NORMAL) into a zeroed 32bpp DIB section,
 * and reads the stored pixel back.
 *   straight (Windows):  (255,0,0,36)
 *   premultiplied (bug): (36,0,0,36) -- the colour was scaled by the
 *   alpha when stored, so every later reader misinterprets the image.
 */
#include <windows.h>
#include <stdio.h>

int wmain(void)
{
    BITMAPINFO bi = {0};
    void *bits = NULL, *ibits = NULL;
    HDC screen, memdc;
    HBITMAP dib, idib, mask;
    HICON icon;
    ICONINFO ii = {0};
    BYTE *px, *ipx;
    int i;

    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = 16;
    bi.bmiHeader.biHeight = -16;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;

    screen = GetDC(NULL);
    dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    idib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &ibits, NULL, 0);
    if (!dib || !idib) { printf("DIB creation failed\n"); return 1; }
    ipx = (BYTE *)ibits;
    for (i = 0; i < 16 * 16; i++) {          /* BGRA: straight red, A=36 */
        ipx[i * 4 + 0] = 0; ipx[i * 4 + 1] = 0;
        ipx[i * 4 + 2] = 255; ipx[i * 4 + 3] = 36;
    }
    mask = CreateBitmap(16, 16, 1, 1, NULL);
    ii.fIcon = TRUE;
    ii.hbmMask = mask;
    ii.hbmColor = idib;
    icon = CreateIconIndirect(&ii);
    if (!icon) { printf("icon creation failed\n"); return 1; }

    memdc = CreateCompatibleDC(screen);
    SelectObject(memdc, dib);
    if (!DrawIconEx(memdc, 0, 0, icon, 16, 16, 0, NULL, DI_NORMAL))
        printf("DrawIconEx failed: %lu\n", GetLastError());
    GdiFlush();
    px = (BYTE *)bits;
    printf("stored pixel: R=%u G=%u B=%u A=%u\n", px[2], px[1], px[0], px[3]);
    printf("%s\n", (px[2] == 255 && px[3] == 36) ? "STRAIGHT (Windows behaviour)"
                                                 : "PREMULTIPLIED (defect)");
    return 0;
}
