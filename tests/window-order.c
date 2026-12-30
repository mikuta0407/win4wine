/* GetWindow reads the window order from memory that the server shares. Create,
 * move, reparent and destroy windows at random, and compare GetWindow with the
 * lists of EnumWindows and EnumChildWindows, which ask the server. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define PARENTS 4
#define WINDOWS 40
static HWND parents[PARENTS], windows[WINDOWS], list[4000];
static int count, failures, compared;
#define CHECK(c, ...) do { if (!(c)) { printf("line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); failures++; } } while (0)

static BOOL CALLBACK add(HWND hwnd, LPARAM parent)
{
    if (count < 4000 && (!parent || GetAncestor(hwnd, GA_PARENT) == (HWND)parent)) list[count++] = hwnd;
    return TRUE;
}

static void compare_children(HWND parent)
{
    int i;
    count = 0;
    EnumChildWindows(parent, add, (LPARAM)parent);
    compared++;
    CHECK(GetWindow(parent, GW_CHILD) == (count ? list[0] : NULL), "first child of %p", parent);
    CHECK(GetTopWindow(parent) == (count ? list[0] : NULL), "top window of %p", parent);
    for (i = 0; i < count; i++)
    {
        CHECK(GetWindow(list[i], GW_HWNDNEXT) == (i + 1 < count ? list[i + 1] : NULL), "next of %d/%d", i, count);
        CHECK(GetWindow(list[i], GW_HWNDPREV) == (i ? list[i - 1] : NULL), "previous of %d/%d", i, count);
        CHECK(GetWindow(list[i], GW_HWNDFIRST) == list[0], "first of %d/%d", i, count);
        CHECK(GetWindow(list[i], GW_HWNDLAST) == list[count - 1], "last of %d/%d", i, count);
        CHECK(!GetWindow(list[i], GW_OWNER), "owner of a child");
    }
}

static BOOL is_mine(HWND hwnd)
{
    DWORD pid = 0;
    return GetWindowThreadProcessId(hwnd, &pid) && pid == GetCurrentProcessId() && GetPropW(hwnd, L"mine");
}

/* other programs may change the order at any time: compare our own ones */
static void compare_toplevels(void)
{
    HWND own[PARENTS + WINDOWS], hwnd;
    int i, n = 0, m = 0;

    count = 0;
    EnumWindows(add, 0);
    for (i = 0; i < count; i++)
        if (n < PARENTS + WINDOWS && is_mine(list[i])) own[n++] = list[i];
    for (hwnd = GetWindow(GetDesktopWindow(), GW_CHILD), i = 0; hwnd && i < 4000; hwnd = GetWindow(hwnd, GW_HWNDNEXT), i++)
        if (is_mine(hwnd))
        {
            CHECK(m < n && own[m] == hwnd, "toplevel %d of %d", m, n);
            m++;
        }
    CHECK(m == n, "%d toplevels, not %d", m, n);
    compared++;
}

static HWND create(int seed)
{
    HWND parent = seed % 5 ? parents[seed % PARENTS] : NULL;
    HWND hwnd = CreateWindowExW(seed % 7 ? 0 : WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", L"w",
                                (parent ? WS_CHILD : WS_POPUP) | (seed % 3 && parent ? WS_VISIBLE : 0),
                                seed % 50, seed % 40, 60, 40, parent, NULL, NULL, NULL);
    CHECK(hwnd != NULL, "CreateWindow %lu", GetLastError());
    SetPropW(hwnd, L"mine", (HANDLE)1);
    return hwnd;
}

static DWORD CALLBACK other_thread(void *hwnd)
{
    HWND last = GetWindow(hwnd, GW_CHILD);
    while (last && GetWindow(last, GW_HWNDNEXT)) last = GetWindow(last, GW_HWNDNEXT);
    CHECK(last == GetWindow(GetWindow(hwnd, GW_CHILD), GW_HWNDLAST), "last child from another thread");
    return 0;
}

int wmain(int argc, WCHAR **argv)
{
    static const HWND places[] = {HWND_TOP, HWND_BOTTOM, HWND_TOPMOST, HWND_NOTOPMOST};
    HANDLE thread;
    HWND old, message;
    int i, j, n, rounds = argc > 1 ? _wtoi(argv[1]) : 3000;

    srand(argc > 2 ? _wtoi(argv[2]) : 1);
    for (i = 0; i < PARENTS; i++)
    {
        parents[i] = CreateWindowW(L"Static", L"p", i < 2 ? WS_POPUP : WS_CHILD, 0, 0, 200, 200,
                                   i < 2 ? NULL : parents[i - 2], NULL, NULL, NULL);
        SetPropW(parents[i], L"mine", (HANDLE)1);
    }
    CHECK(!GetWindow(parents[1], GW_CHILD) == !FindWindowExW(parents[1], NULL, NULL, NULL), "child of a new window");
    for (i = 0; i < WINDOWS; i++) windows[i] = create(rand());
    for (n = 0; n < rounds && failures < 10; n++)
    {
        i = rand() % WINDOWS; j = rand() % WINDOWS;
        switch (rand() % 6)
        {
        case 0:
            old = windows[i];
            DestroyWindow(old);
            SetLastError(0xdeadbeef);
            CHECK(!GetWindow(old, GW_HWNDNEXT) && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "destroyed: %lu", GetLastError());
            windows[i] = create(rand());
            break;
        case 1: case 2:
            SetWindowPos(windows[i], places[rand() % 4], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); break;
        case 3:
            if (i != j) SetWindowPos(windows[i], windows[j], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            break;
        case 4: SetParent(windows[i], rand() % 6 ? parents[rand() % PARENTS] : NULL); break;
        case 5: BringWindowToTop(windows[i]); break;
        }
        if (n % 4 == 0) for (i = 0; i < PARENTS; i++) compare_children(parents[i]);
        if (n % 40 == 0) compare_toplevels();
    }
    WaitForSingleObject(thread = CreateThread(NULL, 0, other_thread, parents[0], 0, NULL), 10000);
    CloseHandle(thread);

    message = CreateWindowW(L"Static", L"m", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    old = CreateWindowW(L"Static", L"m2", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    CHECK(GetWindow(old, GW_HWNDNEXT) == message && GetWindow(message, GW_HWNDPREV) == old, "message windows");
    CHECK(!GetWindow(GetDesktopWindow(), GW_HWNDNEXT) && !GetWindow(GetDesktopWindow(), GW_HWNDFIRST), "beside the desktop");

    old = GetWindow(parents[0], GW_CHILD);
    DestroyWindow(parents[0]);
    CHECK(!old || !IsWindow(old), "child of a destroyed window");
    CHECK(!GetWindow(parents[0], GW_CHILD) && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "destroyed parent");
    printf("%d lists compared\n%d failures\n", compared, failures);
    return !!failures;
}
