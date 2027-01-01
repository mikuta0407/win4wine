/* Which type a program is told for a file that goes through a MIME filter which reports the
 * type of its own output (BINDSTATUS_FILTERREPORTMIMETYPE). XP's shell reads the page of the
 * Active Desktop through such a filter: text/webviewhtml in, text/html out.
 *
 *   mime-filter.exe [OUT]
 *
 * It writes a small file, registers a filter for its type in this process only, reads the
 * file through urlmon and prints what the callback is told, and whether the filter and the
 * file are free afterwards.
 * It uses public APIs only, so it also runs on a real XP. */
#define COBJMACROS
#include <windows.h>
#include <urlmon.h>
#include <stdio.h>

#pragma GCC diagnostic ignored "-Wunused-parameter"

static FILE *out;
static IInternetProtocol *source;
static IInternetProtocolSink *sink;
static BOOL report;
static LONG filter_refs;

/* The filter: hands everything on unchanged. */
static HRESULT WINAPI filter_QueryInterface(IInternetProtocol *iface, REFIID iid, void **obj);
static ULONG WINAPI filter_AddRef(IInternetProtocol *iface) { return InterlockedIncrement(&filter_refs); }
static ULONG WINAPI filter_Release(IInternetProtocol *iface)
{
    LONG refs = InterlockedDecrement(&filter_refs);

    /* Like a usual object, it keeps what it was given until it is freed itself. */
    if (!refs)
    {
        if (source) IInternetProtocol_Release(source);
        if (sink) IInternetProtocolSink_Release(sink);
        source = NULL;
        sink = NULL;
    }
    return refs;
}
static HRESULT WINAPI filter_Start(IInternetProtocol *iface, LPCWSTR url, IInternetProtocolSink *protocol_sink,
                                   IInternetBindInfo *info, DWORD flags, HANDLE_PTR reserved)
{
    PROTOCOLFILTERDATA *data = (PROTOCOLFILTERDATA *)reserved;

    fprintf(out, "  filter started for %ls\n", url);
    source = data->pProtocol;
    IInternetProtocol_AddRef(source);
    sink = protocol_sink;
    IInternetProtocolSink_AddRef(sink);
    if (report) IInternetProtocolSink_ReportProgress(sink, BINDSTATUS_FILTERREPORTMIMETYPE, L"text/html");
    return S_OK;
}
static HRESULT WINAPI filter_Continue(IInternetProtocol *iface, PROTOCOLDATA *data) { return IInternetProtocol_Continue(source, data); }
static HRESULT WINAPI filter_Abort(IInternetProtocol *iface, HRESULT reason, DWORD options) { return IInternetProtocol_Abort(source, reason, options); }
static HRESULT WINAPI filter_Terminate(IInternetProtocol *iface, DWORD options) { return IInternetProtocol_Terminate(source, options); }
static HRESULT WINAPI filter_Suspend(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI filter_Resume(IInternetProtocol *iface) { return E_NOTIMPL; }
static HRESULT WINAPI filter_Read(IInternetProtocol *iface, void *buffer, ULONG size, ULONG *read) { return IInternetProtocol_Read(source, buffer, size, read); }
static HRESULT WINAPI filter_Seek(IInternetProtocol *iface, LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER *position) { return E_NOTIMPL; }
static HRESULT WINAPI filter_LockRequest(IInternetProtocol *iface, DWORD options) { return IInternetProtocol_LockRequest(source, options); }
static HRESULT WINAPI filter_UnlockRequest(IInternetProtocol *iface) { return IInternetProtocol_UnlockRequest(source); }
static IInternetProtocolVtbl filter_vtbl = { filter_QueryInterface, filter_AddRef, filter_Release, filter_Start,
    filter_Continue, filter_Abort, filter_Terminate, filter_Suspend, filter_Resume, filter_Read, filter_Seek,
    filter_LockRequest, filter_UnlockRequest };
static IInternetProtocol filter = { &filter_vtbl };

static HRESULT WINAPI fsink_QueryInterface(IInternetProtocolSink *iface, REFIID iid, void **obj) { return filter_QueryInterface(&filter, iid, obj); }
static ULONG WINAPI fsink_AddRef(IInternetProtocolSink *iface) { return filter_AddRef(&filter); }
static ULONG WINAPI fsink_Release(IInternetProtocolSink *iface) { return filter_Release(&filter); }
static HRESULT WINAPI fsink_Switch(IInternetProtocolSink *iface, PROTOCOLDATA *data) { return IInternetProtocolSink_Switch(sink, data); }
static HRESULT WINAPI fsink_ReportProgress(IInternetProtocolSink *iface, ULONG code, LPCWSTR text) { return IInternetProtocolSink_ReportProgress(sink, code, text); }
static HRESULT WINAPI fsink_ReportData(IInternetProtocolSink *iface, DWORD flags, ULONG progress, ULONG max) { return IInternetProtocolSink_ReportData(sink, flags, progress, max); }
static HRESULT WINAPI fsink_ReportResult(IInternetProtocolSink *iface, HRESULT hr, DWORD error, LPCWSTR text) { return IInternetProtocolSink_ReportResult(sink, hr, error, text); }
static IInternetProtocolSinkVtbl fsink_vtbl = { fsink_QueryInterface, fsink_AddRef, fsink_Release, fsink_Switch,
    fsink_ReportProgress, fsink_ReportData, fsink_ReportResult };
static IInternetProtocolSink fsink = { &fsink_vtbl };

static HRESULT WINAPI filter_QueryInterface(IInternetProtocol *iface, REFIID iid, void **obj)
{
    *obj = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IInternetProtocolRoot) || IsEqualIID(iid, &IID_IInternetProtocol))
        *obj = &filter;
    else if (IsEqualIID(iid, &IID_IInternetProtocolSink)) *obj = &fsink;
    if (!*obj) return E_NOINTERFACE;
    filter_AddRef(&filter);
    return S_OK;
}

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **obj)
{
    *obj = IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory) ? iface : NULL;
    return *obj ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI factory_AddRef(IClassFactory *iface) { return 2; }
