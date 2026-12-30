/* libraries: the libraries and their folders as the shell lists them.
 *   libraries-test
 * Windows 8 and later: Documents, Music, Pictures and Videos with the user's and the public folder. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
DEFINE_GUID(K_DocLib, 0x7B0DB17D, 0x9CD2, 0x4A93, 0x97, 0x33, 0x46, 0xCC, 0x89, 0x02, 0x2E, 0x7C);
DEFINE_GUID(K_Doc, 0xFDD39AD0, 0x238F, 0x46AF, 0xAD, 0xB4, 0x6C, 0x85, 0x48, 0x03, 0x69, 0xC7);
static void item(const char *n, HRESULT h, IShellItem *i)
{
    printf("%s %08lx", n, h);
    if (h == S_OK && i) {
        WCHAR *s = 0;
        HRESULT q = IShellItem_GetDisplayName(i, SIGDN_DESKTOPABSOLUTEPARSING, &s);
        printf(" %ls", q ? L"?" : s);
        s = 0;
        q = IShellItem_GetDisplayName(i, SIGDN_FILESYSPATH, &s);
        printf(" | %08lx %ls", q, q ? L"" : s);
        SFGAOF a = 0;
        IShellItem_GetAttributes(i, 0xffffffff, &a);
        printf(" attr %08lx", a);
    }
    printf("\n");
}
int main()
{
    CoInitialize(0);
    IShellItem *i = 0;
    HRESULT h;
    h = SHGetKnownFolderItem(&K_DocLib, 0, 0, &IID_IShellItem, (void **)&i);
    item("doclib item", h, i);
    IShellLibrary *l = 0;
    h = CoCreateInstance(&CLSID_ShellLibrary, 0, CLSCTX_INPROC, &IID_IShellLibrary, (void **)&l);
    printf("create %08lx\n", h);
    if (l) {
        h = IShellLibrary_LoadLibraryFromKnownFolder(l, &K_DocLib, STGM_READ);
        printf("load %08lx\n", h);
        for (int t = 1; t < 4; t++) {
            IShellItem *d = 0;
            h = IShellLibrary_GetDefaultSaveFolder(l, t, &IID_IShellItem, (void **)&d);
            printf("type %d ", t);
            item("save folder", h, d);
        }
        for (int t = 1; t < 4; t++) {
            IShellItemArray *a = 0;
            h = IShellLibrary_GetFolders(l, t, &IID_IShellItemArray, (void **)&a);
            DWORD c = 0;
            if (a) IShellItemArray_GetCount(a, &c);
            printf("folders %d %08lx %lu\n", t, h, c);
            for (DWORD k = 0; k < c; k++) {
                IShellItem *d = 0;
                h = IShellItemArray_GetItemAt(a, k, &d);
                item("  folder", h, d);
                if (d) {
                    IShellItem *z = 0;
                    h = IShellLibrary_ResolveFolder(l, d, 1000, &IID_IShellItem, (void **)&z);
                    item("  resolved", h, z);
                }
            }
        }
    }
    i = 0;
    h = SHGetKnownFolderItem(&K_Doc, 0, 0, &IID_IShellItem, (void **)&i);
    item("documents", h, i);
    WCHAR *p = 0;
    h = SHGetKnownFolderPath(&K_Doc, 0, 0, &p);
    printf("path %08lx %ls\n", h, p);
    i = 0;
    h = SHCreateItemFromParsingName(p, 0, &IID_IShellItem, (void **)&i);
    item("parsed", h, i);
    return 0;
}
