/* The reference for the Qt style (qt/): real Win32 controls, as Wine draws
 * them in the prefix, at the places in qt-style-items.h. A screenshot of the
 * window is compared with qt-style-gallery's by tests/qt_style.py.
 * Usage: qt-style-reference [menu | hover | open]
 * menu: a drop-down menu; hover: the pointer on the menu bar; open: a menu
 * opened from the menu bar */
#include <windows.h>
#include <commctrl.h>
#include <string.h>
#include "qt-style-items.h"

enum { PUSH, CHECK, RADIO, EDIT, COMBO, COMBOEDIT, SPIN, GROUP, LABEL, PROGRESS, SCROLL, SLIDER,
       TABS, LIST, TREE, TABLE, MULTILINE };
static HFONT font;
static HWND window;

static HWND child(const char *class, const char *text, DWORD style, DWORD ex, int x, int y, int w, int h)
{
    HWND hwnd = CreateWindowExA(ex, class, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, window, NULL,
                                GetModuleHandleW(NULL), NULL);
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)font, FALSE);
    return hwnd;
}

static void add(int kind, int x, int y, int w, int h, const char *text, int flags)
{
    DWORD off = flags & F_DISABLED ? WS_DISABLED : 0;
    HWND hwnd;
    int i;
    char crlf[256], *out = crlf;

    switch (kind)
    {
    case PUSH:
        hwnd = child("Button", text, off | (flags & F_DEFAULT ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON), 0, x, y, w, h);
        if (flags & F_PRESSED) SendMessageW(hwnd, BM_SETSTATE, TRUE, 0);
        break;
    case CHECK:
        hwnd = child("Button", text, off | BS_AUTO3STATE, 0, x, y, w, h);
        SendMessageW(hwnd, BM_SETCHECK, flags & F_PARTIAL ? BST_INDETERMINATE : !!(flags & F_CHECKED), 0);
        if (flags & F_PRESSED) SendMessageW(hwnd, BM_SETSTATE, TRUE, 0);
        break;
    case RADIO:
        hwnd = child("Button", text, off | BS_RADIOBUTTON, 0, x, y, w, h);
        SendMessageW(hwnd, BM_SETCHECK, !!(flags & F_CHECKED), 0);
        if (flags & F_PRESSED) SendMessageW(hwnd, BM_SETSTATE, TRUE, 0);
        break;
    case EDIT:
        child("Edit", text, off | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, x, y, w, h);
        break;
    case MULTILINE:
        for (; *text; text++) { if (*text == '\n') *out++ = '\r'; *out++ = *text; }
        *out = 0;
        child("Edit", crlf, ES_MULTILINE | WS_VSCROLL | WS_HSCROLL, WS_EX_CLIENTEDGE, x, y, w, h);
        break;
    case COMBO:
    case COMBOEDIT:
        hwnd = child("ComboBox", "", off | (kind == COMBO ? CBS_DROPDOWNLIST : CBS_DROPDOWN), 0, x, y, w, 120);
        SendMessageA(hwnd, CB_ADDSTRING, 0, (LPARAM)text);
        SendMessageA(hwnd, CB_SETCURSEL, 0, 0);
        if (kind == COMBOEDIT) SendMessageA(hwnd, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
        break;
    case SPIN:
        hwnd = child("Edit", text, off, WS_EX_CLIENTEDGE, x, y, w, h);
        child(UPDOWN_CLASSA, "", off | UDS_ALIGNRIGHT, 0, 0, 0, 0, 0);
        SendMessageW(GetWindow(hwnd, GW_HWNDLAST), UDM_SETBUDDY, (WPARAM)hwnd, 0);
        SendMessageW(GetWindow(hwnd, GW_HWNDLAST), UDM_SETRANGE32, 0, 100);
        break;
    case GROUP: child("Button", text, BS_GROUPBOX, 0, x, y, w, h); break;
    case LABEL: child("Static", text, off, 0, x, y, w, h); break;
    case PROGRESS:
        hwnd = child(PROGRESS_CLASSA, "", 0, 0, x, y, w, h);
        SendMessageW(hwnd, PBM_SETPOS, 60, 0);
        break;
    case SCROLL:
        hwnd = child("ScrollBar", "", off | (flags & F_VERTICAL ? SBS_VERT : SBS_HORZ), 0, x, y, w, h);
        SetScrollRange(hwnd, SB_CTL, 0, 100, FALSE);
        {
            SCROLLINFO info = {sizeof(info), SIF_ALL, 0, 109, 10, 30, 0};
            SetScrollInfo(hwnd, SB_CTL, &info, TRUE);
        }
        if (off) EnableScrollBar(hwnd, SB_CTL, ESB_DISABLE_BOTH);
        break;
    case SLIDER:
        hwnd = child(TRACKBAR_CLASSA, "", TBS_AUTOTICKS, 0, x, y, w, h);
        SendMessageW(hwnd, TBM_SETRANGE, FALSE, MAKELPARAM(0, 10));
        SendMessageW(hwnd, TBM_SETPOS, TRUE, 3);
        break;
    case TABS:
        hwnd = child(WC_TABCONTROLA, "", WS_CLIPSIBLINGS, 0, x, y, w, h);
        for (i = 0; i < 3; i++)
        {
            static char *names[] = {"General", "Sharing", "Security"};
            TCITEMA item = {.mask = TCIF_TEXT, .pszText = names[i]};
            SendMessageA(hwnd, TCM_INSERTITEMA, i, (LPARAM)&item);
        }
        break;
    case LIST:
        hwnd = child("ListBox", "", LBS_NOINTEGRALHEIGHT | WS_VSCROLL, WS_EX_CLIENTEDGE, x, y, w, h);
        for (i = 0; i < 20; i++)
        {
            char name[16];
            wsprintfA(name, "Item %d", i + 1);
            SendMessageA(hwnd, LB_ADDSTRING, 0, (LPARAM)name);
        }
        break;
    case TREE:
        hwnd = child(WC_TREEVIEWA, "", TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT, WS_EX_CLIENTEDGE, x, y, w, h);
        {
            TVINSERTSTRUCTA node = {.hInsertAfter = TVI_LAST, .item = {.mask = TVIF_TEXT | TVIF_STATE,
                                    .state = TVIS_EXPANDED, .stateMask = TVIS_EXPANDED, .pszText = "Desktop"}};
            HTREEITEM root = (HTREEITEM)SendMessageA(hwnd, TVM_INSERTITEMA, 0, (LPARAM)&node), sub;
            node.hParent = root; node.item.pszText = "Documents"; node.item.state = 0;
            sub = (HTREEITEM)SendMessageA(hwnd, TVM_INSERTITEMA, 0, (LPARAM)&node);
            node.item.pszText = "Computer";
            SendMessageA(hwnd, TVM_INSERTITEMA, 0, (LPARAM)&node);
            node.hParent = sub; node.item.pszText = "Letters";
            SendMessageA(hwnd, TVM_INSERTITEMA, 0, (LPARAM)&node);
            SendMessageA(hwnd, TVM_EXPAND, TVE_EXPAND, (LPARAM)root);
        }
        break;
    case TABLE:
        hwnd = child(WC_LISTVIEWA, "", LVS_REPORT, WS_EX_CLIENTEDGE, x, y, w, h);
        for (i = 0; i < 2; i++)
        {
            LVCOLUMNA column = {.mask = LVCF_TEXT | LVCF_WIDTH, .cx = 100, .pszText = i ? "Size" : "Name"};
            SendMessageA(hwnd, LVM_INSERTCOLUMNA, i, (LPARAM)&column);
        }
        for (i = 0; i < 2; i++)
        {
            LVITEMA item = {.mask = LVIF_TEXT, .iItem = i, .pszText = i ? "second.txt" : "first.txt"};
            SendMessageA(hwnd, LVM_INSERTITEMA, 0, (LPARAM)&item);
            item.iSubItem = 1; item.pszText = i ? "2 KB" : "1 KB";
            SendMessageA(hwnd, LVM_SETITEMTEXTA, i, (LPARAM)&item);
        }
        break;
    }
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DESTROY) PostQuitMessage(0);
    if (msg == WM_TIMER && wp == 1)
    {
        HMENU menu = GetSubMenu(GetMenu(hwnd), 0);
        KillTimer(hwnd, 1);
        if (wcsstr(GetCommandLineW(), L"hover")) { SetCursorPos(42, 9); return 0; }
        if (wcsstr(GetCommandLineW(), L"open")) { PostMessageW(hwnd, WM_SYSCOMMAND, SC_KEYMENU, 'f'); return 0; }
        SetTimer(hwnd, 2, 300, NULL);
        TrackPopupMenu(menu, 0, 100, 100, 0, hwnd, NULL);
    }
    if (msg == WM_TIMER && wp == 2)
    {
        int i;
        KillTimer(hwnd, 2);
        for (i = 0; i < 2; i++) PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, 0);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *args, int show)
{
    WNDCLASSW class = {.lpfnWndProc = proc, .hInstance = instance, .hCursor = LoadCursorW(NULL, (WCHAR *)IDC_ARROW),
                       .hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1), .lpszClassName = L"QtStyleReference"};
    NONCLIENTMETRICSW metrics = {.cbSize = sizeof(metrics)};
    INITCOMMONCONTROLSEX init = {sizeof(init), 0xffff};
    BOOL menu = args && *args;
    MSG msg;

    (void)previous; (void)show;
    InitCommonControlsEx(&init);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    font = CreateFontIndirectW(&metrics.lfMessageFont);
    RegisterClassW(&class);
    window = CreateWindowExW(0, class.lpszClassName, L"Reference", WS_POPUP, 0, 0, GALLERY_WIDTH, GALLERY_HEIGHT,
                             NULL, NULL, instance, NULL);
    if (menu)
    {
        HMENU bar = CreateMenu(), file = CreatePopupMenu(), recent = CreatePopupMenu();
        AppendMenuA(recent, 0, 9, "One");
        AppendMenuA(file, 0, 1, "&New\tCtrl+N");
        AppendMenuA(file, 0, 2, "&Open...\tCtrl+O");
        AppendMenuA(file, MF_GRAYED, 3, "&Save\tCtrl+S");
        AppendMenuA(file, MF_SEPARATOR, 0, NULL);
        AppendMenuA(file, MF_CHECKED, 4, "&Word Wrap");
        AppendMenuA(file, MF_CHECKED | MF_GRAYED, 8, "Checked, disabled");
        AppendMenuA(file, 0, 6, "Radio");
        CheckMenuRadioItem(file, 6, 6, 6, MF_BYCOMMAND);
        AppendMenuA(file, MF_POPUP, (UINT_PTR)recent, "&Recent");
        AppendMenuA(file, MF_SEPARATOR, 0, NULL);
        AppendMenuA(file, 0, 5, "E&xit");
        AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File");
        AppendMenuA(bar, 0, 10, "&Edit");
        AppendMenuA(bar, MF_GRAYED, 11, "&View");
        SetMenu(window, bar);
        SetTimer(window, 1, 500, NULL);
    }
    else
    {
#define ITEM(kind, x, y, w, h, text, flags) add(kind, x, y, w, h, text, flags);
        GALLERY_ITEMS
#undef ITEM
    }
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
