/* Report locale code pages and the registry display-name values of shell
 * namespace classes. Usage: shell-names [COM1|FILE]. Reads public registry
 * values only; resolved strings come from SHLoadIndirectString when present. */
#include <windows.h>
#include <string.h>
#include "probe-output.h"

int wmain(int argc, WCHAR **argv)
{
    static const WCHAR *classes[] = {
        L"{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"{208D2C60-3AEA-1069-A2D7-08002B30309D}",
        L"{645FF040-5081-101B-9F08-00AA002F954E}", L"{450D8FBA-AD25-11D0-98A8-0800361B1103}",
        L"{2227A280-3AEA-1069-A2DE-08002B30309D}", L"{871C5380-42A0-1069-A2EA-08002B30309D}",
        L"{21EC2020-3AEA-1069-A2DD-08002B30309D}",
    };
    static const WCHAR *names[] = {L"", L"LocalizedString", L"InfoTip"};
    WCHAR line[1024], key[128], value[512], resolved[512];
    HRESULT (WINAPI *load_indirect)(const WCHAR *, WCHAR *, UINT, void **) =
        (void *)GetProcAddress(LoadLibraryW(L"shlwapi.dll"), "SHLoadIndirectString");

    if (!open_output(argc > 1 ? argv[1] : NULL)) return 2;
    swprintf(line, ARRAYSIZE(line), L"SHELLNAMES acp=%u oem=%u user=%04lx system=%04lx ui=%04x\r\n",
             GetACP(), GetOEMCP(), (unsigned long)GetUserDefaultLCID(), (unsigned long)GetSystemDefaultLCID(),
             GetUserDefaultUILanguage());
    emit_wide(line);
    for (unsigned c = 0; c < ARRAYSIZE(classes); c++)
        for (unsigned n = 0; n < ARRAYSIZE(names); n++)
        {
            DWORD type, size = sizeof(value) - sizeof(WCHAR);
            HKEY hkey;
            LONG error;
            swprintf(key, ARRAYSIZE(key), L"CLSID\\%ls", classes[c]);
            memset(value, 0, sizeof(value));
            resolved[0] = 0;
            if (RegOpenKeyExW(HKEY_CLASSES_ROOT, key, 0, KEY_QUERY_VALUE, &hkey)) continue;
            error = RegQueryValueExW(hkey, names[n][0] ? names[n] : NULL, NULL, &type, (BYTE *)value, &size);
            RegCloseKey(hkey);
            if (error || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
            if (value[0] == '@' && load_indirect) load_indirect(value, resolved, ARRAYSIZE(resolved), NULL);
            swprintf(line, ARRAYSIZE(line), L"%ls %ls=%ls -> %ls\r\n", classes[c],
                     names[n][0] ? names[n] : L"(default)", value, resolved);
            emit_wide(line);
        }
    emit_wide(L"SHELLNAMES complete\r\n");
    return 0;
}
