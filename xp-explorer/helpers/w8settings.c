/*
 * The settings in Windows 8.1's search, found at once
 *
 * PC settings keeps a file for each of its settings and Control Panel's (600
 * of them, *.settingcontent-ms), and the search pane looks through their names
 * and keywords. Windows has those in the index of its search service. Without
 * it the pane opens every file for every letter typed, and Windows' own reader
 * for them (CLSID_SettingContentXmlPropertyStore in shell32.dll) takes some 20
 * seconds for all.
 *
 * This property handler for them asks that reader once for each file and keeps
 * the answers, in the process and in a file for the next one:
 *   %LOCALAPPDATA%\win4wine\settings.idx
 *
 * w4w makes that file, from PC settings' own folder (Explorer copies the files
 * from there into the user's folder at the first logon, with their times):
 *   w7-rundll32.exe w8settings.dll,IndexSettings FOLDER
 */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <propsys.h>
#include <shlobj.h>
#include <shlwapi.h>

DEFINE_GUID( CLSID_SettingIndex, 0x7c4f1ab2, 0x55d0, 0x4c0e, 0x9d, 0x4b, 0x2e, 0x61, 0x7a, 0xd3, 0x08, 0xc5 );
DEFINE_GUID( CLSID_SettingReader, 0x02e7e69e, 0xe80a, 0x48e3, 0x8b, 0x1d, 0x64, 0x48, 0xc2, 0x5b, 0x17, 0x10 );
DEFINE_GUID( iid_PropertyStore, 0x886d8eeb, 0x8cf2, 0x4446, 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 );
DEFINE_GUID( iid_InitializeWithFile, 0xb7d14566, 0x0509, 0x4cce, 0xa7, 0x1f, 0x0a, 0x55, 0x42, 0x33, 0xbd, 0x9b );
DEFINE_GUID( iid_InitializeWithStream, 0xb824b49d, 0x22ac, 0x4161, 0xac, 0x8a, 0x99, 0x16, 0xe8, 0xfa, 0x3f, 0x7f );

#define INDEX_MAGIC 0x32585357 /* "WSX2" */
#define SAVE_DELAY  3000

/* What one file holds. It is never changed or freed once it is in the index. */
struct setting
{
    struct setting *next;
    WCHAR          *name; /* without the folder: Explorer copies the files into the user's */
    FILETIME        written;
    DWORD           size;
    DWORD           count;
    struct value { PROPERTYKEY key; PROPVARIANT value; } values[1];
};

static struct setting *settings[1024];
static SRWLOCK lock = SRWLOCK_INIT;
static BOOL loaded, changed;
static PTP_TIMER save_timer;

static ULONG hash_name( const WCHAR *name )
{
    ULONG hash = 5381;
    while (*name) hash = hash * 33 + towlower( *name++ );
    return hash % ARRAYSIZE(settings);
}

static struct setting *find( const WCHAR *name )
{
    struct setting *s;
    for (s = settings[hash_name( name )]; s; s = s->next) if (!lstrcmpiW( s->name, name )) return s;
    return NULL;
}

static void add( struct setting *s )
{
    ULONG hash = hash_name( s->name );
    s->next = settings[hash];
    settings[hash] = s;
}

/* ------------------------------------------------------------- the file */

struct buffer { BYTE *data; SIZE_T size, max; BOOL failed; };

static void put( struct buffer *b, const void *data, SIZE_T size )
{
    if (b->size + size > b->max)
    {
        SIZE_T max = max( b->max * 2, b->size + size + 0x10000 );
        BYTE *bigger = b->data ? HeapReAlloc( GetProcessHeap(), 0, b->data, max ) : HeapAlloc( GetProcessHeap(), 0, max );
        if (!bigger) b->failed = TRUE;
        if (b->failed) return;
        b->data = bigger;
        b->max = max;
    }
    memcpy( b->data + b->size, data, size );
    b->size += size;
}

static void put_long( struct buffer *b, DWORD value ) { put( b, &value, sizeof(value) ); }

static void put_string( struct buffer *b, const WCHAR *string )
{
    DWORD len = lstrlenW( string );
    put_long( b, len );
    put( b, string, len * sizeof(WCHAR) );
}

