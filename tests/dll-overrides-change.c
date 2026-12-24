/* A program changes the overrides of DLLs (Software\Wine\DllOverrides, and those for the program)
 * and loads the DLLs: each change has to count at once, for the name, with "*" and in any case. */
#include <windows.h>
#include <stdio.h>

static int failures;

static void check( int line, const WCHAR *dll, BOOL loads )
{
    HMODULE module = LoadLibraryW( dll );

    if (!module != !loads)
    {
        printf( "line %d: %ls %s\n", line, dll, module ? "was loaded" : "was not loaded" );
        failures++;
    }
    if (module) FreeLibrary( module );
}
#define check( dll, loads ) check( __LINE__, dll, loads )

static void set( HKEY key, const WCHAR *name, const WCHAR *order )
{
    if (order) RegSetValueExW( key, name, 0, REG_SZ, (const BYTE *)order, (lstrlenW( order ) + 1) * sizeof(WCHAR) );
    else RegDeleteValueW( key, name );
}

int main(void)
{
    WCHAR path[MAX_PATH], app[MAX_PATH + 60], *name;
    HKEY std, own;

    GetModuleFileNameW( NULL, path, MAX_PATH );
    name = wcsrchr( path, '\\' ) + 1;
    wsprintfW( app, L"Software\\Wine\\AppDefaults\\%s", name );
    if (RegCreateKeyW( HKEY_CURRENT_USER, L"Software\\Wine\\DllOverrides", &std )) return 1;

    check( L"msacm32.dll", TRUE );
    set( std, L"msacm32", L"" );
    check( L"msacm32.dll", FALSE );
    set( std, L"msacm32", L"builtin" );
    check( L"msacm32.dll", TRUE );
    set( std, L"msacm32", NULL );
    set( std, L"*MSACM32", L"" );
    check( L"msacm32.dll", FALSE );
    check( L"avifil32.dll", FALSE );  /* imports msacm32 */
    set( std, L"*MSACM32", NULL );
    check( L"avifil32.dll", TRUE );
    check( L"msacm32.dll", TRUE );

    /* the program's own key is opened when it starts */
    if (GetCommandLineW()[lstrlenW( GetCommandLineW() ) - 1] == '+')
    {
        wcscat( app, L"\\DllOverrides" );
        if (RegOpenKeyW( HKEY_CURRENT_USER, app, &own )) return 1;
        set( own, L"msacm32", L"" );
        check( L"msacm32.dll", FALSE );
        set( std, L"msacm32", L"builtin" );
        check( L"msacm32.dll", FALSE );
        set( own, L"msacm32", L"b" );
        set( std, L"msacm32", L"" );
        check( L"msacm32.dll", TRUE );
        set( own, L"msacm32", NULL );
        check( L"msacm32.dll", FALSE );
        set( std, L"msacm32", NULL );
        check( L"msacm32.dll", TRUE );
        RegCloseKey( own );
    }
    else
    {
        STARTUPINFOW si = { .cb = sizeof(si) };
        PROCESS_INFORMATION pi;
        WCHAR cmd[MAX_PATH + 8];
        DWORD code = 1;

        wsprintfW( cmd, L"\"%s\" +", path );
        wcscat( app, L"\\DllOverrides" );
        if (RegCreateKeyW( HKEY_CURRENT_USER, app, &own )) return 1;
        set( own, L"unrelated", L"native" );
        if (CreateProcessW( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi ))
        {
            WaitForSingleObject( pi.hProcess, 20000 );
            GetExitCodeProcess( pi.hProcess, &code );
            CloseHandle( pi.hThread );
            CloseHandle( pi.hProcess );
        }
        if (code) { printf( "second process: %lu\n", code ); failures++; }
        RegCloseKey( own );
        *wcsrchr( app, '\\' ) = 0;
        RegDeleteTreeW( HKEY_CURRENT_USER, app );
        printf( "%d failures\n", failures );
    }
    RegCloseKey( std );
    return failures;
}
