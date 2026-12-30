/*
 * print-list [SECONDS]: how long winspool.drv takes to load, the printers XP lists and the default,
 * and, after SECONDS in the same process, the same again (a look in the background may have changed them).
 * Build as the other probes (tests/build.sh): print-list-test.exe.
 */
#include <windows.h>
#include <winspool.h>
#include <stdio.h>
#include <stdlib.h>

static BOOL (WINAPI *enum_printers)(DWORD, LPSTR, DWORD, LPBYTE, DWORD, LPDWORD, LPDWORD);
static BOOL (WINAPI *get_default)(LPSTR, LPDWORD);

static void list(void)
{
    static BYTE buffer[65536];
    PRINTER_INFO_2A *info = (PRINTER_INFO_2A *)buffer;
    char name[256] = "";
    DWORD size = sizeof(name), needed, num = 0, i;

    if (!enum_printers(PRINTER_ENUM_LOCAL, NULL, 2, buffer, sizeof(buffer), &needed, &num))
        printf("EnumPrinters error %lu\n", GetLastError());
    get_default(name, &size);
    printf("%lu printers, default \"%s\"\n", num, name);
    for (i = 0; i < num; i++)
        printf("  \"%s\" comment \"%s\" status %lx jobs %lu\n", info[i].pPrinterName,
               info[i].pComment ? info[i].pComment : "", info[i].Status, info[i].cJobs);
}

int main(int argc, char **argv)
{
    DWORD start = GetTickCount();
    HMODULE module = LoadLibraryA("winspool.drv");

    printf("loaded in %lu ms\n", GetTickCount() - start);
    enum_printers = (void *)GetProcAddress(module, "EnumPrintersA");
    get_default = (void *)GetProcAddress(module, "GetDefaultPrinterA");
    if (!enum_printers || !get_default) return 1;
    list();
    if (argc > 1)
    {
        fflush(stdout);
        Sleep(atoi(argv[1]) * 1000);
        list();
    }
    return 0;
}
