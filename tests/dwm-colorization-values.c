/* Data for implementing dwmapi ordinals 127 and 131, on Windows 7 with
 * composition on: the limit of the values, the colour DwmGetColorizationColor
 * derives from them, and what the desktop window manager starts with when the
 * registry has no values. Puts everything back.
 * Usage: dwm-colorization-values [limits|colours|defaults] */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>

#define FIELDS 7
#define KEY "Software\\Microsoft\\Windows\\DWM"
typedef HRESULT (WINAPI *get_fn)(DWORD *);
typedef HRESULT (WINAPI *set_fn)(DWORD *, UINT);

static const char *names[FIELDS] = {
    "ColorizationColor", "ColorizationAfterglow", "ColorizationColorBalance",
    "ColorizationAfterglowBalance", "ColorizationBlurBalance",
    "ColorizationGlassReflectionIntensity", "ColorizationOpaqueBlend"};

static get_fn get_params;
static set_fn set_params;

static void limits(void)
{
    static const DWORD test[] = {99, 100, 101, 119, 120, 121, 127, 128, 255, 256, 0x10001};
    DWORD p[FIELDS], live[FIELDS];
    unsigned int v, i;

    for (v = 0; v < sizeof(test) / sizeof(test[0]); v++)
    {
        for (i = 0; i < FIELDS; i++) p[i] = test[v];
        set_params(p, 1);
        Sleep(50);
        get_params(live);
        printf("limit %lu:", test[v]);
        for (i = 0; i < FIELDS; i++) printf(" %lu", live[i]);
        printf("\n");
    }
}

static void sample(DWORD color, DWORD color_balance, DWORD afterglow_balance, DWORD blur_balance)
{
    DWORD p[FIELDS] = {color, 0x80808080, color_balance, afterglow_balance, blur_balance, 50, 0};
    DWORD out = 0;
    BOOL opaque;

    set_params(p, 1);
    DwmGetColorizationColor(&out, &opaque);
    printf("colour %08lx %lu %lu %lu %08lx\n", color, color_balance, afterglow_balance, blur_balance, out);
}

static void colours(void)
{
    static const DWORD balances[] = {0, 10, 25, 40, 50, 60, 75, 90, 100, 110, 120};
    static const DWORD fixed[] = {0x00ff0000, 0x0000ff00, 0x000000ff, 0x00ffffff, 0x00808080,
                                  0x00c04020, 0x002060a0, 0x00646464, 0x00ffff00, 0x00400000};
    unsigned int c, b, seed = 12345, i;

    for (c = 0; c < sizeof(fixed) / sizeof(fixed[0]); c++)
        for (b = 0; b < sizeof(balances) / sizeof(balances[0]); b++)
            sample(fixed[c], balances[b], 10, 30);
    for (i = 0; i < 600; i++)
    {
        DWORD r[4];
        for (c = 0; c < 4; c++)
        {
            seed = seed * 1103515245 + 12345;
            r[c] = seed >> 8;
        }
        sample((r[0] & 0xffff) | (r[1] << 16), r[1] % 121, r[2] % 121, r[3] % 121);
    }
}

static void restart_dwm(void)
{
    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(5000);
}

static void show(const char *what)
{
    DWORD p[FIELDS] = {0}, color = 0;
    BOOL opaque;
    int i;

    get_params(p);
    DwmGetColorizationColor(&color, &opaque);
    printf("%s:", what);
    for (i = 0; i < FIELDS; i++) printf(" %lx", p[i]);
    printf(" | colour %08lx opaque %d\n", color, opaque);
}

static void defaults(void)
{
    static const DWORD only[] = {0xc4336699, 0x6b74b8fc};
    DWORD value[FIELDS], size;
    BOOL present[FIELDS];
    unsigned int v;
    int i;

    for (i = 0; i < FIELDS; i++)
    {
        size = sizeof(value[i]);
        present[i] = !RegGetValueA(HKEY_CURRENT_USER, KEY, names[i], RRF_RT_REG_DWORD, NULL, &value[i], &size);
    }
    for (i = 0; i < FIELDS; i++) RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[i]);
    restart_dwm();
    show("no values");
    for (v = 0; v < sizeof(only) / sizeof(only[0]); v++)
    {
        char what[64];

        RegSetKeyValueA(HKEY_CURRENT_USER, KEY, names[0], REG_DWORD, &only[v], 4);
        restart_dwm();
        sprintf(what, "only ColorizationColor %08lx", only[v]);
        show(what);
    }
    for (i = 0; i < FIELDS; i++)
    {
        RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[i]);
        if (present[i]) RegSetKeyValueA(HKEY_CURRENT_USER, KEY, names[i], REG_DWORD, &value[i], 4);
    }
    restart_dwm();
    show("restored");
}

int main(int argc, char **argv)
{
    DWORD original[FIELDS];
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    BOOL composition = FALSE;

    setvbuf(stdout, NULL, _IOFBF, 65536);
    get_params = (get_fn)(void *)GetProcAddress(dwm, (LPCSTR)127);
    set_params = (set_fn)(void *)GetProcAddress(dwm, (LPCSTR)131);
    DwmIsCompositionEnabled(&composition);
    if (argc != 2 || !get_params || !set_params || !composition || get_params(original) != S_OK)
    {
        printf("usage: %s limits|colours|defaults, with composition on\n", argv[0]);
        return 1;
    }
    if (!strcmp(argv[1], "limits")) limits();
    else if (!strcmp(argv[1], "colours")) colours();
    else defaults();
    set_params(original, 0);
    return 0;
}
