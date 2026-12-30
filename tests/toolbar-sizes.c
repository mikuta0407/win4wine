/* toolbar-sizes: button and text sizes of toolbars by style, padding, text rows and pictures, with
 * and without a visual style (Wine patch 0504).
 *   toolbar-sizes-test */
#define UNICODE
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <stdio.h>
static HWND f;
static HFONT F;
static HWND mk(int st, int ex, int img, int th)
{
    HWND b = CreateWindowExW(0, TOOLBARCLASSNAMEW, 0,
                             WS_CHILD | TBSTYLE_FLAT | CCS_NODIVIDER | CCS_NORESIZE | CCS_NOPARENTALIGN | st, 0, 0,
                             1000, 426, f, 0, 0, 0);
    if (th) SetWindowTheme(b, L"Placesbar", 0);
    SendMessageW(b, WM_SETFONT, (WPARAM)F, 0);
    SendMessageW(b, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    if (ex) SendMessageW(b, TB_SETEXTENDEDSTYLE, ex, ex);
    if (img) {
        HIMAGELIST h = ImageList_Create(img, img, ILC_COLOR32, 1, 1);
        HDC d = GetDC(0);
        HBITMAP m = CreateCompatibleBitmap(d, img, img);
        ImageList_Add(h, m, 0);
        SendMessageW(b, TB_SETIMAGELIST, 0, (LPARAM)h);
        ReleaseDC(0, d);
    }
    return b;
}
int main()
{
    INITCOMMONCONTROLSEX x = {8, 0xffff};
    InitCommonControlsEx(&x);
    f = CreateWindowW(L"Static", L"p", WS_OVERLAPPEDWINDOW, 0, 0, 600, 500, 0, 0, 0, 0);
    F = CreateFontW(-11, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 0, 0, L"Tahoma");
    HDC d = GetDC(f);
    SelectObject(d, F);
    SIZE z;
    GetTextExtentPoint32W(d, L"Recent places", 13, &z);
    printf("text %ldx%ld\n", z.cx, z.cy);
    static const struct {
        const char *n;
        int st, ex;
    } K[] = {{"plain", 0, 0},
             {"list", TBSTYLE_LIST, 0},
             {"list mixed", TBSTYLE_LIST, TBSTYLE_EX_MIXEDBUTTONS},
             {"list ddarrows", TBSTYLE_LIST, TBSTYLE_EX_DRAWDDARROWS},
             {"plain ddarrows", 0, TBSTYLE_EX_DRAWDDARROWS}};
    for (int nd = 0; nd < 3; nd++)
        for (int th = 0; th < 2; th++)
            for (int img = 16; img < 17; img += 16)
                for (int pad = 0; pad < 1; pad++)
                    for (int k = 0; k < 5; k++) {
                        HWND b = mk(K[k].st, K[k].ex, img, th);
                        if (pad) SendMessageW(b, TB_SETPADDING, 0, pad == 1 ? MAKELONG(2, 2) : MAKELONG(12, 9));
                        TBBUTTON n[7] = {0};
                        static const int S[] = {0,
                                                BTNS_AUTOSIZE,
                                                BTNS_AUTOSIZE | BTNS_SHOWTEXT,
                                                BTNS_AUTOSIZE | BTNS_DROPDOWN,
                                                BTNS_AUTOSIZE | BTNS_WHOLEDROPDOWN,
                                                BTNS_AUTOSIZE,
                                                BTNS_AUTOSIZE | BTNS_SHOWTEXT};
                        for (int i = 0; i < 7; i++) {
                            n[i].idCommand = i + 1;
                            n[i].fsState = 4;
                            n[i].fsStyle = S[i];
                            if (nd == 0) n[i].fsStyle &= ~(BTNS_DROPDOWN | BTNS_WHOLEDROPDOWN);
                            if (nd == 1) n[i].fsStyle &= ~BTNS_DROPDOWN;
                            if (nd == 2 && i == 3) n[i].fsStyle = BTNS_DROPDOWN;
                            n[i].iBitmap = i == 6 || !img ? I_IMAGENONE : 0;
                            n[i].iString = i == 5 ? 0 : (INT_PTR)(i & 1 ? L"Desktop" : L"Recent places");
                            if (i == 5) n[i].iString = -1;
                        }
                        SendMessageW(b, TB_ADDBUTTONSW, 7, (LPARAM)n);
                        SendMessageW(b, TB_AUTOSIZE, 0, 0);
                        LONG s = SendMessageW(b, TB_GETBUTTONSIZE, 0, 0);
                        printf("nd%d theme%d img%d pad%d %s: %dx%d |", nd, th, img, pad, K[k].n, LOWORD(s),
                               HIWORD(s));
                        for (int i = 0; i < 7; i++) {
                            RECT r;
                            SendMessageW(b, TB_GETITEMRECT, i, (LPARAM)&r);
                            printf(" %ld+%ldx%ld", r.left, r.right - r.left, r.bottom - r.top);
                        }
                        printf("\n");
                        DestroyWindow(b);
                    }
    return 0;
}
