/* caption-button-widths: the caption button widths programs get while a
 * visual style is active, as on the reference machines.
 * XP with Luna: SM_CXSIZE and SPI_GETNONCLIENTMETRICS' iCaptionWidth are the
 * style's caption bar height and SM_CXSMSIZE its small caption button
 * width, scaled to the DPI: 25 and 17 at 96 DPI, 31 and 21 at 120 DPI.
 * Windows 7 with Aero or Windows 7 Basic: SM_CXSIZE and iCaptionWidth are as
 * wide for the caption height as the close button image (28x17: 35 for 21),
 * SM_CXSMSIZE as the small caption height (13x13), iSmCaptionWidth the
 * stored width, whatever widths SPI_SETNONCLIENTMETRICS set (21, 12, 50).
 * Run it in the XP or the Windows 7 shell session with a visual style; the
 * metrics are put back, the caption width as stored. Linked for Windows 7
 * (subsystem 6.1), which gives such programs the padded border apart: an
 * older program setting what it read would add it to the border. Prints
 * PASS or FAIL, or SKIP elsewhere. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void check_win7(const NONCLIENTMETRICSA *set, int stored_small)
{
    NONCLIENTMETRICSA metrics;
    char line[200];
    int width = MulDiv(GetSystemMetrics(SM_CYSIZE), 28, 17), small = GetSystemMetrics(SM_CYSMSIZE);

    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, metrics.cbSize, &metrics, 0);
    snprintf(line, sizeof(line), "after widths %d and %d: SM_CXSIZE %d, SM_CXSMSIZE %d, iCaptionWidth %d, "
             "iSmCaptionWidth %d (expected %d, %d, %d, %d)", set->iCaptionWidth, set->iSmCaptionWidth,
             GetSystemMetrics(SM_CXSIZE), GetSystemMetrics(SM_CXSMSIZE), metrics.iCaptionWidth,
             metrics.iSmCaptionWidth, width, small, width, stored_small);
    check(GetSystemMetrics(SM_CXSIZE) == width && GetSystemMetrics(SM_CXSMSIZE) == small &&
          metrics.iCaptionWidth == width && metrics.iSmCaptionWidth == stored_small, line);
}

/* WindowMetrics' CaptionWidth: pixels, or negative twips */
static int stored_caption_width(int dpi, int fallback)
{
    char value[16];
    DWORD size = sizeof(value);
    int width;

    if (RegGetValueA(HKEY_CURRENT_USER, "Control Panel\\Desktop\\WindowMetrics", "CaptionWidth", RRF_RT_REG_SZ,
                     NULL, value, &size))
        return fallback;
    width = atoi(value);
    return width < 0 ? MulDiv(-width, dpi, 1440) : width ? width : fallback;
}

int main(void)
{
    NONCLIENTMETRICSA original, metrics;
    char shell[16] = "";
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSX), win7;
    static const int widths[][2] = { {21, 17}, {12, 12}, {50, 40} };
    unsigned int i;

    ReleaseDC(NULL, dc);
    GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell));
    win7 = !lstrcmpiA(shell, "win7");
    if (!GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0) || (shell[0] && !win7) || !IsThemeActive())
    {
        printf("SKIP: not the XP or Windows 7 shell session with a visual style\n");
        return 0;
    }
    original.cbSize = sizeof(original);
    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, original.cbSize, &original, 0);
    if (!win7)
    {
        int size = MulDiv(25, dpi, 96), small = MulDiv(17, dpi, 96);
        char line[160];

        snprintf(line, sizeof(line), "XP at %d DPI: SM_CXSIZE %d, SM_CXSMSIZE %d, iCaptionWidth %d (expected %d, %d, %d)",
                 dpi, GetSystemMetrics(SM_CXSIZE), GetSystemMetrics(SM_CXSMSIZE), original.iCaptionWidth, size, small,
                 size);
        check(GetSystemMetrics(SM_CXSIZE) == size && GetSystemMetrics(SM_CXSMSIZE) == small &&
              original.iCaptionWidth == size, line);
    }
    else
    {
        check_win7(&original, original.iSmCaptionWidth);
        for (i = 0; i < sizeof(widths) / sizeof(widths[0]); i++)
        {
            metrics = original;
            metrics.iCaptionWidth = widths[i][0];
            metrics.iSmCaptionWidth = widths[i][1];
            SystemParametersInfoA(SPI_SETNONCLIENTMETRICS, metrics.cbSize, &metrics, 0);
            check_win7(&metrics, widths[i][1]);
        }
        /* Windows 7 reads the stored caption width back as its own */
        original.iCaptionWidth = stored_caption_width(dpi, original.iCaptionWidth);
        SystemParametersInfoA(SPI_SETNONCLIENTMETRICS, original.cbSize, &original, 0);
    }
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
