/* w8apps.dll: starts the apps that come with Windows 8 (PC settings), which is the immersive shell's work there.
 *
 * An app is a COM server of its own. Who starts it hands it the maker of its window (ICoreWindowFactory) and the
 * arguments of its launch; both go over to the app as a few values (IMarshal) and are made again there. The window
 * itself is Windows' own (windows.ui.dll), and the shell finds it by its class.
 *
 * The shell asks the class ApplicationActivationManager to start an app. Here that class starts the apps that
 * w4w has installed from the user's own Windows (the value Win4WineApp of their package) and leaves all others,
 * such as those of the Store, to Windows' class in twinui.dll. */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <inspectable.h>
#include <winstring.h>
#include <activation.h>

/* mingw-w64 declares these two and has them in no library */
const GUID IID_IActivationFactory = {0x00000035,0x0000,0x0000,{0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
const GUID IID_IInspectable = {0xaf86e2e0,0xb12d,0x4c6a,{0x9c,0x5a,0xd7,0xaa,0x65,0x10,0x1e,0x90}};

#define IID_OF(name, ...) static const GUID name = __VA_ARGS__
IID_OF(CLSID_AppLaunch, {0x6b0f7c52,0x2f0e,0x4c39,{0x9d,0x0a,0x57,0x34,0x57,0x61,0x70,0x70}});
IID_OF(IID_ICoreWindow, {0x79b9d5f2,0x879e,0x4b89,{0xb7,0x98,0x79,0xe4,0x75,0x98,0x03,0x0c}});
IID_OF(IID_ICoreWindowFactory, {0xcd292360,0x2763,0x4085,{0x8a,0x9f,0x74,0xb2,0x24,0xa2,0x91,0x75}});
IID_OF(IID_ICoreWindowFactoryPriv, {0xc7ee80fc,0x8335,0x492c,{0x81,0xfb,0x11,0xd2,0xe1,0x0b,0x2f,0xf9}});
IID_OF(IID_IActivatedEventArgs, {0xcf651713,0xcd08,0x4fd8,{0xb6,0x97,0xa2,0x81,0xb6,0x54,0x4e,0x2e}});
IID_OF(IID_ILaunchActivatedEventArgs, {0xfbc93e26,0xa14a,0x4b4f,{0x82,0xb0,0x33,0xbe,0xd9,0x20,0xaf,0x52}});
IID_OF(IID_ISplashScreen, {0xca4d975c,0xd4d6,0x43f0,{0x97,0xc0,0x08,0x33,0xc6,0x39,0x1c,0x24}});
IID_OF(IID_IApplicationProcess, {0x5524fe34,0x8da7,0x40a8,{0x81,0x65,0xe8,0xb3,0x7a,0x8b,0x4a,0x4b}});
IID_OF(CLSID_ApplicationActivationManager_, {0x45ba127d,0x10a8,0x46ea,{0x8a,0xb7,0x56,0xea,0x90,0x78,0x94,0x3c}});
IID_OF(IID_IApplicationActivationManager_, {0x2e941141,0x7f97,0x4756,{0xba,0x1d,0x9d,0xec,0xde,0x89,0x4a,0x3d}});
IID_OF(IID_IApplicationActivationManagerPriv, {0x10972a3d,0x005f,0x4fb6,{0xb1,0x63,0x8b,0xc0,0x75,0x32,0x6b,0x61}});
IID_OF(IID_IActivatableApplication, {0x92696c00,0x7578,0x48e1,{0xac,0x1a,0x2c,0xa9,0x09,0xe2,0xc8,0xcf}});

enum { KIND_FACTORY = 1, KIND_ARGUMENTS };
struct launch_data
{
    DWORD kind;
    RECT rect;                       /* of the window */
    WCHAR title[128], tile[64], arguments[512];
};

static LONG objects;
static IMarshalVtbl marshal_vtbl;

struct launch
{
    const void *factory, *factory_private, *args, *launch, *splash;
    IMarshal marshal;
    LONG refs;
    struct launch_data data;
    HWND window;
};
#define PART(p, member) CONTAINING_RECORD(p, struct launch, member)


static HRESULT query(struct launch *l, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_ICoreWindowFactory)) *out = &l->factory;
    else if (IsEqualGUID(iid, &IID_ICoreWindowFactoryPriv)) *out = &l->factory_private;
    else if (IsEqualGUID(iid, &IID_IActivatedEventArgs)) *out = &l->args;
    else if (IsEqualGUID(iid, &IID_ILaunchActivatedEventArgs)) *out = &l->launch;
    else if (IsEqualGUID(iid, &IID_ISplashScreen)) *out = &l->splash;
    else if (IsEqualGUID(iid, &IID_IMarshal)) *out = &l->marshal;
    else if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable))
        *out = l->data.kind == KIND_FACTORY ? (void *)&l->factory : (void *)&l->args;
    else
    {
        WCHAR name[40], text[80];
        StringFromGUID2(iid, name, 40);
        swprintf(text, 80, L"app-window: no %ls\n", name);
        OutputDebugStringW(text);
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&l->refs);
    return S_OK;
}

