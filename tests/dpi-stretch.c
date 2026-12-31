/* Which programs a session with a higher DPI stretches (Wine patch
 * win32u-external-stretch-dpi-unaware). At 144 DPI, the build without a
 * manifest is laid out at 96 DPI outside the shell's folders and is DPI aware
 * inside them; the build with dpi-stretch.manifest (dpi-stretch-aware-test.exe)
 * is DPI aware everywhere, and so is the one that links to DirectDraw as games
 * do (GAME, dpi-stretch-game-test.exe). Argument: "stretched" or "aware", what is expected. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifdef GAME
HRESULT WINAPI DirectDrawCreate(GUID *, void **, void *);
HRESULT (WINAPI *volatile keep_import)(GUID *, void **, void *) = DirectDrawCreate;
#endif

int main(int argc, char **argv)
{
    UINT (WINAPI *system_dpi)(void) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForSystem");
    BOOL (WINAPI *process_aware)(void) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsProcessDPIAware");
    BOOL (WINAPI *set_aware)(void) = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDPIAware");
    int stretched, dpi, before, width;
    HDC dc;

    if (argc != 2 || !system_dpi || !process_aware || !set_aware) return 2;
    stretched = !strcmp(argv[1], "stretched");
    before = process_aware();
    dpi = system_dpi();
    width = GetSystemMetrics(SM_CXSCREEN);
    dc = GetDC(NULL);
    printf("aware %d dpi %d LOGPIXELSX %d screen %d\n", before, dpi, GetDeviceCaps(dc, LOGPIXELSX), width);
    if (before == stretched || (stretched ? dpi != 96 : dpi == 96) || GetDeviceCaps(dc, LOGPIXELSX) != dpi)
    {
        printf("FAIL: expected %s\n", argv[1]);
        return 1;
    }
    ReleaseDC(NULL, dc);
    printf("PASS\n");
    return 0;
}
