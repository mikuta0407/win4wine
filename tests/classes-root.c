/* classes-root.c: how HKEY_CLASSES_ROOT shows a key that the user, the computer or both have.
 *
 * HKEY_CLASSES_ROOT is a view of HKLM\Software\Classes and HKCU\Software\Classes (Microsoft's documentation).
 * This prints what the view does; run it on Windows as an administrator and compare with Wine.
 *
 * i686-w64-mingw32-gcc -O1 -s -o classes-root.exe tests/classes-root.c -ladvapi32 -lole32 -luuid
 * classes-root.exe [OUTPUT]
 */
#define COBJMACROS
#include <windows.h>
#include <stdio.h>

#define KEY "w4wClassesTest"
#define USER "Software\\Classes\\" KEY
static FILE *out;
static DWORD (WINAPI *delete_tree)(HKEY, const char *);

static void set(HKEY root, const char *key, const char *name, const char *data)
{
    HKEY k;
    LONG r = RegCreateKeyExA(root, key, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL);
    if (!r && name) r = RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)data, strlen(data) + 1);
    if (r) fprintf(out, "  (cannot write %s: %ld)\n", key, r);
    if (k) RegCloseKey(k);
}

static const char *get(HKEY k, const char *name)
{
    static char data[4][64];
    static int n;
    char *d = data[n++ & 3];
    DWORD size = 63, type;
    LONG r = RegQueryValueExA(k, name, NULL, &type, (BYTE *)d, &size);
    if (r) sprintf(d, "error %ld", r);
    return d;
}

static const char *at(HKEY root, const char *key, const char *name)
{
    static char error[4][32];
    static int n;
    HKEY k;
    const char *s;
    LONG r = RegOpenKeyExA(root, key, 0, KEY_READ, &k);
    if (r) { char *e = error[n++ & 3]; sprintf(e, "no key (%ld)", r); return e; }
    s = name ? get(k, name) : "key";
    RegCloseKey(k);
    return s;
}

static void list(HKEY k, const char *what)
{
    char name[64], data[64];
    DWORD size, dsize, i, keys = 0, values = 0, max_key = 0, max_value = 0, max_data = 0;
    LONG r;
    fprintf(out, "%s: keys", what);
    for (i = 0; size = 64, !(r = RegEnumKeyExA(k, i, name, &size, NULL, NULL, NULL, NULL)); i++) fprintf(out, " %s", name);
    fprintf(out, " (%ld), values", r);
    for (i = 0; size = 64, dsize = 64, !(r = RegEnumValueA(k, i, name, &size, NULL, NULL, (BYTE *)data, &dsize)); i++) fprintf(out, " %s=%s", name, data);
    fprintf(out, " (%ld)", r);
    r = RegQueryInfoKeyA(k, NULL, NULL, NULL, &keys, &max_key, NULL, &values, &max_value, &max_data, NULL, NULL);
    fprintf(out, "; info %ld: %lu keys (longest %lu), %lu values (longest %lu, data %lu)\n", r, keys, max_key, values, max_value, max_data);
}

static void clean(void)
{
    if (!delete_tree) return;
    delete_tree(HKEY_CURRENT_USER, USER);
    delete_tree(HKEY_LOCAL_MACHINE, USER);
}

static void both(void)
{
    clean();
    set(HKEY_CURRENT_USER, USER, "b", "user");
    set(HKEY_CURRENT_USER, USER, "dd", "user");
    set(HKEY_CURRENT_USER, USER "\\B", "v", "user");
    set(HKEY_CURRENT_USER, USER "\\d", "v", "user");
    set(HKEY_LOCAL_MACHINE, USER, "a", "machine");
    set(HKEY_LOCAL_MACHINE, USER, "c", "machine");
    set(HKEY_LOCAL_MACHINE, USER, "dd", "machine");
    set(HKEY_LOCAL_MACHINE, USER, "e", "machine");
    set(HKEY_LOCAL_MACHINE, USER "\\a", "v", "machine");
    set(HKEY_LOCAL_MACHINE, USER "\\c", "v", "machine");
    set(HKEY_LOCAL_MACHINE, USER "\\d", "v", "machine");
    set(HKEY_LOCAL_MACHINE, USER "\\long-name", "v", "machine");
}

static void where(const char *what, const char *sub, const char *name)
{
    char key[128];
    sprintf(key, USER "%s", sub);
    fprintf(out, "%s: user %s, machine %s\n", what, at(HKEY_CURRENT_USER, key, name), at(HKEY_LOCAL_MACHINE, key, name));
}

#define CLASS "Software\\Classes\\CLSID\\{12345678-0000-0000-0000-00000000c0de}"
static const CLSID class_id = {0x12345678, 0, 0, {0, 0, 0, 0, 0, 0, 0xc0, 0xde}};

static HRESULT get_class(void)
{
    IUnknown *u;
    return CoGetClassObject(&class_id, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&u);
}