static ULONG release(struct launch *l)
{
    ULONG refs = InterlockedDecrement(&l->refs);
    if (!refs) { free(l); InterlockedDecrement(&objects); }
    return refs;
}

#define UNKNOWN(prefix, member) \
    static HRESULT WINAPI prefix##_QueryInterface(void *p, REFIID iid, void **out) { return query(PART(p, member), iid, out); } \
    static ULONG WINAPI prefix##_AddRef(void *p) { return InterlockedIncrement(&PART(p, member)->refs); } \
    static ULONG WINAPI prefix##_Release(void *p) { return release(PART(p, member)); }
UNKNOWN(factory, factory)
UNKNOWN(private, factory_private)
UNKNOWN(args, args)
UNKNOWN(launch, launch)
UNKNOWN(splash, splash)

static HRESULT WINAPI get_iids(void *p, ULONG *count, IID **iids) { (void)p; *count = 0; *iids = NULL; return S_OK; }
static HRESULT WINAPI get_trust(void *p, TrustLevel *level) { (void)p; *level = BaseTrust; return S_OK; }
static HRESULT text(const WCHAR *value, HSTRING *out) { return WindowsCreateString(value, (UINT32)wcslen(value), out); }
static HRESULT WINAPI factory_name(void *p, HSTRING *out) { (void)p; return text(L"Windows.UI.Core.CoreWindowFactory", out); }
static HRESULT WINAPI args_name(void *p, HSTRING *out) { (void)p; return text(L"Windows.ApplicationModel.Activation.LaunchActivatedEventArgs", out); }
static HRESULT WINAPI splash_name(void *p, HSTRING *out) { (void)p; return text(L"Windows.ApplicationModel.Activation.SplashScreen", out); }

/* ---- The window ---- */

typedef HRESULT (WINAPI *create_core_window)(int type, const WCHAR *title, int x, int y, UINT width, UINT height,
                                             HWND owner, REFIID iid, void **window);
typedef HRESULT (WINAPI *create_core_window10)(int type, const WCHAR *title, int x, int y, UINT width, UINT height,
                                               DWORD attributes, HWND owner, REFIID iid, void **window);

/* Windows 10's function has an argument more */
static BOOL is_windows10(HMODULE module)
{
    HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(VS_VERSION_INFO), (const WCHAR *)RT_VERSION);
    const DWORD *data = res ? LockResource(LoadResource(module, res)) : NULL;
    DWORD i, count = res ? SizeofResource(module, res) / sizeof(*data) : 0;
    for (i = 0; data && i + 2 < count; i++)
        if (data[i] == VS_FFI_SIGNATURE) return HIWORD(data[i + 2]) >= 10;
    return FALSE;
}

/* ---- Windows 10's shell broker ----
 *
 * Apps ask the shell for its services through one object that Explorer's immersive shell registers. win4wine has
 * no such shell on Windows 10: each app gets this one, in its own process, with the service that apps cannot do
 * without: who draws the title bar. */
IID_OF(CLSID_ImmersiveShellBroker, {0x228826af,0x02e1,0x4226,{0xa9,0xe0,0x99,0xa8,0x55,0xe4,0x55,0xa6}});
IID_OF(IID_IImmersiveShellBroker, {0x9767060c,0x9476,0x42e2,{0x8f,0x7b,0x2f,0x10,0xfd,0x13,0x76,0x5c}});
IID_OF(IID_ITitleBarAppearanceBroker, {0x8eee72cd,0x6f62,0x4d1e,{0x94,0xcc,0x83,0xed,0x66,0x55,0xa7,0x35}});

static struct { const void *broker, *title; } broker;
static IUnknown *broker_marshal;  /* used on any thread as it is */

static void log_guid(const char *what, REFIID iid)
{
    WCHAR name[40], line[120];
    StringFromGUID2(iid, name, 40);
    swprintf(line, 120, L"app-window: %hs %ls\n", what, name);
    OutputDebugStringW(line);
}

