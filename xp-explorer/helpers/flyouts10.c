/* Windows 10's panels of the clock, the volume and the network (win4wine), a
 * part of startscreen.exe.
 *
 * The real ones are of ShellExperienceHost.exe, a program of the Windows Runtime,
 * which does not run in Wine. Explorer asks the immersive shell to show them;
 * Wine's dcomp.dll has that class (trayflyouts.c) and passes it on to here.
 * These are written for win4wine, with the measures, the colours and the
 * behaviour of the first Windows 10 (build 10240). */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <windowsx.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <netlistmgr.h>
#include <wlanapi.h>
#include <shellapi.h>
#include <stdlib.h>
#include <wchar.h>

#include "startscreen.h"
#include "canvas10.h"

DEFINE_GUID(CLSID_Enumerator, 0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);
DEFINE_GUID(IID_Enumerator, 0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(IID_EndpointVolume, 0x5cdf2c82, 0x841e, 0x4546, 0x97, 0x22, 0x0c, 0xf7, 0x40, 0x78, 0x22, 0x9a);
DEFINE_GUID(IID_VolumeCallback, 0x657804fa, 0xd6ad, 0x4496, 0x8a, 0x60, 0x35, 0x27, 0x52, 0xaf, 0x4f, 0x89);
DEFINE_GUID(CLSID_ListManager, 0xdcb00c01, 0x570f, 0x4a9b, 0x8d, 0x69, 0x19, 0x9f, 0xdb, 0xa5, 0x72, 0x3b);
DEFINE_GUID(IID_ListManager, 0xdcb00000, 0x570f, 0x4a9b, 0x8d, 0x69, 0x19, 0x9f, 0xdb, 0xa5, 0x72, 0x3b);
static const PROPERTYKEY friendly_name = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};

enum { CLOCK = 1, VOLUME, NETWORK }; /* as trayflyouts.c */
enum { WIDTH = 360, CLOCK_HEIGHT = 500, EXTRA_HEIGHT = 92, VOLUME_HEIGHT = 84, NETWORK_HEIGHT = 568, NETWORK_ROW = 56 };
enum { TIMER_CLOCK = 1, TIMER_MOVE, TIMER_NETWORK };
enum { WM_VOLUME = WM_APP + 1, WM_NETWORKS };
enum { SEGOE_UP = 0xe70e, SEGOE_DOWN = 0xe70d, SEGOE_MUTE = 0xe74f, SEGOE_VOLUME = 0xe992, SEGOE_WIRED = 0xe839 };

/* what is under the mouse */
enum part { NOWHERE, DATE_LINK, SETTINGS_LINK, TITLE, UP, DOWN, CELL, SPEAKER, SLIDER, CONNECTION };
enum view { DAYS, MONTHS, YEARS };

struct network { WCHAR name[128]; BOOL wireless, secured, internet; int quality; };
struct networks { int count; struct network list[8]; };

static HWND flyout;
static HFONT font_time, font_extra, font_date, font_bold, font_title, font_week, font_week_day, font_number, font_symbols, font_arrows;
static int kind, last_kind, slide, hot_index;
static enum part hot;
static BOOL glass, tracking;
static DWORD closed_at;
static COLORREF accent, light;

/* the clock's */
static enum view view;
static int year, month;        /* that the days or the months start with; the first year of the years */
static SYSTEMTIME today, chosen;
static WCHAR extra_name[2][64], extra_zone[2][128];
static int extra_count;

/* the volume's */
static IAudioEndpointVolume *endpoint;
static WCHAR device_name[256];
static int volume;
static BOOL muted;

static struct networks networks;
static volatile LONG reading;

/* ---- what they draw with ---- */

/* The window has a line more to the left and above, the edge */
static RECT area(int left, int top, int width, int height)
{
    RECT rect = {1 + px(left), 1 + px(top + slide), 1 + px(left + width), 1 + px(top + slide + height)};
    return rect;
}

static BOOL inside(int left, int top, int width, int height, POINT point)
{
    RECT rect = area(left, top, width, height);
    return PtInRect(&rect, point);
}

/* TOP is the top of the line of text, as the fonts have it */
static void text_at(HFONT with, COLORREF color, int alpha, const WCHAR *string, int left, int top)
{
    write_text(with, color, alpha, string, area(left, top, WIDTH - left - 8, 80), DT_LEFT | DT_TOP | DT_END_ELLIPSIS, NULL);
}

static void centered(HFONT with, COLORREF color, int alpha, const WCHAR *string, RECT rect)
{
    write_text(with, color, alpha, string, rect, DT_CENTER | DT_VCENTER, NULL);
}

static void symbol(HFONT with, int alpha, WCHAR code, int left, int top, int size)
{
    WCHAR string[2] = {code, 0};
    centered(with, RGB(255, 255, 255), alpha, string, area(left, top, size, size));
}

