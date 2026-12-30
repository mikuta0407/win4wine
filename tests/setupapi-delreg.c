/* setupapi-delreg: an INF's DelReg entries delete their values whatever
 * their flags (0x10003, 0x10001, 0x2 and none all deleted the value on the
 * reference Windows 2000 machine; Windows 2000's and XP's font.inf delete
 * the other font size's LogPixels so). In the Windows 2000 and XP shell
 * sessions also: the default queue callback skips a file that is not on
 * its source when the owner window is hidden, instead of asking for the
 * same folder forever. Uses HKCU\Software\win4wine-test and the temporary
 * folder. Prints PASS or FAIL for each check. */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>

static int failures;
static PVOID inner;
static int needmedia;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static UINT CALLBACK count_media(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2)
{
    (void)context;
    if (notification == SPFILENOTIFY_NEEDMEDIA && ++needmedia > 5) return FILEOP_ABORT;
    return SetupDefaultQueueCallbackA(inner, notification, param1, param2);
}

static void check_missing_file(void)
{
    char temp[MAX_PATH], source[MAX_PATH + 32], what[128];
    HWND hidden = CreateWindowExA(0, "STATIC", "setupapi-delreg", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                                  NULL, NULL, NULL, NULL);
    HSPFILEQ queue = SetupOpenFileQueue();
    BOOL ret;

    GetTempPathA(sizeof(temp), temp);
    snprintf(source, sizeof(source), "%swin4wine-no-such-folder", temp);
    SetupQueueCopyA(queue, source, NULL, "no-such-file.fon", "Disk", NULL, temp, NULL, 0);
    inner = SetupInitDefaultQueueCallback(hidden);
    ret = SetupCommitFileQueueA(hidden, queue, count_media, NULL);
    snprintf(what, sizeof(what), "a missing file with a hidden owner is skipped at once (%d, %d asks, error %lu)",
             ret, needmedia, ret ? 0 : GetLastError());
    check(ret && needmedia == 1, what);
    SetupTermDefaultQueueCallback(inner);
    SetupCloseFileQueue(queue);
    DestroyWindow(hidden);
}

int main(void)
{
    static const char inf[] =
        "[Version]\r\nSignature=\"$CHICAGO$\"\r\n\r\n"
        "[Test]\r\nDelReg=Test.Del\r\n\r\n"
        "[Test.Del]\r\n"
        "HKCU,Software\\win4wine-test,a,0x10003\r\n"
        "HKCU,Software\\win4wine-test,b,0x10001\r\n"
        "HKCU,Software\\win4wine-test,c,0x2\r\n"
        "HKCU,Software\\win4wine-test,d\r\n";
    static const char *names[] = { "a", "b", "c", "d" };
    char path[MAX_PATH], shell[16] = "", what[64];
    DWORD written;
    HANDLE file;
    HINF hinf;
    HKEY key;
    int i;

    GetTempPathA(sizeof(path), path);
    lstrcatA(path, "win4wine-delreg.inf");
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, inf, sizeof(inf) - 1, &written, NULL);
    CloseHandle(file);
    RegCreateKeyA(HKEY_CURRENT_USER, "Software\\win4wine-test", &key);
    for (i = 0; i < 4; i++) RegSetValueExA(key, names[i], 0, REG_SZ, (const BYTE *)"x", 2);
    hinf = SetupOpenInfFileA(path, NULL, INF_STYLE_WIN4, NULL);
    check(hinf != INVALID_HANDLE_VALUE, "the INF opens");
    if (hinf != INVALID_HANDLE_VALUE)
    {
        check(SetupInstallFromInfSectionA(NULL, hinf, "Test", SPINST_REGISTRY, NULL, NULL, 0, NULL, NULL, NULL, NULL),
              "the DelReg section installs");
        SetupCloseInfFile(hinf);
    }
    for (i = 0; i < 4; i++)
    {
        snprintf(what, sizeof(what), "DelReg entry %s deletes its value", names[i]);
        check(RegQueryValueExA(key, names[i], NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND, what);
    }
    RegCloseKey(key);
    RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\win4wine-test");
    DeleteFileA(path);

    if (GetEnvironmentVariableA("WIN4WINE_EXTERNAL_SHELL", NULL, 0) &&
        (!GetEnvironmentVariableA("WIN4WINE_SHELL", shell, sizeof(shell)) || !lstrcmpiA(shell, "win2k")))
        check_missing_file();
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
