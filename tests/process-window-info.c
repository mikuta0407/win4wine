/* process-window-info: ProcessWindowInformation of this process, of one that it starts with a
 * title, and of others (Wine patch 0496).
 *   process-window-info-test */
#include <windows.h>
#include <winternl.h>
#include <shobjidl.h>
#include <stdio.h>
#include <string.h>
typedef LONG(NTAPI *Q)(HANDLE, int, void *, ULONG, ULONG *);
static Q q;
static void ask(const char *n, HANDLE h, ULONG size)
{
    BYTE b[1024];
    ULONG r = 0xdead;
    memset(b, 0xcc, sizeof(b));
    LONG s = q(h, 50, b, size, &r);
    printf("%s size %lu: %lx ret %lx", n, size, s, r);
    if (!s) {
        ULONG f = *(ULONG *)b;
        USHORT l = *(USHORT *)(b + 4);
        printf(" flags %lx len %u title \"%.*ls\" after %02x%02x%02x%02x", f, l, l / 2, (WCHAR *)(b + 6), b[6 + l],
               b[7 + l], b[8 + l], b[9 + l]);
    }
    printf("\n");
}
static void child(const char *n, const char *exe, DWORD flags, WCHAR *title, const char *arg)
{
    STARTUPINFOW si = {.cb = sizeof(si)};
    PROCESS_INFORMATION pi;
    WCHAR cmd[600];
    HANDLE e = CreateEventA(0, 1, 0, "w4w-pw"), d = CreateEventA(0, 1, 0, "w4w-pw-done");
    ResetEvent(e);
    ResetEvent(d);
    si.dwFlags = flags;
    si.lpTitle = title;
    swprintf(cmd, 600, L"\"%hs\" %hs", exe, arg);
    if (!CreateProcessW(0, cmd, 0, 0, 0, CREATE_NO_WINDOW, 0, 0, &si, &pi)) {
        printf("%s: no process %lu\n", n, GetLastError());
        return;
    }
    WaitForSingleObject(e, 8000);
    ask(n, pi.hProcess, 528);
    ask(n, pi.hProcess, 0);
    ask(n, pi.hProcess, 8);
    ask(n, pi.hProcess, 6 + (title ? wcslen(title) * 2 : 0));
    ask(n, pi.hProcess, 8 + (title ? wcslen(title) * 2 : 0));
    DWORD a[] = {PROCESS_QUERY_LIMITED_INFORMATION, PROCESS_QUERY_INFORMATION, SYNCHRONIZE, PROCESS_VM_READ};
    for (int i = 0; i < 4; i++) {
        HANDLE h = OpenProcess(a[i], 0, pi.dwProcessId);
        char t[60];
        sprintf(t, "%s access %lx", n, a[i]);
        ask(t, h, 528);
        CloseHandle(h);
    }
    SetEvent(d);
    WaitForSingleObject(pi.hProcess, 5000);
    ask("  ended", pi.hProcess, 528);
}
int main(int c, char **v)
{
    setvbuf(stdout, 0, _IONBF, 0);
    q = (Q)(void *)GetProcAddress(GetModuleHandleA("ntdll"), "NtQueryInformationProcess");
    if (c > 1 && v[1][0] == 'w') {
        HANDLE e = CreateEventA(0, 1, 0, "w4w-pw"), d = CreateEventA(0, 1, 0, "w4w-pw-done");
        if (v[1][1] == 's') {
            HRESULT hr = ((HRESULT(WINAPI *)(const WCHAR *))(void *)GetProcAddress(
                LoadLibraryA("shell32"), "SetCurrentProcessExplicitAppUserModelID"))(L"Set.By.Child");
            (void)hr;
        }
        SetEvent(e);
        WaitForSingleObject(d, 8000);
        return 0;
    }
    ask("self", GetCurrentProcess(), 528);
    char me[260], o[260];
    GetModuleFileNameA(0, me, 260);
    strcpy(o, me);
    char *p = strstr(o, "pw.exe");
    if (p) strcpy(p, "pw32.exe");
    const char *k[] = {me, o};
    for (int i = 0; i < 2; i++) {
        printf("-- %s\n", i ? "32-bit" : "64-bit");
        child("appid", k[i], 0x1000, L"Some.App.Id", "w");
        child("link", k[i], 0x801, L"C:\\x\\y.lnk", "w");
        child("none", k[i], 0, 0, "w");
        child("set", k[i], 0, L"title", "ws");
    }
    return 0;
}
