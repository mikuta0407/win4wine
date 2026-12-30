/* dialog-cues: when a dialog that was opened with the mouse shows its access keys and focus frames
 * (Wine patch 0483).
 *   dialog-cues-test [PREFIX]
 * One key after the other goes to a new dialog; the messages of the dialog and its controls and the
 * state at the end are written to PREFIXdc.txt, pictures to PREFIXdc-KEY.bmp. */
#include <windows.h>
#include <stdio.h>
static FILE *f;
static WNDPROC old[8];
static HWND ctl[8];
static int nctl;
static const char *pre = "";
static void shot(HWND h, const char *n)
{
    RECT r;
    HDC d = GetDC(h), m = CreateCompatibleDC(d);
    BITMAPFILEHEADER fh = {.bfType = 0x4d42};
    BITMAPINFOHEADER b = {.biSize = sizeof(b)};
    void *p;
    HBITMAP bm;
    FILE *o;
    char s[260];
    GetClientRect(h, &r);
    b.biWidth = r.right;
    b.biHeight = -r.bottom;
    b.biPlanes = 1;
    b.biBitCount = 32;
    bm = CreateDIBSection(d, (BITMAPINFO *)&b, 0, &p, 0, 0);
    SelectObject(m, bm);
    BitBlt(m, 0, 0, r.right, r.bottom, d, 0, 0, SRCCOPY);
    GdiFlush();
    sprintf(s, "%s%s.bmp", pre, n);
    o = fopen(s, "wb");
    fh.bfOffBits = sizeof(fh) + sizeof(b);
    fh.bfSize = fh.bfOffBits + r.right * r.bottom * 4;
    b.biHeight = r.bottom;
    b.biSizeImage = 0;
    {
        int y;
        fwrite(&fh, sizeof(fh), 1, o);
        fwrite(&b, sizeof(b), 1, o);
        for (y = r.bottom - 1; y >= 0; y--) fwrite((char *)p + y * r.right * 4, r.right * 4, 1, o);
    }
    fclose(o);
    DeleteDC(m);
    ReleaseDC(h, d);
    DeleteObject(bm);
}
static const char *nm(UINT m)
{
    return m == 0x127 ? "CHANGEUI" : m == 0x128 ? "UPDATEUI" : m == 0x129 ? "QUERYUI" : 0;
}
static LRESULT CALLBACK sub(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int i;
    for (i = 0; i < nctl; i++)
        if (ctl[i] == h) break;
    if (m == 0x127 || m == 0x128 || m == 0x129) fprintf(f, "   ctl%d %s %lx\n", i, nm(m), (long)w);
    if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_SETFOCUS)
        fprintf(f, "   ctl%d msg %x %lx %lx\n", i, m, (long)w, m == WM_SETFOCUS ? 0 : (long)l);
    return CallWindowProcW(old[i], h, m, w, l);
}
static HWND add(HWND d, const char *c, const char *t, DWORD st, int x, int y, int w, int h, int id)
{
    HWND b = CreateWindowA(c, t, WS_CHILD | WS_VISIBLE | st, x, y, w, h, d, (HMENU)(INT_PTR)id, 0, 0);
    SendMessageA(b, WM_SETFONT, (WPARAM)SendMessageA(d, WM_GETFONT, 0, 0), 0);
    ctl[nctl] = b;
    old[nctl] = (WNDPROC)SetWindowLongPtrW(b, GWLP_WNDPROC, (LONG_PTR)sub);
    nctl++;
    return b;
}
static INT_PTR CALLBACK dp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_INITDIALOG) {
        fprintf(f, "init\n");
        add(h, "BUTTON", "&Push", WS_TABSTOP, 10, 10, 80, 24, 10);
        add(h, "BUTTON", "&Check", WS_TABSTOP | BS_AUTOCHECKBOX, 10, 40, 80, 20, 11);
        add(h, "BUTTON", "&Radio", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 10, 64, 80, 20, 12);
        add(h, "BUTTON", "Ra&dio2", BS_AUTORADIOBUTTON, 10, 88, 80, 20, 13);
        add(h, "STATIC", "&Name:", WS_GROUP, 100, 14, 60, 16, 14);
        add(h, "EDIT", "text", WS_TABSTOP | WS_BORDER, 160, 10, 100, 22, 15);
        add(h, "BUTTON", "&Group", BS_GROUPBOX, 100, 40, 160, 70, 16);
        SetFocus(ctl[0]);
        return FALSE;
    }
    if (nm(m)) fprintf(f, "  dlg %s %lx %lx\n", nm(m), (long)w, (long)l);
    if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) fprintf(f, "  dlg key %lx\n", (long)w);
    return FALSE;
}
static void pump(HWND d, int ms)
{
    DWORD t = GetTickCount();
    MSG g;
    while (GetTickCount() - t < (DWORD)ms) {
        while (PeekMessageA(&g, 0, 0, 0, PM_REMOVE))
            if (!IsDialogMessageA(d, &g)) {
                TranslateMessage(&g);
                DispatchMessageA(&g);
            }
        Sleep(5);
    }
}
static void key(int v, int alt)
{
    if (alt) keybd_event(VK_MENU, 0x38, 0, 0);
    keybd_event(v, MapVirtualKeyA(v, 0), (v >= 0x21 && v <= 0x28) ? 1 : 0, 0);
    keybd_event(v, MapVirtualKeyA(v, 0), ((v >= 0x21 && v <= 0x28) ? 1 : 0) | 2, 0);
    if (alt) keybd_event(VK_MENU, 0x38, 2, 0);
}
static void CALLBACK esc(HWND h, UINT m, UINT_PTR id, DWORD t)
{
    (void)m, (void)t;
    KillTimer(h, id);
    fprintf(f, "  esc\n");
    key(27, 0);
}
int main(int c, char **v)
{
    static const struct {
        const char *n;
        int vk, alt;
    } K[] = {{"space", 32, 0}, {"letter", 'X', 0}, {"tab", 9, 0},          {"down", 40, 0}, {"alt", VK_MENU, 0},
             {"altx", 'X', 1}, {"f10", VK_F10, 0}, {"shift", VK_SHIFT, 0}, {"home", 36, 0}};
    struct {
        DLGTEMPLATE t;
        WORD a, b, cc, p;
        WCHAR n[14];
    } T = {{WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE | DS_SETFONT | DS_CENTER, 0, 0, 0, 0, 180, 75},
           0,
           0,
           0,
           8,
           L"MS Shell Dlg"};
    int i;
    HWND d;
    HANDLE(WINAPI * cac)(ACTCTXA *) = (void *)CreateActCtxA;
    ACTCTXA ac = {.cbSize = sizeof(ac)};
    ULONG_PTR ck;
    char sys[260];
    if (c > 1) pre = v[1];
    {
        char s[260];
        sprintf(s, "%sdc.txt", pre);
        f = fopen(s, "w");
    }
    GetSystemDirectoryA(sys, 260);
    ac.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID;
    ac.lpSource = "shell32.dll";
    ac.lpAssemblyDirectory = sys;
    ac.lpResourceName = (char *)124;
    {
        HANDLE a = cac(&ac);
        if (a != INVALID_HANDLE_VALUE)
            ActivateActCtx(a, &ck);
        else
            fprintf(f, "no actctx\n");
    }
    LoadLibraryA("comctl32.dll");
    for (i = 0; i < 9; i++) {
        POINT o;
        nctl = 0;
        GetCursorPos(&o);
        SetCursorPos(1, 1);
        mouse_event(MOUSEEVENTF_MIDDLEDOWN, 0, 0, 0, 0);
        mouse_event(MOUSEEVENTF_MIDDLEUP, 0, 0, 0, 0);
        Sleep(60);
        fflush(f);
        fprintf(f, "== %s\n", K[i].n);
        d = CreateDialogIndirectParamA(GetModuleHandleA(0), &T.t, 0, dp, 0);
        SetForegroundWindow(d);
        {
            RECT r;
            GetWindowRect(d, &r);
            SetCursorPos(r.left + 60, r.top + 10);
            mouse_event(2, 0, 0, 0, 0);
            mouse_event(4, 0, 0, 0, 0);
        }
        pump(d, 150);
        SetCursorPos(1, 1);
        pump(d, 150);
        fprintf(f, " focus %d type %lx\n", GetFocus() == ctl[0], GetWindowLongA(ctl[0], GWL_STYLE));
        fprintf(f, " state %lx\n", (long)SendMessageA(d, 0x129, 0, 0));
        if (!i) shot(d, "dc-mouse");
        fprintf(f, " press\n");
        if (K[i].vk == VK_MENU || K[i].vk == VK_F10) SetTimer(d, 77, 150, esc);
        key(K[i].vk, K[i].alt);
        pump(d, 300);
        fprintf(f, " state %lx\n", (long)SendMessageA(d, 0x129, 0, 0));
        {
            char s[40];
            sprintf(s, "dc-%s", K[i].n);
            shot(d, s);
        }
        DestroyWindow(d);
        pump(d, 30);
    }
    fclose(f);
    return 0;
}
