/* GetThemeDocumentationProperty of a visual style (Wine patch uxtheme-v4-documentation).
 *
 * Windows 7's Personalization asks Aero.msstyles (a format 4 theme) for its
 * "ThemeName" when it applies a theme; Wine read the themes.ini that format 4
 * themes do not have and crashed. The probe prints the answer for each name:
 * on the Windows 7 reference machine Aero.msstyles gives ThemeName "Aero",
 * DisplayName "Aero style", ToolTip "Aero Visual Style" and author "MSX", and
 * fails the others with 0x80070648 (ERROR_UNKNOWN_PROPERTY). Runs on Windows
 * too; build it 64-bit for the Windows 7 prefix
 * (MINGW_CC=x86_64-w64-mingw32-gcc tests/build.sh).
 *
 *   theme-documentation-test.exe C:\Windows\Resources\Themes\Aero\Aero.msstyles */
#include <windows.h>
#include <uxtheme.h>
#include <stdio.h>

int wmain(int argc, WCHAR **argv)
{
    static const WCHAR *names[] = { L"ThemeName", L"DisplayName", L"ToolTip", L"Company", L"Author",
                                    L"Copyright", L"URL", L"Version", L"Description", L"ColorSchemes",
                                    L"Sizes", L"LastUserEditable" };
    WCHAR value[512];
    char out[1024];
    unsigned int i;

    if (argc < 2)
    {
        fprintf(stderr, "usage: theme-documentation-test MSSTYLES\n");
        return 2;
    }
    for (i = 0; i < ARRAYSIZE(names); i++)
    {
        HRESULT hr;
        value[0] = 0;
        hr = GetThemeDocumentationProperty(argv[1], names[i], value, ARRAYSIZE(value));
        WideCharToMultiByte(CP_UTF8, 0, value, -1, out, sizeof(out), NULL, NULL);
        printf("%ls: hr %#lx \"%s\"\n", names[i], hr, SUCCEEDED(hr) ? out : "");
    }
    return 0;
}
