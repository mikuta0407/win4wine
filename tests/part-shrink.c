/* Draw Luna's frames, buttons, separators, grippers and scroll bar parts
 * smaller than their sizing margins and print every pixel.
 * Usage: part-shrink [FILE]; without FILE the output goes to COM1 (the
 * reference XP machine's serial port). Public uxtheme calls only; compare
 * the output of XP and of Wine line by line. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>

static HANDLE out;

static void say(const char *text)
{
    DWORD written;
    WriteFile(out, text, (DWORD)strlen(text), &written, NULL);
}

int main(int argc, char **argv)
{
    static const struct { const WCHAR *cls; int part, state, vertical; } parts[] = {
        {L"Toolbar", 5, 1, 0}, {L"Toolbar", 6, 1, 1}, {L"Rebar", 1, 0, 0}, {L"Rebar", 2, 0, 1},
        {L"Window", 7, 1, 0}, {L"Window", 8, 1, 0}, {L"Window", 9, 1, 1}, {L"Window", 7, 2, 0},
        {L"Window", 10, 1, 0}, {L"Window", 11, 1, 0}, {L"Window", 12, 1, 1},
        {L"Button", 1, 1, 0}, {L"Button", 1, 1, 1}, {L"Scrollbar", 3, 1, 0}, {L"Scrollbar", 2, 1, 1},
    };
    static char line[8192];
    HWND hwnd;
    unsigned int p;

    out = argc > 1 ? CreateFileA(argv[1], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)
                   : CreateFileA("COM1", GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    hwnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    for (p = 0; p < sizeof(parts) / sizeof(parts[0]); p++)
    {
        HTHEME theme = OpenThemeData(hwnd, parts[p].cls);
        MARGINS margins = {0};
        SIZE size = {0};
        int n;

        if (!theme) continue;
        GetThemeMargins(theme, NULL, parts[p].part, parts[p].state, 3601 /* TMT_SIZINGMARGINS */, NULL, &margins);
        GetThemePartSize(theme, NULL, parts[p].part, parts[p].state, NULL, TS_TRUE, &size);
        sprintf(line, "part %ls %d %d size %ldx%ld margins %d %d %d %d\r\n", parts[p].cls, parts[p].part,
                parts[p].state, size.cx, size.cy, margins.cxLeftWidth, margins.cxRightWidth,
                margins.cyTopHeight, margins.cyBottomHeight);
        say(line);
        for (n = 1; n <= 14; n++)
        {
            int width = parts[p].vertical ? 14 : n, height = parts[p].vertical ? n : 14, x, y;
            BITMAPINFO info = {0};
            RECT rect = {0, 0, width, height};
            DWORD *bits;
            HBITMAP bitmap;
            HDC dc;

            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            dc = CreateCompatibleDC(NULL);
            bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
            SelectObject(dc, bitmap);
            for (x = 0; x < width * height; x++) bits[x] = 0x00ff00ff;
            DrawThemeBackground(theme, dc, parts[p].part, parts[p].state, &rect, NULL);
            GdiFlush();
            for (y = 0; y < height; y++)
            {
                char *end = line + sprintf(line, "n%d y%d:", n, y);
                for (x = 0; x < width; x++) end += sprintf(end, " %06lx", bits[y * width + x] & 0xffffff);
                strcpy(end, "\r\n");
                say(line);
            }
            DeleteDC(dc);
            DeleteObject(bitmap);
        }
        CloseThemeData(theme);
    }
    say("end\r\n");
    return 0;
}
