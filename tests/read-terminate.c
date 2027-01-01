/* Whether urlmon keeps count of a download that is ended while it is being read.
 *
 *   read-terminate.exe [OUT]
 *
 * XP's picture preview reads a file in one thread and ends the download in another. Here a
 * protocol of our own ends the download from inside its Read, so the order is always the
 * same. The program prints the references of the download before and after.
 * It uses public APIs only, so it also runs on a real XP. */
#define COBJMACROS
#include <windows.h>
#include <urlmon.h>
#include <stdio.h>

#pragma GCC diagnostic ignored "-Wunused-parameter"

static FILE *out;
static IInternetProtocol *binding;
static BOOL end_in_read;
static LONG sink_refs;

/* The protocol, always part of the object that urlmon makes for the download. */
struct protocol
{
    IUnknown inner;
    IInternetProtocol iface;
    IUnknown *outer;
    LONG refs;
};
static LONG protocols;

static struct protocol *from_inner(IUnknown *iface) { return CONTAINING_RECORD(iface, struct protocol, inner); }
static struct protocol *from_iface(IInternetProtocol *iface) { return CONTAINING_RECORD(iface, struct protocol, iface); }

static HRESULT WINAPI inner_QueryInterface(IUnknown *iface, REFIID iid, void **obj)
{
    struct protocol *protocol = from_inner(iface);

    *obj = NULL;
    if (IsEqualIID(iid, &IID_IUnknown)) *obj = &protocol->inner;
    else if (IsEqualIID(iid, &IID_IInternetProtocolRoot) || IsEqualIID(iid, &IID_IInternetProtocol)) *obj = &protocol->iface;
    if (!*obj) return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*obj);
    return S_OK;
}
static ULONG WINAPI inner_AddRef(IUnknown *iface) { return InterlockedIncrement(&from_inner(iface)->refs); }
static ULONG WINAPI inner_Release(IUnknown *iface)
{
    struct protocol *protocol = from_inner(iface);
    LONG refs = InterlockedDecrement(&protocol->refs);

    if (!refs)
    {
        InterlockedDecrement(&protocols);
        HeapFree(GetProcessHeap(), 0, protocol);
    }
    return refs;
}
static IUnknownVtbl inner_vtbl = { inner_QueryInterface, inner_AddRef, inner_Release };

static HRESULT WINAPI protocol_QueryInterface(IInternetProtocol *iface, REFIID iid, void **obj) { return IUnknown_QueryInterface(from_iface(iface)->outer, iid, obj); }
static ULONG WINAPI protocol_AddRef(IInternetProtocol *iface) { return IUnknown_AddRef(from_iface(iface)->outer); }
static ULONG WINAPI protocol_Release(IInternetProtocol *iface) { return IUnknown_Release(from_iface(iface)->outer); }
static HRESULT WINAPI protocol_Start(IInternetProtocol *iface, LPCWSTR url, IInternetProtocolSink *sink,
                                     IInternetBindInfo *info, DWORD flags, HANDLE_PTR reserved)
{
    IInternetProtocolSink_ReportData(sink, BSCF_FIRSTDATANOTIFICATION | BSCF_LASTDATANOTIFICATION, 1, 1);
    return IInternetProtocolSink_ReportResult(sink, S_OK, 0, NULL);
}
static HRESULT WINAPI protocol_Continue(IInternetProtocol *iface, PROTOCOLDATA *data) { return E_NOTIMPL; }
static HRESULT WINAPI protocol_Abort(IInternetProtocol *iface, HRESULT reason, DWORD options) { return S_OK; }
static HRESULT WINAPI protocol_Terminate(IInternetProtocol *iface, DWORD options) { return S_OK; }
static HRESULT WINAPI protocol_Suspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI protocol_Resume(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI protocol_Read(IInternetProtocol *iface, void *buffer, ULONG size, ULONG *read)
{
    if (end_in_read) IInternetProtocol_Terminate(binding, 0);
    *read = 0;
    return S_FALSE;
}
static HRESULT WINAPI protocol_Seek(IInternetProtocol *iface, LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER *position) { return E_NOTIMPL; }
static HRESULT WINAPI protocol_LockRequest(IInternetProtocol *iface, DWORD options) { return S_OK; }
static HRESULT WINAPI protocol_UnlockRequest(IInternetProtocol *iface) { return S_OK; }
static IInternetProtocolVtbl protocol_vtbl = { protocol_QueryInterface, protocol_AddRef, protocol_Release, protocol_Start,
    protocol_Continue, protocol_Abort, protocol_Terminate, protocol_Suspend, protocol_Resume, protocol_Read, protocol_Seek,
    protocol_LockRequest, protocol_UnlockRequest };

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **obj)
{
    *obj = IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory) ? iface : NULL;
    return *obj ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI factory_AddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI factory_Release(IClassFactory *iface) { return 1; }
static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **obj)
{
    struct protocol *protocol = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*protocol));
    HRESULT hr;

    protocol->inner.lpVtbl = &inner_vtbl;
    protocol->iface.lpVtbl = &protocol_vtbl;
    protocol->outer = outer ? outer : &protocol->inner;
    protocol->refs = 1;
    InterlockedIncrement(&protocols);
    hr = IUnknown_QueryInterface(&protocol->inner, iid, obj);
    IUnknown_Release(&protocol->inner);
    return hr;
}
static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock) { return S_OK; }
static IClassFactoryVtbl factory_vtbl = { factory_QueryInterface, factory_AddRef, factory_Release,
    factory_CreateInstance, factory_LockServer };