static HRESULT WINAPI broker_QueryInterface(void *p, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IMarshal)) return broker_marshal ? IUnknown_QueryInterface(broker_marshal, iid, out) : E_NOINTERFACE;
    *out = IsEqualGUID(iid, &IID_IUnknown) ? p : IsEqualGUID(iid, &IID_IImmersiveShellBroker) ? (void *)&broker.broker :
           IsEqualGUID(iid, &IID_ITitleBarAppearanceBroker) ? (void *)&broker.title : NULL;
    if (!*out) log_guid("broker has no", iid);
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI broker_AddRef(void *p) { (void)p; return 2; }
static ULONG WINAPI broker_Release(void *p) { (void)p; return 1; }
static HRESULT WINAPI broker_unknown_method(void *p) { (void)p; OutputDebugStringW(L"app-window: an unknown method of the broker\n"); return E_NOTIMPL; }
static HRESULT WINAPI broker_GetService(void *p, REFGUID service, REFIID iid, void **out)
{
    (void)p;
    *out = NULL;
    if (IsEqualGUID(service, &IID_ITitleBarAppearanceBroker)) return broker_QueryInterface(&broker.title, iid, out);
    log_guid("broker has no service", service);
    return E_NOINTERFACE;
}
static HRESULT WINAPI title_change(void *p, UINT64 window)
{
    WCHAR line[80];
    (void)p;
    swprintf(line, 80, L"app-window: title bar %llx\n", window);
    OutputDebugStringW(line);
    return S_OK;
}

static const void *const broker_vtbl[] = { (void *)broker_QueryInterface, (void *)broker_AddRef, (void *)broker_Release,
    (void *)broker_unknown_method, (void *)broker_unknown_method, (void *)broker_unknown_method, (void *)broker_unknown_method,
    (void *)broker_unknown_method, (void *)broker_unknown_method, (void *)broker_unknown_method, (void *)broker_unknown_method,
    (void *)broker_unknown_method, (void *)broker_GetService, (void *)broker_unknown_method, (void *)broker_unknown_method };
static const void *const title_vtbl[] = { (void *)broker_QueryInterface, (void *)broker_AddRef, (void *)broker_Release,
    (void *)title_change, (void *)title_change, (void *)title_change };

static HRESULT WINAPI broker_class_QueryInterface(IClassFactory *p, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IMarshal)) return broker_QueryInterface(p, iid, out);
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory) ? p : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI broker_class_AddRef(IClassFactory *p) { (void)p; return 2; }
static ULONG WINAPI broker_class_Release(IClassFactory *p) { (void)p; return 1; }
static HRESULT WINAPI broker_class_CreateInstance(IClassFactory *p, IUnknown *outer, REFIID iid, void **out)
{ (void)p; *out = NULL; return outer ? CLASS_E_NOAGGREGATION : broker_QueryInterface(&broker.broker, iid, out); }
static HRESULT WINAPI broker_class_LockServer(IClassFactory *p, BOOL lock) { (void)p; (void)lock; return S_OK; }
static IClassFactoryVtbl broker_class_vtbl = { broker_class_QueryInterface, broker_class_AddRef, broker_class_Release,
    broker_class_CreateInstance, broker_class_LockServer };
static IClassFactory broker_class = { &broker_class_vtbl };

static void register_broker(void)
{
    static LONG once;
    DWORD cookie;
    HRESULT hr;
    if (InterlockedExchange(&once, 1)) return;
    broker.broker = broker_vtbl;
    broker.title = title_vtbl;
    CoCreateFreeThreadedMarshaler(NULL, &broker_marshal);
    InterlockedIncrement(&objects);  /* this DLL stays */
    hr = CoRegisterClassObject(&CLSID_ImmersiveShellBroker, (IUnknown *)&broker_class, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie);
    if (FAILED(hr)) OutputDebugStringW(L"app-window: the broker cannot be registered\n");
}

static HRESULT WINAPI factory_CreateCoreWindow(void *p, HSTRING title, void **window)
{
    struct launch *l = PART(p, factory);
    HMODULE ui = LoadLibraryW(L"windows.ui.dll");
    create_core_window create = ui ? (create_core_window)(void *)GetProcAddress(ui, MAKEINTRESOURCEA(1500)) : NULL;
    const WCHAR *name = WindowsGetStringRawBuffer(title, NULL);
    HRESULT hr;
    *window = NULL;
    if (!create) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    if (!name || !*name) name = l->data.title;
    if (is_windows10(ui))
    {
        register_broker();
        hr = ((create_core_window10)(void *)create)(0, name, l->data.rect.left, l->data.rect.top, l->data.rect.right - l->data.rect.left,
                                                    l->data.rect.bottom - l->data.rect.top, 0, NULL, &IID_ICoreWindow, window);
    }
    else
        hr = create(0 /* the body of an app */, name, l->data.rect.left, l->data.rect.top, l->data.rect.right - l->data.rect.left,
                    l->data.rect.bottom - l->data.rect.top, NULL, &IID_ICoreWindow, window);
    return hr;
}

