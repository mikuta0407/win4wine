/* Whether an EXE server of a COM class can be started again after it was killed, which
 * gives it no time to take its class back (Wine patch rpcss-forget-ended-servers).
 *   com-killed-server.exe [OUTPUT]
 * Registers itself as a server under HKCU, makes an object, kills the server, makes an
 * object again, and removes the registration. Also runs on Windows, where both work and
 * the second server is another process.
 * Build: x86_64-w64-mingw32-gcc -municode -O2 -o com-killed-server.exe com-killed-server.c -lole32 -luuid */
#define COBJMACROS
#include "probe-output.h"
#include <initguid.h>
#include <objbase.h>
#include <olectl.h>

DEFINE_GUID(clsid_server, 0x6c1f6b0e,0x52f1,0x4c7e,0x9a,0x31,0x77,0x1e,0x2d,0x40,0x5b,0x93);
#define SERVER_KEY L"Software\\Classes\\CLSID\\{6C1F6B0E-52F1-4C7E-9A31-771E2D405B93}"

/* The object: IPersist, whose GetClassID returns the process id of the server. */
static HRESULT WINAPI persist_QueryInterface(IPersist *iface, REFIID iid, void **obj)
{
    *obj = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IPersist) ? iface : NULL;
    return *obj ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI persist_AddRef(IPersist *iface) { (void)iface; return 2; }
static ULONG WINAPI persist_Release(IPersist *iface) { (void)iface; return 1; }
static HRESULT WINAPI persist_GetClassID(IPersist *iface, CLSID *id)
{
    (void)iface;
    memset(id, 0, sizeof(*id));
    id->Data1 = GetCurrentProcessId();
    return S_OK;
}
static IPersistVtbl persist_vtbl = { persist_QueryInterface, persist_AddRef, persist_Release, persist_GetClassID };
static IPersist persist = { &persist_vtbl };

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **obj)
{
    *obj = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory) ? iface : NULL;
    return *obj ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI factory_AddRef(IClassFactory *iface) { (void)iface; return 2; }
static ULONG WINAPI factory_Release(IClassFactory *iface) { (void)iface; return 1; }
static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **obj)
{
    (void)iface; (void)outer;
    return persist_QueryInterface(&persist, iid, obj);
}
static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock) { (void)iface; (void)lock; return S_OK; }
static IClassFactoryVtbl factory_vtbl =
        { factory_QueryInterface, factory_AddRef, factory_Release, factory_CreateInstance, factory_LockServer };
static IClassFactory factory = { &factory_vtbl };

static DWORD make_object(const char *when)
{
    IPersist *object;
    DWORD pid = 0;
    CLSID id;
    HRESULT hr = CoCreateInstance(&clsid_server, NULL, CLSCTX_LOCAL_SERVER, &IID_IPersist, (void **)&object);

    if (SUCCEEDED(hr))
    {
        if (SUCCEEDED(hr = IPersist_GetClassID(object, &id))) pid = id.Data1;
        IPersist_Release(object);
    }
    fprintf(out, "%s: %08lx\n", when, hr);
    fflush(out);
    return pid;
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR command[MAX_PATH + 2];
    DWORD first, second;
    HANDLE process;
    DWORD cookie;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (argc > 1 && wcsstr(argv[1], L"Embedding"))
    {
        CoRegisterClassObject(&clsid_server, (IUnknown *)&factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie);
        Sleep(20000);
        CoRevokeClassObject(cookie);
        return 0;
    }
    if (!open_output(argc > 1 ? argv[1] : NULL)) return 1;
    command[0] = '"';
    GetModuleFileNameW(NULL, command + 1, MAX_PATH);
    wcscat(command, L"\"");
    RegSetKeyValueW(HKEY_CURRENT_USER, SERVER_KEY L"\\LocalServer32", NULL, REG_SZ, command,
            (wcslen(command) + 1) * sizeof(WCHAR));

    first = make_object("first");
    process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, first);
    fprintf(out, "killed: %d\n", TerminateProcess(process, 1) && !WaitForSingleObject(process, 5000));
    second = make_object("after the kill");
    fprintf(out, "another server: %d\n", second && second != first);
    if (second && (process = OpenProcess(PROCESS_TERMINATE, FALSE, second))) TerminateProcess(process, 0);

    RegDeleteTreeW(HKEY_CURRENT_USER, SERVER_KEY);
    return 0;
}
