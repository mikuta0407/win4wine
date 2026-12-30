/* dialog-first-focus: the window that WM_INITDIALOG names and the focus afterwards, for dialogs
 * with and without tab stops, controls and DS_CONTROL (Wine patch 0491).
 *   dialog-first-focus-test */
#include <windows.h>
#include <stdio.h>
/* template builder */
static WORD buf[512];
static WORD *p;
static void al(void)
{
    while ((ULONG_PTR)p & 3) *p++ = 0;
}
static void head(DWORD st, int n)
{
    p = buf;
    memset(buf, 0, sizeof buf);
    DLGTEMPLATE *t = (void *)p;
    t->style = st;
    t->cdit = n;
    t->cx = t->cy = 80;
    p = (WORD *)(t + 1);
    *p++ = 0;
    *p++ = 0;
    *p++ = 0;
}
static void item(int id, DWORD st, WORD cls)
{
    al();
    DLGITEMTEMPLATE *i = (void *)p;
    i->style = st;
    i->id = id;
    i->cx = 20;
    i->cy = 10;
    i->y = id;
    p = (WORD *)(i + 1);
    *p++ = 0xffff;
    *p++ = cls;
    *p++ = 0;
    *p++ = 0;
}
static INT_PTR CALLBACK D(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_INITDIALOG) {
        HWND c = (HWND)w;
        printf(" wParam %s", !w ? "0" : c == h ? "dialog" : "control");
        if (w && c != h) printf(" %d", GetDlgCtrlID(c));
        return l;
    }
    return 0;
}
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    DWORD V = WS_CHILD | WS_VISIBLE;
    for (int k = 0; k < 9; k++) {
        printf("%d:", k);
        for (int r = 0; r < 2; r++) {
            DWORD st = WS_POPUP | WS_CAPTION | (k == 1 ? WS_VISIBLE : 0) | (k == 2 ? DS_CONTROL : 0);
            static const int n[] = {0, 0, 0, 1, 1, 2, 2, 1, 1};
            head(st, n[k]);
            if (k == 3) item(1, V, 0x82);
            if (k == 4) item(1, V, 0x80);
            if (k == 5) {
                item(1, V, 0x82);
                item(2, V | WS_TABSTOP, 0x80);
            }
            if (k == 6) {
                item(1, V | WS_TABSTOP | WS_DISABLED, 0x80);
                item(2, V, 0x81);
            }
            if (k == 7) item(1, WS_CHILD | WS_TABSTOP, 0x80);
            if (k == 8) item(1, V | WS_DISABLED, 0x81);
            SetFocus(0);
            HWND d = CreateDialogIndirectParamA(0, (void *)buf, 0, D, r);
            printf(" (focus %s)", !GetFocus() ? "0" : GetFocus() == d ? "dialog" : "control");
            DestroyWindow(d);
        }
        printf("\n");
    }
    return 0;
}