static HRESULT WINAPI factory_get_WindowReuseAllowed(void *p, boolean *allowed) { (void)p; *allowed = TRUE; return S_OK; }

static HRESULT WINAPI private_window(void *p, HWND window) { PART(p, factory_private)->window = window; return S_OK; }
static HRESULT WINAPI private_register(void *p, void *object, HANDLE *cookie) { (void)p; (void)object; *cookie = NULL; return E_NOTIMPL; }

/* ---- The arguments ---- */

static HRESULT WINAPI args_get_Kind(void *p, int *kind) { (void)p; *kind = 0; return S_OK; }
static HRESULT WINAPI args_get_PreviousExecutionState(void *p, int *state) { (void)p; *state = 0; return S_OK; }
static HRESULT WINAPI args_get_SplashScreen(void *p, void **splash) { struct launch *l = PART(p, args); InterlockedIncrement(&l->refs); *splash = &l->splash; return S_OK; }
static HRESULT WINAPI launch_get_Arguments(void *p, HSTRING *out) { return text(PART(p, launch)->data.arguments, out); }
static HRESULT WINAPI launch_get_TileId(void *p, HSTRING *out) { return text(PART(p, launch)->data.tile, out); }
static HRESULT WINAPI splash_get_ImageLocation(void *p, float *rect)
{
    const RECT *r = &PART(p, splash)->data.rect;
    rect[0] = (r->right - r->left - 620) / 2.0f; rect[1] = (r->bottom - r->top - 300) / 2.0f; rect[2] = 620; rect[3] = 300;
    return S_OK;
}
static HRESULT WINAPI splash_add_Dismissed(void *p, void *handler, INT64 *token) { (void)p; (void)handler; *token = 1; return S_OK; }
static HRESULT WINAPI splash_remove_Dismissed(void *p, INT64 token) { (void)p; (void)token; return S_OK; }

#define UNKNOWN_TABLE(prefix) (void *)prefix##_QueryInterface, (void *)prefix##_AddRef, (void *)prefix##_Release
static const void *const factory_vtbl[] = { UNKNOWN_TABLE(factory), (void *)get_iids, (void *)factory_name, (void *)get_trust,
    (void *)factory_CreateCoreWindow, (void *)factory_get_WindowReuseAllowed };
static const void *const private_vtbl[] = { UNKNOWN_TABLE(private), (void *)private_window, (void *)private_register };
static const void *const args_vtbl[] = { UNKNOWN_TABLE(args), (void *)get_iids, (void *)args_name, (void *)get_trust,
    (void *)args_get_Kind, (void *)args_get_PreviousExecutionState, (void *)args_get_SplashScreen };
static const void *const launch_vtbl[] = { UNKNOWN_TABLE(launch), (void *)get_iids, (void *)args_name, (void *)get_trust,
    (void *)launch_get_Arguments, (void *)launch_get_TileId };
static const void *const splash_vtbl[] = { UNKNOWN_TABLE(splash), (void *)get_iids, (void *)splash_name, (void *)get_trust,
    (void *)splash_get_ImageLocation, (void *)splash_add_Dismissed, (void *)splash_remove_Dismissed };

static struct launch *make(const struct launch_data *data)
{
    struct launch *l = calloc(1, sizeof(*l));
    if (!l) return NULL;
    l->factory = factory_vtbl; l->factory_private = private_vtbl; l->args = args_vtbl; l->launch = launch_vtbl;
    l->splash = splash_vtbl; l->marshal.lpVtbl = &marshal_vtbl;
    l->refs = 1; l->data = *data;
    InterlockedIncrement(&objects);
    return l;
}

/* ---- From the starter to the app ---- */

