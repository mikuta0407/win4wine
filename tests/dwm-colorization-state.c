/* What dwmapi ordinals 127 and 131 leave open in dwm-colorization.c: run it on
 * Windows 7 with composition on. Only calls and observes; it puts the window
 * colour and the registry values back. Prints what it sees, no PASS/FAIL. */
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

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    const char *kind = (const char *)GetPropA(hwnd, "kind");

    if (msg == WM_DWMCOLORIZATIONCOLORCHANGED || msg == WM_DWMCOMPOSITIONCHANGED ||
        msg == WM_SETTINGCHANGE || msg == WM_THEMECHANGED || msg == WM_SYSCOLORCHANGE)
        printf("    msg %04x to %s window: wp=%08lx lp=%08lx InSendMessageEx=%lx\n", msg,
               kind ? kind : "?", (unsigned long)wp, (unsigned long)lp, InSendMessageEx(NULL));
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

static void show(const char *what)
{
    DWORD p[FIELDS] = {0}, color = 0xdeadbeef;
    BOOL opaque = 0xdead;
    HRESULT hr = get_params(p), hr2 = DwmGetColorizationColor(&color, &opaque);
    int i;

    printf("  %-28s 127 %08lx:", what, hr);
    for (i = 0; i < FIELDS; i++) printf(" %lx", p[i]);
    printf(" | colour %08lx: %08lx opaque %x\n", hr2, color, opaque);
}

static void show_registry(const char *what)
{
    char name[128];
    DWORD i, type, value, size, len;
    HKEY key;

    printf("  registry %s:", what);
    if (RegOpenKeyExA(HKEY_CURRENT_USER, KEY, 0, KEY_READ, &key)) return;
    for (i = 0;; i++)
    {
        len = sizeof(name);
        size = sizeof(value);
        value = 0;
        if (RegEnumValueA(key, i, name, &len, NULL, &type, (BYTE *)&value, &size)) break;
        printf(" %s=%lx", name, value);
    }
    RegCloseKey(key);
    printf("\n");
}

static void reg_set(const char *name, DWORD value)
{
    RegSetKeyValueA(HKEY_CURRENT_USER, KEY, name, REG_DWORD, &value, sizeof(value));
}

#ifdef __i386__
/* how many bytes the function removes from the stack */
static int popped(void *fn, void *a, unsigned b)
{
    int arg1 = (int)a, arg2 = b, ret;

    __asm__ volatile(
        "movl %%esp, %%esi\n\t"
        "subl $32, %%esp\n\t"
        "pushl %%edx\n\t"
        "pushl %%ecx\n\t"
        "movl %%esp, %%edi\n\t"
        "call *%%ebx\n\t"
        "movl %%esp, %%ecx\n\t"
        "subl %%edi, %%ecx\n\t"
        "movl %%esi, %%esp"
        : "=a"(ret), "+c"(arg1), "+d"(arg2)
        : "b"(fn)
        : "esi", "edi", "memory", "cc");
    return arg1;
}
#endif

static void delivery(const DWORD *original)
{
    DWORD p[FIELDS];
    HRESULT hr;

    memcpy(p, original, sizeof(p));
    p[0] = 0x44112233;
    printf("delivery and saving\n");
    show_registry("before");
    hr = set_params(p, 0);
    printf("  131(p,0) returned %08lx; nothing pumped yet\n", hr);
    show_registry("on return");
    pump(1000);
    show_registry("after 1 s");
    printf("  131(p,0) with the same values again\n");
    hr = set_params(p, 0);
    pump(1000);
    printf("  131(p,1) after it\n");
    set_params(p, 1);
    pump(1000);
    printf("  131(original,0)\n");
    set_params((DWORD *)original, 0);
    pump(1000);
}

static void colours(const DWORD *original)
{
    static const DWORD base[FIELDS] = {0x44112233, 0x55665544, 11, 22, 33, 44, 0};
    static const DWORD other[FIELDS] = {0x99aabbcc, 0x01020304, 90, 80, 70, 60, 1};
    DWORD p[FIELDS];
    char what[64];
    int i;

    printf("DwmGetColorizationColor against the fields (131(p,1))\n");
    show("original");
    memcpy(p, base, sizeof(p));
    set_params(p, 1);
    pump(200);
    show("base");
    for (i = 0; i < FIELDS; i++)
    {
        memcpy(p, base, sizeof(p));
        p[i] = other[i];
        set_params(p, 1);
        pump(200);
        sprintf(what, "field %d changed", i);
        show(what);
    }
    set_params((DWORD *)original, 0);
    pump(200);
}

