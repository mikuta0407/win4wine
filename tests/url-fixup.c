/* url-fixup: what UrlFixupW makes of 90 addresses (Wine patch 0506).
 *   url-fixup-test */
#include <windows.h>
#include <stdio.h>
int main()
{
    SetErrorMode(3);
    setvbuf(stdout, 0, _IONBF, 0);
    HRESULT(WINAPI * f)(const WCHAR *, WCHAR *, DWORD) =
        (void *)GetProcAddress(LoadLibraryA("shlwapi"), "UrlFixupW");
    if (!f) f = (void *)GetProcAddress(LoadLibraryA("shlwapi"), (char *)462);
    printf("have %d\n", !!f);
    if (!f) return 0;
    const WCHAR *u[] = {L"http://example.com/a",
                        L"htp://example.com",
                        L"htt://x",
                        L"http:/x",
                        L"http:x",
                        L"http//x.com",
                        L"http:\\\\x.com\\y",
                        L"http;//x.com",
                        L"ttp://x",
                        L"http:///x",
                        L"http:////x",
                        L"HTTP://X",
                        L"hhttp://x",
                        L"htttp://x",
                        L"hppt://x",
                        L"http:// x",
                        L" http://x",
                        L"https:/x",
                        L"htps://x",
                        L"httpss://x",
                        L"ftp:/x",
                        L"ft://x",
                        L"ftpp://x",
                        L"flie:///c:/x",
                        L"file:/c:/x",
                        L"file://c:/x",
                        L"file:c:/x",
                        L"file://///s/x",
                        L"mailto:a",
                        L"mialto:a",
                        L"malito:a@b",
                        L"www.x.com",
                        L"www,x,com",
                        L"x.com",
                        L"abc",
                        L"",
                        L"c:\\x",
                        L"res:/x",
                        L"about:x",
                        L"abuot:x",
                        L"news:x",
                        L"gopher:/x",
                        L"xyz:/x",
                        L"xyz://x",
                        L"://x",
                        L"//x",
                        L"\\\\x\\y",
                        L"ttp:x",
                        L"p://x",
                        L"h://x",
                        L"httq://x",
                        L"nttp://x",
                        L"http::/x",
                        L"http:://x",
                        L"http://x y",
                        L"http://www,x,com",
                        L"javascrpt:a",
                        L"javascript:a",
                        L"https//x.com",
                        L"hhtp://x",
                        L"thtp://x",
                        L"httpx://x",
                        L"htp:x",
                        L"http:/x/y//z",
                        L"ftp//x",
                        L"ms-help://x",
                        L"search-ms:x",
                        L"shell:x",
                        L"shel:x",
                        L"http",
                        L"http:",
                        L"http:/",
                        L"http://",
                        L"htp",
                        L"htp:",
                        L"file:",
                        L"file",
                        L"local://x",
                        L"vbscript:x",
                        L"tnet://x",
                        L"telnet:/x",
                        L"snews:x",
                        L"nntp:/x",
                        L"wais:/x",
                        L"mk:x",
                        L"mk:@x",
                        L"ldap:/x",
                        L"ldap://x",
                        L"file:\\\\s\\x",
                        L"file:/\\x",
                        L"file:////s/x"};
    for (unsigned i = 0; i < sizeof(u) / sizeof(*u); i++) {
        WCHAR b[300];
        wcscpy(b, L"zz");
        HRESULT h = f(u[i], b, 300);
        printf("%ls|%08lx|%ls\n", u[i], h, b);
    }
    WCHAR b[300];
    for (int n = 0; n < 14; n++) {
        wcscpy(b, L"zzzzzzzzzzzzzzzzzzzzz");
        HRESULT h = f(L"htp://ab.c", b, n);
        printf("n %d %08lx %.30ls\n", n, h, b);
    }
    for (int n = 0; n < 13; n++) {
        wcscpy(b, L"zzzzzzzzzzzzzzzzzzzzz");
        HRESULT h = f(L"http://ab.c", b, n);
        printf("m %d %08lx %.30ls\n", n, h, b);
    }
    wcscpy(b, L"htp://ab.c");
    HRESULT h = f(b, b, 300);
    printf("same %08lx %ls\n", h, b);
    printf("null \n");
    printf("%08lx\n", f(0, b, 300));
}
