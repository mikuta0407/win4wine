/* w10-host.exe: starts Windows 10's shell infrastructure host, Microsoft's sihost.exe, and
 * returns when Explorer can find in it what its immersive shell asks for first: the
 * "navigation server", where the shell and the apps meet, and the shell service host, which
 * leads to the lifetime manager of the apps. On Windows the user manager starts sihost.exe
 * at sign-in, before userinit.exe starts Explorer.
 *
 * Copyright 2026 win4wine contributors */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <sddl.h>
#include <stdio.h>

#define STARTED L"NavigationServer Started"
#define CHANGED_STATE ((HRESULT)0x8000000c)  /* E_CHANGED_STATE */

static const CLSID CLSID_ShellServiceHost = {0x6b3b8d23, 0xfa8d, 0x40b9, {0x8d, 0xbd, 0xb9, 0x50, 0x33, 0x3e, 0x2c, 0x52}};
static const IID IID_Unknown = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};

/* the event that Windows names so; apps in their containers may open it too */
static HANDLE named_event(const WCHAR *name)
{
    SECURITY_ATTRIBUTES sa = {.nLength = sizeof(sa)};
    HANDLE event;

    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;SY)(A;;0x001F0003;;;WD)(A;;0x001F0003;;;AC)",
                                                         SDDL_REVISION_1, &sa.lpSecurityDescriptor, NULL);
    event = CreateEventW(&sa, TRUE, FALSE, name);
    LocalFree(sa.lpSecurityDescriptor);
    return event;
}

static BOOL has_service_host(void)
{
    IUnknown *factory;

    if (FAILED(CoGetClassObject(&CLSID_ShellServiceHost, CLSCTX_LOCAL_SERVER | CLSCTX_NO_CODE_DOWNLOAD, NULL,
                                &IID_Unknown, (void **)&factory))) return FALSE;
    IUnknown_Release(factory);
    return TRUE;
}

/* Makes FILE with the statements of SCRIPT, in which @USER@ stands for the user's security ID: the
 * packages' database (w4w/internal/win7/immersive10.go), with SQLite as Windows' own service has it. */
static int make_database(const WCHAR *file, const WCHAR *script)
{
    int (__cdecl *open16)(const void *, void **);
    int (__cdecl *exec)(void *, const char *, void *, void *, char **);
    int (__cdecl *close)(void *);
    HMODULE sqlite = LoadLibraryW(L"C:\\windows\\system32\\staterepository.core.dll");
    BYTE user[256];
    DWORD size = sizeof(user), length, got, i;
    HANDLE token, handle;
    char *text, *at, *error = NULL;
    void *db;
    int ret;

    open16 = (void *)GetProcAddress(sqlite, "sqlite3_open16");
    exec = (void *)GetProcAddress(sqlite, "sqlite3_exec");
    close = (void *)GetProcAddress(sqlite, "sqlite3_close");
    if (!open16 || !exec || !close)
    {
        fprintf(stderr, "w10-host: staterepository.core.dll cannot be used: error %lu\n", GetLastError());
        return 1;
    }
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token) ||
        !GetTokenInformation(token, TokenUser, user, size, &size)) return 1;
    handle = CreateFileW(script, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) return 1;
    length = GetFileSize(handle, NULL);
    if (!(text = calloc(1, length + 1)) || !ReadFile(handle, text, length, &got, NULL) || got != length) return 1;
    CloseHandle(handle);
    if ((at = strstr(text, "@USER@")))
    {
        const BYTE *sid = ((TOKEN_USER *)user)->User.Sid;
        char *changed = malloc(length + 2 * SECURITY_MAX_SID_SIZE + 1), *to = changed + (at - text);

        memcpy(changed, text, at - text);
        for (i = 0; i < GetLengthSid((PSID)sid); i++) to += sprintf(to, "%02x", sid[i]);
        strcpy(to, at + 6);
        text = changed;
    }
    DeleteFileW(file);
    if (!(ret = open16(file, &db))) ret = exec(db, text, NULL, NULL, &error);
    if (ret) fprintf(stderr, "w10-host: %ls: SQLite error %d: %s\n", file, ret, error ? error : "");
    close(db);
    return ret != 0;
}

