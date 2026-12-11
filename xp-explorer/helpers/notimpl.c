/* Stand-ins for the XP programs the prefix does not have.
 *
 * One source, built under two names by bridge-wm/build.sh and installed into
 * the 32-bit system directory (prefix/extras.py) only where XP's own file is
 * missing:
 *   hnetwiz.dll   "Set up a home or small office network" (HomeNetWizardRunDll)
 *   wzcdlg.dll    "Set up a wireless network ..." (FlashConfigCreateNetwork)
 * (the same source also knows powercfg.cpl and ncpa.cpl, which the prefix gets
 * from XP), and, in both of them, the in-process servers of the drop targets that "E-mail
 * this file" and "Print pictures" ask for (see below).
 * What it does depends on the file's own name (see "programs"): it says "Not
 * implemented yet." in an information box (in Japanese where the user's UI
 * language is), or, where a Linux program does the
 * job, starts that through /usr/bin/env, as iexplore.exe does, and says it only
 * when the program is not installed. As a control panel item it takes its
 * icon from the XP files in C:\xp\tray, when there. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cpl.h>
#include <shellapi.h>
#include <objbase.h>
#include <oleidl.h>
#include <stdio.h>
#include <wchar.h>

static HINSTANCE module;

static const struct
{
    const WCHAR *file;      /* this file's name without its extension */
    const WCHAR *title;     /* the entry's name */
    const WCHAR *title_ja;  /* the same in Japanese */
    const WCHAR *info;      /* the control panel item's description */
    const WCHAR *program;   /* the Linux program that does it, or NULL */
    const WCHAR *icons;     /* XP's file with the icon (icon 0), or NULL */
} programs[] = {
    {L"hnetwiz", L"Network Setup", L"ネットワーク セットアップ", L"", NULL, NULL},
    {L"wzcdlg", L"Wireless Network Setup", L"ワイヤレス ネットワークのセットアップ", L"", NULL, NULL},
    {L"powercfg", L"Power Options", L"電源オプション", L"Configure energy-saving settings for your computer.", NULL,
     L"C:\\xp\\tray\\powercfg.cpl"},
    {L"ncpa", L"Network Connections", L"ネットワーク接続", L"Connect to other computers, networks and the Internet.",
     L"nm-connection-editor", L"C:\\xp\\tray\\netshell.dll"},
};

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

/* EN, or JA where the user's UI language is Japanese. */
static const WCHAR *text(const WCHAR *en, const WCHAR *ja)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ? ja : en;
}

#define NOT_IMPLEMENTED text(L"Not implemented yet.", L"この機能はまだ実装されていません。")

static int which(void)
{
    WCHAR path[MAX_PATH], *name, *dot;
    GetModuleFileNameW(module, path, MAX_PATH);
    name = wcsrchr(path, '\\');
    name = name ? name + 1 : path;
    if ((dot = wcsrchr(name, '.'))) *dot = 0;
    for (int i = 0; i < (int)ARRAYSIZE(programs); i++)
        if (!_wcsicmp(name, programs[i].file)) return i;
    return 0;
}

/* Run "/usr/bin/env -u WINEDEBUG -u WINEDLLOVERRIDES /bin/sh -c SCRIPT"; wait for it if WAIT. */
static BOOL sh(const WCHAR *script, BOOL wait, DWORD *code)
{
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    WCHAR line[512];
    swprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG -u WINEDLLOVERRIDES /bin/sh -c \"%ls\"", script);
    if (!CreateProcessW(L"Z:\\usr\\bin\\env", line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &startup, &process))
        return FALSE;
    CloseHandle(process.hThread);
    if (wait)
    {
        WaitForSingleObject(process.hProcess, 10000);
        if (code && !GetExitCodeProcess(process.hProcess, code)) *code = 1;
    }
    CloseHandle(process.hProcess);
    return TRUE;
}

static void run(HWND owner)
{
    int i = which();
    WCHAR script[256];
    DWORD code = 1;
    if (programs[i].program)
    {
        swprintf(script, ARRAYSIZE(script), L"command -v %ls >/dev/null", programs[i].program);
        if (sh(script, TRUE, &code) && !code)
        {
            swprintf(script, ARRAYSIZE(script), L"exec %ls", programs[i].program);
            if (sh(script, FALSE, NULL)) return;
        }
    }
    MessageBoxW(owner, NOT_IMPLEMENTED, text(programs[i].title, programs[i].title_ja), MB_OK | MB_ICONINFORMATION);
}

/* rundll32's entry points: void CALLBACK Entry(HWND, HINSTANCE, LPSTR, int) */
void CALLBACK HomeNetWizardRunDll(HWND owner, HINSTANCE instance, LPSTR line, int show)
{
    (void)instance; (void)line; (void)show;
    run(owner);
}

void CALLBACK FlashConfigCreateNetwork(HWND owner, HINSTANCE instance, LPSTR line, int show)
{
    (void)instance; (void)line; (void)show;
    run(owner);
}

LONG APIENTRY CPlApplet(HWND owner, UINT message, LPARAM param1, LPARAM param2)
{
    int i = which();
    (void)param1;
    switch (message)
    {
    case CPL_INIT:
        return TRUE;
    case CPL_GETCOUNT:
        return 1;
    case CPL_INQUIRE:
    {
        CPLINFO *info = (CPLINFO *)param2;
        info->idIcon = CPL_DYNAMIC_RES;
        info->idName = CPL_DYNAMIC_RES;
        info->idInfo = CPL_DYNAMIC_RES;
        info->lData = 0;
        return TRUE;
    }
    case CPL_NEWINQUIRE:
    {
        NEWCPLINFOW *info = (NEWCPLINFOW *)param2;
        memset(info, 0, sizeof(*info));
        info->dwSize = sizeof(*info);
        if (programs[i].icons) info->hIcon = ExtractIconW(module, programs[i].icons, 0);
        wcsncpy(info->szName, programs[i].title, ARRAYSIZE(info->szName) - 1);
        wcsncpy(info->szInfo, programs[i].info, ARRAYSIZE(info->szInfo) - 1);
        return TRUE;
    }
    case CPL_DBLCLK:
        run(owner);
        return TRUE;
    }
    return 0;
}

