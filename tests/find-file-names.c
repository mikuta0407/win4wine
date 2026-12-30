/* Files are found by any spelling of their name, and reparse points still are,
 * with each folder read once (patch ntdll-read-a-folder-once-for-a-missing-name).
 *
 * find-file-names-test.exe [COUNT]: with COUNT, also times names that are not
 * there, and a listing, in a folder of COUNT files. */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <winioctl.h>

static int failures;
static WCHAR base[MAX_PATH];

static void check(const char *what, BOOL good)
{
    if (!good)
    {
        printf("FAIL %s (error %lu)\n", what, GetLastError());
        failures++;
    }
}

static const WCHAR *in(const WCHAR *name)
{
    static WCHAR path[4][MAX_PATH * 2];
    static int next;
    WCHAR *p = path[next++ % 4];

    swprintf(p, MAX_PATH * 2, L"%ls\\%ls", base, name);
    return p;
}

static void create(const WCHAR *name)
{
    DWORD written;
    HANDLE file = CreateFileW(in(name), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    check("create a file", file != INVALID_HANDLE_VALUE);
    WriteFile(file, name, lstrlenW(name) * sizeof(WCHAR), &written, NULL);
    CloseHandle(file);
}

/* the size of a file, which is that of its name as created; -1 without one */
static int size_of(const WCHAR *name)
{
    HANDLE file = CreateFileW(in(name), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    int size;

    if (file == INVALID_HANDLE_VALUE) return -1;
    size = GetFileSize(file, NULL) / sizeof(WCHAR);
    CloseHandle(file);
    return size;
}

struct mount_point
{
    DWORD tag;
    WORD length, reserved, target, target_length, print, print_length;
    WCHAR path[MAX_PATH * 2];
};

static BOOL junction(const WCHAR *name, const WCHAR *target)
{
    struct mount_point data;
    DWORD size;
    HANDLE dir;
    BOOL ret;

    if (!CreateDirectoryW(in(name), NULL)) return FALSE;
    dir = CreateFileW(in(name), GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (dir == INVALID_HANDLE_VALUE) return FALSE;
    memset(&data, 0, sizeof(data));
    data.tag = IO_REPARSE_TAG_MOUNT_POINT;
    swprintf(data.path, MAX_PATH, L"\\??\\%ls", target);
    data.target_length = lstrlenW(data.path) * sizeof(WCHAR);
    data.print = data.target_length + sizeof(WCHAR);
    data.length = 8 + data.print + sizeof(WCHAR);
    ret = DeviceIoControl(dir, FSCTL_SET_REPARSE_POINT, &data, 8 + data.length, NULL, 0, &size, NULL);
    CloseHandle(dir);
    return ret;
}

/* the attributes a listing has for a name, and its reparse tag */
static DWORD listed(const WCHAR *name, DWORD *tag)
{
    WIN32_FIND_DATAW data;
    DWORD ret = INVALID_FILE_ATTRIBUTES;
    HANDLE find = FindFirstFileW(in(L"*"), &data);

    if (find == INVALID_HANDLE_VALUE) return ret;
    do
        if (!lstrcmpiW(data.cFileName, name))
        {
            ret = data.dwFileAttributes;
            *tag = data.dwReserved0;
        }
    while (FindNextFileW(find, &data));
    FindClose(find);
    return ret;
}

static void time_names(int count)
{
    LARGE_INTEGER frequency, start, end;
    WIN32_FIND_DATAW data;
    WCHAR name[64];
    HANDLE find;
    int i, found = 0;

    for (i = 0; i < count; i++)
    {
        swprintf(name, 64, L"A longer name %d.txt", i);
        create(name);
    }
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (i = 0; i < 200; i++)
    {
        swprintf(name, 64, L"none%d.dll", i);
        if (GetFileAttributesW(in(name)) != INVALID_FILE_ATTRIBUTES) found++;
    }
    QueryPerformanceCounter(&end);
    check("names that are not there are not found", !found);
    printf("a name that is not there: %.3f ms\n", (end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart / 200);
    QueryPerformanceCounter(&start);
    for (i = 0; i < 5; i++)
        if ((find = FindFirstFileW(in(L"*"), &data)) != INVALID_HANDLE_VALUE)
        {
            while (FindNextFileW(find, &data)) found++;
            FindClose(find);
        }
    QueryPerformanceCounter(&end);
    check("a listing has every file", found >= 5 * count);
    printf("a listing of %d files: %.2f ms\n", count, (end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart / 5);
}

static void clean(void)
{
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW(in(L"*"), &data);

    if (find == INVALID_HANDLE_VALUE) return;
    do
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(in(data.cFileName));
        else if (lstrcmpW(data.cFileName, L".") && lstrcmpW(data.cFileName, L".."))
        {
            WCHAR inner[MAX_PATH];

            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            {
                swprintf(inner, MAX_PATH, L"%ls\\inside.txt", data.cFileName);
                DeleteFileW(in(inner));
            }
            RemoveDirectoryW(in(data.cFileName));
        }
    while (FindNextFileW(find, &data));
    FindClose(find);
    RemoveDirectoryW(base);
}

int main(int argc, char **argv)
{
    WCHAR shorter[MAX_PATH], *last;
    DWORD tag = 0, attributes;

    GetTempPathW(MAX_PATH, base);
    swprintf(base + lstrlenW(base), 64, L"find-file-names-%lu", GetCurrentProcessId());
    check("create the folder", CreateDirectoryW(base, NULL));

    create(L"Mixed.Dll");
    create(L"a much longer Name.text");
    create(L"abcd~xyz.txt");
    check("the name as it is", size_of(L"Mixed.Dll") == 9);
    check("in another case", size_of(L"mIXED.dLL") == 9);
    check("a long name in another case", size_of(L"A MUCH LONGER NAME.TEXT") == 23);
    check("a name with a tilde in another case", size_of(L"ABCD~XYZ.TXT") == 12);
    check("a name that is not there", size_of(L"mixed.dl") == -1 && GetLastError() == ERROR_FILE_NOT_FOUND);
    check("a longer one", size_of(L"mixed.dlll") == -1 && GetLastError() == ERROR_FILE_NOT_FOUND);
    check("a folder that is not there", size_of(L"none\\file") == -1 && GetLastError() == ERROR_PATH_NOT_FOUND);

    check("the short name", GetShortPathNameW(in(L"a much longer Name.text"), shorter, MAX_PATH));
    if ((last = wcsrchr(shorter, '\\')) && wcschr(last, '~'))
    {
        check("is found", size_of(last + 1) == 23);
        CharLowerW(last);
        check("in small letters", size_of(last + 1) == 23);
        last[lstrlenW(last) - 5] ^= 1;
        check("and no other", size_of(last + 1) == -1);
    }

    check("create a target", CreateDirectoryW(in(L"Target"), NULL));
    create(L"Target\\inside.txt");
    if (junction(L"Junction", in(L"Target")))
    {
        check("a file through a junction", size_of(L"Junction\\inside.txt") == 17);
        check("in another case", size_of(L"JUNCTION\\INSIDE.TXT") == 17);
        check("a missing file through it", size_of(L"junction\\none.txt") == -1);
        attributes = GetFileAttributesW(in(L"junction"));
        check("its attributes", attributes != INVALID_FILE_ATTRIBUTES &&
              attributes & FILE_ATTRIBUTE_REPARSE_POINT && attributes & FILE_ATTRIBUTE_DIRECTORY);
        attributes = listed(L"Junction", &tag);
        check("the listing knows it", attributes != INVALID_FILE_ATTRIBUTES &&
              attributes & FILE_ATTRIBUTE_REPARSE_POINT && tag == IO_REPARSE_TAG_MOUNT_POINT);
        check("remove it", RemoveDirectoryW(in(L"JUNCTION")));
        check("it is gone", GetFileAttributesW(in(L"Junction")) == INVALID_FILE_ATTRIBUTES);
        check("the target is not", size_of(L"target\\inside.txt") == 17);
    }
    else printf("no junctions here (error %lu)\n", GetLastError());
    attributes = listed(L"target", &tag);
    check("a plain folder is none", attributes == FILE_ATTRIBUTE_DIRECTORY);

    create(L"new.txt");
    check("a new file", size_of(L"NEW.TXT") == 7);
    check("rename it", MoveFileW(in(L"NEW.txt"), in(L"Other.txt")));
    check("the old name", size_of(L"new.txt") == -1);
    check("the new name", size_of(L"OTHER.TXT") == lstrlenW(L"new.txt"));

    if (argc > 1) time_names(atoi(argv[1]));
    clean();
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
