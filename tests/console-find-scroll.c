/* The console's Scroll and Find: where each key and each search moves the window, the selection, the
 * title and the dialog's controls. Run it in a console window; prints to the file or port named on the
 * command line, to compare with Windows. */
#include <windows.h>
#include <stdio.h>

static FILE *out;
static HWND win, dialog;
static HANDLE con;
static UINT scroll_cmd, find_cmd;
static BOOL (WINAPI *selection_info)( CONSOLE_SELECTION_INFO * );  /* not in Wine */

static void command( UINT id )
{
    PostMessageW( win, id >= 0xf000 ? WM_SYSCOMMAND : WM_COMMAND, id, 0 ); Sleep( 250 );
}
static void state( const char *what )
{
    CONSOLE_SCREEN_BUFFER_INFO info; CONSOLE_SELECTION_INFO sel = { 0 }; WCHAR title[200]; int i;
    GetConsoleScreenBufferInfo( con, &info ); if (selection_info) selection_info( &sel );
    title[0] = 0; GetWindowTextW( win, title, 200 );
    fprintf( out, "%-22s window %d,%d-%d,%d", what, info.srWindow.Left, info.srWindow.Top, info.srWindow.Right, info.srWindow.Bottom );
    if (sel.dwFlags) fprintf( out, " selection %lx %d,%d-%d,%d anchor %d,%d", sel.dwFlags, sel.srSelection.Left, sel.srSelection.Top,
                              sel.srSelection.Right, sel.srSelection.Bottom, sel.dwSelectionAnchor.X, sel.dwSelectionAnchor.Y );
    fprintf( out, " title" );
    for (i = 0; title[i]; i++) fprintf( out, title[i] < 127 ? "%c" : "\\%x", title[i] );
    fprintf( out, "\n" ); fflush( out );
}
static void key( UINT vk, const char *name )
{
    PostMessageW( win, WM_KEYDOWN, vk, 1 | (MapVirtualKeyW( vk, 0 ) << 16) );
    PostMessageW( win, WM_KEYUP, vk, 0xc0000001 | (MapVirtualKeyW( vk, 0 ) << 16) );
    Sleep( 150 ); state( name );
}
static void move_to( int x, int y )
{
    SMALL_RECT r = { x, y, x + 39, y + 24 }; SetConsoleWindowInfo( con, TRUE, &r );
}
static BOOL CALLBACK child( HWND hwnd, LPARAM lp )
{
    WCHAR cls[50], text[100]; RECT r; int i;
    GetClassNameW( hwnd, cls, 50 ); text[0] = 0; SendMessageW( hwnd, WM_GETTEXT, 100, (LPARAM)text );
    GetWindowRect( hwnd, &r ); MapWindowPoints( 0, dialog, (POINT *)&r, 2 );
    fprintf( out, " %ls id %d style %08lx at %ld,%ld size %ldx%ld ", cls, GetDlgCtrlID( hwnd ), GetWindowLongW( hwnd, GWL_STYLE ),
             r.left, r.top, r.right - r.left, r.bottom - r.top );
    for (i = 0; text[i]; i++) fprintf( out, text[i] < 127 ? "%c" : "\\%x", text[i] );
    fprintf( out, "\n" );
    return TRUE;
}
static BOOL CALLBACK owned( HWND hwnd, LPARAM lp )
{
    if (GetWindow( hwnd, GW_OWNER ) != win || !IsWindowVisible( hwnd )) return TRUE;
    dialog = hwnd; return FALSE;
}
static void find( const WCHAR *text, BOOL up, BOOL match, const char *name )
{
    HWND edit = FindWindowExW( dialog, 0, L"Edit", NULL ), b = 0; int n = 0; HWND box[5] = { 0 };
    static int checks[2] = { -1, -1 };
    while ((b = FindWindowExW( dialog, b, L"Button", NULL )))
    {
        LONG type = GetWindowLongW( b, GWL_STYLE ) & 0xf;
        if (type == BS_AUTOCHECKBOX && checks[0] != match) SendMessageW( b, BM_SETCHECK, match, 0 );
        if (type == BS_AUTORADIOBUTTON && n < 2) box[n++] = b;
    }
    if (box[1]) { SendMessageW( box[0], BM_SETCHECK, up, 0 ); SendMessageW( box[1], BM_SETCHECK, !up, 0 ); }
    SendMessageW( edit, WM_SETTEXT, 0, (LPARAM)text );
    SendMessageW( dialog, WM_COMMAND, 1, (LPARAM)GetDlgItem( dialog, 1 )); Sleep( 150 );
    state( name );
}
int main( int argc, char **argv )
{
    COORD size = { 60, 100 }; SMALL_RECT small = { 0, 0, 39, 24 }; HMENU menu, edit = 0; DWORD n; int i; char line[80]; COORD at;
    RECT r;

    if (!(out = fopen( argc > 1 ? argv[1] : "CON", "w" ))) return 1;
    con = GetStdHandle( STD_OUTPUT_HANDLE ); win = GetConsoleWindow();
    selection_info = (void *)GetProcAddress( GetModuleHandleA( "kernel32.dll" ), "GetConsoleSelectionInfo" );
    SetConsoleTitleW( L"T" ); SetConsoleWindowInfo( con, TRUE, &small ); SetConsoleScreenBufferSize( con, size ); SetConsoleWindowInfo( con, TRUE, &small );
    for (i = 0; i < 60; i++) { at.X = 0; at.Y = i; sprintf( line, "line %d%s", i, i % 10 == 5 ? " Apple pie apple" : "" ); WriteConsoleOutputCharacterA( con, line, strlen(line), at, &n ); }
    at.X = 3; at.Y = 50; SetConsoleCursorPosition( con, at );
    menu = GetSystemMenu( win, FALSE ); SendMessageW( win, WM_INITMENUPOPUP, (WPARAM)menu, MAKELONG( 0, TRUE ));
    for (i = 0; i < GetMenuItemCount( menu ) && !edit; i++) edit = GetSubMenu( menu, i );
    scroll_cmd = GetMenuItemID( edit, 4 ); find_cmd = GetMenuItemID( edit, 5 );
    if (!edit || scroll_cmd == ~0u) { scroll_cmd = 0xfff3; find_cmd = 0xfff4; }
    /* Wine does not show the menus of another process: its commands are these */
    if (GetProcAddress( GetModuleHandleA( "ntdll.dll" ), "wine_get_version" )) { scroll_cmd = 0x114; find_cmd = 0x115; }
    fprintf( out, "commands %x %x\n", scroll_cmd, find_cmd ); fflush( out );
    move_to( 10, 40 ); state( "at first" );
    command( scroll_cmd ); state( "scroll" );
    key( VK_UP, "up" ); key( VK_DOWN, "down" ); key( VK_LEFT, "left" ); key( VK_RIGHT, "right" );
    key( VK_PRIOR, "page up" ); key( VK_NEXT, "page down" ); key( VK_HOME, "home" ); key( VK_END, "end" );
    key( VK_HOME, "home again" ); key( VK_SPACE, "space" ); key( 'X', "x" ); key( VK_TAB, "tab" ); key( VK_BACK, "backspace" ); key( VK_F1, "f1" );
    key( VK_RETURN, "enter" ); command( scroll_cmd ); state( "scroll again" ); command( scroll_cmd ); state( "scroll while scrolling" );
    key( VK_ESCAPE, "escape" ); if (!GetNumberOfConsoleInputEvents( GetStdHandle( STD_INPUT_HANDLE ), &n )) n = 99;
    fprintf( out, "%lu events reached the program\n", n );
    move_to( 0, 40 ); command( find_cmd );
    EnumWindows( owned, 0 );
    if (!dialog) { fprintf( out, "no dialog\nend\n" ); return 1; }
    GetWindowRect( dialog, &r ); fprintf( out, "dialog style %08lx ex %08lx size %ldx%ld", GetWindowLongW( dialog, GWL_STYLE ), GetWindowLongW( dialog, GWL_EXSTYLE ), r.right - r.left, r.bottom - r.top );
    { RECT w; GetWindowRect( win, &w ); fprintf( out, " from the console's corner %ld,%ld of %ldx%ld", r.left - w.left, r.top - w.top, w.right - w.left, w.bottom - w.top ); }
    GetClientRect( dialog, &r ); fprintf( out, " client %ldx%ld focus %d enabled console %d\n", r.right, r.bottom,
                                          (int)(GetForegroundWindow() == dialog), IsWindowEnabled( win ));
    EnumChildWindows( dialog, child, 0 );
    state( "find" );
    find( L"line", FALSE, FALSE, "first line" );
    command( find_cmd + 0 ); SendMessageW( dialog, WM_COMMAND, 2, 0 ); Sleep( 200 ); key( VK_ESCAPE, "escape" ); move_to( 0, 40 );
    command( find_cmd ); dialog = 0; EnumWindows( owned, 0 ); if (!dialog) return 1;
    find( L"line", TRUE, FALSE, "last line" );
    SendMessageW( dialog, WM_COMMAND, 2, 0 ); Sleep( 200 ); key( VK_ESCAPE, "escape" ); move_to( 0, 40 );
    command( find_cmd ); dialog = 0; EnumWindows( owned, 0 ); if (!dialog) return 1;
    find( L"apple", FALSE, FALSE, "down apple" ); find( L"apple", FALSE, FALSE, "again" ); find( L"apple", FALSE, FALSE, "again" ); find( L"apple", FALSE, FALSE, "again" );
    find( L"apple", TRUE, FALSE, "up apple" ); find( L"apple", TRUE, FALSE, "again" ); find( L"apple", TRUE, FALSE, "again" ); find( L"apple", TRUE, FALSE, "again" );
    find( L"Apple", FALSE, TRUE, "case Apple" ); find( L"Apple", FALSE, TRUE, "again" );
    find( L"nothing", FALSE, FALSE, "not there" ); find( L"", FALSE, FALSE, "empty" );
    find( L"line 7", FALSE, FALSE, "line 7" ); find( L"line 7", FALSE, FALSE, "again" );
    SendMessageW( dialog, WM_COMMAND, 2, 0 ); Sleep( 200 ); state( "dialog closed" );
    fprintf( out, "dialog there %d\n", IsWindow( dialog )); key( VK_ESCAPE, "escape" );
    command( find_cmd ); dialog = 0; EnumWindows( owned, 0 );
    if (dialog) { WCHAR t[50]; GetWindowTextW( FindWindowExW( dialog, 0, L"Edit", NULL ), t, 50 ); SendMessageW( FindWindowExW( dialog, 0, L"Edit", NULL ), WM_GETTEXT, 50, (LPARAM)t ); fprintf( out, "text the next time: %ls\n", t ); SendMessageW( dialog, WM_COMMAND, 2, 0 ); }
    fprintf( out, "end\n" ); fclose( out );
    return 0;
}
