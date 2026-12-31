/* What dwmapi ordinals 127 and 131 do with the values, as measured on Windows 7
 * SP1: their limit, the colour derived from them (DwmGetColorizationColor and
 * WM_DWMCOLORIZATIONCOLORCHANGED), and what an empty registry gives. Prints FAIL
 * lines and a count; run it with composition on. It changes the window colour
 * and puts it back.
 *
 * The names and the layout are from the sources dwm-colorization.c names; every
 * value expected here was observed by calling the functions.
 * Usage: dwm-colorization-color [defaults]
 * "defaults" also removes the registry values and restarts composition. */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>

#define FIELDS 7
#define KEY "Software\\Microsoft\\Windows\\DWM"
typedef HRESULT (WINAPI *get_fn)(DWORD *);
typedef HRESULT (WINAPI *set_fn)(const DWORD *, UINT);

/* field i is kept in this value of HKCU\Software\Microsoft\Windows\DWM */
static const char *names[FIELDS] = {
    "ColorizationColor", "ColorizationAfterglow", "ColorizationColorBalance",
    "ColorizationAfterglowBalance", "ColorizationBlurBalance",
    "ColorizationGlassReflectionIntensity", "ColorizationOpaqueBlend"};

static get_fn get_params;
static set_fn set_params;
static int failures, messages, other_messages, sent;
static DWORD message_color;
static LPARAM message_opaque;

static void check(int ok, const char *what, int index)
{
    if (ok) return;
    failures++;
    printf("FAIL %s (case %d)\n", what, index);
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_DWMCOLORIZATIONCOLORCHANGED)
    {
        if (GetWindowLongPtrA(hwnd, GWLP_USERDATA)) other_messages++;
        else
        {
            messages++;
            message_color = wp;
            message_opaque = lp;
            if (InSendMessageEx(NULL) != ISMEX_NOSEND) sent++;
        }
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(void)
{
    DWORD end = GetTickCount() + 500;
    MSG msg;

    while ((LONG)(end - GetTickCount()) > 0)
    {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(20);
    }
}

static int saved(int field, DWORD *value)
{
    DWORD size = sizeof(*value);

    *value = 0xdeadbeef;
    return !RegGetValueA(HKEY_CURRENT_USER, KEY, names[field], RRF_RT_REG_DWORD, NULL, value, &size);
}

static const struct
{
    DWORD params[FIELDS];
    DWORD color, message;
} cases[] =
{
    /*  colour      afterglow   colour, afterglow, blur, reflection, opaque */
    {{0xa80046ad, 0xa80046ad, 56, 11, 33,  0, 0}, 0x8f002863, 0x8f002863},
    {{0x44112233, 0x55665544, 11, 22, 33, 44, 1}, 0x73020406, 0x73020406},
    {{0x000000ff, 0x80808080, 50, 10, 30, 50, 0}, 0x99000080, 0x99000080},
    {{0x0000ff00, 0x80808080, 50, 10, 30, 50, 0}, 0x99058405, 0x99058405},
    /* the afterglow's own colour counts */
    {{0x000046ad, 0x00ff8000, 80, 90,  0,  0, 0}, 0x1a2d4f8a, 0x1a2d4f8a},
    /* a half, in single precision: down here (32-bit Windows differs on some) */
    {{0x00808080, 0x80808080, 50, 81,  9, 50, 0}, 0x195a5a5a, 0x195a5a5a},
    {{0xb76e7ba4, 0x90f3bbab, 65,  0, 85, 50, 0}, 0x2647506b, 0x2647506b},
    /* more than 255: dropped by the function, saturated in the message */
    {{0x00ffffff, 0x80808080, 100, 10, 30, 50, 0}, 0x990c0c0c, 0x99ffffff},
    {{0x000000c8, 0x000000c8, 120, 120, 120, 120, 0}, 0x00000000, 0x000000ff},
    {{0xffffffff, 0xffffffff, 120, 120, 120, 120, 1}, 0x00a1a1a1, 0x00ffffff},
};

static void check_cases(void)
{
    unsigned int i, f;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        const DWORD *p = cases[i].params;
        DWORD color = 0xdeadbeef;
        BOOL opaque = 0xdead;

        check(set_params(p, 1) == S_OK, "131(p, 1)", i);
        pump();
        check(DwmGetColorizationColor(&color, &opaque) == S_OK && color == cases[i].color,
              "DwmGetColorizationColor's colour", i);
        if (color != cases[i].color) printf("     got %08lx, expected %08lx\n", color, cases[i].color);
        check((DWORD)opaque == p[6], "DwmGetColorizationColor's opaque blend", i);

        messages = other_messages = sent = 0;
        check(set_params(p, 0) == S_OK, "131(p, 0)", i);
        for (f = 0; f < FIELDS; f++)
        {
            DWORD value;

            check(saved(f, &value) && value == p[f], "saved on return", i);
        }
        pump();
        check(messages == 1 && message_color == cases[i].message && message_opaque == (LPARAM)p[6],
              "the message's colour and opaque blend", i);
        if (message_color != cases[i].message)
            printf("     got %08lx, expected %08lx\n", message_color, cases[i].message);
        check(!sent, "the message is posted", i);
        check(!other_messages, "none for a message-only window", i);

        messages = 0;
        set_params(p, 0);
        pump();
        check(messages == 1, "the message again for the same values", i);
    }
}

