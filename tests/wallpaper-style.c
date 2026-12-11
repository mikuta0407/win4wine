/* Change the desktop wallpaper's position as Display Properties does, and
 * look at the screen. Usage: wallpaper-style [X Y].
 *
 * Display Properties writes WallpaperStyle and TileWallpaper to
 * HKCU\Control Panel\Desktop and then sets the same picture again with
 * SPI_SETDESKWALLPAPER, without SPIF_SENDCHANGE. The probe does that twice
 * with the configured picture: Center (0), then Stretch (2), and after each
 * it reads the screen pixel at X,Y (default 1020,300: right of a centred
 * 800x600 picture on 1024x600, where no desktop icon sits). Centred, that
 * pixel has the desktop colour; stretched, it is part of the picture. It
 * prints PASS when the pixel changes from the desktop colour to something
 * else, FAIL otherwise, and restores both values and the wallpaper after.
 * Needs a picture narrower than the screen as the wallpaper (XP's Bliss at
 * 800x600, as Wallpaper1.bmp), and nothing in front of the desktop at X,Y.
 * Runs on XP too. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define KEY L"Control Panel\\Desktop"

static WCHAR old_style[16], old_tile[16];

static void get_value( const WCHAR *name, WCHAR *buf, DWORD size )
{
    DWORD type, len = size;
    buf[0] = 0;
    if (RegGetValueW( HKEY_CURRENT_USER, KEY, name, RRF_RT_REG_SZ, &type, buf, &len )) buf[0] = 0;
}

static void set_value( const WCHAR *name, const WCHAR *value )
{
    HKEY key;
    if (RegOpenKeyExW( HKEY_CURRENT_USER, KEY, 0, KEY_SET_VALUE, &key )) return;
    RegSetValueExW( key, name, 0, REG_SZ, (const BYTE *)value, (wcslen( value ) + 1) * sizeof(WCHAR) );
    RegCloseKey( key );
}

static COLORREF apply( const WCHAR *wallpaper, const WCHAR *style, const WCHAR *tile, int x, int y )
{
    HDC hdc;
    COLORREF pixel;

    set_value( L"WallpaperStyle", style );
    set_value( L"TileWallpaper", tile );
    if (!SystemParametersInfoW( SPI_SETDESKWALLPAPER, 0, (void *)wallpaper, SPIF_UPDATEINIFILE ))
        wprintf( L"SPI_SETDESKWALLPAPER failed: %lu\n", GetLastError() );
    Sleep( 2000 );
    hdc = GetDC( 0 );
    pixel = GetPixel( hdc, x, y );
    ReleaseDC( 0, hdc );
    wprintf( L"WallpaperStyle %ls: pixel %d,%d = %06lx\n", style, x, y, (unsigned long)pixel );
    return pixel;
}

int wmain( int argc, WCHAR **argv )
{
    WCHAR wallpaper[MAX_PATH];
    COLORREF background = GetSysColor( COLOR_BACKGROUND ), centred, stretched;
    int x = argc > 2 ? _wtoi( argv[1] ) : 1020, y = argc > 2 ? _wtoi( argv[2] ) : 300;
    BOOL pass;

    if (!SystemParametersInfoW( SPI_GETDESKWALLPAPER, MAX_PATH, wallpaper, 0 ) || !wallpaper[0])
    {
        wprintf( L"FAIL: no wallpaper is set\n" );
        return 1;
    }
    get_value( L"WallpaperStyle", old_style, ARRAYSIZE(old_style) );
    get_value( L"TileWallpaper", old_tile, ARRAYSIZE(old_tile) );
    wprintf( L"wallpaper %ls, WallpaperStyle \"%ls\", TileWallpaper \"%ls\", desktop colour %06lx\n",
             wallpaper, old_style, old_tile, (unsigned long)background );

    centred = apply( wallpaper, L"0", L"0", x, y );
    stretched = apply( wallpaper, L"2", L"0", x, y );

    set_value( L"WallpaperStyle", old_style[0] ? old_style : L"0" );
    set_value( L"TileWallpaper", old_tile[0] ? old_tile : L"0" );
    SystemParametersInfoW( SPI_SETDESKWALLPAPER, 0, wallpaper, SPIF_UPDATEINIFILE );

    pass = centred == background && stretched != background;
    wprintf( L"%ls: centred %ls the desktop colour, stretched %ls\n", pass ? L"PASS" : L"FAIL",
             centred == background ? L"shows" : L"does not show",
             stretched != background ? L"covers it" : L"still shows it" );
    return pass ? 0 : 1;
}
