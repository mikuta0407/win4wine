/* internet-folder: the items that the Internet folder makes of addresses: names, attributes, icon,
 * tip and data, and those of SHParseDisplayName (Wine patch 0507).
 *   internet-folder-test */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
DEFINE_GUID(IID_IExtractIconW_, 0x214FA, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
DEFINE_GUID(IID_IExtractIconA_, 0x214EB, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
DEFINE_GUID(IID_IQueryInfo_, 0x21500, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46);
DEFINE_GUID(IID_IQueryAss_, 0xC46CA590, 0x3C3F, 0x11D2, 0xBE, 0xE6, 0, 0, 0xF8, 0x05, 0xCA, 0x57);
DEFINE_GUID(C_Int, 0x871C5380, 0x42A0, 0x1069, 0xA2, 0xEA, 0x08, 0x00, 0x2B, 0x30, 0x30, 0x9D);
static void hex(const void *p, int n)
{
    for (int i = 0; i < n; i++) printf("%02x", ((BYTE *)p)[i]);
}
static void names(IShellFolder *f, LPCITEMIDLIST c)
{
    DWORD fl[] = {0, 1, 0x4000, 0x8000, 0x8001, 0xc000, 0x1000, 0x1001};
    for (int i = 0; i < 8; i++) {
        STRRET r = {.uType = 9};
        HRESULT h = IShellFolder_GetDisplayNameOf(f, c, fl[i], &r);
        WCHAR b[300] = L"";
        printf("  name %lx %08lx type %u", fl[i], h, r.uType);
        if (h == S_OK) {
            StrRetToBufW(&r, c, b, 300);
            printf(" %ls", b);
        }
        printf("\n");
    }
}
int main()
{
    setvbuf(stdout, 0, _IONBF, 0);
    SetErrorMode(3);
    CoInitialize(0);
    const WCHAR *u[] = {L"http://example.com/a b?q=1#x",
                        L"example.com",
                        L"www.example.com",
                        L"mailto:a@b.c",
                        L"abc",
                        L"https://example.com",
                        L"res://a.dll/1",
                        L"search-ms:query=a",
                        L"nosuch:abc",
                        L"http:",
                        L"",
                        L"file:///C:/Windows",
                        L"about:blank",
                        L"ftp://a/b",
                        L"javascript:1"};
    IShellFolder *f = 0;
    HRESULT h = CoCreateInstance(&C_Int, 0, CLSCTX_INPROC, &IID_IShellFolder, (void **)&f);
    printf("create %08lx\n", h);
    if (!f) return 1;
    const GUID *g[] = {&IID_IShellFolder2,  &IID_IPersistFolder,  &IID_IPersistFolder2,    &IID_IPersistFolder3,
                       &IID_IContextMenu,   &IID_IShellIcon,      &IID_IShellIcon,         &IID_IDelegateFolder,
                       &IID_IExtractIconW_, &IID_IObjectWithSite, &IID_IShellPropSheetExt, &IID_IClassFactory};
    const char *gn[] = {"SF2", "PF", "PF2", "PF3", "CM", "SI", "SIO", "DF", "EI", "OWS", "PSE", "CF"};
    for (int i = 0; i < 12; i++) {
        IUnknown *x = 0;
        h = IShellFolder_QueryInterface(f, g[i], (void **)&x);
        printf("%s %08lx ", gn[i], h);
        if (x) IUnknown_Release(x);
    }
    printf("\n");
    LPITEMIDLIST root = 0;
    SHParseDisplayName(L"::{871C5380-42A0-1069-A2EA-08002B30309D}", 0, &root, 0, 0);
    printf("root %p ", root);
    if (root) hex(root, ILGetSize(root));
    IPersistFolder *pf = 0;
    IShellFolder_QueryInterface(f, &IID_IPersistFolder, (void **)&pf);
    if (pf) {
        h = IPersistFolder_Initialize(pf, root);
        printf(" init %08lx\n", h);
    }
    for (int i = 0; i < 15; i++) {
        LPITEMIDLIST p = 0;
        ULONG e = 77, a = 0xffffffff;
        WCHAR b[300];
        wcscpy(b, u[i]);
        h = IShellFolder_ParseDisplayName(f, 0, 0, b, &e, &p, &a);
        printf("%ls: %08lx eaten %lu attr %08lx\n", u[i], h, e, a);
        if (p) {
            printf("  ");
            hex(p, ILGetSize(p));
            printf("\n");
            ULONG q = 0xffffffff;
            LPCITEMIDLIST c = p;
            h = IShellFolder_GetAttributesOf(f, 1, &c, &q);
            printf("  attrs %08lx %08lx\n", h, q);
            if (i < 4) {
                names(f, p);
                IUnknown *x;
                const GUID *o[] = {&IID_IContextMenu, &IID_IExtractIconW_, &IID_IDataObject, &IID_IQueryInfo_,
                                   &IID_IQueryAss_,   &IID_IExtractIconA_, &IID_IDropTarget, &IID_IShellLinkW};
                const char *on[] = {"CM", "EIW", "DO", "QI", "QA", "EIA", "DT", "SL"};
                for (int k = 0; k < 8; k++) {
                    x = 0;
                    h = IShellFolder_GetUIObjectOf(f, 0, 1, &c, o[k], 0, (void **)&x);
                    printf("  %s %08lx", on[k], h);
                    if (x && k == 1) {
                        typedef HRESULT(WINAPI * GL)(void *, UINT, WCHAR *, UINT, int *, UINT *);
                        WCHAR l[300] = L"";
                        int n = 0;
                        UINT z = 0;
                        GL gl = (GL)(*(void ***)x)[3];
                        h = gl(x, 0, l, 300, &n, &z);
                        printf(" [%08lx %ls %d %x]", h, l, n, z);
                    }
                    if (x && k == 0) {
                        HMENU m = CreatePopupMenu();
                        h = IContextMenu_QueryContextMenu((IContextMenu *)x, m, 0, 1, 999, 0);
                        printf(" [%08lx", h);
                        for (int j = 0; j < GetMenuItemCount(m); j++) {
                            WCHAR t[99] = L"";
                            GetMenuStringW(m, j, t, 99, MF_BYPOSITION);
                            printf(" '%ls'", t);
                            char vb[99] = "";
                            IContextMenu_GetCommandString((IContextMenu *)x, GetMenuItemID(m, j) - 1, GCS_VERBA, 0,
                                                          vb, 99);
                            printf("=%s", vb);
                        }
                        printf(" default %d]", GetMenuDefaultItem(m, TRUE, 0));
                    }
                    if (x) IUnknown_Release(x);
                }
                printf("\n");
                x = 0;
                h = IShellFolder_BindToObject(f, p, 0, &IID_IShellFolder, (void **)&x);
                printf("  bind %08lx\n", h);
                x = 0;
                h = IShellFolder_BindToStorage(f, p, 0, &IID_IStream, (void **)&x);
                printf("  storage %08lx\n", h);
            }
        }
    }
    {
        LPITEMIDLIST p1 = 0, p2 = 0;
        ULONG e;
        IShellFolder_ParseDisplayName(f, 0, 0, (WCHAR *)L"http://a/", &e, &p1, 0);
        IShellFolder_ParseDisplayName(f, 0, 0, (WCHAR *)L"http://b/", &e, &p2, 0);
        printf("compare %08lx %08lx %08lx\n", IShellFolder_CompareIDs(f, 0, p1, p2),
               IShellFolder_CompareIDs(f, 0, p2, p1), IShellFolder_CompareIDs(f, 0, p1, p1));
        IEnumIDList *n = 0;
        h = IShellFolder_EnumObjects(f, 0, 0x60, &n);
        printf("enum %08lx %p\n", h, n);
        ULONG at = 0xffffffff;
        h = IShellFolder_GetAttributesOf(f, 0, 0, &at);
        printf("own %08lx %08lx\n", h, at);
        IUnknown *v = 0;
        h = IShellFolder_CreateViewObject(f, 0, &IID_IShellView, (void **)&v);
        printf("view %08lx\n", h);
    }
    return 0;
}
