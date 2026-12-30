/* What win32u answers without the server must stay right: the cursor set
 * again, the caret hidden while its window paints, the process's window
 * station. Prints FAIL lines and a count. Usage: cached-queries */
#include <windows.h>
#include <stdio.h>

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok" : "FAIL", what);
}

static BOOL caret_shown_after(HWND caret, HWND painted)
{
    PAINTSTRUCT ps;
    BOOL ret;

    /* one HideCaret must be undone by exactly one ShowCaret */
    InvalidateRect(painted, NULL, TRUE);
    BeginPaint(painted, &ps);
    EndPaint(painted, &ps);
    ret = HideCaret(caret);
    return ret && ShowCaret(caret);
}

int main(void)
{
    HCURSOR arrow = LoadCursorA(NULL, (const char *)IDC_ARROW), wait = LoadCursorA(NULL, (const char *)IDC_WAIT), own;
    BYTE and_bits[128] = {0}, xor_bits[128] = {0};
    HWINSTA station, other;
    HWND a, b;

    SetCursor(arrow);
    check(SetCursor(arrow) == arrow, "the same cursor again returns it");
    check(SetCursor(wait) == arrow, "another cursor returns the former one");
    check(GetCursor() == wait, "GetCursor gives the new one");
    check(SetCursor(NULL) == wait && !GetCursor(), "no cursor");
    check(!SetCursor(NULL), "no cursor again");
    own = CreateCursor(NULL, 0, 0, 32, 32, and_bits, xor_bits);
    SetCursor(own);
    check(SetCursor(own) == own, "an own cursor again");
    SetCursor(arrow);
    DestroyCursor(own);
    SetLastError(0);
    SetCursor(own);
    check(GetCursor() == arrow, "a destroyed cursor is refused");

    a = CreateWindowA("STATIC", "", WS_POPUP | WS_VISIBLE, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    b = CreateWindowA("STATIC", "", WS_POPUP | WS_VISIBLE, 60, 0, 50, 50, NULL, NULL, NULL, NULL);
    CreateCaret(a, NULL, 2, 10);
    ShowCaret(a);
    check(caret_shown_after(a, a), "the caret after its window painted");
    check(caret_shown_after(a, b), "the caret after another window painted");
    check(!HideCaret(b), "HideCaret of a window without the caret fails");
    DestroyCaret();
    check(!HideCaret(a), "HideCaret without a caret fails");

    station = GetProcessWindowStation();
    check(station != NULL && GetProcessWindowStation() == station, "the window station twice");
    other = CreateWindowStationA("win4wine-test", 0, GENERIC_ALL, NULL);
    if (other)
    {
        check(SetProcessWindowStation(other) && GetProcessWindowStation() == other, "another window station");
        check(SetProcessWindowStation(station) && GetProcessWindowStation() == station, "the first one again");
        CloseWindowStation(other);
        check(!SetProcessWindowStation((HWINSTA)0xdead) && GetProcessWindowStation() == station, "a wrong one is refused");
    }
    printf("%d failures\n", failures);
    return failures != 0;
}
