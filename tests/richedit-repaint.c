/* What is repainted around a rich edit control (patch riched20-external-repaint):
 * - EM_SETRECT repaints all of the control, not only its text;
 * - a control that was created with a border has its parent repaint its place
 *   and one pixel around when its position changes.
 * Windows 7's WordPad needs both: it cuts the control to the page, moves the
 * page with EM_SETRECT, and its frame draws the space around the page.
 * Also runs on Windows 2000, XP and 7. Prints PASS or FAIL. */
#include <windows.h>
#include <richedit.h>
#include <stdio.h>

static HWND parent, edit;
static WNDPROC old_proc;
static HRGN painted, before, after;
static int failed;

static LRESULT CALLBACK parent_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK edit_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    HRGN region;
    LRESULT ret;

    if (message == WM_PAINT)  /* Wine may paint before the message returns */
    {
        region = CreateRectRgn(0, 0, 0, 0);
        GetUpdateRgn(window, region, FALSE);
        CombineRgn(painted, painted, region, RGN_OR);
        DeleteObject(region);
    }
    if (message == WM_WINDOWPOSCHANGING) GetUpdateRgn(parent, before, FALSE);
    ret = CallWindowProcW(old_proc, window, message, wparam, lparam);
    if (message == WM_WINDOWPOSCHANGING) GetUpdateRgn(parent, after, FALSE);
    return ret;
}

static void check(const char *name, HRGN region, int left, int top, int right, int bottom)
{
    HRGN expected = CreateRectRgn(left, top, right, bottom);
    RECT box;
    BOOL ok = EqualRgn(region, expected);

    GetRgnBox(region, &box);
    if (!ok) failed = 1;
    printf("  %s %s: (%ld,%ld)-(%ld,%ld), expected (%d,%d)-(%d,%d)\n", ok ? "ok  " : "FAIL", name,
           box.left, box.top, box.right, box.bottom, left, top, right, bottom);
    DeleteObject(expected);
}

static void clean(void)
{
    MSG msg;

    RedrawWindow(parent, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    RedrawWindow(parent, NULL, NULL, RDW_VALIDATE | RDW_ALLCHILDREN | RDW_NOFRAME);
    SetRectRgn(painted, 0, 0, 0, 0);
}

static void set_rect(int left)
{
    RECT rect, client;
    HRGN region = CreateRectRgn(0, 0, 0, 0);

    clean();
    SetRect(&rect, left, 20, 200, 150);
    SendMessageW(edit, EM_SETRECT, 0, (LPARAM)&rect);
    GetUpdateRgn(edit, region, FALSE);
    CombineRgn(region, region, painted, RGN_OR);
    GetClientRect(edit, &client);
    check("EM_SETRECT, the control", region, 0, 0, client.right, client.bottom);
    DeleteObject(region);
}

static void run(const WCHAR *class, DWORD style, DWORD ex_style, BOOL remove)
{
    parent = CreateWindowExW(0, L"rich edit parent", L"", WS_POPUP | WS_VISIBLE, 50, 50, 700, 500, NULL, NULL, NULL, NULL);
    edit = CreateWindowExW(ex_style, class, L"some text", style | WS_CHILD | WS_VISIBLE | ES_MULTILINE,
                           100, 120, 300, 200, parent, NULL, NULL, NULL);
    printf("%ls, style %lx, extended style %lx%s\n", class, (unsigned long)style, (unsigned long)ex_style,
           remove ? ", removed later" : "");
    if (!edit) { failed = 1; return; }
    if (remove)
    {
        SetWindowLongW(edit, GWL_EXSTYLE, 0);
        SetWindowPos(edit, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    old_proc = (WNDPROC)SetWindowLongW(edit, GWL_WNDPROC, (LONG)(LONG_PTR)edit_proc);
    set_rect(40);
    set_rect(40);
    set_rect(54);
    clean();
    SetWindowPos(edit, 0, 110, 140, 320, 230, SWP_NOZORDER | SWP_NOACTIVATE);
    check("before the move, the parent", before, 0, 0, 0, 0);
    if (style || ex_style) check("WM_WINDOWPOSCHANGING, the parent", after, 99, 119, 401, 321);
    else check("WM_WINDOWPOSCHANGING, the parent", after, 0, 0, 0, 0);
    DestroyWindow(parent);
}

int main(void)
{
    static const WCHAR *dlls[] = { L"riched20.dll", L"msftedit.dll" };
    static const WCHAR *classes[] = { L"RichEdit20W", L"RICHEDIT50W" };
    WNDCLASSW class = { .lpfnWndProc = parent_proc, .hInstance = GetModuleHandleW(NULL),
                        .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1), .lpszClassName = L"rich edit parent" };
    unsigned i;

    RegisterClassW(&class);
    painted = CreateRectRgn(0, 0, 0, 0);
    before = CreateRectRgn(0, 0, 0, 0);
    after = CreateRectRgn(0, 0, 0, 0);
    for (i = 0; i < 2; i++)
    {
        if (!LoadLibraryW(dlls[i])) { printf("%ls: none\n", dlls[i]); continue; }  /* Windows 2000 */
        run(classes[i], 0, 0, FALSE);
        run(classes[i], WS_BORDER, 0, FALSE);
        run(classes[i], 0, WS_EX_CLIENTEDGE, FALSE);
        run(classes[i], 0, WS_EX_CLIENTEDGE, TRUE);
    }
    puts(failed ? "FAIL" : "PASS");
    return failed;
}
