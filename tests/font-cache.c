/* Wine keeps fonts and glyphs that are no longer used. Text in many fonts, in
 * random order and from several threads, must look like the first time, and a
 * font that is added or removed must be followed at once.
 * Usage: font-cache [FONT.TTF FAMILY]: a font file whose family name is
 * changed in a copy, to get a font that is new. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define KINDS 90
#define WIDTH 700
#define HEIGHT 70

struct canvas { HDC hdc; HBITMAP bitmap; HGDIOBJ old; DWORD *bits; };

static const WCHAR *faces[] = {L"Tahoma", L"Arial", L"Courier New", L"MS UI Gothic", L"Times New Roman"};
static DWORD first[KINDS];
static LONG failures, checks;

static void open_canvas(struct canvas *c)
{
    BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0}}};

    c->hdc = CreateCompatibleDC(0);
    c->bitmap = CreateDIBSection(c->hdc, &info, DIB_RGB_COLORS, (void **)&c->bits, NULL, 0);
    c->old = SelectObject(c->hdc, c->bitmap);
}

static void close_canvas(struct canvas *c)
{
    SelectObject(c->hdc, c->old);
    DeleteObject(c->bitmap);
    DeleteDC(c->hdc);
}

static const WCHAR mixed[] = L"Quick fox 0123 \x65e5\x672c\x8a9e";
/* fonts are linked by name, so the renamed font has other Japanese characters */
static const WCHAR latin[] = L"Quick fox 0123";

static DWORD draw(struct canvas *c, const LOGFONTW *lf, const WCHAR *text)
{
    HFONT font = CreateFontIndirectW(lf);
    HGDIOBJ old = SelectObject(c->hdc, font);
    DWORD hash = 2166136261u;
    int i;

    PatBlt(c->hdc, 0, 0, WIDTH, HEIGHT, WHITENESS);
    TextOutW(c->hdc, 2, 2, text, lstrlenW(text));
    SelectObject(c->hdc, old);
    DeleteObject(font);
    GdiFlush();
    for (i = 0; i < WIDTH * HEIGHT; i++) hash = (hash ^ (c->bits[i] & 0xffffff)) * 16777619u;
    return hash;
}

static LOGFONTW kind(int i)
{
    LOGFONTW lf = {0};

    lstrcpyW(lf.lfFaceName, faces[i % 5]);
    lf.lfHeight = -(8 + i / 5 * 2);
    lf.lfWeight = i % 3 ? FW_NORMAL : FW_BOLD;
    lf.lfItalic = i % 7 == 3;
    lf.lfQuality = i % 4 == 1 ? NONANTIALIASED_QUALITY : DEFAULT_QUALITY;
    return lf;
}

static DWORD WINAPI draw_many(void *arg)
{
    unsigned int seed = (UINT_PTR)arg;
    struct canvas c;
    int i;

    open_canvas(&c);
    for (i = 0; i < 1200; i++)
    {
        /* now few fonts, now many */
        int n, limit = (i / 200) % 2 ? 12 : KINDS;
        LOGFONTW lf;

        seed = seed * 1103515245 + 12345;
        n = (seed >> 16) % limit;
        lf = kind(n);
        InterlockedIncrement(&checks);
        if (draw(&c, &lf, mixed) != first[n] && InterlockedIncrement(&failures) < 10)
            printf("FAIL font %d looks different from the first time\n", n);
    }
    close_canvas(&c);
    return 0;
}

static void expect(int ok, const char *what)
{
    checks++;
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}

static void new_font(const WCHAR *file, const WCHAR *family)
{
    WCHAR path[MAX_PATH], temp[MAX_PATH];
    LOGFONTW real = {.lfHeight = -30}, renamed = {.lfHeight = -30};
    int len = lstrlenW(family), found = 0, i, j;
    HANDLE handle = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, 0);
    DWORD size = GetFileSize(handle, NULL), got = 0, want, stand_in, count = 0;
    BYTE *data = malloc(size);
    struct canvas c;

    if (handle == INVALID_HANDLE_VALUE || !data || !ReadFile(handle, data, size, &got, NULL) || got != size)
    {
        expect(0, "cannot read the font");
        return;
    }
    CloseHandle(handle);
    lstrcpynW(real.lfFaceName, family, LF_FACESIZE);
    lstrcpynW(renamed.lfFaceName, family, LF_FACESIZE);
    renamed.lfFaceName[0] = 'Q';
    /* the names are big-endian UTF-16, or one byte for a character */
    for (i = 0; i + 2 * len < (int)size; i++)
    {
        for (j = 0; j < len && data[i + 2 * j] == 0 && data[i + 2 * j + 1] == family[j]; j++) {}
        if (j == len) { data[i + 1] = 'Q'; found++; }
        for (j = 0; j < len && data[i + j] == family[j]; j++) {}
        if (j == len) data[i] = 'Q';
    }
    expect(found, "the family name is not in the font");
    GetTempPathW(MAX_PATH, temp);
    GetTempFileNameW(temp, L"fnt", 0, path);
    handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, 0);
    WriteFile(handle, data, size, &got, NULL);
    CloseHandle(handle);

    open_canvas(&c);
    want = draw(&c, &real, latin);
    stand_in = draw(&c, &renamed, latin);
    expect(want != stand_in, "choose another font, this one looks like its stand-in");
    for (i = 0; i < 3; i++)
    {
        expect(AddFontResourceExW(path, FR_PRIVATE, 0) > 0, "the font file was not added");
        expect(draw(&c, &renamed, latin) == want, "the added font is not used");
        expect(RemoveFontResourceExW(path, FR_PRIVATE, 0), "the font file was not removed");
        expect(draw(&c, &renamed, latin) == stand_in, "the removed font is still used");
    }
    expect(AddFontMemResourceEx(data, size, NULL, &count) && count, "the font in memory was not added");
    expect(draw(&c, &renamed, latin) == want, "the font in memory is not used");
    close_canvas(&c);
    DeleteFileW(path);
    free(data);
}

int wmain(int argc, WCHAR **argv)
{
    HANDLE threads[4];
    struct canvas c;
    DWORD all = 0;
    int i;

    open_canvas(&c);
    for (i = 0; i < KINDS; i++)
    {
        LOGFONTW lf = kind(i);
        first[i] = draw(&c, &lf, mixed);
        all = all * 31 + first[i];
    }
    close_canvas(&c);
    for (i = 0; i < 4; i++) threads[i] = CreateThread(NULL, 0, draw_many, (void *)(UINT_PTR)(i + 1), 0, NULL);
    WaitForMultipleObjects(4, threads, TRUE, INFINITE);
    if (argc > 2) new_font(argv[1], argv[2]);
    printf("%ld checks, %ld failures, pictures %08lx\n", checks, failures, all);
    return failures != 0;
}
