/*
 * Windows 7's desktop list view: user32's unnamed ordinal 2000, which
 * Windows 7's shell32 imports, returns TRUE, and the desktop's list view is
 * transparent (CLR_NONE, LVS_EX_TRANSPARENTBKGND) whatever the theme and the
 * wallpaper, so the desktop window paints the wallpaper or the color under it.
 *
 * Measured on the reference Windows 7 with the Aero, Windows Classic and
 * High Contrast Black themes, with a wallpaper and none. Run it in a session
 * with a desktop (explorer); without one, only the ordinal is checked.
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

int main(void)
{
    BOOL (WINAPI *ordinal_2000)(void);
    HWND progman, defview = NULL, listview = NULL, worker = NULL;
    int failures = 0;

    ordinal_2000 = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), MAKEINTRESOURCEA(2000));
    if (!ordinal_2000)
    {
        printf("FAIL: user32 has no ordinal 2000\n");
        failures++;
    }
    else
    {
        BOOL ret = ordinal_2000();
        printf("user32 ordinal 2000 returns %d\n", ret);
        if (ret != TRUE)
        {
            printf("FAIL: user32 ordinal 2000 returns TRUE\n");
            failures++;
        }
    }

    progman = FindWindowW(L"Progman", NULL);
    if (progman) defview = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
    while (!defview && (worker = FindWindowExW(NULL, worker, L"WorkerW", NULL)))
        defview = FindWindowExW(worker, NULL, L"SHELLDLL_DefView", NULL);
    if (defview) listview = FindWindowExW(defview, NULL, L"SysListView32", NULL);
    if (!listview)
        printf("no desktop list view: skipped its background\n");
    else
    {
        COLORREF background = (COLORREF)SendMessageW(listview, LVM_GETBKCOLOR, 0, 0);
        DWORD extended = (DWORD)SendMessageW(listview, LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0);
        printf("desktop list view background %08lx, extended style %08lx\n", background, extended);
        if (background != CLR_NONE || !(extended & LVS_EX_TRANSPARENTBKGND))
        {
            printf("FAIL: the desktop's list view is transparent\n");
            failures++;
        }
    }

    printf(failures ? "FAIL\n" : "PASS\n");
    return failures ? 1 : 0;
}
