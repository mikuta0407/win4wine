/* The file names offered while typing in the ReactOS shell's Run dialog and
 * address bar, one call at a time.
 *
 * ReactOS 0.4.16's edit boxes list a folder (CLSID_ACListISF, browseui.dll) on
 * a thread of their own, and start the same list again from the window's
 * thread when another folder is typed. The list has no lock: the thread went
 * on with the folder object that Reset() or Expand() had just released, and
 * the shell crashed. The box also does not wait for its thread when it goes
 * away.
 *
 * w4w reactos registers this DLL for the class. It makes the object of
 * browseui.dll itself and passes every call on:
 * - under a lock;
 * - Next() fails when the list was started again meanwhile. The thread's
 *   result is thrown away then in any case, and the list keeps its first name.
 *   S_FALSE would not do: the list of lists (CLSID_ACLMulti) would leave this
 *   one out from there on;
 * - the last Release() waits for the thread that lists: the box calls it while
 *   it is being destroyed, with its memory still there. */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shdeprecated.h>

/* Only declared in shdeprecated.h */
DEFINE_GUID(IID_IShellService, 0x5836fb00, 0x8187, 0x11cf, 0xa1, 0x2b, 0x00, 0xaa, 0x00, 0x4a, 0xe8, 0x37);

/* How long the last Release() waits for the thread */
#define THREAD_WAIT 5000

/* mingw-w64 declares these two (IACList2 and ICurrentWorkingDirectory) without
 * the methods they inherit when it is C. */
struct list;
struct list_vtbl
{
    HRESULT (WINAPI *QueryInterface)(struct list *, REFIID, void **);
    ULONG (WINAPI *AddRef)(struct list *);
    ULONG (WINAPI *Release)(struct list *);
    HRESULT (WINAPI *Expand)(struct list *, PCWSTR);
    HRESULT (WINAPI *SetOptions)(struct list *, DWORD);
    HRESULT (WINAPI *GetOptions)(struct list *, DWORD *);
};
struct list { const struct list_vtbl *lpVtbl; };

struct directory;
struct directory_vtbl
{
    HRESULT (WINAPI *QueryInterface)(struct directory *, REFIID, void **);
    ULONG (WINAPI *AddRef)(struct directory *);
    ULONG (WINAPI *Release)(struct directory *);
    HRESULT (WINAPI *GetDirectory)(struct directory *, LPWSTR, DWORD);
    HRESULT (WINAPI *SetDirectory)(struct directory *, LPCWSTR);
};
struct directory { const struct directory_vtbl *lpVtbl; };

struct names
{
    IEnumString IEnumString_iface;
    struct list IACList2_iface;
    IShellService IShellService_iface;
    IPersistFolder IPersistFolder_iface;
    struct directory directory_iface;
    LONG refs;
    /* browseui's object */
    IEnumString *strings;
    struct list *list;
    IShellService *service;
    IPersistFolder *folder;
    struct directory *directory;
    CRITICAL_SECTION lock;
    LONG starts;        /* Reset() and Expand() calls so far */
    HANDLE thread;      /* the last one in Next() */
    DWORD thread_id;
};

static LONG references;

static HRESULT names_query(struct names *names, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IEnumString)) *out = &names->IEnumString_iface;
    else if (IsEqualIID(riid, &IID_IACList) || IsEqualIID(riid, &IID_IACList2)) *out = &names->IACList2_iface;
    else if (IsEqualIID(riid, &IID_IShellService)) *out = &names->IShellService_iface;
    else if (IsEqualIID(riid, &IID_IPersistFolder)) *out = &names->IPersistFolder_iface;
    else if (IsEqualIID(riid, &IID_ICurrentWorkingDirectory)) *out = &names->directory_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&names->refs);
    return S_OK;
}

static ULONG names_release(struct names *names)
{
    ULONG refs = InterlockedDecrement(&names->refs);
    if (refs) return refs;
    if (names->thread)
    {
        InterlockedIncrement(&names->starts);
        if (names->thread_id != GetCurrentThreadId()) WaitForSingleObject(names->thread, THREAD_WAIT);
        CloseHandle(names->thread);
    }
    if (names->directory) names->directory->lpVtbl->Release(names->directory);
    if (names->folder) IPersistFolder_Release(names->folder);
    if (names->service) IShellService_Release(names->service);
    if (names->list) names->list->lpVtbl->Release(names->list);
    if (names->strings) IEnumString_Release(names->strings);
    DeleteCriticalSection(&names->lock);
    HeapFree(GetProcessHeap(), 0, names);
    InterlockedDecrement(&references);
    return 0;
}

