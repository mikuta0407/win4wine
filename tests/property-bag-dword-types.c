/* For each VARIANT: PSPropertyBag_ReadDWORD (bag answers it), VariantToUInt32, PropVariantToUInt32
   (same value as a PROPVARIANT) and VariantChangeType(VT_UI4), side by side. */
#define COBJMACROS
#include <windows.h>
#include <ocidl.h>
#include <propidl.h>
#include <stdio.h>
typedef HRESULT (WINAPI *rd_t)(IPropertyBag *, LPCWSTR, DWORD *);
typedef HRESULT (WINAPI *v2u_t)(const VARIANT *, ULONG *);
typedef HRESULT (WINAPI *p2u_t)(const PROPVARIANT *, ULONG *);
static int cur;
static void make(int i, VARIANT *v)
{
    VariantInit(v);
    switch (i) {
    case 0: V_VT(v) = VT_I4; V_I4(v) = -1; break;
    case 1: V_VT(v) = VT_I4; V_I4(v) = -5; break;
    case 2: V_VT(v) = VT_I2; V_I2(v) = -1; break;
    case 3: V_VT(v) = VT_I1; V_I1(v) = -1; break;
    case 4: V_VT(v) = VT_I8; V_I8(v) = -1; break;
    case 5: V_VT(v) = VT_UI8; V_UI8(v) = 7; break;
    case 6: V_VT(v) = VT_UI8; V_UI8(v) = 0x100000001ull; break;
    case 7: V_VT(v) = VT_I8; V_I8(v) = 0x100000000ll; break;
    case 8: V_VT(v) = VT_BOOL; V_BOOL(v) = VARIANT_TRUE; break;
    case 9: V_VT(v) = VT_BOOL; V_BOOL(v) = VARIANT_FALSE; break;
    case 10: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"-1"); break;
    case 11: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"&h10"); break;
    case 12: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"0x10"); break;
    case 13: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"4294967296"); break;
    case 14: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L" 12"); break;
    case 15: V_VT(v) = VT_R8; V_R8(v) = -1.0; break;
    case 16: V_VT(v) = VT_R8; V_R8(v) = 3.5; break;
    case 17: V_VT(v) = VT_R8; V_R8(v) = 4294967296.0; break;
    case 18: V_VT(v) = VT_INT; V_INT(v) = -1; break;
    case 19: V_VT(v) = VT_UI2; V_UI2(v) = 65535; break;
    case 20: V_VT(v) = VT_NULL; break;
    case 21: V_VT(v) = VT_UI4; V_UI4(v) = 4294967295u; break;
    case 22: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"12abc"); break;
    case 23: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"0x100000001"); break;
    case 24: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"-0x10"); break;
    case 25: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"99999999999999999999"); break;
    case 26: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L""); break;
    case 27: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"abc"); break;
    case 28: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"1.5"); break;
    case 29: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"-5"); break;
    }
}
static const char *what[] = { "I4 -1", "I4 -5", "I2 -1", "I1 -1", "I8 -1", "UI8 7", "UI8 4294967297", "I8 4294967296",
    "BOOL true", "BOOL false", "BSTR \"-1\"", "BSTR \"&h10\"", "BSTR \"0x10\"", "BSTR \"4294967296\"", "BSTR \" 12\"",
    "R8 -1", "R8 3.5", "R8 4294967296", "INT -1", "UI2 65535", "NULL", "UI4 4294967295", "BSTR \"12abc\"", "BSTR \"0x100000001\"", "BSTR \"-0x10\"", "BSTR \"999..(20 nines)\"", "BSTR \"\"", "BSTR \"abc\"", "BSTR \"1.5\"", "BSTR \"-5\"" };
static HRESULT WINAPI qi(IPropertyBag *b, REFIID r, void **o) { *o = b; return S_OK; }
static ULONG WINAPI ar(IPropertyBag *b) { return 2; }
static HRESULT WINAPI rd(IPropertyBag *b, LPCOLESTR n, VARIANT *v, IErrorLog *l) { make(cur, v); return S_OK; }
static HRESULT WINAPI wr(IPropertyBag *b, LPCOLESTR n, VARIANT *v) { return E_NOTIMPL; }
static IPropertyBagVtbl vt = { qi, ar, ar, rd, wr };
int main(void)
{
    IPropertyBag bag = { &vt };
    HMODULE m = LoadLibraryA("propsys.dll");
    rd_t f = (rd_t)GetProcAddress(m, "PSPropertyBag_ReadDWORD");
    v2u_t g = GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") ? NULL : (v2u_t)GetProcAddress(m, "VariantToUInt32");
    p2u_t h = (p2u_t)GetProcAddress(m, "PropVariantToUInt32");
    setvbuf(stdout, NULL, _IONBF, 0);
    for (cur = 0; cur < 30; cur++) {
        VARIANT v, d; ULONG x; HRESULT hr;
        printf("%-18s", what[cur]);
        x = 12345; hr = f ? f(&bag, L"A", &x) : -1; printf(" | ReadDWORD %08lx %lu", hr, x);
        make(cur, &v);
        x = 12345; hr = g ? g(&v, &x) : -1; printf(" | VariantToUInt32 %08lx %lu", hr, x);
        x = 12345; hr = (h && V_VT(&v) != VT_BSTR) ? h((PROPVARIANT *)&v, &x) : -1; printf(" | PropVariantToUInt32 %08lx %lu", hr, x);
        VariantInit(&d); hr = VariantChangeType(&d, &v, 0, VT_UI4); printf(" | VariantChangeType %08lx %lu\n", hr, SUCCEEDED(hr) ? V_UI4(&d) : 12345);
        VariantClear(&v);
    }
    return 0;
}