static void frame(RECT rect, COLORREF color, int alpha, int thick)
{
    RECT sides[4] = {{rect.left, rect.top, rect.right, rect.top + thick}, {rect.left, rect.bottom - thick, rect.right, rect.bottom},
                     {rect.left, rect.top + thick, rect.left + thick, rect.bottom - thick},
                     {rect.right - thick, rect.top + thick, rect.right, rect.bottom - thick}};
    for (int i = 0; i < 4; i++) shade(&sides[i], solid(color), alpha, NULL);
}

static void link_at(const WCHAR *string, int left, int top, enum part part)
{
    if (hot == part) text_at(font_date, RGB(255, 255, 255), 153, string, left, top);
    else text_at(font_date, light, 255, string, left, top);
}

/* ---- the clock ---- */

enum { CELL_X = 13, CELL_Y = 193, MONTH_Y = 155 };

static int days_in(int y, int m)
{
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : days[m - 1];
}

static int week_day(int y, int m, int d) /* 0: Sunday */
{
    static const int shift[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + shift[m - 1] + d) % 7;
}

static int first_week_day(void) /* 0: Sunday */
{
    WCHAR value[4] = L"6";
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, value, ARRAYSIZE(value));
    return (value[0] - '0' + 1) % 7;
}

static void step_month(int *y, int *m, int by)
{
    int count = *y * 12 + *m - 1 + by;
    count = max(1601 * 12, min(count, 9999 * 12 + 11));
    *y = count / 12, *m = count % 12 + 1;
}

/* The day of the cell INDEX, of 42 */
static SYSTEMTIME cell_day(int index)
{
    SYSTEMTIME day = {.wYear = year, .wMonth = month};
    int d = index + 1 - (week_day(year, month, 1) - first_week_day() + 7) % 7, y = year, m = month;

    if (d < 1) { step_month(&y, &m, -1); d += days_in(y, m); }
    else if (d > days_in(y, m)) { d -= days_in(y, m); step_month(&y, &m, 1); }
    day.wYear = y, day.wMonth = m, day.wDay = d, day.wDayOfWeek = week_day(y, m, d);
    return day;
}

static BOOL same_day(const SYSTEMTIME *a, const SYSTEMTIME *b)
{
    return a->wYear == b->wYear && a->wMonth == b->wMonth && a->wDay == b->wDay;
}

/* In the rows of the months and the years, today's is in the first column: the
 * first row that has the month Y and M, or the year Y */
static void months_from(int y, int m)
{
    int count = y * 12 + m - 1;
    count -= ((count - (today.wYear * 12 + today.wMonth - 1)) % 4 + 4) % 4;
    year = 0, month = 1;
    step_month(&year, &month, count);
}

static void years_from(int y)
{
    year = y - ((y - today.wYear) % 4 + 4) % 4;
}

/* The year or the ten years that most of the cells have */
static int shown_year(void)
{
    int first = year * 12 + month - 1, next = (year + 1) * 12 - first;
    return next >= 8 ? year : year + 1;
}

static int shown_decade(void)
{
    int decade = year - year % 10;
    return decade + 10 - year >= 6 ? decade : decade + 10;
}

static void read_extra_clocks(void)
{
    extra_count = 0;
    for (int i = 0; i < 2; i++)
    {
        WCHAR key[80];
        DWORD on = 0, size = sizeof(on);
        wsprintfW(key, L"Control Panel\\TimeDate\\AdditionalClocks\\%d", i + 1);
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"Enable", RRF_RT_REG_DWORD, NULL, &on, &size) || !on) continue;
        size = sizeof(extra_zone[0]);
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"TzRegKeyName", RRF_RT_REG_SZ, NULL, extra_zone[extra_count], &size)) continue;
        size = sizeof(extra_name[0]);
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"DisplayName", RRF_RT_REG_SZ, NULL, extra_name[extra_count], &size))
            extra_name[extra_count][0] = 0;
        extra_count++;
    }
}

static BOOL time_there(const WCHAR *zone, const SYSTEMTIME *utc, SYSTEMTIME *there)
{
    DYNAMIC_TIME_ZONE_INFORMATION dynamic = {0};
    TIME_ZONE_INFORMATION info;
    HKEY key;
    WCHAR path[256];
    struct { LONG bias, standard_bias, daylight_bias; SYSTEMTIME standard, daylight; } tzi;
    DWORD size = sizeof(tzi);

    lstrcpynW(dynamic.TimeZoneKeyName, zone, ARRAYSIZE(dynamic.TimeZoneKeyName));
    lstrcpyW(path, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\");
    lstrcpynW(path + lstrlenW(path), zone, ARRAYSIZE(path) - lstrlenW(path));
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key)) return FALSE;
    size = RegQueryValueExW(key, L"TZI", NULL, NULL, (BYTE *)&tzi, &size) ? 0 : size;
    RegCloseKey(key);
    if (size != sizeof(tzi)) return FALSE;
    if (!GetTimeZoneInformationForYear(utc->wYear, &dynamic, &info))
    {
        memset(&info, 0, sizeof(info));
        info.Bias = tzi.bias, info.StandardBias = tzi.standard_bias, info.DaylightBias = tzi.daylight_bias;
        info.StandardDate = tzi.standard, info.DaylightDate = tzi.daylight;
    }
    return SystemTimeToTzSpecificLocalTime(&info, utc, there);
}

