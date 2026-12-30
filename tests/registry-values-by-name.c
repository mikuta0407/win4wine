/* Reads the values of registry keys by name in all ways: classes, buffer sizes, other case, names that
 * are not there, more keys than are kept, and changes meanwhile, also by another process. Prints what it
 * got, for a comparison of a session's environment (the second value brings all of the key's) with one
 * without WIN4WINE_EXTERNAL_SHELL: tests/registry-values-list.sh WINE registry-values-by-name.exe. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

typedef NTSTATUS (WINAPI *query_value_t)( HANDLE, const UNICODE_STRING *, int, void *, ULONG, ULONG * );
static query_value_t query_value;
static BYTE data[70000], buffer[80000];
#define KEY L"Software\\Win4WineNameTest"

static unsigned int sum( const BYTE *p, ULONG len )
{
    unsigned int s = 5381;
    while (len--) s = s * 33 + *p++;
    return s;
}

static void show( HKEY key, const WCHAR *name, int class, ULONG size )
{
    ULONG len = 0xdead;
    NTSTATUS status;
    UNICODE_STRING str = { wcslen( name ) * sizeof(WCHAR), wcslen( name ) * sizeof(WCHAR), (WCHAR *)name };

    memset( buffer, 0xcc, size + 64 );
    status = query_value( key, &str, class, buffer, size, &len );
    printf( "%u/%d/%lu: %08lx len %lx sum %08x\n", sum( (const BYTE *)name, str.Length ), class, size, status, len, sum( buffer, size + 64 ) );
}

static void value_name( WCHAR *name, int i )
{
    wsprintfW( name, i % 7 ? L"Value %d \x65e5\x672c \x00e9\x0436" : L"%d", i );
    if (!i) *name = 0;
}

static void set( HKEY key, int i, DWORD len )
{
    WCHAR name[64];
    value_name( name, i );
    RegSetValueExW( key, name, 0, i % 12, data, len );
}

static void other_process( const WCHAR *arg )
{
    WCHAR cmd[400], self[300];
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;

    GetModuleFileNameW( NULL, self, 300 );
    wsprintfW( cmd, L"\"%s\" %s", self, arg );
    if (!CreateProcessW( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi )) { printf( "no process\n" ); return; }
    WaitForSingleObject( pi.hProcess, 20000 );
    CloseHandle( pi.hProcess );
    CloseHandle( pi.hThread );
}

int main( int argc, char **argv )
{
    static const ULONG sizes[] = { 0, 4, 8, 12, 14, 16, 20, 24, 40, 60, 100, 300, 70000 };
    HKEY root, key[4], many[40], reader;
    DWORD i, j, c, big;
    WCHAR name[64];

    for (i = 0; i < sizeof(data); i++) data[i] = i * 7 + (i >> 8);
    if (argc > 1)  /* the other process */
    {
        RegOpenKeyW( HKEY_CURRENT_USER, KEY L"\\a", &key[0] );
        if (argv[1][0] == 's') set( key[0], 3, 55 );
        if (argv[1][0] == 'n') RegSetValueExW( key[0], L"new", 0, REG_BINARY, data, 9 );
        if (argv[1][0] == 'd') { value_name( name, 4 ); RegDeleteValueW( key[0], name ); }
        return 0;
    }
    query_value = (query_value_t)(void *)GetProcAddress( GetModuleHandleW( L"ntdll" ), "NtQueryValueKey" );
    RegDeleteTreeW( HKEY_CURRENT_USER, KEY );
    if (RegCreateKeyExW( HKEY_CURRENT_USER, KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &root, NULL )) return 1;
    RegCreateKeyW( root, L"a", &key[0] );  /* fits into one reply */
    RegCreateKeyW( root, L"b", &key[1] );  /* does not, from some value on */
    RegCreateKeyW( root, L"c", &key[2] );  /* the first value is too large */
    RegCreateKeyW( root, L"d", &key[3] );  /* no values */
    for (i = 0; i < 60; i++) set( key[0], i, i % 25 == 24 ? 1000 + i : i % 90 );
    for (i = 0; i < 400; i++) set( key[1], i, i % 50 == 49 ? 9000 + i : i % 90 );
    set( key[2], 0, 60000 ); set( key[2], 1, 7 ); set( key[2], 2, 8 );

    for (big = 0; big < 4; big++) for (c = 0; c < 5; c++)
    {
        printf( "key %lu class %lu\n", big, c );
        for (i = 0; i < 70; i++) { value_name( name, i ); show( key[big], name, c, sizes[12] ); }
        for (j = 0; j < 13; j++) for (i = 0; i < 8; i++) { value_name( name, i * 6 ); show( key[big], name, c, sizes[j] ); }
    }
    printf( "other case and parts of names\n" );
    show( key[0], L"VALUE 1 \x65e5\x672c \x00c9\x0416", 1, 1000 ); show( key[0], L"value 2 \x65e5\x672c \x00e9\x0436", 1, 1000 );
    show( key[0], L"value 2", 1, 1000 ); show( key[0], L"Value 1 \x65e5\x672c \x00e9\x0436 ", 1, 1000 ); show( key[0], L"", 2, 1000 );

    printf( "changes meanwhile\n" );
    for (i = 0; i < 40; i++)
    {
        for (j = 1; j < 7; j++) { value_name( name, j ); show( key[0], name, 2, 1000 ); }
        show( key[0], L"new", 2, 1000 );
        if (i == 3) set( key[0], 6, 77 );
        if (i == 6) other_process( L"s" );
        if (i == 9) other_process( L"n" );
        if (i == 12) other_process( L"d" );
        if (i == 15) { value_name( name, 1 ); RegDeleteValueW( key[0], name ); }
        if (i == 18) { value_name( name, 1 ); RegSetValueExW( key[0], name, 0, REG_SZ, data, 6 ); }
        if (i == 21) RegSetValueExW( key[3], L"other", 0, REG_DWORD, data, 4 );
        if (i == 24) RegDeleteValueW( key[0], L"new" );
    }
    printf( "keys in turn\n" );
    for (i = 0; i < 40; i++)
    {
        wsprintfW( name, L"many%d", i ); RegCreateKeyW( root, name, &many[i] );
        for (j = 0; j < 5; j++) set( many[i], i + j, i );
    }
    for (j = 0; j < 8; j++) for (i = 0; i < 40; i++) { value_name( name, i + j ); show( many[i], name, 2, 200 ); }
    printf( "a long name, and one handle for one key after the other\n" );
    for (i = 0; i < 6; i++)
    {
        WCHAR path[250];
        for (j = 0; j < 200; j++) path[j] = 'a' + (i & 1);
        path[200] = 0;
        RegCreateKeyW( root, path, &reader );
        set( reader, 1, 10 + i % 2 ); set( reader, 2, 20 ); set( reader, 3, 30 );
        RegCloseKey( reader );
        if (i & 2) RegOpenKeyExW( root, path, 0, KEY_READ, &reader );
        else RegCreateKeyExW( root, path, 0, NULL, 0, KEY_READ, NULL, &reader, NULL );
        for (j = 0; j < 6; j++) { value_name( name, j ); show( reader, name, 2, 200 ); }
        RegCloseKey( reader );
        for (j = 0; j < 3; j++) { value_name( name, j ); show( reader, name, 2, 200 ); }
    }
    printf( "bad pointers\n" );
    for (i = 0; i < 4; i++)
    {
        UNICODE_STRING str; ULONG len = 0;
        value_name( name, i + 2 ); RtlInitUnicodeString( &str, name );
        /* the fixed part on the last bytes of a page, the data beyond it */
        {
            BYTE *mem = VirtualAlloc( NULL, 0x2000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE ); DWORD old;
            VirtualProtect( mem + 0x1000, 0x1000, PAGE_NOACCESS, &old );
            printf( "%d\n", query_value( key[0], &str, 2, mem + 0x1000 - 12, 200, &len ) >= 0 );
            VirtualFree( mem, 0, MEM_RELEASE );
        }
        show( key[0], name, 2, 1000 );
    }
    printf( "rights, closed and deleted keys\n" );
    RegOpenKeyExW( root, L"a", 0, KEY_ENUMERATE_SUB_KEYS, &reader );
    for (i = 2; i < 6; i++) { value_name( name, i ); show( reader, name, 1, 1000 ); }
    RegCloseKey( reader );
    for (i = 0; i < 6; i++) { value_name( name, i ); show( key[0], name, 1, 1000 ); }
    RegDeleteTreeW( root, L"a" );
    for (i = 0; i < 6; i++) { value_name( name, i ); show( key[0], name, 1, 1000 ); }
    RegCloseKey( key[0] );
    for (i = 0; i < 6; i++) { value_name( name, i ); show( key[0], name, 1, 1000 ); }
    for (i = 0; i < 40; i++) RegCloseKey( many[i] );
    for (i = 1; i < 4; i++) RegCloseKey( key[i] );
    RegCloseKey( root );
    RegDeleteTreeW( HKEY_CURRENT_USER, KEY );
    return 0;
}
