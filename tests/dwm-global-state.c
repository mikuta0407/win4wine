/* What dwmapi ordinal 107 (DwmpGetGlobalState, no public description) does on
 * Windows 7: what it returns, which bytes of a buffer it writes with
 * transparency on and off and with composition off, and, in the 32-bit build,
 * how many argument bytes it takes off the stack. Only calls and observes;
 * it puts transparency and composition back as they were.
 *   i686-w64-mingw32-gcc -O2 -Wall -o gs32.exe dwm-global-state.c -ldwmapi
 *   x86_64-w64-mingw32-gcc -O2 -Wall -o gs64.exe dwm-global-state.c -ldwmapi */
#include <windows.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string.h>

typedef HRESULT (WINAPI *state_fn)(void *);
typedef HRESULT (WINAPI *get_fn)(DWORD *);
typedef HRESULT (WINAPI *set_fn)(DWORD *, UINT);

static state_fn get_state;

/* The caller of Windows 7's Window Color page passes five words: the size
 * (20), a mask (7) and three it wants filled. */
static void show(const char *what)
{
    static const DWORD masks[] = {7, 1, 2, 4, 0, 8, 0xf};
    static const DWORD sizes[] = {20, 16, 24};
    BOOL composed = FALSE;
    DWORD w[8];
    unsigned m, i;

    DwmIsCompositionEnabled(&composed);
    for (m = 0; m < sizeof(masks) / sizeof(*masks) + 2; m++)
    {
        HRESULT hr;
        for (i = 0; i < 8; i++) w[i] = 0xcccccccc;
        w[0] = m < 7 ? 20 : sizes[m - 6];
        w[1] = m < 7 ? masks[m] : 7;
        hr = get_state(w);
        printf("%-18s composed=%d size=%lu mask=%lx hr=%08lx :", what, composed,
               (unsigned long)(m < 7 ? 20 : sizes[m - 6]), (unsigned long)(m < 7 ? masks[m] : 7), (unsigned long)hr);
        for (i = 0; i < 6; i++) printf(" %08lx", (unsigned long)w[i]);
        printf("\n");
    }
}

int main(void)
{
    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    get_fn get_params = (get_fn)(void *)GetProcAddress(dwm, MAKEINTRESOURCEA(127));
    set_fn set_params = (set_fn)(void *)GetProcAddress(dwm, MAKEINTRESOURCEA(131));
    DWORD saved[7], changed[7];

    get_state = (state_fn)(void *)GetProcAddress(dwm, MAKEINTRESOURCEA(107));
    if (!get_state || !get_params || !set_params) { printf("missing export\n"); return 1; }
    if (get_params(saved) != S_OK) { printf("cannot read the window colour\n"); return 1; }
    printf("opaque blend now: %lu\n", (unsigned long)saved[6]);

#ifdef __i386__
    {
        unsigned char buf[64];
        int popped;
        HRESULT hr;
        void *arg = buf;
        void *fn = (void *)get_state;

        /* push four words, call, and see how many the callee removed */
        __asm__ volatile("movl %%esp, %%esi\n\t"
                         "andl $-16, %%esp\n\t"
                         "pushl $0\n\t" "pushl $0\n\t" "pushl $0\n\t" "pushl %%ecx\n\t"
                         "movl %%esp, %%edi\n\t"
                         "call *%%eax\n\t"
                         "movl %%esp, %%ebx\n\t"
                         "subl %%edi, %%ebx\n\t"
                         "movl %%esi, %%esp"
                         : "=a"(hr), "=b"(popped), "+c"(arg)
                         : "0"(fn)
                         : "edx", "esi", "edi", "memory", "cc");
        printf("32-bit: hr=%08lx, callee removed %d argument bytes\n", (unsigned long)hr, popped);
    }
#endif

    show("as found");
    printf("null pointer: hr=%08lx\n", (unsigned long)get_state(NULL));

    memcpy(changed, saved, sizeof(saved));
    changed[6] = !saved[6];
    set_params(changed, 1);             /* preview only: not written to the registry */
    Sleep(1500);
    show(changed[6] ? "transparency off" : "transparency on");
    set_params(saved, 1);
    Sleep(1500);
    show("put back");

    printf("disable: hr=%08lx\n", (unsigned long)DwmEnableComposition(DWM_EC_DISABLECOMPOSITION));
    Sleep(3000);
    show("composition off");
    printf("enable: hr=%08lx\n", (unsigned long)DwmEnableComposition(DWM_EC_ENABLECOMPOSITION));
    Sleep(3000);
    show("composition back");
    return 0;
}