/* The store of Start's tiles and apps, which Windows' own service tiledatamodelsvc keeps (tileobjserver.dll).
 * Only what is called here has its parameters. */
typedef struct VisualElement VisualElement;
typedef struct VisualProperty VisualProperty;
typedef struct TileManager TileManager;
typedef struct TileEnumerator TileEnumerator;

struct VisualProperty
{
    struct
    {
        void *unknown[2];
        ULONG (STDMETHODCALLTYPE *Release)(VisualProperty *);
        void *other[2];
        HRESULT (STDMETHODCALLTYPE *put_Text)(VisualProperty *, const WCHAR *);                 /* 28 */
    } *vtable;
};

struct VisualElement
{
    struct
    {
        void *unknown[2];
        ULONG (STDMETHODCALLTYPE *Release)(VisualElement *);
        void *other[11];
        HRESULT (STDMETHODCALLTYPE *GetProperty)(VisualElement *, DWORD, VisualProperty **);    /* 70 */
    } *vtable;
};

struct TileManager
{
    struct
    {
        void *unknown[2];
        ULONG (STDMETHODCALLTYPE *Release)(TileManager *);
        void *other;
        HRESULT (STDMETHODCALLTYPE *Create)(TileManager *, IUnknown *, const WCHAR *, DWORD, const GUID *, DWORD, DWORD,
                                            VisualElement **);                                  /* 20 */
        void *more[4];
        HRESULT (STDMETHODCALLTYPE *Save)(TileManager *, VisualElement *);                      /* 48 */
    } *vtable;
};

struct TileEnumerator
{
    struct
    {
        void *unknown[2];
        ULONG (STDMETHODCALLTYPE *Release)(TileEnumerator *);
        void *other[4];
        HRESULT (STDMETHODCALLTYPE *Find)(TileEnumerator *, IUnknown *, const WCHAR *, VisualElement **); /* 38 */
    } *vtable;
};

static const CLSID CLSID_TileManager = {0x4b6c85f1, 0xa6d9, 0x433a, {0x97, 0x89, 0x89, 0xea, 0x15, 0x36, 0x26, 0xed}};
static const IID IID_TileManager = {0xbd3e41ca, 0x2e87, 0x47a8, {0x8e, 0xc0, 0x6f, 0x0f, 0xe7, 0x67, 0x52, 0xac}};
static const CLSID CLSID_TileEnumerator = {0x4661626c, 0x9f41, 0x40a9, {0xb3, 0xf5, 0x55, 0x80, 0xe8, 0x0c, 0xb3, 0x47}};
static const IID IID_TileEnumerator = {0x93af7f9c, 0x2f24, 0x4377, {0xbe, 0x59, 0xa3, 0xa1, 0x09, 0xd0, 0xac, 0x64}};
/* the lists that an app is in */
static const GUID app_lists[] = {{0x46c4e56d, 0x4f5b, 0x4f5a, {0xb9, 0xb2, 0xb9, 0x24, 0xd9, 0xdf, 0xd5, 0xfe}},
                                 {0xf44b2a5b, 0xe36d, 0x42a1, {0x9f, 0x49, 0x15, 0x73, 0xfd, 0x45, 0x1d, 0xcc}}};

/* Enters the app of LINE, or changes its entry: its ID, that within the package, and KEY=TEXT for each property. */
static HRESULT enter_app(TileManager *manager, TileEnumerator *entries, WCHAR *line)
{
    static HRESULT (WINAPI *create_id)(const WCHAR *, IUnknown **);
    WCHAR *next, *app = wcstok(line, L"\t", &next), *name = wcstok(NULL, L"\t", &next), *text;
    VisualProperty *property;
    VisualElement *entry = NULL;
    IUnknown *id;
    HRESULT hr;

    if (!create_id && !(create_id = (void *)GetProcAddress(LoadLibraryW(L"veeventdispatcher.dll"), "VE_CreateApplicationInformation")))
        return HRESULT_FROM_WIN32(GetLastError());
    if (!name) return E_INVALIDARG;
    if (FAILED(hr = create_id(app, &id))) return hr;
    if (FAILED(entries->vtable->Find(entries, id, L"", &entry)) || !entry)
        hr = manager->vtable->Create(manager, id, name, 0xf, app_lists, ARRAYSIZE(app_lists), 0, &entry);
    IUnknown_Release(id);
    if (FAILED(hr)) return hr;
    while (SUCCEEDED(hr) && (text = wcstok(NULL, L"\t", &next)))
    {
        DWORD key = wcstoul(text, &text, 16);

        if (FAILED(hr = entry->vtable->GetProperty(entry, key, &property))) break;
        hr = property->vtable->put_Text(property, text + 1);
        property->vtable->Release(property);
    }
    if (SUCCEEDED(hr)) hr = manager->vtable->Save(manager, entry);
    entry->vtable->Release(entry);
    return hr;
}

