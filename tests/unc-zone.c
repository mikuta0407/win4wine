/* The security zone of a network path (Wine patch urlmon-unc-intranet).
 *
 * Windows puts a UNC path whose server name has no dot (\\laptop\Public) in
 * the Local intranet zone while ZoneMap's UNCAsIntranet is on (its default);
 * a server name with dots or an address stays in the Internet zone. XP's My
 * Network Places groups a network place by this zone: "Local Network" or
 * "The Internet". Wine registers UNCAsIntranet but did not read it, and put
 * every UNC path in the Internet zone.
 *
 * The probe asks IInternetSecurityManager::MapUrlToZone for each case.
 * Runs on XP too. Exit code 0 when every case passes.
 *
 *   unc-zone-test.exe
 */
#define COBJMACROS
#include <windows.h>
#include <urlmon.h>
#include <stdio.h>

static const struct
{
    const WCHAR *url;
    DWORD zone;
} cases[] =
{
    { L"\\\\laptop\\Public", URLZONE_INTRANET },
    { L"\\\\laptop\\Public\\picture.jpg", URLZONE_INTRANET },
    { L"file://laptop/Public", URLZONE_INTRANET },
    { L"\\\\laptop.example.com\\Public", URLZONE_INTERNET },
    { L"\\\\192.168.1.5\\Public", URLZONE_INTERNET },
    { L"file:///C:/windows/", URLZONE_LOCAL_MACHINE },
};

int wmain(void)
{
    IInternetSecurityManager *manager;
    int failed = 0;
    unsigned int i;

    CoInitialize(NULL);
    if (FAILED(CoInternetCreateSecurityManager(NULL, &manager, 0)))
    {
        printf("FAIL no security manager\n");
        return 1;
    }
    for (i = 0; i < ARRAYSIZE(cases); i++)
    {
        DWORD zone = 0xdead;
        HRESULT hr = IInternetSecurityManager_MapUrlToZone(manager, cases[i].url, &zone, 0);
        int good = hr == S_OK && zone == cases[i].zone;

        if (!good) failed++;
        printf("%s %ls: zone %lu, hr %#lx (expected zone %lu)\n", good ? "PASS" : "FAIL", cases[i].url,
               zone, (unsigned long)hr, cases[i].zone);
    }
    IInternetSecurityManager_Release(manager);
    CoUninitialize();
    return failed;
}
