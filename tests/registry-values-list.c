/* Enumerates the values of a registry key in all ways: classes, buffer sizes, two keys in turn,
 * and changes meanwhile. Prints what it got, for a comparison of a session's environment (values
 * come in lists) with one without WIN4WINE_EXTERNAL_SHELL: tests/registry-values-list.sh. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

typedef NTSTATUS (WINAPI *enum_value_t)( HANDLE, ULONG, int, void *, ULONG, ULONG * );
static enum_value_t enum_value;
static BYTE data[70000], buffer[80000];

static unsigned int sum( const BYTE *p, ULONG len )
{
    unsigned int s = 5381;
    while (len--) s = s * 33 + *p++;
    return s;
}

static NTSTATUS show( HKEY key, ULONG index, int class, ULONG size )
{
    ULONG len = 0xdead;
    NTSTATUS status;

    memset( buffer, 0xcc, sizeof(buffer) );
    status = enum_value( key, index, class, buffer, size, &len );
    printf( "%lu/%d/%lu: %08lx len %lx sum %08x\n", index, class, size, status, len, sum( buffer, size + 16 ) );
    return status;
}

static void set( HKEY key, int i, DWORD len )
{
    WCHAR name[64];

    wsprintfW( name, i % 7 ? L"value %d \x65e5\x672c" : L"%d", i );
    RegSetValueExW( key, i ? name : L"", 0, i % 12, data, len );
}

int main(void)
{
    static const ULONG sizes[] = { 0, 8, 12, 16, 20, 24, 40, 60, 100, 300, 80000 - 16 };
    HKEY root, key[2], reader;
    DWORD i, j, c, len;
    WCHAR name[300];

    enum_value = (enum_value_t)(void *)GetProcAddress( GetModuleHandleW( L"ntdll" ), "NtEnumerateValueKey" );
    for (i = 0; i < sizeof(data); i++) data[i] = i * 7 + (i >> 8);
    RegDeleteTreeW( HKEY_CURRENT_USER, L"Software\\Win4WineListTest" );
    if (RegCreateKeyExW( HKEY_CURRENT_USER, L"Software\\Win4WineListTest", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &root, NULL ))
        return 1;
    RegCreateKeyW( root, L"a", &key[0] );
    RegCreateKeyW( root, L"b", &key[1] );
    for (i = 0; i < 300; i++) set( key[0], i, i % 50 == 49 ? 33000 + i : i % 90 );
    for (i = 0; i < 5; i++) set( key[1], i, i );

    for (c = 0; c < 3; c++)
    {
        printf( "class %lu\n", c );
        for (i = 0; !show( key[0], i, c, sizes[10] ); i++) {}
        for (j = 0; j < 11; j++) for (i = 0; i < 8; i++) show( key[0], i, c, sizes[j] );
    }
    printf( "in turn, backwards, beyond the end\n" );
    for (i = 0; i < 7; i++) { show( key[0], i, 1, 1000 ); show( key[1], i, 1, 1000 ); }
    for (i = 12; i--; ) show( key[0], i, 1, 1000 );
    show( key[1], 0, 1, 1000 ); show( key[1], 1, 1, 1000 ); show( key[1], 5, 1, 1000 ); show( key[1], ~0u, 1, 1000 );

    printf( "changes meanwhile\n" );
    for (i = 0; i < 40; i++)
    {
        show( key[0], i, 1, 1000 );
        if (i == 5) set( key[0], 6, 77 );
        if (i == 10) RegDeleteValueW( key[0], L"value 11 \x65e5\x672c" );
        if (i == 20) set( key[0], 1000, 3 );
        if (i == 30) RegSetValueExW( key[1], L"other", 0, REG_DWORD, data, 4 );
    }
    printf( "RegEnumValue and delete the first\n" );
    for (i = 0; len = 300, !RegEnumValueW( key[1], i, name, &len, NULL, NULL, NULL, NULL ); i++) printf( "%lu %lu %x\n", i, len, sum( (BYTE *)name, len * 2 ) );
    while (len = 300, !RegEnumValueW( key[1], 0, name, &len, NULL, NULL, NULL, NULL ))
    {
        printf( "%lu %x %ld\n", len, sum( (BYTE *)name, len * 2 ), RegDeleteValueW( key[1], name ));
        show( key[1], 1, 1, 1000 );
    }
    printf( "rights, a closed and a deleted key\n" );
    RegOpenKeyExW( root, L"a", 0, KEY_ENUMERATE_SUB_KEYS, &reader );
    show( reader, 0, 1, 1000 ); show( reader, 1, 1, 1000 );
    RegCloseKey( reader );
    show( key[0], 0, 1, 1000 ); show( key[0], 1, 1, 1000 );
    RegDeleteTreeW( root, L"a" );
    show( key[0], 0, 1, 1000 ); show( key[0], 1, 1, 1000 ); show( key[0], 2, 1, 1000 );
    RegCloseKey( key[0] );
    show( key[0], 1, 1, 1000 ); show( key[0], 2, 1, 1000 );
    RegCloseKey( key[1] );
    RegCloseKey( root );
    RegDeleteTreeW( HKEY_CURRENT_USER, L"Software\\Win4WineListTest" );
    printf( "drives %lx\n", GetLogicalDrives() );
    return 0;
}
