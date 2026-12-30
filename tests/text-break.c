/* text-break: the rectangles DrawTextEx measures for several texts and flags at every width:
 * where it breaks lines (Wine patch 0462).
 *   text-break-test
 * Compare the output with that of the reference machine. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
static const wchar_t *T[] = {L"One two  three",
                             L"aaaa bbbb cccc dddd",
                             L"a          b",
                             L"aa    bb    cc",
                             L"aaaa-bbbb cccc-dddd",
                             L" aa  bb ",
                             L"wwwwwwwwwwwwwwwwwwww bb",
                             L"aa bb \r\ncc ",
                             L"aaaa    \r\nbb",
                             L"Is this (really) so? Yes, it is.",
                             L"m    ",
                             L"aaaaaa.  Bbb",
                             L"one\ntwo three   four"};
static const UINT F[] = {0, DT_EDITCONTROL, DT_CENTER, DT_RIGHT, DT_NOPREFIX, DT_WORD_ELLIPSIS, DT_EXPANDTABS};

int main(void)
{
    NONCLIENTMETRICSW m = {.cbSize = sizeof(m)};
    HDC dc = GetDC(0);
    int i, j, f;
    SystemParametersInfoW(41, sizeof(m), &m, 0);
    SelectObject(dc, CreateFontIndirectW(&m.lfMessageFont));
    for (j = 0; j < (int)(sizeof(T) / sizeof(*T)); j++)
        for (f = 0; f < 7; f++) {
            LONG lr = -1, lb = -1;
            printf("%d.%x:", j, F[f]);
            for (i = 1; i < 180; i++) {
                RECT r = {0, 0, i, 0};
                DRAWTEXTPARAMS p = {.cbSize = sizeof(p)};
                DrawTextExW(dc, (wchar_t *)T[j], -1, &r, F[f] | DT_CALCRECT | DT_WORDBREAK, &p);
                if (r.right != lr || r.bottom != lb) printf(" %d=%ld,%ld/%ld", i, r.left, r.right, r.bottom / 15);
                lr = r.right;
                lb = r.bottom;
            }
            printf("\n");
        }
    return 0;
}
