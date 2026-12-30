/*
 * The name of a drive's file system (Wine patch kernelbase-ntdll-external-shown-file-system): a
 * program is told NTFS as before, with access rights; the name that the shell's drive properties show
 * is Linux's own.
 *
 * Usage: shown-file-system-test.exe [DIRECTORY EXPECTED]...
 *   e.g. C:\ ext4 Z:\dev\shm tmpfs
 */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

#define FileFsWineUnixNameInformation 1000

int wmain( int argc, WCHAR **argv )
{
    NTSTATUS (WINAPI *query)( HANDLE, IO_STATUS_BLOCK *, void *, ULONG, ULONG ) =
        (void *)GetProcAddress( GetModuleHandleW( L"ntdll.dll" ), "NtQueryVolumeInformationFile" );
    WCHAR name[MAX_PATH] = L"";
    DWORD flags = 0;
    int i, failures = 0;

    if (!GetVolumeInformationW( L"C:\\", NULL, 0, NULL, NULL, &flags, name, MAX_PATH ) ||
        lstrcmpW( name, L"NTFS" ) || !(flags & FILE_PERSISTENT_ACLS))
        failures++;
    printf( "a program sees C: as %ls, flags %lx\n", name, flags );

    for (i = 1; i + 1 < argc; i += 2)
    {
        IO_STATUS_BLOCK io = { 0 };
        NTSTATUS status;
        HANDLE dir = CreateFileW( argv[i], 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS, 0 );
        memset( name, 0, sizeof(name) );
        status = query( dir, &io, name, sizeof(name) - sizeof(WCHAR), FileFsWineUnixNameInformation );
        printf( "%ls: %ls (status %lx)\n", argv[i], name, status );
        if (status || lstrcmpW( name, argv[i + 1] )) failures++;
        CloseHandle( dir );
    }
    printf( failures ? "FAIL: %d\n" : "PASS\n", failures );
    return failures != 0;
}
