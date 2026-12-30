/* List view icon positions set before the first paint (Wine patch comctl32-listview-early-positions).
 *
 * Windows 7's Desktop Icon Settings places its five icons three to a row
 * with LVM_SETITEMPOSITION right after adding them, before the list is
 * painted. On the Windows 7 reference machine the positions stay after the
 * window is shown and painted; Wine arranged every item over them at the
 * first paint. Prints each item's position before and after the paint and
 * PASS when they are the same. Runs on Windows too. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>

#define ITEMS 5

int main(void)
{
    POINT before[ITEMS], after;
    LVITEMA item = {0};
    HIMAGELIST images;
    DWORD end;
    HWND list;
    MSG msg;
    int i, failed = 0;

    InitCommonControls();
    list = CreateWindowExA(0, WC_LISTVIEWA, "", WS_OVERLAPPEDWINDOW | LVS_ICON | LVS_SINGLESEL, 100, 100, 420, 200,
                           NULL, NULL, NULL, NULL);
    if (!list)
    {
        printf("FAIL: no list view (%lu)\n", GetLastError());
        return 1;
    }
    images = ImageList_Create(32, 32, ILC_COLOR32 | ILC_MASK, ITEMS, 0);
    ImageList_AddIcon(images, LoadIconA(NULL, (LPCSTR)IDI_APPLICATION));
    SendMessageA(list, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)images);
    for (i = 0; i < ITEMS; i++)
    {
        char text[16];

        sprintf(text, "item %d", i);
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.iItem = i;
        item.pszText = text;
        SendMessageA(list, LVM_INSERTITEMA, 0, (LPARAM)&item);
    }
    /* as Desktop Icon Settings at 96 DPI: 100x75, three to a row */
    SendMessageA(list, LVM_SETICONSPACING, 0, MAKELPARAM(100, 75));
    for (i = 0; i < ITEMS; i++)
    {
        SendMessageA(list, LVM_SETITEMPOSITION, i, MAKELPARAM((i % 3) * 100 + 34, (i / 3) * 75));
        SendMessageA(list, LVM_GETITEMPOSITION, i, (LPARAM)&before[i]);
    }
    ShowWindow(list, SW_SHOW);
    UpdateWindow(list);
    end = GetTickCount() + 500;
    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(10);
    }
    for (i = 0; i < ITEMS; i++)
    {
        SendMessageA(list, LVM_GETITEMPOSITION, i, (LPARAM)&after);
        printf("item %d: %ld,%ld -> %ld,%ld\n", i, before[i].x, before[i].y, after.x, after.y);
        if (after.x != before[i].x || after.y != before[i].y) failed = 1;
    }
    DestroyWindow(list);
    ImageList_Destroy(images);
    printf("%s\n", failed ? "FAIL: the positions changed at the first paint" : "PASS");
    return failed;
}
