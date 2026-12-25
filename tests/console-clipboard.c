/* What a console makes of pasted text (the key events a program reads) and what it copies. Run it in a
 * console window; prints to the file or port named on the command line, to compare with Windows. */
#include <windows.h>
#include <stdio.h>

#define CMD_COPY  0xfff0
#define CMD_PASTE 0xfff1
#define CMD_MARK  0xfff2
#define CMD_ALL   0xfff5

static FILE *out;
static HWND win;
static UINT commands[4];  /* copy, paste, mark, select all as this console numbers them */

static void put_text( const WCHAR *text )
{
    HGLOBAL mem = GlobalAlloc( GMEM_MOVEABLE, (lstrlenW( text ) + 1) * sizeof(WCHAR) );
    int i;
    lstrcpyW( GlobalLock( mem ), text ); GlobalUnlock( mem );
    for (i = 0; i < 50 && !OpenClipboard( win ); i++) Sleep( 20 );
    EmptyClipboard(); SetClipboardData( CF_UNICODETEXT, mem ); CloseClipboard();
}
/* the commands by the place of their items in the Edit menu */
static void find_commands(void)
{
    HMENU menu = GetSystemMenu( win, FALSE ), edit = 0;
    int i, n = GetMenuItemCount( menu );
    SendMessageW( win, WM_INITMENUPOPUP, (WPARAM)menu, MAKELONG( 0, TRUE ));
    for (i = 0; i < n && !edit; i++) edit = GetSubMenu( menu, i );
    fprintf( out, "items %d in the edit menu\n", GetMenuItemCount( edit ));
    commands[0] = GetMenuItemID( edit, 1 ); commands[1] = GetMenuItemID( edit, 2 );
    commands[2] = GetMenuItemID( edit, 0 ); commands[3] = GetMenuItemID( edit, 3 );
    if (!edit || commands[0] == ~0u) { commands[0] = CMD_COPY; commands[1] = CMD_PASTE; commands[2] = CMD_MARK; commands[3] = CMD_ALL; }
    /* Wine does not show the menus of another process: its commands are these */
    if (GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "wine_get_version" )) { commands[0] = 0x111; commands[1] = 0x112; commands[2] = 0x110; commands[3] = 0x113; }
    fprintf( out, "commands %x %x %x %x\n", commands[0], commands[1], commands[2], commands[3] );
}
static void paste( const char *name, const WCHAR *text )
{
    HANDLE in = GetStdHandle( STD_INPUT_HANDLE );
    INPUT_RECORD r[64]; DWORD n, i, idle = 0;
    put_text( text );
    FlushConsoleInputBuffer( in );
    fprintf( out, "paste %s\n", name );
    PostMessageW( win, commands[0] >= 0xf000 ? WM_SYSCOMMAND : WM_COMMAND, commands[1], 0 );
    while (idle < 15)
    {
        if (!GetNumberOfConsoleInputEvents( in, &n ) || !n) { Sleep( 30 ); idle++; continue; }
        ReadConsoleInputW( in, r, 64, &n );
        for (i = 0; i < n; i++)
        {
            KEY_EVENT_RECORD *k = &r[i].Event.KeyEvent;
            if (r[i].EventType != KEY_EVENT) continue;
            fprintf( out, " %s vk %02x scan %02x char %04x state %x count %d\n", k->bKeyDown ? "down" : "up  ",
                     k->wVirtualKeyCode, k->wVirtualScanCode, k->uChar.UnicodeChar,
                     (unsigned)k->dwControlKeyState & ~(NUMLOCK_ON | CAPSLOCK_ON | SCROLLLOCK_ON), k->wRepeatCount );
        }
        idle = 0;
    }
}
static void lines( const char *name, const WCHAR *text )
{
    HANDLE in = GetStdHandle( STD_INPUT_HANDLE ); WCHAR buf[200]; DWORD n, i, k;
    put_text( text ); FlushConsoleInputBuffer( in );
    fprintf( out, "lines of %s\n", name );
    PostMessageW( win, commands[0] >= 0xf000 ? WM_SYSCOMMAND : WM_COMMAND, commands[1], 0 );
    Sleep( 500 );  /* and Enter twice, for a console that makes no lines of the text */
    for (k = 0; k < 2; k++)
    {
        INPUT_RECORD r = { KEY_EVENT };
        r.Event.KeyEvent.bKeyDown = TRUE; r.Event.KeyEvent.wRepeatCount = 1; r.Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
        r.Event.KeyEvent.wVirtualScanCode = 0x1c; r.Event.KeyEvent.uChar.UnicodeChar = '\r';
        WriteConsoleInputW( in, &r, 1, &n );
        r.Event.KeyEvent.bKeyDown = FALSE;  /* two of the same would become one that is repeated */
        WriteConsoleInputW( in, &r, 1, &n );
    }
    for (k = 0; k < 2; k++)
    {
        ReadConsoleW( in, buf, 200, &n, NULL );
        fprintf( out, " %lu:", n ); for (i = 0; i < n; i++) fprintf( out, " %x", buf[i] ); fprintf( out, "\n" );
    }
}
static void copy( const char *name, const WCHAR *screen )
{
    HANDLE con = GetStdHandle( STD_OUTPUT_HANDLE ); DWORD n; COORD zero = { 0, 0 }; CONSOLE_SCREEN_BUFFER_INFO info;
    WCHAR *p; int i, last = 0;
    GetConsoleScreenBufferInfo( con, &info );
    FillConsoleOutputCharacterW( con, ' ', info.dwSize.X * info.dwSize.Y, zero, &n );
    SetConsoleCursorPosition( con, zero );
    WriteConsoleW( con, screen, lstrlenW( screen ), &n, NULL );
    put_text( L"nothing" );
    SendMessageW( win, commands[0] >= 0xf000 ? WM_SYSCOMMAND : WM_COMMAND, commands[3], 0 ); Sleep( 200 );
    SendMessageW( win, commands[0] >= 0xf000 ? WM_SYSCOMMAND : WM_COMMAND, commands[0], 0 ); Sleep( 200 );
    for (i = 0; i < 50 && !OpenClipboard( win ); i++) Sleep( 20 );
    fprintf( out, "copy %s:", name );
    if ((p = GetClipboardData( CF_UNICODETEXT )) && (p = GlobalLock( p )))
    {
        for (i = 0; p[i]; i++) if (p[i] != '\r' && p[i] != '\n') last = i + 1;
        for (i = 0; i < last + 4 && p[i]; i++) fprintf( out, " %x", p[i] );
        fprintf( out, " | %d characters after the last\n", lstrlenW( p ) - last );
    }
    else fprintf( out, " no text\n" );
    CloseClipboard();
}
int main( int argc, char **argv )
{
    COORD size = { 40, 25 };
    SMALL_RECT small = { 0, 0, 39, 24 };
    HANDLE con = GetStdHandle( STD_OUTPUT_HANDLE );

    if (!(out = fopen( argc > 1 ? argv[1] : "CON", "w" ))) return 1;
    setvbuf( out, NULL, _IOFBF, 65536 );
    win = GetConsoleWindow();
    SetConsoleWindowInfo( con, TRUE, &small ); SetConsoleScreenBufferSize( con, size );
    find_commands();
    paste( "letters", L"aB1 !" );
    paste( "crlf", L"a\r\nb" );
    paste( "lf", L"a\nb" );
    paste( "cr", L"a\rb" );
    paste( "crcrlf", L"a\r\r\nb" );
    paste( "lflf", L"a\n\nb" );
    paste( "lfcr", L"a\n\rb" );
    paste( "tab, escape, ctrl+c, backspace", L"\t\x1b\x03\x08" );
    paste( "japanese", L"\x3042\x6f22" );
    paste( "accents and a no-break space", L"\xe9\xa0\x20ac" );
    paste( "nothing", L"" );
    lines( "crlf", L"one\r\ntwo\r\n" );
    lines( "lf", L"one\ntwo\n" );
    fflush( out );
    copy( "two lines", L"one\r\ntwo  \r\n\r\n four" );
    copy( "a full line", L"0123456789012345678901234567890123456789next" );
    copy( "nothing", L"" );
    fprintf( out, "end\n" );
    fclose( out );
    return 0;
}
