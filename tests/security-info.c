/* security-info: GetNamedSecurityInfo and GetFileSecurity of a file for each part of the security
 * information (Wine patch 0492).
 *   security-info-test [FILE] */
#include <windows.h>
#include <aclapi.h>
#include <stdio.h>
int main(int c, char **v)
{
    WCHAR p[260];
    MultiByteToWideChar(0, 0, c > 1 ? v[1] : "c:\\windows\\win.ini", -1, p, 260);
    static const DWORD si[] = {1, 2, 4, 7, 8, 0x10, 0x20, 0x40, 0x27, 0x30, 0x80, 0x100};
    for (int i = 0; i < 12; i++) {
        PSECURITY_DESCRIPTOR sd = 0;
        PSID o = 0, g = 0;
        PACL d = 0, s = 0;
        DWORD r = GetNamedSecurityInfoW(p, SE_FILE_OBJECT, si[i], si[i] & 1 ? &o : 0, si[i] & 2 ? &g : 0,
                                        si[i] & 4 ? &d : 0, si[i] & ~7 ? &s : 0, &sd);
        SECURITY_DESCRIPTOR_CONTROL k = 0;
        DWORD rv = 0;
        if (sd) GetSecurityDescriptorControl(sd, &k, &rv);
        printf("named %lx: %lu sd %d ctl %x sacl %d (%d aces) dacl %d owner %d", si[i], r, !!sd, k, !!s,
               s ? s->AceCount : -1, !!d, !!o);
        BYTE b[4096];
        DWORD n = 0;
        SetLastError(0);
        BOOL q = GetFileSecurityW(p, si[i], b, 4096, &n);
        printf(" | file %d %lu len %lu ctl %x", q, GetLastError(), n, q ? ((SECURITY_DESCRIPTOR *)b)->Control : 0);
        HANDLE f = CreateFileW(p, READ_CONTROL, 7, 0, 3, 0x02000000, 0);
        DWORD w = 0;
        PSECURITY_DESCRIPTOR s2 = 0;
        w = GetSecurityInfo(f, SE_FILE_OBJECT, si[i], 0, 0, 0, 0, &s2);
        printf(" | handle %lu %d\n", w, !!s2);
        CloseHandle(f);
    }
    return 0;
}
