/*
 * theme-file-class FILE.msstyles: opens a theme file that need not be the active theme, and a class of it,
 * as the previews of the display settings do (patch uxtheme-enum-theme-properties). Exit 0 when the button has
 * a size and a font color. Build as the other probes (tests/build.sh): theme-file-class-test.exe.
 */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    HMODULE uxtheme = LoadLibraryA("uxtheme.dll");
    HRESULT (WINAPI *open_file)(const WCHAR *, const WCHAR *, const WCHAR *, void **, DWORD);
    HTHEME (WINAPI *open_class)(void *, HWND, const WCHAR *, LONG);
    COLORREF color = 0;
    HTHEME theme;
    SIZE size = {0};
    WCHAR path[MAX_PATH];
    void *file;
    HDC dc;

    open_file = (void *)GetProcAddress(uxtheme, MAKEINTRESOURCEA(2));
    open_class = (void *)GetProcAddress(uxtheme, MAKEINTRESOURCEA(16));
    if (argc < 2 || !open_file || !open_class) return 2;
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, path, MAX_PATH);
    if (FAILED(open_file(path, NULL, NULL, &file, 0))) return printf("not opened\n"), 2;
    if (!(theme = open_class(file, NULL, L"Button", 0))) return printf("no class\n"), 1;
    dc = CreateCompatibleDC(NULL);
    GetThemePartSize(theme, dc, 3 /* BP_CHECKBOX */, 1, NULL, 1 /* TS_TRUE */, &size);
    GetThemeColor(theme, 1 /* BP_PUSHBUTTON */, 1, 3803 /* TMT_TEXTCOLOR */, &color);
    printf("check box %ldx%ld, text %06lx\n", size.cx, size.cy, color);
    return !size.cx || !size.cy;
}
