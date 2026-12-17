/* XP's uxtheme metrics for 96 DPI and the system DPI, in the XP shell session.
 * Reference XP (Japanese Luna): GetThemeSysFont96 (ordinal 19) gives -13 and -12
 * at 96 and 120 DPI and GetThemeSysFont -13/-16 and -12/-15; GetThemeSysSize96
 * (ordinal 18) gives the style's sizes and, where Luna's [SysMetrics] has none,
 * 18 for SM_CXSIZE and SM_CXMENUSIZE, 19 for SM_CYMENUSIZE and 1 for SM_CXFRAME,
 * also after other NONCLIENTMETRICS were set; GetThemeSysSize scales them to the
 * DPI; a NULL handle gives E_HANDLE and 0. */
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <stdio.h>
#include <string.h>

typedef HRESULT (WINAPI *font96_fn)(HTHEME, int, LOGFONTW *);
typedef int (WINAPI *size96_fn)(HTHEME, int);
typedef HRESULT (WINAPI *openfile_fn)(LPCWSTR, LPCWSTR, LPCWSTR, HANDLE *, DWORD);
typedef HTHEME (WINAPI *fromfile_fn)(HANDLE, HWND, LPCWSTR, DWORD);

static int failures;

static void check(int ok, const char *what, int got, int expected)
{
    if (ok) return;
    printf("FAIL %s: %d, expected %d\n", what, got, expected);
    failures++;
}

static void check_theme(const char *name, HTHEME theme, int dpi, font96_fn font96, size96_fn size96)
{
    static const int fonts[] = {TMT_CAPTIONFONT, TMT_SMALLCAPTIONFONT, TMT_MENUFONT, TMT_STATUSFONT, TMT_MSGBOXFONT, TMT_ICONTITLEFONT};
    static const struct { int id, value; } defaults[] =
        {{SM_CXSIZE, 18}, {SM_CXMENUSIZE, 18}, {SM_CYMENUSIZE, 19}, {SM_CXFRAME, 1}};
    static const int sizes[] = {SM_CXVSCROLL, SM_CYHSCROLL, SM_CYSIZE, SM_CXSMSIZE, SM_CYSMSIZE,
                                SM_CXSIZE, SM_CXMENUSIZE, SM_CYMENUSIZE, SM_CXFRAME};
    char what[128];
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(fonts); i++)
    {
        LOGFONTW font, font96_value;
        HRESULT hr = GetThemeSysFont(theme, fonts[i], &font), hr96 = font96(theme, fonts[i], &font96_value);
        sprintf(what, "%s font %d", name, fonts[i]);
        check(hr == S_OK && hr96 == S_OK, what, hr96, S_OK);
        if (hr != S_OK || hr96 != S_OK) continue;
        check(font.lfHeight == MulDiv(font96_value.lfHeight, dpi, 96), what, font.lfHeight, MulDiv(font96_value.lfHeight, dpi, 96));
    }
    for (i = 0; i < ARRAYSIZE(defaults); i++)
    {
        sprintf(what, "%s 96 DPI size %d", name, defaults[i].id);
        check(size96(theme, defaults[i].id) == defaults[i].value, what, size96(theme, defaults[i].id), defaults[i].value);
    }
    for (i = 0; i < ARRAYSIZE(sizes); i++)
    {
        int expected = MulDiv(size96(theme, sizes[i]), dpi, 96);
        sprintf(what, "%s size %d", name, sizes[i]);
        check(GetThemeSysSize(theme, sizes[i]) == expected, what, GetThemeSysSize(theme, sizes[i]), expected);
    }
}

int main(void)
{
    HMODULE uxtheme = LoadLibraryA("uxtheme.dll");
    font96_fn font96 = (font96_fn)(void *)GetProcAddress(uxtheme, (LPCSTR)19);
    size96_fn size96 = (size96_fn)(void *)GetProcAddress(uxtheme, (LPCSTR)18);
    openfile_fn openfile = (openfile_fn)(void *)GetProcAddress(uxtheme, (LPCSTR)2);
    fromfile_fn fromfile = (fromfile_fn)(void *)GetProcAddress(uxtheme, (LPCSTR)16);
    HWND hwnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY);
    WCHAR path[MAX_PATH];
    NONCLIENTMETRICSW old, changed;
    LOGFONTW font;
    HANDLE file = NULL;
    HTHEME active, opened = NULL;

    if (!font96 || !size96 || !openfile || !fromfile) { printf("FAIL uxtheme ordinals missing\n"); return 1; }
    GetWindowsDirectoryW(path, MAX_PATH);
    lstrcatW(path, L"\\Resources\\Themes\\Luna\\luna.msstyles");
    if (SUCCEEDED(openfile(path, L"NormalColor", L"NormalSize", &file, 0))) opened = fromfile(file, hwnd, L"WINDOW", 0);
    active = OpenThemeData(hwnd, L"WINDOW");
    if (!opened) { printf("FAIL luna.msstyles not opened\n"); return 1; }
    printf("dpi %d active %p\n", dpi, active);

    check(font96(NULL, TMT_CAPTIONFONT, &font) == E_HANDLE, "NULL theme font", font96(NULL, TMT_CAPTIONFONT, &font), E_HANDLE);
    check(size96(NULL, SM_CXSIZE) == 0, "NULL theme size", size96(NULL, SM_CXSIZE), 0);
    check_theme("file", opened, dpi, font96, size96);
    if (active) check_theme("active", active, dpi, font96, size96);

    /* the defaults are XP's, not the session's metrics */
    old.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, old.cbSize, &old, 0);
    changed = old;
    changed.iBorderWidth = 5; changed.iCaptionWidth = 30; changed.iMenuWidth = 31; changed.iMenuHeight = 32;
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, changed.cbSize, &changed, 0);
    check_theme("file, other metrics", opened, dpi, font96, size96);
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, old.cbSize, &old, 0);

    printf(failures ? "theme-sys96: %d failures\n" : "theme-sys96: ok\n", failures);
    return failures != 0;
}
