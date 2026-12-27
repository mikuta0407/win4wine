/*
 * theme-parts [FILE]: draws every part and state of the usual theme classes once and prints the time (patch
 * uxtheme-msstyles-format-4). FILE gets a checksum of the pictures for each class, to compare two builds of Wine with
 * one theme. Build as the other probes (tests/build.sh): theme-parts-test.exe.
 */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

#define W 120
#define H 60

int main(int argc, char **argv)
{
    static const WCHAR *classes[] =
    {
        L"Window", L"Button", L"ScrollBar", L"Edit", L"ComboBox", L"Menu", L"Toolbar", L"Rebar", L"Tab",
        L"TreeView", L"ListView", L"Header", L"Progress", L"Trackbar", L"Spin", L"Status", L"Tooltip",
        L"TaskBand", L"TaskBar", L"StartPanel", L"ExplorerBar", L"TrayNotify", L"Clock",
    };
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(info.bmiHeader), .biWidth = W, .biHeight = -H, .biPlanes = 1, .biBitCount = 32}};
    FILE *out = argc > 1 ? fopen(argv[1], "w") : NULL;
    HDC dc = CreateCompatibleDC(NULL);
    RECT rect = {3, 3, W - 10, H - 10};
    LARGE_INTEGER start, end, freq;
    LONGLONG sum = 0;
    int part, state;
    unsigned int i, j, hash;
    HTHEME theme;
    DWORD *bits;

    SelectObject(dc, CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0));
    QueryPerformanceFrequency(&freq);
    CreateWindowA("STATIC", "", WS_POPUP, 0, 0, 9, 9, NULL, NULL, NULL, NULL);
    for (i = 0; i < ARRAYSIZE(classes); i++)
    {
        if (!(theme = OpenThemeData(NULL, classes[i]))) continue;
        for (hash = 0, part = 1; part < 50; part++)
        {
            if (!IsThemePartDefined(theme, part, 0)) continue;
            for (state = 1; state < 9; state++)
            {
                PatBlt(dc, 0, 0, W, H, WHITENESS);
                QueryPerformanceCounter(&start);
                DrawThemeBackground(theme, dc, part, state, &rect, NULL);
                GdiFlush();
                QueryPerformanceCounter(&end);
                sum += end.QuadPart - start.QuadPart;
                for (j = 0; j < W * H; j++) hash = hash * 16777619u ^ bits[j];
            }
        }
        if (out) fprintf(out, "%ls %08x\n", classes[i], hash);
        CloseThemeData(theme);
    }
    printf("all parts %.1f ms\n", sum * 1000.0 / freq.QuadPart);
    if (out) fclose(out);
    return 0;
}
