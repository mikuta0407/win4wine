/* Which pixels of a picture a static control leaves out (Wine patch comctl32-external-xp-static-face-colour).
 *
 * The version 6 control does not draw the pixels in the 3D face colour, wherever
 * they are, unless the bitmap has an alpha channel; the version 5 control draws
 * them all. The expected results are those of the reference Windows XP SP3.
 *
 *   i686-w64-mingw32-gcc -std=c11 -Wall -Wextra -Werror -O2 -o static-face-colour.exe static-face-colour.c -lgdi32
 *   static-face-colour.exe [OUT]      prints each result, then PASS or FAILED
 *
 * In Wine, run it with WIN4WINE_EXTERNAL_SHELL=1. It uses public APIs only, so
 * it also runs on a real Windows. */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define SIZE 24
#ifdef _WIN64
#define ARCHITECTURE "amd64"
#else
#define ARCHITECTURE "X86"
#endif
#define GREEN RGB(0, 200, 0)
#define RED   RGB(255, 0, 0)

static HBRUSH green;

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_CTLCOLORSTATIC) return (LRESULT)green;
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}

/* Red, with a border of 4 pixels and a square at (16,16) in the given colours. */
static HBITMAP make_bitmap(COLORREF border, COLORREF square, BOOL alpha)
{
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(info.bmiHeader), .biWidth = SIZE, .biHeight = -SIZE,
                                     .biPlanes = 1, .biBitCount = 32}};
    DWORD *bits;
    HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);

    if (!bitmap) return NULL;
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++)
        {
            COLORREF c = x < 4 || y < 4 ? border : x >= 16 && x < 20 && y >= 16 && y < 20 ? square : RED;
            bits[y * SIZE + x] = (alpha ? 0xff000000 : 0) | GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c);
        }
    return bitmap;
}

/* The version 6 controls, for a program without a manifest. */
static HANDLE common_controls_6(void)
{
    static const char manifest[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\"><dependency><dependentAssembly>"
        "<assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" version=\"6.0.0.0\""
        " processorArchitecture=\"" ARCHITECTURE "\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    char dir[MAX_PATH], path[MAX_PATH];
    ACTCTXA ctx = {.cbSize = sizeof(ctx), .lpSource = path};
    HANDLE file, context;
    DWORD written;

    GetTempPathA(sizeof(dir), dir);
    GetTempFileNameA(dir, "sfc", 0, path);
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);
    context = CreateActCtxA(&ctx);
    DeleteFileA(path);
    return context;
}

int main(int argc, char **argv)
{
    COLORREF face = GetSysColor(COLOR_3DFACE);
    const struct { const char *name; COLORREF border; BOOL alpha; BOOL left_out; } tests[] =
    {
        {"face colour", face, FALSE, TRUE},
        {"one step from the face colour", face ^ 1, FALSE, FALSE},
        {"magenta", RGB(255, 0, 255), FALSE, FALSE},
        {"face colour with an alpha channel", face, TRUE, FALSE},
    };
    static const DWORD styles[] = {0, SS_CENTERIMAGE};
    WNDCLASSA wc = {.lpfnWndProc = parent_proc, .lpszClassName = "static-face-colour"};
    FILE *out = argc > 1 ? fopen(argv[1], "w") : stdout;
    HANDLE context = common_controls_6();
    int failed = 0;

    if (!out) return 2;
    green = CreateSolidBrush(GREEN);
    wc.hbrBackground = green;
    RegisterClassA(&wc);
    if (context == INVALID_HANDLE_VALUE)
    {
        fprintf(out, "no version 6 controls: error %lu\nFAILED\n", GetLastError());
        return 1;
    }
    for (int version = 5; version <= 6; version++)
        for (unsigned int s = 0; s < ARRAYSIZE(styles); s++)
            for (unsigned int i = 0; i < ARRAYSIZE(tests); i++)
            {
                HWND parent = CreateWindowExA(WS_EX_TOPMOST, wc.lpszClassName, "", WS_POPUP | WS_VISIBLE,
                                              40, 40, 80, 80, NULL, NULL, NULL, NULL);
                HBITMAP bitmap = make_bitmap(tests[i].border, face, tests[i].alpha);
                int origin = styles[s] ? 18 : 10;
                COLORREF border, square, red, want_border, want_square;
                BOOL left_out = version == 6 && !tests[i].alpha, ok;
                ULONG_PTR cookie = 0;
                HWND control;
                DWORD end;
                HDC hdc;
                MSG msg;

                if (version == 6)
                {
                    ActivateActCtx(context, &cookie);
                    LoadLibraryA("comctl32.dll"); /* registers the class */
                }
                control = CreateWindowExA(0, "Static", "", WS_CHILD | WS_VISIBLE | SS_BITMAP | styles[s],
                                          10, 10, 40, 40, parent, NULL, NULL, NULL);
                if (version == 6) DeactivateActCtx(0, cookie);
                if (!control) fprintf(out, "no control: error %lu\n", GetLastError());
                SendMessageA(control, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)bitmap);
                for (end = GetTickCount() + 60; (int)(end - GetTickCount()) > 0; Sleep(5))
                    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
                UpdateWindow(control);
                hdc = GetDC(parent);
                border = GetPixel(hdc, origin + 1, origin + 1);
                square = GetPixel(hdc, origin + 17, origin + 17);
                red = GetPixel(hdc, origin + 6, origin + 6);
                ReleaseDC(parent, hdc);
                DestroyWindow(parent);
                DeleteObject(bitmap);

                want_border = version == 6 && tests[i].left_out ? GREEN : tests[i].border;
                want_square = left_out ? GREEN : face;
                ok = border == want_border && square == want_square && red == RED;
                failed += !ok;
                fprintf(out, "%s: version %d, %s%s: border %06lx (%06lx), square %06lx (%06lx), red %06lx\n",
                        ok ? "ok" : "WRONG", version, tests[i].name, styles[s] ? ", centred" : "",
                        border, want_border, square, want_square, red);
            }
    fprintf(out, "%s\n", failed ? "FAILED" : "PASS");
    fclose(out);
    return failed != 0;
}