static BOOL get( struct buffer *b, void *data, SIZE_T size )
{
    if (b->failed || size > b->max - b->size) { b->failed = TRUE; memset( data, 0, size ); return FALSE; }
    memcpy( data, b->data + b->size, size );
    b->size += size;
    return TRUE;
}

static DWORD get_long( struct buffer *b ) { DWORD value; get( b, &value, sizeof(value) ); return value; }

static WCHAR *get_string( struct buffer *b )
{
    DWORD len = get_long( b );
    WCHAR *string;

    if (b->failed || len > (b->max - b->size) / sizeof(WCHAR)) { b->failed = TRUE; return NULL; }
    if (!(string = CoTaskMemAlloc( (len + 1) * sizeof(WCHAR) ))) { b->failed = TRUE; return NULL; }
    get( b, string, len * sizeof(WCHAR) );
    string[len] = 0;
    return string;
}

static BOOL index_path( WCHAR *path, const WCHAR *name )
{
    if (FAILED(SHGetFolderPathW( NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, path ))) return FALSE;
    if (!PathAppendW( path, L"win4wine" )) return FALSE;
    CreateDirectoryW( path, NULL );
    return PathAppendW( path, name );
}

static void put_value( struct buffer *b, const struct value *value )
{
    const PROPVARIANT *v = &value->value;
    ULONG i;

    put( b, &value->key, sizeof(value->key) );
    put_long( b, v->vt );
    switch (v->vt)
    {
    case VT_LPWSTR: put_string( b, v->pwszVal ); break;
    case VT_CLSID:  put( b, v->puuid, sizeof(GUID) ); break;
    case VT_VECTOR | VT_LPWSTR:
        put_long( b, v->calpwstr.cElems );
        for (i = 0; i < v->calpwstr.cElems; i++) put_string( b, v->calpwstr.pElems[i] );
        break;
    }
}

static void get_value( struct buffer *b, struct value *value )
{
    PROPVARIANT *v = &value->value;
    ULONG i, count;

    get( b, &value->key, sizeof(value->key) );
    v->vt = get_long( b );
    switch (v->vt)
    {
    case VT_LPWSTR: v->pwszVal = get_string( b ); break;
    case VT_CLSID:
        if ((v->puuid = CoTaskMemAlloc( sizeof(GUID) ))) get( b, v->puuid, sizeof(GUID) );
        else b->failed = TRUE;
        break;
    case VT_VECTOR | VT_LPWSTR:
        count = get_long( b );
        if (b->failed || count > b->max - b->size || !(v->calpwstr.pElems = CoTaskMemAlloc( (count + 1) * sizeof(WCHAR *) )))
        {
            b->failed = TRUE;
            break;
        }
        for (i = 0; i < count && !b->failed; i++) v->calpwstr.pElems[i] = get_string( b );
        v->calpwstr.cElems = count;
        break;
    default: b->failed = TRUE; break;
    }
}

/* With the lock held. A file that is cut short or damaged gives the settings before that place. */
static void load_index(void)
{
    WCHAR path[MAX_PATH];
    struct buffer b = {0};
    HANDLE file;
    DWORD got;

    loaded = TRUE;
    if (!index_path( path, L"settings.idx" )) return;
    file = CreateFileW( path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL );
    if (file == INVALID_HANDLE_VALUE) return;
    b.max = GetFileSize( file, NULL );
    if (b.max < 0x4000000 && (b.data = HeapAlloc( GetProcessHeap(), 0, b.max + 1 )) &&
        ReadFile( file, b.data, b.max, &got, NULL ) && got == b.max && get_long( &b ) == INDEX_MAGIC)
    {
        while (b.size < b.max)
        {
            WCHAR *name = get_string( &b );
            FILETIME written;
            struct setting *s;
            DWORD size, count, i;

            get( &b, &written, sizeof(written) );
            size = get_long( &b );
            count = get_long( &b );
            if (b.failed || count > 1000) break;
            if (!(s = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, offsetof( struct setting, values[count + 1] )))) break;
            s->name = name;
            s->written = written;
            s->size = size;
            s->count = count;
            for (i = 0; i < count && !b.failed; i++) get_value( &b, &s->values[i] );
            if (b.failed) break;
            add( s );
        }
    }
    HeapFree( GetProcessHeap(), 0, b.data );
    CloseHandle( file );
}

