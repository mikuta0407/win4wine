/* window-context: the activation context in which window and dialog procedures, timers, hooks and
 * callbacks run (Wine patch 0490).
 *   window-context-test
 * Windows calls a window's procedure in the context in which the window was created. */
#include <windows.h>
#include <stdio.h>
static HANDLE cx[3];
static const char *cur(void)
{
    HANDLE h = 0;
    GetCurrentActCtx(&h);
    if (h) ReleaseActCtx(h);
    return !h ? "none" : h == cx[1] ? "A" : h == cx[2] ? "B" : "?";
}
static const char *what = "";
static LRESULT CALLBACK P(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER || m == WM_TIMER || m == WM_CREATE || m == WM_NCCREATE || m == WM_DESTROY ||
        m == WM_NCDESTROY || m == WM_NCCALCSIZE) {
        printf("  %s msg %x: %s\n", what, m, cur());
        if (m == WM_TIMER) KillTimer(h, 1);
        if (m == WM_USER && w == 5) ActivateActCtx(cx[2], (ULONG_PTR *)l);
        return m == WM_NCCREATE ? 1 : 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static WNDPROC old;
static LRESULT CALLBACK Q(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_USER) {
        printf("  sub %s msg %x: %s\n", what, m, cur());
        ULONG_PTR c;
        ActivateActCtx(cx[2], &c);
        printf("  then callwindowproc under B\n");
        CallWindowProcA(old, h, m, w, l);
        DeactivateActCtx(0, c);
        return 0;
    }
    return CallWindowProcA(old, h, m, w, l);
}
static INT_PTR CALLBACK D(HWND h, UINT m, WPARAM w, LPARAM l)
{
    (void)h, (void)w, (void)l;
    if (m == WM_USER || m == WM_INITDIALOG) printf("  dlg %s msg %x: %s\n", what, m, cur());
    return 0;
}
static VOID CALLBACK T(HWND h, UINT m, UINT_PTR i, DWORD t)
{
    (void)m, (void)t;
    printf("  timerproc %s: %s\n", what, cur());
    KillTimer(h, i);
}
static VOID CALLBACK S(HWND h, UINT m, ULONG_PTR i, LRESULT t)
{
    (void)h, (void)m, (void)i, (void)t;
    printf("  sendcallback %s: %s\n", what, cur());
}
static LRESULT CALLBACK H(int c, WPARAM w, LPARAM l)
{
    CWPSTRUCT *s = (void *)l;
    if (s->message == WM_USER) printf("  hook %s: %s\n", what, cur());
    return CallNextHookEx(0, c, w, l);
}
static BOOL CALLBACK E(HWND h, LPARAM l)
{
    (void)h, (void)l;
    printf("  enum %s: %s\n", what, cur());
    return 0;
}
static DWORD WINAPI th(void *p)
{
    ULONG_PTR c;
    ActivateActCtx(cx[2], &c);
    SendMessageA(p, WM_USER, 1, 0);
    DeactivateActCtx(0, c);
    return 0;
}
static void pump(int ms)
{
    DWORD t = GetTickCount();
    MSG m;
    while (GetTickCount() - t < (DWORD)ms) {
        while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m);
        Sleep(5);
    }
}
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    char f[2][260];
    for (int i = 0; i < 2; i++) {
        GetTempPathA(260, f[i]);
        sprintf(f[i] + strlen(f[i]), "w4ac%d.manifest", i);
        FILE *o = fopen(f[i], "w");
        fprintf(o,
                "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><assembly "
                "xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\"><assemblyIdentity "
                "type=\"win32\" name=\"w4.t%d\" version=\"1.0.0.0\"/></assembly>",
                i);
        fclose(o);
        ACTCTXA a = {.cbSize = sizeof a};
        a.lpSource = f[i];
        cx[i + 1] = CreateActCtxA(&a);
        printf("ctx %d\n", cx[i + 1] != INVALID_HANDLE_VALUE);
    }
    WNDCLASSA c = {0};
    c.lpfnWndProc = P;
    c.lpszClassName = "acw";
    RegisterClassA(&c);
    HWND w[3];
    ULONG_PTR k;
    DLGTEMPLATE dt[2] = {0};
    dt[0].style = WS_POPUP;
    dt[0].cx = dt[0].cy = 50;
    for (int i = 0; i < 3; i++) {
        static const char *n[] = {"none", "A", "B"};
        printf("window made under %s\n", n[i]);
        if (i) ActivateActCtx(cx[i], &k);
        what = "create";
        w[i] = CreateWindowA("acw", "", WS_POPUP, 0, 0, 50, 50, 0, 0, 0, 0);
        HWND d = CreateDialogIndirectParamA(0, dt, 0, D, 0);
        if (i) DeactivateActCtx(0, k);
        what = "send";
        SendMessageA(w[i], WM_USER, 0, 0);
        SendMessageA(d, WM_USER, 0, 0);
        ActivateActCtx(cx[1], &k);
        what = "send under A";
        SendMessageA(w[i], WM_USER, 0, 0);
        SendMessageA(d, WM_USER, 0, 0);
        printf("  after: %s\n", cur());
        what = "post under A";
        PostMessageA(w[i], WM_USER, 0, 0);
        MSG m;
        while (PeekMessageA(&m, w[i], WM_USER, WM_USER, 1)) DispatchMessageA(&m);
        HHOOK hh = SetWindowsHookExA(WH_CALLWNDPROC, H, 0, GetCurrentThreadId());
        what = "hook under A";
        SendMessageA(w[i], WM_USER, 0, 0);
        UnhookWindowsHookEx(hh);
        what = "callback under A";
        SendMessageCallbackA(w[i], WM_USER, 0, 0, S, 0);
        what = "enum under A";
        EnumThreadWindows(GetCurrentThreadId(), E, 0);
        what = "defered";
        CallWindowProcA(P, w[i], WM_USER, 0, 0);
        DeactivateActCtx(0, k);
        what = "timer";
        SetTimer(w[i], 1, 10, 0);
        SetTimer(w[i], 2, 10, T);
        pump(80);
        what = "thread";
        HANDLE t = CreateThread(0, 0, th, w[i], 0, 0);
        DWORD s = GetTickCount();
        while (WaitForSingleObject(t, 0) && GetTickCount() - s < 1000) pump(10);

        what = "subclass";
        old = (WNDPROC)SetWindowLongPtrA(w[i], GWLP_WNDPROC, (LONG_PTR)Q);
        SendMessageA(w[i], WM_USER, 0, 0);
        SetWindowLongPtrA(w[i], GWLP_WNDPROC, (LONG_PTR)old);
        what = "destroy under A";
        ActivateActCtx(cx[1], &k);
        DestroyWindow(w[i]);
        DestroyWindow(d);
        DeactivateActCtx(0, k);
        fflush(stdout);
    }
    for (int i = 0; i < 2; i++) DeleteFileA(f[i]);
    return 0;
}
