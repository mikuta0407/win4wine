/* attach-input: the foreground window while the input of two threads is joined and split
 * (Wine patch 0453).
 *   attach-input-test
 * On Windows AttachThreadInput leaves the foreground window alone, both ways; each line shows
 * it with the active and the focus window of the two threads. */
#include <windows.h>
#include <stdio.h>
static HWND w[2];
static DWORD tid[2];
static HANDLE ev;

static LRESULT CALLBACK p(HWND h, UINT m, WPARAM a, LPARAM l)
{
    int i = h == w[1];
    if (m == WM_NCACTIVATE || m == WM_ACTIVATE || m == WM_ACTIVATEAPP || m == WM_SETFOCUS || m == WM_KILLFOCUS) {
        printf("   w%d msg %x %x\n", i, m, (int)LOWORD(a));
        fflush(stdout);
    }
    if (m == WM_USER) return SetForegroundWindow(h);
    if (m == WM_USER + 1) return GetActiveWindow() == h;
    if (m == WM_USER + 2) return AttachThreadInput(tid[i], tid[!i], a);
    if (m == WM_USER + 3) return GetFocus() == h;
    if (m == WM_USER + 4) return (LRESULT)SetActiveWindow(h);
    return DefWindowProcA(h, m, a, l);
}

static DWORD WINAPI th(void *a)
{
    int i = (int)(INT_PTR)a;
    MSG m;
    w[i] = CreateWindowA("atw", i ? "B" : "A", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100 + 300 * i, 300, 250, 150, 0, 0,
                         0, 0);
    SetEvent(ev);
    while (GetMessageA(&m, 0, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    return 0;
}

static void st(const char *n)
{
    HWND f;
    Sleep(150);
    f = GetForegroundWindow();
    printf("%s: fg %s active %d%d focus %d%d\n", n,
           f == w[0]   ? "A"
           : f == w[1] ? "B"
           : f         ? "other"
                       : "none",
           (int)SendMessageA(w[0], WM_USER + 1, 0, 0), (int)SendMessageA(w[1], WM_USER + 1, 0, 0),
           (int)SendMessageA(w[0], WM_USER + 3, 0, 0), (int)SendMessageA(w[1], WM_USER + 3, 0, 0));
    fflush(stdout);
}

static void click(int i)
{
    RECT r;
    GetWindowRect(w[i], &r);
    SetCursorPos(r.left + 60, r.top + 10);
    mouse_event(2, 0, 0, 0, 0);
    mouse_event(4, 0, 0, 0, 0);
    Sleep(200);
}

int main(void)
{
    WNDCLASSA c = {0};
    int i, f, a;
    ev = CreateEventA(0, 0, 0, 0);
    c.lpfnWndProc = p;
    c.lpszClassName = "atw";
    c.hbrBackground = (HBRUSH)6;
    RegisterClassA(&c);
    for (i = 0; i < 2; i++) {
        CreateThread(0, 0, th, (void *)(INT_PTR)i, 0, &tid[i]);
        WaitForSingleObject(ev, 3000);
        Sleep(200);
    }
    for (f = 0; f < 2; f++)
        for (a = 0; a < 2; a++) {
            click(!f);
            click(f);
            printf("== %s in front, %s attached to %s\n", f ? "B" : "A", a ? "B" : "A", a ? "A" : "B");
            st("before");
            printf(" attach %d\n", (int)SendMessageA(w[a], WM_USER + 2, 1, 0));
            st("attached");
            printf(" activate other %d\n", SendMessageA(w[!f], WM_USER + 4, 0, 0) != 0);
            st("other active");
            printf(" detach %d\n", (int)SendMessageA(w[a], WM_USER + 2, 0, 0));
            st("detached");
            click(f);
            SendMessageA(w[a], WM_USER + 2, 1, 0);
            st("attached again");
            SendMessageA(w[a], WM_USER + 2, 0, 0);
            st("detached again");
        }
    return 0;
}
