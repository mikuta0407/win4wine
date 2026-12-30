/* menu-popup-layout: the sizes, item rectangles and pictures of pop-up menus of 36 kinds (check
 * marks, pictures, columns, owner drawn, accelerators) (Wine patch 0482).
 *   menu-popup-layout-test [TAG]
 * TAG is part of the name of the bitmaps that are written. */
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
/* spec: items separated by ',', letters: t short text, L long text, b bitmap 16, B bitmap 24, c callback 16, C
 * callback 24, a accel, o ownerdraw, p popup, s separator, k checked, | break, d disabled; prefix '!' nocheck '~'
 * checkorbmp; '=' selects shot */
static const char *T[] = {"t,L,t",     "tb,L,t",      "t,Lb,t",   "tb,Lb,tb",  "tb,Lb,tbp",   "tb,Lbp,tb",
                          "t,Lbp,t",   "tb,s,Lb",     "ta,L,t",   "tab,Lb,tb", "tB,Lb,t",     "!t,L,t",
                          "!tb,Lb,t",  "!tB,Lb,t",    "!tk,L,tp", "!ta,L,s,t", "tc,L,t",      "tc,Lc,tc",
                          "tC,Lc,tb",  "tc,s,L,tk",   "tc,L,tp",  "tca,L,t",   "!tc,L,s,tp",  "!tC,L,t",
                          "to,L,t",    "o,L,tp,s,tk", "o,Lb,t",   "!o,L,t",    "tb,Lb,|t,Lb", "t,L,|t,L",
                          "tc,L,|t,L", "b,b,b",       "c,c,c",    "b,t,b",     "dtb,dLb,dtk", "~tb,~Lbk,~tk"};