static HRESULT WINAPI marshal_QueryInterface(IMarshal *p, REFIID iid, void **out) { return query(PART(p, marshal), iid, out); }
static ULONG WINAPI marshal_AddRef(IMarshal *p) { return InterlockedIncrement(&PART(p, marshal)->refs); }
static ULONG WINAPI marshal_Release(IMarshal *p) { return release(PART(p, marshal)); }
static HRESULT WINAPI marshal_GetUnmarshalClass(IMarshal *p, REFIID iid, void *object, DWORD context, void *more, DWORD flags, CLSID *clsid)
{ (void)p; (void)iid; (void)object; (void)context; (void)more; (void)flags; *clsid = CLSID_AppLaunch; return S_OK; }
static HRESULT WINAPI marshal_GetMarshalSizeMax(IMarshal *p, REFIID iid, void *object, DWORD context, void *more, DWORD flags, DWORD *size)
{ (void)p; (void)iid; (void)object; (void)context; (void)more; (void)flags; *size = sizeof(struct launch_data); return S_OK; }
static HRESULT WINAPI marshal_MarshalInterface(IMarshal *p, IStream *stream, REFIID iid, void *object, DWORD context, void *more, DWORD flags)
{ (void)iid; (void)object; (void)context; (void)more; (void)flags; return IStream_Write(stream, &PART(p, marshal)->data, sizeof(struct launch_data), NULL); }
static HRESULT WINAPI marshal_UnmarshalInterface(IMarshal *p, IStream *stream, REFIID iid, void **out)
{
    struct launch_data data;
    ULONG size = 0;
    struct launch *l;
    HRESULT hr = IStream_Read(stream, &data, sizeof(data), &size);
    (void)p;
    *out = NULL;
    if (FAILED(hr) || size != sizeof(data)) return FAILED(hr) ? hr : E_FAIL;
    data.title[ARRAYSIZE(data.title) - 1] = data.tile[ARRAYSIZE(data.tile) - 1] = data.arguments[ARRAYSIZE(data.arguments) - 1] = 0;
    if (!(l = make(&data))) return E_OUTOFMEMORY;
    hr = query(l, iid, out);
    release(l);
    return hr;
}
static HRESULT WINAPI marshal_ReleaseMarshalData(IMarshal *p, IStream *stream) { (void)p; (void)stream; return S_OK; }
static HRESULT WINAPI marshal_DisconnectObject(IMarshal *p, DWORD reserved) { (void)p; (void)reserved; return S_OK; }
static IMarshalVtbl marshal_vtbl = { marshal_QueryInterface, marshal_AddRef, marshal_Release, marshal_GetUnmarshalClass,
    marshal_GetMarshalSizeMax, marshal_MarshalInterface, marshal_UnmarshalInterface, marshal_ReleaseMarshalData, marshal_DisconnectObject };

static HRESULT create_launch(const struct launch_data *data, REFIID iid, void **out)
{
    struct launch *l = make(data);
    HRESULT hr = l ? query(l, iid, out) : E_OUTOFMEMORY;
    if (l) release(l);
    return hr;
}

/* ---- Starting an app ---- */

#define PACKAGES L"Software\\Classes\\ActivatableClasses\\Package"
#define LAUNCH   L"Software\\Classes\\Extensions\\ContractId\\Windows.Launch\\PackageId"

struct application { const struct { void *base[6]; HRESULT (WINAPI *Activate)(void *, void *, HSTRING, void *); } *vtbl; };
struct app_process { const struct { void *base[3]; HRESULT (WINAPI *GetProcessId)(void *, DWORD *); } *vtbl; };

static BOOL read_text(HKEY root, const WCHAR *path, const WCHAR *name, WCHAR *value, DWORD size)
{
    size *= sizeof(WCHAR);
    return !RegGetValueW(root, path, name, RRF_RT_REG_SZ, NULL, value, &size) && *value;
}

/* The class that opens the app with this name (FAMILY!APP), if its package is one of w4w's */
static BOOL find_app(const WCHAR *app, CLSID *clsid)
{
    WCHAR package[256], path[800], class[256], text[512];
    BOOL found = FALSE;
    HKEY packages, classes;
    DWORD mark, size;

    if (!app || !wcschr(app, '!')) return FALSE;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, PACKAGES, 0, KEY_READ, &packages)) return FALSE;
    for (DWORD i = 0; !found && !RegEnumKeyW(packages, i, package, ARRAYSIZE(package)); i++)
    {
        size = sizeof(mark);
        if (RegGetValueW(packages, package, L"Win4WineApp", RRF_RT_REG_DWORD, NULL, &mark, &size) || !mark) continue;
        /* a package has classes for its background work and for opening files too */
        swprintf(path, ARRAYSIZE(path), LAUNCH L"\\%ls\\ActivatableClassId", package);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &classes)) continue;
        for (DWORD k = 0; !found && !RegEnumKeyW(classes, k, class, ARRAYSIZE(class)); k++)
        {
            swprintf(path, ARRAYSIZE(path), L"%ls\\ActivatableClassId\\%ls", package, class);
            if (!read_text(packages, path, L"CLSID", text, ARRAYSIZE(text)) || FAILED(CLSIDFromString(text, clsid))) continue;
            if (!read_text(packages, path, L"Server", text, ARRAYSIZE(text))) continue;
            swprintf(path, ARRAYSIZE(path), L"%ls\\Server\\%ls", package, text);
            found = read_text(packages, path, L"AppUserModelId", text, ARRAYSIZE(text)) && !_wcsicmp(text, app);
        }
        RegCloseKey(classes);
    }
    RegCloseKey(packages);
    return found;
}

