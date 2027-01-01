/* What text drawing does to the alpha of a 32-bit surface that was opaque
 * white: DrawThemeTextEx with only DTT_TEXTCOLOR and with DTT_COMPOSITED,
 * DrawThemeText, and GDI's DrawText, with a ClearType and a plain font, into
 * a DIB section and into a buffered paint. Prints the alpha values found. */
#define _WIN32_WINNT 0x0601
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>

static void report(const char *what, const DWORD *bits, int count)
{
    int i, changed = 0, alpha0 = 0, alpha255 = 0, other = 0;

    for (i = 0; i < count; i++)
    {
        DWORD p = bits[i], a = p >> 24;
        if ((p & 0xffffff) != 0xffffff) changed++;
        else continue;
        if (!a) alpha0++; else if (a == 255) alpha255++; else other++;
    }
    printf("%-34s text pixels %4d: alpha 0 in %4d, 255 in %4d, other %4d\n", what, changed, alpha0, alpha255, other);
}

int main(void)
{
    static const char *names[] = {"DrawThemeTextEx DTT_TEXTCOLOR", "DrawThemeTextEx DTT_COMPOSITED",
                                  "DrawThemeText", "GDI DrawText"};
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), 200, -30, 1, 32, BI_RGB}};
    HWND hwnd = CreateWindowExW(0, L"static", L"", WS_POPUP, 0, 0, 10, 10, 0, 0, 0, 0);
    HTHEME theme = OpenThemeData(hwnd, L"Menu");
    int quality, way, buffered, i;
    RECT rect = {0, 0, 200, 30};

    printf("theme %s, composition text test\n", theme ? "open" : "none");
    BufferedPaintInit();
    for (buffered = 0; buffered < 2; buffered++)
    for (quality = 0; quality < 2; quality++)
    for (way = 0; way < 4; way++)
    {
        HDC screen = GetDC(NULL), target = CreateCompatibleDC(screen), dc = target;
        DWORD *bits, *pixels;
        HBITMAP bitmap = CreateDIBSection(target, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
        HPAINTBUFFER paint = NULL;
        HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                 quality ? NONANTIALIASED_QUALITY : CLEARTYPE_QUALITY, 0, L"Segoe UI");
        DTTOPTS options = {sizeof(options)};
        RGBQUAD *quad;
        int stride;
        char label[80];

        SelectObject(target, bitmap);
        if (buffered)
        {
            paint = BeginBufferedPaint(target, &rect, BPBF_TOPDOWNDIB, NULL, &dc);
            GetBufferedPaintBits(paint, &quad, &stride);
            pixels = (DWORD *)quad;
        }
        else pixels = bits, stride = 200;
        GdiFlush();
        for (i = 0; i < stride * 30; i++) pixels[i] = 0xffffffff;
        SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, 0);
        options.dwFlags = DTT_TEXTCOLOR | (way == 1 ? DTT_COMPOSITED : 0);
        options.crText = 0;
        if (way < 2)
            DrawThemeTextEx(theme, dc, 0, 0, L"Unpin this program", -1, DT_SINGLELINE | DT_VCENTER, &rect, &options);
        else if (way == 2)
            DrawThemeText(theme, dc, 14, 1, L"Unpin this program", -1, DT_SINGLELINE | DT_VCENTER, 0, &rect);
        else
            DrawTextW(dc, L"Unpin this program", -1, &rect, DT_SINGLELINE | DT_VCENTER);
        GdiFlush();
        sprintf(label, "%s%s%s", names[way], quality ? " aliased" : " cleartype", buffered ? " buffered" : "");
        report(label, pixels, stride * 30);
        if (paint) EndBufferedPaint(paint, FALSE);
        DeleteDC(target);
        DeleteObject(bitmap);
        DeleteObject(font);
        ReleaseDC(NULL, screen);
    }
    return 0;
}
