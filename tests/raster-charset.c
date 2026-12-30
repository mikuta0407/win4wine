/* raster-charset.c: which raster font CreateFont gives for each size and character set of "Terminal".
 *
 * i686-w64-mingw32-gcc -O1 -s -o raster-charset.exe tests/raster-charset.c -lgdi32
 * raster-charset.exe [OUTPUT [FONT-FILE]]   (a font to add first: app932.fon, which Windows loads itself)
 */
#include <windows.h>
#include <stdio.h>

static FILE *out;
static HDC dc;

static void show(const char *what, int width, int height, int charset, const char *face)
{
    HFONT font = CreateFontA(height, width, 0, 0, 0, 0, 0, 0, charset, 0, 0, 0, FIXED_PITCH | FF_DONTCARE, face);
    HFONT old = SelectObject(dc, font);
    TEXTMETRICA tm;
    CHARSETINFO cs;
    char name[64];

    memset(&cs, 0, sizeof(cs));
    GetTextMetricsA(dc, &tm);
    GetTextFaceA(dc, sizeof(name), name);
    fprintf(out, "%s %dx%d charset %d: %s %ldx%ld charset %d, GetTextCharset %d\n", what, width, height, charset,
            name, tm.tmAveCharWidth, tm.tmHeight, tm.tmCharSet, GetTextCharset(dc));
    DeleteObject(SelectObject(dc, old));
}

static int CALLBACK each(const LOGFONTA *lf, const TEXTMETRICA *tm, DWORD type, LPARAM param)
{
    static int seen[64][3], count;
    int i;
    if (type & TRUETYPE_FONTTYPE) return 1;
    for (i = 0; i < count; i++)
        if (seen[i][0] == lf->lfWidth && seen[i][1] == lf->lfHeight && seen[i][2] == lf->lfCharSet) return 1;
    if (count == 64) return 0;
    seen[count][0] = lf->lfWidth;
    seen[count][1] = lf->lfHeight;
    seen[count++][2] = lf->lfCharSet;
    show("listed", lf->lfWidth, lf->lfHeight, lf->lfCharSet, "Terminal");
    return 1;
}

int main(int argc, char **argv)
{
    static const int charsets[] = {OEM_CHARSET, SHIFTJIS_CHARSET, DEFAULT_CHARSET, ANSI_CHARSET};
    LOGFONTA lf;
    TEXTMETRICA tm;
    int i, h;

    out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) return 1;
    if (argc > 2 && !AddFontResourceExA(argv[2], FR_PRIVATE, NULL)) return 2;
    dc = CreateCompatibleDC(NULL);
    memset(&lf, 0, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    strcpy(lf.lfFaceName, "Terminal");
    EnumFontFamiliesExA(dc, &lf, (FONTENUMPROCA)each, 0, 0);
    for (i = 0; i < 4; i++) for (h = 6; h <= 28; h += 2) show("height", 0, h, charsets[i], "Terminal");
    for (h = 8; h <= 24; h += 4) show("no name", 0, h, OEM_CHARSET, "");
    show("raster", 0, 12, OEM_CHARSET, "MS Gothic");
    show("raster", 0, 12, OEM_CHARSET, "Tahoma");
    SelectObject(dc, GetStockObject(OEM_FIXED_FONT));
    GetTextMetricsA(dc, &tm);
    fprintf(out, "OEM_FIXED_FONT: %ldx%ld charset %d\n", tm.tmAveCharWidth, tm.tmHeight, tm.tmCharSet);
    fclose(out);
    return 0;
}
