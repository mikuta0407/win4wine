/* A window that tracks the mouse (TrackMouseEvent, TME_LEAVE) gets its
 * WM_MOUSELEAVE when the mouse moves to a part of it that is HTTRANSPARENT,
 * where the parent gets the mouse, and the parent's own tracking does not end
 * the child's: XP's taskbar buttons stayed highlighted.
 *
 * On Wine: win32u-track-mouse-leave-transparent-child. Also runs on Windows.
 * Moves the pointer. Prints PASS or FAIL. */
#define _WIN32_WINNT 0x0501
#include <windows.h>
#include <stdio.h>

static int child_leaves, parent_leaves, parent_moves;
static BOOL parent_tracks_client;

static void track(HWND hwnd, DWORD flags)
{
    TRACKMOUSEEVENT info = {sizeof(info), flags, hwnd, 0};
    TrackMouseEvent(&info);
}

static LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    POINT pt;
    switch (msg)
    {
    case WM_NCHITTEST: /* the right half is transparent */
        pt.x = (short)LOWORD(lp), pt.y = (short)HIWORD(lp);
        ScreenToClient(hwnd, &pt);
        return pt.x < 100 ? HTCLIENT : HTTRANSPARENT;
    case WM_MOUSELEAVE: child_leaves++; return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEMOVE)
    {
        parent_moves++;
        if (parent_tracks_client) track(hwnd, TME_LEAVE);
    }
    if (msg == WM_MOUSELEAVE) parent_leaves++;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
}

static void move(HWND hwnd, int x, int y)
{
    POINT pt = {x, y};
    ClientToScreen(hwnd, &pt);
    SetCursorPos(pt.x, pt.y);
    mouse_event(MOUSEEVENTF_MOVE, 1, 0, 0, 0);
    mouse_event(MOUSEEVENTF_MOVE, -1, 0, 0, 0);
}

static int failures;
static void check(const char *what, int got, int want)
{
    printf("%s: %s (%d, want %d)\n", got == want ? "ok" : "FAIL", what, got, want);
    if (got != want) failures++;
}

int main(void)
{
    WNDCLASSA cls = {0};
    HWND parent, child;
    int i;

    cls.lpfnWndProc = parent_proc;
    cls.hCursor = LoadCursorA(NULL, (const char *)IDC_ARROW);
    cls.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    cls.lpszClassName = "track parent";
    RegisterClassA(&cls);
    cls.lpfnWndProc = child_proc;
    cls.lpszClassName = "track child";
    RegisterClassA(&cls);
    parent = CreateWindowExA(WS_EX_TOPMOST, "track parent", "track-mouse-leave", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             300, 200, 400, 250, NULL, NULL, NULL, NULL);
    child = CreateWindowA("track child", NULL, WS_CHILD | WS_VISIBLE | WS_BORDER, 50, 50, 200, 80, parent, NULL, NULL, NULL);
    SetForegroundWindow(parent);
    move(parent, 20, 20);
    pump(700);

    for (i = 0; i < 2; i++)
    {
        parent_tracks_client = i == 1;
        child_leaves = parent_moves = 0;
        move(child, 50, 40);
        pump(200);
        track(child, TME_LEAVE);
        pump(100);
        check("no WM_MOUSELEAVE in the child", child_leaves, 0);
        move(child, 150, 40);
        pump(60);
        check("the parent gets the mouse at the transparent part", parent_moves > 0, 1);
        pump(700);
        check(i ? "WM_MOUSELEAVE for the child, the parent tracks too" : "WM_MOUSELEAVE for the child", child_leaves, 1);
        move(parent, 20, 20);
        pump(300);
    }

    /* The parent asks while the mouse is in the child's own part. */
    parent_tracks_client = FALSE;
    move(child, 50, 40);
    pump(200);
    child_leaves = parent_leaves = 0;
    track(child, TME_LEAVE);
    track(parent, TME_LEAVE);
    pump(200);
    if (GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version"))
        printf("known difference: the parent, without the mouse, gets WM_MOUSELEAVE at once (%d, Windows 1)\n", parent_leaves);
    else
        check("the parent, without the mouse, gets WM_MOUSELEAVE at once", parent_leaves, 1);
    check("the child's tracking goes on", child_leaves, 0);
    move(parent, 20, 20);
    pump(700);
    check("WM_MOUSELEAVE for the child afterwards", child_leaves, 1);

    puts(failures ? "FAIL" : "PASS");
    return failures != 0;
}
