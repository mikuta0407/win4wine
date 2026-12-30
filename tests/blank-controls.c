/* blank-controls: the ink and the widths of control characters in several fonts (Wine patch 0516).
 *   blank-controls-test
 * From Windows Vista on 0, 9, A, D, 1C to 1F, 80 to 9F and U+2029 have a width and no picture. */
#include <windows.h>
#include <stdio.h>
static DWORD *px;
static int ink(HDC d, const WCHAR *s, int n, int how, UINT f)
{
    RECT r = {0, 0, 80, 30};
    FillRect(d, &r, GetStockObject(WHITE_BRUSH));
    if (how == 0)
        ExtTextOutW(d, 0, 0, f, &r, s, n, 0);
    else if (how == 1)
        TextOutW(d, 0, 0, s, n);
    else if (how == 2) {
        int dx[3] = {10, 10, 10};
        ExtTextOutW(d, 0, 0, f, &r, s, n, dx);
    }
    GdiFlush();
    int c = 0;
    for (int k = 0; k < 2400; k++) c += (px[k] & 0xffffff) != 0xffffff;
    return c;
}
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    HDC d = CreateCompatibleDC(0);
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = 80, .biHeight = -30, .biPlanes = 1, .biBitCount = 32}};
    SelectObject(d, CreateDIBSection(d, &bi, 0, (void **)&px, 0, 0));
    const WCHAR *f[] = {L"Tahoma", L"Segoe UI", L"Arial"};
    for (int i = 0; i < 3; i++) {
        SelectObject(d, CreateFontW(-12, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 3, 0, f[i]));
        for (int how = 0; how < 3; how++) {
            printf("%ls %d:", f[i], how);
            for (int ch = 0; ch < 0x20; ch++) {
                WCHAR t[3] = {'a', 'b', ch};
                printf(" %d", ink(d, t, 3, how, 0) - ink(d, t, 2, how, 0));
            }
            puts("");
        }
        printf(" others:");
        WCHAR o[] = {0x7f,   0x80,   0x85,   0x9f,   0xad,   0x200b, 0x200e,
                     0x2028, 0x2029, 0xfeff, 0xfffe, 0xffff, 0xe123, 0x378};
        for (int k = 0; k < 14; k++) {
            WCHAR t[3] = {'a', 'b', o[k]};
            printf(" %x:%d", o[k], ink(d, t, 3, 0, 0) - ink(d, t, 2, 0, 0));
        }
        puts("");
        printf(" ignorelang:");
        for (int ch = 0; ch < 0x20; ch++) {
            WCHAR t[3] = {'a', 'b', ch};
            printf(" %d", ink(d, t, 3, 0, 0x1000) - ink(d, t, 2, 0, 0x1000));
        }
        puts("");
    }
    return 0;
}
