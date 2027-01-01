/* The Linux home as the Windows profile (w4w shared, Wine patch
 * ntdll-personal-folder-ini): a program that puts the path of AppData together
 * from USERPROFILE, without asking Windows for it, gets to the same folder as
 * with APPDATA, and no AppData is made in the home folder. */
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>

static int failures;

static void ok( int yes, const char *what )
{
    printf( "%s %s\n", yes ? "ok  " : "FAIL", what );
    if (!yes) failures++;
}

static int exists( const WCHAR *path ) { return GetFileAttributesW( path ) != INVALID_FILE_ATTRIBUTES; }

int main(void)
{
    WCHAR profile[MAX_PATH], roaming[MAX_PATH], asked[MAX_PATH], path[MAX_PATH], other[MAX_PATH], name[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE file, find;
    DWORD n;

    GetEnvironmentVariableW( L"USERPROFILE", profile, MAX_PATH );
    GetEnvironmentVariableW( L"APPDATA", roaming, MAX_PATH );
    SHGetFolderPathW( 0, CSIDL_APPDATA, 0, 0, asked );
    printf( "USERPROFILE %ls\nAPPDATA %ls\n", profile, roaming );
    ok( !lstrcmpiW( roaming, asked ), "APPDATA is the shell folder" );

    wsprintfW( path, L"%s\\AppData\\Roaming\\w4w-probe", profile );
    wsprintfW( other, L"%s\\w4w-probe", roaming );
    ok( CreateDirectoryW( path, 0 ), "make a folder by USERPROFILE\\AppData" );
    ok( exists( other ), "it is in APPDATA" );
    wsprintfW( name, L"%s\\a.txt", path );
    file = CreateFileW( name, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0 );
    ok( file != INVALID_HANDLE_VALUE && WriteFile( file, "x", 1, &n, 0 ), "make a file there" );
    CloseHandle( file );
    wsprintfW( name, L"%s\\*.txt", path );
    find = FindFirstFileW( name, &data );
    ok( find != INVALID_HANDLE_VALUE && !lstrcmpW( data.cFileName, L"a.txt" ), "find it by the same path" );
    FindClose( find );
    wsprintfW( name, L"%s\\a.txt", path );
    wsprintfW( path, L"%s\\b.txt", other );
    ok( MoveFileW( name, path ) && exists( path ), "move it between the two paths" );
    DeleteFileW( path );
    wsprintfW( path, L"%s\\appdata\\Roaming\\w4w-probe", profile );
    ok( RemoveDirectoryW( path ) && !exists( other ), "remove the folder" );
    wsprintfW( path, L"%s\\AppData", profile );
    ok( exists( path ), "USERPROFILE\\AppData is there" );
    printf( "%d failures\n", failures );
    return failures;
}
