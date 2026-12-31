/* The atlas picture of the visual style's "DWMWindow" class, through
 * uxtheme's GetThemeStream. Prints its size and dimensions only; no pixel
 * leaves the machine. */
#include <stdio.h>
#include <windows.h>
#include <uxtheme.h>
#include <vssym32.h>

int main(void)
{
    HWND window = CreateWindowW(L"STATIC", L"probe", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    HTHEME theme = OpenThemeData(window, L"DWMWindow");
    WCHAR file[MAX_PATH], color[64], size[64];
    HMODULE module;
    void *data;
    DWORD len;
    int part;
    HRESULT hr;

    if (!theme || FAILED(GetCurrentThemeName(file, MAX_PATH, color, 64, size, 64))) return 1;
    module = LoadLibraryExW(file, NULL, LOAD_LIBRARY_AS_DATAFILE);
    for (part = 0; part < 72; part++)
    {
        data = NULL; len = 0;
        hr = GetThemeStream(theme, part, 0, 213 /* TMT_DISKSTREAM */, &data, &len, module);
        if (FAILED(hr)) continue;
        printf("part %d: %lu bytes", part, len);
        if (len > 24 && !memcmp(data, "\x89PNG", 4))
        {
            const BYTE *p = data;
            printf(", PNG %ux%u", (p[16] << 24) | (p[17] << 16) | (p[18] << 8) | p[19],
                   (p[20] << 24) | (p[21] << 16) | (p[22] << 8) | p[23]);
        }
        printf("\n");
    }
    printf("colour %ls size %ls\n", color, size);
    return 0;
}
