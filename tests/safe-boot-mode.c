/* Probe: what GetOsSafeBootMode does on real Windows 8.1.
 * Our own program; public API only. Signature from the MinGW-w64 header
 * sysinfoapi.h: BOOL WINAPI GetOsSafeBootMode(PDWORD Flags).
 *
 *   safeboot.exe        call with a pointer to a DWORD preset to 12345
 *   safeboot.exe null   call with a NULL pointer (may crash: exit code shows it)
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef BOOL (WINAPI *safeboot_fn)(DWORD *);

int main(int argc, char **argv)
{
    static const char *dlls[] = { "kernel32.dll", "kernelbase.dll" };
    safeboot_fn fn = NULL;
    int i;

    setvbuf(stdout, NULL, _IONBF, 0);  /* keep output if the NULL call crashes */
    for (i = 0; i < 2; i++)
    {
        HMODULE mod = GetModuleHandleA(dlls[i]);
        FARPROC p = mod ? GetProcAddress(mod, "GetOsSafeBootMode") : NULL;
        printf("%s exports GetOsSafeBootMode: %s\n", dlls[i], p ? "yes" : "no");
        if (p && !fn) fn = (safeboot_fn)p;
    }
    printf("GetSystemMetrics(SM_CLEANBOOT) = %d\n", GetSystemMetrics(SM_CLEANBOOT));
    if (!fn) return 2;

    if (argc > 1 && !strcmp(argv[1], "null"))
    {
        BOOL ret;
        SetLastError(777);
        ret = fn(NULL);
        printf("NULL pointer: return = %d, GetLastError = %lu\n", ret, GetLastError());
    }
    else
    {
        DWORD flags = 12345;
        BOOL ret;
        SetLastError(777);
        ret = fn(&flags);
        printf("flags before = 12345, return = %d, flags after = %lu, GetLastError = %lu\n",
               ret, flags, GetLastError());
    }
    return 0;
}
