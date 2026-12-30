/* expand-manifests.exe MSDELTA.dll WCP.dll FOLDER
 *
 * Windows 8.1 keeps the manifests of its components (WinSxS\Manifests)
 * compressed: "DCM\1", then a delta (PA30) against a base manifest that is a
 * resource of wcp.dll, the servicing stack's library. This expands the
 * *.manifest files below FOLDER in place, with the user's own msdelta.dll.
 * `w4w extract-win81` runs it in Wine. */
#include <windows.h>
#include <stdio.h>

typedef struct { const void *start; SIZE_T size; BOOL editable; } INPUT_DATA;
typedef struct { void *start; SIZE_T size; } OUTPUT_DATA;
typedef BOOL (WINAPI *APPLY)(INT64 flags, INPUT_DATA source, INPUT_DATA delta, OUTPUT_DATA *target);
typedef BOOL (WINAPI *FREE)(void *memory);

static APPLY apply;
static FREE release;
static INPUT_DATA base;
static int expanded, failed;

static BYTE *read_file(const WCHAR *path, DWORD *size)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BYTE *data = NULL;
    DWORD got = 0;

    if (file == INVALID_HANDLE_VALUE) return NULL;
    *size = GetFileSize(file, NULL);
    if (*size != INVALID_FILE_SIZE && (data = malloc(*size + 1)) &&
        (!ReadFile(file, data, *size, &got, NULL) || got != *size))
    {
        free(data);
        data = NULL;
    }
    CloseHandle(file);
    return data;
}

static BOOL write_file(const WCHAR *path, const void *data, DWORD size)
{
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD put = 0;
    BOOL ok;

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ok = WriteFile(file, data, size, &put, NULL) && put == size;
    return CloseHandle(file) && ok;
}

static void expand(const WCHAR *path)
{
    OUTPUT_DATA target = { NULL, 0 };
    INPUT_DATA delta = { NULL, 0, FALSE };
    DWORD size;
    BYTE *data = read_file(path, &size);

    if (data && (size < 4 || memcmp(data, "DCM\1", 4)))
    {
        free(data);
        return;     /* not compressed */
    }
    if (data)
    {
        delta.start = data + 4;
        delta.size = size - 4;
    }
    if (!data || !apply(0, base, delta, &target) || !write_file(path, target.start, target.size))
    {
        fwprintf(stderr, L"%ls: error %lu\n", path, GetLastError());
        failed++;
    }
    else expanded++;
    if (target.start) release(target.start);
    free(data);
}

static void walk(const WCHAR *folder)
{
    WCHAR *path = malloc(32768 * sizeof(WCHAR));
    WIN32_FIND_DATAW found;
    HANDLE find;
    size_t length;

    swprintf(path, 32768, L"%ls\\*", folder);
    if ((find = FindFirstFileW(path, &found)) != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(found.cFileName, L".") || !wcscmp(found.cFileName, L"..")) continue;
            swprintf(path, 32768, L"%ls\\%ls", folder, found.cFileName);
            length = wcslen(path);
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walk(path);
            else if (length > 9 && !_wcsicmp(path + length - 9, L".manifest")) expand(path);
        }
        while (FindNextFileW(find, &found));
        FindClose(find);
    }
    free(path);
}

int wmain(int argc, WCHAR **argv)
{
    HMODULE msdelta, wcp;
    HRSRC resource;

    if (argc != 4)
    {
        fwprintf(stderr, L"usage: expand-manifests MSDELTA.dll WCP.dll FOLDER\n");
        return 2;
    }
    msdelta = LoadLibraryW(argv[1]);
    apply = msdelta ? (APPLY)(void *)GetProcAddress(msdelta, "ApplyDeltaB") : NULL;
    release = msdelta ? (FREE)(void *)GetProcAddress(msdelta, "DeltaFree") : NULL;
    wcp = LoadLibraryExW(argv[2], NULL, LOAD_LIBRARY_AS_DATAFILE);
    resource = wcp ? FindResourceW(wcp, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(0x266)) : NULL;
    if (!apply || !release || !resource)
    {
        fwprintf(stderr, L"%ls\n", !apply || !release ? L"msdelta.dll did not load" : L"no base manifest in wcp.dll");
        return 1;
    }
    base.start = LockResource(LoadResource(wcp, resource));
    base.size = SizeofResource(wcp, resource);
    walk(argv[3]);
    wprintf(L"%d manifests expanded\n", expanded);
    return failed ? 1 : 0;
}
