/* Prints the time zone that a process finds when it starts: its key, names, biases and dates.
 * With an argument it forgets the remembered search instead, so that the next process searches
 * all zones. For tests/time-zone-lookup.sh, which compares the two. */
#include <windows.h>
#include <stdio.h>

static const char *utf8( const WCHAR *str, char *buffer )
{
    WideCharToMultiByte( CP_UTF8, 0, str, -1, buffer, 400, NULL, NULL );
    return buffer;
}

int main( int argc, char **argv )
{
    DYNAMIC_TIME_ZONE_INFORMATION i;
    const SYSTEMTIME *s = &i.StandardDate, *d = &i.DaylightDate;
    char key[400], std[400], dlt[400];
    DWORD ret;

    (void)argv;
    if (argc > 1)
    {
        ret = RegDeleteKeyValueW( HKEY_LOCAL_MACHINE, L"System\\CurrentControlSet\\Control\\TimeZoneInformation",
                                  L"Win4WineLastZone" );
        return ret && ret != ERROR_FILE_NOT_FOUND;
    }

    memset( &i, 0, sizeof(i) );
    ret = GetDynamicTimeZoneInformation( &i );
    printf( "%lu [%s] [%s] [%s] %ld %ld %ld std %u/%u/%u/%u %u:%02u dlt %u/%u/%u/%u %u:%02u\n", ret,
            utf8( i.TimeZoneKeyName, key ), utf8( i.StandardName, std ), utf8( i.DaylightName, dlt ), i.Bias, i.StandardBias, i.DaylightBias,
            s->wYear, s->wMonth, s->wDay, s->wDayOfWeek, s->wHour, s->wMinute,
            d->wYear, d->wMonth, d->wDay, d->wDayOfWeek, d->wHour, d->wMinute );
    return ret == TIME_ZONE_ID_INVALID;
}
