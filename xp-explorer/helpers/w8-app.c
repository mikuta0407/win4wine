/* w8-app.exe FAMILY!APP [ARGUMENTS]: starts an app that comes with Windows 8 (w8apps.c), for shortcuts */
#include <windows.h>
#include <stdio.h>

int wmain(int argc, WCHAR **argv)
{
    HRESULT (WINAPI *start)(const WCHAR *, const WCHAR *, DWORD *);
    WCHAR path[MAX_PATH], *name;
    HMODULE library;
    DWORD pid = 0;
    HRESULT hr;

    if (argc < 2 || !GetModuleFileNameW(NULL, path, MAX_PATH) || !(name = wcsrchr(path, '\\'))) return 2;
    lstrcpynW(name + 1, L"w8apps.dll", (int)(path + MAX_PATH - name - 1));
    if (!(library = LoadLibraryW(path)) || !(start = (void *)GetProcAddress(library, "AppStart"))) return 3;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if ((hr = start(argv[1], argc > 2 ? argv[2] : NULL, &pid)) == S_OK) return 0;
    fprintf(stderr, "w8-app: %ls: %s %08lx\n", argv[1], hr == S_FALSE ? "no such app" : "not started:", (unsigned long)hr);
    return 1;
}
