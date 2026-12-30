/* small-functions: the results of functions that Windows' shells import, on a computer without a
 * domain (Wine patch 0487).
 *   small-functions-test */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
static ULONG n;
static HRESULT WINAPI qi(void *t, REFIID r, void **o)
{
    (void)r;
    *o = t;
    n++;
    return S_OK;
}
static ULONG WINAPI ar(void *t)
{
    (void)t;
    return ++n;
}
static ULONG WINAPI rl(void *t)
{
    (void)t;
    return --n;
}
static HRESULT WINAPI ha(void *t, DWORD type, REFCLSID c, CLSID *rep)
{
    (void)t;
    printf(" [HandleActivation %lu %08lx]", type, c->Data1);
    *rep = *c;
    return S_OK;
}
static void *vt[] = {qi, ar, rl, ha};
static void *obj = vt;
#define P(m, f) ((void *)GetProcAddress(LoadLibraryA(m), f))
int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    SetErrorMode(3);
    char d[300], a[320], b[320];
    GetTempPathA(200, d);
    sprintf(a, "%sms_a.txt", d);
    sprintf(b, "%sms_b.txt", d);
    DeleteFileA(b);
    HANDLE h = CreateFileA(a, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    DWORD w;
    WriteFile(h, "abc", 3, &w, 0);
    CloseHandle(h);
    WCHAR A[300], B[300];
    MultiByteToWideChar(0, 0, a, -1, A, 300);
    MultiByteToWideChar(0, 0, b, -1, B, 300);
    DWORD(WINAPI * di)(LPCWSTR, LPCWSTR, DWORD, DWORD, void *) = P("advapi32", "DuplicateEncryptionInfoFile");
    if (di) {
        SetLastError(77);
        DWORD r = di(A, B, CREATE_NEW, 0, 0);
        printf("dup plain %lu le %lu exists %d\n", r, GetLastError(), GetFileAttributesA(b) != ~0u);
        DeleteFileA(b);
        r = di(A, B, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        printf("dup always %lu exists %d\n", r, GetFileAttributesA(b) != ~0u);
        r = di(A, A, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
        printf("dup self %lu\n", r);
        r = di(L"c:\\nofile.x", B, CREATE_NEW, 0, 0);
        printf("dup none %lu\n", r);
        r = di(A, B, 99, 0, 0);
        printf("dup bad %lu\n", r);
        r = di(0, B, CREATE_NEW, 0, 0);
        printf("dup null %lu\n", r);
    } else
        puts("no dup");
    DeleteFileA(a);
    DeleteFileA(b);
    HRESULT(WINAPI * ur)(void) = P("kernel32", "UnregisterApplicationRecoveryCallback");
    HRESULT(WINAPI * rr)(void *, void *, DWORD, DWORD) = P("kernel32", "RegisterApplicationRecoveryCallback");
    HRESULT(WINAPI * gr)(HANDLE, void **, void **, DWORD *, DWORD *) =
        P("kernel32", "GetApplicationRecoveryCallback");
    void *cb = 0, *pa = 0;
    DWORD pi = 0, fl = 9;
    if (gr) printf("get %08lx\n", gr(GetCurrentProcess(), &cb, &pa, &pi, &fl));
    if (ur) printf("unreg %08lx\n", ur());
    if (rr) printf("reg %08lx\n", rr(ar, (void *)5, 0, 0));
    if (gr) printf("get %08lx", gr(GetCurrentProcess(), &cb, &pa, &pi, &fl));
    printf(" %d %p %lu %lu\n", cb == (void *)ar, pa, pi, fl);
    if (rr) printf("reg %08lx\n", rr(rl, (void *)6, 700, 0));
    if (gr) printf("get %08lx", gr(GetCurrentProcess(), &cb, &pa, &pi, &fl));
    printf(" %d %p %lu %lu\n", cb == (void *)rl, pa, pi, fl);
    if (rr) printf("reg big %08lx null %08lx\n", rr(rl, 0, 400000, 0), rr(0, 0, 0, 0));
    if (ur) printf("unreg %08lx %08lx\n", ur(), ur());
    if (gr)
        printf("get %08lx null %08lx\n", gr(GetCurrentProcess(), &cb, &pa, &pi, &fl),
               gr(GetCurrentProcess(), 0, 0, 0, 0));
    HRESULT(WINAPI * cf)(void *) = P("ole32", "CoRegisterActivationFilter");
    if (cf) {
        printf("filter before init %08lx refs %lu\n", cf(&obj), n);
        CoInitialize(0);
        printf("filter %08lx refs %lu\n", cf(&obj), n);
        printf("again %08lx refs %lu\n", cf(&obj), n);
        IUnknown *u = 0;
        CLSID c = {0x13709620, 0xc279, 0x11ce, {0xa4, 0x9e, 0x44, 0x45, 0x53, 0x54, 0, 0}};
        printf("create %08lx", CoCreateInstance(&c, 0, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&u));
        printf(" refs %lu\n", n);
        IClassFactory *cfa = 0;
        printf("classobj %08lx", CoGetClassObject(&c, CLSCTX_INPROC_SERVER, 0, &IID_IClassFactory, (void **)&cfa));
        puts("");
        printf("null %08lx refs %lu\n", cf(0), n);
    } else
        puts("no filter");
    BOOL(WINAPI * pf)(UINT32, UINT32 *, UINT32 *, void *) = P("user32", "GetPointerFrameInfoHistory");
    if (pf) {
        UINT32 e = 1, c = 1;
        char x[4000];
        SetLastError(77);
        BOOL r = pf(1, &e, &c, x);
        printf("frames %d le %lu %u %u\n", r, GetLastError(), e, c);
    }
    BOOL(WINAPI * pg)(UINT32, UINT32 *, void *) = P("user32", "GetPointerFrameInfo");
    if (pg) {
        UINT32 c = 1;
        char x[4000];
        SetLastError(77);
        BOOL r = pg(1, &c, x);
        printf("frame %d le %lu %u\n", r, GetLastError(), c);
    }
    BOOL(WINAPI * mi)(void) = P("magnification", "MagInitialize"),
                  (WINAPI * mf)(float *, int *, int *) = P("magnification", "MagGetFullscreenTransform"),
                  (WINAPI * mt)(BOOL *, RECT *, RECT *) = P("magnification", "MagGetInputTransform");
    if (mf) {
        float z = 0;
        int x = 9, y = 9;
        SetLastError(77);
        BOOL r = mf(&z, &x, &y);
        printf("mag get %d le %lu %.2f %d,%d\n", r, GetLastError(), z, x, y);
        SetLastError(77);
        r = mi();
        printf("init %d %lu\n", r, GetLastError());
        r = mf(&z, &x, &y);
        printf("mag get %d le %lu %.2f %d,%d\n", r, GetLastError(), z, x, y);
        BOOL en = 9;
        RECT s = {1, 1, 1, 1}, q = s;
        r = mt(&en, &s, &q);
        printf("input %d le %lu en %d %ld,%ld,%ld,%ld %ld,%ld,%ld,%ld\n", r, GetLastError(), en, s.left, s.top,
               s.right, s.bottom, q.left, q.top, q.right, q.bottom);
    } else
        puts("no fullscreen mag");
    return 0;
}
