/* A program opens folders in the shell with ShellExecute: by path, by name
 * ("::{...}"), with the explore verb and by item list. A folder window must come
 * each time (the program closes it again). Close other folder windows before. */
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <locale.h>
#include <stdio.h>

static int windows_shown, failures;

static BOOL CALLBACK count_window(HWND hwnd, LPARAM lparam)
{
    WCHAR name[64], title[100];

    (void)lparam;
    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, name, 64)) return TRUE;
    if (lstrcmpW(name, L"CabinetWClass") && lstrcmpW(name, L"ExploreWClass")) return TRUE;
    windows_shown++;
    GetWindowTextW(hwnd, title, 100);
    printf("  %ls '%ls'%s\n", name, title, IsZoomed(hwnd) ? " maximized" : "");
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}

static void check(const char *what, INT_PTR result)
{
    Sleep(1800);
    windows_shown = 0;
    EnumWindows(count_window, 0);
    if (result <= 32 || windows_shown != 1) failures++;
    printf("%s %s: %d, %d windows\n", result > 32 && windows_shown == 1 ? "PASS" : "FAIL", what, (int)result, windows_shown);
    Sleep(500);
}

int main(void)
{
    static const int lists[] = { CSIDL_CONTROLS, CSIDL_DRIVES, CSIDL_WINDOWS };
    SHELLEXECUTEINFOW info = { .cbSize = sizeof(info) };
    LPITEMIDLIST list;
    char what[40];

    setlocale(LC_ALL, "");
    setvbuf(stdout, NULL, _IONBF, 0);
    CoInitialize(NULL);
    check("path", (INT_PTR)ShellExecuteW(0, NULL, L"C:\\windows", NULL, NULL, SW_SHOWNORMAL));
    check("path with a space", (INT_PTR)ShellExecuteW(0, L"open", L"C:\\Program Files\\", NULL, NULL, SW_SHOWNORMAL));
    check("name", (INT_PTR)ShellExecuteW(0, NULL,
          L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\::{21EC2020-3AEA-1069-A2DD-08002B30309D}", NULL, NULL, SW_SHOWNORMAL));
    check("explore", (INT_PTR)ShellExecuteW(0, L"explore", L"C:\\windows", NULL, NULL, SW_SHOWNORMAL));
    for (int i = 0; i < 3; i++)
    {
        SHGetSpecialFolderLocation(0, lists[i], &list);
        info.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_NO_UI;
        info.lpIDList = list;
        info.nShow = SW_SHOWNORMAL;
        ShellExecuteExW(&info);
        sprintf(what, "item list %d", lists[i]);
        check(what, (INT_PTR)info.hInstApp);
        CoTaskMemFree(list);
    }
    printf("%d failures\n", failures);
    return failures != 0;
}