/* Enters the apps of FILE, a line for each, into Start's store. On Windows the service that installs
 * packages does so (w4w/internal/win7/immersive10.go). */
static int enter_apps(const WCHAR *file)
{
    TileEnumerator *entries;
    TileManager *manager;
    WCHAR *text, *line, *end;
    DWORD length, got;
    HANDLE handle;
    HRESULT hr;
    int ret = 0, tries;

    handle = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) return 1;
    length = GetFileSize(handle, NULL);
    if (!(text = calloc(1, length + sizeof(WCHAR))) || !ReadFile(handle, text, length, &got, NULL) || got != length) return 1;
    CloseHandle(handle);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr = CoCreateInstance(&CLSID_TileManager, NULL, CLSCTX_ALL, &IID_TileManager, (void **)&manager)) ||
        FAILED(hr = CoCreateInstance(&CLSID_TileEnumerator, NULL, CLSCTX_ALL, &IID_TileEnumerator, (void **)&entries)))
    {
        fprintf(stderr, "w10-host: the store of Start's tiles does not open: %#lx\n", hr);
        return 1;
    }
    for (line = text; *line; line = end)
    {
        if ((end = wcschr(line, '\n'))) *end++ = 0;
        else end = line + wcslen(line);
        for (tries = 0; tries < 5; tries++)
        {
            WCHAR *copy = wcsdup(line);

            hr = enter_app(manager, entries, copy);
            free(copy);
            if (hr != CHANGED_STATE) break;  /* the service has changed the entry meanwhile */
        }
        if (FAILED(hr))
        {
            fprintf(stderr, "w10-host: not entered into Start: %#lx: %.*ls\n", hr, (int)wcscspn(line, L"\t"), line);
            ret = 1;
        }
    }
    entries->vtable->Release(entries);
    manager->vtable->Release(manager);
    CoUninitialize();
    return ret;
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR path[MAX_PATH];
    STARTUPINFOW si = {.cb = sizeof(si)};
    PROCESS_INFORMATION pi;
    DWORD ret, start = GetTickCount();
    HANDLE wait[2];

    if (argc == 4 && !wcscmp(argv[1], L"/database")) return make_database(argv[2], argv[3]);
    if (argc == 3 && !wcscmp(argv[1], L"/tiles")) return enter_apps(argv[2]);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (!(wait[0] = named_event(STARTED))) return 1;
    if (!WaitForSingleObject(wait[0], 0) && has_service_host()) return 0;  /* it runs already */

    GetSystemDirectoryW(path, MAX_PATH - 16);
    wcscat(path, L"\\sihost.exe");
    if (!CreateProcessW(path, NULL, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si, &pi))
    {
        fprintf(stderr, "w10-host: sihost.exe does not start: error %lu\n", GetLastError());
        return 2;
    }
    wait[1] = pi.hProcess;
    ret = WaitForMultipleObjects(2, wait, FALSE, 20000);
    while (!ret && !has_service_host())
    {
        if (GetTickCount() - start > 20000) ret = WAIT_TIMEOUT;
        else if (!WaitForSingleObject(pi.hProcess, 50)) ret = 1;
    }
    if (ret) fprintf(stderr, "w10-host: sihost.exe %s\n", ret == WAIT_TIMEOUT ? "is not ready in time" : "ended at once");
    return ret != 0;
}
