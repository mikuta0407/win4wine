/* stock-fonts-dpi: the Japanese stock fonts of the Windows 2000 and XP
 * shells at 96 and 120 DPI, as on the reference Windows 2000 and XP
 * machines (the same on both): OEM_FIXED_FONT Terminal and
 * SYSTEM_FIXED_FONT FixedSys 18x8 at 96 DPI and 22x10 at 120 (the 120 DPI
 * bitmap fonts), SYSTEM_FONT and DEVICE_DEFAULT_FONT System the same, and
 * DEFAULT_GUI_FONT MS UI Gothic -12 and -15. Run it in those sessions on a
 * Japanese prefix after the font size change and restart. Prints PASS or
 * FAIL for each check, or SKIP elsewhere. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check_font(int stock, const char *name, const char *face, int height, int width, int text_height,
                       int text_width)
{
    HDC dc = GetDC(NULL);
    HFONT font = GetStockObject(stock), old;
    LOGFONTA lf;
    TEXTMETRICA tm;
    char real[LF_FACESIZE];
    int ok;

    GetObjectA(font, sizeof(lf), &lf);
    old = SelectObject(dc, font);
    GetTextMetricsA(dc, &tm);
    GetTextFaceA(dc, sizeof(real), real);
    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    ok = lf.lfHeight == height && lf.lfWidth == width && lf.lfCharSet == SHIFTJIS_CHARSET &&
         !strcmp(lf.lfFaceName, face) && tm.tmHeight == text_height && tm.tmAveCharWidth == text_width;
    printf("%s %s: %ld x %ld %s, drawn %ld x %ld %s (expected %d x %d %s, drawn %d x %d)\n", ok ? "PASS" : "FAIL",
           name, lf.lfHeight, lf.lfWidth, lf.lfFaceName, tm.tmHeight, tm.tmAveCharWidth, real, height, width, face,
           text_height, text_width);
    if (!ok) failures++;
}

int main(void)
{
    char shell[16] = "";
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY), large;

    ReleaseDC(NULL, dc);
    if (!GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0) ||
        (GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) && lstrcmpiA(shell, "win2k")) ||
        GetACP() != 932 || (dpi != 96 && dpi != 120))
    {
        printf("SKIP: not a Japanese Windows 2000 or XP session at 96 or 120 DPI (%d)\n", dpi);
        return 0;
    }
    large = dpi == 120;
    check_font(OEM_FIXED_FONT, "OEM_FIXED_FONT", "Terminal", large ? 22 : 18, large ? 10 : 8, large ? 22 : 18, large ? 10 : 8);
    check_font(SYSTEM_FIXED_FONT, "SYSTEM_FIXED_FONT", "FixedSys", large ? 22 : 18, large ? 10 : 8, large ? 22 : 18, large ? 10 : 8);
    check_font(SYSTEM_FONT, "SYSTEM_FONT", "System", large ? 22 : 18, large ? 10 : 8, large ? 22 : 18, large ? 10 : 8);
    check_font(DEVICE_DEFAULT_FONT, "DEVICE_DEFAULT_FONT", "System", large ? 22 : 18, large ? 10 : 8, large ? 22 : 18, large ? 10 : 8);
    check_font(DEFAULT_GUI_FONT, "DEFAULT_GUI_FONT", "MS UI Gothic", large ? -15 : -12, 0, large ? 15 : 12, large ? 6 : 5);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
