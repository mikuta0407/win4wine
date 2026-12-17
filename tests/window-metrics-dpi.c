/* XP keeps the WindowMetrics fonts in pixels of the DPI they were set at
 * (AppliedDPI) and gives them through SPI as they are: on the reference XP at
 * 120 DPI the caption font is -16 both stored and from SPI_GETNONCLIENTMETRICS,
 * and -13 at 96 DPI. Run in the XP shell session after a DPI change and logon. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    static const char *names[] = {"CaptionFont", "SmCaptionFont", "MenuFont", "StatusFont", "MessageFont", "IconFont"};
    NONCLIENTMETRICSW m;
    LOGFONTW icon, *spi[6];
    HDC dc = GetDC(NULL);
    int dpi = GetDeviceCaps(dc, LOGPIXELSY), failures = 0;
    DWORD applied = 0, size = sizeof(applied), type;
    char text[16];
    unsigned int i;
    HKEY key;

    m.cbSize = FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, m.cbSize, &m, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(icon), &icon, 0);
    spi[0] = &m.lfCaptionFont; spi[1] = &m.lfSmCaptionFont; spi[2] = &m.lfMenuFont;
    spi[3] = &m.lfStatusFont; spi[4] = &m.lfMessageFont; spi[5] = &icon;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Control Panel\\Desktop\\WindowMetrics", 0, KEY_READ, &key))
    {
        printf("FAIL no WindowMetrics\n");
        return 1;
    }
    for (i = 0; i < 6; i++)
    {
        LOGFONTW stored;
        size = sizeof(stored);
        if (RegQueryValueExA(key, names[i], NULL, &type, (BYTE *)&stored, &size)) continue;
        printf("%s stored %ld spi %ld\n", names[i], stored.lfHeight, spi[i]->lfHeight);
        if (stored.lfHeight != spi[i]->lfHeight) { printf("FAIL %s\n", names[i]); failures++; }
    }
    size = sizeof(text) - 1;
    memset(text, 0, sizeof(text));
    if (!RegQueryValueExA(key, "AppliedDPI", NULL, &type, (BYTE *)text, &size))
    {
        applied = type == REG_DWORD ? *(DWORD *)text : (DWORD)atoi(text);
        printf("AppliedDPI %lu dpi %d\n", applied, dpi);
        if ((int)applied != dpi) { printf("FAIL AppliedDPI\n"); failures++; }
    }
    printf(failures ? "window-metrics-dpi: %d failures\n" : "window-metrics-dpi: ok\n", failures);
    return failures != 0;
}