static int extra_height(void)
{
    return extra_count * EXTRA_HEIGHT;
}

static void paint_days(int top)
{
    WCHAR string[80];
    int first = first_week_day();

    for (int i = 0; i < 7; i++)
    {
        /* LOCALE_SSHORTESTDAYNAME1 is Monday's */
        GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTESTDAYNAME1 + (first + i + 6) % 7, string, ARRAYSIZE(string));
        centered(font_week, RGB(255, 255, 255), 255, string, area(CELL_X - 1 + 48 * i, top + 162, 48, 24));
    }
    for (int i = 0; i < 42; i++)
    {
        RECT rect = area(CELL_X + 48 * (i % 7), top + CELL_Y + 42 * (i / 7), 46, 40);
        SYSTEMTIME day = cell_day(i);
        BOOL is_today = same_day(&day, &today), is_chosen = same_day(&day, &chosen), is_hot = hot == CELL && hot_index == i;

        if (is_today)
        {
            shade(&rect, solid(accent), 255, NULL);
            if (is_chosen)
            {
                RECT inner = rect;
                InflateRect(&inner, -px(2), -px(2));
                frame(inner, 0, 255, px(2));
            }
            else if (is_hot) frame(rect, RGB(255, 255, 255), 102, px(2));
        }
        else if (is_chosen) frame(rect, light, 255, px(2));
        else if (is_hot) frame(rect, RGB(255, 255, 255), 102, px(2));
        wsprintfW(string, L"%d", day.wDay);
        OffsetRect(&rect, 0, -px(2));
        centered(is_today ? font_week_day : font_title, RGB(255, 255, 255), day.wMonth == month ? 255 : 102, string, rect);
    }
}

static void paint_months(int top)
{
    int shown = view == MONTHS ? shown_year() : shown_decade();

    for (int i = 0; i < 16; i++)
    {
        RECT rect = area(CELL_X + 84 * (i % 4), top + MONTH_Y + (i / 4) * 145 / 2, 82, 70);
        int y = year + i, m = month;
        WCHAR string[80];
        BOOL now, in;

        if (view == MONTHS)
        {
            y = year;
            step_month(&y, &m, i);
            GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SABBREVMONTHNAME1 + m - 1, string, ARRAYSIZE(string));
            now = y == today.wYear && m == today.wMonth;
            in = y == shown;
        }
        else
        {
            wsprintfW(string, L"%d", y);
            now = y == today.wYear;
            in = y >= shown && y < shown + 10;
        }
        if (now) shade(&rect, solid(accent), 255, NULL);
        if (hot == CELL && hot_index == i) frame(rect, RGB(255, 255, 255), 102, px(2));
        centered(now ? font_week_day : font_title, RGB(255, 255, 255), in || now ? 255 : 102, string, rect);
    }
}

static void paint_clock(void)
{
    SYSTEMTIME here, utc, there, first = {0};
    WCHAR string[128];
    int top = extra_height();

    GetSystemTime(&utc);
    GetLocalTime(&here);
    for (int i = 0; i < extra_count; i++)
    {
        FILETIME a, b;
        LONGLONG apart;

        if (!time_there(extra_zone[i], &utc, &there)) continue;
        GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &there, NULL, string, ARRAYSIZE(string));
        text_at(font_extra, RGB(255, 255, 255), 255, string, 24, 9 + i * EXTRA_HEIGHT);
        text_at(font_bold, RGB(255, 255, 255), 255, extra_name[i], 24, 43 + i * EXTRA_HEIGHT);
        /* the days */
        there.wHour = here.wHour, there.wMinute = here.wMinute, there.wSecond = here.wSecond, there.wMilliseconds = here.wMilliseconds;
        SystemTimeToFileTime(&there, &a);
        SystemTimeToFileTime(&here, &b);
        apart = ((LARGE_INTEGER){.LowPart = a.dwLowDateTime, .HighPart = a.dwHighDateTime}).QuadPart -
                ((LARGE_INTEGER){.LowPart = b.dwLowDateTime, .HighPart = b.dwHighDateTime}).QuadPart;
        text_at(font_date, RGB(255, 255, 255), 153, !apart ? L"Today" : apart > 0 ? L"Tomorrow" : L"Yesterday", 24, 63 + i * EXTRA_HEIGHT);
    }

    GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &here, NULL, string, ARRAYSIZE(string));
    text_at(font_time, RGB(255, 255, 255), 255, string, 22, top + 13);
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, &here, NULL, string, ARRAYSIZE(string));
    link_at(string, 24, top + 76, DATE_LINK);

    first.wYear = year, first.wMonth = month, first.wDay = 1;
    if (view == DAYS) GetDateFormatW(LOCALE_USER_DEFAULT, DATE_YEARMONTH, &first, NULL, string, ARRAYSIZE(string));
    else if (view == MONTHS) wsprintfW(string, L"%d", shown_year());
    else wsprintfW(string, L"%d - %d", shown_decade(), shown_decade() + 9);
    text_at(font_title, RGB(255, 255, 255), view == YEARS ? 51 : hot == TITLE ? 255 : 204, string, 24, top + 120);
    symbol(font_arrows, hot == UP ? 255 : 204, SEGOE_UP, 260, top + 118, 32);
    symbol(font_arrows, hot == DOWN ? 255 : 204, SEGOE_DOWN, 308, top + 118, 32);
    if (view == DAYS) paint_days(top);
    else paint_months(top);
    link_at(L"Date and time settings", 24, top + 458, SETTINGS_LINK);
}

