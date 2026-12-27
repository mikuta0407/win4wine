/* A carriage return or line feed in one-line DrawText (Wine patch user32-win7-single-line-line-feed).
 *
 * Windows 7 (Japanese, SP1, measured with this probe) neither draws nor
 * measures a carriage return or line feed in text drawn with DT_SINGLELINE:
 * DrawText's DT_CALCRECT width of "A<LF>B" is the width of "AB", and a lone
 * line feed is 0 wide and leaves no pixels, with Segoe UI, Meiryo UI,
 * MS UI Gothic and Tahoma. The ribbon of Windows 7's WordPad and Paint draws
 * the second line of its labels so ("\n" alone); Wine drew the font's glyph
 * for it, a box under "Paste" and after the group names.
 *
 * For each font the probe measures and draws a lone line feed, a lone
 * carriage return and "A<LF>B" against "AB", black on white into a DIB
 * section. Prints PASS or FAIL per check; exit code 0 when all pass. The
 * change is for the Windows 7 session (WIN4WINE_SHELL=win7) only.
 *
 *   text-line-feed-test.exe
 */
#include <windows.h>
#include <stdio.h>

static int failures;

static void check(int ok, const WCHAR *face, const char *what, long got, long expected)
{
    printf("%s %ls: %s (%ld, expected %ld)\n", ok ? "PASS" : "FAIL", face, what, got, expected);
    if (!ok) failures++;
}

static int ink(HDC dc, const WCHAR *text)
{
    RECT all = {0, 0, 200, 60};
    int count = 0;
    FillRect(dc, &all, GetStockObject(WHITE_BRUSH));
    DrawTextW(dc, text, -1, &all, DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < 200; x++)
            if (GetPixel(dc, x, y) != RGB(255, 255, 255)) count++;
    return count;
}

static long width(HDC dc, const WCHAR *text)
{
    RECT rect = {0, 0, 0, 0};
    DrawTextW(dc, text, -1, &rect, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    return rect.right;
}

static void test(const WCHAR *face, int height)
{
    BITMAPINFO info = {0};
    HDC dc = CreateCompatibleDC(NULL);
    void *bits;
    HBITMAP bitmap;
    HFONT font;

    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 200;
    info.bmiHeader.biHeight = -60;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    font = CreateFontW(height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, face);
    SelectObject(dc, bitmap);
    SelectObject(dc, font);
    check(width(dc, L"\n") == 0, face, "width of a line feed", width(dc, L"\n"), 0);
    check(width(dc, L"\r") == 0, face, "width of a carriage return", width(dc, L"\r"), 0);
    check(width(dc, L"A\nB") == width(dc, L"AB"), face, "width of A<LF>B", width(dc, L"A\nB"), width(dc, L"AB"));
    check(ink(dc, L"\n") == 0, face, "pixels of a line feed", ink(dc, L"\n"), 0);
    check(ink(dc, L"\r") == 0, face, "pixels of a carriage return", ink(dc, L"\r"), 0);
    check(ink(dc, L"A\nB") == ink(dc, L"AB"), face, "pixels of A<LF>B", ink(dc, L"A\nB"), ink(dc, L"AB"));
    DeleteDC(dc);
    DeleteObject(bitmap);
    DeleteObject(font);
}

int wmain(void)
{
    test(L"Segoe UI", -12);
    test(L"Meiryo UI", -12);
    test(L"MS UI Gothic", -12);
    test(L"Tahoma", -11);
    return failures ? 1 : 0;
}
