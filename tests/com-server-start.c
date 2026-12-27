/* A COM server that has to be started is there soon after it registers its
 * class, not at the next full second, and one that never does is waited for as
 * long as before (patch combase-find-a-started-server-sooner).
 *
 * com-server-start-test.exe [all]: "all" also waits for a server that never
 * registers (30 s).
 *
 * The test registers classes that this program itself serves, in HKLM, and
 * removes them. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

DEFINE_GUID(test_class, 0x5a1f0c00, 0x2f3d, 0x4c0e, 0x9d, 0x55, 0x3b, 0x61, 0x0a, 0x77, 0x42, 0x10);

static const struct
{
    const char *what, *arguments;
    DWORD least, most; /* ms until the answer */
    BOOL works, slow;
} cases[] =
{
    { "a server that registers at once", "serve 0", 0, 900, TRUE, FALSE },
    { "one that takes 300 ms", "serve 300", 300, 950, TRUE, FALSE },
    { "one that takes 2500 ms", "serve 2500", 2500, 3400, TRUE, FALSE },
    { "one that starts another process and ends after 1.5 s", "start 1500 2000", 2000, 3400, TRUE, FALSE },
    { "one that ends at once", "end 0", 0, 950, FALSE, FALSE },
    { "one that never registers", "end 40000", 29000, 33000, FALSE, TRUE },
};

static HRESULT WINAPI factory_query(IClassFactory *iface, REFIID iid, void **obj)
{
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IClassFactory))
    {
        *obj = NULL;
        return E_NOINTERFACE;
    }
    *obj = iface;
    return S_OK;
}

static ULONG WINAPI factory_ref(IClassFactory *iface)
{
    (void)iface;
    return 2;
}

static HRESULT WINAPI factory_create(IClassFactory *iface, IUnknown *outer, REFIID iid, void **obj)
{
    (void)iface;
    (void)outer;
    (void)iid;
    *obj = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI factory_lock(IClassFactory *iface, BOOL lock)
{
    (void)iface;
    (void)lock;
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = { factory_query, factory_ref, factory_ref, factory_create, factory_lock };
static IClassFactory factory = { &factory_vtbl };

static CLSID class_of(int which)
{
    CLSID id = test_class;

    id.Data1 += which;
    return id;
}

/* which is the number of the case, whose class this process serves */
static int serve(int which, DWORD delay)
{
    CLSID id = class_of(which);
    DWORD cookie, start;
    MSG msg;

    Sleep(delay);
    CoInitialize(NULL);
    if (FAILED(CoRegisterClassObject(&id, (IUnknown *)&factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &cookie)))
        return 1;
    for (start = GetTickCount(); GetTickCount() - start < 3000;)
    {
        MsgWaitForMultipleObjects(0, NULL, FALSE, 100, QS_ALLINPUT);
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    CoRevokeClassObject(cookie);
    CoUninitialize();
    return 0;
}

static int start_other(int which, const char *delay, const char *other)
{
    char path[MAX_PATH], line[MAX_PATH + 64];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;

    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    GetModuleFileNameA(NULL, path, sizeof(path));
    snprintf(line, sizeof(line), "\"%s\" %d serve %s", path, which, other);
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return 1;
    Sleep(atoi(delay));
    return 0;
}

static LONG registration(int which, const char *arguments)
{
    char key[128], path[MAX_PATH], line[MAX_PATH + 64];
    WCHAR name[40];
    CLSID id = class_of(which);

    StringFromGUID2(&id, name, 40);
    snprintf(key, sizeof(key), "Software\\Classes\\CLSID\\%ls", name);
    if (!arguments) return RegDeleteTreeA(HKEY_LOCAL_MACHINE, key);
    strcat(key, "\\LocalServer32");
    GetModuleFileNameA(NULL, path, sizeof(path));
    snprintf(line, sizeof(line), "\"%s\" %d %s", path, which, arguments);
    return RegSetKeyValueA(HKEY_LOCAL_MACHINE, key, NULL, REG_SZ, line, strlen(line) + 1);
}

int main(int argc, char **argv)
{
    int i, failures = 0;

    if (argc > 3 && !strcmp(argv[2], "serve")) return serve(atoi(argv[1]), atoi(argv[3]));
    if (argc > 4 && !strcmp(argv[2], "start")) return start_other(atoi(argv[1]), argv[3], argv[4]);
    if (argc > 3 && !strcmp(argv[2], "end"))
    {
        Sleep(atoi(argv[3]));
        return 0;
    }

    CoInitialize(NULL);
    for (i = 0; i < (int)(sizeof(cases) / sizeof(cases[0])); i++)
    {
        IClassFactory *found = NULL;
        CLSID id = class_of(i);
        DWORD start, time;
        HRESULT hr;
        BOOL good;

        if (cases[i].slow && argc < 2) continue;
        if (registration(i, cases[i].arguments))
        {
            printf("FAIL cannot register the class\n");
            failures++;
            continue;
        }
        start = GetTickCount();
        hr = CoGetClassObject(&id, CLSCTX_LOCAL_SERVER, NULL, &IID_IClassFactory, (void **)&found);
        time = GetTickCount() - start;
        good = SUCCEEDED(hr) == cases[i].works && time >= cases[i].least && time <= cases[i].most;
        printf("%s %s: %#lx after %lu ms\n", good ? "ok  " : "FAIL", cases[i].what, hr, time);
        if (!good) failures++;
        if (found) IClassFactory_Release(found);
        registration(i, NULL);
    }
    CoUninitialize();
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