static enum part clock_part(POINT point, int *index)
{
    int top = extra_height();

    if (inside(20, top + 76, 260, 24, point)) return DATE_LINK;
    if (inside(20, top + 456, 220, 28, point)) return SETTINGS_LINK;
    if (inside(12, top + 114, 234, 40, point)) return view == YEARS ? NOWHERE : TITLE;
    if (inside(252, top + 114, 48, 40, point)) return UP;
    if (inside(300, top + 114, 48, 40, point)) return DOWN;
    for (int i = 0; i < (view == DAYS ? 42 : 16); i++)
    {
        *index = i;
        if (view == DAYS ? inside(CELL_X + 48 * (i % 7), top + CELL_Y + 42 * (i / 7), 48, 42, point) :
            inside(CELL_X + 84 * (i % 4), top + MONTH_Y + (i / 4) * 145 / 2, 84, 72, point)) return CELL;
    }
    return NOWHERE;
}

/* The arrows, the wheel and the keys */
static void turn(int by)
{
    if (view == DAYS) step_month(&year, &month, by);
    else if (view == MONTHS) months_from(max(1601, min(shown_year() + by, 9998)), 1);
    else years_from(max(1610, min(shown_decade() + 10 * by, 9980)));
}

static void clock_click(void)
{
    int y = year, m = month;

    switch (hot)
    {
    case UP: turn(-1); break;
    case DOWN: turn(1); break;
    case DATE_LINK:
        view = DAYS;
        year = today.wYear, month = today.wMonth;
        chosen = today;
        break;
    case TITLE:
        if (view == DAYS) { view = MONTHS; months_from(year, month); }
        else { view = YEARS; years_from(shown_year()); }
        break;
    case CELL:
        if (view == DAYS)
        {
            chosen = cell_day(hot_index);
            year = chosen.wYear, month = chosen.wMonth;
        }
        else if (view == MONTHS) { step_month(&y, &m, hot_index); view = DAYS; year = y, month = m; }
        else { y += hot_index; view = MONTHS; months_from(y, 1); }
        break;
    default: break;
    }
    if (hot == TITLE || hot == CELL) hot = NOWHERE; /* until the mouse moves */
}

/* ---- the volume ---- */

static HRESULT WINAPI callback_QueryInterface(IAudioEndpointVolumeCallback *callback, REFIID iid, void **out)
{
    *out = IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_VolumeCallback) ? callback : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI callback_AddRef(IAudioEndpointVolumeCallback *callback) { (void)callback; return 2; }
static ULONG WINAPI callback_Release(IAudioEndpointVolumeCallback *callback) { (void)callback; return 1; }
static HRESULT WINAPI callback_OnNotify(IAudioEndpointVolumeCallback *callback, AUDIO_VOLUME_NOTIFICATION_DATA *data)
{
    (void)callback; (void)data;
    PostMessageW(flyout, WM_VOLUME, 0, 0);
    return S_OK;
}
static IAudioEndpointVolumeCallbackVtbl callback_vtbl = {callback_QueryInterface, callback_AddRef, callback_Release, callback_OnNotify};
static IAudioEndpointVolumeCallback callback = {&callback_vtbl};

static void read_volume(void)
{
    float level = 0;
    if (!endpoint || FAILED(IAudioEndpointVolume_GetMasterVolumeLevelScalar(endpoint, &level)) ||
        FAILED(IAudioEndpointVolume_GetMute(endpoint, &muted))) return;
    volume = (int)(level * 100 + .5f);
}

