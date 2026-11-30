/* MsiProvideComponentFromDescriptor and CommandLineFromMsiDescriptor, as XP's
 * msi.dll answers them. A file type that an MSI product registered (Office's
 * documents) holds its command as a descriptor with the arguments after it.
 *
 *   msi-descriptor-test.exe          the checks; exit code 0 when all pass
 *   msi-descriptor-test.exe -v       also print what every call returned
 *   msi-descriptor-test.exe setup EXE    only register the made-up product, with
 *                                        EXE as the component's file, and print
 *                                        its descriptor (for trying a double-click)
 *   msi-descriptor-test.exe clean        remove it again
 *   msi-descriptor-test.exe show TYPE... print the command line that each file
 *                                        type's open verb stands for, e.g.
 *                                        Word.Document.8 (reads only)
 *
 * It writes a made-up product to HKLM, so it needs an administrator, and
 * removes it when done. To see what XP's own msi.dll says under Wine, put that
 * msi.dll next to the program and set WINEDLLOVERRIDES=msi=n. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

/* A product, and two components of its one feature. */
#define PRODUCT L"{6C1B3F52-9A47-4D8E-B0C3-51E7A2D94F10}"
#define COMPONENT L"{A4E8D1B7-3C26-47F9-8E15-9B0D6C2A73F4}"
#define MISSING L"{D2759C0E-61AB-4F38-92D4-07E3B8C5A169}"
#define UNREGISTERED L"{7E4A1C96-05D8-4B2F-A7C3-1F6B9E802D5A}"
#define UNKNOWN_PRODUCT L"{0F9D8C7B-6A5E-4D3C-B2A1-908F7E6D5C4B}"
#define FEATURE L"ProbeFiles"

typedef UINT (WINAPI *provide_w_t)(const WCHAR *, WCHAR *, DWORD *, DWORD *);
typedef UINT (WINAPI *provide_a_t)(const char *, char *, DWORD *, DWORD *);
typedef DWORD (WINAPI *command_t)(WCHAR *, WCHAR *, DWORD *);

static provide_w_t provide_w;
static provide_a_t provide_a;
static command_t command_line;
static int failures, verbose;

/* {01234567-89AB-CDEF-0123-456789ABCDEF} as the installer's keys write it. */
static void squash(const WCHAR *guid, WCHAR *out)
{
    static const int order[32] = {
        8, 7, 6, 5, 4, 3, 2, 1, 13, 12, 11, 10, 18, 17, 16, 15,
        21, 20, 23, 22, 26, 25, 28, 27, 30, 29, 32, 31, 34, 33, 36, 35 };
    int i;
    for (i = 0; i < 32; i++) out[i] = guid[order[i]];
    out[32] = 0;
}

/* A GUID as 20 characters, the form descriptors use. */
static void base85(const WCHAR *text, WCHAR *out)
{
    static const char digits[] =
        "!$%&'()*+,-.0123456789=?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[]^_`abcdefghijklmnopqrstuvwxyz{}~";
    unsigned int part[8];
    DWORD value[4];
    int i, j;

    swscanf(text, L"{%8x-%4x-%4x-%4x-%4x%8x}", &part[0], &part[1], &part[2], &part[3], &part[4], &part[5]);
    value[0] = part[0];
    value[1] = part[1] | part[2] << 16;
    value[2] = (part[3] >> 8) | (part[3] & 0xff) << 8 | (part[4] >> 8) << 16 | (DWORD)(part[4] & 0xff) << 24;
    value[3] = part[5] >> 24 | (part[5] >> 8 & 0xff00) | (part[5] << 8 & 0xff0000) | part[5] << 24;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 5; j++, value[i] /= 85)
            *out++ = digits[value[i] % 85];
    *out = 0;
}

static void descriptor(WCHAR *out, const WCHAR *product, const WCHAR *feature, const WCHAR *component,
                       const WCHAR *rest)
{
    WCHAR p[21], c[21] = L"";
    base85(product, p);
    if (component) base85(component, c);
    swprintf(out, 512, L"%ls%ls%ls%ls%ls", p, feature, component ? L">" : L"<", c, rest);
}

