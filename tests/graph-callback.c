/* Which filters the filter graph makes for a file, in order, and which of them
 * stay in the graph: an application's IAMGraphBuilderCallback sees the first two
 * steps, and Windows Media Player keeps the video renderer that it gets there.
 *
 *   graph-callback.exe FILE [OUTPUT]
 *
 * Build: i686-w64-mingw32-gcc -O2 -o graph-callback.exe graph-callback.c -lole32 -loleaut32 -lstrmiids -luuid */
#define COBJMACROS
#include <windows.h>
#include <dshow.h>
#include <stdio.h>

static const GUID IID_callback = { 0x4995f511, 0x9ddb, 0x4f12, { 0xbd, 0x3b, 0xf0, 0x46, 0x11, 0x80, 0x7b, 0x79 }};
static FILE *out;
static IBaseFilter *made[64];
static int count;

typedef struct { const struct callback_vtbl *vtbl; } callback;
struct callback_vtbl
{
    HRESULT (WINAPI *QueryInterface)( callback *, REFIID, void ** );
    ULONG (WINAPI *AddRef)( callback * );
    ULONG (WINAPI *Release)( callback * );
    HRESULT (WINAPI *SelectedFilter)( callback *, IMoniker * );
    HRESULT (WINAPI *CreatedFilter)( callback *, IBaseFilter * );
};

static HRESULT WINAPI query( callback *iface, REFIID iid, void **obj )
{
    *obj = NULL;
    if (!IsEqualGUID( iid, &IID_IUnknown ) && !IsEqualGUID( iid, &IID_callback )) return E_NOINTERFACE;
    *obj = iface;
    return S_OK;
}
static ULONG WINAPI addref( callback *iface ) { return 2; }
static ULONG WINAPI release( callback *iface ) { return 1; }

static HRESULT WINAPI selected( callback *iface, IMoniker *moniker )
{
    IPropertyBag *bag;
    VARIANT var;

    VariantInit( &var );
    if (SUCCEEDED(IMoniker_BindToStorage( moniker, NULL, NULL, &IID_IPropertyBag, (void **)&bag )))
    {
        IPropertyBag_Read( bag, L"FriendlyName", &var, NULL );
        IPropertyBag_Release( bag );
    }
    fprintf( out, "selected %ls\n", V_VT( &var ) == VT_BSTR ? V_BSTR( &var ) : L"?" );
    VariantClear( &var );
    return S_OK;
}

static int find( IBaseFilter *filter )
{
    int i;
    for (i = 0; i < count; i++) if (made[i] == filter) return i;
    return -1;
}

static HRESULT WINAPI created( callback *iface, IBaseFilter *filter )
{
    CLSID clsid = {0};
    int old = find( filter );

    IBaseFilter_GetClassID( filter, &clsid );
    if (old < 0 && count < 64)
    {
        made[count] = filter;
        IBaseFilter_AddRef( filter );
        fprintf( out, "  created #%d class %08lx\n", count++, clsid.Data1 );
    }
    else fprintf( out, "  the same #%d\n", old );
    return S_OK;
}

static const struct callback_vtbl vtbl = { query, addref, release, selected, created };

int main( int argc, char **argv )
{
    callback cb = { &vtbl };
    IGraphBuilder *graph;
    IObjectWithSite *site;
    IEnumFilters *filters;
    IBaseFilter *filter;
    WCHAR file[MAX_PATH];
    HRESULT hr;

    if (argc < 2) return 1;
    out = argc > 2 ? fopen( argv[2], "w" ) : stdout;
    MultiByteToWideChar( CP_ACP, 0, argv[1], -1, file, MAX_PATH );
    CoInitialize( NULL );
    CoCreateInstance( &CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, &IID_IGraphBuilder, (void **)&graph );
    IGraphBuilder_QueryInterface( graph, &IID_IObjectWithSite, (void **)&site );
    IObjectWithSite_SetSite( site, (IUnknown *)&cb );
    hr = IGraphBuilder_RenderFile( graph, file, NULL );
    fprintf( out, "RenderFile %lx\nin the graph:", hr );
    IGraphBuilder_EnumFilters( graph, &filters );
    while (IEnumFilters_Next( filters, 1, &filter, NULL ) == S_OK)
    {
        FILTER_INFO info;
        IBaseFilter_QueryFilterInfo( filter, &info );
        fprintf( out, " \"%ls\" (#%d)", info.achName, find( filter ) );
        if (info.pGraph) IFilterGraph_Release( info.pGraph );
        IBaseFilter_Release( filter );
    }
    fprintf( out, "\n" );
    fclose( out );
    ExitProcess( 0 );
}