static void check_limit(void)
{
    static const DWORD test[] = {100, 120, 121, 255, 0x10001, 0x80000000, 0xffffffff};
    DWORD p[FIELDS], live[FIELDS], value;
    unsigned int v, f;

    for (v = 0; v < sizeof(test) / sizeof(test[0]); v++)
    {
        for (f = 0; f < FIELDS; f++) p[f] = test[v];
        set_params(p, 0);
        get_params(live);
        for (f = 0; f < FIELDS; f++)
        {
            DWORD expected = f >= 2 && f <= 5 && test[v] > 120 ? 120 : test[v];

            check(live[f] == expected, "the limit of 120, in 127", f);
            check(saved(f, &value) && value == expected, "the limit of 120, saved", f);
        }
    }
}

static void check_flags(const DWORD *original)
{
    static const DWORD flags[] = {1, 2, 0x100, 0x80000000};
    DWORD p[FIELDS], value;
    unsigned int i;

    for (i = 0; i < sizeof(flags) / sizeof(flags[0]); i++)
    {
        set_params(original, 0);
        memcpy(p, original, sizeof(p));
        p[0] ^= 0x00112233;
        set_params(p, flags[i]);
        check(saved(0, &value) && value == original[0], "any non-zero second argument does not save", i);
    }
    set_params(original, 0);
}

static void restart_composition(void)
{
    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(5000);
}

static void check_defaults(void)
{
    static const DWORD empty[FIELDS] = {0xff409efe, 0, 27, 0, 73, 50, 0};
    DWORD live[FIELDS], color = 0, only = 0xc4336699, unused = 3;
    BOOL opaque;
    unsigned int f;

    for (f = 0; f < FIELDS; f++) RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[f]);
    restart_composition();
    get_params(live);
    check(!memcmp(live, empty, sizeof(live)), "no values", 0);
    DwmGetColorizationColor(&color, &opaque);
    check(color == 0x45112b45, "no values, the colour", 0);

    /* without ColorizationColorBalance, the others are not used */
    RegSetKeyValueA(HKEY_CURRENT_USER, KEY, names[0], REG_DWORD, &only, 4);
    RegSetKeyValueA(HKEY_CURRENT_USER, KEY, names[3], REG_DWORD, &unused, 4);
    restart_composition();
    get_params(live);
    check(live[0] == only && !memcmp(live + 1, empty + 1, sizeof(live) - 4), "no colour balance", 0);
}

int main(int argc, char **argv)
{
    DWORD original[FIELDS], registry[FIELDS], color;
    BOOL present[FIELDS], composition = FALSE, opaque;
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    WNDCLASSA cls = {0};
    HWND message_only;
    unsigned int f;

    setvbuf(stdout, NULL, _IONBF, 0);
    get_params = (get_fn)(void *)GetProcAddress(dwm, (LPCSTR)127);
    set_params = (set_fn)(void *)GetProcAddress(dwm, (LPCSTR)131);
    DwmIsCompositionEnabled(&composition);
    for (f = 0; f < FIELDS; f++) present[f] = saved(f, &registry[f]);
    if (!get_params || !set_params || !composition || get_params(original) != S_OK)
    {
        printf("FAIL needs ordinals 127 and 131 and composition on\n");
        return 1;
    }
    cls.lpfnWndProc = wndproc;
    cls.lpszClassName = "dwm-colorization-color";
    RegisterClassA(&cls);
    CreateWindowA(cls.lpszClassName, "probe", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, 0, 0, 0, 0);
    message_only = CreateWindowA(cls.lpszClassName, "probe", 0, 0, 0, 0, 0, HWND_MESSAGE, 0, 0, 0);
    SetWindowLongPtrA(message_only, GWLP_USERDATA, 1);

    check_cases();
    check_limit();
    check_flags(original);
    check(DwmGetColorizationColor(NULL, &opaque) == E_INVALIDARG, "no colour argument", 0);
    check(DwmGetColorizationColor(&color, NULL) == E_INVALIDARG, "no opaque argument", 0);
    if (argc > 1 && !strcmp(argv[1], "defaults")) check_defaults();

    set_params(original, 0);
    for (f = 0; f < FIELDS; f++)
    {
        RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[f]);
        if (present[f]) RegSetKeyValueA(HKEY_CURRENT_USER, KEY, names[f], REG_DWORD, &registry[f], 4);
    }
    printf("%d failures\n", failures);
    return failures != 0;
}
