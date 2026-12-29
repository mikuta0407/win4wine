/* What DrawCaptionTempW returns, by its flags and by the width it is given.
 *
 *   drawcaptiontemp-return.exe OUT */
#include <windows.h>
#include <stdio.h>

/* not in the SDK's headers */
BOOL WINAPI DrawCaptionTempW(HWND, HDC, const RECT *, HFONT, HICON, const WCHAR *, UINT);

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmd, int show)
{
    static const UINT flags[] = {0, DC_TEXT, DC_ICON, DC_TEXT | DC_ICON, DC_TEXT | DC_INBUTTON,
                                 DC_TEXT | DC_ICON | DC_INBUTTON, DC_TEXT | DC_ICON | DC_INBUTTON | 0x2000,
                                 DC_TEXT | DC_ICON | DC_INBUTTON | DC_ACTIVE | 0x2000, DC_ICON | DC_INBUTTON};
    static const WCHAR text[] = L"A window's title";
    HFONT font = GetStockObject(DEFAULT_GUI_FONT);
    HWND hwnd = CreateWindowW(L"Static", text, WS_OVERLAPPEDWINDOW, 0, 0, 300, 100, NULL, NULL, instance, NULL);
    HDC screen = GetDC(NULL), hdc = CreateCompatibleDC(screen);
    FILE *out = fopen(cmd, "w");
    SIZE size;
    unsigned i;

    if (!out) return 1;
    SelectObject(hdc, CreateCompatibleBitmap(screen, 400, 40));
    SelectObject(hdc, font);
    GetTextExtentPoint32W(hdc, text, lstrlenW(text), &size);
    fprintf(out, "text %ld wide, small icon %d\n", size.cx, GetSystemMetrics(SM_CXSMICON));
    for (i = 0; i < ARRAYSIZE(flags); ++i)
    {
        RECT rect = {0, 0, 300, 20};
        int first = -1, width;
        BOOL wide = DrawCaptionTempW(hwnd, hdc, &rect, font, NULL, NULL, flags[i]);
        BOOL empty = DrawCaptionTempW(hwnd, hdc, &rect, font, NULL, L"", flags[i]), narrow;
        rect.right = 40;
        narrow = DrawCaptionTempW(hwnd, hdc, &rect, font, NULL, NULL, flags[i]);
        for (width = 1; width <= 300 && first < 0; ++width)
        {
            rect.right = width;
            if (DrawCaptionTempW(hwnd, hdc, &rect, font, NULL, NULL, flags[i])) first = width;
        }
        fprintf(out, "flags %04x: wide %d, narrow %d, no text %d, TRUE from width %d\n",
                flags[i], wide, narrow, empty, first);
    }
    fclose(out);
    return 0;
}