static ULONG WINAPI factory_Release(IClassFactory *iface) { return 1; }
static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **obj)
{
    return filter_QueryInterface(&filter, iid, obj);
}
static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock) { return S_OK; }
static IClassFactoryVtbl factory_vtbl = { factory_QueryInterface, factory_AddRef, factory_Release,
    factory_CreateInstance, factory_LockServer };
static IClassFactory factory = { &factory_vtbl };

/* The program's callback. */
static HRESULT WINAPI bsc_QueryInterface(IBindStatusCallback *iface, REFIID iid, void **obj)
{
    *obj = IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IBindStatusCallback) ? iface : NULL;
    return *obj ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI bsc_AddRef(IBindStatusCallback *iface) { return 2; }
static ULONG WINAPI bsc_Release(IBindStatusCallback *iface) { return 1; }
static HRESULT WINAPI bsc_OnStartBinding(IBindStatusCallback *iface, DWORD reserved, IBinding *binding) { return S_OK; }
static HRESULT WINAPI bsc_GetPriority(IBindStatusCallback *iface, LONG *priority) { return E_NOTIMPL; }
static HRESULT WINAPI bsc_OnLowResource(IBindStatusCallback *iface, DWORD reserved) { return S_OK; }
static HRESULT WINAPI bsc_OnProgress(IBindStatusCallback *iface, ULONG progress, ULONG max, ULONG code, LPCWSTR text)
{
    if (code == BINDSTATUS_MIMETYPEAVAILABLE) fprintf(out, "  told: type %ls\n", text);
    else if (code == BINDSTATUS_FILTERREPORTMIMETYPE) fprintf(out, "  told: filter reports %ls\n", text);
    return S_OK;
}
static HRESULT WINAPI bsc_OnStopBinding(IBindStatusCallback *iface, HRESULT hr, LPCWSTR error) { return S_OK; }
static HRESULT WINAPI bsc_GetBindInfo(IBindStatusCallback *iface, DWORD *flags, BINDINFO *info) { *flags = 0; return S_OK; }
static HRESULT WINAPI bsc_OnDataAvailable(IBindStatusCallback *iface, DWORD flags, DWORD size, FORMATETC *format, STGMEDIUM *medium)
{
    WCHAR name[80] = L"";
    if (flags & BSCF_FIRSTDATANOTIFICATION)
    {
        GetClipboardFormatNameW(format->cfFormat, name, 80);
        fprintf(out, "  data format: %ls\n", name);
    }
    return S_OK;
}
static HRESULT WINAPI bsc_OnObjectAvailable(IBindStatusCallback *iface, REFIID iid, IUnknown *obj) { return S_OK; }
static IBindStatusCallbackVtbl bsc_vtbl = { bsc_QueryInterface, bsc_AddRef, bsc_Release, bsc_OnStartBinding,
    bsc_GetPriority, bsc_OnLowResource, bsc_OnProgress, bsc_OnStopBinding, bsc_GetBindInfo, bsc_OnDataAvailable,
    bsc_OnObjectAvailable };
