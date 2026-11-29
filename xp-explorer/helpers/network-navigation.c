/* Route the Win2k Web View's Network Connections link to the existing applet. */
#define COBJMACROS
#include <windows.h>
#include <exdisp.h>
#include <exdispid.h>
#include <ocidl.h>
#include <stdlib.h>
#include <wchar.h>

struct subscription
{
    IConnectionPoint *point;
    DWORD cookie;
    struct subscription *next;
};

static HWND owner;
static UINT open_connections, windows_changed;
static BOOL refresh_pending;
static IShellWindows *windows;
static struct subscription shell_events, *browsers;
static IDispatch sink;

static HRESULT WINAPI query_interface(IDispatch *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IDispatch) &&
        !IsEqualIID(iid, &DIID_DWebBrowserEvents2) && !IsEqualIID(iid, &DIID_DShellWindowsEvents))
        return E_NOINTERFACE;
    *out = iface;
    IDispatch_AddRef(iface);
    return S_OK;
}

/* The sink lives for the tray process; all subscriptions are explicitly released. */
static ULONG WINAPI reference(IDispatch *iface) { (void)iface; return 1; }

static HRESULT WINAPI type_count(IDispatch *iface, UINT *count)
{
    (void)iface;
    *count = 0;
    return S_OK;
}

static HRESULT WINAPI type_info(IDispatch *iface, UINT index, LCID locale, ITypeInfo **info)
{
    (void)iface; (void)index; (void)locale; (void)info;
    return E_NOTIMPL;
}

static HRESULT WINAPI names(IDispatch *iface, REFIID iid, LPOLESTR *strings, UINT count, LCID locale, DISPID *ids)
{
    (void)iface; (void)iid; (void)strings; (void)count; (void)locale; (void)ids;
    return E_NOTIMPL;
}

static HRESULT WINAPI invoke(IDispatch *iface, DISPID id, REFIID iid, LCID locale, WORD flags,
                             DISPPARAMS *arguments, VARIANT *result, EXCEPINFO *error, UINT *bad_argument)
{
    static const WCHAR network[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}\\"
                                   L"::{21EC2020-3AEA-1069-A2DD-08002B30309D}\\"
                                   L"::{7007ACC7-3202-11D1-AAD2-00805FC1270E}";
    (void)iface; (void)iid; (void)locale; (void)flags; (void)result; (void)error; (void)bad_argument;
    if (!owner) return S_OK;
    if (id == DISPID_WINDOWREGISTERED || id == DISPID_WINDOWREVOKED)
    {
        /* Enumerate after the shell finishes registering the window. */
        if (!refresh_pending) refresh_pending = PostMessageW(owner, windows_changed, 0, 0);
    }
    if (id == DISPID_BEFORENAVIGATE2 && arguments && arguments->cArgs == 7)
    {
        VARIANT *url = &arguments->rgvarg[5], *cancel = &arguments->rgvarg[0];
        if (V_VT(url) == (VT_VARIANT | VT_BYREF)) url = V_VARIANTREF(url);
        if (url && V_VT(url) == VT_BSTR && V_BSTR(url) && !_wcsicmp(V_BSTR(url), network) &&
            V_VT(cancel) == (VT_BOOL | VT_BYREF) && V_BOOLREF(cancel) &&
            PostMessageW(owner, open_connections, 0, 0))
            *V_BOOLREF(cancel) = VARIANT_TRUE;
    }
    return S_OK;
}

static IDispatchVtbl sink_vtable = {query_interface, reference, reference, type_count, type_info, names, invoke};
static IDispatch sink = {&sink_vtable};

static BOOL subscribe(IUnknown *object, REFIID events, struct subscription *watch)
{
    IConnectionPointContainer *container;
    IConnectionPoint *point;
    HRESULT hr = IUnknown_QueryInterface(object, &IID_IConnectionPointContainer, (void **)&container);
    if (FAILED(hr)) return FALSE;
    hr = IConnectionPointContainer_FindConnectionPoint(container, events, &point);
    IConnectionPointContainer_Release(container);
    if (FAILED(hr)) return FALSE;
    hr = IConnectionPoint_Advise(point, (IUnknown *)&sink, &watch->cookie);
    if (FAILED(hr))
    {
        IConnectionPoint_Release(point);
        return FALSE;
    }
    watch->point = point;
    return TRUE;
}

static void unsubscribe(struct subscription *watch)
{
    if (!watch->point) return;
    IConnectionPoint_Unadvise(watch->point, watch->cookie);
    IConnectionPoint_Release(watch->point);
    watch->point = NULL;
}

static void unsubscribe_browsers(void)
{
    while (browsers)
    {
        struct subscription *watch = browsers;
        browsers = watch->next;
        unsubscribe(watch);
        free(watch);
    }
}

void network_navigation_refresh(void)
{
    LONG count;
    refresh_pending = FALSE;
    if (!windows || FAILED(IShellWindows_get_Count(windows, &count))) return;
    unsubscribe_browsers();
    for (LONG i = 0; i < count; ++i)
    {
        VARIANT index;
        IDispatch *browser = NULL;
        V_VT(&index) = VT_I4;
        V_I4(&index) = i;
        if (IShellWindows_Item(windows, index, &browser) != S_OK || !browser) continue;
        struct subscription *watch = calloc(1, sizeof(*watch));
        if (watch && subscribe((IUnknown *)browser, &DIID_DWebBrowserEvents2, watch))
        {
            watch->next = browsers;
            browsers = watch;
        }
        else free(watch);
        IDispatch_Release(browser);
    }
}

void network_navigation_start(HWND window, UINT open, UINT refresh)
{
    if (FAILED(CoInitialize(NULL))) return;
    if (FAILED(CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER,
                                &IID_IShellWindows, (void **)&windows)))
    {
        CoUninitialize();
        return;
    }
    owner = window;
    open_connections = open;
    windows_changed = refresh;
    subscribe((IUnknown *)windows, &DIID_DShellWindowsEvents, &shell_events);
    network_navigation_refresh();
}

void network_navigation_stop(void)
{
    if (!windows) return;
    owner = NULL;
    unsubscribe(&shell_events);
    unsubscribe_browsers();
    IShellWindows_Release(windows);
    windows = NULL;
    CoUninitialize();
}
