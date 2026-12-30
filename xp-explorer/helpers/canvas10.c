/* The pictures of Windows 10's Start menu and taskbar panels (win4wine), a part
 * of startscreen.exe: drawn with their alpha, which GDI's text does not have.
 * All these windows draw on this one canvas, as only one is open at a time. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include "startscreen.h"
#include "canvas10.h"

HDC canvas;
DWORD *bits;
int wide, high;
static HDC mask;
static DWORD *mask_bits;

DWORD over(DWORD below, DWORD color, int alpha) /* color: 0xaarrggbb, premultiplied; alpha: of all of it, to 255 */
{
    DWORD out = 0, rest = 255 - (color >> 24) * alpha / 255;
    for (int shift = 0; shift < 32; shift += 8)
        out |= min(255, ((color >> shift & 255) * alpha + (below >> shift & 255) * rest + 127) / 255) << shift;
    return out;
}

DWORD solid(COLORREF color)
{
    return 0xff000000 | GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color);
}

void shade(const RECT *rect, DWORD color, int alpha, const RECT *clip)
{
    RECT all = {0, 0, wide, high}, part;
    if (!IntersectRect(&part, rect, clip ? clip : &all) || !IntersectRect(&part, &part, &all)) return;
    for (int y = part.top; y < part.bottom; y++)
        for (int x = part.left; x < part.right; x++) bits[y * wide + x] = over(bits[y * wide + x], color, alpha);
}

void write_text(HFONT with, COLORREF color, int alpha, const WCHAR *string, RECT rect, UINT format, const RECT *clip)
{
    RECT all = {0, 0, wide, high}, part;
    HGDIOBJ old;
    HRGN region;

    if (!IntersectRect(&part, &rect, clip ? clip : &all) || !IntersectRect(&part, &part, &all)) return;
    FillRect(mask, &part, GetStockObject(BLACK_BRUSH));
    region = CreateRectRgnIndirect(&part);
    SelectClipRgn(mask, region);
    old = SelectObject(mask, with);
    DrawTextW(mask, string, -1, &rect, format | DT_NOPREFIX | DT_SINGLELINE);
    SelectObject(mask, old);
    SelectClipRgn(mask, NULL);
    DeleteObject(region);
    GdiFlush();
    for (int y = part.top; y < part.bottom; y++)
        for (int x = part.left; x < part.right; x++)
        {
            int covered = mask_bits[y * wide + x] >> 8 & 255;
            if (covered) bits[y * wide + x] = over(bits[y * wide + x], solid(color), covered * alpha / 255);
        }
}

int text_width(HFONT with, const WCHAR *string)
{
    HGDIOBJ old = SelectObject(mask, with);
    SIZE size = {0};
    GetTextExtentPoint32W(mask, string, lstrlenW(string), &size);
    SelectObject(mask, old);
    return size.cx;
}

BITMAPINFO picture_info(int width, int height)
{
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = width, .biHeight = -height,
                                     .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    return info;
}

static HDC make_canvas(DWORD **pixels)
{
    BITMAPINFO info = picture_info(wide, high);
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)pixels, NULL, 0);
    if (bitmap) DeleteObject(SelectObject(dc, bitmap)); /* which leaves the stock one alone */
    else *pixels = NULL;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    return dc;
}

void resize_canvas(int width, int height)
{
    if (bits && width == wide && height == high) return;
    if (canvas) { DeleteObject(GetCurrentObject(canvas, OBJ_BITMAP)); DeleteDC(canvas); }
    if (mask) { DeleteObject(GetCurrentObject(mask, OBJ_BITMAP)); DeleteDC(mask); }
    wide = width, high = height;
    canvas = make_canvas(&bits);
    mask = make_canvas(&mask_bits);
    if (!mask_bits) bits = NULL;
}

/* The blur behind: Explorer's accent policy, 3 */
BOOL blur_behind(HWND window)
{
    struct { DWORD state, flags, color, animation; } accent_policy = {3, 0, 0, 0};
    struct { DWORD attribute; void *data; SIZE_T size; } attribute = {19, &accent_policy, sizeof(accent_policy)};
    BOOL (WINAPI *set)(HWND, void *) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute");
    DWORD value = 1, size = sizeof(value);

    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"EnableTransparency",
                 RRF_RT_REG_DWORD, NULL, &value, &size);
    if (!value) accent_policy.state = 0;
    return set && set(window, &attribute) && value;
}

HFONT make_font(const WCHAR *face, int size, int weight, int quality)
{
    return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, quality, 0, face);
}
