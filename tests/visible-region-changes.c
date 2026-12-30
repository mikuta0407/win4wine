/* The visible region of a window's DC after each kind of change of the windows
 * around it. win32u keeps the server's answer between two paints; BeginPaint must
 * not use one from before the change. A second process moves a child of ours. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int failed;
static HWND parent, target, sibling;

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

/* client coordinates, as BeginPaint's DC has it */
static HRGN painted(HWND hwnd)
{
    HRGN rgn = CreateRectRgn(0, 0, 0, 0);
    POINT pt = {0, 0};
    PAINTSTRUCT ps;
    HDC hdc;

    InvalidateRect(hwnd, NULL, FALSE);
    hdc = BeginPaint(hwnd, &ps);
    GetRandomRgn(hdc, rgn, 4 /* SYSRGN */);
    EndPaint(hwnd, &ps);
    ClientToScreen(hwnd, &pt);
    OffsetRgn(rgn, -pt.x, -pt.y);
    return rgn;
}

static void check(const char *name, HWND hwnd, RECT whole, const RECT *hole)
{
    HRGN expect = CreateRectRgnIndirect(&whole), got = painted(hwnd), again = painted(hwnd);
    RECT box;

    if (hole)
    {
        HRGN cut = CreateRectRgnIndirect(hole);
        CombineRgn(expect, expect, cut, RGN_DIFF);
        DeleteObject(cut);
    }
    if (!EqualRgn(expect, got) || !EqualRgn(expect, again))
    {
        GetRgnBox(got, &box);
        printf("%s: wrong, box %ld,%ld-%ld,%ld\n", name, box.left, box.top, box.right, box.bottom);
        failed++;
    }
    else printf("%s: ok\n", name);
    DeleteObject(expect);
    DeleteObject(got);
    DeleteObject(again);
}

static HWND create(HWND owner, DWORD style, int x, int y, int cx, int cy)
{
    return CreateWindowW(L"visible-region", NULL, WS_VISIBLE | style, x, y, cx, cy, owner, NULL, NULL, NULL);
}

static void wait_process(PROCESS_INFORMATION *info)
{
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &info->hProcess, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_PAINT) ValidateRect(msg.hwnd, NULL); else DispatchMessageW(&msg); }
}

/* the other process: a child window in ours, moved while the first process looks */
static int other(HWND target, HANDLE step, HANDLE done)
{
    HWND child = create(target, WS_CHILD, 10, 10, 20, 20);
    MSG msg;
    int i;

    for (i = 0; i < 3; i++)
    {
        SetEvent(done);
        while (MsgWaitForMultipleObjects(1, &step, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        if (i == 0) SetWindowPos(child, 0, 40, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (i == 1) DestroyWindow(child);
    }
    return 0;
}

static void wait_event(HANDLE event)
{
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &event, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_PAINT) ValidateRect(msg.hwnd, NULL); else DispatchMessageW(&msg); }
}

int main(int argc, char **argv)
{
    WNDCLASSW cls = {0};
    RECT all = {0, 0, 100, 100}, hole = {20, 20, 50, 50}, moved = {30, 40, 60, 70};
    RECT foreign = {10, 10, 30, 30}, foreign_moved = {40, 40, 60, 60};
    HWND child, top2;

    cls.lpfnWndProc = proc;
    cls.lpszClassName = L"visible-region";
    RegisterClassW(&cls);
    if (argc == 4)
        return other((HWND)(LONG_PTR)atoi(argv[1]), (HANDLE)(LONG_PTR)atoi(argv[2]), (HANDLE)(LONG_PTR)atoi(argv[3]));

    parent = create(NULL, WS_POPUP, 100, 100, 300, 300);
    target = create(parent, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 50, 50, 100, 100);
    check("alone", target, all, NULL);
    child = create(target, WS_CHILD, 20, 20, 30, 30);
    check("child created", target, all, &hole);
    SetWindowPos(child, 0, 30, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    check("child moved", target, all, &moved);
    ShowWindow(child, SW_HIDE);
    check("child hidden", target, all, NULL);
    SetWindowLongW(child, GWL_STYLE, WS_CHILD | WS_VISIBLE);
    check("child shown by its style", target, all, &moved);
    SetWindowLongW(target, GWL_STYLE, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS);
    check("no WS_CLIPCHILDREN", target, all, NULL);
    SetWindowLongW(target, GWL_STYLE, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
    check("WS_CLIPCHILDREN again", target, all, &moved);
    SetWindowLongW(child, GWL_EXSTYLE, WS_EX_TRANSPARENT);
    check("child transparent", target, all, NULL);
    SetWindowLongW(child, GWL_EXSTYLE, 0);
    check("child opaque", target, all, &moved);
    SetWindowRgn(child, CreateRectRgn(0, 0, 10, 10), FALSE);
    {
        RECT part = {30, 40, 40, 50};
        check("child with a region", target, all, &part);
    }
    SetWindowRgn(child, NULL, FALSE);
    check("child without a region", target, all, &moved);
    top2 = create(NULL, WS_POPUP, 500, 100, 100, 100);
    SetParent(child, top2);
    check("child moved to another parent", target, all, NULL);
    SetParent(child, target);
    check("child back", target, all, &moved);
    DestroyWindow(child);
    check("child destroyed", target, all, NULL);

    sibling = create(parent, WS_CHILD | WS_CLIPSIBLINGS, 70, 70, 30, 30);
    check("sibling below", target, all, NULL);
    SetWindowPos(sibling, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
    check("sibling above", target, all, &hole);
    ShowWindow(sibling, SW_HIDE);
    check("sibling hidden", target, all, NULL);

    SetWindowPos(target, 0, 250, 50, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    {
        RECT cut = {0, 0, 50, 100};
        check("moved out of the parent in part", target, cut, NULL);
        SetWindowPos(parent, 0, 0, 0, 350, 300, SWP_NOMOVE | SWP_NOZORDER);
        check("parent larger", target, all, NULL);
        SetWindowPos(parent, 0, 120, 130, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        check("parent moved", target, all, NULL);
    }

    {
        SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
        HANDLE step = CreateEventW(&sa, FALSE, FALSE, NULL), done = CreateEventW(&sa, FALSE, FALSE, NULL);
        STARTUPINFOA si = {.cb = sizeof(si)};
        PROCESS_INFORMATION info;
        char path[MAX_PATH], cmd[MAX_PATH + 64];

        GetModuleFileNameA(NULL, path, sizeof(path));
        sprintf(cmd, "\"%s\" %d %d %d", path, (int)(LONG_PTR)target, (int)(LONG_PTR)step, (int)(LONG_PTR)done);
        if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &info)) return 1;
        wait_event(done);
        check("other process's child", target, all, &foreign);
        SetEvent(step);
        wait_event(done);
        check("other process's child moved", target, all, &foreign_moved);
        SetEvent(step);
        wait_event(done);
        check("other process's child destroyed", target, all, NULL);
        SetEvent(step);
        wait_process(&info);
    }
    printf("%d wrong\n", failed);
    return failed != 0;
}
