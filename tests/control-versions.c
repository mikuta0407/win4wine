/* control-versions: the answers of every common control to CCM_GETVERSION and CCM_SETVERSION (Wine
 * patch 0503).
 *   control-versions-test */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
int main()
{
    INITCOMMONCONTROLSEX x = {8, 0xffff};
    InitCommonControlsEx(&x);
    HWND f = CreateWindowW(L"Static", L"p", WS_OVERLAPPEDWINDOW, 0, 0, 300, 300, 0, 0, 0, 0);
    static const WCHAR *c[] = {L"Button",
                               L"Edit",
                               L"ComboBox",
                               L"ListBox",
                               L"ScrollBar",
                               L"Static",
                               L"ComboLBox",
                               L"ComboBoxEx32",
                               L"SysListView32",
                               L"SysTreeView32",
                               L"SysHeader32",
                               L"SysTabControl32",
                               L"ToolbarWindow32",
                               L"ReBarWindow32",
                               L"msctls_statusbar32",
                               L"msctls_progress32",
                               L"msctls_trackbar32",
                               L"msctls_updown32",
                               L"msctls_hotkey32",
                               L"tooltips_class32",
                               L"SysLink",
                               L"SysPager",
                               L"SysAnimate32",
                               L"SysMonthCal32",
                               L"SysDateTimePick32",
                               L"SysIPAddress32",
                               L"NativeFontCtl"};
    for (int i = 0; i < 27; i++) {
        HWND b = CreateWindowW(c[i], L"x", WS_CHILD, 0, 0, 90, 30, f, 0, 0, 0);
        printf("%ls %d:", c[i], !!b);
        if (b) {
            printf(" get %ld", (long)SendMessageW(b, CCM_GETVERSION, 0, 0));
            for (int v = 4; v < 8; v++)
                printf(" set%d %ld get %ld", v, (long)SendMessageW(b, CCM_SETVERSION, v, 0),
                       (long)SendMessageW(b, CCM_GETVERSION, 0, 0));
        }
        printf("\n");
    }
    return 0;
}