static void save_index(void)
{
    WCHAR path[MAX_PATH], temp[MAX_PATH], name[40];
    struct buffer b = {0};
    struct setting *s;
    BOOL done = FALSE;
    HANDLE file;
    DWORD put_size, i, j;

    AcquireSRWLockExclusive( &lock );
    if (changed)
    {
        put_long( &b, INDEX_MAGIC );
        for (i = 0; i < ARRAYSIZE(settings); i++) for (s = settings[i]; s; s = s->next)
        {
            if (find( s->name ) != s) continue; /* an older one */
            put_string( &b, s->name );
            put( &b, &s->written, sizeof(s->written) );
            put_long( &b, s->size );
            put_long( &b, s->count );
            for (j = 0; j < s->count; j++) put_value( &b, &s->values[j] );
        }
        changed = FALSE;
    }
    ReleaseSRWLockExclusive( &lock );
    if (!b.data) return;

    wsprintfW( name, L"settings.%lx", GetCurrentProcessId() );
    if (!b.failed && index_path( path, L"settings.idx" ) && index_path( temp, name ))
    {
        file = CreateFileW( temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL );
        if (file != INVALID_HANDLE_VALUE)
        {
            done = WriteFile( file, b.data, b.size, &put_size, NULL ) && put_size == b.size;
            CloseHandle( file );
            if (!done || !MoveFileExW( temp, path, MOVEFILE_REPLACE_EXISTING )) DeleteFileW( temp );
        }
    }
    HeapFree( GetProcessHeap(), 0, b.data );
}

static void CALLBACK save_later( TP_CALLBACK_INSTANCE *instance, void *context, TP_TIMER *timer )
{
    save_index();
}

/* ------------------------------------------------------------- reading */

/* What Windows' own reader finds in the file. */
static HRESULT read_setting( const WCHAR *path, const WIN32_FILE_ATTRIBUTE_DATA *info, struct setting **ret )
{
    IInitializeWithStream *init;
    IPropertyStore *store;
    struct setting *s;
    IStream *stream;
    DWORD count, i;
    HRESULT hr;

    if (FAILED(hr = CoCreateInstance( &CLSID_SettingReader, NULL, CLSCTX_INPROC_SERVER, &iid_PropertyStore, (void **)&store ))) return hr;
    if (SUCCEEDED(hr = IPropertyStore_QueryInterface( store, &iid_InitializeWithStream, (void **)&init )))
    {
        if (SUCCEEDED(hr = SHCreateStreamOnFileEx( path, STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, NULL, &stream )))
        {
            hr = IInitializeWithStream_Initialize( init, stream, STGM_READ );
            IStream_Release( stream );
        }
        IInitializeWithStream_Release( init );
    }
    if (SUCCEEDED(hr)) hr = IPropertyStore_GetCount( store, &count );
    if (SUCCEEDED(hr))
    {
        if ((s = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, offsetof( struct setting, values[count + 1] ))) &&
            SUCCEEDED(SHStrDupW( PathFindFileNameW( path ), &s->name )))
        {
            s->written = info->ftLastWriteTime;
            s->size = info->nFileSizeLow;
            for (i = 0; i < count; i++)
            {
                struct value *v = &s->values[s->count];

                PropVariantInit( &v->value );
                if (FAILED(IPropertyStore_GetAt( store, i, &v->key )) || FAILED(IPropertyStore_GetValue( store, &v->key, &v->value ))) continue;
                if ((v->value.vt == VT_LPWSTR && v->value.pwszVal) || (v->value.vt == VT_CLSID && v->value.puuid) ||
                    v->value.vt == (VT_VECTOR | VT_LPWSTR)) s->count++;
                else PropVariantClear( &v->value );
            }
            *ret = s;
        }
        else hr = E_OUTOFMEMORY;
    }
    IPropertyStore_Release( store );
    return hr;
}

