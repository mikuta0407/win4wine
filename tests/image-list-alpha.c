/* What comctl32 version 6 keeps of a 32-bit icon in an image list, what it draws
 * from it, and what AlphaBlend does with BlendFlags 0x80, which it passes.
 * Usage: image-list-alpha [COM1|FILE]. Self-authored pixels and public APIs only.
 *
 * The icon is 16x16: row = alpha (alphas[]), column = straight color (colors[]). */
#include <windows.h>
#include <commctrl.h>
#include "probe-output.h"

#define SIZE 16
static const BYTE alphas[SIZE] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 15, 32, 64, 127, 128, 200, 255};
static const BYTE colors[SIZE] = {0, 1, 16, 64, 100, 127, 128, 160, 200, 224, 240, 250, 252, 253, 254, 255};

static HBITMAP section(HDC *dc, int width, int height, DWORD **bits)
{
    BITMAPINFO info = {.bmiHeader = {sizeof(info.bmiHeader), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
    HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)bits, NULL, 0);
    if (dc) SelectObject(*dc = CreateCompatibleDC(NULL), bitmap);
    return bitmap;
}

static void rows(const char *name, const DWORD *bits)
{
    char line[512];
    for (int y = 0; y < SIZE; y++)
    {
        int n = sprintf(line, "%s a%d:", name, alphas[y]);
        for (int x = 0; x < SIZE; x++) n += sprintf(line + n, " %08lx", bits[y * SIZE + x]);
        sprintf(line + n, "\r\n");
        emit(line);
    }
}

static void blends(void)
{
    static const BYTE dsts[] = {0x00, 0x80, 0xf0, 0xff}, constants[] = {255, 128}, flags[] = {0, 0x80};
    DWORD *src_bits, *dst_bits;
    HDC src, dst;
    char line[512];

    section(&src, 1, 1, &src_bits);
    section(&dst, 1, 1, &dst_bits);
    for (unsigned f = 0; f < ARRAYSIZE(flags); f++)
        for (unsigned c = 0; c < ARRAYSIZE(constants); c++)
            for (int a = 0; a < SIZE; a++)
            {
                static const int above[] = {-1, 0, 1, 2, 64};
                BLENDFUNCTION blend = {AC_SRC_OVER, flags[f], constants[c], AC_SRC_ALPHA};
                int n = sprintf(line, "blend f%02x c%d a%d:", flags[f], constants[c], alphas[a]);
                for (unsigned i = 0; i < ARRAYSIZE(above); i++)
                {
                    int s = min(max(alphas[a] + above[i], 0), 255);
                    for (unsigned d = 0; d < ARRAYSIZE(dsts); d++)
                    {
                        BOOL ret;
                        *src_bits = (alphas[a] << 24) | (s << 16) | ((s / 2) << 8) | s;
                        *dst_bits = dsts[d] * 0x01010101u;
                        ret = GdiAlphaBlend(dst, 0, 0, 1, 1, src, 0, 0, 1, 1, blend);
                        GdiFlush();
                        n += ret ? sprintf(line + n, " %08lx", *dst_bits) : sprintf(line + n, " failed");
                    }
                }
                sprintf(line + n, "\r\n");
                emit(line);
            }
}

int wmain(int argc, WCHAR **argv)
{
    static const DWORD backgrounds[] = {0x000000, 0x808080, 0xffffff};
    static const UINT creates[] = {ILC_COLOR32 | ILC_MASK, ILC_COLOR32};
    DWORD *color, *bits;
    ICONINFO icon = {.fIcon = TRUE};
    IMAGEINFO image;
    HICON handle;
    char line[MAX_PATH + 16], name[64], path[MAX_PATH] = "";
    HDC dc;

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    InitCommonControls();
    icon.hbmColor = section(NULL, SIZE, SIZE, &color);
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) color[y * SIZE + x] = ((DWORD)alphas[y] << 24) | colors[x] * 0x010101u;
    icon.hbmMask = CreateBitmap(SIZE, SIZE, 1, 1, NULL);
    PatBlt((dc = CreateCompatibleDC(NULL), SelectObject(dc, icon.hbmMask), dc), 0, 0, SIZE, SIZE, BLACKNESS);
    DeleteDC(dc);
    handle = CreateIconIndirect(&icon);
    section(&dc, SIZE, SIZE, &bits);

    emit("IMAGELISTALPHA\r\n");
    GetModuleFileNameA(GetModuleHandleW(L"comctl32.dll"), path, sizeof(path));
    sprintf(line, "comctl32 %s\r\n", path);
    emit(line);
    for (unsigned c = 0; c < ARRAYSIZE(creates); c++)
    {
        HIMAGELIST list = ImageList_Create(SIZE, SIZE, creates[c], 1, 1);
        int index = ImageList_AddIcon(list, handle);

        memset(&image, 0, sizeof(image));
        ImageList_GetImageInfo(list, index, &image);
        sprintf(line, "list %02x index %d image %ld,%ld\r\n", creates[c], index, image.rcImage.left, image.rcImage.top);
        emit(line);
        if (image.hbmImage)
        {
            BITMAP info;
            GetObjectW(image.hbmImage, sizeof(info), &info);
            sprintf(line, "stored bitmap %ldx%ld %d bits section %d\r\n", info.bmWidth, info.bmHeight,
                    info.bmBitsPixel, info.bmBits != NULL);
            emit(line);
            if (info.bmBitsPixel == 32 && info.bmWidth >= SIZE && info.bmHeight >= SIZE)
            {
                BITMAPINFO all = {.bmiHeader = {sizeof(all.bmiHeader), info.bmWidth, -info.bmHeight, 1, 32, BI_RGB, 0, 0, 0, 0, 0}};
                DWORD *stored = calloc(info.bmWidth * info.bmHeight, 4), copy[SIZE * SIZE];
                GetDIBits(dc, image.hbmImage, 0, info.bmHeight, stored, &all, DIB_RGB_COLORS);
                for (int y = 0; y < SIZE; y++)
                    memcpy(copy + y * SIZE, stored + (image.rcImage.top + y) * info.bmWidth + image.rcImage.left, SIZE * 4);
                sprintf(name, "stored %02x", creates[c]);
                rows(name, copy);
                free(stored);
            }
        }
        for (unsigned b = 0; b < ARRAYSIZE(backgrounds); b++)
        {
            for (int i = 0; i < SIZE * SIZE; i++) bits[i] = backgrounds[b];
            ImageList_Draw(list, index, dc, 0, 0, ILD_TRANSPARENT);
            GdiFlush();
            sprintf(name, "drawn %02x over %06lx", creates[c], backgrounds[b]);
            rows(name, bits);
        }
        ImageList_Destroy(list);
    }
    for (unsigned b = 0; b < ARRAYSIZE(backgrounds); b++)
    {
        for (int i = 0; i < SIZE * SIZE; i++) bits[i] = backgrounds[b];
        DrawIconEx(dc, 0, 0, handle, SIZE, SIZE, 0, NULL, DI_NORMAL);
        GdiFlush();
        sprintf(name, "DrawIconEx over %06lx", backgrounds[b]);
        rows(name, bits);
    }
    blends();
    emit("IMAGELISTALPHA complete\r\n");
    return 0;
}