static IBindStatusCallback bsc = { &bsc_vtbl };

static void set_type(const WCHAR *type)
{
    HKEY key;
    if (!type) { RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.w4wfilter"); return; }
    if (RegCreateKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.w4wfilter", &key)) return;
    RegSetValueExW(key, L"Content Type", 0, REG_SZ, (const BYTE *)type, (lstrlenW(type) + 1) * sizeof(WCHAR));
    RegCloseKey(key);
}

int main(int argc, char **argv)
{
    static const char page[] = "<html><body>test</body></html>";
    OSVERSIONINFOA version = { .dwOSVersionInfoSize = sizeof(version) };
    WCHAR path[MAX_PATH], url[MAX_PATH + 8] = L"file://";
    IInternetSession *session;
    IStream *stream;
    IMoniker *moniker;
    IBindCtx *ctx;
    HANDLE file;
    DWORD done;
    HRESULT hr;

    out = argc > 1 ? fopen(argv[1], "a") : stdout;
    if (!out) return 2;
    GetVersionExA(&version);
    fprintf(out, "MIME filter, Windows %lu.%lu.%lu\n", version.dwMajorVersion, version.dwMinorVersion, version.dwBuildNumber);
    GetTempPathW(MAX_PATH, path);
    lstrcatW(path, L"probe.w4wfilter");
    lstrcatW(url, path);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, page, sizeof(page) - 1, &done, NULL);
    CloseHandle(file);
    set_type(L"text/x-win4wine-probe");
    CoInitialize(NULL);
    CoInternetGetSession(0, &session, 0);
    IInternetSession_RegisterMimeFilter(session, &factory, &CLSID_NULL, L"text/x-win4wine-probe");
    for (report = FALSE; report <= TRUE; report++)
    {
        fprintf(out, " the filter %s\n", report ? "reports text/html" : "reports nothing");
        stream = NULL;
        CreateURLMoniker(NULL, url, &moniker);
        CreateBindCtx(0, &ctx);
        RegisterBindStatusCallback(ctx, &bsc, NULL, 0);
        hr = IMoniker_BindToStorage(moniker, ctx, NULL, &IID_IStream, (void **)&stream);
        fprintf(out, "  bind %08lx\n", hr);
        if (stream) IStream_Release(stream);
        RevokeBindStatusCallback(ctx, &bsc);
        IBindCtx_Release(ctx);
        IMoniker_Release(moniker);
        file = CreateFileW(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        fprintf(out, "  afterwards: filter references %ld, file %s\n", filter_refs,
                file == INVALID_HANDLE_VALUE ? "still open" : "closed");
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    IInternetSession_UnregisterMimeFilter(session, &factory, L"text/x-win4wine-probe");
    IInternetSession_Release(session);
    set_type(NULL);
    DeleteFileW(path);
    fflush(out);
    CoUninitialize();
    return 0;
}
