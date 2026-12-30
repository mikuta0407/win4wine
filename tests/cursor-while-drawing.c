/* Drawing and SetCursor with the cursor there is already.
 *
 * 1. A program that draws, sets the same cursor and then works without
 *    waiting for messages: the drawing is on the screen at once.
 * 2. The same with a paint still to come: the window is not shown half
 *    painted, and is once it has painted.
 *
 * The screen is read by a second process, this program with an argument,
 * as reading it here would show the drawing. Exit 0 when both hold.
 *
 *   cursor-while-drawing-test.exe
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static HANDLE ask, answer;
static COLORREF *shared;

static int reader(void)
{
    POINT pt;
    HDC screen = GetDC( 0 );
    ask = OpenEventA( EVENT_ALL_ACCESS, FALSE, "w4w-cursor-ask" );
    answer = OpenEventA( EVENT_ALL_ACCESS, FALSE, "w4w-cursor-answer" );
    shared = MapViewOfFile( OpenFileMappingA( FILE_MAP_ALL_ACCESS, FALSE, "w4w-cursor-map" ), FILE_MAP_ALL_ACCESS, 0, 0, 0 );
    if (!shared) return 3;
    SetEvent( answer );
    while (WaitForSingleObject( ask, 20000 ) == WAIT_OBJECT_0)
    {
        pt.x = shared[1];
        pt.y = shared[2];
        shared[0] = GetPixel( screen, pt.x, pt.y );
        SetEvent( answer );
    }
    return 0;
}

static COLORREF on_screen( HWND hwnd )
{
    RECT r;
    GetWindowRect( hwnd, &r );
    shared[1] = (r.left + r.right) / 2;
    shared[2] = (r.top + r.bottom) / 2;
    SetEvent( ask );
    WaitForSingleObject( answer, 5000 );
    return shared[0];
}

static void work( DWORD ms )
{
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms) ;
}

static LRESULT CALLBACK proc( HWND hwnd, UINT msg, WPARAM wp, LPARAM lp )
{
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcA( hwnd, msg, wp, lp );
}

static void fill( HWND hwnd, HDC dc, COLORREF color )
{
    RECT r;
    HBRUSH brush = CreateSolidBrush( color );
    GetClientRect( hwnd, &r );
    FillRect( dc, &r, brush );
    DeleteObject( brush );
}

static void pump( DWORD ms )
{
    MSG msg;
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms)
    {
        while (PeekMessageA( &msg, 0, 0, 0, PM_REMOVE )) DispatchMessageA( &msg );
        MsgWaitForMultipleObjects( 0, NULL, FALSE, 10, QS_ALLINPUT );
    }
}

int main( int argc, char **argv )
{
    WNDCLASSA wc = {0};
    STARTUPINFOA si = {.cb = sizeof(si)};
    PROCESS_INFORMATION pi;
    char path[MAX_PATH + 4];
    COLORREF seen;
    HCURSOR cursor = LoadCursorA( NULL, (LPCSTR)IDC_ARROW );
    HWND hwnd;
    HDC dc;
    int failed = 0, round;

    (void)argv;
    if (argc > 1) return reader();
    ask = CreateEventA( NULL, FALSE, FALSE, "w4w-cursor-ask" );
    answer = CreateEventA( NULL, FALSE, FALSE, "w4w-cursor-answer" );
    shared = MapViewOfFile( CreateFileMappingA( INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, "w4w-cursor-map" ),
                            FILE_MAP_ALL_ACCESS, 0, 0, 0 );
    GetModuleFileNameA( NULL, path, MAX_PATH );
    strcat( path, " r" );
    if (!CreateProcessA( NULL, path, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi )) return 2;
    if (WaitForSingleObject( answer, 10000 )) return 2;

    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleA( NULL );
    wc.hCursor = cursor;
    wc.lpszClassName = "w4wcursordraw";
    RegisterClassA( &wc );
    hwnd = CreateWindowExA( WS_EX_TOPMOST, wc.lpszClassName, "cursor", WS_POPUP | WS_VISIBLE, 60, 60, 300, 200, 0, 0,
                            wc.hInstance, NULL );
    dc = GetDC( hwnd );
    fill( hwnd, dc, RGB( 255, 255, 255 ) );
    ValidateRect( hwnd, NULL );
    pump( 600 );
    SetCursor( cursor );
    for (round = 0; round < 5; round++)
    {
        COLORREF color = RGB( 0, 40 * round, 200 );
        ValidateRect( hwnd, NULL );
        pump( 60 );
        fill( hwnd, dc, color );
        SetCursor( cursor );
        work( 30 ); /* less than the 50 ms after which any drawing is shown */
        seen = on_screen( hwnd );
        if (seen != color) failed++;
        printf( "drawn, then the same cursor: %06lx on the screen, %06lx drawn%s\n", seen, color, seen == color ? "" : " FAIL" );

        InvalidateRect( hwnd, NULL, FALSE );
        fill( hwnd, dc, RGB( 200, 0, 0 ) );
        SetCursor( cursor );
        seen = on_screen( hwnd );
        if (seen != color) failed++;
        printf( "half painted: %06lx on the screen, %06lx before%s\n", seen, color, seen == color ? "" : " FAIL" );
        fill( hwnd, dc, RGB( 0, 200, 0 ) );
        ValidateRect( hwnd, NULL );
        SetCursor( cursor );
        work( 30 );
        seen = on_screen( hwnd );
        if (seen != RGB( 0, 200, 0 )) failed++;
        printf( "painted: %06lx on the screen%s\n", seen, seen == RGB( 0, 200, 0 ) ? "" : " FAIL" );
    }
    TerminateProcess( pi.hProcess, 0 );
    printf( "%s\n", failed ? "FAIL" : "PASS" );
    return failed != 0;
}
