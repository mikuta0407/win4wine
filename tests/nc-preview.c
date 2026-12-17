/* Draw XP's Display Properties sample with uxtheme's DrawNCPreview (ordinal
 * 13) and Luna, for NONCLIENTMETRICS with one field changed at a time, other
 * sizes and each window flag, and print every pixel of each picture.
 * Usage: nc-preview [FILE]; without FILE the output goes to COM1 (the
 * reference XP machine's serial port). Compare XP's and Wine's line by line. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef HRESULT (WINAPI *draw_nc_preview)(HDC, DWORD, RECT *, LPCWSTR, LPCWSTR, LPCWSTR, NONCLIENTMETRICSW *, COLORREF *);

static HANDLE out;

static void say(const char *text)
{
    DWORD written;
    WriteFile(out, text, (DWORD)strlen(text), &written, NULL);
}

int main(int argc, char **argv)
{
    static const WCHAR luna[] = L"C:\\WINDOWS\\Resources\\Themes\\Luna\\luna.msstyles";
    static char line[4096];
    draw_nc_preview preview = (draw_nc_preview)(void *)GetProcAddress(LoadLibraryA("uxtheme.dll"), (LPCSTR)13);
    NONCLIENTMETRICSW base, metrics;
    COLORREF colors[31];
    BITMAPINFO info;
    HFONT big;
    void *bits;
    HDC dc;
    int variant, x, y, i;

    out = argc > 1 ? CreateFileA(argv[1], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)
                   : CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (!preview) { say("no DrawNCPreview\r\n"); return 1; }
    LoadLibraryA("themeui.dll"); /* Wine's sample takes its texts from it */
    /* XP's size, without iPaddedBorderWidth */
    memset(&base, 0, sizeof(base));
    base.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, base.cbSize, &base, 0);
    for (i = 0; i < 31; i++) colors[i] = GetSysColor(i);
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 407;
    info.bmiHeader.biHeight = -170;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(NULL);
    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0));
    big = CreateFontA(-24, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, "Arial");
    sprintf(line, "metrics message %ld %ls caption %ld border %d\r\n", base.lfMessageFont.lfHeight,
            base.lfMessageFont.lfFaceName, base.lfCaptionFont.lfHeight, base.iBorderWidth);
    say(line);
    for (variant = 0; variant < 18; variant++)
    {
        const WCHAR *file = luna, *size = L"NormalSize";
        DWORD flags = 7;
        RECT rect;
        HRESULT hr;

        metrics = base;
        switch (variant)
        {
        case 1: metrics.lfMessageFont.lfHeight = -24; break;
        case 2: metrics.lfCaptionFont.lfHeight = -24; break;
        case 3: metrics.lfMenuFont.lfHeight = -24; break;
        case 4: metrics.lfStatusFont.lfHeight = -24; break;
        case 5: metrics.lfSmCaptionFont.lfHeight = -24; break;
        case 6: metrics.iBorderWidth = 5; break;
        case 7: metrics.iCaptionHeight = 40; break;
        case 8: metrics.iScrollWidth = 30; metrics.iScrollHeight = 25; break;
        case 9: flags = 1; break;
        case 10: flags = 2; break;
        case 11: flags = 4; break;
        case 12: SelectObject(dc, big); break;
        case 13: size = L"LargeFonts"; break;
        case 14: size = L"ExtraLargeFonts"; break;
        case 15: flags = 0x17; break;
        case 16: file = NULL; break;
        case 17: flags = 2; break;
        }
        memset(bits, 0x40, 407 * 170 * 4);
        SetRect(&rect, 8, 8, 399, 150); /* where XP's Appearance page draws it */
        hr = preview(dc, flags, &rect, file, file ? L"NormalColor" : NULL, file ? size : NULL, &metrics, colors);
        GdiFlush();
        sprintf(line, "variant %d hr %08lx\r\n", variant, hr);
        say(line);
        for (y = 0; y < 170; y++)
        {
            char *end = line;
            for (x = 0; x < 407; x++) end += sprintf(end, "%06lx", ((DWORD *)bits)[y * 407 + x] & 0xffffff);
            strcpy(end, "\r\n");
            say(line);
        }
    }
    say("end\r\n");
    return 0;
}
