/* TransparentBlt into a compatible bitmap, a DIB section and a window: the key
 * colour's pixels keep the target's colour, the others are copied, and the fourth
 * byte of a bitmap's pixels in the rectangle becomes 0. With and without a clip
 * region, a stretch, an origin and GM_ADVANCED, which XP's folder window uses. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define KEY 0xff00ff
#define SW 40
#define SH 30
#define DW 120
#define DH 90

static DWORD *src_bits;

static HBITMAP dib(HDC dc, int width, int height, DWORD **bits)
{
    BITMAPINFO info = {.bmiHeader.biSize = sizeof(info.bmiHeader)};
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    return CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0);
}

static DWORD before(int i) { return i * 2654435761u; }

int main(void)
{
    static const struct { int x, y, w, h, sx, sy, sw, sh; BOOL clip, advanced; } tests[] =
    {
        {5, 6, 40, 30, 0, 0, 40, 30, FALSE, FALSE}, {5, 6, 20, 17, 3, 4, 20, 17, TRUE, FALSE},
        {-7, -5, 40, 30, 0, 0, 40, 30, FALSE, FALSE}, {5, 6, 90, 11, 0, 0, 40, 30, FALSE, FALSE},
        {5, 6, 13, 80, 2, 1, 30, 20, TRUE, FALSE}, {5, 6, 40, 30, 0, 0, 40, 30, FALSE, TRUE},
        {90, 70, 60, 60, 0, 0, 10, 10, TRUE, TRUE},
    };
    static DWORD got[DW * DH], start[DW * DH];
    HDC src = CreateCompatibleDC(NULL), dst = CreateCompatibleDC(NULL), screen = GetDC(NULL);
    HWND hwnd = CreateWindowW(L"static", NULL, WS_POPUP | WS_VISIBLE, 60, 60, DW, DH, NULL, NULL, NULL, NULL);
    unsigned int t, target;
    int i, bad = 0;

    UpdateWindow(hwnd);
    SelectObject(src, dib(src, SW, SH, &src_bits));
    for (i = 0; i < SW * SH; i++) src_bits[i] = i % 3 ? before(i + 77) : (i % 2 ? KEY : 0x55000000 | KEY);
    for (i = 0; i < DW * DH; i++) start[i] = before(i);

    for (target = 0; target < 3; target++) for (t = 0; t < sizeof(tests) / sizeof(tests[0]); t++)
    {
        HDC hdc = target == 2 ? GetDC(hwnd) : dst, copy = CreateCompatibleDC(NULL);
        DWORD *bits = NULL, *copy_bits, mask = target == 2 ? 0xffffff : 0xffffffff;
        HBITMAP bitmap = target == 0 ? CreateCompatibleBitmap(screen, DW, DH) : dib(dst, DW, DH, &bits);
        HBITMAP copy_bitmap = dib(copy, DW, DH, &copy_bits);
        HGDIOBJ old = NULL, old_copy = SelectObject(copy, copy_bitmap);
        HRGN clip = CreateRectRgn(10, 8, 100, 30);
        int x, y, wrong = 0;

        memcpy(copy_bits, start, sizeof(start));
        GdiFlush();
        if (target == 0) SetBitmapBits(bitmap, sizeof(start), start);
        if (target == 1) memcpy(bits, start, sizeof(start));
        if (target != 2) old = SelectObject(hdc, bitmap);
        else BitBlt(hdc, 0, 0, DW, DH, copy, 0, 0, SRCCOPY);
        if (tests[t].clip) SelectClipRgn(hdc, clip);
        if (tests[t].advanced) SetGraphicsMode(hdc, GM_ADVANCED);
        if (!GdiTransparentBlt(hdc, tests[t].x, tests[t].y, tests[t].w, tests[t].h, src, tests[t].sx, tests[t].sy,
                               tests[t].sw, tests[t].sh, RGB(255, 0, 255))) wrong = -1;
        SetGraphicsMode(hdc, GM_COMPATIBLE);
        SelectClipRgn(hdc, NULL);
        GdiFlush();
        if (target == 0) GetBitmapBits(bitmap, sizeof(got), got);
        else if (target == 1) memcpy(got, bits, sizeof(got));
        else
        {
            BitBlt(copy, 0, 0, DW, DH, hdc, 0, 0, SRCCOPY);
            GdiFlush();
            memcpy(got, copy_bits, sizeof(got));
        }
        for (y = 0; y < DH; y++) for (x = 0; x < DW; x++)
        {
            DWORD expect = start[y * DW + x];
            int dx = x - tests[t].x, dy = y - tests[t].y;

            if (dx >= 0 && dx < tests[t].w && dy >= 0 && dy < tests[t].h && (!tests[t].clip || PtInRegion(clip, x, y)))
            {
                int sx = tests[t].sx + (2 * dx + 1) * tests[t].sw / (2 * tests[t].w);
                int sy = tests[t].sy + (2 * dy + 1) * tests[t].sh / (2 * tests[t].h);
                DWORD pixel = src_bits[sy * SW + sx] & 0xffffff;
                expect = pixel == KEY ? expect & 0xffffff : pixel;
            }
            if ((got[y * DW + x] ^ expect) & mask) wrong++;
        }
        if (wrong)
        {
            printf("target %u, test %u: %d wrong\n", target, t, wrong);
            bad++;
        }
        if (target != 2) SelectObject(hdc, old);
        else ReleaseDC(hwnd, hdc);
        SelectObject(copy, old_copy);
        DeleteDC(copy);
        DeleteObject(copy_bitmap);
        DeleteObject(bitmap);
        DeleteObject(clip);
    }
    printf("%d wrong\n", bad);
    return bad != 0;
}