static void close_device(void)
{
    if (!endpoint) return;
    IAudioEndpointVolume_UnregisterControlChangeNotify(endpoint, &callback);
    IAudioEndpointVolume_Release(endpoint);
    endpoint = NULL;
}

/* Another device may be the default one each time */
static void open_device(void)
{
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDevice *device = NULL;
    IPropertyStore *store = NULL;
    PROPVARIANT value;

    close_device();
    lstrcpyW(device_name, L"No audio output device is installed");
    if (FAILED(CoCreateInstance(&CLSID_Enumerator, NULL, CLSCTX_INPROC_SERVER, &IID_Enumerator, (void **)&enumerator))) return;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eMultimedia, &device)) &&
        SUCCEEDED(IMMDevice_Activate(device, &IID_EndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&endpoint)))
    {
        PropVariantInit(&value);
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(device, STGM_READ, &store)))
        {
            if (SUCCEEDED(IPropertyStore_GetValue(store, &friendly_name, &value)) && value.vt == VT_LPWSTR)
                lstrcpynW(device_name, value.pwszVal, ARRAYSIZE(device_name));
            PropVariantClear(&value);
            IPropertyStore_Release(store);
        }
        IAudioEndpointVolume_RegisterControlChangeNotify(endpoint, &callback);
        read_volume();
    }
    if (device) IMMDevice_Release(device);
    IMMDeviceEnumerator_Release(enumerator);
}

static void set_volume(int to)
{
    if (!endpoint) return;
    volume = max(0, min(to, 100));
    IAudioEndpointVolume_SetMasterVolumeLevelScalar(endpoint, volume / 100.f, NULL);
    if (muted && volume) IAudioEndpointVolume_SetMute(endpoint, muted = FALSE, NULL);
}

static void toggle_mute(void)
{
    if (endpoint) IAudioEndpointVolume_SetMute(endpoint, muted = !muted, NULL);
}

enum { TRACK = 64, TRACK_WIDTH = 232, THUMB = 8 };

static void drag_slider(int x)
{
    set_volume(MulDiv(x - 1 - px(TRACK + THUMB / 2), 100, px(TRACK_WIDTH - THUMB)));
}

static void paint_volume(void)
{
    BOOL over_it = hot == SLIDER || GetCapture() == flyout;
    int left = TRACK + (TRACK_WIDTH - THUMB) * volume / 100;
    WCHAR string[8];
    RECT thumb, before, after;

    text_at(font_date, RGB(255, 255, 255), 255, device_name, 12, 12);
    if (!endpoint) return;
    symbol(font_symbols, hot == SPEAKER ? 255 : 204, muted ? SEGOE_MUTE : SEGOE_VOLUME + min(3, (volume + 32) / 33), 16, 36, 36);
    before = area(TRACK, 54, left - TRACK, 2);
    after = area(left + THUMB, 54, TRACK + TRACK_WIDTH - left - THUMB, 2);
    shade(&before, solid(light), 255, NULL);
    shade(&after, 0xffffffff, over_it ? 153 : 102, NULL);
    thumb = area(left, 43, THUMB, 24);
    for (int y = thumb.top; y < thumb.bottom; y++) /* with round ends */
        for (int x = thumb.left; x < thumb.right; x++)
        {
            double radius = (thumb.right - thumb.left) / 2., u = x + .5 - thumb.left - radius, v = 0, covered;
            RECT dot = {x, y, x + 1, y + 1};
            if (y + .5 < thumb.top + radius) v = thumb.top + radius - y - .5;
            else if (y + .5 > thumb.bottom - radius) v = y + .5 - thumb.bottom + radius;
            covered = radius * radius - u * u - v * v;
            covered = covered / (2 * radius) + .5;
            shade(&dot, solid(over_it ? RGB(242, 242, 242) : accent), covered >= 1 ? 255 : covered <= 0 ? 0 : (int)(covered * 255), NULL);
        }
    wsprintfW(string, L"%d", volume);
    text_at(font_number, RGB(255, 255, 255), 255, string, 313, 38);
}

static enum part volume_part(POINT point)
{
    if (!endpoint) return NOWHERE;
    if (inside(8, 36, 48, 40, point)) return SPEAKER;
    if (inside(TRACK - 4, 36, TRACK_WIDTH + 8, 40, point)) return SLIDER;
    return NOWHERE;
}

/* ---- the networks ---- */

static int compare_networks(const void *a, const void *b) /* the one that leads to the Internet first */
{
    const struct network *one = a, *two = b;
    return one->internet != two->internet ? two->internet - one->internet : two->wireless - one->wireless;
}

