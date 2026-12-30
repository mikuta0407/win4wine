/* activation-filter: which classes CoRegisterActivationFilter's object is asked about, and what
 * its answers do (Wine patch 0513).
 *   activation-filter-test
 * Windows 8.1 and 10 ask it before every class that the program makes; an empty answer (GUID_NULL)
 * means the class that was asked for. */
#define COBJMACROS
#include <initguid.h>
#include <shlobj.h>
#include <windows.h>
#include <stdio.h>
static const GUID W4 = {0xde5bf786, 0x477a, 0x11d2, {0x83, 0x9d, 0x00, 0xc0, 0x4f, 0xd9, 0x18, 0xd0}};
static int mode;
static HRESULT WINAPI qi(void *t, REFIID r, void **o)
{
    (void)r;
    *o = t;
    return S_OK;
}
static ULONG WINAPI ar(void *t)
{
    (void)t;
    return 1;
}
static HRESULT WINAPI ha(void *t, DWORD type, REFCLSID c, CLSID *rep)
{
    (void)t;
    printf("[type %lu %08lx in %08lx]", type, c->Data1, rep->Data1);
    CLSID z = {0}, m = {0x4657278a, 0x411b, 0x11d2, {0x83, 0x9a, 0, 0xc0, 0x4f, 0xd9, 0x18, 0xd0}};
    if (mode == 1) *rep = z;
    if (mode == 2) *rep = m;
    if (mode == 3) {
        *rep = *c;
        return S_FALSE;
    }
    if (mode == 4) return E_ACCESSDENIED;
    if (mode == 5) return S_FALSE;
    return S_OK;
}
static void *vt[] = {qi, ar, ar, ha};
static void *obj = vt;
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    SetErrorMode(3);
    CoInitialize(0);
    HRESULT(WINAPI * cf)(void *) = (void *)GetProcAddress(LoadLibraryA("ole32"), "CoRegisterActivationFilter");
    if (!cf) return puts("no");
    cf(&obj);
    CLSID c = {0x13709620, 0xc279, 0x11ce, {0xa4, 0x9e, 0x44, 0x45, 0x53, 0x54, 0, 0}};
    for (mode = 0; mode < 6; mode++) {
        IUnknown *u = 0;
        HRESULT h = CoCreateInstance(&c, 0, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u);
        IPersist *p = 0;
        CLSID g = {0};
        if (u) {
            IUnknown_QueryInterface(u, &IID_IPersist, (void **)&p);
            if (p) IPersist_GetClassID(p, &g);
        }
        printf(" mode %d create %08lx", mode, h);
        IUnknown *d = 0;
        if (u) {
            IUnknown_QueryInterface(u, &W4, (void **)&d);
        }
        printf(" is drag helper %d\n", d != 0);
    }
    mode = 0;
    MULTI_QI q = {.pIID = &IID_IUnknown};
    HRESULT h = CoCreateInstanceEx(&c, 0, CLSCTX_INPROC_SERVER, 0, 1, &q);
    printf(" ex %08lx\n", h);
    return 0;
}
