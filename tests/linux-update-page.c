/* The pages of "Linux Update" (session/linux-update-page.c) in a window of our
 * own, without Explorer, while the helper beside this program is slow.
 *
 *   linux-update-page-test.exe click    "Check for updates", five times, while the list is read
 *   linux-update-page-test.exe check    the same while it checks: no second check
 *   linux-update-page-test.exe close    the page is closed after the click; then there is another
 *   linux-update-page-test.exe error    no click: how the page ends
 *
 * tests/linux_update_page.py makes the helper and PackageKit's stand-in, and
 * counts what PackageKit was asked. It prints the page's texts, and the exit
 * code is the number of failures. */
#ifndef UNICODE
#define UNICODE
#endif
#include "../session/linux-update-page.c"
#include <stdio.h>

HINSTANCE module;
LONG objects;
static int failures;

LPCITEMIDLIST item_for(enum place place)
{
    (void)place;
    return NULL;
}

static void expect(BOOL good, const char *what)
{
    printf("%s: %s\n", good ? "ok" : "FAIL", what);
    failures += !good;
}

static void run_for(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG message;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(10);
    }
}

static BOOL says(HWND page, int id, const WCHAR *wanted)
{
    WCHAR text[256] = L"";

    GetDlgItemTextW(page, id, text, ARRAYSIZE(text));
    return !wcscmp(text, wanted) && IsWindowVisible(GetDlgItem(page, id));
}

static BOOL is_busy(HWND page)
{
    return says(page, ID_HEAD, L"Checking for updates...");
}

/* Until no question is under way. FALSE if the page showed something else before. */
static BOOL wait_for_end(HWND page)
{
    BOOL busy = TRUE;
    int i;

    for (i = 0; i < 400 && objects; i++)
    {
        if (page && asking && !is_busy(page)) busy = FALSE;
        run_for(50);
    }
    expect(!objects, "the questions end");
    run_for(200);
    return busy;
}

static void click_check(HWND page, int times)
{
    while (times--)
    {
        SendMessageW(GetDlgItem(page, ID_CHECK), BM_CLICK, 0, 0);
        run_for(20);
    }
}

int wmain(int argc, WCHAR **argv)
{
    const WCHAR *what = argc > 1 ? argv[1] : L"";
    RECT rect = { 0, 0, 800, 500 };
    WCHAR text[256];
    HWND parent, page;

    SetThreadUILanguage(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
    module = GetModuleHandleW(NULL);
    CoInitialize(NULL);
    parent = CreateWindowExW(0, L"Static", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 820, 540, NULL, NULL, module, NULL);
    if (!(page = page_create(parent, &rect, PLACE_MAIN, NULL, NULL, TRUE))) return 100;
    run_for(700);
    expect(is_busy(page), "busy while the list is read");
    if (!wcscmp(what, L"click") || !wcscmp(what, L"close"))
    {
        click_check(page, 5);
        expect(is_busy(page), "busy after the click");
    }
    if (!wcscmp(what, L"check"))
    {
        wait_for_end(page);
        click_check(page, 1);
        run_for(500);
        click_check(page, 4);
        expect(is_busy(page), "busy while it checks");
    }
    if (!wcscmp(what, L"close"))
    {
        DestroyWindow(page);
        expect(!pages, "no page is left");
        wait_for_end(NULL);
        page = page_create(parent, &rect, PLACE_MAIN, NULL, NULL, TRUE);
        run_for(200);
        expect(!asking, "the next page has the answer already");
    }
    else expect(wait_for_end(page), "busy until the end");
    GetDlgItemTextW(page, ID_HEAD, text, ARRAYSIZE(text));
    printf("head=%ls\n", text);
    GetDlgItemTextW(page, ID_WHY, text, ARRAYSIZE(text));
    printf("why=%ls\n", IsWindowVisible(GetDlgItem(page, ID_WHY)) ? text : L"");
    DestroyWindow(parent);
    return failures;
}
