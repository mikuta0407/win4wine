/* How a shell link keeps the extra data blocks of its file (IShellLinkDataList):
 * what adding, copying and removing return, and which blocks a saved link has
 * after its target or icon was changed.
 *
 *   link-blocks.exe [OUTPUT]
 *
 * Build: i686-w64-mingw32-gcc -O2 -o link-blocks.exe link-blocks.c -lole32 -luuid */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>

static const GUID IID_datalist = { 0x45e2b4ae, 0xb1c3, 0x11d0, { 0xb9, 0x2f, 0x00, 0xa0, 0xc9, 0x03, 0x12, 0xe1 }};
static FILE *out;
static WCHAR file[MAX_PATH];

static void dump( const char *name )
{
    static BYTE d[65536];
    DWORD size = 0, pos = 76, flags, b, len;
    HANDLE h = CreateFileW( file, GENERIC_READ, 7, NULL, OPEN_EXISTING, 0, 0 );

    ReadFile( h, d, sizeof(d) - 4, &size, NULL );
    CloseHandle( h );
    memset( d + size, 0, 4 );
    flags = *(DWORD *)(d + 20);
    if (flags & 1) pos += 2 + *(WORD *)(d + pos);
    if (flags & 2) pos += *(DWORD *)(d + pos);
    for (b = 4; b <= 0x40; b <<= 1)
        if (flags & b) { len = *(WORD *)(d + pos); pos += 2 + (flags & 0x80 ? len * 2 : len); }
    fprintf( out, "%-14s flags %05lx blocks", name, flags );
    while (pos + 8 <= size && *(DWORD *)(d + pos) >= 8)
    {
        fprintf( out, " %lx:%lu", *(DWORD *)(d + pos + 4), *(DWORD *)(d + pos) );
        pos += *(DWORD *)(d + pos);
    }
    fprintf( out, ", %ld left\n", (long)(size - pos) );
}

static void save( IShellLinkW *link, const char *name )
{
    IPersistFile *pf;
    HRESULT hr;

    IShellLinkW_QueryInterface( link, &IID_IPersistFile, (void **)&pf );
    if ((hr = IPersistFile_Save( pf, file, TRUE ))) fprintf( out, "%s: save %lx\n", name, hr );
    IPersistFile_Release( pf );
    dump( name );
}

static IShellLinkW *load( IShellLinkDataList **list )
{
    IShellLinkW *link;
    IPersistFile *pf;
    HRESULT hr;

    CoCreateInstance( &CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link );
    IShellLinkW_QueryInterface( link, &IID_IPersistFile, (void **)&pf );
    if ((hr = IPersistFile_Load( pf, file, STGM_READWRITE ))) fprintf( out, "load %lx\n", hr );
    IPersistFile_Release( pf );
    IShellLinkW_QueryInterface( link, &IID_datalist, (void **)list );
    return link;
}

int main( int argc, char **argv )
{
    static const DWORD sigs[] = { 0xa0000001, 0xa0000002, 0xa0000003, 0xa0000004, 0xa0000005, 0xa0000007,
                                  0xa0000008, 0xa0000009, 0xa000000b, 0xa000000c, 0x12345678 };
    struct { DATABLOCK_HEADER h; DWORD data[1]; } small = {{ 12, 0xa0000004 }, { 932 }};
    IShellLinkDataList *list;
    IShellLinkW *link;
    void *block;
    unsigned int i;
    HRESULT hr;
    WCHAR cmd[MAX_PATH];

    out = argc > 1 ? fopen( argv[1], "w" ) : stdout;
    CoInitialize( NULL );
    GetTempPathW( MAX_PATH, file );
    wcscat( file, L"blocks.lnk" );
    DeleteFileW( file );
    GetSystemDirectoryW( cmd, MAX_PATH );
    wcscat( cmd, L"\\notepad.exe" );

    CoCreateInstance( &CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link );
    IShellLinkW_SetPath( link, cmd );
    save( link, "new" );
    IShellLinkW_Release( link );

    link = load( &list );
    block = (void *)1;
    hr = IShellLinkDataList_CopyDataBlock( list, 0xa0000004, &block );
    fprintf( out, "copy missing %lx, pointer %d\n", hr, block != NULL );
    fprintf( out, "remove missing %lx\n", IShellLinkDataList_RemoveDataBlock( list, 0xa0000004 ));
    fprintf( out, "add %lx\n", IShellLinkDataList_AddDataBlock( list, &small ));
    small.data[0] = 437;
    fprintf( out, "add again %lx\n", IShellLinkDataList_AddDataBlock( list, &small ));
    hr = IShellLinkDataList_CopyDataBlock( list, 0xa0000004, &block );
    fprintf( out, "copy %lx: %lu\n", hr, hr ? 0 : *(DWORD *)((char *)block + 8) );
    save( link, "added twice" );
    fprintf( out, "remove %lx\n", IShellLinkDataList_RemoveDataBlock( list, 0xa0000004 ));
    save( link, "removed" );
    for (i = 0; i < ARRAYSIZE(sigs); i++)
    {
        DWORD big[197] = { 788, sigs[i] };
        if (sigs[i] == 0xa0000001 || sigs[i] == 0xa0000007)
        {
            strcpy( (char *)(big + 2), "%SystemRoot%\\system32\\notepad.exe" );
            wcscpy( (WCHAR *)((char *)(big + 2) + 260), L"%SystemRoot%\\system32\\notepad.exe" );
        }
        else big[0] = 16;
        if (sigs[i] == 0xa0000005) big[2] = 0x25, big[3] = 0x4b;
        IShellLinkDataList_RemoveDataBlock( list, sigs[i] );
        if ((hr = IShellLinkDataList_AddDataBlock( list, big ))) fprintf( out, "add %lx: %lx\n", sigs[i], hr );
    }
    save( link, "all" );
    IShellLinkDataList_Release( list );
    IShellLinkW_Release( link );

    link = load( &list );
    save( link, "loaded" );
    IShellLinkW_SetDescription( link, L"text" );
    save( link, "description" );
    IShellLinkW_SetIconLocation( link, L"C:\\x.ico", 0 );
    save( link, "icon" );
    wcscpy( wcsrchr( cmd, '\\' ), L"\\cmd.exe" );
    IShellLinkW_SetPath( link, cmd );
    save( link, "path" );
    IShellLinkDataList_Release( list );
    IShellLinkW_Release( link );
    DeleteFileW( file );
    return 0;
}
