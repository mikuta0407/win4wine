/* CopyImage with LR_COPYRETURNORG on icons and cursors (Wine patch user32-external-copyimage-return-original).
 *
 * An icon that has the wanted size already is returned itself, also with
 * LR_COPYFROMRESOURCE and LR_COPYDELETEORG; one of another size is copied. The
 * expected results are those of the reference Windows XP SP3.
 *
 *   i686-w64-mingw32-gcc -std=c11 -Wall -Wextra -Werror -O2 -o copy-icon.exe copy-icon.c -lgdi32
 *   copy-icon.exe [OUT]      prints each difference, then PASS or FAILED
 *
 * It uses public APIs only, so it also runs on a real Windows. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static BOOL alive(HANDLE icon)
{
    ICONINFO info;

    if (!GetIconInfo(icon, &info)) return FALSE;
    DeleteObject(info.hbmMask);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    return TRUE;
}

int main(int argc, char **argv)
{
    static const struct { UINT flags; BOOL same; } tests[] =
    {
        {0, FALSE}, {LR_COPYRETURNORG, TRUE}, {LR_COPYFROMRESOURCE, FALSE},
        {LR_COPYRETURNORG | LR_COPYFROMRESOURCE, TRUE}, {LR_COPYRETURNORG | LR_COPYDELETEORG, TRUE},
        {LR_COPYRETURNORG | LR_DEFAULTSIZE, TRUE},
    };
    static const char *const names[] = {"resource icon", "created icon", "cursor"};
    static const int wanted[] = {32, 0, 16, 48};
    HMODULE shell = LoadLibraryA("shell32.dll");
    FILE *out = argc > 1 ? fopen(argv[1], "w") : stdout;
    int failures = 0;

    if (!out) return 2;
    for (int kind = 0; kind < 3; kind++)
        for (int size = 0; size < 4; size++)
            for (unsigned i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
            {
                BOOL same = tests[i].same && size < 2; /* the originals have 32 x 32 */
                BOOL gone = (tests[i].flags & LR_COPYDELETEORG) && !same;
                HANDLE org, copy;

                if (kind == 0) org = LoadImageA(shell, MAKEINTRESOURCEA(4), IMAGE_ICON, 32, 32, 0);
                else if (kind == 1)
                {
                    static BYTE and_bits[128], xor_bits[4096];
                    memset(xor_bits, 0x55, sizeof(xor_bits));
                    org = CreateIcon(NULL, 32, 32, 1, 32, and_bits, xor_bits);
                }
                else org = CopyCursor(LoadCursorA(NULL, (LPCSTR)IDC_ARROW));

                copy = CopyImage(org, kind == 2 ? IMAGE_CURSOR : IMAGE_ICON, wanted[size], wanted[size], tests[i].flags);
                if (!org || !copy || (copy == org) != same || alive(org) == gone)
                {
                    fprintf(out, "%s, wanted size %d, flags %#x: %s, original %s\n", names[kind], wanted[size],
                            tests[i].flags, !copy ? "failed" : copy == org ? "the original" : "a copy",
                            alive(org) ? "alive" : "gone");
                    failures++;
                }
                if (copy != org) DestroyIcon(copy);
                if (alive(org)) DestroyIcon(org);
            }
    fprintf(out, failures ? "FAILED: %d differences\n" : "PASS\n", failures);
    return failures != 0;
}