static HWND w;
static int step, cur;
static HBITMAP b16, b24;
static HMENU top;
static const char *tag;
static int nt = sizeof T / sizeof *T;
static void key(int k)
{
    keybd_event(k, 0, 1, 0);
    keybd_event(k, 0, 3, 0);
}
static void shot(RECT *r)
{
    char n[64];
    HDC s = GetDC(0), m = CreateCompatibleDC(s);
    int W = r->right - r->left + 6, H = r->bottom - r->top + 6;
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = W, .biHeight = -H, .biPlanes = 1, .biBitCount = 24}};
    void *p;
    HBITMAP b = CreateDIBSection(m, &bi, 0, &p, 0, 0);
    BITMAPFILEHEADER h = {0x4d42, 0, 0, 0, 54};
    FILE *f;
    DWORD sz = ((W * 3 + 3) & ~3) * H;
    SelectObject(m, b);
    BitBlt(m, 0, 0, W, H, s, r->left, r->top, SRCCOPY | CAPTUREBLT);
    GdiFlush();
    h.bfSize = 54 + sz;
    bi.bmiHeader.biSizeImage = sz;
    if (tag[0] == '-') return;
    sprintf(n, "mv-%s-%d.bmp", tag, cur);
    f = fopen(n, "wb");
    fwrite(&h, 1, 14, f);
    fwrite(&bi, 1, 40, f);
    fwrite(p, 1, sz, f);
    fclose(f);
    DeleteDC(m);
    DeleteObject(b);
    ReleaseDC(0, s);
}
static BOOL CALLBACK en(HWND h, LPARAM p)
{
    char c[16];
    RECT r;
    GetClassNameA(h, c, 16);
    if (!strcmp(c, "#32768") && IsWindowVisible(h) && GetWindowThreadProcessId(h, 0) == GetCurrentThreadId()) {
        HMENU m = (HMENU)SendMessageA(h, 0x1e1, 0, 0);
        int i;
        GetWindowRect(h, &r);
        if (p) {
            if (m == top) shot(&r);
            return 1;
        }
        printf(" %s[%ld,%ld %ldx%ld]", m == top ? "" : "sub", r.left - 150, r.top - 150, r.right - r.left,
               r.bottom - r.top);
        if (m == top)
            for (i = 0; i < GetMenuItemCount(m); i++) {
                RECT q;
                GetMenuItemRect(0, m, i, &q);
                printf(" %ld,%ld,%ld,%ld", q.left - r.left, q.top - r.top, q.right - r.left, q.bottom - r.top);
            }
    }
    return 1;
}
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM a, LPARAM l)
{
    if (m == WM_TIMER) {
        step++;
        if (step == 1) key(VK_DOWN);
        if (step == 3) EnumWindows(en, 1);
        if (step == 4) {
            key(VK_UP);
            key(VK_UP);
            key(VK_RIGHT);
        }
        if (step == 9) {
            EnumWindows(en, 0);
            EndMenu();
        }
        return 0;
    }
    if (m == WM_MEASUREITEM) {
        MEASUREITEMSTRUCT *i = (void *)l;
        printf(" m(%x,%d,%d,%lx,%d,%d)", i->CtlType, i->itemID > 99 ? 99 : i->itemID, (int)i->itemData, 0L,
               i->itemWidth, i->itemHeight);
        i->itemWidth = i->itemHeight = i->itemData;
        if (i->itemData == 60) i->itemHeight = 20;
        return 1;
    }
    if (m == WM_DRAWITEM) {
        DRAWITEMSTRUCT *i = (void *)l;
        if (step < 3)
            printf(" d(%d %x %x %ld,%ld,%ld,%ld)", i->itemID > 99 ? 99 : i->itemID, i->itemAction, i->itemState,
                   i->rcItem.left, i->rcItem.top, i->rcItem.right, i->rcItem.bottom);
        FillRect(i->hDC, &i->rcItem, GetSysColorBrush(COLOR_HOTLIGHT));
        return 1;
    }
    return DefWindowProcA(h, m, a, l);
}
static HMENU mk(const char *s)
{
    HMENU m = CreatePopupMenu();
    int i = 0, style = 0;
    MENUINFO mi = {.cbSize = sizeof mi};
    char q[128], *t, *c;
    strcpy(q, s);
    for (t = strtok(q, ","); t; t = strtok(0, ",")) {
        MENUITEMINFOA ii = {.cbSize = sizeof ii};
        char tx[64] = "";
        ii.wID = 10 + i;
        for (c = t; *c; c++) switch (*c) {
            case '!':
                style |= MNS_NOCHECK;
                break;
            case '~':
                style |= MNS_CHECKORBMP;
                break;
            case 't':
                strcat(tx, "Open");
                break;
            case 'L':
                strcat(tx, "Compressed (zipped) folder");
                break;
            case 'a':
                strcat(tx, "\tCtrl+O");
                break;
            case 'b':
                ii.fMask |= MIIM_BITMAP;
                ii.hbmpItem = b16;
                break;
            case 'B':
                ii.fMask |= MIIM_BITMAP;
                ii.hbmpItem = b24;
                break;
            case 'c':
                ii.fMask |= MIIM_BITMAP | MIIM_DATA;
                ii.hbmpItem = HBMMENU_CALLBACK;
                ii.dwItemData = 16;
                break;
            case 'C':
                ii.fMask |= MIIM_BITMAP | MIIM_DATA;
                ii.hbmpItem = HBMMENU_CALLBACK;
                ii.dwItemData = 24;
                break;
            case 'o':
                ii.fMask |= MIIM_DATA;
                ii.fType |= MFT_OWNERDRAW;
                ii.dwItemData = 60;
                break;
            case 'p':
                ii.fMask |= MIIM_SUBMENU;
                ii.hSubMenu = CreatePopupMenu();
                AppendMenuA(ii.hSubMenu, 0, 1, "One");
                break;
            case 's':
                ii.fType |= MFT_SEPARATOR;
                break;
            case 'k':
                ii.fMask |= MIIM_STATE;
                ii.fState |= MFS_CHECKED;
                break;
            case 'd':
                ii.fMask |= MIIM_STATE;
                ii.fState |= MFS_DISABLED;
                break;
            case '|':
                ii.fType |= MFT_MENUBREAK;
                break;
            }
        ii.fMask |= MIIM_ID | MIIM_FTYPE;
        if (*tx) {
            ii.fMask |= MIIM_STRING;
            ii.dwTypeData = tx;
        }
        InsertMenuItemA(m, i++, 1, &ii);
    }
    if (style) {
        mi.fMask = MIM_STYLE;
        mi.dwStyle = style;
        SetMenuInfo(m, &mi);
    }
    return m;
}
static HBITMAP mb(int n)
{
    BITMAPINFO bi = {
        .bmiHeader = {
            .biSize = sizeof(BITMAPINFOHEADER), .biWidth = n, .biHeight = n, .biPlanes = 1, .biBitCount = 32}};
    DWORD *p;
    int i;
    HBITMAP b = CreateDIBSection(0, &bi, 0, (void **)&p, 0, 0);
    for (i = 0; i < n * n; i++) p[i] = (i % n + i / n) & 2 ? 0xffff0000 : 0x80000080;
    return b;
}
int main(int n, char **v)
{
    WNDCLASSA c = {0};
    MSG m;
    tag = n > 1 ? v[1] : "x";
    c.lpfnWndProc = wp;
    c.lpszClassName = "mvx";
    c.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassA(&c);
    if (n > 2) {
        void(WINAPI * q)(DWORD) = (void *)GetProcAddress(LoadLibraryA("uxtheme"), "SetThemeAppProperties");
        q(0);
    }
    w = CreateWindowA("mvx", "mvx", WS_POPUP | WS_VISIBLE, 40, 40, 1000, 500, 0, 0, 0, 0);
    SetForegroundWindow(w);
    b16 = mb(16);
    b24 = mb(24);
    SetCursorPos(100, 100);
    mouse_event(2, 0, 0, 0, 0);
    mouse_event(4, 0, 0, 0, 0);
    Sleep(200);
    while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m);
    for (cur = 0; cur < nt; cur++) {
        top = mk(T[cur]);
        step = 0;
        printf("%-22s", T[cur]);
        SetTimer(w, 1, 70, 0);
        TrackPopupMenuEx(top, TPM_NOANIMATION, n > 3 ? GetSystemMetrics(0) - 260 : 150, 150, w, 0);
        KillTimer(w, 1);
        printf("\n");
        DestroyMenu(top);
        while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m);
    }
    return 0;
}
