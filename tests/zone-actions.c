/* zone-actions: how the security manager answers ProcessUrlAction for the shell's actions, with
 * several flags, contexts and sizes (Wine patch 0481).
 *   zone-actions-test
 * On Windows: allowed S_OK, not allowed or a question with PUAF_NOUI S_FALSE, an unknown
 * action E_FAIL; the policy is written when it has 4 bytes. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <urlmon.h>
#include <stdio.h>

int main(void)
{
    static const WCHAR *urls[] = {L"C:\\folder", L"C:\\folder\\a.zip", L"file:///C:/folder",
                                  L"http://www.example.com/a.zip", L"\\\\server\\share\\a.exe"};
    static const DWORD acts[] = {0x1806, 0x1807, 0x1808, 0x1802, 0x1803, 0x1804, 0x1a00, 0x2700, 0x270b};
    static const DWORD flags[] = {0, 1, 3, 0x200b, 0x2003};
    IInternetSecurityManager *m;
    HRESULT hr;
    int u, a, f;
    DWORD c;
    CoInitialize(0);
    hr = CoInternetCreateSecurityManager(0, &m, 0);
    printf("create %lx\n", hr);
    for (u = 0; u < 5; u++) {
        DWORD z = 99;
        hr = IInternetSecurityManager_MapUrlToZone(m, urls[u], &z, 0);
        printf("%ls zone %lx %ld\n", urls[u], hr, z);
        for (a = 0; a < 9; a++)
            for (f = 0; f < 5; f++) {
                if (!(flags[f] & 1)) continue;
                printf(" %lx/%lx:", acts[a], flags[f]);
                for (c = 0; c < 6; c++) {
                    DWORD ctx = c == 5 ? 0xffffffff : 0, p = 0xcccccccc;
                    BYTE *pc = c ? (BYTE *)&ctx : 0;
                    DWORD cb = c == 0 ? 0 : c == 2 ? 0 : c == 3 ? 2 : 4;
                    DWORD size = c == 4 ? 2 : 4;
                    hr = IInternetSecurityManager_ProcessUrlAction(m, urls[u], acts[a], (BYTE *)&p, size, pc, cb,
                                                                   flags[f], 0);
                    printf(" %lx,%lx", hr, p);
                }
                printf("\n");
            }
    }
    for (c = 0; c < 7; c++) {
        DWORD p = 0xcccccccc;
        hr = IInternetSecurityManager_ProcessUrlAction(m, urls[0], 0x1806, (BYTE *)&p, c, 0, 0, 1, 0);
        printf("size %lu %lx %lx;", c, hr, p);
    }
    hr = IInternetSecurityManager_ProcessUrlAction(m, urls[0], 0x1806, 0, 0, 0, 0, 1, 0);
    printf(" null %lx;", hr);
    {
        DWORD p = 0xcccccccc;
        hr = IInternetSecurityManager_ProcessUrlAction(m, urls[0], 0x1806, (BYTE *)&p, 4, 0, 0, 1, 1);
        printf(" reserved %lx %lx\n", hr, p);
    }
    return 0;
}