struct start
{
    CLSID clsid;
    struct launch_data data;
    HRESULT hr;
    DWORD pid;
};

static HRESULT start_app(struct start *s)
{
    static const WCHAR contract_name[] = L"Windows.Launch";
    IActivationFactory *factory;
    struct application *app = NULL;
    struct app_process *process;
    IInspectable *object = NULL;
    IUnknown *windows = NULL, *args = NULL;
    HSTRING_HEADER header;
    HSTRING contract;
    HRESULT hr;

    if (FAILED(hr = CoGetClassObject(&s->clsid, CLSCTX_LOCAL_SERVER, NULL, &IID_IActivationFactory, (void **)&factory))) return hr;
    if (SUCCEEDED(hr = IActivationFactory_ActivateInstance(factory, &object)))
        hr = IInspectable_QueryInterface(object, &IID_IActivatableApplication, (void **)&app);
    s->data.kind = KIND_FACTORY;
    if (SUCCEEDED(hr)) hr = create_launch(&s->data, &IID_ICoreWindowFactory, (void **)&windows);
    s->data.kind = KIND_ARGUMENTS;
    if (SUCCEEDED(hr)) hr = create_launch(&s->data, &IID_IActivatedEventArgs, (void **)&args);
    if (SUCCEEDED(hr)) hr = WindowsCreateStringReference(contract_name, ARRAYSIZE(contract_name) - 1, &header, &contract);
    if (SUCCEEDED(hr))
    {
        CoAllowSetForegroundWindow((IUnknown *)object, NULL);
        hr = app->vtbl->Activate(app, windows, contract, args);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(IInspectable_QueryInterface(object, &IID_IApplicationProcess, (void **)&process)))
    {
        process->vtbl->GetProcessId(process, &s->pid);
        IUnknown_Release((IUnknown *)process);
    }
    if (args) IUnknown_Release(args);
    if (windows) IUnknown_Release(windows);
    if (app) IUnknown_Release((IUnknown *)app);
    if (object) IInspectable_Release(object);
    IActivationFactory_Release(factory);
    return hr;
}

/* On a thread of its own: the app talks to the shell's threads while it starts */
static DWORD WINAPI start_thread(void *arg)
{
    struct start *s = arg;
    if (SUCCEEDED(s->hr = CoInitializeEx(NULL, COINIT_MULTITHREADED)))
    {
        s->hr = start_app(s);
        CoUninitialize();
    }
    return 0;
}

/* Enter in the search box starts an app while the box still has the keyboard. The
 * shell then takes the app's window for one that ends the search, and never shows
 * it: the search goes first, as it does with a click on what it found. */
static void end_search(void)
{
    HWND start = FindWindowW(L"ImmersiveLauncher", NULL);
    WCHAR class[32];
    if (start && GetClassNameW(GetForegroundWindow(), class, ARRAYSIZE(class)) && !wcscmp(class, L"SearchPane"))
        SetForegroundWindow(start);
}

/* S_FALSE: not one of w4w's apps */
__declspec(dllexport) HRESULT WINAPI AppStart(const WCHAR *app, const WCHAR *arguments, DWORD *pid)
{
    MONITORINFO monitor = { .cbSize = sizeof(monitor) };
    struct start *s;
    HANDLE thread;
    HRESULT hr;
    DWORD index;
    POINT pt;

    if (pid) *pid = 0;
    if (!(s = calloc(1, sizeof(*s)))) return E_OUTOFMEMORY;
    if (!find_app(app, &s->clsid)) { free(s); return S_FALSE; }
    end_search();
    GetCursorPos(&pt);
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &monitor);
    s->data.rect = monitor.rcMonitor;
    lstrcpynW(s->data.title, wcschr(app, '!') + 1, ARRAYSIZE(s->data.title));
    lstrcpynW(s->data.tile, L"App", ARRAYSIZE(s->data.tile));
    lstrcpynW(s->data.arguments, arguments ? arguments : L"", ARRAYSIZE(s->data.arguments));
    if (!(thread = CreateThread(NULL, 0, start_thread, s, 0, NULL))) { free(s); return E_FAIL; }
    hr = CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS | COWAIT_DISPATCH_WINDOW_MESSAGES, 30000, 1, &thread, &index);
    if (hr == CO_E_NOTINITIALIZED) hr = HRESULT_FROM_WIN32(WaitForSingleObject(thread, 30000));
    CloseHandle(thread);
    if (hr != S_OK) return FAILED(hr) ? hr : E_FAIL;  /* the thread still has S */
    if (SUCCEEDED(hr = s->hr) && pid) *pid = s->pid;
    free(s);
    return FAILED(hr) ? hr : S_OK;
}

