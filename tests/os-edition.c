/* What GetVersionEx says about the edition: XP Professional is product type 1
 * (workstation) with suite mask 0x100 (VER_SUITE_SINGLEUSERTS) and none of the
 * server suites. And what IsOS (shlwapi, by ordinal 437) says of the editions:
 * XP's logo screen saver (logon.scr) picks its picture from those answers. On
 * XP Professional only OS_PROFESSIONAL (0x14) of the ones listed is TRUE. */
#include <windows.h>
#include <stdio.h>
int main(void)
{
    OSVERSIONINFOEXA v;
    ZeroMemory(&v, sizeof(v));
    v.dwOSVersionInfoSize = sizeof(v);
    if (!GetVersionExA((OSVERSIONINFOA *)&v)) return 2;
    printf("%lu.%lu product type %u suite mask 0x%x\n", v.dwMajorVersion, v.dwMinorVersion, v.wProductType, v.wSuiteMask);
    {
        /* OS_HOME, PROFESSIONAL, DATACENTER, ADVSERVER, SERVER, ANYSERVER, WEBSERVER, SMALLBUSINESSSERVER */
        static const DWORD ids[] = {0x13, 0x14, 0x15, 0x16, 0x17, 0x1d, 0x1f, 0x20};
        BOOL (WINAPI *is_os)(DWORD) = (void *)GetProcAddress(LoadLibraryA("shlwapi.dll"), (const char *)437);
        int bad = v.wProductType != VER_NT_WORKSTATION ||
                  (v.wSuiteMask & (VER_SUITE_DATACENTER | VER_SUITE_ENTERPRISE | VER_SUITE_PERSONAL));
        unsigned int i;
        if (!is_os) return 2;
        for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
        {
            BOOL got = !!is_os(ids[i]);
            printf("IsOS(0x%lx) = %d\n", ids[i], got);
            if (got != (ids[i] == 0x14)) bad = 1;
        }
        printf("%s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    }
}
