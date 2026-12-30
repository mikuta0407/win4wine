/* RichEdit's lines: line spacing (\sl) and where Japanese text wraps.
 *
 *   i686-w64-mingw32-gcc -municode -mwindows richedit-lines.c -o richedit-lines.exe -lgdi32
 *
 * Prints PASS or FAIL for each check, to richedit-lines.txt too. What is
 * expected was measured on Windows XP SP3 (Japanese, riched20.dll). */
#include <windows.h>
#include <richedit.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *report;
static HWND edit;
static const char *stream;

static void out(const char *text)
{
    printf("%s\n", text);
    if (report) { fprintf(report, "%s\n", text); fflush(report); }
}

static DWORD CALLBACK read_rtf(DWORD_PTR cookie, BYTE *buffer, LONG count, LONG *done)
{
    *done = min(count, (LONG)strlen(stream));
    memcpy(buffer, stream, *done);
    stream += *done;
    return 0;
}

static void load(const char *rtf, int width)
{
    EDITSTREAM es = {0, 0, read_rtf};
    MSG msg;

    SetWindowPos(edit, 0, 0, 0, width, 300, SWP_NOZORDER);
    stream = rtf;
    SendMessageW(edit, EM_STREAMIN, SF_RTF, (LPARAM)&es);
    UpdateWindow(edit);
    while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
}

static int failures;

static void check(BOOL ok, const char *text)
{
    char line[700];

    if (!ok) failures++;
    sprintf(line, "%s: %s", ok ? "PASS" : "FAIL", text);
    out(line);
}

/* the rows of the client area that have something else than white */
static void ink(char *text)
{
    HDC hdc = GetDC(edit);
    int x, y, from = -1;

    for (y = 0; y <= 120; y++)
    {
        BOOL any = FALSE;
        for (x = 0; y < 120 && x < 300 && !any; x++) any = GetPixel(hdc, x, y) != RGB(255, 255, 255);
        if (any && from < 0) from = y;
        if (!any && from >= 0)
        {
            sprintf(text + strlen(text), " %d-%d", from, y - 1);
            from = -1;
        }
    }
    ReleaseDC(edit, hdc);
}

/* Loads three lines with the line spacing SL. Returns the height of the first;
 * *TOP is the first row of its letter. */
static int spacing(const char *sl, int *top)
{
    char rtf[300], text[400] = "";
    POINTL first, second;

    sprintf(rtf, "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fswiss Arial;}}\\pard%s\\f0\\fs18 H\\line H\\line H\\par}", sl);
    load(rtf, 300);
    SendMessageW(edit, EM_POSFROMCHAR, (WPARAM)&first, 0);
    SendMessageW(edit, EM_POSFROMCHAR, (WPARAM)&second, 2);
    ink(text);
    *top = atoi(text);
    return second.y - first.y;
}

static void check_spacing(const char *sl, int height, int shift)
{
    int natural, natural_top, top, got, dpi;
    char text[200];
    HDC hdc = GetDC(0);

    dpi = GetDeviceCaps(hdc, LOGPIXELSY);
    ReleaseDC(0, hdc);
    natural = spacing("", &natural_top);
    if (height == 1 || height == 2) height *= natural;      /* lines */
    else height = MulDiv(height, dpi, 1440);                /* twips */
    if (shift) shift = height - natural;                    /* the space is above the text */
    got = spacing(sl, &top);
    sprintf(text, "%s: lines of %d pixels (expected %d), text at %d (expected %d)", sl, got, height,
            top, max(natural_top + shift, 0));
    check(got == height && top == max(natural_top + shift, 0), text);
}

/* EXPECTED: where the lines start at the widths 44, 56, 68, 80 and 92, at 96 DPI */
static void wrap(const char *name, const char *hex, const char *const expected[5])
{
    char rtf[600], text[400], starts[200];
    int i, line, count;

    sprintf(rtf, "{\\rtf1\\ansi\\ansicpg932\\deff0{\\fonttbl{\\f0\\fmodern\\fcharset128 MS Gothic;}}\\pard\\f0\\fs18 %s\\par}", hex);
    for (i = 0; i < 5; i++)
    {
        load(rtf, 44 + 12 * i);
        count = SendMessageW(edit, EM_GETLINECOUNT, 0, 0);
        starts[0] = 0;
        for (line = 0; line < count; line++)
            sprintf(starts + strlen(starts), line ? " %d" : "%d", (int)SendMessageW(edit, EM_LINEINDEX, line, 0));
        sprintf(text, "%s, width %d: lines start at %s (expected %s)", name, 44 + 12 * i, starts, expected[i]);
        check(!strcmp(starts, expected[i]), text);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *cmdline, int show)
{
    static const char *const kana[5] = {"0 3 6 9", "0 4 8", "0 5", "0 6", "0 7"};
    static const char *const space[5] = {"0 4 7", "0 5", "0 6", "0 7", "0 8"};
    static const char *const marks[5] = {"0 2 5 7 9 12", "0 2 6 9", "0 5 9", "0 6 12", "0 7"};
    static const char *const mixed[5] = {"0 5 10 13", "0 6 10", "0 6 13", "0 10", "0 10"};
    HWND window;

    report = fopen("richedit-lines.txt", "w");
    LoadLibraryA("riched20.dll");
    window = CreateWindowW(L"STATIC", L"RichEdit lines", WS_POPUP | WS_VISIBLE, 60, 60, 400, 320, 0, 0, instance, 0);
    edit = CreateWindowW(L"RichEdit20W", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY, 0, 0, 300, 300,
                         window, 0, instance, 0);
    HideCaret(edit);
    check_spacing("\\sl400", 400, 1);
    check_spacing("\\sl100", 1, 0);
    check_spacing("\\sl-400", 400, 1);
    check_spacing("\\sl-160", 160, 1);
    check_spacing("\\sl480\\slmult1", 2, 0);
    /* あいうえおかきくけこ */
    wrap("kana", "\\'82\\'a0\\'82\\'a2\\'82\\'a4\\'82\\'a6\\'82\\'a8\\'82\\'a9\\'82\\'ab\\'82\\'ad\\'82\\'af\\'82\\'b1", kana);
    /* あい うえおかきく: a space before a long word */
    wrap("space", "\\'82\\'a0\\'82\\'a2 \\'82\\'a4\\'82\\'a6\\'82\\'a8\\'82\\'a9\\'82\\'ab\\'82\\'ad", space);
    /* あいう、。えお「かき」くけ */
    wrap("marks", "\\'82\\'a0\\'82\\'a2\\'82\\'a4\\'81\\'41\\'81\\'42\\'82\\'a6\\'82\\'a8\\'81\\'75\\'82\\'a9\\'82\\'ab\\'81\\'76\\'82\\'ad\\'82\\'af", marks);
    /* あabcdいefghうー */
    wrap("mixed", "\\'82\\'a0abcd\\'82\\'a2efgh\\'82\\'a4\\'81\\'5b\\'82\\'c1\\'82\\'a6", mixed);
    if (report) fclose(report);
    return failures != 0;
}
