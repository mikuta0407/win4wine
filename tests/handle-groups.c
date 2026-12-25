/* Menu and DeferWindowPos handles come from the server in groups, and go back
 * later; windows without properties answer GetProp themselves. Neither must show:
 * a destroyed menu is gone at once, no two live objects share a handle, all handles
 * can be used up and come back, and properties set elsewhere are seen. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); failures++; } } while (0)

static int by_value(const void *a, const void *b)
{
    HMENU x = *(const HMENU *)a, y = *(const HMENU *)b;
    return x < y ? -1 : x > y;
}

static DWORD CALLBACK churn(void *arg)
{
    HMENU menus[50] = {0};
    unsigned int seed = (unsigned int)(ULONG_PTR)arg, i;

    for (i = 0; i < 20000; i++)
    {
        unsigned int n = (seed = seed * 1103515245 + 12345) / 65536 % 50;
        if (menus[n])
        {
            CHECK(GetMenuItemCount(menus[n]) == 1 && GetMenuItemID(menus[n], 0) == n + 1, "menu %u of another", n);
            CHECK(DestroyMenu(menus[n]), "DestroyMenu %lu", GetLastError());
            menus[n] = NULL;
        }
        else
        {
            menus[n] = i & 1 ? CreateMenu() : CreatePopupMenu();
            CHECK(menus[n] && GetMenuItemCount(menus[n]) == 0, "new menu %p is not empty", menus[n]);
            AppendMenuW(menus[n], MF_STRING, n + 1, L"x");
        }
    }
    for (i = 0; i < 50; i++) if (menus[i]) DestroyMenu(menus[i]);
    return 0;
}

static DWORD CALLBACK set_prop(void *hwnd) { return SetPropW(hwnd, L"Win4WineOther", (HANDLE)5); }

static void props(HWND hwnd, const WCHAR *exe)
{
    PROCESS_INFORMATION info;
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    WCHAR line[600], name[40];
    HANDLE thread;
    ATOM atom = GlobalAddAtomW(L"Win4WineProp");

    CHECK(!GetPropW(hwnd, L"Win4WineProp"), "a property");
    CHECK(!GetPropW(hwnd, (const WCHAR *)(ULONG_PTR)atom), "a property by atom");
    swprintf(name, 40, L"Win4WineNone%lu", GetTickCount());
    SetLastError(0xdeadbeef);
    CHECK(!GetPropW(hwnd, name), "a property nobody named");
    CHECK(GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu", GetLastError());
    SetLastError(0xdeadbeef);
    CHECK(!GetPropW(hwnd, L"Win4WineProp") && GetLastError() == 0xdeadbeef, "error %lu for an atom", GetLastError());

    CloseHandle(thread = CreateThread(NULL, 0, set_prop, hwnd, 0, NULL));
    for (int i = 0; i < 100 && !GetPropW(hwnd, L"Win4WineOther"); i++) Sleep(10);
    CHECK(GetPropW(hwnd, L"Win4WineOther") == (HANDLE)5, "property of another thread");
    CHECK(!GetPropW(hwnd, L"Win4WineProp"), "still none");

    swprintf(line, 600, L"\"%ls\" set %lu", exe, (DWORD)(ULONG_PTR)hwnd);
    if (CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &info))
    {
        WaitForSingleObject(info.hProcess, 20000);
        CHECK(GetPropW(hwnd, L"Win4WineProp") == (HANDLE)7, "property of another process");
        CHECK(RemovePropW(hwnd, L"Win4WineProp") == (HANDLE)7 && !GetPropW(hwnd, L"Win4WineProp"), "removed");
        CloseHandle(info.hProcess); CloseHandle(info.hThread);
    }
    else CHECK(0, "no second process");
    GlobalDeleteAtom(atom);
}

int wmain(int argc, WCHAR **argv)
{
    static HMENU all[70000];
    HANDLE threads[6];
    WCHAR exe[MAX_PATH];
    HWND hwnd, hwnd2;
    HMENU menu, sub;
    HDWP dwp;
    RECT rect;
    int i, n, again;

    if (argc > 2) return !SetPropW((HWND)(ULONG_PTR)wcstoul(argv[2], NULL, 10), L"Win4WineProp", (HANDLE)7);
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    hwnd = CreateWindowW(L"Static", L"a", WS_OVERLAPPEDWINDOW, 0, 0, 300, 300, NULL, NULL, NULL, NULL);
    hwnd2 = CreateWindowW(L"Static", L"b", WS_CHILD, 0, 0, 10, 10, hwnd, NULL, NULL, NULL);
    props(hwnd, exe);
    props(hwnd2, exe);

    for (i = 0; i < 200; i++)
    {
        menu = CreateMenu();
        sub = CreatePopupMenu();
        CHECK(menu && sub && menu != sub && IsMenu(menu) && IsMenu(sub), "new menus");
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)sub, L"sub");
        CHECK(DestroyMenu(menu), "DestroyMenu");
        CHECK(!IsMenu(menu) && !IsMenu(sub), "menus that are gone");
        CHECK(!DestroyMenu(menu) && !DestroyMenu(sub), "destroyed twice");
        dwp = BeginDeferWindowPos(1);
        CHECK(dwp && !IsMenu((HMENU)dwp), "dwp");
        dwp = DeferWindowPos(dwp, hwnd2, NULL, i, i, 10, 10, SWP_NOZORDER);
        CHECK(dwp && EndDeferWindowPos(dwp), "EndDeferWindowPos");
        GetWindowRect(hwnd2, &rect); MapWindowPoints(NULL, hwnd, (POINT *)&rect, 2);
        CHECK(rect.left == i && rect.top == i, "at %ld,%ld", rect.left, rect.top);
    }
    for (i = 0; i < 6; i++) threads[i] = CreateThread(NULL, 0, churn, (void *)(ULONG_PTR)(i + 1), 0, NULL);
    WaitForMultipleObjects(6, threads, TRUE, INFINITE);

    /* a tenth of what there is, then again: nothing leaks */
    for (again = 0; again < 25; again++)
    {
        for (n = 0; n < 3000 && (all[n] = CreateMenu()); n++) ;
        CHECK(n == 3000, "round %d: only %d menus", again, n);
        qsort(all, n, sizeof(*all), by_value);
        for (i = 1; i < n; i++) if (all[i] == all[i - 1]) { CHECK(0, "handle twice"); break; }
        for (i = 0; i < n; i++) DestroyMenu(all[i]);
        if (failures) break;
    }
    DestroyWindow(hwnd);
    printf("%d failures\n", failures);
    return !!failures;
}
