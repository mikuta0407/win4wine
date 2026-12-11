/* preview-temp.exe: DrawMenuBarTemp and DrawCaptionTempW without a window, the way
 * Windows 7's "Window Color and Appearance" (themeui) draws its preview.
 * Prints what was drawn, then PASS/FAIL against the reference Windows 7. In Wine
 * it passes in the Windows 7 shell's session only (the behaviour is gated there). */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* Exported by user32 but not in the SDK headers. */
DWORD WINAPI DrawMenuBarTemp(HWND, HDC, RECT *, HMENU, HFONT);
BOOL WINAPI DrawCaptionTempW(HWND, HDC, const RECT *, HFONT, HICON, const WCHAR *, UINT);

static HDC dc;
static HBITMAP bitmap;
static DWORD *bits;
enum { WIDTH = 300, HEIGHT = 200 };

static void clear(void)
{
    int i;
    for (i = 0; i < WIDTH * HEIGHT; i++) bits[i] = 0x00ff00ff; /* magenta: not drawn */
}

/* Rows (top..bottom) holding dark pixels (menu text) between x0 and x1. */
static void dark_rows(int x0, int x1, int *top, int *bottom)
{
    int x, y;
    *top = -1; *bottom = -1;
    for (y = 0; y < HEIGHT; y++)
        for (x = x0; x < x1; x++)
        {
            DWORD p = bits[y * WIDTH + x];
            if (((p >> 16) & 0xff) + ((p >> 8) & 0xff) + (p & 0xff) < 0x180)
            {
                if (*top < 0) *top = y;
                *bottom = y;
                break;
            }
        }
}

static int count_not(COLORREF colour, int x0, int y0, int x1, int y1)
{
    DWORD skip = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
    int x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            if ((bits[y * WIDTH + x] & 0xffffff) != skip) n++;
    return n;
}

