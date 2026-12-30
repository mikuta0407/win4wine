/* What's This? help of a dialog's controls: WinHelp with HELP_WM_HELP and
 * HELP_CONTEXTMENU, for a button with a topic of windows.hlp and one without.
 *
 *   i686-w64-mingw32-gcc -municode -mwindows context-help.c -o context-help.exe
 *
 * context-help.exe [--hold SECONDS] prints PASS or FAIL for each check, to
 * context-help.txt too. It needs windows.hlp in the Windows help folder.
 * Measured on Windows XP SP3 (Japanese): a short topic is 275 pixels wide at
 * 96 DPI, its top at the middle of the control, two thirds of it at the left
 * of the middle. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define ID_NONE 101
#define ID_MISSING 102

static const DWORD topics[] = { IDOK, 28443 /* IDH_OK */, ID_NONE, (DWORD)-1, 0, 0 };
static FILE *report;
static int failures;
static HWND popup, menu;

static void check(BOOL ok, const char *what)
{
    if (!ok) failures++;
    printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (report) fprintf(report, "%s: %s\n", ok ? "PASS" : "FAIL", what);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    do
    {
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    } while ((int)(end - GetTickCount()) > 0);
}

/* The pop-up is a visible window without a caption of the help program. */
static BOOL CALLBACK find_popup(HWND hwnd, LPARAM lparam)
{
    WCHAR class[64];
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    GetClassNameW(hwnd, class, 64);
    if (!IsWindowVisible(hwnd) || (style & WS_CAPTION) == WS_CAPTION) return TRUE;
    if (!wcsstr(class, L"WINHELP") && !wcsstr(class, L"MS_WIN")) return TRUE;
    popup = hwnd;
    return FALSE;
}

static HWND wait_popup(DWORD ms)
{
    DWORD end = GetTickCount() + ms;

    popup = 0;
    while (!popup && (int)(end - GetTickCount()) > 0)
    {
        pump(50);
        EnumWindows(find_popup, 0);
    }
    if (popup) pump(200);
    return popup;
}

static void press(BYTE key)
{
    keybd_event(key, 0, 0, 0);
    keybd_event(key, 0, KEYEVENTF_KEYUP, 0);
}

static DWORD WINAPI menu_thread(void *arg)
{
    int i;

    for (i = 0; i < 60 && !(menu = FindWindowW(L"#32768", NULL)); i++) Sleep(50);
    if (!menu) return 0;
    Sleep(200);
    press(VK_DOWN);
    press(VK_RETURN);
    return 0;
}

/* what F1 and the ? button send */
static void ask(HWND control)
{
    HELPINFO info = {sizeof(info), HELPINFO_WINDOW};

    info.iCtrlId = GetDlgCtrlID(control);
    info.hItemHandle = control;
    GetCursorPos(&info.MousePos);
    SendMessageW(GetParent(control), WM_HELP, 0, (LPARAM)&info);
}

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_HELP)
        return WinHelpW(((HELPINFO *)lparam)->hItemHandle, NULL, HELP_WM_HELP, (ULONG_PTR)topics);
    if (msg == WM_CONTEXTMENU)
        return WinHelpW((HWND)wparam, NULL, HELP_CONTEXTMENU, (ULONG_PTR)topics);
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *cmdline, int show)
{
    WNDCLASSW class = {0};
    HWND window, ok, none, missing;
    HANDLE thread;
    RECT rect, button;
    char text[200];
    HDC hdc;
    int hold = 0, dpi, width, middle, left;

    report = fopen("context-help.txt", "w");
    if (!wcsncmp(cmdline, L"--hold ", 7)) hold = _wtoi(cmdline + 7);

    class.lpfnWndProc = proc;
    class.hInstance = instance;
    class.hCursor = LoadCursorW(0, (WCHAR *)IDC_ARROW);
    class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    class.lpszClassName = L"Win4WineContextHelp";
    RegisterClassW(&class);
    window = CreateWindowExW(WS_EX_DLGMODALFRAME, class.lpszClassName, L"Context help",
                             WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 250, 150, 320, 160, 0, 0, instance, 0);
    ok = CreateWindowW(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE, 60, 60, 80, 24, window, (HMENU)IDOK, instance, 0);
    none = CreateWindowW(L"BUTTON", L"None", WS_CHILD | WS_VISIBLE, 180, 60, 80, 24, window,
                         (HMENU)ID_NONE, instance, 0);
    missing = CreateWindowW(L"BUTTON", L"Missing", WS_CHILD | WS_VISIBLE, 180, 95, 80, 24, window,
                            (HMENU)ID_MISSING, instance, 0);
    SetForegroundWindow(window);
    SetFocus(ok);
    pump(500);
    hdc = GetDC(0);
    dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(0, hdc);

    ask(none);
    check(!wait_popup(1500), "a control without a topic shows nothing");

    ask(missing);
    check(wait_popup(10000) != 0, "a control that the table lacks shows that there is no topic");
    if (popup) press(VK_ESCAPE);
    pump(800);

    ask(ok);
    check(wait_popup(10000) != 0, "WM_HELP shows the topic of the control");
    if (popup)
    {
        /* Windows XP's shadow is another window or outside of the client area: allow for it */
        GetWindowRect(popup, &rect);
        GetWindowRect(ok, &button);
        width = MulDiv(275, dpi, 96);
        middle = (button.left + button.right) / 2;
        left = max(middle - width * 2 / 3, 2);
        sprintf(text, "place: %ld,%ld %ldx%ld, expected about %d,%ld and %d wide", rect.left, rect.top,
                rect.right - rect.left, rect.bottom - rect.top, left, (button.top + button.bottom) / 2, width);
        check(abs(rect.left - left) <= 4 && abs(rect.top - (button.top + button.bottom) / 2) <= 4 &&
              abs(rect.right - rect.left - width) <= 10, text);
        check(GetForegroundWindow() == popup, "the pop-up is the active window");
        pump(hold * 1000);
        press(VK_ESCAPE);
        pump(800);
        check(!IsWindow(popup) || !IsWindowVisible(popup), "Esc closes it");
        check(GetForegroundWindow() == window, "the dialog is active again");
    }

    GetWindowRect(ok, &button);
    SetCursorPos(button.left + 10, button.top + 10);
    pump(200);
    thread = CreateThread(NULL, 0, menu_thread, NULL, 0, NULL);
    SendMessageW(window, WM_CONTEXTMENU, (WPARAM)ok, MAKELPARAM(button.left + 10, button.top + 10));
    WaitForSingleObject(thread, 5000);
    check(menu != 0, "a right click shows a menu");
    check(wait_popup(10000) != 0, "its item shows the topic");
    if (popup)
    {
        POINT pt = {260, 90};

        ClientToScreen(window, &pt);
        SetCursorPos(pt.x, pt.y);
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
        pump(1000);
        check(!IsWindow(popup) || !IsWindowVisible(popup), "a click on the dialog closes it");
        check(GetForegroundWindow() == window, "the dialog is active");
    }
    WinHelpW(window, NULL, HELP_QUIT, 0);
    printf("%d failure(s)\n", failures);
    if (report) fclose(report);
    return failures != 0;
}