/* ---- The class that the shell starts apps with ---- */

struct manager
{
    const void *manager, *priv;
    LONG refs;
    IUnknown *windows;  /* Windows' own */
};
#define MANAGER(p, member) CONTAINING_RECORD(p, struct manager, member)

static IUnknown *windows_manager(struct manager *m)
{
    HRESULT (WINAPI *get_class)(REFCLSID, REFIID, void **);
    IClassFactory *factory;
    HMODULE twinui;

    if (!m->windows && (twinui = LoadLibraryW(L"twinui.dll")) &&
        (get_class = (void *)GetProcAddress(twinui, "DllGetClassObject")) &&
        SUCCEEDED(get_class(&CLSID_ApplicationActivationManager_, &IID_IClassFactory, (void **)&factory)))
    {
        IClassFactory_CreateInstance(factory, NULL, &IID_IUnknown, (void **)&m->windows);
        IClassFactory_Release(factory);
    }
    return m->windows;
}

static HRESULT manager_query(struct manager *m, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IApplicationActivationManager_)) *out = &m->manager;
    else if (IsEqualGUID(iid, &IID_IApplicationActivationManagerPriv)) *out = &m->priv;
    else
    {
        *out = NULL;
        return windows_manager(m) ? IUnknown_QueryInterface(m->windows, iid, out) : E_NOINTERFACE;
    }
    InterlockedIncrement(&m->refs);
    return S_OK;
}

static ULONG manager_release(struct manager *m)
{
    ULONG refs = InterlockedDecrement(&m->refs);
    if (!refs)
    {
        if (m->windows) IUnknown_Release(m->windows);
        free(m);
        InterlockedDecrement(&objects);
    }
    return refs;
}

#define MANAGER_UNKNOWN(prefix, member) \
    static HRESULT WINAPI prefix##_QueryInterface(void *p, REFIID iid, void **out) { return manager_query(MANAGER(p, member), iid, out); } \
    static ULONG WINAPI prefix##_AddRef(void *p) { return InterlockedIncrement(&MANAGER(p, member)->refs); } \
    static ULONG WINAPI prefix##_Release(void *p) { return manager_release(MANAGER(p, member)); }
MANAGER_UNKNOWN(manager, manager)
MANAGER_UNKNOWN(priv, priv)

/* Method SLOT of Windows' own object */
#define WINDOWS_CALL(m, iid, slot, types, ...) do { \
    IUnknown *own; HRESULT res; \
    if (!windows_manager(m)) return E_FAIL; \
    if (FAILED(res = IUnknown_QueryInterface((m)->windows, iid, (void **)&own))) return res; \
    res = ((HRESULT (WINAPI *) types)(*(void ***)own)[slot])(own, __VA_ARGS__); \
    IUnknown_Release(own); \
    return res; } while (0)
#define PUBLIC(slot, types, ...) WINDOWS_CALL(MANAGER(p, manager), &IID_IApplicationActivationManager_, slot, types, __VA_ARGS__)
#define PRIVATE(slot, types, ...) WINDOWS_CALL(MANAGER(p, priv), &IID_IApplicationActivationManagerPriv, slot, types, __VA_ARGS__)

static HRESULT WINAPI manager_ActivateApplication(void *p, const WCHAR *app, const WCHAR *args, int options, DWORD *pid)
{
    HRESULT hr = AppStart(app, args, pid);
    if (hr != S_FALSE) return hr;
    PUBLIC(3, (void *, const WCHAR *, const WCHAR *, int, DWORD *), app, args, options, pid);
}
static HRESULT WINAPI manager_ActivateForFile(void *p, const WCHAR *app, void *items, const WCHAR *verb, DWORD *pid)
{ PUBLIC(4, (void *, const WCHAR *, void *, const WCHAR *, DWORD *), app, items, verb, pid); }
static HRESULT WINAPI manager_ActivateForProtocol(void *p, const WCHAR *app, void *items, DWORD *pid)
{ PUBLIC(5, (void *, const WCHAR *, void *, DWORD *), app, items, pid); }

