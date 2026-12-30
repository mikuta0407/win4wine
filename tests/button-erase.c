/* button-erase: the messages with which buttons, check boxes and group boxes ask for their
 * background, in order, and the pixels that result for every answer (Wine patch 0489).
 *   button-erase-test
 * Since Vista the background is painted before NM_CUSTOMDRAW. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
static char log_[4096];
static LRESULT ans;
static int stage;
static LRESULT CALLBACK P(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m >= WM_CTLCOLORMSGBOX && m <= WM_CTLCOLORSTATIC) {
        char b[30];
        sprintf(b, " CTL%x", m);
        strcat(log_, b);
    }
    if (m == WM_ERASEBKGND) strcat(log_, " ERASE");
    if (m == WM_PRINTCLIENT) strcat(log_, " PRINT");
    if (m == WM_NOTIFY) {
        NMHDR *n = (void *)l;
        if (n->code == NM_CUSTOMDRAW) {
            NMCUSTOMDRAW *c = (void *)l;
            char b[30];
            sprintf(b, " CD%lx(%06lx)", c->dwDrawStage, GetPixel(c->hdc, 0, 0));
            strcat(log_, b);
            if (c->dwDrawStage == (DWORD)stage) return ans;
        }
    }
    return DefWindowProcA(h, m, w, l);
}
int main(void)
{
    WNDCLASSA c = {0};
    c.lpfnWndProc = P;
    c.lpszClassName = "bc";
    c.hbrBackground = CreateSolidBrush(RGB(0, 0, 255));
    RegisterClassA(&c);
    INITCOMMONCONTROLSEX ic = {8, 0xffff};
    InitCommonControlsEx(&ic);
    HWND d = CreateWindowExA(WS_EX_TOPMOST, "bc", "bc", WS_POPUP | WS_VISIBLE, 300, 300, 200, 100, 0, 0, 0, 0);
    int st[] = {0, 1, 3, 9, 7, 0xc, 0xe, 2, 6};
    for (int i = 0; i < 9; i++)
        for (int k = 0; k < 4; k++) {
            static const int an[] = {0, 4, 0x40 | 0x10, 8}, sg[] = {0, 3, 3, 3};
            HWND b =
                CreateWindowA("Button", "text", WS_CHILD | WS_VISIBLE | st[i], 20, 20, 100, 60, d, (HMENU)5, 0, 0);
            UpdateWindow(d);
            UpdateWindow(b);
            BITMAPINFO bi = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER),
                                           .biWidth = 100,
                                           .biHeight = -60,
                                           .biPlanes = 1,
                                           .biBitCount = 32}};
            DWORD *q;
            HDC s = GetDC(0), m = CreateCompatibleDC(s);
            SelectObject(m, CreateDIBSection(m, &bi, 0, (void **)&q, 0, 0));
            for (int j = 0; j < 6000; j++) q[j] = 0x112233;
            ans = an[k];
            stage = sg[k];
            log_[0] = 0;
            SendMessageA(b, WM_PAINT, (WPARAM)m, 0);
            GdiFlush();
            printf("type %x answer %lx: %06lx %06lx%s\n", st[i], (long)ans, q[0] & 0xffffff,
                   q[100 * 30 + 4] & 0xffffff, log_);
            DestroyWindow(b);
        }
    return 0;
}
