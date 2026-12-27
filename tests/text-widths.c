/* Compare text advances of Japanese UI faces with public GDI metrics.
 * Usage: text-widths [COM1|FILE]. Prints selected face, extents and widths. */
#include <windows.h>
#include <string.h>
#include "probe-output.h"

int wmain(int argc, WCHAR **argv)
{
    static const WCHAR *faces[] = {L"MS UI Gothic", L"MS Gothic", L"MS PGothic", L"\xff2d\xff33 \xff30\x30b4\x30b7\x30c3\x30af"};
    static const WCHAR *texts[] = {L"\x30de\x30a4 \x30b3\x30f3\x30d4\x30e5\x30fc\x30bf", L"Internet Explorer",
                                   L"\x30b9\x30bf\x30fc\x30c8", L"\x30ed\x30b0\x30aa\x30d5"};
    static const int heights[] = {-12, -13, -16};
    WCHAR line[1024], face[LF_FACESIZE];
    HDC dc = CreateCompatibleDC(NULL);
    ICONMETRICSW icon = {.cbSize = sizeof(icon)};

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    SystemParametersInfoW(SPI_GETICONMETRICS, sizeof(icon), &icon, 0);
    swprintf(line, ARRAYSIZE(line), L"TEXTWIDTHS iconfont=%ls height=%ld weight=%ld spacing=%d,%d wrap=%d\r\n",
             icon.lfFont.lfFaceName, icon.lfFont.lfHeight, icon.lfFont.lfWeight,
             icon.iHorzSpacing, icon.iVertSpacing, icon.iTitleWrap);
    emit_wide(line);
    for (unsigned f = 0; f < ARRAYSIZE(faces); f++)
        for (unsigned h = 0; h < ARRAYSIZE(heights); h++)
        {
            HFONT font = CreateFontW(heights[h], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                                     DEFAULT_PITCH, faces[f]);
            HGDIOBJ old = SelectObject(dc, font);
            TEXTMETRICW tm;
            GetTextFaceW(dc, ARRAYSIZE(face), face);
            GetTextMetricsW(dc, &tm);
            swprintf(line, ARRAYSIZE(line), L"face request=%ls height=%d selected=%ls ascent=%ld descent=%ld avg=%ld max=%ld\r\n",
                     faces[f], heights[h], face, tm.tmAscent, tm.tmDescent, tm.tmAveCharWidth, tm.tmMaxCharWidth);
            emit_wide(line);
            for (unsigned t = 0; t < ARRAYSIZE(texts); t++)
            {
                SIZE size;
                int widths[64], n = (int)wcslen(texts[t]), pos = swprintf(line, ARRAYSIZE(line), L"  text=%ls", texts[t]);
                GetTextExtentPoint32W(dc, texts[t], n, &size);
                pos += swprintf(line + pos, ARRAYSIZE(line) - pos, L" extent=%ld widths=", size.cx);
                for (int i = 0; i < n; i++)
                {
                    GetCharWidth32W(dc, texts[t][i], texts[t][i], &widths[i]);
                    pos += swprintf(line + pos, ARRAYSIZE(line) - pos, L"%d,", widths[i]);
                }
                swprintf(line + pos, ARRAYSIZE(line) - pos, L"\r\n");
                emit_wide(line);
            }
            SelectObject(dc, old);
            DeleteObject(font);
        }
    emit_wide(L"TEXTWIDTHS complete\r\n");
    return 0;
}
