/* volume-probe: check how GetDriveTypeW treats a volume GUID path.
 *
 * Usage: volume-probe.exe
 * Prints, for the C: volume: the GUID name, GetDriveTypeW for the
 * drive-letter root and for the GUID root, the mount points resolved
 * from the GUID name, and the volume label via both roots.
 * On Windows both drive-type calls return DRIVE_FIXED (3).  Wine
 * without the GUID-path handling returns DRIVE_UNKNOWN (0) for the
 * GUID root, which is what makes the genuine Windows 2000 shell draw
 * garbage drive names (its name fill reads an uninitialized buffer
 * when the cached type is DRIVE_UNKNOWN).
 */
#include <windows.h>
#include <stdio.h>

static void printw(const char *label, const WCHAR *s)
{
    char buf[1024];
    if (!s) { printf("%s: (null)\n", label); return; }
    WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, sizeof(buf), NULL, NULL);
    printf("%s: %s\n", label, buf);
}

int wmain(void)
{
    WCHAR guid[MAX_PATH];
    WCHAR mounts[MAX_PATH * 2];
    WCHAR label[MAX_PATH];
    DWORD len = 0;
    UINT t_letter, t_guid;

    if (!GetVolumeNameForVolumeMountPointW(L"C:\\", guid, MAX_PATH)) {
        printf("GetVolumeNameForVolumeMountPointW failed: %lu\n", GetLastError());
        return 1;
    }
    printw("guid name", guid);

    t_letter = GetDriveTypeW(L"C:\\");
    t_guid = GetDriveTypeW(guid);
    printf("GetDriveTypeW C:\\ = %u\n", t_letter);
    printf("GetDriveTypeW guid = %u\n", t_guid);

    if (GetVolumePathNamesForVolumeNameW(guid, mounts, ARRAYSIZE(mounts), &len))
        printw("mount points", mounts);
    else
        printf("GetVolumePathNamesForVolumeNameW failed: %lu\n", GetLastError());

    if (GetVolumeInformationW(L"C:\\", label, MAX_PATH, NULL, NULL, NULL, NULL, 0))
        printw("label via letter", label);
    else
        printf("GetVolumeInformationW letter failed: %lu\n", GetLastError());
    if (GetVolumeInformationW(guid, label, MAX_PATH, NULL, NULL, NULL, NULL, 0))
        printw("label via guid", label);
    else
        printf("GetVolumeInformationW guid failed: %lu\n", GetLastError());
    return 0;
}
