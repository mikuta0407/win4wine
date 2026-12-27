/* ReplaceFileW: the attributes and the times of the file that stays (Wine patch
 * kernelbase-replacefile-keep-attributes).
 *
 * Windows 7 SP1: the attributes and the creation time of the file that was
 * there, whatever the new one has; the contents and their time are the new one's.
 *
 * x86_64-w64-mingw32-gcc -O1 -o replace-attributes.exe replace-attributes.c -static
 */
#include <windows.h>
#include <stdio.h>

static WCHAR dir[MAX_PATH], a[MAX_PATH], b[MAX_PATH], k[MAX_PATH];
static void make(const WCHAR *path, DWORD attr, int day)
{
    SYSTEMTIME st = { 2001, 2, 0, day, 3, 4, 5, 0 };
    FILETIME ft;
    DWORD n;
    HANDLE h;
    SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(path);
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, attr, NULL);
    WriteFile(h, "x", 1, &n, NULL);
    SystemTimeToFileTime(&st, &ft);
    SetFileTime(h, &ft, &ft, &ft);
    CloseHandle(h);
}
static void show(const char *name, const WCHAR *path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    SYSTEMTIME c, w;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &d)) { printf(" %s: none", name); return; }
    FileTimeToSystemTime(&d.ftCreationTime, &c);
    FileTimeToSystemTime(&d.ftLastWriteTime, &w);
    printf(" %s: %05lx created day %d written day %d", name, d.dwFileAttributes, c.wDay, w.wDay);
}
int main(int argc, char **argv)
{
    static const DWORD t[][2] = { {0x80,0x80}, {0x80,0x2}, {0x80,0x102}, {0x80,0x4}, {0x80,0x1}, {0x2,0x80}, {0x4,0x80},
                                  {0x6,0x100}, {0x1,0x80}, {0x2000,0x80}, {0x80,0x2002}, {0x100,0x80} };
    int i, backup;
    if (argc > 1) freopen(argv[1], "w", stdout);
    GetTempPathW(MAX_PATH, dir);
    swprintf(a, MAX_PATH, L"%lsra.dat", dir); swprintf(b, MAX_PATH, L"%lsrb.dat", dir); swprintf(k, MAX_PATH, L"%lsrk.dat", dir);
    for (backup = 0; backup < 2; backup++)
        for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        {
            BOOL ret;
            DWORD err;
            SetFileAttributesW(k, 0x80); DeleteFileW(k);
            make(a, t[i][0], 10); make(b, t[i][1], 20);
            SetLastError(0);
            ret = ReplaceFileW(a, b, backup ? k : NULL, 3, NULL, NULL);
            err = GetLastError();
            printf("%s old %04lx new %04lx: %d %lu", backup ? "backup" : "plain ", t[i][0], t[i][1], ret, ret ? 0 : err);
            show("result", a);
            if (backup) show("backup", k);
            printf("\n");
            SetFileAttributesW(b, 0x80); DeleteFileW(b);
        }
    fflush(stdout);
    return 0;
}