static void read_wireless(HANDLE wlan, const GUID *adapter, struct network *network)
{
    WLAN_CONNECTION_ATTRIBUTES *attributes = NULL;
    DWORD size = 0;

    if (WlanQueryInterface(wlan, adapter, wlan_intf_opcode_current_connection, NULL, &size, (void **)&attributes, NULL)) return;
    network->wireless = TRUE;
    network->secured = attributes->wlanSecurityAttributes.bSecurityEnabled;
    network->quality = attributes->wlanAssociationAttributes.wlanSignalQuality;
    WlanFreeMemory(attributes);
}

static DWORD WINAPI read_networks(void *unused)
{
    struct networks *read = calloc(1, sizeof(*read));
    INetworkListManager *manager = NULL;
    IEnumNetworks *list = NULL;
    INetwork *network;
    HANDLE wlan = NULL;
    DWORD version;
    ULONG got;

    (void)unused;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (WlanOpenHandle(2, NULL, &version, &wlan)) wlan = NULL;
    if (read && SUCCEEDED(CoCreateInstance(&CLSID_ListManager, NULL, CLSCTX_ALL, &IID_ListManager, (void **)&manager)) &&
        SUCCEEDED(INetworkListManager_GetNetworks(manager, NLM_ENUM_NETWORK_CONNECTED, &list)))
    {
        while (read->count < (int)ARRAYSIZE(read->list) && IEnumNetworks_Next(list, 1, &network, &got) == S_OK)
        {
            struct network *entry = &read->list[read->count++];
            IEnumNetworkConnections *connections;
            INetworkConnection *connection;
            NLM_CONNECTIVITY connectivity = 0;
            BSTR name = NULL;
            GUID adapter;

            if (SUCCEEDED(INetwork_GetName(network, &name)) && name) lstrcpynW(entry->name, name, ARRAYSIZE(entry->name));
            SysFreeString(name);
            INetwork_GetConnectivity(network, &connectivity);
            entry->internet = !!(connectivity & (NLM_CONNECTIVITY_IPV4_INTERNET | NLM_CONNECTIVITY_IPV6_INTERNET));
            if (wlan && SUCCEEDED(INetwork_GetNetworkConnections(network, &connections)))
            {
                while (!entry->wireless && IEnumNetworkConnections_Next(connections, 1, &connection, &got) == S_OK)
                {
                    if (SUCCEEDED(INetworkConnection_GetAdapterId(connection, &adapter))) read_wireless(wlan, &adapter, entry);
                    INetworkConnection_Release(connection);
                }
                IEnumNetworkConnections_Release(connections);
            }
            INetwork_Release(network);
        }
        IEnumNetworks_Release(list);
    }
    if (read) qsort(read->list, read->count, sizeof(read->list[0]), compare_networks);
    if (manager) INetworkListManager_Release(manager);
    if (wlan) WlanCloseHandle(wlan, NULL);
    CoUninitialize();
    if (read && !PostMessageW(flyout, WM_NETWORKS, 0, (LPARAM)read)) free(read);
    InterlockedExchange(&reading, 0);
    return 0;
}

static void start_reading(void)
{
    if (!InterlockedExchange(&reading, 1)) CloseHandle(CreateThread(NULL, 0, read_networks, NULL, 0, NULL));
}

static void paint_networks(void)
{
    if (!networks.count) text_at(font_date, RGB(255, 255, 255), 153, reading ? L"" : L"Not connected", 12, 16);
    for (int i = 0; i < networks.count; i++)
    {
        const struct network *network = &networks.list[i];
        int top = 2 + i * (NETWORK_ROW + 4);
        RECT row = area(0, top, WIDTH, NETWORK_ROW), line = area(12, top + NETWORK_ROW - 1, WIDTH - 24, 2);
        const WCHAR *state = network->wireless ? network->secured ? L"Connected, secured" : L"Connected, open" : L"Connected";
        WCHAR code = SEGOE_WIRED;

        if (network->wireless) code = network->quality > 75 ? 0xe701 : network->quality > 50 ? 0xe874 : network->quality > 25 ? 0xe873 : 0xe872;
        if (hot == CONNECTION && hot_index == i) shade(&row, 0xffffffff, 51, NULL);
        symbol(font_symbols, 255, code, 6, top + 10, 36);
        text_at(font_bold, RGB(255, 255, 255), 255, network->name, 48, top + 5);
        text_at(font_bold, RGB(255, 255, 255), 255, network->internet ? state : L"No Internet", 48, top + 25);
        shade(&line, 0xffffffff, 77, NULL);
    }
    link_at(L"Network settings", 12, NETWORK_HEIGHT - 31, SETTINGS_LINK);
}

static enum part network_part(POINT point, int *index)
{
    if (inside(8, NETWORK_HEIGHT - 34, 180, 30, point)) return SETTINGS_LINK;
    for (*index = 0; *index < networks.count; ++*index)
        if (inside(0, 2 + *index * (NETWORK_ROW + 4), WIDTH, NETWORK_ROW, point)) return CONNECTION;
    return NOWHERE;
}

