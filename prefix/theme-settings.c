/* Apply themes through our Wine builtin implementation, never native uxtheme. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static BOOL initialize_classic_fonts(void)
{
    const WCHAR *names[]={L"CaptionFont",L"SmallCaptionFont",L"MenuFont",L"StatusFont",L"MessageFont",L"IconFont"};
    LOGFONTW fonts[6];
    NONCLIENTMETRICSW metrics={0};
    DPI_AWARENESS_CONTEXT previous;
    HKEY key;
    BOOL result;
    if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Win4Wine\\ThemeProfiles\\XPClassic",0,KEY_READ,&key))return FALSE;
    for(unsigned i=0;i<6;i++)
    {
        DWORD type,bytes=sizeof(fonts[i]);
        if(RegQueryValueExW(key,names[i],NULL,&type,(BYTE*)&fonts[i],&bytes)||type!=REG_BINARY||bytes!=sizeof(fonts[i])
           ||fonts[i].lfHeight>=0||fonts[i].lfWeight<0||fonts[i].lfWeight>1000
           ||!fonts[i].lfFaceName[0]||fonts[i].lfFaceName[LF_FACESIZE-1])
        {RegCloseKey(key);return FALSE;}
    }
    RegCloseKey(key);
    previous=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    metrics.cbSize=sizeof(metrics);
    result=SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0);
    if(result)
    {
        metrics.lfCaptionFont=fonts[0];metrics.lfSmCaptionFont=fonts[1];metrics.lfMenuFont=fonts[2];
        metrics.lfStatusFont=fonts[3];metrics.lfMessageFont=fonts[4];
        result=SystemParametersInfoW(SPI_SETNONCLIENTMETRICS,sizeof(metrics),&metrics,SPIF_UPDATEINIFILE)
               &&SystemParametersInfoW(SPI_SETICONTITLELOGFONT,sizeof(fonts[5]),&fonts[5],SPIF_UPDATEINIFILE);
    }
    SetThreadDpiAwarenessContext(previous);
    return result;
}

/* Windows 7's Windows Classic theme (classic.theme): no wallpaper, links in
 * navy, the classic sizes read on the reference machine (borders of 1 without
 * padding, 16 pixel scroll bars, 18 pixel captions and menus, 12x15 small
 * captions) and the theme's font in all six places (themeui.dll's strings
 * 2037 to 2042: MS UI Gothic 9 point in Japanese, Tahoma 8 point in English),
 * bold in the captions. The other colors are Wine's classic ones (Windows
 * Standard), as Windows 7's. */
static BOOL set_win7_classic(const WCHAR *face, LONG height)
{
    static const INT element = COLOR_HOTLIGHT;
    static const COLORREF hot = RGB(0, 0, 128);
    const UINT update = SPIF_UPDATEINIFILE | SPIF_SENDCHANGE;
    NONCLIENTMETRICSW metrics;
    LOGFONTW font;
    DPI_AWARENESS_CONTEXT previous;
    BOOL result;
    memset(&metrics, 0, sizeof(metrics));
    metrics.cbSize = sizeof(metrics);
    memset(&font, 0, sizeof(font));
    font.lfHeight = height;
    font.lfWeight = FW_NORMAL;
    font.lfCharSet = DEFAULT_CHARSET;
    if (wcslen(face) >= LF_FACESIZE) return FALSE;
    wcscpy(font.lfFaceName, face);
    previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    result = SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, 96);
    if (result)
    {
        metrics.iBorderWidth = 1;
        metrics.iPaddedBorderWidth = 0;
        metrics.iScrollWidth = metrics.iScrollHeight = 16;
        metrics.iCaptionWidth = metrics.iCaptionHeight = 18;
        metrics.iSmCaptionWidth = 12;
        metrics.iSmCaptionHeight = 15;
        metrics.iMenuWidth = metrics.iMenuHeight = 18;
        metrics.lfMenuFont = metrics.lfStatusFont = metrics.lfMessageFont = font;
        font.lfWeight = FW_BOLD;
        metrics.lfCaptionFont = metrics.lfSmCaptionFont = font;
        font.lfWeight = FW_NORMAL;
        result = SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(metrics), &metrics, update) &&
                 SystemParametersInfoW(SPI_SETICONTITLELOGFONT, sizeof(font), &font, update) &&
                 SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, (void *)L"", update) &&
                 SetSysColors(1, &element, &hot) &&
                 /* SetSysColors lasts for the session only, as on Windows */
                 !RegSetKeyValueW(HKEY_CURRENT_USER, L"Control Panel\\Colors", L"HotTrackingColor", REG_SZ,
                                  L"0 0 128", sizeof(L"0 0 128"));
    }
    SetThreadDpiAwarenessContext(previous);
    return result;
}

