/* CoCreateInstance of shell32's MruLongList ({53BD6B4E-...}) and its HRESULT.
 * Run it as startmenu.exe, so that XP's shell32 answers. Usage: startmenu.exe */
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

int wmain(void)
{
    static const GUID clsid = {0x53bd6b4e, 0x3780, 0x4693, {0xaf, 0xc3, 0x71, 0x61, 0xc2, 0xf3, 0xee, 0x9c}};
    IUnknown *object = NULL;
    HRESULT hr;
    CoInitialize(NULL);
    hr = CoCreateInstance(&clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&object);
    wprintf(L"CoCreateInstance(MruLongList) = 0x%08lx, object %p\n", (unsigned long)hr, (void *)object);
    return 0;
}
