/* HKCU\Software is one for 32-bit and 64-bit programs, also when it has a
 * Wow6432Node (Windows 7's Active Setup makes one). Prints FAIL lines and a
 * count. Usage: hkcu-software */
#include <windows.h>
#include <stdio.h>

#define VENDOR "Software\\win4wine-hkcu-test"

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok" : "FAIL", what);
}

static BOOL there(HKEY root, const char *name, REGSAM view)
{
    HKEY key;
    if (RegOpenKeyExA(root, name, 0, KEY_READ | view, &key)) return FALSE;
    RegCloseKey(key);
    return TRUE;
}

int main(void)
{
    static const REGSAM views[] = { 0, KEY_WOW64_32KEY, KEY_WOW64_64KEY };
    BOOL had_node = there(HKEY_CURRENT_USER, "Software\\Wow6432Node", KEY_WOW64_64KEY);
    char what[80];
    HKEY key, software;
    unsigned int i, j;

    if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &key, NULL)) return 1;
    RegCloseKey(key);
    for (i = 0; i < ARRAYSIZE(views); i++)
    {
        /* neither of the two is there: kernelbase makes them one by one */
        if (RegCreateKeyExA(HKEY_CURRENT_USER, VENDOR "\\app", 0, NULL, 0, KEY_ALL_ACCESS | views[i], NULL, &key, NULL)) { check(0, "creating"); continue; }
        RegCloseKey(key);
        for (j = 0; j < ARRAYSIZE(views); j++)
        {
            sprintf(what, "made with view %#lx, opened with %#lx", views[i], views[j]);
            check(there(HKEY_CURRENT_USER, VENDOR "\\app", views[j]), what);
        }
        check(!there(HKEY_CURRENT_USER, "Software\\Wow6432Node\\win4wine-hkcu-test", KEY_WOW64_64KEY), "not in Wow6432Node");
        RegDeleteKeyA(HKEY_CURRENT_USER, VENDOR "\\app");
        RegDeleteKeyA(HKEY_CURRENT_USER, VENDOR);
        RegDeleteKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node\\win4wine-hkcu-test\\app", KEY_WOW64_64KEY, 0);
        RegDeleteKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node\\win4wine-hkcu-test", KEY_WOW64_64KEY, 0);

        RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_ALL_ACCESS | views[i], &software);
        if (!RegCreateKeyExA(software, "win4wine-hkcu-test\\app", 0, NULL, 0, KEY_ALL_ACCESS | views[i], NULL, &key, NULL)) RegCloseKey(key);
        check(there(HKEY_CURRENT_USER, VENDOR "\\app", 0) && there(software, "win4wine-hkcu-test\\app", views[i]), "from an open Software");
        RegCloseKey(software);
        RegDeleteKeyA(HKEY_CURRENT_USER, VENDOR "\\app");
        RegDeleteKeyA(HKEY_CURRENT_USER, VENDOR);
        RegDeleteKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node\\win4wine-hkcu-test\\app", KEY_WOW64_64KEY, 0);
        RegDeleteKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node\\win4wine-hkcu-test", KEY_WOW64_64KEY, 0);

        /* the machine's Software does have two views */
        if (!RegCreateKeyExA(HKEY_LOCAL_MACHINE, VENDOR "\\app", 0, NULL, 0, KEY_ALL_ACCESS | views[i], NULL, &key, NULL))
        {
            BOOL is_32 = views[i] == KEY_WOW64_32KEY || (!views[i] && sizeof(void *) == 4);

            RegCloseKey(key);
            check(there(HKEY_LOCAL_MACHINE, VENDOR "\\app", KEY_WOW64_32KEY) == is_32 &&
                  there(HKEY_LOCAL_MACHINE, VENDOR "\\app", KEY_WOW64_64KEY) == !is_32, "the machine's own view");
            RegDeleteKeyExA(HKEY_LOCAL_MACHINE, VENDOR "\\app", is_32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY, 0);
            RegDeleteKeyExA(HKEY_LOCAL_MACHINE, VENDOR, is_32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY, 0);
        }
    }
    if (!had_node) RegDeleteKeyExA(HKEY_CURRENT_USER, "Software\\Wow6432Node", KEY_WOW64_64KEY, 0);
    printf("%d failures\n", failures);
    return failures != 0;
}
