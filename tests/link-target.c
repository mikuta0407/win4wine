/* Where the shortcut LINK leads to the shell32 that the program runs with: by
 * the file, and after the shell has looked for the target (nothing is written).
 *
 *   link-target.exe LINK...
 *
 * To ask a shell's own shell32, run it in the shell's prefix under the name of
 * the shell's program, which gets that file: xp-explorer.exe, w2k-explorer.exe
 * and ros-explorer.exe (32-bit; the last with C:\ros\comctl32.dll beside it),
 * w7-explorer.exe (64-bit). Set WIN4WINE_EXTERNAL_SHELL=1 and, but for XP,
 * WIN4WINE_SHELL (win2k, win7, reactos). WINEDLLOVERRIDES=shell32=n would also
 * reach Wine's own programs, which then crash.
 *
 * Build: x86_64-w64-mingw32-gcc -municode -O2 -o link-target.exe link-target.c -lole32 -luuid
 * (or i686-w64-mingw32-gcc) */
#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>

static void show( const char *what, IShellLinkW *link, HRESULT hr )
{
    WCHAR path[MAX_PATH] = L"";
    HRESULT got = IShellLinkW_GetPath( link, path, MAX_PATH, NULL, 0 );

    printf( "  %s %08lx: %08lx %ls%s\n", what, hr, got, path,
            GetFileAttributesW( path ) == INVALID_FILE_ATTRIBUTES ? " (not there)" : "" );
}

int wmain( int argc, WCHAR **argv )
{
    int i;

    CoInitialize( NULL );
    for (i = 1; i < argc; i++)
    {
        IShellLinkW *link;
        IPersistFile *file;
        HRESULT hr = CoCreateInstance( &CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link );

        printf( "%ls\n", argv[i] );
        if (hr) { printf( "  no shell link: %08lx\n", hr ); continue; }
        IShellLinkW_QueryInterface( link, &IID_IPersistFile, (void **)&file );
        show( "load   ", link, IPersistFile_Load( file, argv[i], STGM_READ ) );
        show( "resolve", link, IShellLinkW_Resolve( link, NULL, SLR_NO_UI | SLR_NOUPDATE | SLR_NOSEARCH | SLR_NOTRACK ) );
        IPersistFile_Release( file );
        IShellLinkW_Release( link );
    }
    return 0;
}
