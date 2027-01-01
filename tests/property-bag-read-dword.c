/* PSPropertyBag_ReadDWORD with a property bag of our own: what Read is asked (name, the VARIANT's vt
   on entry, error log), and what comes back for each kind of answer. */
#define COBJMACROS
#include <windows.h>
#include <ocidl.h>
#include <stdio.h>
typedef HRESULT (WINAPI *rd_t)(IPropertyBag *, LPCWSTR, DWORD *);
static int answer;
static HRESULT WINAPI qi(IPropertyBag *b, REFIID r, void **o) { *o = b; return S_OK; }
static ULONG WINAPI ar(IPropertyBag *b) { return 2; }
static ULONG WINAPI rl(IPropertyBag *b) { return 1; }
static HRESULT WINAPI rd(IPropertyBag *b, LPCOLESTR name, VARIANT *v, IErrorLog *log)
{
    printf("    Read(\"%ls\", vt on entry %u, error log %s)\n", name, V_VT(v), log ? "given" : "NULL");
    switch (answer) {
    case 0: V_VT(v) = VT_UI4; V_UI4(v) = 5; return S_OK;
    case 1: V_VT(v) = VT_I4; V_I4(v) = -1; return S_OK;
    case 2: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"7"); return S_OK;
    case 3: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"abc"); return S_OK;
    case 4: V_VT(v) = VT_EMPTY; return S_OK;
    case 5: V_VT(v) = VT_BOOL; V_BOOL(v) = VARIANT_TRUE; return S_OK;
    case 6: return E_FAIL;
    case 7: V_VT(v) = VT_UI8; V_UI8(v) = 0x100000001ull; return S_OK;
    case 8: V_VT(v) = VT_I2; V_I2(v) = 300; return S_OK;
    case 9: V_VT(v) = VT_UI4; V_UI4(v) = 9; return S_FALSE;
    case 10: V_VT(v) = VT_BSTR; V_BSTR(v) = SysAllocString(L"0x10"); return S_OK;
    case 11: V_VT(v) = VT_R8; V_R8(v) = 2.5; return S_OK;
    }
    return E_FAIL;
}
static HRESULT WINAPI wr(IPropertyBag *b, LPCOLESTR n, VARIANT *v) { return E_NOTIMPL; }
static IPropertyBagVtbl vt = { qi, ar, rl, rd, wr };
int main(void)
{
    static const char *what[] = { "VT_UI4 5", "VT_I4 -1", "VT_BSTR \"7\"", "VT_BSTR \"abc\"", "VT_EMPTY", "VT_BOOL true",
        "Read fails E_FAIL", "VT_UI8 4294967297", "VT_I2 300", "VT_UI4 9 with S_FALSE", "VT_BSTR \"0x10\"", "VT_R8 2.5" };
    IPropertyBag bag = { &vt };
    rd_t f = (rd_t)GetProcAddress(LoadLibraryA("propsys.dll"), "PSPropertyBag_ReadDWORD");
    DWORD val; HRESULT hr;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!f) { printf("no PSPropertyBag_ReadDWORD\n"); return 1; }
    for (answer = 0; answer < 12; answer++) {
        val = 12345;
        printf("answer %s:\n", what[answer]);
        hr = f(&bag, L"Attributes", &val);
        printf("  -> 0x%08lx (%ld), value %lu\n", hr, hr, val);
    }
    return 0;
}