/* ---- the window ---- */

static void refresh(void)
{
    InvalidateRect(flyout, NULL, FALSE);
}

static void paint(HDC dc)
{
    DWORD back = glass ? 0xcb222222 : 0xff2b2b2b, edge = glass ? 0x712b2b2b : 0xff3c3c3c;

    if (!bits) return;
    for (int i = 0; i < wide * high; i++) bits[i] = back;
    if (kind == CLOCK) paint_clock();
    else if (kind == VOLUME) paint_volume();
    else if (kind == NETWORK) paint_networks();
    /* the light line along the upper and left edges */
    for (int x = 0; x < wide; x++) bits[x] = edge;
    for (int y = 0; y < high; y++) bits[y * wide] = edge;
    GdiFlush();
    BitBlt(dc, 0, 0, wide, high, canvas, 0, 0, SRCCOPY);
}

static void hide_flyout(void)
{
    if (!IsWindowVisible(flyout)) return;
    closed_at = GetTickCount();
    last_kind = kind;
    if (GetCapture() == flyout) ReleaseCapture();
    KillTimer(flyout, TIMER_CLOCK);
    KillTimer(flyout, TIMER_NETWORK);
    ShowWindow(flyout, SW_HIDE);
    close_device();
    kind = 0;
}

static void open_flyout(int which)
{
    int height = which == CLOCK ? CLOCK_HEIGHT : which == VOLUME ? VOLUME_HEIGHT : NETWORK_HEIGHT, x, y, width = 1 + px(WIDTH);
    RECT work, bar;

    kind = which;
    hot = NOWHERE;
    slide = 24;
    accent = immersive_color(L"ImmersiveSystemAccent", RGB(0, 120, 215));
    light = immersive_color(L"ImmersiveSystemAccentLight1", RGB(66, 156, 227));
    if (kind == CLOCK)
    {
        GetLocalTime(&today);
        chosen = today;
        view = DAYS;
        year = today.wYear, month = today.wMonth;
        read_extra_clocks();
        height += extra_height();
        SetTimer(flyout, TIMER_CLOCK, 1000 - today.wMilliseconds, NULL);
    }
    else if (kind == VOLUME) open_device();
    else
    {
        start_reading();
        SetTimer(flyout, TIMER_NETWORK, 3000, NULL);
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    height = min(1 + px(height), work.bottom - work.top);
    /* at the notification area's corner */
    if (!GetWindowRect(FindWindowW(L"Shell_TrayWnd", NULL), &bar)) SetRect(&bar, 0, work.bottom, work.right, work.bottom);
    x = bar.right <= work.left ? work.left : work.right - width;
    y = bar.bottom <= work.top && bar.right > work.left ? work.top : work.bottom - height;
    resize_canvas(width, height);
    glass = blur_behind(flyout);
    SetWindowTextW(flyout, kind == CLOCK ? L"Date and Time Information" : kind == VOLUME ? L"Volume Control" : L"Network Connections");
    SetWindowPos(flyout, HWND_TOPMOST, x, y, wide, high, SWP_SHOWWINDOW);
    take_foreground(flyout);
    SetTimer(flyout, TIMER_MOVE, 15, NULL);
    refresh();
}

static void activate(void)
{
    enum part part = hot;

    if (kind == CLOCK && part == SETTINGS_LINK) { hide_flyout(); open_program(L"control.exe", L"timedate.cpl"); return; }
    if (kind == NETWORK && part == SETTINGS_LINK)
    {
        hide_flyout();
        open_program(L"control.exe", L"/name Microsoft.NetworkAndSharingCenter");
        return;
    }
    if (kind == NETWORK && part == CONNECTION) { hide_flyout(); open_program(L"control.exe", L"ncpa.cpl"); return; }
    if (kind == CLOCK) clock_click();
    else if (part == SPEAKER) toggle_mute();
    refresh();
}

static enum part part_at(POINT point, int *index)
{
    *index = 0;
    return kind == CLOCK ? clock_part(point, index) : kind == VOLUME ? volume_part(point) : network_part(point, index);
}

static LRESULT CALLBACK flyout_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    static int wheel;
    enum part part;
    PAINTSTRUCT ps;
    SYSTEMTIME now;
    int index;

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint(BeginPaint(window, &ps));
        EndPaint(window, &ps);
        return 0;
    case WM_TIMER:
        if (wparam == TIMER_MOVE)
        {
            slide = slide * 2 / 3;
            if (!slide) KillTimer(window, TIMER_MOVE);
        }
        else if (wparam == TIMER_CLOCK)
        {
            GetLocalTime(&now);
            if (!same_day(&now, &today)) today = now;
            SetTimer(window, TIMER_CLOCK, 1000 - now.wMilliseconds, NULL);
        }
        else { start_reading(); return 0; }
        refresh();
        return 0;
    case WM_VOLUME:
        if (kind != VOLUME || GetCapture() == window) return 0;
        read_volume();
        refresh();
        return 0;
    case WM_NETWORKS:
        networks = *(struct networks *)lparam;
        free((void *)lparam);
        if (kind == NETWORK) refresh();
        return 0;
    case WM_MOUSEMOVE:
        if (!tracking)
        {
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
            tracking = TrackMouseEvent(&track);
        }
        if (GetCapture() == window)
        {
            drag_slider(point.x);
            refresh();
            return 0;
        }
        part = part_at(point, &index);
        if (part != hot || index != hot_index) { hot = part; hot_index = index; refresh(); }
        return 0;
    case WM_MOUSELEAVE:
        tracking = FALSE;
        if (GetCapture() != window && hot) { hot = NOWHERE; refresh(); }
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        hot = part_at(point, &hot_index);
        if (hot == SLIDER)
        {
            SetCapture(window);
            drag_slider(point.x);
            refresh();
        }
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window)
        {
            ReleaseCapture();
            hot = part_at(point, &hot_index);
            PlaySoundW(L".Default", NULL, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
            refresh();
            return 0;
        }
        hot = part_at(point, &hot_index);
        activate();
        return 0;
    case WM_MOUSEWHEEL:
        wheel += GET_WHEEL_DELTA_WPARAM(wparam);
        index = wheel / WHEEL_DELTA;
        wheel -= index * WHEEL_DELTA;
        if (!index) return 0;
        if (kind == VOLUME) set_volume(volume + 2 * index);
        else if (kind == CLOCK) turn(-index);
        refresh();
        return 0;
    case WM_KEYDOWN:
        switch (wparam)
        {
        case VK_ESCAPE:
            hide_flyout();
            focus_previous();
            return 0;
        case VK_LEFT: case VK_DOWN: if (kind == VOLUME) set_volume(volume - 2); break;
        case VK_RIGHT: case VK_UP: if (kind == VOLUME) set_volume(volume + 2); break;
        case VK_HOME: if (kind == VOLUME) set_volume(0); break;
        case VK_END: if (kind == VOLUME) set_volume(100); break;
        case VK_PRIOR: if (kind == CLOCK) turn(-1); break;
        case VK_NEXT: if (kind == CLOCK) turn(1); break;
        }
        refresh();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE) hide_flyout();
        return 0;
    case WM_CLOSE: case WM_DISPLAYCHANGE:
        hide_flyout();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* ---- for startscreen.c ---- */