static HRESULT get_setting( const WCHAR *path, struct setting **ret )
{
    WIN32_FILE_ATTRIBUTE_DATA info;
    struct setting *s;
    HRESULT hr;

    if (!GetFileAttributesExW( path, GetFileExInfoStandard, &info )) return HRESULT_FROM_WIN32( GetLastError() );
    AcquireSRWLockExclusive( &lock );
    if (!loaded) load_index();
    s = find( PathFindFileNameW( path ) );
    ReleaseSRWLockExclusive( &lock );
    if (s && s->size == info.nFileSizeLow && !CompareFileTime( &s->written, &info.ftLastWriteTime )) { *ret = s; return S_OK; }

    if (FAILED(hr = read_setting( path, &info, &s ))) return hr;
    AcquireSRWLockExclusive( &lock );
    add( s );
    changed = TRUE;
    if (!save_timer) save_timer = CreateThreadpoolTimer( save_later, NULL, NULL );
    if (save_timer)
    {
        LARGE_INTEGER due = { .QuadPart = -SAVE_DELAY * (LONGLONG)10000 };
        FILETIME time = { due.LowPart, due.HighPart };
        SetThreadpoolTimer( save_timer, &time, 0, 1000 );
    }
    ReleaseSRWLockExclusive( &lock );
    *ret = s;
    return S_OK;
}

/* ------------------------------------------------------------- the property handler */

struct handler
{
    IPropertyStore      IPropertyStore_iface;
    IInitializeWithFile IInitializeWithFile_iface;
    LONG                ref;
    struct setting     *setting;
};

static struct handler *from_store( IPropertyStore *iface ) { return CONTAINING_RECORD( iface, struct handler, IPropertyStore_iface ); }
static struct handler *from_init( IInitializeWithFile *iface ) { return CONTAINING_RECORD( iface, struct handler, IInitializeWithFile_iface ); }

static HRESULT STDMETHODCALLTYPE store_QueryInterface( IPropertyStore *iface, REFIID iid, void **out )
{
    struct handler *handler = from_store( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &iid_PropertyStore )) *out = iface;
    else if (IsEqualGUID( iid, &iid_InitializeWithFile )) *out = &handler->IInitializeWithFile_iface;
    else { *out = NULL; return E_NOINTERFACE; }
    InterlockedIncrement( &handler->ref );
    return S_OK;
}

static ULONG STDMETHODCALLTYPE store_AddRef( IPropertyStore *iface ) { return InterlockedIncrement( &from_store( iface )->ref ); }

static ULONG STDMETHODCALLTYPE store_Release( IPropertyStore *iface )
{
    struct handler *handler = from_store( iface );
    ULONG ref = InterlockedDecrement( &handler->ref );
    if (!ref) HeapFree( GetProcessHeap(), 0, handler );
    return ref;
}

