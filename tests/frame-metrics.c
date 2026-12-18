/* frame-metrics: the sizing frame's metrics a program reads, built twice:
 * frame-metrics4-test.exe linked for Windows NT 4.0 (subsystem 4.0) and
 * frame-metrics6-test.exe for Windows 7 (subsystem 6.1).
 * Windows 7 SP1 at 96 DPI gives a program made for Windows Vista and later
 * the padded border apart, in GetSystemMetrics as in NONCLIENTMETRICS: with
 * Windows 7 Basic SM_CXFRAME and SM_CYFRAME 4, SM_CXPADDEDBORDER 4, a border
 * of 1 and a padded border of 4; an older program 8, 0 and a border of 5.
 * The windows' frames stay 8 pixels for both (AdjustWindowRectEx). With
 * Windows Classic both get 4, 0 and a border of 1, and the frames 4.
 * Other shells: SM_CXPADDEDBORDER 0 and SM_CXFRAME the border and 3.
 * Run it in any shell session at 96 DPI with the default metrics. Prints
 * PASS or FAIL, or SKIP at other DPI or metrics. */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

#ifndef SM_CXPADDEDBORDER
#define SM_CXPADDEDBORDER 92
#endif

static int failures;

static void check(const char *what, int got, int expected)
{
    if (got != expected)
    {
        printf("FAIL %s: %d, expected %d\n", what, got, expected);
        failures++;
    }
}

int main(void)
{
    NONCLIENTMETRICSA ncm;
    RECT rect = {0, 0, 100, 100};
    char shell[16] = "";
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSX), modern = HIWORD(GetProcessVersion(0)) >= 6;
    int frame, padded, border;

    ReleaseDC(NULL, dc);
    /* The XP shell's session may leave the variable unset */
    if (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) - 1 >= sizeof(shell) - 1)
        lstrcpyA(shell, "xp");
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0);

    if (dpi != 96)
    {
        printf("SKIP: not 96 DPI\n");
        return 0;
    }
    if (!lstrcmpiA(shell, "win7"))
    {
        if (IsThemeActive() && GetSystemMetrics(SM_CYCAPTION) == 22)
        {
            frame = modern ? 4 : 8;
            padded = modern ? 4 : 0;
            border = modern ? 1 : 5;
            check("frame of the window", -rect.left, 8);
        }
        else if (!IsThemeActive() && GetSystemMetrics(SM_CYCAPTION) == 19)
        {
            frame = 4, padded = 0, border = 1;
            check("frame of the window", -rect.left, 4);
        }
        else
        {
            printf("SKIP: not Windows 7 Basic or Windows Classic with the default metrics\n");
            return 0;
        }
        check("NONCLIENTMETRICS iBorderWidth", ncm.iBorderWidth, border);
        check("NONCLIENTMETRICS iPaddedBorderWidth", ncm.iPaddedBorderWidth, padded);
    }
    else
    {
        frame = ncm.iBorderWidth + 3;
        padded = 0;
    }
    check("SM_CXFRAME", GetSystemMetrics(SM_CXFRAME), frame);
    check("SM_CYFRAME", GetSystemMetrics(SM_CYFRAME), frame);
    check("SM_CXPADDEDBORDER", GetSystemMetrics(SM_CXPADDEDBORDER), padded);
    printf(failures ? "FAIL\n" : "PASS\n");
    return failures ? 1 : 0;
}