/* IUnknown's methods for each interface, and the call under the lock */
#define UNKNOWN(prefix, type, member) \
    static HRESULT WINAPI prefix##_QueryInterface(type *iface, REFIID riid, void **out) \
    { return names_query(CONTAINING_RECORD(iface, struct names, member), riid, out); } \
    static ULONG WINAPI prefix##_AddRef(type *iface) \
    { return InterlockedIncrement(&CONTAINING_RECORD(iface, struct names, member)->refs); } \
    static ULONG WINAPI prefix##_Release(type *iface) \
    { return names_release(CONTAINING_RECORD(iface, struct names, member)); }

#define PASS(member, object, method, ...) \
    struct names *names = CONTAINING_RECORD(iface, struct names, member); \
    HRESULT hr; \
    EnterCriticalSection(&names->lock); \
    hr = names->object->lpVtbl->method(names->object, ##__VA_ARGS__); \
    LeaveCriticalSection(&names->lock); \
    return hr

UNKNOWN(strings, IEnumString, IEnumString_iface)

static HRESULT WINAPI strings_Next(IEnumString *iface, ULONG count, LPOLESTR *out, ULONG *fetched)
{
    struct names *names = CONTAINING_RECORD(iface, struct names, IEnumString_iface);
    LONG starts = names->starts;
    ULONG got = 0;
    HRESULT hr = E_ABORT;

    if (!count || !out) return IEnumString_Next(names->strings, count, out, fetched);
    *out = NULL;
    EnterCriticalSection(&names->lock);
    if (names->thread_id != GetCurrentThreadId())
    {
        if (names->thread) CloseHandle(names->thread);
        names->thread_id = GetCurrentThreadId();
        names->thread = OpenThread(SYNCHRONIZE, FALSE, names->thread_id);
    }
    /* browseui's gives one name at a time, whatever COUNT is */
    if (names->starts == starts) hr = IEnumString_Next(names->strings, 1, out, &got);
    if (names->starts != starts)
    {
        CoTaskMemFree(*out);
        *out = NULL;
        got = 0;
        hr = E_ABORT;
    }
    LeaveCriticalSection(&names->lock);
    if (fetched) *fetched = got;
    return hr;
}

static HRESULT WINAPI strings_Skip(IEnumString *iface, ULONG count)
{
    PASS(IEnumString_iface, strings, Skip, count);
}

static HRESULT WINAPI strings_Reset(IEnumString *iface)
{
    InterlockedIncrement(&CONTAINING_RECORD(iface, struct names, IEnumString_iface)->starts);
    PASS(IEnumString_iface, strings, Reset);
}

static HRESULT WINAPI strings_Clone(IEnumString *iface, IEnumString **out)
{
    PASS(IEnumString_iface, strings, Clone, out);
}

static IEnumStringVtbl strings_vtbl = {strings_QueryInterface, strings_AddRef, strings_Release,
    strings_Next, strings_Skip, strings_Reset, strings_Clone};

UNKNOWN(list, struct list, IACList2_iface)

static HRESULT WINAPI list_Expand(struct list *iface, PCWSTR text)
{
    InterlockedIncrement(&CONTAINING_RECORD(iface, struct names, IACList2_iface)->starts);
    PASS(IACList2_iface, list, Expand, text);
}

static HRESULT WINAPI list_SetOptions(struct list *iface, DWORD options)
{
    PASS(IACList2_iface, list, SetOptions, options);
}

static HRESULT WINAPI list_GetOptions(struct list *iface, DWORD *options)
{
    PASS(IACList2_iface, list, GetOptions, options);
}

static const struct list_vtbl list_vtbl = {list_QueryInterface, list_AddRef, list_Release, list_Expand,
    list_SetOptions, list_GetOptions};

UNKNOWN(service, IShellService, IShellService_iface)

static HRESULT WINAPI service_SetOwner(IShellService *iface, IUnknown *owner)
{
    PASS(IShellService_iface, service, SetOwner, owner);
}

static IShellServiceVtbl service_vtbl = {service_QueryInterface, service_AddRef, service_Release, service_SetOwner};

UNKNOWN(folder, IPersistFolder, IPersistFolder_iface)

static HRESULT WINAPI folder_GetClassID(IPersistFolder *iface, CLSID *clsid)
{
    PASS(IPersistFolder_iface, folder, GetClassID, clsid);
}

static HRESULT WINAPI folder_Initialize(IPersistFolder *iface, PCIDLIST_ABSOLUTE pidl)
{
    PASS(IPersistFolder_iface, folder, Initialize, pidl);
}

static IPersistFolderVtbl folder_vtbl = {folder_QueryInterface, folder_AddRef, folder_Release,
    folder_GetClassID, folder_Initialize};

UNKNOWN(directory, struct directory, directory_iface)

static HRESULT WINAPI directory_GetDirectory(struct directory *iface, LPWSTR path, DWORD size)
{
    PASS(directory_iface, directory, GetDirectory, path, size);
}

static HRESULT WINAPI directory_SetDirectory(struct directory *iface, LPCWSTR path)
{
    PASS(directory_iface, directory, SetDirectory, path);
}

static const struct directory_vtbl directory_vtbl = {directory_QueryInterface, directory_AddRef,
    directory_Release, directory_GetDirectory, directory_SetDirectory};

/* An object of the class in browseui.dll: ReactOS's in the shell. Wine's, in
 * other programs, does not have the class. */
static HRESULT create_original(IUnknown **out)
{
    HRESULT (WINAPI *get_class)(REFCLSID, REFIID, void **);
    HMODULE module = LoadLibraryW(L"browseui.dll");
    IClassFactory *factory;
    HRESULT hr;

    *out = NULL;
    if (!module) return CLASS_E_CLASSNOTAVAILABLE;
    get_class = (void *)GetProcAddress(module, "DllGetClassObject");
    if (!get_class) return CLASS_E_CLASSNOTAVAILABLE;
    hr = get_class(&CLSID_ACListISF, &IID_IClassFactory, (void **)&factory);
    if (FAILED(hr)) return hr;
    hr = IClassFactory_CreateInstance(factory, NULL, &IID_IUnknown, (void **)out);
    IClassFactory_Release(factory);
    return hr;
}

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    struct names *names;
    IUnknown *original;
    HRESULT hr;

    (void)iface;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (FAILED(hr = create_original(&original))) return hr;
    if (!(names = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*names))))
    {
        IUnknown_Release(original);
        return E_OUTOFMEMORY;
    }
    InterlockedIncrement(&references);
    names->IEnumString_iface.lpVtbl = &strings_vtbl;
    names->IACList2_iface.lpVtbl = &list_vtbl;
    names->IShellService_iface.lpVtbl = &service_vtbl;
    names->IPersistFolder_iface.lpVtbl = &folder_vtbl;
    names->directory_iface.lpVtbl = &directory_vtbl;
    names->refs = 1;
    InitializeCriticalSection(&names->lock);
    if (SUCCEEDED(hr = IUnknown_QueryInterface(original, &IID_IEnumString, (void **)&names->strings)) &&
        SUCCEEDED(hr = IUnknown_QueryInterface(original, &IID_IACList2, (void **)&names->list)) &&
        SUCCEEDED(hr = IUnknown_QueryInterface(original, &IID_IShellService, (void **)&names->service)) &&
        SUCCEEDED(hr = IUnknown_QueryInterface(original, &IID_IPersistFolder, (void **)&names->folder)) &&
        SUCCEEDED(hr = IUnknown_QueryInterface(original, &IID_ICurrentWorkingDirectory, (void **)&names->directory)))
        hr = names_query(names, riid, out);
    IUnknown_Release(original);
    names_release(names);
    return hr;
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    (void)iface;
    if (lock) InterlockedIncrement(&references);
    else InterlockedDecrement(&references);
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = {factory_QueryInterface, factory_AddRef, factory_Release,
    factory_CreateInstance, factory_LockServer};
static IClassFactory factory = {&factory_vtbl};

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID *out)
{
    *out = NULL;
    if (!IsEqualCLSID(clsid, &CLSID_ACListISF)) return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&factory, riid, out);
}

STDAPI DllCanUnloadNow(void)
{
    return references ? S_FALSE : S_OK;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