static HRESULT STDMETHODCALLTYPE store_GetCount( IPropertyStore *iface, DWORD *count )
{
    struct handler *handler = from_store( iface );
    *count = handler->setting ? handler->setting->count : 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE store_GetAt( IPropertyStore *iface, DWORD index, PROPERTYKEY *key )
{
    struct handler *handler = from_store( iface );
    if (!handler->setting || index >= handler->setting->count) return E_INVALIDARG;
    *key = handler->setting->values[index].key;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE store_GetValue( IPropertyStore *iface, REFPROPERTYKEY key, PROPVARIANT *value )
{
    struct setting *s = from_store( iface )->setting;
    DWORD i;

    PropVariantInit( value );
    for (i = 0; s && i < s->count; i++)
        if (s->values[i].key.pid == key->pid && IsEqualGUID( &s->values[i].key.fmtid, &key->fmtid ))
            return PropVariantCopy( value, &s->values[i].value );
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE store_SetValue( IPropertyStore *iface, REFPROPERTYKEY key, REFPROPVARIANT value ) { return STG_E_ACCESSDENIED; }
static HRESULT STDMETHODCALLTYPE store_Commit( IPropertyStore *iface ) { return STG_E_ACCESSDENIED; }

static const IPropertyStoreVtbl store_vtbl = { store_QueryInterface, store_AddRef, store_Release, store_GetCount, store_GetAt,
                                               store_GetValue, store_SetValue, store_Commit };

static HRESULT STDMETHODCALLTYPE init_QueryInterface( IInitializeWithFile *iface, REFIID iid, void **out )
{
    return store_QueryInterface( &from_init( iface )->IPropertyStore_iface, iid, out );
}
static ULONG STDMETHODCALLTYPE init_AddRef( IInitializeWithFile *iface ) { return store_AddRef( &from_init( iface )->IPropertyStore_iface ); }
static ULONG STDMETHODCALLTYPE init_Release( IInitializeWithFile *iface ) { return store_Release( &from_init( iface )->IPropertyStore_iface ); }

static HRESULT STDMETHODCALLTYPE init_Initialize( IInitializeWithFile *iface, const WCHAR *path, DWORD mode )
{
    struct handler *handler = from_init( iface );
    if (handler->setting) return HRESULT_FROM_WIN32( ERROR_ALREADY_INITIALIZED );
    if ((mode & 3) != STGM_READ) return STG_E_ACCESSDENIED;
    return get_setting( path, &handler->setting );
}

static const IInitializeWithFileVtbl init_vtbl = { init_QueryInterface, init_AddRef, init_Release, init_Initialize };

/* ------------------------------------------------------------- the class */

static HRESULT STDMETHODCALLTYPE factory_QueryInterface( IClassFactory *iface, REFIID iid, void **out )
{
    if (!IsEqualGUID( iid, &IID_IUnknown ) && !IsEqualGUID( iid, &IID_IClassFactory )) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    return S_OK;
}
static ULONG STDMETHODCALLTYPE factory_AddRef( IClassFactory *iface ) { return 2; }
static ULONG STDMETHODCALLTYPE factory_Release( IClassFactory *iface ) { return 1; }

static HRESULT STDMETHODCALLTYPE factory_CreateInstance( IClassFactory *iface, IUnknown *outer, REFIID iid, void **out )
{
    struct handler *handler;
    HRESULT hr;

    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (!(handler = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*handler) ))) return E_OUTOFMEMORY;
    handler->IPropertyStore_iface.lpVtbl = (IPropertyStoreVtbl *)&store_vtbl;
    handler->IInitializeWithFile_iface.lpVtbl = (IInitializeWithFileVtbl *)&init_vtbl;
    handler->ref = 1;
    hr = store_QueryInterface( &handler->IPropertyStore_iface, iid, out );
    store_Release( &handler->IPropertyStore_iface );
    return hr;
}
static HRESULT STDMETHODCALLTYPE factory_LockServer( IClassFactory *iface, BOOL lock_it ) { return S_OK; }

static const IClassFactoryVtbl factory_vtbl = { factory_QueryInterface, factory_AddRef, factory_Release, factory_CreateInstance, factory_LockServer };
static IClassFactory factory = { (IClassFactoryVtbl *)&factory_vtbl };

__declspec(dllexport) HRESULT WINAPI DllGetClassObject( REFCLSID clsid, REFIID iid, void **out )
{
    HMODULE self;

    *out = NULL;
    if (!IsEqualGUID( clsid, &CLSID_SettingIndex )) return CLASS_E_CLASSNOTAVAILABLE;
    /* The index and the timer that saves it stay */
    GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)&factory, &self );
    return factory_QueryInterface( &factory, iid, out );
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void) { return S_FALSE; }

/* ------------------------------------------------------------- all at once */

static void index_folder( const WCHAR *folder )
{
    WCHAR path[MAX_PATH];
    WIN32_FIND_DATAW data;
    struct setting *s;
    HANDLE find_file;

    if (!PathCombineW( path, folder, L"*" ) || (find_file = FindFirstFileW( path, &data )) == INVALID_HANDLE_VALUE) return;
    do
    {
        if (data.cFileName[0] == '.' || !PathCombineW( path, folder, data.cFileName )) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) index_folder( path );
        else if (!lstrcmpiW( PathFindExtensionW( path ), L".settingcontent-ms" )) get_setting( path, &s );
    } while (FindNextFileW( find_file, &data ));
    FindClose( find_file );
}

__declspec(dllexport) void CALLBACK IndexSettingsW( HWND hwnd, HINSTANCE instance, WCHAR *folder, int show )
{
    if (FAILED(CoInitialize( NULL ))) return;
    PathUnquoteSpacesW( folder );
    index_folder( folder );
    save_index();
    CoUninitialize();
}
