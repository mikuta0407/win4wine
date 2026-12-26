/* Print the text properties of theme parts with public uxtheme calls.
 * Usage: theme-props [COM1|FILE] [--fonts]. Self-authored; no theme data is exported
 * beyond the property values themselves. */
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <string.h>
#include "probe-output.h"

int wmain(int argc, WCHAR **argv)
{
    static const struct { const WCHAR *cls; int part, state; } items[] = {
        {L"StartPanel", 1, 0}, {L"StartPanel", 2, 0}, {L"StartPanel", 4, 0}, {L"StartPanel", 6, 0},
        {L"StartPanel", 8, 0}, {L"StartPanel", 9, 1}, {L"Button", 1, 1}, {L"TaskBand", 0, 0},
        {L"Rebar", 0, 0}, {L"Rebar", 1, 0}, {L"Rebar", 3, 0}, {L"ComboBox", 1, 1}, {L"ComboBox", 0, 0},
        {L"Edit", 1, 1}, {L"Toolbar", 1, 1}, {L"Toolbar", 0, 0},
    };
    WCHAR line[512];
    HWND hwnd;

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"ThemePropsProbe";
        RegisterClassW(&wc);
        /* XP initializes theming for a process when it opens a window's theme. */
        hwnd = CreateWindowW(wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    }
    emit_wide(L"THEMEPROPS\r\n");
    for (unsigned i = 0; i < ARRAYSIZE(items); i++)
    {
        HTHEME theme = OpenThemeData(hwnd, items[i].cls);
        LOGFONTW font = {0};
        COLORREF color = 0, shadow = 0;
        POINT offset = {0};
        int type = -1;
        HRESULT fh, ch, th, sh, oh;
        if (!theme) continue;
        fh = GetThemeFont(theme, NULL, items[i].part, items[i].state, TMT_FONT, &font);
        ch = GetThemeColor(theme, items[i].part, items[i].state, TMT_TEXTCOLOR, &color);
        th = GetThemeEnumValue(theme, items[i].part, items[i].state, TMT_TEXTSHADOWTYPE, &type);
        sh = GetThemeColor(theme, items[i].part, items[i].state, TMT_TEXTSHADOWCOLOR, &shadow);
        oh = GetThemePosition(theme, items[i].part, items[i].state, TMT_TEXTSHADOWOFFSET, &offset);
        swprintf(line, ARRAYSIZE(line),
                 L"%ls %d %d font=%08lx '%ls' h=%ld w=%ld i=%d q=%d color=%08lx:%06lx shadow=%08lx:%d %08lx:%06lx %08lx:%ld,%ld\r\n",
                 items[i].cls, items[i].part, items[i].state, (unsigned long)fh, font.lfFaceName, font.lfHeight,
                 font.lfWeight, font.lfItalic, font.lfQuality, (unsigned long)ch, (unsigned long)color,
                 (unsigned long)th, type, (unsigned long)sh, (unsigned long)shadow, (unsigned long)oh,
                 offset.x, offset.y);
        emit_wide(line);
        CloseThemeData(theme);
    }
    if (argc > 2 && !wcscmp(argv[2], L"--fonts"))
    {
        static const WCHAR *classes[] = {L"Button", L"Edit", L"ExplorerBar", L"Header", L"ListView", L"Menu",
            L"Progress", L"Rebar", L"ScrollBar", L"Status", L"TaskBand", L"TaskBar", L"Toolbar", L"Tooltip",
            L"TrayNotify", L"TreeView", L"Window", L"StartPanel", L"Clock", L"Tab", L"ComboBox", L"Spin",
            L"Globals", L"Page", L"Navigation", L"Static"};
        for (unsigned c = 0; c < ARRAYSIZE(classes); c++)
        {
            HTHEME theme = OpenThemeData(hwnd, classes[c]);
            if (!theme) continue;
            for (int part = 0; part <= 30; part++)
                for (int state = 0; state <= 2; state++)
                {
                    LOGFONTW font = {0};
                    if (FAILED(GetThemeFont(theme, NULL, part, state, TMT_FONT, &font))) continue;
                    swprintf(line, ARRAYSIZE(line), L"font %ls %d %d '%ls' h=%ld w=%ld i=%d\r\n", classes[c], part,
                             state, font.lfFaceName, font.lfHeight, font.lfWeight, font.lfItalic);
                    emit_wide(line);
                }
            CloseThemeData(theme);
        }
    }
    emit_wide(L"THEMEPROPS complete\r\n");
    return 0;
}
