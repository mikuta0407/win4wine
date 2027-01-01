/* What the visual style holds for the desktop window manager: the properties of
 * each part of the "DWMWindow" class, through uxtheme's public functions.
 * Prints numbers only. */
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

int main(void)
{
    /* Windows themes a process once it has a window */
    HWND window = CreateWindowW(L"STATIC", L"probe", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    HTHEME theme = OpenThemeData(window, L"DWMWindow");
    int part, state;

    if (!theme)
    {
        printf("no DWMWindow class: error %lu, theme active %d, app themed %d, Window class %d\n", GetLastError(),
               IsThemeActive(), IsAppThemed(), OpenThemeData(NULL, L"Window") != NULL);
        return 1;
    }
    for (part = 1; part < 80; part++)
    for (state = 0; state < 2; state++)
    {
        RECT r;
        MARGINS m;
        POINT p;
        SIZE s;
        COLORREF c;
        int n;
        char line[600];
        int len = 0;

        if (SUCCEEDED(GetThemeRect(theme, part, state, 8002 /* ATLASRECT */, &r)))
            len += sprintf(line + len, " atlas=%ld,%ld,%ld,%ld", r.left, r.top, r.right, r.bottom);
        if (SUCCEEDED(GetThemeMargins(theme, NULL, part, state, TMT_SIZINGMARGINS, NULL, &m)))
            len += sprintf(line + len, " sizing=%d,%d,%d,%d", m.cxLeftWidth, m.cxRightWidth, m.cyTopHeight, m.cyBottomHeight);
        if (SUCCEEDED(GetThemeMargins(theme, NULL, part, state, TMT_CONTENTMARGINS, NULL, &m)))
            len += sprintf(line + len, " content=%d,%d,%d,%d", m.cxLeftWidth, m.cxRightWidth, m.cyTopHeight, m.cyBottomHeight);
        if (SUCCEEDED(GetThemePosition(theme, part, state, TMT_OFFSET, &p)))
            len += sprintf(line + len, " offset=%ld,%ld", p.x, p.y);
        if (SUCCEEDED(GetThemeInt(theme, part, state, TMT_IMAGECOUNT, &n))) len += sprintf(line + len, " count=%d", n);
        if (SUCCEEDED(GetThemeEnumValue(theme, part, state, TMT_IMAGELAYOUT, &n))) len += sprintf(line + len, " layout=%d", n);
        if (SUCCEEDED(GetThemeEnumValue(theme, part, state, TMT_SIZINGTYPE, &n))) len += sprintf(line + len, " type=%d", n);
        if (SUCCEEDED(GetThemeColor(theme, part, state, TMT_TEXTCOLOR, &c))) len += sprintf(line + len, " text=%06lx", c);
        if (SUCCEEDED(GetThemeInt(theme, part, state, TMT_TEXTGLOWSIZE, &n))) len += sprintf(line + len, " glowsize=%d", n);
        if (SUCCEEDED(GetThemePartSize(theme, NULL, part, state, NULL, TS_TRUE, &s)))
            len += sprintf(line + len, " size=%ldx%ld", s.cx, s.cy);
        if (len) printf("part %d state %d:%s\n", part, state, line);
    }
    CloseThemeData(theme);
    return 0;
}
