/* Host the original System Properties applet with the shell it ships with. */
#include <windows.h>
#include <cpl.h>

typedef LONG (CALLBACK *cpl_entry)(HWND, UINT, LPARAM, LPARAM);

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *args, int show)
{
    (void)instance;
    (void)previous;
    (void)args;
    (void)show;
    HMODULE module = LoadLibraryW(L"C:\\win2k\\native\\sysdm.cpl");
    cpl_entry applet = module ? (cpl_entry)GetProcAddress(module, "CPlApplet") : NULL;
    if (!applet || !applet(NULL, CPL_INIT, 0, 0))
    {
        BOOL japanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
        MessageBoxW(NULL, japanese ? L"システムのプロパティを開けませんでした。"
                                  : L"System Properties could not open.",
                    L"Win4Wine", MB_OK | MB_ICONERROR);
        return 1;
    }
    applet(NULL, CPL_DBLCLK, 0, 0);
    applet(NULL, CPL_EXIT, 0, 0);
    FreeLibrary(module);
    return 0;
}