/* The Network Connections folder, {7007ACC7-3202-11D1-AAD2-00805FC1270E}, which
 * "View network connections" in My Network Places browses to: XP's netshell.dll
 * serves it and is not here, so the class had no server and the task did
 * nothing. This server makes no folder: asked to create one it runs the same
 * as the control panel item (the connection editor) and fails, as before, so
 * the folder window does not open. Once per second at most: Explorer asks
 * again when it retries. */
static const GUID CLSID_NetworkConnections =
    {0x7007ACC7, 0x3202, 0x11D1, {0xAA, 0xD2, 0x00, 0x80, 0x5F, 0xC1, 0x27, 0x0E}};

/* Drop targets that the folder tasks create (asking for IDropTarget) and drop the
 * selected files on, which here answer the drop with "Not implemented yet.":
 * the Mail Recipient, {9E56BE60-C50F-11CF-9A2C-00A0C90A90CE}, of "E-mail this
 * file" (XP's is sendmail.dll, not registered), and the Photo Printing Wizard,
 * {60FD46DE-F830-4894-A628-6FA81BC0190D}, of "Print pictures" when XP's
 * photowiz.dll was not extracted (prefix/extras.py registers it over this). */
static const GUID CLSID_MailRecipient =
    {0x9E56BE60, 0xC50F, 0x11CF, {0x9A, 0x2C, 0x00, 0xA0, 0xC9, 0x0A, 0x90, 0xCE}};
static const GUID CLSID_PhotoPrinting =
    {0x60FD46DE, 0xF830, 0x4894, {0xA6, 0x28, 0x6F, 0xA8, 0x1B, 0xC0, 0x19, 0x0D}};

struct target
{
    IDropTarget iface;
    const WCHAR *title;
    const WCHAR *title_ja;
};

static HRESULT WINAPI target_query(IDropTarget *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDropTarget))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI target_ref(IDropTarget *iface)
{
    (void)iface;
    return 2;
}

static HRESULT WINAPI target_enter(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL point, DWORD *effect)
{
    (void)iface; (void)data; (void)keys; (void)point;
    *effect = DROPEFFECT_COPY;
    return S_OK;
}

static HRESULT WINAPI target_over(IDropTarget *iface, DWORD keys, POINTL point, DWORD *effect)
{
    (void)iface; (void)keys; (void)point;
    *effect = DROPEFFECT_COPY;
    return S_OK;
}

static HRESULT WINAPI target_leave(IDropTarget *iface)
{
    (void)iface;
    return S_OK;
}

static HRESULT WINAPI target_drop(IDropTarget *iface, IDataObject *data, DWORD keys, POINTL point, DWORD *effect)
{
    (void)data; (void)keys; (void)point;
    struct target *target = CONTAINING_RECORD(iface, struct target, iface);
    MessageBoxW(NULL, NOT_IMPLEMENTED, text(target->title, target->title_ja), MB_OK | MB_ICONINFORMATION);
    *effect = DROPEFFECT_NONE;
    return S_OK;
}

static IDropTargetVtbl target_vtbl = {target_query, target_ref, target_ref, target_enter, target_over,
                                      target_leave, target_drop};
static struct target mail_target = {{&target_vtbl}, L"E-mail this file", L"このファイルを電子メールで送信する"};
static struct target print_target = {{&target_vtbl}, L"Print Pictures", L"写真の印刷"};

static HRESULT WINAPI factory_query(IClassFactory *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI factory_ref(IClassFactory *iface)
{
    (void)iface;
    return 2;
}

static HRESULT WINAPI mail_create(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    (void)iface;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return target_query(&mail_target.iface, riid, out);
}

static HRESULT WINAPI print_create(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    (void)iface;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return target_query(&print_target.iface, riid, out);
}

static HRESULT WINAPI factory_create(IClassFactory *iface, IUnknown *outer, REFIID riid, void **out)
{
    static DWORD last;
    DWORD now = GetTickCount();
    (void)iface; (void)riid;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (!last || now - last > 1000) run(NULL);
    last = now ? now : 1;
    return E_FAIL;
}

static HRESULT WINAPI factory_lock(IClassFactory *iface, BOOL lock)
{
    (void)iface; (void)lock;
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = {factory_query, factory_ref, factory_ref, factory_create, factory_lock};
static IClassFactory factory = {&factory_vtbl};
static IClassFactoryVtbl mail_vtbl = {factory_query, factory_ref, factory_ref, mail_create, factory_lock};
static IClassFactory mail_factory = {&mail_vtbl};
static IClassFactoryVtbl print_vtbl = {factory_query, factory_ref, factory_ref, print_create, factory_lock};
static IClassFactory print_factory = {&print_vtbl};

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void **out)
{
    *out = NULL;
    if (IsEqualCLSID(clsid, &CLSID_NetworkConnections)) return factory_query(&factory, riid, out);
    if (IsEqualCLSID(clsid, &CLSID_MailRecipient)) return factory_query(&mail_factory, riid, out);
    if (IsEqualCLSID(clsid, &CLSID_PhotoPrinting)) return factory_query(&print_factory, riid, out);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}
