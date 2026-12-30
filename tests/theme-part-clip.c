/* Theme parts drawn at once and through a clip region in pieces must give the
 * same pixels: uxtheme leaves out what the clip hides. Prints a hash for each
 * class and target, to compare builds of Wine, and FAIL for a difference.
 * Usage: theme-part-clip [FILE] */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>
#include <string.h>

#define W 90
#define H 60

static HWND hwnd;
static BITMAPINFO info = {{sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0, 0, 0, 0}}};
static DWORD pattern[W * H];

/* target 0: a DIB section, 1: a bitmap of the screen's format, 2: a window */
static void draw(HTHEME theme, int part, int state, const RECT *rect, int target, int pieces, DWORD *pixels)
{
    HDC screen = GetDC(target == 2 ? hwnd : NULL), dc = screen;
    HBITMAP bitmap = NULL, old = NULL;
    DWORD *bits;
    int i;

    if (target != 2)
    {
        dc = CreateCompatibleDC(screen);
        if (target) bitmap = CreateCompatibleBitmap(screen, W, H);
        else bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
        old = SelectObject(dc, bitmap);
    }
    SetDIBitsToDevice(dc, 0, 0, W, H, 0, 0, 0, H, pattern, &info, DIB_RGB_COLORS);
    for (i = 0; i < pieces; i++)
    {
        /* four pieces of different sizes that meet inside the part */
        HRGN clip = CreateRectRgn(i & 1 ? 23 : 0, i & 2 ? 17 : 0, i & 1 ? W : 23, i & 2 ? H : 17);
        if (pieces > 1) SelectClipRgn(dc, clip);
        DrawThemeBackground(theme, dc, part, state, rect, NULL);
        SelectClipRgn(dc, NULL);
        DeleteObject(clip);
    }
    GdiFlush();
    if (target == 0) memcpy(pixels, bits, sizeof(pattern));
    else
    {
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP copy = CreateDIBSection(mem, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
        HGDIOBJ prev = SelectObject(mem, copy);
        BitBlt(mem, 0, 0, W, H, dc, 0, 0, SRCCOPY);
        GdiFlush();
        memcpy(pixels, bits, sizeof(pattern));
        SelectObject(mem, prev);
        DeleteObject(copy);
        DeleteDC(mem);
    }
    if (target != 2)
    {
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
    }
    ReleaseDC(target == 2 ? hwnd : NULL, screen);
}

int main(int argc, char **argv)
{
    static const WCHAR *const classes[] = {L"Button", L"Toolbar", L"Rebar", L"Window", L"Scrollbar", L"Edit",
                                           L"ComboBox", L"Tab", L"Status", L"Header", L"ExplorerBar", L"TaskBand"};
    static const RECT rects[] = {{0, 0, W, H}, {5, 3, 75, 26}, {20, 14, 27, 20}, {30, 20, 46, 37}, {10, 10, 12, 50}};
    static DWORD whole[W * H], parts[W * H];
    FILE *out = argc > 1 ? fopen(argv[1], "w") : stdout;
    unsigned int c, r, target, i, failures = 0, total = 0;
    int part, state;

    if (!out) return 2;
    for (i = 0; i < W * H; i++) pattern[i] = (i * 0x01030507u) ^ (i << 24);
    hwnd = CreateWindowA("STATIC", "", WS_POPUP | WS_VISIBLE, 0, 0, W, H, NULL, NULL, NULL, NULL);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
    UpdateWindow(hwnd);
    for (c = 0; c < sizeof(classes) / sizeof(classes[0]); c++)
    {
        HTHEME theme = OpenThemeData(hwnd, classes[c]);
        if (!theme) continue;
        for (target = 0; target < 3; target++)
        {
            DWORD hash = 2166136261u;
            unsigned int bad = 0, n = 0, kept[3] = {0}, drawn[3] = {0};
            for (part = 1; part <= 20; part++)
                for (state = 1; state <= 4; state += 3)
                    for (r = 0; r < sizeof(rects) / sizeof(rects[0]); r++)
                    {
                        if (!IsThemePartDefined(theme, part, 0)) continue;
                        draw(theme, part, state, &rects[r], target, 1, whole);
                        draw(theme, part, state, &rects[r], target, 4, parts);
                        /* a window's pixels have no fourth byte of their own */
                        for (i = 0; target == 2 && i < W * H; i++) parts[i] = (parts[i] & 0xffffff) | (whole[i] & 0xff000000);
                        n++;
                        /* a part with alpha is drawn once in each piece */
                        if (memcmp(whole, parts, sizeof(whole)))
                        {
                            if (!bad++) fprintf(out, "FAIL %ls part %d state %d rect %u target %u\n",
                                                classes[c], part, state, r, target);
                        }
                        for (i = 0; i < W * H; i++)
                        {
                            DWORD alpha = whole[i] >> 24, old = pattern[i] >> 24;
                            unsigned int *count = (whole[i] ^ pattern[i]) & 0xffffff ? drawn : kept;
                            hash = (hash ^ (whole[i] & 0xffffff)) * 16777619u;
                            if (old && old != 255) count[alpha == old ? 0 : alpha ? 1 : 2]++;
                        }
                    }
            /* the fourth byte of the pixels, for programs that use it as alpha */
            fprintf(out, "%ls target %u: %u drawn, %u differ, hash %08lx, fourth byte kept/set/zero: "
                    "%u/%u/%u where unchanged, %u/%u/%u where drawn\n", classes[c], target, n, bad, hash,
                    kept[0], kept[1], kept[2], drawn[0], drawn[1], drawn[2]);
            failures += bad;
            total += n;
        }
        CloseThemeData(theme);
    }
    fprintf(out, "%u drawn, %u failures\n", total, failures);
    fclose(out);
    return failures != 0;
}
