/*
 * list-add-items PREFIX: the time to add items to lists, a tree and a list box (patches comctl32-listview-tile-view,
 * win32u-scroll-bar-arrows-when-changed, uxtheme-external-open-theme-without-server). Saves what each looks like as
 * PREFIX-NAME.bmp, also after deleting, scrolling and resizing, so that two builds of Wine can be compared: the
 * pictures must be the same. Build as the other probes (tests/build.sh): list-add-items-test.exe.
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
static HWND w; static const char *prefix; static LARGE_INTEGER f, a, b;
static void pump(void){ MSG m; while (PeekMessageA(&m,0,0,0,PM_REMOVE)) DispatchMessageA(&m); }
static void grab(HWND h, const char *name)
{
    RECT r; HDC s, d; HBITMAP bm; BITMAPINFO bi = {.bmiHeader.biSize = sizeof(BITMAPINFOHEADER)}; void *bits; char fn[300]; FILE *o; BITMAPFILEHEADER fh = {.bfType = 0x4d42}; int cx, cy, i;
    for (i = 0; i < 20; i++) { pump(); Sleep(5); }
    GetWindowRect(h, &r); cx = r.right - r.left; cy = r.bottom - r.top;
    bi.bmiHeader.biWidth = cx; bi.bmiHeader.biHeight = cy; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    s = GetWindowDC(h); d = CreateCompatibleDC(s); bm = CreateDIBSection(d, &bi, 0, &bits, 0, 0); SelectObject(d, bm); BitBlt(d, 0,0,cx,cy, s, 0,0, SRCCOPY); GdiFlush();
    sprintf(fn, "%s-%s.bmp", prefix, name); o = fopen(fn, "wb"); fh.bfOffBits = 54; fh.bfSize = 54 + cx*cy*4; fwrite(&fh, 14, 1, o); fwrite(&bi, 40, 1, o); fwrite(bits, cx*cy*4, 1, o); fclose(o);
    DeleteDC(d); DeleteObject(bm); ReleaseDC(h, s);
}
static void list(const char *name, DWORD style, int view, int cols, int n, int del, int vary)
{
    HWND h = CreateWindowExA(WS_EX_CLIENTEDGE, WC_LISTVIEWA, "", WS_CHILD|WS_VISIBLE|LVS_AUTOARRANGE|style, 10, 10, 420, 320, w, 0, 0, 0); int i; char t[80]; LVITEMA it = {.mask = LVIF_TEXT}; LVCOLUMNA c = {.mask = LVCF_TEXT|LVCF_WIDTH};
    HIMAGELIST big = ImageList_Create(32,32,ILC_COLOR32,1,1); ImageList_AddIcon(big, LoadIcon(0, IDI_INFORMATION)); SendMessageA(h, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)big);
    if (view >= 0) SendMessageA(h, 0x108e /* LVM_SETVIEW */, view, 0);
    for (i = 0; i < cols; i++) { c.pszText = "column"; c.cx = 120; SendMessageA(h, LVM_INSERTCOLUMNA, i, (LPARAM)&c); }
    pump(); QueryPerformanceCounter(&a);
    for (i = 0; i < n; i++) { sprintf(t, vary && !(i % 37) ? "a rather longer name %d" : "item %d", i); it.iItem = i; it.pszText = t; SendMessageA(h, LVM_INSERTITEMA, 0, (LPARAM)&it); }
    GdiFlush(); QueryPerformanceCounter(&b); printf("%-10s %4d items %8.1f ms\n", name, n, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); fflush(stdout);
    grab(h, name);
    if (del) { char nm[40]; for (i = 0; i < del; i++) SendMessageA(h, LVM_DELETEITEM, 0, 0); it.iItem = 0; it.pszText = "new"; SendMessageA(h, LVM_INSERTITEMA, 0, (LPARAM)&it); SendMessageA(h, LVM_SCROLL, 60, 40); sprintf(nm, "%s-del", name); grab(h, nm);
        SetWindowPos(h, 0, 0, 0, 300, 220, SWP_NOMOVE|SWP_NOZORDER); sprintf(nm, "%s-size", name); grab(h, nm); }
    DestroyWindow(h); pump();
}
int main(int argc, char **argv)
{
    HWND h; int i; char t[60]; INITCOMMONCONTROLSEX ic = {sizeof(ic), 0xffff}; WNDCLASSA c = {.hInstance = 0};
    setvbuf(stdout, 0, _IONBF, 0);
    if (argc < 2) return 2;
    prefix = argv[1]; InitCommonControlsEx(&ic); QueryPerformanceFrequency(&f);
    c.lpfnWndProc = DefWindowProcA; c.lpszClassName = "lvt"; c.hbrBackground = (HBRUSH)(COLOR_BTNFACE+1); RegisterClassA(&c);
    w = CreateWindowExA(WS_EX_TOPMOST, "lvt", "lv", WS_OVERLAPPEDWINDOW|WS_VISIBLE, 100, 60, 480, 400, 0, 0, 0, 0); for (i = 0; i < 30; i++) { pump(); Sleep(10); }
    list("report", LVS_REPORT, -1, 3, 1000, 990, 0);
    list("wide", LVS_REPORT, -1, 5, 200, 150, 0);
    list("nohead", LVS_REPORT|LVS_NOCOLUMNHEADER, -1, 3, 300, 295, 0);
    list("icon", LVS_ICON, -1, 0, 500, 490, 1);
    list("small", LVS_SMALLICON, -1, 0, 500, 480, 1);
    list("list", LVS_LIST, -1, 0, 1000, 950, 1);
    list("tile", LVS_ICON, 4, 0, 300, 290, 1);
    h = CreateWindowExA(WS_EX_CLIENTEDGE, WC_TREEVIEWA, "", WS_CHILD|WS_VISIBLE|TVS_HASLINES|TVS_HASBUTTONS|TVS_LINESATROOT, 10,10,420,320,w,0,0,0); pump();
    QueryPerformanceCounter(&a); for (i = 0; i < 1000; i++) { TVINSERTSTRUCTA tv = {.hInsertAfter = TVI_LAST}; sprintf(t, "node %d", i); tv.item.mask = TVIF_TEXT; tv.item.pszText = t; SendMessageA(h, TVM_INSERTITEMA, 0, (LPARAM)&tv); }
    QueryPerformanceCounter(&b); printf("%-10s %4d items %8.1f ms\n", "tree", 1000, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); grab(h, "tree"); DestroyWindow(h);
    h = CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "", WS_CHILD|WS_VISIBLE|WS_VSCROLL, 10,10,420,320,w,0,0,0); pump();
    QueryPerformanceCounter(&a); for (i = 0; i < 1000; i++) { sprintf(t, "line %d", i); SendMessageA(h, LB_ADDSTRING, 0, (LPARAM)t); }
    QueryPerformanceCounter(&b); printf("%-10s %4d items %8.1f ms\n", "listbox", 1000, (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); grab(h, "listbox"); DestroyWindow(h);
    return 0;
}
