/* What InstallApplication answers for a file name extension that no Group
 * Policy offers a program for. Explorer asks it before "Open with".
 *
 *   install-application.exe OUT */
#include <windows.h>
#include <appmgmt.h>
#include <stdio.h>

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev, LPSTR cmd, int show)
{
    static WCHAR extension[] = L".w4wnone", progid[] = L"w4wnone.file";
    DWORD (WINAPI *install)(PINSTALLDATA) =
        (void *)GetProcAddress(GetModuleHandleW(L"advapi32"), "InstallApplication");
    INSTALLDATA data;
    FILE *out = fopen(cmd, "w");

    if (!out) return 1;
    RegCloseKey(HKEY_CURRENT_USER); /* advapi32 is loaded */
    memset(&data, 0, sizeof(data));
    data.Type = FILEEXT;
    data.Spec.FileExt = extension;
    fprintf(out, "extension: %lu\n", install(&data));
    data.Type = PROGID;
    data.Spec.ProgId = progid;
    fprintf(out, "class: %lu\n", install(&data));
    fclose(out);
    return 0;
}
