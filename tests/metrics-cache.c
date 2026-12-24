/* The heights in NONCLIENTMETRICS and GetSystemMetrics follow the fonts: they
 * are compared with a measurement of the same font, while the fonts are
 * changed at random, and after a font with the wanted name is added. Wine
 * keeps the measured metrics; an old value must never come back.
 * The settings are restored. Usage: metrics-cache [FONT.TTF FAMILY]: a font
 * file whose family name is changed in memory, to get a font that is new. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int failures, checks;

static int measured(const LOGFONTW *lf)
{
    HDC hdc = GetDC(0);
    HFONT font = CreateFontIndirectW(lf);
    HGDIOBJ old = SelectObject(hdc, font);
    TEXTMETRICW tm = {0};

    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, old);
    DeleteObject(font);
    ReleaseDC(0, hdc);
    return tm.tmHeight;
}

static void check(const char *when)
{
    NONCLIENTMETRICSW ncm = {.cbSize = sizeof(ncm)};
    int caption, small, i;

    for (i = 0; i < 2; i++)  /* the second time from the kept metrics */
    {
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
        caption = 2 + measured(&ncm.lfCaptionFont);
        small = 2 + measured(&ncm.lfSmCaptionFont);
        checks++;
        if (ncm.iCaptionHeight < caption || ncm.iSmCaptionHeight < small ||
            (ncm.iCaptionHeight > caption && ncm.iCaptionHeight > 8) ||
            (ncm.iSmCaptionHeight > small && ncm.iSmCaptionHeight > 8) ||
            GetSystemMetrics(SM_CYCAPTION) != ncm.iCaptionHeight + 1)
        {
            failures++;
            printf("FAIL %s: caption %d, font %d, small caption %d, font %d, SM_CYCAPTION %d\n", when,
                   ncm.iCaptionHeight, caption, ncm.iSmCaptionHeight, small, GetSystemMetrics(SM_CYCAPTION));
        }
    }
}

static void set(const WCHAR *face, int height, int small)
{
    NONCLIENTMETRICSW ncm = {.cbSize = sizeof(ncm)};

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    lstrcpynW(ncm.lfCaptionFont.lfFaceName, face, LF_FACESIZE);
    lstrcpynW(ncm.lfSmCaptionFont.lfFaceName, face, LF_FACESIZE);
    ncm.lfCaptionFont.lfHeight = height;
    ncm.lfSmCaptionFont.lfHeight = small;
    ncm.iCaptionHeight = ncm.iSmCaptionHeight = 8;  /* the font decides */
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
}

static void add_font(const WCHAR *file, const WCHAR *family)
{
    WCHAR name[LF_FACESIZE];
    int len = lstrlenW(family), found = 0, before, after;
    HANDLE handle = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, 0);
    DWORD size = GetFileSize(handle, NULL), got = 0, count = 0, i;
    BYTE *data = malloc(size);
    LOGFONTW lf = {0};

    if (handle == INVALID_HANDLE_VALUE || !data || !ReadFile(handle, data, size, &got, NULL) || got != size)
    {
        printf("cannot read the font\n");
        failures++;
        return;
    }
    CloseHandle(handle);
    lstrcpynW(name, family, LF_FACESIZE);
    name[0] = 'Q';
    /* the names are big-endian UTF-16, or one byte for a character */
    for (i = 0; i + 2 * len < size; i++)
    {
        int j;
        for (j = 0; j < len && data[i + 2 * j] == 0 && data[i + 2 * j + 1] == family[j]; j++) {}
        if (j == len) { data[i + 1] = 'Q'; found++; }
        for (j = 0; j < len && data[i + j] == family[j]; j++) {}
        if (j == len) data[i] = 'Q';
    }
    set(name, -40, -30);
    check("before the font is there");
    lstrcpyW(lf.lfFaceName, name);
    lf.lfHeight = -40;
    before = measured(&lf);
    if (!found || !AddFontMemResourceEx(data, size, NULL, &count) || !count)
    {
        printf("FAIL the font was not added (%d names)\n", found);
        failures++;
        return;
    }
    /* Wine keeps some fonts that are no longer used, the stand-in too */
    for (i = 0; i < 60; i++)
    {
        LOGFONTW other = {.lfHeight = -100 - (LONG)i, .lfFaceName = L"Arial"};
        measured(&other);
    }
    check("after the font was added");
    after = measured(&lf);
    printf("the new font's height is %d, its stand-in's was %d%s\n", after, before,
           before == after ? ": choose another font, this one shows nothing" : "");
}

int wmain(int argc, WCHAR **argv)
{
    static const WCHAR *faces[] = {L"Tahoma", L"Arial", L"Courier New", L"MS UI Gothic", L"Marlett"};
    NONCLIENTMETRICSW saved = {.cbSize = sizeof(saved)};
    int i;

    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(saved), &saved, 0);
    srand(1);
    for (i = 0; i < 300; i++)
    {
        set(faces[rand() % 5], -(8 + rand() % 40), -(8 + rand() % 40));
        check("after a change");
    }
    if (argc > 2) add_font(argv[1], argv[2]);
    SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(saved), &saved, 0);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
