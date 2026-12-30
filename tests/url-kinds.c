/* url-kinds: the scheme that ParseURL gives for the kinds of addresses that the shell knows (Wine
 * patch 0506).
 *   url-kinds-test */
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
int main()
{
    const WCHAR *n[] = {L"ftp",
                        L"http",
                        L"gopher",
                        L"mailto",
                        L"news",
                        L"nntp",
                        L"telnet",
                        L"wais",
                        L"file",
                        L"mk",
                        L"https",
                        L"shell",
                        L"snews",
                        L"local",
                        L"javascript",
                        L"vbscript",
                        L"about",
                        L"res",
                        L"ms-shell-rooted",
                        L"ms-shell-idlist",
                        L"hcp",
                        L"mshelp",
                        L"ms-help",
                        L"mshelp",
                        L"ms-shell-device",
                        L"wildcard",
                        L"*",
                        L"search-ms",
                        L"search",
                        L"knownfolder",
                        L"KnownFolder",
                        L"ms-settings",
                        L"livecall",
                        L"jscript",
                        L"msshellrooted",
                        L"msshelldevice",
                        L"ldap",
                        L"feed",
                        L"data",
                        L"microsoft-edge",
                        L"zune",
                        L"mms"};
    for (int i = 0; i < 42; i++) {
        WCHAR u[80];
        wsprintfW(u, L"%s:abc", n[i]);
        PARSEDURLW p = {.cbSize = sizeof p};
        HRESULT h = ParseURLW(u, &p);
        WCHAR c[99] = L"";
        DWORD k = 99;
        HRESULT q = UrlCanonicalizeW(u, c, &k, 0);
        WCHAR t[99] = L"";
        k = 99;
        HRESULT z = UrlGetPartW(u, t, &k, URL_PART_SCHEME, 0);
        printf("%ls %08lx %u | %08lx %ls | %08lx %ls | is %d %d\n", u, h, p.nScheme, q, c, z, t,
               UrlIsW(u, URLIS_URL), UrlIsW(u, URLIS_OPAQUE));
    }
    return 0;
}
