/* Changes of the registry reach system.reg within the 30 s after which the
 * server saves, also below a key that was created by its full path
 * (NtCreateKey without a parent handle), which was never saved; and such a
 * creation is notified to who watches the parent.
 *
 *   registry-saved-test.exe      at most 70 s; exit 0 when all is saved
 */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <stdlib.h>

static NTSTATUS (WINAPI *pNtCreateKey)( HANDLE *, ACCESS_MASK, OBJECT_ATTRIBUTES *, ULONG, UNICODE_STRING *, ULONG, ULONG * );
static char file_name[MAX_PATH * 2];

/* whether TEXT is in system.reg */
static int in_file( const char *text )
{
    HANDLE file = CreateFileA( file_name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, 0, 0 );
    DWORD size, got = 0;
    char *data;
    int found;

    if (file == INVALID_HANDLE_VALUE) return -1;
    size = GetFileSize( file, NULL );
    data = calloc( 1, size + 1 );
    ReadFile( file, data, size, &got, NULL );
    CloseHandle( file );
    found = got && strstr( data, text ) != NULL;
    free( data );
    return found;
}

static int wait_for( const char *text, int wanted )
{
    int i;
    for (i = 0; i < 70; i++)
    {
        if (in_file( text ) == wanted) return 1;
        Sleep( 500 );
    }
    return 0;
}

static int check( int ok, const char *what )
{
    printf( "%s: %s\n", ok ? "ok" : "FAIL", what );
    fflush( stdout );
    return !ok;
}

int main(void)
{
    static WCHAR path[] = L"\\Registry\\Machine\\Software\\w4w-saved-test";
    UNICODE_STRING name = { sizeof(path) - sizeof(WCHAR), sizeof(path), path };
    OBJECT_ATTRIBUTES attr = { .Length = sizeof(attr), .ObjectName = &name, .Attributes = OBJ_CASE_INSENSITIVE };
    HKEY software, key, child;
    char mark[64], line[64];
    HANDLE event = CreateEventA( NULL, FALSE, FALSE, NULL ), created;
    const char *dir = getenv( "WINEPREFIX" );
    DWORD value = 1;
    NTSTATUS status;
    int failed = 0;

    if (dir) snprintf( file_name, sizeof(file_name), "\\\\?\\unix%s/system.reg", dir );
    if (!dir || in_file( "WINE REGISTRY" ) != 1)
    {
        printf( "no system.reg at %s\n", file_name );
        return 2;
    }
    pNtCreateKey = (void *)GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "NtCreateKey" );
    if (RegOpenKeyExA( HKEY_LOCAL_MACHINE, "Software", 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, &software )) return 2;
    RegDeleteKeyA( software, "w4w-saved-test\\child" );
    RegDeleteKeyA( software, "w4w-saved-test" );
    /* just after a save, so that nothing else has the file written: the server
     * also wrote everything once, 30 s after its start */
    sprintf( mark, "w4w-saved-mark-%lu", GetTickCount() );
    sprintf( line, "%s]", mark );
    RegCreateKeyExA( software, mark, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &key, NULL );
    RegCloseKey( key );
    failed += check( wait_for( line, 1 ), "an ordinary key is saved" );
    RegNotifyChangeKeyValue( software, FALSE, REG_NOTIFY_CHANGE_NAME, event, TRUE );
    status = pNtCreateKey( &created, KEY_ALL_ACCESS | KEY_WOW64_64KEY, &attr, 0, NULL, 0, NULL );
    failed += check( !status, "created by its full path" );
    failed += check( WaitForSingleObject( event, 1000 ) == WAIT_OBJECT_0, "the creation is notified" );
    key = (HKEY)created;
    RegCreateKeyExA( key, "child", 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &child, NULL );
    RegSetValueExA( child, "value", 0, REG_DWORD, (BYTE *)&value, sizeof(value) );
    RegCloseKey( child );
    failed += check( wait_for( "w4w-saved-test\\\\child]", 1 ), "a key below it is saved" );
    RegDeleteKeyExA( key, "child", KEY_WOW64_64KEY, 0 );
    RegCloseKey( key );
    RegDeleteKeyExA( software, mark, KEY_WOW64_64KEY, 0 );
    RegDeleteKeyExA( software, "w4w-saved-test", KEY_WOW64_64KEY, 0 );
    printf( "%s\n", failed ? "FAIL" : "PASS" );
    return failed != 0;
}