static void set_value(const WCHAR *key, const WCHAR *name, DWORD type, const void *data, DWORD size)
{
    HKEY handle;
    LONG error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_SET_VALUE | KEY_WOW64_64KEY,
                                 NULL, &handle, NULL);
    if (!error) {
        error = RegSetValueExW(handle, name, 0, type, data, size);
        RegCloseKey(handle);
    }
    if (error) {
        wprintf(L"FAIL cannot write HKLM\\%ls: error %ld (an administrator?)\n", key, error);
        failures++;
    }
}

static void set_string(const WCHAR *key, const WCHAR *name, const WCHAR *text)
{
    set_value(key, name, REG_SZ, text, (wcslen(text) + 1) * sizeof(WCHAR));
}

#define USERDATA L"Software\\Microsoft\\Windows\\CurrentVersion\\Installer\\UserData\\S-1-5-18\\"

static void product_keys(int create, const WCHAR *exe, const WCHAR *missing)
{
    WCHAR product[33], component[33], second[33], key[512], list[64];
    DWORD one = 1;
    int i;

    squash(PRODUCT, product);
    squash(COMPONENT, component);
    squash(MISSING, second);
    if (!create) {
        const WCHAR *formats[] = { USERDATA L"Components\\%ls", USERDATA L"Products\\%ls",
                                   L"Software\\Classes\\Installer\\Products\\%ls",
                                   L"Software\\Classes\\Installer\\Features\\%ls" };
        const WCHAR *names[] = { component, product, product, product };
        for (i = 0; i < 4; i++) {
            swprintf(key, 512, formats[i], names[i]);
            RegDeleteTreeW(HKEY_LOCAL_MACHINE, key);
            RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key, KEY_WOW64_64KEY, 0);
        }
        swprintf(key, 512, USERDATA L"Components\\%ls", second);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, key, KEY_WOW64_64KEY, 0);
        return;
    }
    swprintf(key, 512, L"Software\\Classes\\Installer\\Products\\%ls", product);
    set_string(key, L"ProductName", L"LunaticOS descriptor probe");
    swprintf(key, 512, L"Software\\Classes\\Installer\\Features\\%ls", product);
    set_string(key, FEATURE, L"");
    swprintf(key, 512, USERDATA L"Products\\%ls\\InstallProperties", product);
    set_value(key, L"WindowsInstaller", REG_DWORD, &one, sizeof(one));
    swprintf(key, 512, USERDATA L"Products\\%ls\\Features", product);
    base85(COMPONENT, list);
    set_string(key, FEATURE, list);
    swprintf(key, 512, USERDATA L"Components\\%ls", component);
    set_string(key, product, exe);
    swprintf(key, 512, USERDATA L"Components\\%ls", second);
    set_string(key, product, missing);
}

static void check(const char *what, int ok)
{
    if (!ok) failures++;
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
}

/* One call, with every buffer pre-filled so that what was left alone shows. */
struct result { UINT error; DWORD length, offset; WCHAR text[600]; };

static struct result call(const WCHAR *what, const WCHAR *desc, DWORD size, int buffer, int length, int offset)
{
    struct result r;
    wmemset(r.text, L'#', 599);
    r.text[599] = 0;
    r.length = size;
    r.offset = 0xdeadbeef;
    r.error = provide_w(desc, buffer ? r.text : NULL, length ? &r.length : NULL, offset ? &r.offset : NULL);
    if (verbose)
        wprintf(L"  %ls: error %u, length %lu, offset %ld, text \"%.80ls\"\n", what, r.error, r.length,
                (long)r.offset, buffer && r.text[0] != L'#' ? r.text : L"(untouched)");
    return r;
}

static void command(const WCHAR *what, const WCHAR *desc)
{
    WCHAR copy[512], text[600] = L"(untouched)";
    DWORD length = 600, error;
    wcscpy(copy, desc);
    error = command_line(copy, text, &length);
    if (verbose)
        wprintf(L"  command line, %ls: error %lu, length %lu, text \"%ls\"\n", what, error, length, text);
    check("CommandLineFromMsiDescriptor gives the command", !error && text[0] == '"' && length == wcslen(text));
}