/* What the arguments of a launch say */
static HRESULT start_with(HSTRING app, IUnknown *args, DWORD *pid)
{
    struct { const struct { void *base[6]; HRESULT (WINAPI *get_Arguments)(void *, HSTRING *); } *vtbl; } *launch;
    WCHAR value[512] = L"";
    HSTRING string;

    if (args && SUCCEEDED(IUnknown_QueryInterface(args, &IID_ILaunchActivatedEventArgs, (void **)&launch)))
    {
        if (SUCCEEDED(launch->vtbl->get_Arguments(launch, &string)))
        {
            lstrcpynW(value, WindowsGetStringRawBuffer(string, NULL), ARRAYSIZE(value));
            WindowsDeleteString(string);
        }
        IUnknown_Release((IUnknown *)launch);
    }
    return AppStart(WindowsGetStringRawBuffer(app, NULL), value, pid);
}

static HRESULT WINAPI priv_3(void *p, void *extension, void *args, void *site, int options, DWORD *pid)
{ PRIVATE(3, (void *, void *, void *, void *, int, DWORD *), extension, args, site, options, pid); }
static HRESULT WINAPI priv_4(void *p, HSTRING app, IUnknown *args, HSTRING contract, void *site, int options, DWORD *pid)
{
    HRESULT hr = start_with(app, args, pid);
    if (hr != S_FALSE) return hr;
    PRIVATE(4, (void *, HSTRING, void *, HSTRING, void *, int, DWORD *), app, args, contract, site, options, pid);
}
static HRESULT WINAPI priv_5(void *p, HSTRING app, IUnknown *args, HSTRING contract, void *site, int options, DWORD *pid)
{
    HRESULT hr = start_with(app, args, pid);
    if (hr != S_FALSE) return hr;
    PRIVATE(5, (void *, HSTRING, void *, HSTRING, void *, int, DWORD *), app, args, contract, site, options, pid);
}
static HRESULT WINAPI priv_6(void *p, HSTRING app, int one, int two) { PRIVATE(6, (void *, HSTRING, int, int), app, one, two); }
static HRESULT WINAPI priv_7(void *p, HSTRING app, int *state) { PRIVATE(7, (void *, HSTRING, int *), app, state); }
static HRESULT WINAPI priv_8(void *p, HSTRING app, HSTRING id, void *args, HSTRING contract, void *site, int options, DWORD *pid)
{ PRIVATE(8, (void *, HSTRING, HSTRING, void *, HSTRING, void *, int, DWORD *), app, id, args, contract, site, options, pid); }

static const void *const manager_vtbl[] = { UNKNOWN_TABLE(manager), (void *)manager_ActivateApplication,
    (void *)manager_ActivateForFile, (void *)manager_ActivateForProtocol };
static const void *const priv_vtbl[] = { UNKNOWN_TABLE(priv), (void *)priv_3, (void *)priv_4, (void *)priv_5,
    (void *)priv_6, (void *)priv_7, (void *)priv_8 };

static HRESULT create_manager(REFIID iid, void **out)
{
    struct manager *m = calloc(1, sizeof(*m));
    HRESULT hr;
    if (!m) return E_OUTOFMEMORY;
    m->manager = manager_vtbl; m->priv = priv_vtbl; m->refs = 1;
    InterlockedIncrement(&objects);
    hr = manager_query(m, iid, out);
    manager_release(m);
    return hr;
}

/* ---- The classes ---- */

static IClassFactory manager_factory;

static HRESULT WINAPI class_QueryInterface(IClassFactory *p, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IClassFactory) ? p : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI class_AddRef(IClassFactory *p) { (void)p; return 2; }
static ULONG WINAPI class_Release(IClassFactory *p) { (void)p; return 1; }
static HRESULT WINAPI class_CreateInstance(IClassFactory *p, IUnknown *outer, REFIID iid, void **out)
{
    const struct launch_data none = {0};
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return p == &manager_factory ? create_manager(iid, out) : create_launch(&none, iid, out);
}
static HRESULT WINAPI class_LockServer(IClassFactory *p, BOOL lock) { (void)p; if (lock) InterlockedIncrement(&objects); else InterlockedDecrement(&objects); return S_OK; }
static IClassFactoryVtbl class_vtbl = { class_QueryInterface, class_AddRef, class_Release, class_CreateInstance, class_LockServer };
static IClassFactory class_factory = { &class_vtbl }, manager_factory = { &class_vtbl };

__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualGUID(clsid, &CLSID_AppLaunch)) return class_QueryInterface(&class_factory, iid, out);
    if (IsEqualGUID(clsid, &CLSID_ApplicationActivationManager_)) return class_QueryInterface(&manager_factory, iid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}
__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void) { return objects ? S_FALSE : S_OK; }
