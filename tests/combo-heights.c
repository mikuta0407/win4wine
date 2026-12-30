/* combo-heights: the WM_MEASUREITEM messages of combo and list boxes, and what their answers are
 * used for (Wine patch 0501).
 *   combo-heights-test */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
static int logs;
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_MEASUREITEM) {
        MEASUREITEMSTRUCT *d = (void *)l;
        if (logs)
            printf("  measure id %d item %d w %u h %u wp %d data %lx\n", d->CtlID, (int)d->itemID, d->itemWidth,
                   d->itemHeight, (int)w, (long)d->itemData);
        d->itemHeight = (int)d->itemID == -1 ? 17 : 23 + d->itemID;
        return 1;
    }
    return DefWindowProcW(h, m, w, l);
}
int main(void)
{
    INITCOMMONCONTROLSEX x = {8, ICC_USEREX_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&x);
    WNDCLASSW k = {0};
    k.lpfnWndProc = wp;
    k.lpszClassName = L"mit";
    RegisterClassW(&k);
    HWND f = CreateWindowExW(0, L"mit", L"mi", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, 0, 0, 0, 0);
    HFONT fn = GetStockObject(DEFAULT_GUI_FONT);
    const char *tn[] = {"", "simple", "dropdown", "list"};
    for (int t = 1; t < 4; t++)
        for (int o = 0; o < 2; o++)
            for (int s = 0; s < 2; s++) {
                printf("%s %s %s\n", tn[t], o ? "variable" : "fixed", s ? "strings" : "data");
                logs = 1;
                HWND b =
                    CreateWindowW(L"ComboBox", L"",
                                  WS_CHILD | WS_VISIBLE | WS_VSCROLL | t |
                                      (o ? CBS_OWNERDRAWVARIABLE : CBS_OWNERDRAWFIXED) | (s ? CBS_HASSTRINGS : 0),
                                  20, 20, 200, 120, f, (HMENU)55, 0, 0);
                printf(" created\n");
                SendMessageW(b, WM_SETFONT, (WPARAM)fn, 0);
                printf(" font set\n");
                for (int i = 0; i < 2; i++) SendMessageW(b, CB_ADDSTRING, 0, (LPARAM)L"Item");
                printf(" added\n");
                RECT r;
                GetWindowRect(b, &r);
                COMBOBOXINFO ci = {.cbSize = sizeof ci};
                GetComboBoxInfo(b, &ci);
                RECT l;
                GetWindowRect(ci.hwndList, &l);
                printf(" height -1: %ld 0: %ld 1: %ld list 0: %ld size %ldx%ld list %ldx%ld item %ld,%ld-%ld,%ld\n",
                       (long)SendMessageW(b, CB_GETITEMHEIGHT, -1, 0), (long)SendMessageW(b, CB_GETITEMHEIGHT, 0, 0),
                       (long)SendMessageW(b, CB_GETITEMHEIGHT, 1, 0), (long)SendMessageW(ci.hwndList, LB_GETITEMHEIGHT, 0, 0),
                       r.right - r.left, r.bottom - r.top, l.right - l.left, l.bottom - l.top, ci.rcItem.left,
                       ci.rcItem.top, ci.rcItem.right, ci.rcItem.bottom);
                logs = 0;
                DestroyWindow(b);
            }
    for (int o = 0; o < 2; o++) {
        printf("listbox %s\n", o ? "variable" : "fixed");
        logs = 1;
        HWND b =
            CreateWindowW(L"ListBox", L"", WS_CHILD | WS_VISIBLE | (o ? LBS_OWNERDRAWVARIABLE : LBS_OWNERDRAWFIXED),
                          20, 20, 200, 120, f, (HMENU)56, 0, 0);
        printf(" created\n");
        SendMessageW(b, WM_SETFONT, (WPARAM)fn, 0);
        printf(" font set\n");
        for (int i = 0; i < 2; i++) SendMessageW(b, LB_ADDSTRING, 0, (LPARAM)L"Item");
        RECT r;
        GetWindowRect(b, &r);
        printf(" height 0: %ld size %ldx%ld\n", (long)SendMessageW(b, LB_GETITEMHEIGHT, 0, 0), r.right - r.left,
               r.bottom - r.top);
        DestroyWindow(b);
    }
    return 0;
}
