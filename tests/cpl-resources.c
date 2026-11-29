/* Query the applet the same way a classic Control Panel does. */
#include <windows.h>
#include <cpl.h>
#include <shellapi.h>
#include <stdio.h>

typedef LONG (CALLBACK *applet_proc)(HWND, UINT, LPARAM, LPARAM);

static BOOL same_icon(HICON first, HICON second)
{
    /* Render both 32x32 icons against the same two backgrounds. */
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return FALSE;
    BITMAPINFO info = {.bmiHeader = {sizeof(BITMAPINFOHEADER), 64, -32, 1, 32, BI_RGB}};
    DWORD *pixels;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    BOOL match = FALSE;
    if (bitmap)
    {
        HGDIOBJ previous = SelectObject(dc, bitmap);
        match = TRUE;
        for (int fill = 0; fill <= 255 && match; fill += 255)
        {
            memset(pixels, fill, 64 * 32 * sizeof(*pixels));
            match = DrawIconEx(dc, 0, 0, first, 32, 32, 0, NULL, DI_NORMAL) &&
                    DrawIconEx(dc, 32, 0, second, 32, 32, 0, NULL, DI_NORMAL);
            GdiFlush();
            for (int y = 0; y < 32 && match; ++y)
                match = !memcmp(pixels + y * 64, pixels + y * 64 + 32, 32 * sizeof(*pixels));
        }
        SelectObject(dc, previous);
        DeleteObject(bitmap);
    }
    DeleteDC(dc);
    return match;
}

int wmain(int argc, WCHAR **argv)
{
    if (argc != 2) return 1;
    HMODULE module = LoadLibraryW(argv[1]);
    HMODULE sysdm = LoadLibraryExW(L"C:\\win2k\\native\\sysdm.cpl", NULL, LOAD_LIBRARY_AS_DATAFILE);
    HICON originals[3] = {NULL, sysdm ? LoadImageW(sysdm, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE) : NULL};
    ExtractIconExW(L"C:\\win2k\\res\\netshell.dll", 0, &originals[2], NULL, 1);
    applet_proc applet = module ? (applet_proc)GetProcAddress(module, "CPlApplet") : NULL;
    if (!applet || !applet(NULL, CPL_INIT, 0, 0) || applet(NULL, CPL_GETCOUNT, 0, 0) != 3) return 2;
    for (int index = 0; index < 3; ++index)
    {
        CPLINFO static_info = {0};
        applet(NULL, CPL_INQUIRE, index, (LPARAM)&static_info);
        if ((index ? static_info.idIcon != CPL_DYNAMIC_RES : static_info.idIcon <= 0) ||
            static_info.idName <= 0 || static_info.idInfo <= 0) return 3;
        for (int size = 16; !index && size <= 32; size += 16)
        {
            HICON icon = LoadImageW(module, MAKEINTRESOURCEW(static_info.idIcon), IMAGE_ICON, size, size, 0);
            if (!icon) return 4;
            DestroyIcon(icon);
        }
        struct { NEWCPLINFOA info; DWORD guard; } ansi = {.guard = 0x4a335577};
        NEWCPLINFOW unicode = {.dwSize = sizeof(unicode)};
        applet(NULL, CPL_NEWINQUIRE, index, (LPARAM)&ansi.info);
        applet(NULL, CPL_NEWINQUIRE, index, (LPARAM)&unicode);
        if (ansi.guard != 0x4a335577 || ansi.info.dwSize != sizeof(ansi.info) ||
            !ansi.info.szName[0] || !ansi.info.hIcon || !unicode.szName[0] || !unicode.hIcon) return 5;
        if (index && (!originals[index] || !same_icon(ansi.info.hIcon, originals[index]) ||
                       !same_icon(unicode.hIcon, originals[index]))) return 7;
        DestroyIcon(ansi.info.hIcon);
        DestroyIcon(unicode.hIcon);
    }
    applet(NULL, CPL_EXIT, 0, 0);
    puts("Both Control Panel APIs load the original System and Network Connections icons.");
    DestroyIcon(originals[1]);
    DestroyIcon(originals[2]);
    FreeLibrary(sysdm);
    FreeLibrary(module);
    return 0;
}
