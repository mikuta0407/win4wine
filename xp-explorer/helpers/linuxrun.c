/* Linux commands in the shell's Run dialog: "firefox" starts the Linux program
 * when Windows has nothing of that name.
 *
 * An IShellExecuteHook: ShellExecuteEx asks it before it starts anything, with
 * the text as it was typed. XP's, Windows 7's and ReactOS's Run dialogs all come
 * through it (seen with a hook that wrote down its calls). S_FALSE leaves the
 * item to the shell, which then starts it or says that it was not found.
 *
 * Only a plain name is taken, without a drive, folder or protocol, and Windows
 * goes first: a file or folder in the current folder, a program in the search
 * path, or one under App Paths. The rest is asked of linux-launch.exe --run
 * (session/linux-launch.c), which session/linux-apps.c keeps in C:\xp\linux-apps
 * for every shell. Only in the shell's own process: what ShellExecute answers to
 * other programs does not change.
 *
 * w4w extras registers it for the XP shell and session/shell-verbs.c for the
 * others. Public Win32 APIs only. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wchar.h>

DEFINE_GUID(CLSID_LinuxRun, 0x3bd1f6a4, 0x52c7, 0x4e0b, 0x8d, 0x5e, 0x96, 0x1a, 0x7c, 0x40, 0xe2, 0xb8);
DEFINE_GUID(IID_ExecuteHookW, 0x000214fb, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);

#define LAUNCHER L"C:\\xp\\linux-apps\\linux-launch.exe"
/* linux-launch.exe --run: no Linux program has the name either */
#define NOT_FOUND 3
#define LAUNCH_WAIT 15000
#define NAME_SIZE 128

/* Whether this is the process of the taskbar. */
static BOOL in_shell(void)
{
    DWORD process = 0;
    HWND taskbar = FindWindowW(L"Shell_TrayWnd", NULL);
    return taskbar && GetWindowThreadProcessId(taskbar, &process) && process == GetCurrentProcessId();
}

static BOOL plain_name(const WCHAR *name)
{
    const WCHAR *p;
    for (p = name; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
              (p > name && wcschr(L"._+-", *p)))) return FALSE;
    return p > name;
}

