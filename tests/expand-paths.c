/*
 * Two paths Windows takes in a form other than the plain one, which Windows
 * 2000's shell relies on (Wine patch kernelbase-drivetype-volume-guid and user32-expand-icon-file-names):
 *
 *  - GetDriveTypeW on the volume GUID path of C:\ (\\?\Volume{...}\) gives the
 *    same type as on "C:\".
 *  - ExtractIconExW and PrivateExtractIconsW find the icons of a file named
 *    with an environment variable ("%SystemRoot%\system32\shell32.dll").
 *
 * Measured on the reference Windows XP and Windows 7. Runs anywhere (every
 * program gets both). Prints each value; PASS/FAIL. With an argument, the
 * output also goes to that file.
 */
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>

static FILE *out;

static void say(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    if (out)
    {
        va_start(args, format);
        vfprintf(out, format, args);
        va_end(args);
    }
}

int main(int argc, char **argv)
{
    static const WCHAR icon_file[] = L"%SystemRoot%\\system32\\shell32.dll";
    WCHAR volume[MAX_PATH];
    HICON large = NULL, icons[1] = { NULL };
    UINT drive, guid_drive, count, private_count, id = 0;
    int ok = 1;

    if (argc > 1) out = fopen(argv[1], "w");

    drive = GetDriveTypeW(L"C:\\");
    if (!GetVolumeNameForVolumeMountPointW(L"C:\\", volume, MAX_PATH))
    {
        say("GetVolumeNameForVolumeMountPointW failed: %lu\n", GetLastError());
        ok = 0;
    }
    else
    {
        guid_drive = GetDriveTypeW(volume);
        say("GetDriveTypeW C:\\ = %u, %ls = %u\n", drive, volume, guid_drive);
        if (guid_drive != drive) ok = 0;
    }

    count = ExtractIconExW(icon_file, 0, &large, NULL, 1);
    say("ExtractIconExW %ls: %u, icon %s\n", icon_file, count, large ? "yes" : "no");
    if (count != 1 || !large) ok = 0;
    if (large) DestroyIcon(large);

    private_count = PrivateExtractIconsW(icon_file, 0, 32, 32, icons, &id, 1, 0);
    say("PrivateExtractIconsW %ls: %u, icon %s\n", icon_file, private_count, icons[0] ? "yes" : "no");
    if (private_count != 1 || !icons[0]) ok = 0;
    if (icons[0]) DestroyIcon(icons[0]);

    say("%s\n", ok ? "PASS" : "FAIL");
    if (out) fclose(out);
    return !ok;
}
