/* ScrollConsoleScreenBuffer with regions that reach beyond the screen buffer, which it clips
 * (learn.microsoft.com/windows/console/scrollconsolescreenbuffer, Remarks). XP's cmd.exe clears
 * the screen so: "cls" scrolls the whole buffer up by its own height
 * (learn.microsoft.com/windows/console/clearing-the-screen, example 2).
 *
 *   console-scroll-test.exe       PASS or FAIL per case; exit code 0 when all pass
 */
#include <windows.h>
#include <stdio.h>

static HANDLE con;
static COORD size;
static int failures;

static WCHAR content( int x, int y ) { return 'A' + (x + 7 * y) % 26; }

static void reset( void )
{
    COORD c = { 0, 0 };
    DWORD n;

    FillConsoleOutputCharacterW( con, ' ', size.X * size.Y, c, &n );
    for (c.Y = 0; c.Y < size.Y; c.Y++)
        for (c.X = 0; c.X < min( size.X, 26 ); c.X++)
            FillConsoleOutputCharacterW( con, content( c.X, c.Y ), 1, c, &n );
}

/* The cells from column 26 on stay blank, to keep the setup short. */
static WCHAR before( int x, int y ) { return x < 26 ? content( x, y ) : ' '; }

static void check( const char *name, SMALL_RECT scroll, const SMALL_RECT *clip, int to_x, int to_y )
{
    CHAR_INFO fill = { .Char.UnicodeChar = '#', .Attributes = 0x1e };
    COORD origin = { to_x, to_y }, c;
    WCHAR *line = malloc( size.X * sizeof(*line) );
    int bad = 0, bad_x = 0, bad_y = 0;
    WCHAR got = 0, want = 0;
    DWORD n, error;
    BOOL ret;

    reset();
    SetLastError( 0 );
    ret = ScrollConsoleScreenBufferW( con, &scroll, clip, origin, &fill );
    error = GetLastError();
    for (c.X = c.Y = 0; c.Y < size.Y; c.Y++)
    {
        ReadConsoleOutputCharacterW( con, line, size.X, c, &n );
        for (int x = 0; x < size.X; x++)
        {
            int y = c.Y, from_x = x - to_x + scroll.Left, from_y = y - to_y + scroll.Top;
            BOOL inside = !clip || (x >= clip->Left && x <= clip->Right && y >= clip->Top && y <= clip->Bottom);
            WCHAR expect = before( x, y );

            if (inside && from_x >= max( scroll.Left, 0 ) && from_x <= min( scroll.Right, size.X - 1 ) &&
                from_y >= max( scroll.Top, 0 ) && from_y <= min( scroll.Bottom, size.Y - 1 ))
                expect = before( from_x, from_y );
            else if (inside && x >= scroll.Left && x <= scroll.Right && y >= scroll.Top && y <= scroll.Bottom)
                expect = '#';
            if (line[x] != expect && !bad++) { bad_x = x; bad_y = y; got = line[x]; want = expect; }
        }
    }
    free( line );
    if (ret && !bad) printf( "PASS %s\n", name );
    else
    {
        printf( "FAIL %s: returned %d, error %lu, %d wrong cells", name, ret, error, bad );
        if (bad) printf( ", the first at %d,%d: '%c' instead of '%c'", bad_x, bad_y, got, want );
        printf( "\n" );
        failures++;
    }
}

int main( void )
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    SMALL_RECT all, past, part = { 2, 3, 12, 9 }, clip = { 1, 1, 20, 12 }, corner = { -4, -3, 10, 8 };
    int w, h;

    /* A console window of our own, also when started from a Unix shell. */
    FreeConsole();
    AllocConsole();
    con = CreateConsoleScreenBuffer( GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                     CONSOLE_TEXTMODE_BUFFER, NULL );
    if (con == INVALID_HANDLE_VALUE || !GetConsoleScreenBufferInfo( con, &info ))
    {
        printf( "FAIL no console screen buffer: %lu\n", GetLastError() );
        return 2;
    }
    /* shown, so that the window draws each result */
    SetConsoleActiveScreenBuffer( con );
    size = info.dwSize;
    w = size.X;
    h = size.Y;
    printf( "buffer %dx%d\n", w, h );

    all  = (SMALL_RECT){ 0, 0, w - 1, h - 1 };
    past = (SMALL_RECT){ 0, 0, w, h };
    check( "cls: the whole buffer up by its height", all, NULL, 0, -h );
    check( "cls as Microsoft's example has it, one cell past the edges", past, NULL, 0, -h );
    check( "the whole buffer left by its width", all, NULL, -w, 0 );
    check( "the whole buffer down by its height", all, NULL, 0, h );
    check( "the whole buffer right by its width", all, NULL, w, 0 );
    check( "up by three lines", all, NULL, 0, -3 );
    check( "down by three lines", all, NULL, 0, 3 );
    check( "left and up", all, NULL, -5, -2 );
    check( "a part beyond the top left corner", part, NULL, -3, -2 );
    check( "a part beyond the bottom right corner", part, NULL, w - 4, h - 3 );
    check( "a part out of the clip rectangle, up", part, &clip, 2, -40 );
    check( "a part that starts before the buffer", corner, NULL, 3, 4 );
    check( "a part inside the buffer", part, NULL, 5, 5 );
    printf( failures ? "FAIL %d\n" : "PASS all\n", failures );
    return failures != 0;
}
