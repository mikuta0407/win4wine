/* The visible desktop windows, topmost first, before and after Progman gets the
 * message 0x052C, which makes explorer move the icons as a change of wallpaper
 * does. Run on Windows 7 with composition on; changes no setting. */
#include <windows.h>
#include <stdio.h>
static BOOL CALLBACK show(HWND w, LPARAM l)
{
    char cls[80] = "";
    RECT r;
    HWND def;
    GetClassNameA(w, cls, sizeof(cls));
    if (strcmp(cls, "WorkerW") && strcmp(cls, "Progman")) return TRUE;
    if (!IsWindowVisible(w)) return TRUE;
    GetWindowRect(w, &r);
    if (r.right - r.left < 100) return TRUE;
    def = FindWindowExA(w, NULL, "SHELLDLL_DefView", NULL);
    printf("  %p %-8s %ld,%ld-%ld,%ld style %08lx ex %08lx %s\n", w, cls, r.left, r.top, r.right, r.bottom,
           (unsigned long)GetWindowLongA(w, GWL_STYLE), (unsigned long)GetWindowLongA(w, GWL_EXSTYLE),
           def ? "has SHELLDLL_DefView" : "");
    return TRUE;
}
int main(void)
{
    DWORD_PTR r;
    puts("before:");
    EnumWindows(show, 0);
    SendMessageTimeoutA(FindWindowA("Progman", NULL), 0x052c, 0, 0, SMTO_NORMAL, 5000, &r);
    Sleep(5000);
    puts("after:");
    EnumWindows(show, 0);
    return 0;
}
