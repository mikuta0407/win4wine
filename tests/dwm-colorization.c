/* dwmapi ordinals 127 and 131, the colorization parameters behind Windows 7's
 * "Window Color", as measured on Windows 7 SP1. Prints FAIL lines and a count;
 * run it with composition on. It changes the window colour and puts it back.
 *
 * The names are from https://geoffchappell.com/studies/windows/win32/dwmapi/api/.
 * The layout is from
 * https://github.com/m417z/Windows-10-Color-Control/blob/master/WindowsThemeColorApi.h
 * and the signatures from
 * https://github.com/m417z/Windows-10-Color-Control/blob/master/WindowsThemeColorApi.cpp
 * (that project is GPL-3.0; no code copied). Everything checked here was
 * observed by calling them.
 * Usage: dwm-colorization */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>

#define FIELDS 7
typedef HRESULT (WINAPI *get_fn)(DWORD *);
typedef HRESULT (WINAPI *set_fn)(DWORD *, UINT);

/* field i is kept in this value of HKCU\Software\Microsoft\Windows\DWM */
static const char *names[FIELDS] = {
    "ColorizationColor", "ColorizationAfterglow", "ColorizationColorBalance",
    "ColorizationAfterglowBalance", "ColorizationBlurBalance",
    "ColorizationGlassReflectionIntensity", "ColorizationOpaqueBlend"};

static get_fn get_params;
static set_fn set_params;
static int failures, messages;
static WPARAM message_color;
static LPARAM message_opaque;

static void check(int ok, const char *what, const char *detail)
{
    if (!ok) failures++;
    printf("%s %s%s%s\n", ok ? "ok" : "FAIL", what, detail ? ": " : "", detail ? detail : "");
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DWMCOLORIZATIONCOLORCHANGED)
    {
        messages++;
        message_color = wp;
        message_opaque = lp;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;

    while ((LONG)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(20);
    }
}

static DWORD saved(int field)
{
    DWORD value = 0xdeadbeef, size = sizeof(value);

    RegGetValueA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\DWM", names[field],
                 RRF_RT_REG_DWORD, NULL, &value, &size);
    return value;
}

static void check_size(void)
{
    static const unsigned char fills[] = {0xa5, 0x5a};
    unsigned char buf[256];
    int f, i, last = -1;
    HRESULT hr = S_OK;

    for (f = 0; f < 2; f++)
    {
        memset(buf, fills[f], sizeof(buf));
        hr = get_params((DWORD *)(void *)buf);
        for (i = 0; i < (int)sizeof(buf); i++)
            if (buf[i] != fills[f] && i > last) last = i;
    }
    check(hr == S_OK && last == FIELDS * 4 - 1, "127 returns S_OK and writes 28 bytes", NULL);
}

static void check_field(const DWORD *original, int field, DWORD value)
{
    DWORD p[FIELDS], live[FIELDS] = {0}, before = saved(field), color = 0;
    BOOL opaque = FALSE;
    HRESULT hr;

    memcpy(p, original, sizeof(p));
    p[field] = value;

    /* a non-zero second argument applies the values without saving or announcing them */
    messages = 0;
    hr = set_params(p, 1);
    pump(1000);
    get_params(live);
    check(hr == S_OK && live[field] == value, "131(p, 1) applies the value", names[field]);
    check(saved(field) == before, "131(p, 1) does not save it", names[field]);
    check(!messages, "131(p, 1) sends no colorization message", names[field]);

    hr = set_params(p, 0);
    pump(1000);
    check(hr == S_OK && saved(field) == value, "131(p, 0) saves the value", names[field]);
    DwmGetColorizationColor(&color, &opaque);
    check(messages && (DWORD)message_color == color && !message_opaque == !opaque,
          "131(p, 0) sends WM_DWMCOLORIZATIONCOLORCHANGED with the new colour", names[field]);

    set_params((DWORD *)original, 0);
    pump(300);
}

int main(void)
{
    static const DWORD test[FIELDS] = {0x44112233, 0x55665544, 11, 22, 33, 44, 1};
    DWORD original[FIELDS], live[FIELDS], p[FIELDS];
    WNDCLASSA cls = {0};
    BOOL composition = FALSE;
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    HRESULT hr;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);
    get_params = (get_fn)(void *)GetProcAddress(dwm, (LPCSTR)127);
    set_params = (set_fn)(void *)GetProcAddress(dwm, (LPCSTR)131);
    DwmIsCompositionEnabled(&composition);
    if (!get_params || !set_params || !composition || get_params(original) != S_OK)
    {
        printf("FAIL needs ordinals 127 and 131 and composition on\n");
        return 1;
    }
    cls.lpfnWndProc = wndproc;
    cls.lpszClassName = "dwm-colorization";
    RegisterClassA(&cls);
    CreateWindowA(cls.lpszClassName, "probe", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, 0, 0, 0, 0);

    check_size();
    for (i = 0; i < FIELDS; i++)
        check_field(original, i, i == 6 ? !original[6] : test[i]);

    check(get_params(NULL) == E_INVALIDARG, "127(NULL) is E_INVALIDARG", NULL);
    check(set_params(NULL, 1) == E_INVALIDARG, "131(NULL) is E_INVALIDARG", NULL);

    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    memcpy(p, original, sizeof(p));
    p[0] = test[0];
    hr = set_params(p, 0);
    check(hr == (HRESULT)0x80263001, "131 without composition is DWM_E_COMPOSITIONDISABLED", NULL);
    check(saved(0) == original[0], "131 without composition saves nothing", NULL);
    check(get_params(live) == S_OK && live[0] == original[0],
          "127 without composition still answers", NULL);
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(3000);
    set_params(original, 0);

    printf("%d failures\n", failures);
    return failures != 0;
}
