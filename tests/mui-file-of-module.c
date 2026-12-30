/*
 * mui-file-of-module WITHOUT WITH [data]: the strings of a module come from its own MUI file (patch
 * ntdll-mui-files). WITHOUT and WITH are full paths of two copies of one language neutral DLL that has
 * strings (Windows 7's shell32.dll), the second with its <language>\\<name>.mui beside it. They are loaded in
 * turn, usually at one address, as images or as data files. Exit 0 when each gives what its folder has.
 * Build as the other probes (tests/build.sh): mui-file-of-module-test.exe.
 */
#include <windows.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    DWORD flags = argc > 3 ? LOAD_LIBRARY_AS_DATAFILE : 0;
    int i, id, wrong = 0, same = 0;
    HMODULE module, last = NULL;
    WCHAR text[200];

    if (argc < 3 || !(module = LoadLibraryExA(argv[2], NULL, flags))) return 2;
    for (id = 1; id < 40000 && LoadStringW(module, id, text, ARRAYSIZE(text)) <= 0; id++);
    FreeLibrary(module);
    if (id == 40000) return printf("no strings\n"), 2;
    for (i = 0; i < 20; i++)
    {
        if (!(module = LoadLibraryExA(argv[1 + i % 2], NULL, flags))) return 2;
        same += module == last;
        last = module;
        if ((LoadStringW(module, id, text, ARRAYSIZE(text)) > 0) != i % 2) wrong++;
        FreeLibrary(module);
    }
    printf("string %d: %d wrong of 20, %d times at the same address\n", id, wrong, same);
    return wrong != 0;
}
