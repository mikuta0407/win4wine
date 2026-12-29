/* control-chars.c: what TextOut draws, and how wide it is, for a string with CR, LF or TAB.
 *
 * i686-w64-mingw32-gcc -O1 -s -o control-chars.exe tests/control-chars.c -lgdi32
 * control-chars.exe [OUTPUT]
 */
#include <windows.h>
#include <stdio.h>

static FILE *out;
static HDC dc;
static DWORD *bits;

/* the columns with ink, as FIRST-LAST of each run */
static void ink(const char *what)
{
    int x, y, start = -1;
    GdiFlush();
    fprintf(out, "  %s ink", what);
    for (x = 0; x <= 300; x++)
    {
        BOOL set = FALSE;
        for (y = 0; x < 300 && y < 60; y++) if (bits[y * 300 + x] & 0xffffff) set = TRUE;
        if (set && start < 0) start = x;
        if (!set && start >= 0) { fprintf(out, " %d-%d", start, x - 1); start = -1; }
    }
    fprintf(out, "\n");
    memset(bits, 0, 300 * 60 * 4);
}

static void test(const char *face, const char *name, const WCHAR *text)
{
    int len = lstrlenW(text), dx[16], sum[16], i, fit;
    char ansi[16];
    WORD glyphs[16];
    SIZE size, size_a;

    lstrcpynA(ansi, "", 1);
    WideCharToMultiByte(CP_ACP, 0, text, -1, ansi, sizeof(ansi), NULL, NULL);
    GetTextExtentPoint32W(dc, text, len, &size);
    GetTextExtentPoint32A(dc, ansi, len, &size_a);
    GetTextExtentExPointW(dc, text, len, 1000, &fit, sum, &size);
    GetGlyphIndicesW(dc, text, len, glyphs, GGI_MARK_NONEXISTING_GLYPHS);
    fprintf(out, "%s %s: width %ld ansi %ld, sums", face, name, size.cx, size_a.cx);
    for (i = 0; i < len; i++) fprintf(out, " %d", sum[i]);
    fprintf(out, ", no glyph");
    for (i = 0; i < len; i++) if (glyphs[i] == 0xffff) fprintf(out, " %d", i);
    fprintf(out, "\n");
    for (i = 0; i < 16; i++) dx[i] = 40;
    TextOutW(dc, 10, 5, text, len);
    ink("TextOutW");
    TextOutA(dc, 10, 5, ansi, len);
    ink("TextOutA");
    ExtTextOutW(dc, 10, 5, 0, NULL, text, len, dx);
    ink("dx 40");
}

int main(int argc, char **argv)
{
    static const char *const faces[] = {"Tahoma", "Segoe UI", "MS Gothic", "MS UI Gothic", "Arial", "Terminal"};
    static const struct { const char *name; const WCHAR *text; } texts[] =
    {
        {"CR", L"\r"}, {"LF", L"\n"}, {"TAB", L"\t"}, {"x CR x", L"x\rx"}, {"x LF x", L"x\nx"}, {"x CRLF x", L"x\r\nx"},
        {"x TAB x", L"x\tx"}, {"x 01 x", L"x\1x"}, {"x x", L"xx"},
    };
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), 300, -60, 1, 32}};
    int i, k;

    out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) return 1;
    dc = CreateCompatibleDC(NULL);
    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0));
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    for (i = 0; i < 6; i++)
    {
        SelectObject(dc, CreateFontA(-24, 0, 0, 0, 0, 0, 0, 0, i == 2 || i == 3 ? SHIFTJIS_CHARSET : DEFAULT_CHARSET, 0, 0,
                                     NONANTIALIASED_QUALITY, 0, faces[i]));
        for (k = 0; k < (int)(sizeof(texts) / sizeof(*texts)); k++) test(faces[i], texts[k].name, texts[k].text);
    }
    fclose(out);
    return 0;
}
