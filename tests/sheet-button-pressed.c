/* The property sheet callback's PSCB_BUTTONPRESSED (Wine patch comctl32-win7-sheet-button-pressed).
 *
 * Common Controls 6 tells a sheet's callback (PSH_USECALLBACK) which button
 * was pressed: PSCB_BUTTONPRESSED (3) with PSBTN_OK, PSBTN_APPLYNOW or
 * PSBTN_CANCEL. On the reference Windows 7 (a message hook, and this test):
 * for Apply and OK, PSN_KILLACTIVE to the active page, the callback, then
 * PSN_APPLY; for Cancel, PSN_QUERYCANCEL, the callback, then PSN_RESET.
 * Windows 7's Screen Saver Settings save the user's choice in the callback.
 *
 * Presses the buttons of modeless sheets with PSM_PRESSBUTTON, prints what the
 * page and the callback saw, and PASS when the order is the one above. Needs
 * the manifest for Common Controls 6 (windows-folder-comctl32.rc). In Wine,
 * only in the Windows 7 shell's session (WIN4WINE_SHELL=win7). Runs on Windows
 * too. */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

#ifndef PSCB_BUTTONPRESSED
#define PSCB_BUTTONPRESSED 3
#endif

static char seen[256];

static void note(const char *what)
{
    if (strlen(seen) + strlen(what) + 2 < sizeof(seen))
    {
        if (*seen) strcat(seen, " ");
        strcat(seen, what);
    }
}

static INT_PTR CALLBACK page_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    if (msg == WM_NOTIFY)
    {
        switch (((NMHDR *)lparam)->code)
        {
        case PSN_KILLACTIVE: note("killactive"); break;
        case PSN_APPLY: note("apply"); break;
        case PSN_QUERYCANCEL: note("querycancel"); break;
        case PSN_RESET: note("reset"); break;
        default: return FALSE;
        }
        SetWindowLongPtrW(hwnd, DWLP_MSGRESULT, FALSE);
        return TRUE;
    }
    return FALSE;
}

static int CALLBACK sheet_proc(HWND hwnd, UINT msg, LPARAM lparam)
{
    char text[32];

    (void)hwnd;
    if (msg == PSCB_BUTTONPRESSED)
    {
        sprintf(text, "button%d", (int)lparam);
        note(text);
    }
    return 0;
}

static void pump(void)
{
    DWORD end = GetTickCount() + 300;
    MSG m;

    while ((int)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(10);
    }
}

static HWND open_sheet(void)
{
    /* an empty page: a dialog template with no controls */
    static struct { DLGTEMPLATE dlg; WORD menu, cls, title; } page_template =
        { { WS_CHILD | WS_VISIBLE | DS_CONTROL, 0, 0, 0, 0, 200, 100 }, 0, 0, 0 };
    PROPSHEETPAGEW page;
    PROPSHEETHEADERW header;
    HPROPSHEETPAGE pages[1];

    memset(&page, 0, sizeof(page));
    memset(&header, 0, sizeof(header));
    page.dwSize = sizeof(page);
    header.dwSize = sizeof(header);

    page.dwFlags = PSP_DLGINDIRECT;
    page.pResource = &page_template.dlg;
    page.pfnDlgProc = page_proc;
    pages[0] = CreatePropertySheetPageW(&page);
    header.dwFlags = PSH_MODELESS | PSH_USECALLBACK;
    header.pszCaption = L"sheet-button-pressed";
    header.nPages = 1;
    header.phpage = pages;
    header.pfnCallback = sheet_proc;
    return (HWND)PropertySheetW(&header);
}

static int check(const char *what, const char *expected)
{
    int ok = !strcmp(seen, expected);

    printf("%s: %s%s%s\n", what, seen, ok ? "" : ", expected ", ok ? "" : expected);
    *seen = 0;
    return ok;
}

int main(void)
{
    INITCOMMONCONTROLSEX icc;
    char expected[64];
    int ok = 1;
    HWND sheet;

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);
    if (!(sheet = open_sheet()))
    {
        printf("FAIL: no property sheet (%lu)\n", GetLastError());
        return 1;
    }
    pump();
    *seen = 0;
    SendMessageW(sheet, PSM_CHANGED, (WPARAM)PropSheet_GetCurrentPageHwnd(sheet), 0);
    SendMessageW(sheet, PSM_PRESSBUTTON, PSBTN_APPLYNOW, 0);
    pump();
    sprintf(expected, "killactive button%d apply", PSBTN_APPLYNOW);
    ok &= check("Apply", expected);
    SendMessageW(sheet, PSM_PRESSBUTTON, PSBTN_OK, 0);
    pump();
    sprintf(expected, "killactive button%d apply", PSBTN_OK);
    ok &= check("OK", expected);
    DestroyWindow(sheet);

    if (!(sheet = open_sheet()))
    {
        printf("FAIL: no second property sheet (%lu)\n", GetLastError());
        return 1;
    }
    pump();
    *seen = 0;
    SendMessageW(sheet, PSM_PRESSBUTTON, PSBTN_CANCEL, 0);
    pump();
    sprintf(expected, "querycancel button%d reset", PSBTN_CANCEL);
    ok &= check("Cancel", expected);
    if (IsWindow(sheet)) DestroyWindow(sheet);

    printf("%s\n", ok ? "PASS" : "FAIL");
    return !ok;
}