int wmain(int argc, WCHAR **argv)
{
    HMODULE module;
    HRESULT (WINAPI *open_theme)(LPCWSTR, LPCWSTR, LPCWSTR, HANDLE *, DWORD);
    HRESULT (WINAPI *close_theme)(HANDLE);
    HRESULT (WINAPI *apply_theme)(HANDLE, char *, HWND);
    HANDLE file = NULL;
    HRESULT hr;
    BOOL luna,initialize,win7 = FALSE;
    const WCHAR *win7_face = NULL;
    LONG win7_height = 0;
    /* "msstyles PATH COLOR SIZE" applies another visual style (ReactOS's themes). */
    const WCHAR *path = L"C:\\windows\\Resources\\Themes\\Luna\\luna.msstyles";
    const WCHAR *color = L"NormalColor", *size = L"NormalSize";
    /* "wallpaper PATH": the wallpaper set as Windows sets it (SPI_SETDESKWALLPAPER),
     * for the running shell's desktop; "wallpaper": the present one again */
    WCHAR present[MAX_PATH] = L"";
    if (argc == 2 && !wcscmp(argv[1], L"wallpaper"))
        return SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, present, 0) && *present &&
               SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, present, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) ? 0 : 1;
    if (argc == 3 && !wcscmp(argv[1], L"wallpaper"))
        return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, argv[2], SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) ? 0 : 1;
    /* "win7-classic FACE HEIGHT": Windows 7's Windows Classic with its font */
    if (argc == 4 && !wcscmp(argv[1], L"win7-classic"))
    {
        win7 = TRUE;
        win7_face = argv[2];
        win7_height = wcstol(argv[3], NULL, 10);
        argv[1] = (WCHAR *)L"classic";
        argc = 2;
    }
    if (argc == 5 && !wcscmp(argv[1], L"msstyles"))
    {
        path = argv[2];
        color = argv[3];
        size = argv[4];
        argv[1] = (WCHAR *)L"luna";
        argc = 2;
    }
    if (argc != 2 || (wcscmp(argv[1], L"classic") && wcscmp(argv[1], L"luna") && wcscmp(argv[1],L"classic-initialize"))) return 2;
    luna = !wcscmp(argv[1], L"luna");
    initialize = !wcscmp(argv[1], L"classic-initialize");
    module = LoadLibraryW(L"uxtheme.dll");
    if (!module) return 1;
    /* Ordinals and signatures come from Wine's own uxtheme/system.c (the same in 10.0 and 11.0). */
    open_theme = (void *)GetProcAddress(module, MAKEINTRESOURCEA(2));
    close_theme = (void *)GetProcAddress(module, MAKEINTRESOURCEA(3));
    apply_theme = (void *)GetProcAddress(module, MAKEINTRESOURCEA(4));
    if (!open_theme || !close_theme || !apply_theme) return 1;
    /* Restore saved classic metrics first; a fresh theme then applies all metrics. */
    hr = apply_theme(NULL, NULL, NULL);
    if (FAILED(hr)) goto failed;
    if (win7 && (win7_height >= 0 || !set_win7_classic(win7_face, win7_height))) { hr = E_FAIL; goto failed; }
    if(initialize&&!initialize_classic_fonts())
    {hr=E_FAIL;goto failed;}
    if (luna||initialize)
    {
        hr = open_theme(path, color, size, &file, 0);
        if (SUCCEEDED(hr)) hr = apply_theme(file, NULL, NULL);
        if (file) close_theme(file);
        if (FAILED(hr)) goto failed;
    }
    /* Wine captures the new classic SPI baseline on the first Luna apply.
     * Restore it in this process, then later processes can read it normally. */
    if(initialize)
    {
        hr=apply_theme(NULL,NULL,NULL);
        if(FAILED(hr))goto failed;
    }
    if (!!IsThemeActive() != luna) return 1;
    printf("Theme applied: %s\n", luna ? "luna" : "classic");
    FreeLibrary(module);
    return 0;
failed:
    fprintf(stderr, "Wine theme application failed: %#lx\n", (unsigned long)hr);
    FreeLibrary(module);
    return 1;
}