int main(int argc, char **argv)
{
    HKEY k, sub;
    LONG r;
    DWORD disposition;
    CLSID id;
    WCHAR text[64], *name;

    CoInitialize(NULL);
    out = argc > 1 ? fopen(argv[1], "w") : stdout;
    if (!out) return 1;
    delete_tree = (void *)GetProcAddress(GetModuleHandleA("advapi32"), "RegDeleteTreeA");
    if (!delete_tree) delete_tree = (void *)GetProcAddress(LoadLibraryA("shlwapi"), "SHDeleteKeyA"); /* XP */

    fprintf(out, "== both have it\n");
    both();
    r = RegOpenKeyExA(HKEY_CLASSES_ROOT, KEY, 0, KEY_ALL_ACCESS, &k);
    fprintf(out, "open %ld, low bits %u\n", r, (unsigned)((UINT_PTR)k & 3));
    list(k, "view");
    fprintf(out, "b=%s c=%s dd=%s\n", get(k, "b"), get(k, "c"), get(k, "dd"));
    r = RegSetValueExA(k, "c", 0, REG_SZ, (const BYTE *)"view", 5);
    fprintf(out, "set %ld; ", r); where("c", "", "c");
    r = RegCreateKeyExA(k, "new", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, &disposition);
    fprintf(out, "create %ld (%lu); ", r, disposition); where("new", "\\new", NULL); RegCloseKey(sub);
    r = RegCreateKeyExA(k, "B", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, &disposition);
    fprintf(out, "create the user's %ld (%lu); ", r, disposition); where("B", "\\B", NULL); RegCloseKey(sub);
    r = RegCreateKeyExA(k, "B\\under", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, &disposition);
    fprintf(out, "create under the user's %ld (%lu); ", r, disposition); where("B\\under", "\\B\\under", NULL); RegCloseKey(sub);
    r = RegDeleteValueA(k, "dd");
    fprintf(out, "delete value %ld; ", r); where("dd", "", "dd");
    r = RegDeleteValueA(k, "dd");
    fprintf(out, "again %ld; ", r); where("dd", "", "dd");
    r = RegDeleteValueA(k, "e");
    fprintf(out, "delete the machine's value %ld; ", r); where("e", "", "e");
    r = RegDeleteKeyA(k, "d");
    fprintf(out, "delete key %ld; ", r); where("d", "\\d", NULL);
    r = RegDeleteKeyA(k, "d");
    fprintf(out, "again %ld; ", r); where("d", "\\d", NULL);
    RegCloseKey(k);
    both();
    if (delete_tree)
    {
        r = delete_tree(HKEY_CLASSES_ROOT, KEY);
        fprintf(out, "delete tree %ld; ", r); where("it", "", NULL);
        where("  its value", "", "a"); where("  its key a", "\\a", "v"); where("  its key d", "\\d", "v");
    }

    fprintf(out, "== the user has it\n");
    clean();
    set(HKEY_CURRENT_USER, USER, "b", "user");
    r = RegOpenKeyExA(HKEY_CLASSES_ROOT, KEY, 0, KEY_ALL_ACCESS, &k);
    fprintf(out, "open %ld, low bits %u\n", r, (unsigned)((UINT_PTR)k & 3));
    if (!r)
    {
        list(k, "view");
        r = RegSetValueExA(k, "c", 0, REG_SZ, (const BYTE *)"view", 5);
        fprintf(out, "set %ld; ", r); where("c", "", "c");
        r = RegCreateKeyExA(k, "new", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, &disposition);
        fprintf(out, "create %ld (%lu); ", r, disposition); where("new", "\\new", NULL); RegCloseKey(sub);
        r = RegCreateKeyExA(HKEY_CLASSES_ROOT, KEY "\\new2\\deep", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &sub, &disposition);
        fprintf(out, "create from the root %ld (%lu); ", r, disposition); where("new2\\deep", "\\new2\\deep", NULL); RegCloseKey(sub);
        RegCloseKey(k);
    }

    fprintf(out, "== the computer has it\n");
    clean();
    set(HKEY_LOCAL_MACHINE, USER, "a", "machine");
    r = RegOpenKeyExA(HKEY_CLASSES_ROOT, KEY, 0, KEY_ALL_ACCESS, &k);
    fprintf(out, "open %ld, low bits %u\n", r, (unsigned)((UINT_PTR)k & 3));
    set(HKEY_CURRENT_USER, USER, "a", "user");
    fprintf(out, "after the user got one: a=%s\n", get(k, "a"));
    list(k, "view");
    RegCloseKey(k);

    fprintf(out, "== nobody has it\n");
    clean();
    r = RegCreateKeyExA(HKEY_CLASSES_ROOT, KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &disposition);
    fprintf(out, "create %ld (%lu), low bits %u; ", r, disposition, (unsigned)((UINT_PTR)k & 3)); where("it", "", NULL);
    RegCloseKey(k);

    fprintf(out, "== COM\n");
    clean();
    set(HKEY_CURRENT_USER, USER "\\CLSID", "", "{12345678-0000-0000-0000-00000000c0de}");
    MultiByteToWideChar(CP_ACP, 0, KEY, -1, text, 64);
    r = CLSIDFromProgID(text, &id);
    fprintf(out, "the user's program ID: %#lx, %08lx\n", r, id.Data1);
    /* A class whose DLL does not exist: 0x80040154 when COM did not find it, 0x8007007e (Wine: 0x80070005) when it did. */
    clean();
    set(HKEY_CURRENT_USER, CLASS "\\InprocServer32", "", "w4wnone.dll");
    fprintf(out, "the user's class: %#lx\n", get_class());
    delete_tree(HKEY_CURRENT_USER, CLASS);
    set(HKEY_LOCAL_MACHINE, CLASS "\\InprocServer32", "", "w4wnone.dll");
    fprintf(out, "the computer's: %#lx\n", get_class());
    set(HKEY_CURRENT_USER, CLASS, "", "the user's name");
    fprintf(out, "the computer's, with a name of the user: %#lx\n", get_class());
    if (SUCCEEDED(OleRegGetUserType(&class_id, USERCLASSTYPE_FULL, &name))) fprintf(out, "its name: %ls\n", name);
    delete_tree(HKEY_CURRENT_USER, CLASS);
    delete_tree(HKEY_LOCAL_MACHINE, CLASS);
    clean();
    fprintf(out, "done\n");
    fclose(out);
    return 0;
}
