/* Whether a thread has a token: ntdll answers that itself while it surely has none. Tokens from the
 * thread itself, by its pseudo and a real handle, from another thread, from another process and from a
 * pipe's client have to be seen, each in a process of its own. PASS/FAIL. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static int failures;
static HANDLE imp;  /* an impersonation token */
static HANDLE start, given, seen;

static void has( BOOL expect, const char *what )
{
    HANDLE token = 0;
    BOOL ret = OpenThreadToken( GetCurrentThread(), TOKEN_QUERY, TRUE, &token );
    DWORD err = GetLastError();
    BOOL ok = expect ? ret : (!ret && err == ERROR_NO_TOKEN);
    printf( "%s %s (%d, error %lu)\n", ok ? "PASS" : "FAIL", what, ret, ret ? 0 : err );
    if (!ok) failures++;
    if (ret) CloseHandle( token );
}
static DWORD WINAPI waits( void *arg )
{
    has( FALSE, "another thread, before" );
    SetEvent( start ); WaitForSingleObject( given, 20000 );
    has( TRUE, arg );
    SetEvent( seen );
    return 0;
}
static DWORD WINAPI client( void *arg )
{
    HANDLE pipe = CreateFileA( "\\\\.\\pipe\\w4w-token", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                               SECURITY_SQOS_PRESENT | SECURITY_IMPERSONATION, NULL );
    DWORD n; char c = 'x';
    WriteFile( pipe, &c, 1, &n, NULL );
    WaitForSingleObject( seen, 20000 );
    CloseHandle( pipe );
    return 0;
}
int main( int argc, char **argv )
{
    HANDLE process, thread, real;
    DWORD id, n; char c, self[MAX_PATH], cmd[400];
    int i;

    setvbuf( stdout, NULL, _IONBF, 0 );
    GetModuleFileNameA( NULL, self, sizeof(self) );
    if (argc == 1)
    {
        for (i = 1; i <= 5; i++)
        {
            STARTUPINFOA si = { sizeof(si) }; PROCESS_INFORMATION pi; DWORD code = 1;
            sprintf( cmd, "\"%s\" %d", self, i );
            CreateProcessA( NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi );
            WaitForSingleObject( pi.hProcess, 30000 ); GetExitCodeProcess( pi.hProcess, &code ); failures += code;
        }
        printf( "%d failures\n", failures );
        return failures;
    }
    OpenProcessToken( GetCurrentProcess(), TOKEN_ALL_ACCESS, &process );
    DuplicateTokenEx( process, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenImpersonation, &imp );
    if (argc == 3)  /* the other process: give the thread a token */
    {
        real = OpenThread( THREAD_ALL_ACCESS, FALSE, atoi( argv[2] ));
        return !SetThreadToken( &real, imp );
    }
    start = CreateEventA( NULL, FALSE, FALSE, NULL ); given = CreateEventA( NULL, FALSE, FALSE, NULL ); seen = CreateEventA( NULL, FALSE, FALSE, NULL );
    has( FALSE, "at first" );
    switch (atoi( argv[1] ))
    {
    case 1:
        ImpersonateSelf( SecurityImpersonation ); has( TRUE, "ImpersonateSelf" );
        RevertToSelf(); has( FALSE, "RevertToSelf" );
        SetThreadToken( NULL, imp ); has( TRUE, "SetThreadToken" );
        SetThreadToken( NULL, NULL ); has( FALSE, "SetThreadToken without one" );
        break;
    case 2:
        DuplicateHandle( GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &real, 0, FALSE, DUPLICATE_SAME_ACCESS );
        SetThreadToken( &real, imp ); has( TRUE, "SetThreadToken with a real handle" );
        SetThreadToken( &real, NULL ); has( FALSE, "none with a real handle" );
        break;
    case 3:
        thread = CreateThread( NULL, 0, waits, "from another thread", 0, &id );
        WaitForSingleObject( start, 20000 ); SetThreadToken( &thread, imp ); SetEvent( given );
        WaitForSingleObject( thread, 20000 ); has( FALSE, "the thread that gave it" );
        break;
    case 4:
        thread = CreateThread( NULL, 0, waits, "from another process", 0, &id );
        WaitForSingleObject( start, 20000 );
        {
            STARTUPINFOA si = { sizeof(si) }; PROCESS_INFORMATION pi; DWORD code = 1;
            sprintf( cmd, "\"%s\" give %lu", self, id );
            CreateProcessA( NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi );
            WaitForSingleObject( pi.hProcess, 20000 ); GetExitCodeProcess( pi.hProcess, &code );
            if (code) printf( "FAIL the other process could not\n" ), failures++;
        }
        SetEvent( given ); WaitForSingleObject( thread, 20000 );
        break;
    case 5:
        real = CreateNamedPipeA( "\\\\.\\pipe\\w4w-token", PIPE_ACCESS_DUPLEX, 0, 1, 100, 100, 0, NULL );
        thread = CreateThread( NULL, 0, client, NULL, 0, &id );
        ConnectNamedPipe( real, NULL ); ReadFile( real, &c, 1, &n, NULL );
        has( FALSE, "a pipe, before" );
        ImpersonateNamedPipeClient( real ); has( TRUE, "ImpersonateNamedPipeClient" );
        RevertToSelf(); has( FALSE, "RevertToSelf after it" );
        SetEvent( seen ); WaitForSingleObject( thread, 20000 );
        break;
    }
    return failures;
}