/* WHICH: 1 the clock's, 2 the volume's, 3 the network's */
void flyouts10_show(int which, BOOL show)
{
    if (!show) { if (kind == which) hide_flyout(); return; }
    if (which < CLOCK || which > NETWORK) return;
    if (kind == which) { hide_flyout(); focus_previous(); return; }
    /* the click on its icon took the foreground away already, which closed it */
    if (last_kind == which && GetTickCount() - closed_at < 400) return;
    if (kind) hide_flyout();
    open_flyout(which);
}

BOOL flyouts10_create(HINSTANCE instance)
{
    WNDCLASSW class = {0};

    font_time = make_font(L"Segoe UI Light", 46, FW_LIGHT, ANTIALIASED_QUALITY);
    font_extra = make_font(L"Segoe UI Light", 24, FW_LIGHT, ANTIALIASED_QUALITY);
    font_date = make_font(L"Segoe UI", 15, FW_NORMAL, ANTIALIASED_QUALITY);
    font_bold = make_font(L"Segoe UI Semibold", 15, FW_SEMIBOLD, ANTIALIASED_QUALITY);
    font_title = make_font(L"Segoe UI", 20, FW_NORMAL, ANTIALIASED_QUALITY);
    font_week_day = make_font(L"Segoe UI Semibold", 20, FW_SEMIBOLD, ANTIALIASED_QUALITY);
    font_week = make_font(L"Segoe UI", 12, FW_NORMAL, ANTIALIASED_QUALITY);
    font_number = make_font(L"Segoe UI", 24, FW_NORMAL, ANTIALIASED_QUALITY);
    font_symbols = make_font(L"Segoe MDL2 Assets", 24, FW_NORMAL, ANTIALIASED_QUALITY);
    font_arrows = make_font(L"Segoe MDL2 Assets", 20, FW_NORMAL, ANTIALIASED_QUALITY);
    class.hInstance = instance;
    class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    class.lpfnWndProc = flyout_proc;
    class.lpszClassName = L"Win4WineFlyout";
    RegisterClassW(&class);
    flyout = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, class.lpszClassName, NULL, WS_POPUP, 0, 0, px(WIDTH), px(VOLUME_HEIGHT),
                             NULL, NULL, instance, NULL);
    if (flyout) start_reading(); /* the first time takes a while */
    return flyout != NULL;
}
