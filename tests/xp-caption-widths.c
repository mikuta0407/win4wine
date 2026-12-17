/* xp-caption-widths: with Luna applied, the reference XP machine gives
 * programs the style's caption bar height as SM_CXSIZE and
 * SPI_GETNONCLIENTMETRICS' iCaptionWidth, and its small caption button
 * width as SM_CXSMSIZE, scaled to the DPI: 25 and 17 at 96 DPI, 31 and 21
 * at 120 DPI. Run it in the XP shell session with Luna. Prints PASS or
 * FAIL, or SKIP elsewhere or without a visual style. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

int main(void)
{
    NONCLIENTMETRICSA metrics;
    char shell[16];
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSX), size = MulDiv(25, dpi, 96), small = MulDiv(17, dpi, 96), ok;

    ReleaseDC(NULL, dc);
    if (!GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0) ||
        GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) || !IsThemeActive())
    {
        printf("SKIP: not the XP shell session with a visual style\n");
        return 0;
    }
    metrics.cbSize = sizeof(metrics) - sizeof(metrics.iPaddedBorderWidth);
    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, metrics.cbSize, &metrics, 0);
    ok = GetSystemMetrics(SM_CXSIZE) == size && GetSystemMetrics(SM_CXSMSIZE) == small && metrics.iCaptionWidth == size;
    printf("%s at %d DPI: SM_CXSIZE %d, SM_CXSMSIZE %d, iCaptionWidth %d (expected %d, %d, %d)\n", ok ? "PASS" : "FAIL",
           dpi, GetSystemMetrics(SM_CXSIZE), GetSystemMetrics(SM_CXSMSIZE), metrics.iCaptionWidth, size, small, size);
    return !ok;
}
