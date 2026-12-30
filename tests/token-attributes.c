/* token-attributes: NtQuerySecurityAttributesToken for an ordinary program (Wine patch 0502).
 *   token-attributes-test */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
int main()
{
    LONG(WINAPI * q)(HANDLE, UNICODE_STRING *, ULONG, void *, ULONG, ULONG *) =
        (void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtQuerySecurityAttributesToken");
    printf("%p\n", q);
    if (!q) return 0;
    HANDLE t;
    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t);
    BYTE b[4096];
    ULONG n;
    static const WCHAR *nm[] = {L"WIN://SYSAPPID", L"WIN://PKG", L"TSA://ProcUnique", L"EDP://ALLOWED", L"nothing"};
    for (int i = 0; i < 5; i++) {
        UNICODE_STRING u;
        RtlInitUnicodeString(&u, nm[i]);
        for (int l = 0; l <= 4096; l += l ? 4000 : 96) {
            n = 0xdeadbeef;
            memset(b, 0xcc, sizeof b);
            LONG s = q(t, &u, 1, l ? b : 0, l, &n);
            printf("%ls len %d -> %lx ret %lx:", nm[i], l, s, n);
            if (!s || l)
                for (int k = 0; k < 16; k++) printf(" %02x", b[k]);
            printf("\n");
            if (l == 4096) break;
        }
    }
    for (int l = 0; l <= 4096; l += 4096) {
        n = 0xdeadbeef;
        memset(b, 0xcc, sizeof b);
        LONG s = q(t, 0, 0, l ? b : 0, l, &n);
        printf("all len %d -> %lx ret %lx:", l, s, n);
        for (int k = 0; k < 48; k++) printf(" %02x", b[k]);
        printf("\n");
    }
    {
        UNICODE_STRING u;
        RtlInitUnicodeString(&u, nm[0]);
        n = 0xdeadbeef;
        LONG s = q((HANDLE)0x1234, &u, 1, b, 4096, &n);
        printf("bad handle %lx %lx\n", s, n);
        s = q((HANDLE)-4, &u, 1, b, 4096, &n);
        printf("pseudo %lx %lx\n", s, n);
        HANDLE t2;
        OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &t2);
        s = q(t2, &u, 1, b, 4096, &n);
        printf("no query %lx %lx\n", s, n);
        s = q(t, &u, 1, b, 4096, 0);
        printf("no length %lx\n", s);
    }
    return 0;
}
