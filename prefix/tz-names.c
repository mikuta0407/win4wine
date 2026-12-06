/* tz-names.exe: give the registry's time zones their names in the user's language.
 *
 * Wine keeps each zone's Display, Std and Dlt in English and their translations
 * in tzres.dll, named by MUI_Display, MUI_Std and MUI_Dlt, and GetTimeZoneInformation
 * returns the translated names. XP's Date and Time Properties lists the Display
 * values and finds the current zone by its Std value: with English values it
 * finds none, shows the daylight name ("Tokyo (Daylight Time)") and selects
 * another zone. This writes the translations, in the language Wine runs in,
 * over Display, Std and Dlt, as XP's own registry has them.
 *
 * Wine's zones also lack XP's MapID, the regions of Time Zone's world map that
 * light up for a zone: prefix/extras.py writes XP's own, and a zone XP did not
 * have gets the MapID of an XP zone with the same offset from UTC, without
 * which the map stays empty.
 *
 * prefix/extras.py runs it with the prefix's language, after each Wine update.
 */
#include <windows.h>
#include <stdio.h>

static const WCHAR zones_path[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones";

/* The string a value "@FILE,-ID" names, from FILE's string table in the user's
 * language (RegLoadMUIStringW does not find Wine's tzres.dll). */
static BOOL load(HKEY zone, const WCHAR *name, WCHAR *text, int size)
{
    static HMODULE module;
    static WCHAR loaded[MAX_PATH];
    WCHAR value[MAX_PATH + 16], *comma;
    DWORD bytes = sizeof(value) - sizeof(WCHAR), type;
    long id;

    if (RegQueryValueExW(zone, name, NULL, &type, (BYTE *)value, &bytes) || type != REG_SZ)
        return FALSE;
    value[bytes / sizeof(WCHAR)] = 0;
    if (value[0] != '@' || !(comma = wcsrchr(value, ',')) || (id = wcstol(comma + 1, NULL, 10)) >= 0)
        return FALSE;
    *comma = 0;
    if (!module || lstrcmpiW(loaded, value + 1))
    {
        if (module)
            FreeLibrary(module);
        module = LoadLibraryExW(value + 1, NULL, LOAD_LIBRARY_AS_DATAFILE);
        lstrcpynW(loaded, value + 1, MAX_PATH);
    }
    return module && LoadStringW(module, -id, text, size) > 0;
}

/* The bias (minutes from UTC) of the zone ZONE, from its TZI; FALSE without one. */
static BOOL zone_bias(HKEY zone, LONG *bias)
{
    BYTE tzi[44];
    DWORD size = sizeof(tzi), type;

    if (RegQueryValueExW(zone, L"TZI", NULL, &type, tzi, &size) || type != REG_BINARY || size < 4)
        return FALSE;
    memcpy(bias, tzi, sizeof(*bias));
    return TRUE;
}

/* The translated names over the English ones in one registry view, and a MapID
 * for the zones without one; how many values were written. */
static DWORD translate(REGSAM view)
{
    struct { LONG bias; WCHAR map[32]; } known[256];
    int count = 0;
    static const WCHAR *const names[][2] = {{L"MUI_Display", L"Display"}, {L"MUI_Std", L"Std"}, {L"MUI_Dlt", L"Dlt"}};
    HKEY zones, zone;
    WCHAR key[128], text[256];
    DWORD index, size, written = 0;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, zones_path, 0, KEY_READ | KEY_WRITE | view, &zones))
        return 0;
    for (index = 0;; index++)
    {
        size = ARRAYSIZE(key);
        if (RegEnumKeyExW(zones, index, key, &size, NULL, NULL, NULL, NULL))
            break;
        if (RegOpenKeyExW(zones, key, 0, KEY_READ | KEY_WRITE | view, &zone))
            continue;
        for (int i = 0; i < 3; i++)
        {
            if (!load(zone, names[i][0], text, ARRAYSIZE(text)))
                continue;
            if (!RegSetValueExW(zone, names[i][1], 0, REG_SZ, (const BYTE *)text,
                                (lstrlenW(text) + 1) * sizeof(WCHAR)))
                written++;
        }
        RegCloseKey(zone);
    }
    /* XP's MapIDs by bias, then for the zones that have none. */
    for (int pass = 0; pass < 2; pass++)
    {
        for (index = 0;; index++)
        {
            WCHAR map[32];
            DWORD bytes = sizeof(map), type;
            LONG bias;
            BOOL has;

            size = ARRAYSIZE(key);
            if (RegEnumKeyExW(zones, index, key, &size, NULL, NULL, NULL, NULL))
                break;
            if (RegOpenKeyExW(zones, key, 0, KEY_READ | KEY_WRITE | view, &zone))
                continue;
            has = !RegQueryValueExW(zone, L"MapID", NULL, &type, (BYTE *)map, &bytes) && type == REG_SZ;
            if (zone_bias(zone, &bias))
            {
                if (pass == 0 && has && count < (int)ARRAYSIZE(known))
                {
                    int i;
                    for (i = 0; i < count && known[i].bias != bias; i++)
                        ;
                    if (i == count)
                    {
                        known[count].bias = bias;
                        lstrcpynW(known[count++].map, map, ARRAYSIZE(map));
                    }
                }
                else if (pass == 1 && !has)
                {
                    for (int i = 0; i < count; i++)
                        if (known[i].bias == bias &&
                            !RegSetValueExW(zone, L"MapID", 0, REG_SZ, (const BYTE *)known[i].map,
                                            (lstrlenW(known[i].map) + 1) * sizeof(WCHAR)))
                        {
                            written++;
                            break;
                        }
                }
            }
            RegCloseKey(zone);
        }
    }
    RegCloseKey(zones);
    return written;
}

int wmain(void)
{
    /* Both registry views: the 32-bit shell reads its own. */
    printf("%lu names\n", translate(KEY_WOW64_64KEY) + translate(KEY_WOW64_32KEY));
    return 0;
}
