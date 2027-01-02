/* Which colour DrawThemeTextEx takes for each combination of the color flags (Wine patch
 * uxtheme-drawthemetextex-colorprop), read from the drawn pixels and in a text callback.
 * The theme is the group heading's of a list. Also runs on Windows; compare the outputs.
 *   theme-text-options.exe [OUTPUT]
 * Build: x86_64-w64-mingw32-gcc -municode -O2 -o theme-text-options.exe theme-text-options.c -luxtheme -lgdi32 -luser32 */
#define _WIN32_WINNT 0x0601
#include "probe-output.h"
#include <uxtheme.h>
#include <vssym32.h>

static COLORREF seen;

static int WINAPI callback(HDC hdc, LPWSTR text, int count, RECT *rect, UINT flags, LPARAM param)
{
    seen = GetTextColor(hdc);
    return DrawTextW(hdc, text, count, rect, flags);
}

int wmain(int argc, WCHAR **argv)
{
    static const struct { DWORD flags; int prop, state; } tests[] =
    {
        {0, 0, 0}, {DTT_TEXTCOLOR, 0, 0},
        {DTT_COLORPROP, TMT_TEXTCOLOR, 0}, {DTT_COLORPROP, TMT_HEADING1TEXTCOLOR, 0},
        {DTT_COLORPROP | DTT_TEXTCOLOR, TMT_TEXTCOLOR, 0}, {DTT_COLORPROP | DTT_TEXTCOLOR, TMT_HEADING1TEXTCOLOR, 0},
        {DTT_COLORPROP, 3999, 0}, {DTT_COLORPROP | DTT_TEXTCOLOR, 3999, 0},
        {DTT_STATEID, 0, 2}, {DTT_STATEID | DTT_COLORPROP, TMT_HEADING1TEXTCOLOR, 2},
    };
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), 100, -30, 1, 32, BI_RGB}};
    DWORD *bits;
    HWND window;
    HTHEME theme;
    HDC hdc;
    int part, state, prop;
    unsigned int i, j, composited;

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 1;
    window = CreateWindowW(L"static", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    SetWindowTheme(window, L"Explorer", NULL);
    if (!(theme = OpenThemeData(window, L"ListView"))) return 1;
    for (part = 0; part <= 8; part++)
        for (state = 0; state <= 2; state++)
            for (prop = TMT_BORDERCOLOR; prop <= 3830; prop++)
            {
                COLORREF color;
                if (SUCCEEDED(GetThemeColor(theme, part, state, prop, &color)))
                    fprintf(out, "color %d %d %d: %06lx\n", part, state, prop, color);
            }
    hdc = CreateCompatibleDC(NULL);
    SelectObject(hdc, CreateDIBSection(hdc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0));
    SetTextColor(hdc, 0x00c000);
    for (composited = 0; composited < 2; composited++)
        for (i = 0; i < ARRAYSIZE(tests); i++)
        {
            DTTOPTS options = {sizeof(options)};
            RECT rect = {0, 0, 100, 30};
            DWORD darkest = 0xffffff, darkest_sum = 3 * 255;
            HRESULT hr;

            options.dwFlags = tests[i].flags | (composited ? DTT_COMPOSITED : 0);
            options.crText = 0x0000ff;
            options.iColorPropId = tests[i].prop;
            options.iStateId = tests[i].state;
            for (j = 0; j < 3000; j++) bits[j] = 0xffffffff;
            hr = DrawThemeTextEx(theme, hdc, LVP_GROUPHEADER, 1, L"\x25a0\x25a0\x25a0", -1, DT_SINGLELINE, &rect, &options);
            GdiFlush();
            for (j = 0; j < 3000; j++)
            {
                DWORD c = bits[j] & 0xffffff, sum = (c & 0xff) + (c >> 8 & 0xff) + (c >> 16);
                if (sum < darkest_sum) darkest = c, darkest_sum = sum;
            }
            seen = 0xdeadbeef;
            options.dwFlags |= DTT_CALLBACK;
            options.pfnDrawTextCallback = callback;
            DrawThemeTextEx(theme, hdc, LVP_GROUPHEADER, 1, L"text", -1, DT_SINGLELINE, &rect, &options);
            fprintf(out, "flags %04lx prop %d state %d: %08lx, pixel (rgb) %06lx, callback (bgr) %06lx\n",
                    tests[i].flags | (composited ? DTT_COMPOSITED : 0), tests[i].prop, tests[i].state, hr, darkest, seen);
        }
    emit("== end\n");
    return 0;
}