static BOOL exists_in(const WCHAR *directory, const WCHAR *name)
{
    WCHAR path[MAX_PATH * 2];
    if (!directory || !*directory || wcslen(directory) + wcslen(name) + 2 > ARRAYSIZE(path)) return FALSE;
    wcscpy(path, directory);
    wcscat(path, L"\\");
    wcscat(path, name);
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL app_path(const WCHAR *name, const WCHAR *extension)
{
    static const HKEY roots[] = {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE};
    WCHAR path[NAME_SIZE + 80] = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\";
    HKEY key;
    int i;
    wcscat(path, name);
    wcscat(path, extension);
    for (i = 0; i < 2; i++)
        if (!RegOpenKeyExW(roots[i], path, 0, KEY_QUERY_VALUE, &key))
        {
            RegCloseKey(key);
            return TRUE;
        }
    return FALSE;
}

static BOOL windows_has(const WCHAR *name, const WCHAR *directory)
{
    static const WCHAR *const extensions[] = {L"", L".exe", L".com", L".bat", L".cmd", L".pif", L".lnk"};
    WCHAR found[MAX_PATH], full[NAME_SIZE + 8];
    int i;
    for (i = 0; i < (int)ARRAYSIZE(extensions); i++)
    {
        wcscpy(full, name);
        wcscat(full, extensions[i]);
        if (exists_in(directory, full) || SearchPathW(NULL, full, NULL, MAX_PATH, found, NULL)) return TRUE;
        if (i < 2 && app_path(name, extensions[i])) return TRUE;
    }
    return FALSE;
}

/* Start NAME with PARAMETERS on Linux; FALSE when there is no such program. */
static BOOL run(const WCHAR *name, const WCHAR *parameters)
{
    static const WCHAR option[] = L"\"" LAUNCHER L"\" --run ";
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    DWORD code = 0;
    size_t length = wcslen(option) + wcslen(name) + wcslen(parameters) + 2;
    WCHAR *line;
    BOOL started;

    if (length > 32000 || !(line = HeapAlloc(GetProcessHeap(), 0, length * sizeof(WCHAR)))) return FALSE;
    wcscpy(line, option);
    wcscat(line, name);
    if (*parameters)
    {
        wcscat(line, L" ");
        wcscat(line, parameters);
    }
    started = CreateProcessW(LAUNCHER, line, NULL, NULL, FALSE, 0, NULL, L"C:\\", &startup, &process);
    HeapFree(GetProcessHeap(), 0, line);
    if (!started) return FALSE;
    /* It also shows its own message when a program that is there does not start:
     * no longer than LAUNCH_WAIT, so that the shell goes on behind it. */
    WaitForSingleObject(process.hProcess, LAUNCH_WAIT);
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code != NOT_FOUND;
}

/* mingw-w64 has no IShellExecuteHookW for C. */
struct hook;
struct hook_vtbl
{
    HRESULT (WINAPI *QueryInterface)(struct hook *, REFIID, void **);
    ULONG (WINAPI *AddRef)(struct hook *);
    ULONG (WINAPI *Release)(struct hook *);
    HRESULT (WINAPI *Execute)(struct hook *, SHELLEXECUTEINFOW *);
};
struct hook { const struct hook_vtbl *lpVtbl; };

static HRESULT WINAPI hook_QueryInterface(struct hook *iface, REFIID riid, void **out)
{
    *out = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_ExecuteHookW) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

/* The hook and its factory are static and hold nothing. */
static ULONG WINAPI hook_AddRef(struct hook *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI hook_Release(struct hook *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI hook_Execute(struct hook *iface, SHELLEXECUTEINFOW *info)
{
    const WCHAR *file = info->lpFile, *parameters = info->lpParameters ? info->lpParameters : L"";
    WCHAR name[NAME_SIZE];
    size_t length;

    (void)iface;
    if (!file || (info->lpVerb && *info->lpVerb && lstrcmpiW(info->lpVerb, L"open"))) return S_FALSE;
    /* a class or an item of the namespace, not a name */
    if (info->fMask & (SEE_MASK_CLASSNAME | SEE_MASK_CLASSKEY)) return S_FALSE;
    if ((info->fMask & SEE_MASK_INVOKEIDLIST) != SEE_MASK_INVOKEIDLIST && (info->fMask & SEE_MASK_IDLIST) &&
        info->lpIDList) return S_FALSE;
    /* ReactOS gives the arguments with the name. */
    length = wcscspn(file, L" \t");
    if (!length || length >= NAME_SIZE) return S_FALSE;
    memcpy(name, file, length * sizeof(WCHAR));
    name[length] = 0;
    if (!plain_name(name) || !in_shell()) return S_FALSE;
    if (file[length])
    {
        if (exists_in(info->lpDirectory, file)) return S_FALSE;
        if (!*parameters) parameters = file + length + wcsspn(file + length, L" \t");
        else if (file[length + wcsspn(file + length, L" \t")]) return S_FALSE;
    }
    if (windows_has(name, info->lpDirectory) || !run(name, parameters)) return S_FALSE;
    info->hInstApp = (HINSTANCE)33;
    info->hProcess = NULL;
    return S_OK;
}

static const struct hook_vtbl hook_vtbl = {hook_QueryInterface, hook_AddRef, hook_Release, hook_Execute};
static struct hook hook = {&hook_vtbl};

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID riid, void **out)
{
    *out = IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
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
    (void)iface;
    *out = NULL;
    return outer ? CLASS_E_NOAGGREGATION : hook_QueryInterface(&hook, riid, out);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    (void)iface;
    (void)lock;
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = {factory_QueryInterface, factory_AddRef, factory_Release,
    factory_CreateInstance, factory_LockServer};
static IClassFactory factory = {&factory_vtbl};

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID *out)
{
    *out = NULL;
    if (!IsEqualCLSID(clsid, &CLSID_LinuxRun)) return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&factory, riid, out);
}

/* The hook is not counted, so it stays. */
STDAPI DllCanUnloadNow(void)
{
    return S_FALSE;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