static void ranges(const DWORD *original)
{
    static const DWORD odd[] = {0, 100, 101, 200, 0x80000000, 0xffffffff};
    DWORD p[FIELDS];
    char what[64];
    unsigned int v;
    int i;

    printf("values out of range\n");
    for (v = 0; v < sizeof(odd) / sizeof(odd[0]); v++)
    {
        HRESULT hr;

        for (i = 0; i < FIELDS; i++) p[i] = odd[v];
        hr = set_params(p, 1);
        pump(200);
        sprintf(what, "all %lx, flag 1 -> %08lx", odd[v], hr);
        show(what);
        hr = set_params(p, 0);
        pump(200);
        sprintf(what, "all %lx, flag 0 -> %08lx", odd[v], hr);
        show(what);
        show_registry(what);
    }
    printf("other flags\n");
    for (v = 2; v; v = v == 2 ? 0x100 : v == 0x100 ? 0x80000000 : 0)
    {
        DWORD saved = 0, size = sizeof(saved);

        set_params((DWORD *)original, 0);
        memcpy(p, original, sizeof(p));
        p[0] = 0x44112233;
        set_params(p, v);
        pump(200);
        RegGetValueA(HKEY_CURRENT_USER, KEY, names[0], RRF_RT_REG_DWORD, NULL, &saved, &size);
        printf("  flag %x: %s\n", v, saved == p[0] ? "saved" : "not saved");
    }
    set_params((DWORD *)original, 0);
    pump(200);
}

static void outside_writes(const DWORD *original)
{
    DWORD value = original[2] == 7 ? 8 : 7;

    printf("registry written by someone else\n");
    reg_set(names[2], value);
    pump(500);
    show("balance written");
    RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[2]);
    pump(500);
    show("balance deleted");
    reg_set(names[2], value);
    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(3000);
    show("written, DWM off and on");
    RegDeleteKeyValueA(HKEY_CURRENT_USER, KEY, names[2]);
    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(3000);
    show("deleted, DWM off and on");
    show_registry("then");
    reg_set(names[2], original[2]);
    set_params((DWORD *)original, 0);
    pump(500);
}

static void composition_off(const DWORD *original)
{
    DWORD p[FIELDS];
    HRESULT hr;

    printf("composition off\n");
    memcpy(p, original, sizeof(p));
    p[0] = 0x44112233;
    set_params(p, 1);
    pump(200);
    show("unsaved, on");
    DwmEnableComposition(DWM_EC_DISABLECOMPOSITION);
    Sleep(3000);
    pump(200);
    show("unsaved, off");
    hr = set_params(NULL, 0);
    printf("  131(NULL,0) %08lx\n", hr);
    hr = set_params(p, 1);
    printf("  131(p,1) %08lx\n", hr);
    printf("  127(NULL) %08lx\n", get_params(NULL));
    DwmEnableComposition(DWM_EC_ENABLECOMPOSITION);
    Sleep(3000);
    pump(200);
    show("on again");
    set_params((DWORD *)original, 0);
    pump(200);
}

int main(void)
{
    DWORD original[FIELDS];
    WNDCLASSA cls = {0};
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    BOOL composition = FALSE;
    HWND hidden, message_only;

    setvbuf(stdout, NULL, _IONBF, 0);
    get_params = (get_fn)(void *)GetProcAddress(dwm, (LPCSTR)127);
    set_params = (set_fn)(void *)GetProcAddress(dwm, (LPCSTR)131);
    DwmIsCompositionEnabled(&composition);
    if (!get_params || !set_params || !composition || get_params(original) != S_OK)
    {
        printf("needs ordinals 127 and 131 and composition on\n");
        return 1;
    }
    cls.lpfnWndProc = wndproc;
    cls.lpszClassName = "dwm-colorization-state";
    RegisterClassA(&cls);
    hidden = CreateWindowA(cls.lpszClassName, "h", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, 0, 0, 0, 0);
    message_only = CreateWindowA(cls.lpszClassName, "m", 0, 0, 0, 0, 0, HWND_MESSAGE, 0, 0, 0);
    SetPropA(hidden, "kind", (HANDLE)"hidden top-level");
    SetPropA(message_only, "kind", (HANDLE)"message-only");

#ifdef __i386__
    {
        DWORD p[FIELDS], color;
        BOOL opaque;

        memcpy(p, original, sizeof(p));
        printf("bytes popped: 127 %d, 131 %d, DwmGetColorizationColor (2 args) %d\n",
               popped((void *)get_params, p, 0), popped((void *)set_params, p, 1),
               popped((void *)GetProcAddress(dwm, "DwmGetColorizationColor"), &color, (unsigned)&opaque));
        set_params(original, 0);
        pump(300);
    }
#endif
    delivery(original);
    colours(original);
    ranges(original);
    composition_off(original);
    outside_writes(original);

    show("at the end");
    show_registry("at the end");
    return 0;
}
