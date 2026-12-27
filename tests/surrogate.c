/* A class that runs in a DLL surrogate: does CoCreateInstance still start one?
 * (Wine patch combase-surrogate-needs-appid changes how combase looks the class's AppID up.)
 *
 * FOR THE BENCH ONLY: for the time of one call it writes to HKEY_CLASSES_ROOT. It
 * gives the shell link class an AppID of its own with an empty DllSurrogate,
 * asks for the class as a local server, and puts the registry back as it was.
 *
 *   surrogate-test.exe     prints the HRESULT and whether a new dllhost.exe ran
 *                          exit code 0 when the registry was set up and put back
 *
 * Build it 32-bit and 64-bit (tests/build.sh). Compare what it prints between
 * two builds of Wine. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <wchar.h>

/* CLSID_ShellLink */
DEFINE_GUID(link_class, 0x00021401, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46);
#define CLASS_KEY L"CLSID\\{00021401-0000-0000-C000-000000000046}"
#define APPID L"{9E2B7C41-5D0A-4F63-B8A2-1C4E7F90D356}"
#define APPID_KEY L"AppID\\" APPID

static DWORD earlier[64], seen[64];
static unsigned int earlier_count, seen_count;
static volatile LONG done;

static BOOL among(const DWORD *list, unsigned int count, DWORD id)
{
    while (count) if (list[--count] == id) return TRUE;
    return FALSE;
}

static void dllhosts(DWORD *list, unsigned int *count, BOOL new_only)
{
    PROCESSENTRY32W entry;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    BOOL more;

    if (snapshot == INVALID_HANDLE_VALUE) return;
    entry.dwSize = sizeof(entry);
    for (more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
    {
        if (_wcsicmp(entry.szExeFile, L"dllhost.exe")) continue;
        if (new_only && among(earlier, earlier_count, entry.th32ProcessID)) continue;
        if (!among(list, *count, entry.th32ProcessID) && *count < 64) list[(*count)++] = entry.th32ProcessID;
    }
    CloseHandle(snapshot);
}

/* A surrogate that fails may be gone again before the call returns. */
static DWORD WINAPI watch(void *unused)
{
    (void)unused;
    while (!done)
    {
        dllhosts(seen, &seen_count, TRUE);
        Sleep(10);
    }
    return 0;
}

int main(void)
{
    WCHAR old[256];
    DWORD old_size = sizeof(old), old_type = 0, disposition = 0;
    HKEY class_key, appid_key;
    IUnknown *object = NULL;
    HANDLE thread;
    HRESULT hr;
    LONG res, had;
    int result = 1;

    if ((res = RegOpenKeyExW(HKEY_CLASSES_ROOT, CLASS_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &class_key)))
    {
        printf("cannot open the class's key: %ld\n", res);
        return 1;
    }
    had = RegQueryValueExW(class_key, L"AppID", NULL, &old_type, (BYTE *)old, &old_size);
    if (had && had != ERROR_FILE_NOT_FOUND)
    {
        printf("cannot read the class's AppID: %ld\n", had);
        return 1;
    }
    if ((res = RegCreateKeyExW(HKEY_CLASSES_ROOT, APPID_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL,
                               &appid_key, &disposition)))
    {
        printf("cannot make the AppID key: %ld\n", res);
        return 1;
    }
    if (disposition != REG_CREATED_NEW_KEY)
    {
        printf("the AppID key is there already: remove HKCR\\%ls by hand\n", APPID_KEY);
        return 1;
    }

    if (!(res = RegSetValueExW(appid_key, L"DllSurrogate", 0, REG_SZ, (const BYTE *)L"", sizeof(WCHAR))) &&
        !(res = RegSetValueExW(class_key, L"AppID", 0, REG_SZ, (const BYTE *)APPID, sizeof(APPID))))
    {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        dllhosts(earlier, &earlier_count, FALSE);
        thread = CreateThread(NULL, 0, watch, NULL, 0, NULL);
        hr = CoCreateInstance(&link_class, NULL, CLSCTX_LOCAL_SERVER, &IID_IUnknown, (void **)&object);
        dllhosts(seen, &seen_count, TRUE);
        done = 1;
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
        printf("%u-bit: CoCreateInstance 0x%08lx, new dllhost.exe: %s\n",
               (unsigned int)(8 * sizeof(void *)), (unsigned long)hr, seen_count ? "yes" : "no");
        if (object) IUnknown_Release(object);
        CoUninitialize();
        result = 0;
    }
    else printf("cannot set up the class: %ld\n", res);

    if (had) res = RegDeleteValueW(class_key, L"AppID");
    else res = RegSetValueExW(class_key, L"AppID", 0, old_type, (const BYTE *)old, old_size);
    if (res && res != ERROR_FILE_NOT_FOUND)
    {
        printf("the class's AppID was NOT put back: %ld\n", res);
        result = 1;
    }
    RegCloseKey(class_key);
    RegCloseKey(appid_key);
    if ((res = RegDeleteKeyW(HKEY_CLASSES_ROOT, APPID_KEY)))
    {
        printf("the AppID key was NOT removed: %ld\n", res);
        result = 1;
    }
    return result;
}