int wmain(void)
{
    BITMAPINFO info = { 0 };
    NONCLIENTMETRICSW ncm;
    HMENU menu = CreateMenu();
    HFONT small, big;
    RECT rect;
    HICON icon;
    int top, bottom, first_top, height1, height2, failures = 0;
    LOGFONTW lf;

    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = WIDTH;
    info.bmiHeader.biHeight = -HEIGHT;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(NULL);
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    SelectObject(dc, bitmap);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    small = CreateFontIndirectW(&ncm.lfMenuFont);
    lf = ncm.lfMenuFont;
    lf.lfHeight = -24;
    big = CreateFontIndirectW(&lf);
    AppendMenuW(menu, MF_STRING, 1, L"Normal");
    AppendMenuW(menu, MF_STRING, 2, L"Selected");

    /* 1. The same menu drawn lower down: do the items follow the rectangle? */
    clear();
    SetRect(&rect, 0, 0, WIDTH, 20);
    height1 = DrawMenuBarTemp(GetDesktopWindow(), dc, &rect, menu, small);
    dark_rows(0, WIDTH, &first_top, &bottom);
    clear();
    SetRect(&rect, 0, 100, WIDTH, 120);
    DrawMenuBarTemp(GetDesktopWindow(), dc, &rect, menu, small);
    dark_rows(0, WIDTH, &top, &bottom);
    printf("menu at 0: height %d, text rows from %d; at 100: text rows %d..%d\n", height1, first_top, top, bottom);
    if (top < 100 || top - 100 != first_top) { printf("FAIL: the items stay where the menu was first drawn\n"); failures++; }

    /* 1b. The bar's background: the menu bar colour, not a visual style's. */
    {
        BOOL flat = FALSE;
        COLORREF want;
        DWORD p = bits[110 * WIDTH + WIDTH - 5] & 0xffffff;
        SystemParametersInfoW(SPI_GETFLATMENU, 0, &flat, 0);
        want = GetSysColor(flat ? COLOR_MENUBAR : COLOR_MENU);
        printf("menu bar background %06lx, flat menus %d, colour %06lx\n", p, flat,
               (unsigned long)((GetRValue(want) << 16) | (GetGValue(want) << 8) | GetBValue(want)));
        if (p != (DWORD)((GetRValue(want) << 16) | (GetGValue(want) << 8) | GetBValue(want)))
        {
            printf("FAIL: the bar is not drawn in the menu bar colour\n");
            failures++;
        }
    }

    /* 2. A bigger font: does the bar get taller? */
    clear();
    SetRect(&rect, 0, 0, WIDTH, 20);
    height2 = DrawMenuBarTemp(GetDesktopWindow(), dc, &rect, menu, big);
    dark_rows(0, WIDTH, &top, &bottom);
    printf("bigger font: height %d (was %d), text rows %d..%d, rect bottom %ld\n", height2, height1, top, bottom, rect.bottom);
    if (height2 <= height1 + 8 || rect.bottom != 20) { printf("FAIL: the bar keeps its height for a bigger font, or the rectangle changed\n"); failures++; }

    /* 3. DrawCaptionTempW without a window, with an icon and DC_ICON. */
    clear();
    icon = LoadIconW(NULL, (LPCWSTR)IDI_ERROR);
    SetRect(&rect, 0, 0, WIDTH, 30);
    DrawCaptionTempW(NULL, dc, &rect, NULL, icon, L"Caption", DC_ACTIVE | DC_ICON | DC_TEXT | DC_GRADIENT);
    {
        int red = 0, x, y;
        for (y = 0; y < 30; y++)
            for (x = 0; x < 24; x++)
            {
                DWORD p = bits[y * WIDTH + x] & 0xffffff;
                if ((p >> 16) > 0xc0 && ((p >> 8) & 0xff) < 0x60 && (p & 0xff) < 0x60) red++;
            }
        printf("caption: %d red icon pixels at the left, %d pixels drawn in total\n", red, count_not(0x00ff00ff, 0, 0, WIDTH, 30));
    }
    /* 4. No window and no icon: is an icon drawn, where does the text start? */
    clear();
    SetRect(&rect, 0, 0, WIDTH, 30);
    DrawCaptionTempW(NULL, dc, &rect, NULL, NULL, L"Caption", DC_ACTIVE | DC_ICON | DC_TEXT | DC_GRADIENT);
    {
        int x, y, first = -1, n = 0;
        COLORREF colour = GetSysColor(COLOR_CAPTIONTEXT);
        DWORD want = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
        for (x = 0; x < WIDTH && first < 0; x++)
            for (y = 0; y < 30; y++)
                if ((bits[y * WIDTH + x] & 0xffffff) == want) { first = x; break; }
        for (y = 0; y < 30; y++)
            for (x = 0; x < 24; x++)
            {
                DWORD p = bits[y * WIDTH + x] & 0xffffff;
                if (((p >> 16) & 0xff) + ((p >> 8) & 0xff) + (p & 0xff) < 0x100) n++;
            }
        printf("caption without icon: text starts at x %d, %d dark pixels at the left\n", first, n);
        if (first < 0 || first > 10) { printf("FAIL: room for an icon with neither a window nor an icon\n"); failures++; }
    }
    {
        static const UINT flags[] = { 0, LR_DEFAULTCOLOR | LR_SHARED, LR_SHARED, LR_DEFAULTSIZE, LR_CREATEDIBSECTION, LR_LOADTRANSPARENT };
        unsigned int k;
        for (k = 0; k < ARRAYSIZE(flags); k++)
        {
            HANDLE h;
            SetLastError(0xdeadbeef);
            h = LoadImageW(NULL, MAKEINTRESOURCEW(32512), IMAGE_ICON, 18, 18, flags[k]);
            printf("LoadImageW(NULL, 32512, IMAGE_ICON, 18, 18, %#x) = %p, error %lu\n", flags[k], h, GetLastError());
            if (!h != !(flags[k] & LR_SHARED) || (!h && GetLastError() != ERROR_RESOURCE_TYPE_NOT_FOUND))
            {
                printf("FAIL: a system icon loads only with LR_SHARED, error 1813 without\n");
                failures++;
            }
        }
    }
    {
        HANDLE plain, shared;
        SetLastError(0xdeadbeef);
        plain = LoadImageW(NULL, MAKEINTRESOURCEW(32512), IMAGE_CURSOR, 0, 0, 0);
        printf("LoadImageW(NULL, 32512, IMAGE_CURSOR, 0, 0, 0) = %p, error %lu\n", plain, GetLastError());
        shared = LoadImageW(NULL, MAKEINTRESOURCEW(32512), IMAGE_CURSOR, 0, 0, LR_SHARED);
        if (plain || GetLastError() != ERROR_RESOURCE_TYPE_NOT_FOUND || !shared)
        {
            printf("FAIL: a system cursor loads only with LR_SHARED, error 1813 without\n");
            failures++;
        }
    }
    printf(failures ? "FAIL\n" : "PASS\n");
    return failures;
}
