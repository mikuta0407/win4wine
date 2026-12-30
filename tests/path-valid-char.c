/* PathIsValidCharA/W for every character 0-127 and some above, class 0 and all bits. */
#include <windows.h>
#include <stdio.h>
typedef BOOL (WINAPI *vw_t)(WCHAR, DWORD);
typedef BOOL (WINAPI *va_t)(char, DWORD);
int main(void)
{
    HMODULE kb = LoadLibraryA("kernelbase.dll");
    vw_t vw = (vw_t)GetProcAddress(kb, "PathIsValidCharW");
    va_t va = (va_t)GetProcAddress(kb, "PathIsValidCharA");
    static const unsigned hi[6] = { 127, 128, 200, 255, 256, 65535 };
    unsigned c; int k;
    setvbuf(stdout, NULL, _IONBF, 0);
    for (c = 0; c < 127; c++)
        printf("char %3u: W(0) %u, W(all) %u, A(0) %u, A(all) %u\n", c, vw((WCHAR)c, 0), vw((WCHAR)c, 0xffffffff), va((char)c, 0), va((char)c, 0xffffffff));
    for (k = 0; k < 6; k++)
        printf("char %5u: W(0) %u, W(all) %u, A(0) %u, A(all) %u\n", hi[k], vw((WCHAR)hi[k], 0), vw((WCHAR)hi[k], 0xffffffff), va((char)hi[k], 0), va((char)hi[k], 0xffffffff));
    return 0;
}
