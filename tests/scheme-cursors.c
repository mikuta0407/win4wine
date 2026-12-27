/*
 * Windows 7's pointer schemes reach running programs: after a value of
 * HKCU\Control Panel\Cursors changes and SPI_SETCURSORS is sent
 * (SPIF_SENDCHANGE, as the Mouse dialog does), LoadCursor(NULL, IDC_...)
 * gives the same handle, and the handle has the new picture.
 *
 * Checks Arrow with %SystemRoot%\Cursors\arrow_r.cur and Wait (animated
 * in Windows Aero) with busy_r.cur, Windows Black's. Each value is put back
 * afterwards, with another SPI_SETCURSORS.
 * Measured on the reference Windows 7. Run it in a Windows 7 session
 * (user32-win7-pointer-scheme). PASS/FAIL.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const WCHAR key_name[] = L"Control Panel\\Cursors";

static void pump(DWORD ms)
{
    MSG msg;
    DWORD end = GetTickCount() + ms;

    while ((int)(end - GetTickCount()) > 0)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
}

/* a checksum of the cursor's picture */
static DWORD picture(HCURSOR cursor)
{
    ICONINFO info;
    BITMAPINFO bmi;
    DWORD sum = 0, *bits;
    HDC dc = GetDC(NULL);
    int i, count;

    if (!GetIconInfo(cursor, &info)) return 0;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = 32;
    bmi.bmiHeader.biHeight = -64;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    count = 32 * 64;
    bits = calloc(count, sizeof(*bits));
    GetDIBits(dc, info.hbmColor ? info.hbmColor : info.hbmMask, 0, 64, bits, &bmi, DIB_RGB_COLORS);
    for (i = 0; i < count; i++) sum = sum * 31 + bits[i];
    free(bits);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    ReleaseDC(NULL, dc);
    return sum;
}

static BOOL set_value(const WCHAR *name, const WCHAR *value)
{
    HKEY key;
    LONG ret;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, key_name, 0, KEY_SET_VALUE, &key)) return FALSE;
    ret = RegSetValueExW(key, name, 0, REG_EXPAND_SZ, (const BYTE *)value, (lstrlenW(value) + 1) * sizeof(WCHAR));
    RegCloseKey(key);
    return !ret && SystemParametersInfoW(SPI_SETCURSORS, 0, NULL, SPIF_SENDCHANGE);
}

static int test(const WCHAR *name, LPCWSTR id, const WCHAR *value)
{
    WCHAR old[MAX_PATH] = L"";
    DWORD size = sizeof(old), before, after, restored;
    HCURSOR cursor = LoadCursorW(NULL, id), again;
    int failures = 0;

    RegGetValueW(HKEY_CURRENT_USER, key_name, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                 NULL, old, &size);
    printf("%ls was \"%ls\", now \"%ls\"\n", name, old, value);
    before = picture(cursor);
    if (!set_value(name, value))
    {
        printf("FAIL: could not set the scheme (%lu)\n", GetLastError());
        return 1;
    }
    pump(1000);
    after = picture(cursor);
    again = LoadCursorW(NULL, id);
    printf("handle %p, again %p, picture %08lx -> %08lx\n", cursor, again, before, after);
    if (again != cursor) { printf("FAIL: LoadCursor gives another handle\n"); failures++; }
    if (after == before) { printf("FAIL: the handle kept its picture\n"); failures++; }

    set_value(name, old);
    pump(1000);
    restored = picture(cursor);
    printf("restored: picture %08lx (%s)\n", restored, restored == before ? "as before" : "FAIL: differs");
    if (restored != before) failures++;
    return failures;
}

int main(void)
{
    WNDCLASSW wc = {0};
    int failures = 0;

    /* a window, so the broadcast reaches this process as it reaches others */
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = L"scheme_cursors";
    RegisterClassW(&wc);
    CreateWindowExW(0, L"scheme_cursors", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, wc.hInstance, NULL);
    pump(300);

    failures += test(L"Arrow", (LPCWSTR)IDC_ARROW, L"%SystemRoot%\\Cursors\\arrow_r.cur");
    failures += test(L"Wait", (LPCWSTR)IDC_WAIT, L"%SystemRoot%\\Cursors\\busy_r.cur");

    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
