/* A process whose threads each have a COM apartment of their own, one after
 * another and at once, must stay reachable from other processes: XP's Explorer
 * has such a thread for every folder window. Prints FAIL lines and a count.
 * Usage: many-apartments */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>

#define THREADS 150
#define AT_ONCE 12
#define CALLS   50

/* the object: CreateInstance fails with RIGHT_THREAD in the thread it was made in */
#define RIGHT_THREAD ((HRESULT)0x80040777)

struct object { IClassFactory iface; LONG ref; DWORD tid; };

static HRESULT WINAPI object_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IClassFactory)) { *out = NULL; return E_NOINTERFACE; }
    *out = iface;
    IClassFactory_AddRef(iface);
    return S_OK;
}
static ULONG WINAPI object_AddRef(IClassFactory *iface) { return InterlockedIncrement(&((struct object *)iface)->ref); }
static ULONG WINAPI object_Release(IClassFactory *iface) { return InterlockedDecrement(&((struct object *)iface)->ref); }
static HRESULT WINAPI object_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    (void)outer; (void)iid;
    *out = NULL;
    return ((struct object *)iface)->tid == GetCurrentThreadId() ? RIGHT_THREAD : E_UNEXPECTED;
}
static HRESULT WINAPI object_LockServer(IClassFactory *iface, BOOL lock)
{
    (void)iface; (void)lock;
    return E_NOTIMPL;
}
static IClassFactoryVtbl object_vtbl = { object_QueryInterface, object_AddRef, object_Release, object_CreateInstance, object_LockServer };

/* shared with the other process: one place for each thread that is there at once */
struct place { HANDLE dummy; DWORD size; BYTE data[1024]; LONG result; };
static struct place *places;
static HANDLE ready[AT_ONCE], called[AT_ONCE];

static void open_shared(void)
{
    HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, AT_ONCE * sizeof(*places), "w4w-many-apartments");
    char name[64];
    int i;

    places = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    for (i = 0; i < AT_ONCE; i++)
    {
        sprintf(name, "w4w-many-ready%d", i); ready[i] = CreateEventA(NULL, FALSE, FALSE, name);
        sprintf(name, "w4w-many-called%d", i); called[i] = CreateEventA(NULL, FALSE, FALSE, name);
    }
}

static DWORD WINAPI server(void *arg)
{
    struct place *place = &places[(DWORD_PTR)arg];
    struct object object = { { &object_vtbl }, 1, GetCurrentThreadId() };
    DWORD end = GetTickCount() + 20000, wait = WAIT_TIMEOUT;
    IStream *stream;
    HGLOBAL global;
    MSG msg;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CreateStreamOnHGlobal(NULL, TRUE, &stream);
    place->result = CoMarshalInterface(stream, &IID_IClassFactory, (IUnknown *)&object.iface, MSHCTX_LOCAL, NULL, MSHLFLAGS_NORMAL);
    GetHGlobalFromStream(stream, &global);
    place->size = min(GlobalSize(global), sizeof(place->data));
    memcpy(place->data, GlobalLock(global), place->size);
    GlobalUnlock(global);
    SetEvent(ready[(DWORD_PTR)arg]);
    while ((LONG)(end - GetTickCount()) > 0)
    {
        wait = MsgWaitForMultipleObjects(1, &called[(DWORD_PTR)arg], FALSE, 1000, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0) break;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
    }
    IStream_Release(stream);
    CoDisconnectObject((IUnknown *)&object.iface, 0);
    CoUninitialize();
    return wait != WAIT_OBJECT_0 || place->result;
}

static DWORD WINAPI client(void *arg)
{
    struct place *place = &places[(DWORD_PTR)arg];
    IClassFactory *factory;
    IStream *stream;
    LARGE_INTEGER zero = {{0}};
    HRESULT hr;
    int i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;)
    {
        WaitForSingleObject(ready[(DWORD_PTR)arg], INFINITE);
        CreateStreamOnHGlobal(NULL, TRUE, &stream);
        IStream_Write(stream, place->data, place->size, NULL);
        IStream_Seek(stream, zero, STREAM_SEEK_SET, NULL);
        hr = CoUnmarshalInterface(stream, &IID_IClassFactory, (void **)&factory);
        if (!hr)
        {
            IUnknown *none;

            for (i = 0; i < CALLS && !hr; i++)
            {
                hr = IClassFactory_CreateInstance(factory, NULL, &IID_IUnknown, (void **)&none);
                if (hr == RIGHT_THREAD) hr = S_OK;
                else if (!hr) hr = E_FAIL;
            }
            IClassFactory_Release(factory);
        }
        IStream_Release(stream);
        place->result = hr;
        SetEvent(called[(DWORD_PTR)arg]);
    }
    return 0;
}

int main(int argc, char **argv)
{
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi;
    HANDLE threads[AT_ONCE];
    char line[MAX_PATH + 16];
    DWORD i, j, code, failures = 0, start;

    (void)argv;
    open_shared();
    if (argc > 1)
    {
        for (i = 0; i < AT_ONCE; i++) threads[i] = CreateThread(NULL, 0, client, (void *)(DWORD_PTR)i, 0, NULL);
        WaitForMultipleObjects(AT_ONCE, threads, TRUE, INFINITE);
        return 0;
    }
    si.cb = sizeof(si);
    line[0] = '"';
    GetModuleFileNameA(NULL, line + 1, MAX_PATH);
    strcat(line, "\" client");
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("FAIL no client\n"); return 1; }

    start = GetTickCount();
    for (i = 0; i < THREADS; i++)
    {
        threads[0] = CreateThread(NULL, 0, server, NULL, 0, NULL);
        WaitForSingleObject(threads[0], INFINITE);
        GetExitCodeThread(threads[0], &code);
        CloseHandle(threads[0]);
        if (code) { printf("FAIL thread %lu of %d in turn: %08lx\n", i + 1, THREADS, places[0].result); failures++; break; }
    }
    printf("in turn: %lu ms\n", GetTickCount() - start);
    start = GetTickCount();
    for (j = 0; j < 10 && !failures; j++)
    {
        for (i = 0; i < AT_ONCE; i++) threads[i] = CreateThread(NULL, 0, server, (void *)(DWORD_PTR)i, 0, NULL);
        for (i = 0; i < AT_ONCE; i++)
        {
            WaitForSingleObject(threads[i], INFINITE);
            GetExitCodeThread(threads[i], &code);
            CloseHandle(threads[i]);
            if (code) { printf("FAIL thread %lu at once: %08lx\n", i, places[i].result); failures++; }
        }
    }
    printf("at once: %lu ms\n", GetTickCount() - start);
    TerminateProcess(pi.hProcess, 0);
    printf("%lu failures\n", failures);
    return failures != 0;
}