/* The command line of an installed file type, as the shell gets it. */
static void show(const WCHAR *type)
{
    WCHAR key[512], value[600] = L"", text[600];
    DWORD size = sizeof(value) - 2 * sizeof(WCHAR), length = 600, error;

    swprintf(key, 512, L"%ls\\shell\\open\\command", type);
    error = RegGetValueW(HKEY_CLASSES_ROOT, key, L"command", RRF_RT_REG_MULTI_SZ, NULL, value, &size);
    if (!error) error = command_line(value, text, &length);
    if (error) failures++;
    if (error) wprintf(L"%ls: error %lu\n", type, error);
    else wprintf(L"%ls: %ls\n", type, text);
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR directory[MAX_PATH], exe[MAX_PATH], missing[MAX_PATH], desc[512], withargs[512], other[512];
    struct result r;
    DWORD plain, length, offset;
    char ansi[600], desc_a[512];
    HMODULE msi;
    HANDLE file;
    UINT error;

    if (argc > 1 && !wcscmp(argv[1], L"clean")) {
        product_keys(0, NULL, NULL);
        return 0;
    }
    if (argc > 2 && !wcscmp(argv[1], L"setup")) {
        product_keys(1, argv[2], L"C:\\msi-probe\\missing.exe");
        descriptor(desc, PRODUCT, FEATURE, COMPONENT, L"");
        wprintf(L"%ls\n", desc);
        return failures != 0;
    }
    if (argc > 2 && !wcscmp(argv[1], L"show")) {
        int i;
        command_line = (void *)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "CommandLineFromMsiDescriptor");
        for (i = 2; i < argc; i++) show(argv[i]);
        return failures != 0;
    }
    verbose = argc > 1 && !wcscmp(argv[1], L"-v");

    msi = LoadLibraryW(L"msi.dll");
    provide_w = (void *)GetProcAddress(msi, "MsiProvideComponentFromDescriptorW");
    provide_a = (void *)GetProcAddress(msi, "MsiProvideComponentFromDescriptorA");
    command_line = (void *)GetProcAddress(LoadLibraryW(L"advapi32.dll"), "CommandLineFromMsiDescriptor");
    if (!provide_w || !provide_a || !command_line) {
        puts("FAIL the functions are missing");
        return 1;
    }

    GetTempPathW(MAX_PATH, directory);
    wcscat(directory, L"msi probe");
    CreateDirectoryW(directory, NULL);
    swprintf(exe, MAX_PATH, L"%ls\\probe app.exe", directory);
    swprintf(missing, MAX_PATH, L"%ls\\missing.exe", directory);
    file = CreateFileW(exe, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CloseHandle(file);

    product_keys(0, NULL, NULL);
    product_keys(1, exe, missing);
    if (verbose) wprintf(L"component: %ls (%u characters)\n", exe, (unsigned)wcslen(exe));

    descriptor(desc, PRODUCT, FEATURE, COMPONENT, L"");
    descriptor(withargs, PRODUCT, FEATURE, COMPONENT, L" /e /n");
    plain = wcslen(desc);
    if (verbose) wprintf(L"descriptor: %ls (%lu characters)\n", desc, plain);

    r = call(L"descriptor", desc, 600, 1, 1, 1);
    check("a descriptor gives the component's file", r.error == ERROR_SUCCESS && wcsstr(r.text, L"probe app.exe"));
    length = r.length;

    r = call(L"with arguments", withargs, 600, 1, 1, 1);
    check("arguments follow the file", r.error == ERROR_SUCCESS && wcsstr(r.text, L"probe app.exe") &&
          wcsstr(r.text, L"/e /n") && r.length == wcslen(r.text));
    check("the file is quoted", r.text[0] == '"' && wcsstr(r.text, L".exe\" /e /n"));
    check("the arguments offset is 0", r.offset == 0);
    length = r.length;

    r = call(L"no offset wanted", withargs, 600, 1, 1, 0);
    check("the arguments follow without the offset too", r.error == ERROR_SUCCESS && wcsstr(r.text, L"/e /n"));
    r = call(L"size query", withargs, 0, 0, 1, 1);
    check("a size query gives the length", r.error == ERROR_SUCCESS && r.length == length);
    r = call(L"buffer one short", withargs, length, 1, 1, 1);
    check("a short buffer is ERROR_MORE_DATA", r.error == ERROR_MORE_DATA && r.length == length);
    r = call(L"buffer exact", withargs, length + 1, 1, 1, 1);
    check("a buffer of the length and one is enough", r.error == ERROR_SUCCESS && r.length == length);
    r = call(L"buffer of 5", withargs, 5, 1, 1, 1);
    r = call(L"buffer of 0", withargs, 0, 1, 1, 1);
    r = call(L"no length", withargs, 0, 1, 0, 1);
    check("a buffer without a length is refused", r.error == ERROR_INSTALL_FAILURE);
    r = call(L"nothing wanted", withargs, 0, 0, 0, 0);
    check("nothing wanted succeeds", r.error == ERROR_SUCCESS);
    r = call(L"only the offset", withargs, 0, 0, 0, 1);

    descriptor(other, PRODUCT, FEATURE, NULL, L" /e /n");
    r = call(L"no component (<)", other, 600, 1, 1, 1);
    check("without a component the feature's first is taken",
          r.error == ERROR_SUCCESS && wcsstr(r.text, L"probe app.exe"));
    descriptor(other, PRODUCT, FEATURE, MISSING, L"");
    r = call(L"file missing", other, 600, 1, 1, 1);
    check("a missing file is ERROR_INSTALL_FAILURE", r.error == ERROR_INSTALL_FAILURE);
    descriptor(other, PRODUCT, L"NoSuchFeature", COMPONENT, L"");
    r = call(L"feature unknown", other, 600, 1, 1, 1);
    check("an unknown feature is ERROR_UNKNOWN_FEATURE", r.error == ERROR_UNKNOWN_FEATURE);
    descriptor(other, UNKNOWN_PRODUCT, FEATURE, COMPONENT, L"");
    r = call(L"product unknown", other, 600, 1, 1, 1);
    check("an unknown product is ERROR_UNKNOWN_PRODUCT", r.error == ERROR_UNKNOWN_PRODUCT);
    descriptor(other, PRODUCT, FEATURE, UNREGISTERED, L"");
    r = call(L"component unregistered", other, 600, 1, 1, 1);
    check("an unregistered component is ERROR_INSTALL_FAILURE", r.error == ERROR_INSTALL_FAILURE);
    r = call(L"not a descriptor", L"C:\\windows\\notepad.exe", 600, 1, 1, 1);
    check("a plain path is ERROR_INVALID_PARAMETER", r.error == ERROR_INVALID_PARAMETER);
    r = call(L"empty", L"", 600, 1, 1, 1);
    check("an empty string is ERROR_INVALID_PARAMETER", r.error == ERROR_INVALID_PARAMETER);
    r = call(L"NULL", NULL, 600, 1, 1, 1);
    check("NULL is ERROR_INVALID_PARAMETER", r.error == ERROR_INVALID_PARAMETER);

    command(L"descriptor", desc);
    command(L"with arguments", withargs);

    WideCharToMultiByte(CP_ACP, 0, withargs, -1, desc_a, sizeof(desc_a), NULL, NULL);
    length = sizeof(ansi);
    offset = 0;
    error = provide_a(desc_a, ansi, &length, &offset);
    if (verbose) printf("  A: error %u, length %lu, offset %lu, text \"%s\"\n", error, length, offset,
                        error ? "" : ansi);
    check("the A form says the same", !error && strstr(ansi, "/e /n") && length == strlen(ansi) && !offset);

    /* A file without a space in its name, and arguments without one before them. */
    GetTempPathW(MAX_PATH, missing);
    wcscat(missing, L"msi-probe-plain.exe");
    file = CreateFileW(missing, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CloseHandle(file);
    product_keys(1, missing, missing);
    r = call(L"no space in the file's name", desc, 600, 1, 1, 1);
    check("such a file is quoted too", !r.error && r.text[0] == '"' && r.length == wcslen(missing) + 2);
    descriptor(other, PRODUCT, FEATURE, COMPONENT, L"/x \"%1\"");
    r = call(L"no space before the arguments", other, 600, 1, 1, 1);
    check("arguments are appended as they are", !r.error && wcsstr(r.text, L".exe\"/x \"%1\""));
    DeleteFileW(missing);

    product_keys(0, NULL, NULL);
    DeleteFileW(exe);
    RemoveDirectoryW(directory);
    printf("%d failures\n", failures);
    return failures != 0;
}