static IClassFactory factory = { &factory_vtbl };

/* The program's side of the download. */
static HRESULT WINAPI sink_QueryInterface(IInternetProtocolSink *iface, REFIID iid, void **obj);
static ULONG WINAPI sink_AddRef(IInternetProtocolSink *iface) { return InterlockedIncrement(&sink_refs); }
static ULONG WINAPI sink_Release(IInternetProtocolSink *iface) { return InterlockedDecrement(&sink_refs); }
static HRESULT WINAPI sink_Switch(IInternetProtocolSink *iface, PROTOCOLDATA *data) { return E_NOTIMPL; }
static HRESULT WINAPI sink_ReportProgress(IInternetProtocolSink *iface, ULONG code, LPCWSTR text) { return S_OK; }
static HRESULT WINAPI sink_ReportData(IInternetProtocolSink *iface, DWORD flags, ULONG progress, ULONG max) { return S_OK; }
static HRESULT WINAPI sink_ReportResult(IInternetProtocolSink *iface, HRESULT hr, DWORD error, LPCWSTR text) { return S_OK; }
static IInternetProtocolSinkVtbl sink_vtbl = { sink_QueryInterface, sink_AddRef, sink_Release, sink_Switch,
    sink_ReportProgress, sink_ReportData, sink_ReportResult };
static IInternetProtocolSink sink = { &sink_vtbl };

static HRESULT WINAPI info_QueryInterface(IInternetBindInfo *iface, REFIID iid, void **obj) { return sink_QueryInterface(&sink, iid, obj); }
static ULONG WINAPI info_AddRef(IInternetBindInfo *iface) { return sink_AddRef(&sink); }
static ULONG WINAPI info_Release(IInternetBindInfo *iface) { return sink_Release(&sink); }
static HRESULT WINAPI info_GetBindInfo(IInternetBindInfo *iface, DWORD *flags, BINDINFO *info) { *flags = 0; return S_OK; }
static HRESULT WINAPI info_GetBindString(IInternetBindInfo *iface, ULONG type, LPOLESTR *strings, ULONG count, ULONG *fetched) { *fetched = 0; return E_NOTIMPL; }
static IInternetBindInfoVtbl info_vtbl = { info_QueryInterface, info_AddRef, info_Release, info_GetBindInfo, info_GetBindString };
static IInternetBindInfo info = { &info_vtbl };

static HRESULT WINAPI sink_QueryInterface(IInternetProtocolSink *iface, REFIID iid, void **obj)
{
    *obj = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IInternetProtocolSink)) *obj = &sink;
    else if (IsEqualIID(iid, &IID_IInternetBindInfo)) *obj = &info;
    if (!*obj) return E_NOINTERFACE;
    sink_AddRef(&sink);
    return S_OK;
}

static ULONG references(void)
{
    IInternetProtocol_AddRef(binding);
    return IInternetProtocol_Release(binding);
}

int main(int argc, char **argv)
{
    static const WCHAR url[] = L"w4wprobe:test";
    OSVERSIONINFOA version = { .dwOSVersionInfoSize = sizeof(version) };
    IInternetSession *session;
    ULONG read, before;
    char buffer[16];
    HRESULT hr;

    out = argc > 1 ? fopen(argv[1], "a") : stdout;
    if (!out) return 2;
    GetVersionExA(&version);
    fprintf(out, "Read and Terminate, Windows %lu.%lu.%lu\n", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    CoInitialize(NULL);
    CoInternetGetSession(0, &session, 0);
    IInternetSession_RegisterNameSpace(session, &factory, &CLSID_NULL, L"w4wprobe", 0, NULL, 0);
    for (end_in_read = FALSE; end_in_read <= TRUE; end_in_read++)
    {
        fprintf(out, " ended %s\n", end_in_read ? "during the read" : "after the read");
        binding = NULL;
        hr = IInternetSession_CreateBinding(session, NULL, url, NULL, NULL, &binding, 0);
        if (FAILED(hr)) { fprintf(out, "  create %08lx\n", hr); break; }
        hr = IInternetProtocol_Start(binding, url, &sink, &info, 0, 0);
        fprintf(out, "  start %08lx\n", hr);
        /* So that a reference too few shows as a number, and does not free the download. */
        IInternetProtocol_AddRef(binding);
        IInternetProtocol_AddRef(binding);
        before = references();
        read = 0;
        hr = IInternetProtocol_Read(binding, buffer, sizeof(buffer), &read);
        if (!end_in_read) IInternetProtocol_Terminate(binding, 0);
        fprintf(out, "  read %08lx, references %lu before, %lu after\n", hr, before, references());
        fflush(out);
        IInternetProtocol_Release(binding);
        IInternetProtocol_Release(binding);
        if (protocols) IInternetProtocol_Release(binding);
        fprintf(out, "  released: protocols left %ld, sink references %ld\n", protocols, sink_refs);
    }
    IInternetSession_UnregisterNameSpace(session, &factory, L"w4wprobe");
    IInternetSession_Release(session);
    fflush(out);
    CoUninitialize();
    return 0;
}
