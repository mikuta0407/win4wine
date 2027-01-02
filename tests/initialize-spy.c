/* An IInitializeSpy that revokes itself in a callback, as Windows 7's propsys.dll does when a thread
 * uninitializes COM: how many references it has left then (Wine patch combase-initialize-spy-reference).
 * Also runs on Windows; compare the outputs.
 *   initialize-spy.exe [OUTPUT]
 * Build: x86_64-w64-mingw32-gcc -municode -O2 -o initialize-spy.exe initialize-spy.c -lole32 -luuid */
#define COBJMACROS
#define INITGUID
#include "probe-output.h"
#include <objidl.h>

static LONG references;
static ULARGE_INTEGER cookie;
static const char *revoke_in = "";

static HRESULT WINAPI QueryInterface(IInitializeSpy *iface, REFIID iid, void **object)
{
    *object = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IInitializeSpy)) return E_NOINTERFACE;
    *object = iface;
    InterlockedIncrement(&references);
    return S_OK;
}

static ULONG WINAPI AddRef(IInitializeSpy *iface)
{
    (void)iface;
    return InterlockedIncrement(&references);
}

static ULONG WINAPI Release(IInitializeSpy *iface)
{
    (void)iface;
    return InterlockedDecrement(&references);
}

static void callback(const char *name, DWORD count)
{
    fprintf(out, "  %s count %lu references %ld", name, count, references);
    if (!strcmp(name, revoke_in))
    {
        HRESULT hr = CoRevokeInitializeSpy(cookie);
        fprintf(out, ", revoke %08lx references %ld", hr, references);
    }
    fprintf(out, "\n");
    fflush(out);
}

static HRESULT WINAPI PreInitialize(IInitializeSpy *iface, DWORD model, DWORD count)
{
    (void)iface; (void)model;
    callback("PreInitialize", count);
    return S_OK;
}

static HRESULT WINAPI PostInitialize(IInitializeSpy *iface, HRESULT hr, DWORD model, DWORD count)
{
    (void)iface; (void)model;
    callback("PostInitialize", count);
    return hr;
}

static HRESULT WINAPI PreUninitialize(IInitializeSpy *iface, DWORD count)
{
    (void)iface;
    callback("PreUninitialize", count);
    return S_OK;
}

static HRESULT WINAPI PostUninitialize(IInitializeSpy *iface, DWORD count)
{
    (void)iface;
    callback("PostUninitialize", count);
    return S_OK;
}

static IInitializeSpyVtbl vtbl = {QueryInterface, AddRef, Release, PreInitialize, PostInitialize, PreUninitialize, PostUninitialize};
static IInitializeSpy spy = {&vtbl};

int wmain(int argc, WCHAR **argv)
{
    static const char *const names[] = {"none", "PreInitialize", "PostInitialize", "PreUninitialize", "PostUninitialize"};
    unsigned int i;
    HRESULT hr;

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 1;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        references = 1;
        revoke_in = names[i];
        hr = CoRegisterInitializeSpy(&spy, &cookie);
        fprintf(out, "[revoked in %s] register %08lx references %ld\n", names[i], hr, references);
        hr = CoInitialize(NULL);
        fprintf(out, " CoInitialize %08lx\n", hr);
        CoUninitialize();
        hr = CoRevokeInitializeSpy(cookie);
        fprintf(out, " revoke again %08lx references %ld\n", hr, references);
    }
    emit("== end\n");
    return 0;
}
