/* The desktop of the Windows NT 3.51 session (session/shells.c).
 *
 *   nt351-shell.exe            the session's shell
 *   nt351-shell.exe FOLDER     opens File Manager
 *
 * NT 3.51's shell is Program Manager, an ordinary window: the desktop behind
 * it, the icons of the minimized windows on it and Task List on a double
 * click were the work of the system's own winsrv.dll. This program does them:
 * it owns the session's desktop window (class Win4WineDesktop, for
 * bridge-wm's wm.c and proxy.c), starts progman.exe and starts it again when
 * it ends. It fills the program groups through Program Manager's DDE
 * commands, as NT Setup did: once those of C:\win2k\groups.tsv (w4w nt351),
 * and always the Start menu folders of today's installers and of the Linux
 * applications (session/linux-apps.c), each folder a group.
 *
 * Windows for Workgroups 3.11's session (WIN4WINE_SHELL_VERSION=wfw311) has
 * the same desktop, with its own 16-bit Program Manager, whose groups are
 * files, and its own Task List, which ends when it is closed.
 *
 * So have Windows 2.11's and 1.01's (win211, win101), whose shell is the
 * MS-DOS Executive: it has no groups, so the Start menu folders are folders of
 * C:\PROGRAMS for it, with shortcuts whose names it can show. An icon has
 * its title only while it is selected, and there is no Task List. */
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <ddeml.h>
#include <shlobj.h>
#include <shellapi.h>
#include <ctype.h>
#include <stdio.h>

BOOL WINAPI SetShellWindow(HWND);

#define DESKTOP_CLASS L"Win4WineDesktop"
#define STATE L"Software\\win4wine\\ProgramGroups"
#define MAX_ICONS 256
#define WM_REFRESH (WM_APP + 1)

static HINSTANCE instance;
static HWND desktop;
static BOOL wfw; /* Windows for Workgroups 3.11 */
static int old;  /* 2: Windows 2.11, 1: Windows 1.01 */

/* The icons of the minimized windows ----------------------------------------- */

struct icon { HWND hwnd; int x, y; WCHAR title[128]; HICON image; };
static struct icon icons[MAX_ICONS];
static int icon_count, selected = -1;
static struct { BOOL down, moved; int index, dx, dy, home; POINT start; } drag;

static HICON window_icon(HWND hwnd)
{
    DWORD_PTR icon = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 200, &icon)) icon = 0;
    if (!icon) icon = GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon && !SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL, 0, SMTO_ABORTIFHUNG, 200, &icon)) icon = 0;
    if (!icon && !SendMessageTimeoutW(hwnd, WM_QUERYDRAGICON, 0, 0, SMTO_ABORTIFHUNG, 200, &icon)) icon = 0;
    return icon ? (HICON)icon : LoadIconW(NULL, IDI_APPLICATION);
}

static BOOL CALLBACK collect(HWND hwnd, LPARAM param)
{
    struct icon *found = (struct icon *)param;
    LONG ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    int *count = (int *)(found + MAX_ICONS);
    if (!IsWindowVisible(hwnd) || !IsIconic(hwnd) || hwnd == desktop) return TRUE;
    if ((ex & WS_EX_TOOLWINDOW) || (GetWindow(hwnd, GW_OWNER) && !(ex & WS_EX_APPWINDOW))) return TRUE;
    if (*count < MAX_ICONS) found[(*count)++].hwnd = hwnd;
    return TRUE;
}

/* Where the MS-DOS Executive's Windows put their icons: from the left, one
 * row at the bottom, and further rows above it */
#define OLD_PITCH (old == 2 ? 39 : 40)
#define OLD_LEFT (old == 2 ? 5 : 4)
#define OLD_BOTTOM (old == 2 ? 54 : 33)

static void cell(RECT *rect, const struct icon *icon)
{
    if (old)
    {
        SetRect(rect, icon->x, icon->y, icon->x + GetSystemMetrics(SM_CXICON), icon->y + GetSystemMetrics(SM_CYICON));
        return;
    }
    SetRect(rect, icon->x, icon->y, icon->x + GetSystemMetrics(SM_CXICONSPACING),
            icon->y + GetSystemMetrics(SM_CYICONSPACING));
}

/* The first free place, from the lower left corner to the right, then up */
static struct { HWND hwnd; int x; } wished; /* Windows 1.01: where an icon was dropped */

static BOOL icon_place_taken(const struct icon *icon, int count)
{
    RECT rect, other, common;
    int i;
    cell(&rect, icon);
    for (i = 0; i < count; ++i)
    {
        cell(&other, &icons[i]);
        if (&icons[i] != icon && IntersectRect(&common, &rect, &other)) return TRUE;
    }
    return FALSE;
}

static void place(struct icon *icon, int count)
{
    int width = GetSystemMetrics(SM_CXICONSPACING), height = GetSystemMetrics(SM_CYICONSPACING), left = 0;
    RECT client;
    GetClientRect(desktop, &client);
    if (old)
    {
        width = height = OLD_PITCH;
        left = OLD_LEFT;
        client.bottom -= OLD_BOTTOM - OLD_PITCH;
    }
    icon->y = client.bottom - height;
    if (wished.hwnd && wished.hwnd == icon->hwnd)
    {
        icon->x = left + max(0, wished.x - left) / width * width;
        wished.hwnd = NULL;
        if (icon->x + width <= client.right && !icon_place_taken(icon, count)) return;
    }
    icon->x = left;
    for (;;)
    {
        if (!icon_place_taken(icon, count)) return;
        if ((icon->x += width) + width > client.right)
        {
            icon->x = left;
            if ((icon->y -= height) < 0) { icon->y = client.bottom - height; return; }
        }
    }
}


/* The tiles of Windows 1.01 -------------------------------------------------
 *
 * Its windows do not overlap. They stand in columns, from the top of the
 * screen to the row of icons, and neighbours share the line between them.
 * Wine (dlls/win32u/tile.c) asks here for the place of a window that opens,
 * and tells where a caption, or a size box, was dragged. Measured on Windows
 * 1.01:
 *   - an icon that is double-clicked opens at the bottom of the first column,
 *     in one half of its last tile,
 *   - a window dropped on a tile's caption opens above it, on its last lines
 *     below it, on one of its sides in a new column there, and anywhere else
 *     the two change places: a tile dropped on by an icon becomes the icon,
 *   - the tiles of a column, or the columns, share its room evenly then, but
 *     those the user has given a size, by that size,
 *   - the next tile takes the room of one that closes or becomes an icon,
 *     or the one before the last. */
#define WM_TILE_OPEN     (WM_APP + 0x110)
#define WM_TILE_TRACK    (WM_APP + 0x113)
#define WM_TILE_DROP     (WM_APP + 0x114)
#define WM_TILE_SIZE     (WM_APP + 0x115)
#define WM_TILE_CANCEL   (WM_APP + 0x116)
#define WM_TILE_NEXT     (WM_APP + 0x117) /* WinExec16 (dlls/krnl386.exe16): the next window takes this one's tile */
#define WM_TILE_COUNT    (WM_APP + 0x118)
#define WM_TILE_ICON     (WM_APP + 0x119)
#define WM_TILE_KEY      (WM_APP + 0x120)
#define WM_TILE_FIT      (WM_APP + 0x130) /* (posted here) a tile whose window has another rectangle */

#define MAX_COLUMNS 16
#define MAX_ROWS 32
#define EDGE 15         /* the lines of a tile's edge that a window can be dropped on */
#define MIN_ROW 17      /* a caption and its lines */
#define MIN_COLUMN 80
#define ICON_ROW 35     /* below the tiles */

struct tile { HWND hwnd; int top, bottom, want, fits; DWORD fitted; };
struct column { int left, right, want, count; struct tile tiles[MAX_ROWS]; };
struct area { HMONITOR monitor; RECT rect; int count; struct column columns[MAX_COLUMNS]; }; /* RECT: its outer lines */
static struct area areas[8];
static int area_count;
static struct { HWND hwnd; int right, bottom; HWND line[2]; } sizing; /* the lines that the size box has taken along */

static BOOL CALLBACK add_area(HMONITOR monitor, HDC dc, RECT *rect, LPARAM param)
{
    struct area *area = &areas[area_count];
    (void)dc; (void)param;
    if (area_count == ARRAYSIZE(areas)) return FALSE;
    area_count++;
    area->monitor = monitor;
    SetRect(&area->rect, rect->left - 1, rect->top, rect->right, rect->bottom - ICON_ROW);
    return TRUE;
}

static BOOL find_tile(HWND hwnd, struct area **area, int *column, int *row)
{
    int a, c, i;
    for (a = 0; a < area_count; ++a)
        for (c = 0; c < areas[a].count; ++c)
            for (i = 0; i < areas[a].columns[c].count; ++i)
                if (areas[a].columns[c].tiles[i].hwnd == hwnd)
                {
                    *area = &areas[a]; *column = c; *row = i;
                    return TRUE;
                }
    return FALSE;
}

static struct tile *tile_of(HWND hwnd)
{
    struct area *area;
    int c, i;
    return find_tile(hwnd, &area, &c, &i) ? &area->columns[c].tiles[i] : NULL;
}

static struct area *area_at(int x, int y)
{
    POINT pt = { x, y };
    HMONITOR monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    int a;
    for (a = 0; a < area_count; ++a) if (areas[a].monitor == monitor) return &areas[a];
    return areas;
}

/* The room between two lines for COUNT tiles or columns, by the sizes the user gave them or evenly */
static void share_rows(struct area *area, struct column *column)
{
    int i, room = area->rect.bottom - area->rect.top, sum = 0, done = 0, given = 0, sized = 0, even;
    for (i = 0; i < column->count; ++i) if (column->tiles[i].want) given += column->tiles[i].want, sized++;
    even = column->count > sized && given < room ? max(room / column->count, MIN_ROW) : room / max(column->count, 1);
    for (i = 0; i < column->count; ++i) sum += column->tiles[i].want ? column->tiles[i].want : even;
    for (i = 0; i < column->count; ++i)
    {
        struct tile *tile = &column->tiles[i];
        tile->top = area->rect.top + (done * room * 2 + sum) / (2 * sum);
        done += tile->want ? tile->want : even;
        tile->bottom = area->rect.top + (done * room * 2 + sum) / (2 * sum);
    }
}

static void share_columns(struct area *area)
{
    int i, room = area->rect.right - area->rect.left, sum = 0, line = area->rect.left, even = room / max(area->count, 1);
    for (i = 0; i < area->count; ++i) sum += area->columns[i].want ? area->columns[i].want : even;
    for (i = 0; i < area->count; ++i)
    {
        struct column *column = &area->columns[i];
        column->left = line;
        line += (column->want ? column->want : even) * room / sum;
        column->right = i == area->count - 1 ? area->rect.right : line;
    }
}

static void tile_rect(const struct column *column, const struct tile *tile, RECT *rect)
{
    SetRect(rect, column->left, tile->top, column->right + 1, tile->bottom + 1);
}

/* The windows go to their tiles; not one that is an icon or zoomed, whose place is asked for when it is restored */
static void apply_tiles(void)
{
    int a, c, i;
    for (a = 0; a < area_count; ++a)
        for (c = 0; c < areas[a].count; ++c)
            for (i = 0; i < areas[a].columns[c].count; ++i)
            {
                struct tile *tile = &areas[a].columns[c].tiles[i];
                RECT rect, now;
                if (IsIconic(tile->hwnd) || IsZoomed(tile->hwnd) || !IsWindowVisible(tile->hwnd)) continue;
                tile_rect(&areas[a].columns[c], tile, &rect);
                if (GetWindowRect(tile->hwnd, &now) && EqualRect(&now, &rect)) continue;
                SetWindowPos(tile->hwnd, NULL, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
            }
}

static void delete_column(struct area *area, int c)
{
    memmove(&area->columns[c], &area->columns[c + 1], (area->count - c - 1) * sizeof(area->columns[0]));
    area->count--;
}

static BOOL insert_column(struct area *area, int c)
{
    if (area->count == MAX_COLUMNS) return FALSE;
    memmove(&area->columns[c + 1], &area->columns[c], (area->count - c) * sizeof(area->columns[0]));
    memset(&area->columns[c], 0, sizeof(area->columns[c]));
    area->count++;
    return TRUE;
}

static BOOL insert_tile(struct column *column, int i, HWND hwnd)
{
    if (column->count == MAX_ROWS) return FALSE;
    memmove(&column->tiles[i + 1], &column->tiles[i], (column->count - i) * sizeof(column->tiles[0]));
    memset(&column->tiles[i], 0, sizeof(column->tiles[i]));
    column->tiles[i].hwnd = hwnd;
    column->count++;
    return TRUE;
}

/* A window has left its tile; the next one takes the room, or the one before the last */
static BOOL remove_tile(HWND hwnd)
{
    struct area *area;
    struct column *column;
    int c, i;
    if (!find_tile(hwnd, &area, &c, &i)) return FALSE;
    column = &area->columns[c];
    if (column->count > 1)
    {
        if (i + 1 < column->count) column->tiles[i + 1].top = column->tiles[i].top;
        else column->tiles[i - 1].bottom = column->tiles[i].bottom;
        memmove(&column->tiles[i], &column->tiles[i + 1], (column->count - i - 1) * sizeof(column->tiles[0]));
        column->count--;
        return TRUE;
    }
    if (area->count > 1)
    {
        if (c + 1 < area->count) area->columns[c + 1].left = column->left;
        else area->columns[c - 1].right = column->right;
    }
    delete_column(area, c);
    return TRUE;
}

/* Below the last tile of the first column that has room */
static void open_tile(HWND hwnd)
{
    struct area *area = areas;
    struct tile *last = NULL;
    int c, half;
    if (!area_count) return;
    for (c = 0; c < area->count; ++c)
    {
        last = &area->columns[c].tiles[area->columns[c].count - 1];
        if (last->bottom - last->top >= 4 * MIN_ROW && area->columns[c].count < MAX_ROWS) break;
    }
    if (c == area->count)
    {
        if (!insert_column(area, c) || !insert_tile(&area->columns[c], 0, hwnd)) return;
        share_columns(area);
        area->columns[c].tiles[0].top = area->rect.top;
        area->columns[c].tiles[0].bottom = area->rect.bottom;
        return;
    }
    half = (last->bottom - last->top) / 2;
    insert_tile(&area->columns[c], area->columns[c].count, hwnd);
    last[1].bottom = last->bottom;
    last->bottom = last[1].top = last->bottom - half;
}

static BOOL is_tile(HWND hwnd)
{
    return IsWindow(hwnd) && IsWindowVisible(hwnd) && !IsIconic(hwnd);
}

/* Those that are gone, hidden or icons now */
static void drop_gone(void)
{
    int a, c, i;
    BOOL changed = FALSE;
again:
    for (a = 0; a < area_count; ++a)
        for (c = 0; c < areas[a].count; ++c)
            for (i = 0; i < areas[a].columns[c].count; ++i)
            {
                struct tile *tile = &areas[a].columns[c].tiles[i];
                if (is_tile(tile->hwnd) || (tile->fitted && (int)(GetTickCount() - tile->fitted) < 1500)) continue;
                remove_tile(tile->hwnd);
                changed = TRUE;
                goto again;
            }
    if (changed) apply_tiles();
}

static int icon_of(HWND hwnd)
{
    int i;
    for (i = 0; i < icon_count; ++i) if (icons[i].hwnd == hwnd) return i;
    return -1;
}

/* The place that X is in, of the row of icons, will be HWND's */
static void icon_to(HWND hwnd, int x)
{
    wished.hwnd = hwnd;
    wished.x = x;
}

/* HWND, a tile or an icon, was dropped at a place of the screen */
static void drop_tile(HWND hwnd, int x, int y)
{
    struct area *area = area_at(x, y), *from = NULL;
    BOOL icon = !tile_of(hwnd);
    struct column *column;
    struct tile *tile;
    HWND other;
    int c, i, oc = -1, oi = -1;
    if (y > area->rect.bottom)
    {
        icon_to(hwnd, x);
        if (!icon) PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        return;
    }
    if (!area->count)
    {
        remove_tile(hwnd);
        if (!insert_column(area, 0)) return;
        insert_tile(area->columns, 0, hwnd);
        share_columns(area);
        share_rows(area, area->columns);
        goto done;
    }
    for (c = 0; c < area->count - 1 && x >= area->columns[c].right; ++c) {}
    column = &area->columns[c];
    for (i = 0; i < column->count - 1 && y >= column->tiles[i].bottom; ++i) {}
    tile = &column->tiles[i];
    other = tile->hwnd;
    find_tile(hwnd, &from, &oc, &oi);
    if (y - tile->top <= EDGE || tile->bottom - y <= EDGE)
    {
        /* above or below this one */
        struct tile saved = { 0 };
        if (other == hwnd || column->count == MAX_ROWS) return;
        if (from) saved = from->columns[oc].tiles[oi];
        remove_tile(hwnd);
        if (from) for (oc = 0; oc < from->count; ++oc) share_rows(from, &from->columns[oc]);
        if (!find_tile(other, &area, &c, &oi)) return;
        column = &area->columns[c];
        insert_tile(column, oi + (y - tile->top > EDGE && i >= 0 && tile_of(other)->bottom - y <= EDGE), hwnd);
        tile_of(hwnd)->want = saved.want;
        share_rows(area, column);
    }
    else if (x - column->left <= EDGE || column->right - x <= EDGE)
    {
        BOOL right = x - column->left > EDGE;
        if (other == hwnd && column->count == 1) return;
        if (area->count == MAX_COLUMNS || (area->rect.right - area->rect.left) / (area->count + 1) < MIN_COLUMN) return;
        other = column->tiles[column->tiles[0].hwnd == hwnd].hwnd; /* (one that stays in the column) */
        remove_tile(hwnd);
        if (from) for (oc = 0; oc < from->count; ++oc) share_rows(from, &from->columns[oc]);
        if (!find_tile(other, &area, &c, &oi) || !insert_column(area, c + right)) return;
        insert_tile(&area->columns[c + right], 0, hwnd);
        share_columns(area);
        share_rows(area, &area->columns[c + right]);
    }
    else if (other != hwnd)
    {
        /* they change places; an icon takes the tile's */
        tile->hwnd = hwnd;
        tile->want = 0;
        if (from) from->columns[oc].tiles[oi].hwnd = other;
        else PostMessageW(other, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    }
    else return;
done:
    if (icon)
    {
        struct tile *now = tile_of(hwnd);
        if (now) now->fitted = GetTickCount() | 1; /* (it is an icon for a moment yet) */
        SetForegroundWindow(hwnd);
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
    }
    apply_tiles();
}

/* The lines that move with the size box: those that the pointer has crossed
 * since it left the box, but not the screen's own */
static void size_line(int which, BOOL show, int left, int top, int width, int height)
{
    if (!show)
    {
        if (sizing.line[which]) ShowWindow(sizing.line[which], SW_HIDE);
        return;
    }
    if (!sizing.line[which])
        sizing.line[which] = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                             L"Win4WineTileLine", L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, instance, NULL);
    SetWindowPos(sizing.line[which], HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void track_size(HWND hwnd, int x, int y, BOOL end)
{
    struct area *area;
    struct column *column;
    int c, i, low, high;
    if (sizing.hwnd != hwnd)
    {
        sizing.hwnd = hwnd;
        sizing.right = sizing.bottom = 0;
    }
    if (!find_tile(hwnd, &area, &c, &i)) return;
    column = &area->columns[c];
    /* 1: the right or lower line, -1: the left or upper one */
    if (!sizing.right)
    {
        if (x >= column->right && c + 1 < area->count) sizing.right = 1;
        else if (x <= column->left && c) sizing.right = -1;
    }
    if (!sizing.bottom)
    {
        if (y >= column->tiles[i].bottom && i + 1 < column->count) sizing.bottom = 1;
        else if (y <= column->tiles[i].top && i) sizing.bottom = -1;
    }
    if (sizing.right)
    {
        struct column *one = &area->columns[c - (sizing.right < 0)], *two = one + 1;
        low = one->left + MIN_COLUMN; high = two->right - MIN_COLUMN;
        x = max(low, min(high, x - 1));
        if (end)
        {
            one->right = two->left = x;
            one->want = one->right - one->left;
            two->want = two->right - two->left;
        }
    }
    if (sizing.bottom)
    {
        struct tile *one = &column->tiles[i - (sizing.bottom < 0)], *two = one + 1;
        low = one->top + MIN_ROW; high = two->bottom - MIN_ROW;
        y = max(low, min(high, y - 1));
        if (end)
        {
            one->bottom = two->top = y;
            column->tiles[i].want = column->tiles[i].bottom - column->tiles[i].top;
        }
    }
    size_line(0, sizing.right && !end, x, area->rect.top, 1, area->rect.bottom - area->rect.top);
    size_line(1, sizing.bottom && !end, column->left, y, column->right - column->left, 1);
    if (!end) return;
    sizing.hwnd = NULL;
    apply_tiles();
}

/* The arrow keys take the pointer from one place to the next: the edges and the middle of each tile, for an
 * icon; the size box moves by lines */
static LRESULT tile_key(int key, int x, int y)
{
    static const int dx[] = { -1, 0, 1, 0 }, dy[] = { 0, -1, 0, 1 };
    struct area *area = area_at(x, y);
    int c, i, k, best, places[3 * MAX_ROWS + 1], count = 0;
    if (key & 4)
    {
        x += dx[key & 3] * 8;
        y += dy[key & 3] * 8;
        return MAKELRESULT(max(area->rect.left + 1, min(area->rect.right - 1, x)), max(area->rect.top, min(area->rect.bottom, y)));
    }
    for (c = 0; c < area->count - 1 && x >= area->columns[c].right; ++c) {}
    if (dx[key])
    {
        for (k = 0; k < area->count; ++k)
        {
            places[count++] = area->columns[k].left + 2;
            places[count++] = (area->columns[k].left + area->columns[k].right) / 2;
            places[count++] = area->columns[k].right - 2;
        }
        if (!area->count) places[count++] = (area->rect.left + area->rect.right) / 2;
    }
    else if (area->count)
        for (i = 0; i < area->columns[c].count; ++i)
        {
            const struct tile *tile = &area->columns[c].tiles[i];
            places[count++] = tile->top + 2;
            places[count++] = (tile->top + tile->bottom) / 2;
            places[count++] = tile->bottom - 2;
        }
    else places[count++] = (area->rect.top + area->rect.bottom) / 2;
    if (!dx[key]) places[count++] = area->rect.bottom + ICON_ROW / 2;
    best = dx[key] ? x : y;
    for (k = 0; k < count; ++k)
    {
        int now = dx[key] ? x : y, step = (places[k] - now) * (dx[key] ? dx[key] : dy[key]);
        if (step > 2 && (best == now || step < abs(best - now))) best = places[k];
    }
    if (dx[key]) x = best; else y = best;
    return MAKELRESULT(x, y);
}

static struct { HWND hwnd; DWORD time; } next_tile; /* whose tile the next new window takes */

/* Wine asks for the place of a window that opens */
static void tile_opens(HWND hwnd)
{
    struct area *area;
    RECT rect;
    int c, i;
    if (!find_tile(hwnd, &area, &c, &i))
    {
        /* instead of the MS-DOS Executive that started it? */
        HWND instead = RemovePropW(hwnd, L"Win4WineTileInstead");
        if (!instead && next_tile.hwnd && GetTickCount() - next_tile.time < 20000) instead = next_tile.hwnd;
        next_tile.hwnd = NULL;
        drop_gone();
        if (instead && instead != hwnd && find_tile(instead, &area, &c, &i))
        {
            area->columns[c].tiles[i].hwnd = hwnd;
            PostMessageW(instead, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        }
        else open_tile(hwnd);
        if (!find_tile(hwnd, &area, &c, &i)) return;
    }
    area->columns[c].tiles[i].fitted = GetTickCount() | 1;
    tile_rect(&area->columns[c], &area->columns[c].tiles[i], &rect);
    SetPropW(hwnd, L"Win4WineTilePos", ULongToHandle(MAKELONG(rect.left + 0x8000, rect.top + 0x8000)));
    SetPropW(hwnd, L"Win4WineTileSize", ULongToHandle(MAKELONG(rect.right - rect.left, rect.bottom - rect.top)));
    apply_tiles();
}

/* A window that sizes itself, a Linux program's as well, goes back to its tile; not for ever */
static void fit_tile(HWND hwnd)
{
    struct tile *tile = tile_of(hwnd);
    if (!tile || IsIconic(hwnd) || IsZoomed(hwnd)) return;
    if ((int)(GetTickCount() - tile->fitted) > 3000) tile->fits = 0;
    if (tile->fits++ > 8) return;
    tile->fitted = GetTickCount() | 1;
    apply_tiles();
}

static void tiles_display(void)
{
    static struct area before[ARRAYSIZE(areas)];
    int a, c, i, count = area_count;
    memcpy(before, areas, sizeof(before));
    area_count = 0;
    memset(areas, 0, sizeof(areas));
    EnumDisplayMonitors(NULL, NULL, add_area, 0);
    for (a = 0; a < count; ++a)
    {
        struct area *area = &areas[a < area_count ? a : 0];
        for (c = 0; c < before[a].count && area->count < MAX_COLUMNS; ++c)
        {
            struct column *column = &area->columns[area->count++];
            *column = before[a].columns[c];
            column->want = column->right - column->left;
            for (i = 0; i < column->count; ++i) column->tiles[i].want = column->tiles[i].bottom - column->tiles[i].top;
        }
    }
    for (a = 0; a < area_count; ++a)
    {
        share_columns(&areas[a]);
        for (c = 0; c < areas[a].count; ++c)
        {
            share_rows(&areas[a], &areas[a].columns[c]);
            areas[a].columns[c].want = 0;
            for (i = 0; i < areas[a].columns[c].count; ++i) areas[a].columns[c].tiles[i].want = 0;
        }
    }
    apply_tiles();
}

static LRESULT CALLBACK line_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_PAINT)
    {
        /* every other pixel is black */
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rect;
        int k;
        GetClientRect(hwnd, &rect);
        FillRect(dc, &rect, GetStockObject(WHITE_BRUSH));
        for (k = 0; k < rect.right || k < rect.bottom; k += 2) SetPixelV(dc, k < rect.right ? k : 0, k < rect.bottom ? k : 0, 0);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

/* Messages of dlls/win32u/tile.c */
static BOOL tile_message(UINT message, WPARAM wparam, LPARAM lparam, LRESULT *result)
{
    HWND hwnd = (HWND)wparam;
    int x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam), a, c, i;
    if (old != 1) return FALSE;
    *result = 0;
    switch (message)
    {
    case WM_TILE_OPEN: tile_opens(hwnd); return TRUE;
    case WM_TILE_TRACK: track_size(hwnd, x, y, FALSE); return TRUE;
    case WM_TILE_SIZE: track_size(hwnd, x, y, TRUE); return TRUE;
    case WM_TILE_DROP: drop_tile(hwnd, x, y); return TRUE;
    case WM_TILE_CANCEL:
        sizing.hwnd = NULL;
        size_line(0, FALSE, 0, 0, 0, 0);
        size_line(1, FALSE, 0, 0, 0, 0);
        return TRUE;
    case WM_TILE_FIT: fit_tile(hwnd); return TRUE;
    case WM_TILE_COUNT:
        for (x = 0; x < area_count; ++x) for (y = 0; y < areas[x].count; ++y) *result += areas[x].columns[y].count;
        return TRUE;
    case WM_TILE_ICON:
        /* the pointer is the icon until Enter or a click */
        if (drag.down || (x = icon_of(hwnd)) < 0) return TRUE;
        SetForegroundWindow(desktop);
        drag.index = x;
        drag.down = drag.moved = TRUE;
        drag.home = icons[x].x;
        icons[x].x = -1000;
        SetCapture(desktop);
        SetCursor(icons[x].image);
        InvalidateRect(desktop, NULL, TRUE);
        return TRUE;
    case WM_TILE_NEXT: /* (with a 16-bit program's handle) */
        next_tile.hwnd = NULL;
        for (a = 0; a < area_count; ++a)
            for (c = 0; c < areas[a].count; ++c)
                for (i = 0; i < areas[a].columns[c].count; ++i)
                    if (LOWORD(HandleToULong(areas[a].columns[c].tiles[i].hwnd)) == LOWORD(HandleToULong(hwnd)))
                        next_tile.hwnd = areas[a].columns[c].tiles[i].hwnd;
        next_tile.time = GetTickCount();
        return TRUE;
    }
    if (message < WM_TILE_KEY || message >= WM_TILE_KEY + 8) return FALSE;
    *result = tile_key(message - WM_TILE_KEY, x, y);
    return TRUE;
}

static void refresh(void)
{
    static struct { struct icon found[MAX_ICONS]; int count; } now;
    HWND active = selected >= 0 ? icons[selected].hwnd : NULL;
    BOOL changed = FALSE;
    int i, k;
    memset(&now, 0, sizeof(now));
    EnumWindows(collect, (LPARAM)now.found);
    selected = -1;
    for (i = k = 0; i < icon_count; ++i) /* those that stay keep their places */
    {
        int f;
        for (f = 0; f < now.count && now.found[f].hwnd != icons[i].hwnd; ++f) {}
        if (f == now.count) { changed = TRUE; continue; }
        icons[k++] = icons[i];
    }
    icon_count = k;
    for (i = now.count - 1; i >= 0; --i)
    {
        for (k = 0; k < icon_count && icons[k].hwnd != now.found[i].hwnd; ++k) {}
        if (k < icon_count) continue;
        icons[icon_count].hwnd = now.found[i].hwnd;
        icons[icon_count].title[0] = 0;
        icons[icon_count].image = NULL;
        place(&icons[icon_count], icon_count);
        icon_count++;
        changed = TRUE;
    }
    for (i = 0; i < icon_count; ++i)
    {
        WCHAR title[ARRAYSIZE(icons[i].title)] = L"";
        HICON image = window_icon(icons[i].hwnd);
        InternalGetWindowText(icons[i].hwnd, title, ARRAYSIZE(title));
        if (wcscmp(title, icons[i].title) || image != icons[i].image)
        {
            wcscpy(icons[i].title, title);
            icons[i].image = image;
            changed = TRUE;
        }
        if (icons[i].hwnd == active) selected = i;
    }
    if (changed) InvalidateRect(desktop, NULL, TRUE);
}

static void draw_icon(HDC dc, const struct icon *icon, BOOL active)
{
    int size = GetSystemMetrics(SM_CXICON);
    COLORREF back = GetSysColor(active ? COLOR_ACTIVECAPTION : COLOR_BACKGROUND);
    UINT format = DT_CENTER | DT_WORDBREAK | DT_NOPREFIX;
    RECT rect, text, client;
    cell(&rect, icon);
    if (old == 1)
    {
        /* the active one is on white; no title */
        if (active) PatBlt(dc, rect.left, rect.top, size, size, WHITENESS);
        DrawIconEx(dc, rect.left, rect.top, icon->image, size, size, 0, NULL, DI_NORMAL);
        return;
    }
    if (old)
    {
        DrawIconEx(dc, rect.left, rect.top, icon->image, size, size, 0, NULL, DI_NORMAL);
        if (!active || !icon->title[0]) return;
        /* a box with the title, below the icon and centred, but on the screen */
        SetRectEmpty(&text);
        DrawTextW(dc, icon->title, -1, &text, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        InflateRect(&text, 2, 2);
        GetClientRect(desktop, &client);
        OffsetRect(&text, max(0, (rect.left + rect.right - (text.right - text.left)) / 2) - text.left,
                   min(rect.bottom + 2, client.bottom - 1 - (text.bottom - text.top)) - text.top);
        FillRect(dc, &text, GetSysColorBrush(COLOR_WINDOW));
        FrameRect(dc, &text, GetSysColorBrush(COLOR_WINDOWFRAME));
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        SetBkMode(dc, TRANSPARENT);
        OffsetRect(&text, 3, 3);
        DrawTextW(dc, icon->title, -1, &text, DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
        return;
    }
    DrawIconEx(dc, (rect.left + rect.right - size) / 2, rect.top + 2, icon->image, size, size, 0, NULL, DI_NORMAL);
    if (!icon->title[0]) return;
    rect.top += size + 5;
    text = rect;
    text.bottom = text.top;
    DrawTextW(dc, icon->title, -1, &text, format | DT_CALCRECT);
    if (text.bottom > rect.bottom) text.bottom = rect.bottom;
    OffsetRect(&text, (rect.right - rect.left - (text.right - text.left)) / 2, 0);
    if (text.left < rect.left) text.left = rect.left;
    if (text.right > rect.right) text.right = rect.right;
    InflateRect(&text, 2, 0);
    SetBkColor(dc, back);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &text, NULL, 0, NULL);
    SetTextColor(dc, active ? GetSysColor(COLOR_CAPTIONTEXT) :
                 GetRValue(back) + GetGValue(back) + GetBValue(back) > 3 * 127 ? RGB(0, 0, 0) : RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    rect.bottom = text.bottom;
    DrawTextW(dc, icon->title, -1, &rect, format);
}

static void paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    ICONMETRICSW metrics = { .cbSize = sizeof(metrics) };
    HDC dc = BeginPaint(hwnd, &ps);
    HFONT font, old;
    int i;
    SystemParametersInfoW(SPI_GETICONMETRICS, sizeof(metrics), &metrics, 0);
    font = CreateFontIndirectW(&metrics.lfFont);
    old = SelectObject(dc, font);
    for (i = 0; i < icon_count; ++i) if (i != selected) draw_icon(dc, &icons[i], FALSE);
    if (selected >= 0) draw_icon(dc, &icons[selected], TRUE);
    DeleteObject(SelectObject(dc, old));
    EndPaint(hwnd, &ps);
}

static int hit(int x, int y)
{
    POINT pt = { x, y };
    RECT rect;
    int i;
    for (i = icon_count - 1; i >= 0; --i)
    {
        cell(&rect, &icons[i]);
        if (PtInRect(&rect, pt)) return i;
    }
    return -1;
}

static void select_icon(int index)
{
    if (index == selected) return;
    selected = index;
    InvalidateRect(desktop, NULL, TRUE);
}

static void run_in(const WCHAR *command, const WCHAR *directory)
{
    WCHAR line[1024];
    STARTUPINFOW startup = { .cb = sizeof(startup) };
    PROCESS_INFORMATION process;
    lstrcpynW(line, command, ARRAYSIZE(line));
    if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, directory, &startup, &process)) return;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

static void run(const WCHAR *command)
{
    run_in(command, NULL);
}

/* Task List: taskman.exe runs hidden for the session, as winlogon starts it on
 * NT 3.51, and shows its window at the pointer when its thread is posted SC_TASKLIST. */
static void task_list(void)
{
    HWND list;
    int i;
    if (old) return;
    if (wfw)
    {
        AllowSetForegroundWindow(ASFW_ANY);
        if ((list = FindWindowW(L"#32770", L"Task List"))) SetForegroundWindow(list);
        else run(L"C:\\WINDOWS\\TASKMAN.EXE");
        return;
    }
    if (!(list = FindWindowW(L"#32770", L"Task List")))
    {
        run(L"C:\\windows\\system32\\taskman.exe");
        for (i = 0; i < 30 && !(list = FindWindowW(L"#32770", L"Task List")); ++i) Sleep(100);
    }
    if (!list) return;
    AllowSetForegroundWindow(ASFW_ANY);
    /* its thread's message: a dialog's own would be handled as the dialog's */
    PostThreadMessageW(GetWindowThreadProcessId(list, NULL), WM_SYSCOMMAND, SC_TASKLIST, 0);
    /* it may not take the foreground itself: this process had none of the input */
    for (i = 0; i < 20 && !IsWindowVisible(list); ++i) Sleep(50);
    if (IsWindowVisible(list) && GetForegroundWindow() != list) SwitchToThisWindow(list, TRUE);
}

/* The window menu that a click on an icon opens */
static void icon_menu(int index)
{
    HWND hwnd = icons[index].hwnd;
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    HMENU menu = CreatePopupMenu();
    UINT command;
    RECT rect;
    cell(&rect, &icons[index]);
    if (old)
    {
        /* the window's own, with the items its program has added; Wine shows it here (dlls/win32u/menu.c) */
        DestroyMenu(menu);
        SetPropW(hwnd, L"Win4WineIconPos", ULongToHandle(MAKELONG(rect.left - (old == 2) + (old == 1) + 0x8000, rect.top - 1 + 0x8000)));
        SetForegroundWindow(hwnd);
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_KEYMENU, ' ');
        return;
    }
    AppendMenuW(menu, MF_STRING, SC_RESTORE, L"&Restore");
    AppendMenuW(menu, MF_STRING | MF_GRAYED, SC_MOVE, L"&Move");
    AppendMenuW(menu, MF_STRING | MF_GRAYED, SC_SIZE, L"&Size");
    AppendMenuW(menu, MF_STRING | MF_GRAYED, SC_MINIMIZE, L"Mi&nimize");
    AppendMenuW(menu, MF_STRING | (style & WS_MAXIMIZEBOX ? 0 : MF_GRAYED), SC_MAXIMIZE, L"Ma&ximize");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, SC_CLOSE, L"&Close\tAlt+F4");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, SC_TASKLIST, L"S&witch To...\tCtrl+Esc");
    command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_BOTTOMALIGN, rect.left, rect.top, 0, desktop, NULL);
    DestroyMenu(menu);
    if (command == SC_TASKLIST) task_list();
    else if (command)
    {
        if (command != SC_CLOSE) SetForegroundWindow(hwnd);
        PostMessageW(hwnd, WM_SYSCOMMAND, command, 0);
    }
}

static void CALLBACK window_event(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD thread, DWORD time)
{
    (void)hook; (void)child; (void)thread; (void)time;
    if (old == 1 && object == OBJID_WINDOW && hwnd)
    {
        const struct tile *tile = tile_of(hwnd);
        if (event == EVENT_OBJECT_LOCATIONCHANGE)
        {
            if (tile) PostMessageW(desktop, WM_TILE_FIT, (WPARAM)hwnd, 0);
            return;
        }
        if (event == EVENT_SYSTEM_FOREGROUND)
        {
            /* the active icon is the selected one */
            if (hwnd != desktop) select_icon(icon_of(hwnd));
            /* only one window is zoomed at a time, and nothing else is seen then */
            int a, c, i;
            if (tile && !IsZoomed(hwnd))
                for (a = 0; a < area_count; ++a)
                    for (c = 0; c < areas[a].count; ++c)
                        for (i = 0; i < areas[a].columns[c].count; ++i)
                            if (IsZoomed(areas[a].columns[c].tiles[i].hwnd))
                                ShowWindowAsync(areas[a].columns[c].tiles[i].hwnd, SW_SHOWNOACTIVATE);
            return;
        }
        if (tile && !is_tile(hwnd) && event != EVENT_SYSTEM_MINIMIZEEND)
        {
            remove_tile(hwnd);
            apply_tiles();
        }
    }
    if (object == OBJID_WINDOW && hwnd) SetTimer(desktop, 2, 50, NULL);
}

static LRESULT CALLBACK desktop_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    int x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam), index;
    LRESULT result;
    if (tile_message(message, wparam, lparam, &result)) return result;
    switch (message)
    {
    case WM_ERASEBKGND:
        PaintDesktop((HDC)wparam);
        return TRUE;
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_TIMER:
        if (wparam == 2) KillTimer(hwnd, 2);
        if (old == 1) drop_gone();
        refresh();
        return 0;
    case WM_DISPLAYCHANGE:
        SetWindowPos(hwnd, HWND_BOTTOM, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                     GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN), SWP_NOACTIVATE);
        if (old == 1) tiles_display();
        icon_count = 0; /* new places */
        selected = -1;
        refresh();
        return 0;
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_WINDOWPOSCHANGING:
        ((WINDOWPOS *)lparam)->hwndInsertAfter = HWND_BOTTOM;
        return 0;
    case WM_LBUTTONDOWN:
        if (old == 1 && drag.down) return 0; /* (a click ends "Move" of an icon's menu) */
        index = hit(x, y);
        select_icon(index);
        if (index < 0) return 0;
        drag.down = TRUE;
        drag.moved = FALSE;
        drag.index = index;
        drag.dx = x - icons[index].x;
        drag.dy = y - icons[index].y;
        drag.start.x = x;
        drag.start.y = y;
        SetCapture(hwnd);
        if (old == 1)
        {
            /* the pointer is the icon now, until the button is let go */
            SetForegroundWindow(hwnd);
            drag.home = icons[index].x;
            icons[index].x = -1000;
            SetCursor(icons[index].image);
            InvalidateRect(hwnd, NULL, TRUE);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (!drag.down || drag.index >= icon_count) return 0;
        if (!drag.moved && abs(x - drag.start.x) < GetSystemMetrics(SM_CXDRAG) && abs(y - drag.start.y) < GetSystemMetrics(SM_CYDRAG))
            return 0;
        drag.moved = TRUE;
        if (old == 1) return 0;
        icons[drag.index].x = x - drag.dx;
        icons[drag.index].y = y - drag.dy;
        InvalidateRect(hwnd, NULL, TRUE);
        return 0;
    case WM_LBUTTONUP:
        if (!drag.down) return 0;
        drag.down = FALSE;
        ReleaseCapture();
        if (old == 1)
        {
            SetCursor(LoadCursorW(NULL, IDC_ARROW));
            InvalidateRect(hwnd, NULL, TRUE);
            if (drag.index >= icon_count) return 0;
            if (!drag.moved)
            {
                icons[drag.index].x = drag.home;
                return 0;
            }
        }
        if (old == 1)
        {
            HWND dropped = icons[drag.index].hwnd;
            POINT pt = { x, y };
            icon_to(dropped, x);
            place(&icons[drag.index], icon_count);
            ClientToScreen(hwnd, &pt);
            drop_tile(dropped, pt.x, pt.y);
            return 0;
        }
        /* a menu unless a second click follows */
        if (!drag.moved) SetTimer(hwnd, 3, GetDoubleClickTime(), NULL);
        return 0;
    case WM_LBUTTONDBLCLK:
        KillTimer(hwnd, 3);
        index = hit(x, y);
        if (index < 0) task_list();
        else
        {
            SetForegroundWindow(icons[index].hwnd);
            PostMessageW(icons[index].hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        }
        return 0;
    case WM_KEYDOWN:
        if (old == 1 && drag.down && drag.index < icon_count)
        {
            POINT pt;
            GetCursorPos(&pt);
            if (wparam >= VK_LEFT && wparam <= VK_DOWN)
            {
                result = tile_key(wparam - VK_LEFT, pt.x, pt.y);
                SetCursorPos(GET_X_LPARAM(result), GET_Y_LPARAM(result));
            }
            else if (wparam == VK_RETURN) PostMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(pt.x, pt.y));
            else if (wparam == VK_ESCAPE)
            {
                drag.down = FALSE;
                ReleaseCapture();
                SetCursor(LoadCursorW(NULL, IDC_ARROW));
                place(&icons[drag.index], icon_count);
                InvalidateRect(hwnd, NULL, TRUE);
            }
            return 0;
        }
        if (wparam == VK_RETURN && selected >= 0) PostMessageW(icons[selected].hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        return 0;
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0) == SC_TASKLIST) { task_list(); return 0; }
        if ((wparam & 0xfff0) == SC_CLOSE) return 0;
        if (old == 1 && (wparam & 0xfff0) == SC_KEYMENU)
        {
            if (lparam == ' ' && selected >= 0 && selected < icon_count) icon_menu(selected);
            return 0;
        }
        break;
    case WM_ACTIVATE:
        if (old == 1 && LOWORD(wparam) == WA_INACTIVE) select_icon(-1);
        break;
    case WM_CLOSE: /* Alt+F4 on the desktop */
        ExitWindowsEx(EWX_LOGOFF, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static LRESULT CALLBACK filter(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_TIMER && wparam == 3)
    {
        KillTimer(hwnd, 3);
        if (selected >= 0 && selected < icon_count) icon_menu(selected);
        return 0;
    }
    return desktop_proc(hwnd, message, wparam, lparam);
}

/* Program Manager's groups ---------------------------------------------------- */

static DWORD dde;
static HCONV conversation;

static HDDEDATA CALLBACK dde_callback(UINT type, UINT format, HCONV conv, HSZ a, HSZ b, HDDEDATA data, ULONG_PTR c, ULONG_PTR d)
{
    (void)type; (void)format; (void)conv; (void)a; (void)b; (void)data; (void)c; (void)d;
    return NULL;
}

static BOOL execute(const WCHAR *format, ...)
{
    WCHAR command[2048];
    va_list args;
    va_start(args, format);
    _vsnwprintf(command, ARRAYSIZE(command), format, args);
    va_end(args);
    command[ARRAYSIZE(command) - 1] = 0;
    return DdeClientTransaction((BYTE *)command, (wcslen(command) + 1) * sizeof(WCHAR), conversation, 0, 0, XTYP_EXECUTE,
                                10000, NULL) != NULL;
}

static BOOL connect_progman(void)
{
    HSZ name;
    int i;
    if (!dde && DdeInitializeW(&dde, dde_callback, APPCMD_CLIENTONLY, 0) != DMLERR_NO_ERROR) return FALSE;
    name = DdeCreateStringHandleW(dde, L"PROGMAN", CP_WINUNICODE);
    for (i = 0; i < 100 && !(conversation = DdeConnect(dde, name, name, NULL)); ++i) Sleep(200);
    DdeFreeStringHandle(dde, name);
    return conversation != NULL;
}

/* What was added before: the value GROUP\ITEM of the state key is its command */
static BOOL known(const WCHAR *group, const WCHAR *item, const WCHAR *command)
{
    WCHAR name[512], value[1024];
    DWORD size = sizeof(value);
    _snwprintf(name, ARRAYSIZE(name), L"%ls\\%ls", group, item);
    return !RegGetValueW(HKEY_CURRENT_USER, STATE, name, RRF_RT_REG_SZ, NULL, value, &size) &&
           (!command || !wcscmp(value, command));
}

static void note(const WCHAR *group, const WCHAR *item, const WCHAR *command)
{
    WCHAR name[512];
    HKEY key;
    _snwprintf(name, ARRAYSIZE(name), L"%ls\\%ls", group, item);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, STATE, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL)) return;
    if (command) RegSetValueExW(key, name, 0, REG_SZ, (BYTE *)command, (wcslen(command) + 1) * sizeof(WCHAR));
    else RegDeleteValueW(key, name);
    RegCloseKey(key);
}

static WCHAR current_group[128];
static WCHAR made[64][128];
static int made_count;

/* Windows 3.1 takes the name of the group's file: for Setup's groups that is
 * their own (ACCESSOR.GRP), and Program Manager finds one for the others. */
static BOOL create_group_file(const WCHAR *group)
{
    static const WCHAR *const own[] = { L"Main", L"Accessories", L"Network", L"Games", L"StartUp" };
    int i;
    for (i = 0; i < (int)ARRAYSIZE(own); ++i)
        if (!wcscmp(own[i], group)) return execute(L"[CreateGroup(\"%ls\",\"%.8ls.GRP\")]", group, group);
    return execute(L"[CreateGroup(\"%ls\")]", group);
}

/* Windows 3.1 writes which groups are icons only when it is told to: closed with
 * the Shift key held, Program Manager saves its windows' places and goes on. */
static void save_groups(void)
{
    HWND progman = FindWindowW(L"Progman", NULL);
    DWORD thread = GetWindowThreadProcessId(progman, NULL);
    BYTE keys[256], shift[256];
    DWORD_PTR result;
    if (!progman || !AttachThreadInput(GetCurrentThreadId(), thread, TRUE)) return;
    if (GetKeyboardState(keys))
    {
        memcpy(shift, keys, sizeof(shift));
        shift[VK_SHIFT] = shift[VK_LSHIFT] = 0x80;
        SetKeyboardState(shift);
        if (GetKeyState(VK_SHIFT) < 0)
            SendMessageTimeoutW(progman, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 5000, &result);
        SetKeyboardState(keys);
    }
    AttachThreadInput(GetCurrentThreadId(), thread, FALSE);
}

/* Makes GROUP or, if it is there, the active one */
static BOOL open_group(const WCHAR *group)
{
    int i;
    if (!wcscmp(group, current_group)) return TRUE;
    if (!(wfw ? create_group_file(group) : execute(L"[CreateGroup(\"%ls\",0)]", group))) return FALSE;
    lstrcpynW(current_group, group, ARRAYSIZE(current_group));
    for (i = 0; i < made_count && wcscmp(made[i], group); ++i) {}
    if (i == made_count && made_count < (int)ARRAYSIZE(made) && !known(group, L"", NULL))
    {
        wcscpy(made[made_count++], current_group);
        note(group, L"", L"");
    }
    return TRUE;
}

/* Program Manager counts a group's bytes, icons and all, with 16 bits: past
 * 64 KB it overwrites the group's own items. */
#define PROGMAN_GROUPS L"UNICODE Program Groups"
#define GROUP_ROOM (0x10000 - 0x1800) /* an item with an icon of 32 bits still fits */

/* The file of the group, a "PMCC" one: its size, 0 if there is none */
static DWORD group_file_size(const WCHAR *group)
{
    WIN32_FIND_DATAW data;
    WCHAR path[MAX_PATH], title[128];
    HANDLE find = FindFirstFileW(L"C:\\WINDOWS\\*.GRP", &data);
    DWORD size = 0;
    if (find == INVALID_HANDLE_VALUE) return 0;
    do
    {
        BYTE header[24];
        char name[128] = "";
        FILE *file;
        _snwprintf(path, ARRAYSIZE(path), L"C:\\WINDOWS\\%ls", data.cFileName);
        if (!(file = _wfopen(path, L"rb"))) continue;
        if (fread(header, 1, sizeof(header), file) == sizeof(header) && !memcmp(header, "PMCC", 4) &&
            !fseek(file, header[22] | header[23] << 8, SEEK_SET))
        {
            fread(name, 1, sizeof(name) - 1, file);
            MultiByteToWideChar(CP_ACP, 0, name, -1, title, ARRAYSIZE(title));
            if (!_wcsicmp(title, group)) size = data.nFileSizeLow;
        }
        fclose(file);
    } while (!size && FindNextFileW(find, &data));
    FindClose(find);
    return size;
}

static DWORD group_size(const WCHAR *group)
{
    WCHAR key[256];
    DWORD size = 0;
    if (wfw) return group_file_size(group);
    _snwprintf(key, ARRAYSIZE(key), PROGMAN_GROUPS L"\\%ls", group);
    key[ARRAYSIZE(key) - 1] = 0;
    return RegGetValueW(HKEY_CURRENT_USER, key, NULL, RRF_RT_ANY, NULL, NULL, &size) ? 0 : size;
}

/* The group for NAME of the folder GROUP: GROUP, or when that is full "GROUP 2" and so on */
static void group_for(const WCHAR *group, const WCHAR *name, WCHAR *out, int size)
{
    WCHAR try[128];
    BOOL found = FALSE;
    int i;
    for (i = 1; i < 20; ++i)
    {
        if (i == 1) lstrcpynW(try, group, ARRAYSIZE(try));
        else _snwprintf(try, ARRAYSIZE(try), L"%.110ls %d", group, i);
        if (known(try, name, NULL)) { lstrcpynW(out, try, size); return; }
        if (!found && group_size(try) < GROUP_ROOM)
        {
            found = TRUE;
            lstrcpynW(out, try, size);
        }
    }
    if (!found) lstrcpynW(out, group, size);
}

/* Groups that grew past the limit before it was heeded are made anew: Program
 * Manager would call them damaged. Before it starts. */
static void drop_broken_groups(void)
{
    static const WCHAR list[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Program Manager\\UNICODE Groups";
    static WCHAR names[1024][256];
    WCHAR group[128], value[128];
    DWORD i, size, bytes;
    HKEY groups, key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, PROGMAN_GROUPS, 0, KEY_READ, &groups)) return;
    for (i = 0; size = ARRAYSIZE(group), !RegEnumKeyExW(groups, i, group, &size, NULL, NULL, NULL, NULL); ++i)
    {
        int count = 0, k;
        DWORD index;
        if (group_size(group) < 0x10000 || !known(group, L"", NULL)) continue;
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, STATE, 0, KEY_READ | KEY_SET_VALUE, &key))
        {
            for (index = 0; count < (int)ARRAYSIZE(names); ++index)
            {
                size = ARRAYSIZE(names[0]);
                if (RegEnumValueW(key, index, names[count], &size, NULL, NULL, NULL, NULL)) break;
                if (!wcsncmp(names[count], group, wcslen(group)) && names[count][wcslen(group)] == '\\') count++;
            }
            for (k = 0; k < count; ++k) RegDeleteValueW(key, names[k]);
            RegCloseKey(key);
        }
        if (!RegOpenKeyExW(HKEY_CURRENT_USER, list, 0, KEY_READ | KEY_SET_VALUE, &key))
        {
            for (index = 0;; ++index)
            {
                size = ARRAYSIZE(names[0]);
                bytes = sizeof(value) - sizeof(WCHAR);
                memset(value, 0, sizeof(value));
                if (RegEnumValueW(key, index, names[0], &size, NULL, NULL, (BYTE *)value, &bytes)) break;
                if (wcscmp(value, group)) continue;
                RegDeleteValueW(key, names[0]);
                break;
            }
            RegCloseKey(key);
        }
        if (RegDeleteKeyW(HKEY_CURRENT_USER, wcscat(wcscpy(names[0], PROGMAN_GROUPS L"\\"), group))) continue;
        i = -1; /* the keys have moved */
    }
    RegCloseKey(groups);
}

static void add_item(const WCHAR *group, const WCHAR *name, const WCHAR *command, const WCHAR *icon, int index, int x, int y,
                     const WCHAR *directory)
{
    WCHAR state[1024];
    _snwprintf(state, ARRAYSIZE(state), L"%ls|%ls,%d", command, icon, index);
    state[ARRAYSIZE(state) - 1] = 0;
    if (known(group, name, state) || !open_group(group)) return;
    if (known(group, name, NULL)) execute(L"[DeleteItem(\"%ls\")]", name);
    if (icon[0]) execute(L"[AddItem(\"%ls\",\"%ls\",\"%ls\",%d,%d,%d,\"%ls\")]", command, name, icon, index, x, y, directory);
    else execute(L"[AddItem(\"%ls\",\"%ls\",,,%d,%d,\"%ls\")]", command, name, x, y, directory);
    note(group, name, state);
}

/* Setup's groups: GROUP, NAME, COMMAND, ICON, INDEX, X, Y between tabs, UTF-8.
 * Program Manager puts a new item first: w4w nt351 lists them from the last. */
static void setup_groups(void)
{
    FILE *file = _wfopen(L"C:\\win2k\\groups.tsv", L"rt, ccs=UTF-8");
    WCHAR line[1024];
    if (!file) return;
    while (fgetws(line, ARRAYSIZE(line), file))
    {
        WCHAR *field[7] = { line, L"", L"", L"", L"0", L"-1", L"-1" }, *p = line;
        int count = 1;
        line[wcscspn(line, L"\r\n")] = 0;
        while (count < 7 && (p = wcschr(p, '\t'))) { *p++ = 0; field[count++] = p; }
        if (!field[1][0]) { if (line[0] && !known(field[0], L"", NULL)) open_group(field[0]); }
        else if (!known(field[0], field[1], NULL)) add_item(field[0], field[1], field[2], field[3], _wtoi(field[4]), _wtoi(field[5]), _wtoi(field[6]), L"");
    }
    fclose(file);
}

static WCHAR (*seen)[256];
static int seen_count, seen_size;

static void see(const WCHAR *group, const WCHAR *name)
{
    if (seen_count == seen_size)
    {
        void *more = realloc(seen, (seen_size = seen_size * 2 + 64) * sizeof(*seen));
        if (!more) { seen_size = seen_count; return; }
        seen = more;
    }
    _snwprintf(seen[seen_count], 256, L"%ls\\%ls", group, name);
    seen[seen_count++][255] = 0;
}

/* Items that wait for session/linux-apps.c to write their icons again: those
 * of 32 bits, from before it made small ones for Program Manager, fill a group. */
static int postponed;
static BOOL wait_icons = TRUE;

static BOOL large_icon(const WCHAR *icon)
{
    BYTE header[14] = {0};
    DWORD size;
    HANDLE file;
    if (_wcsnicmp(icon, L"C:\\xp\\linux-apps\\icons\\", 23)) return FALSE;
    file = CreateFileW(icon, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    if (!ReadFile(file, header, sizeof(header), &size, NULL)) size = 0;
    CloseHandle(file);
    return size == sizeof(header) && header[12] == 32; /* the first image's bits */
}

static void add_link(const WCHAR *path, const WCHAR *file, const WCHAR *group)
{
    WCHAR target[MAX_PATH] = L"", args[INFOTIPSIZE] = L"", icon[MAX_PATH] = L"", dir[MAX_PATH] = L"", name[128], command[1024], placed[128];
    IPersistFile *persist;
    IShellLinkW *link;
    int index = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&link))) return;
    if (SUCCEEDED(IShellLinkW_QueryInterface(link, &IID_IPersistFile, (void **)&persist)))
    {
        if (SUCCEEDED(IPersistFile_Load(persist, path, STGM_READ)))
        {
            IShellLinkW_GetPath(link, target, ARRAYSIZE(target), NULL, 0);
            IShellLinkW_GetArguments(link, args, ARRAYSIZE(args));
            IShellLinkW_GetWorkingDirectory(link, dir, ARRAYSIZE(dir));
            IShellLinkW_GetIconLocation(link, icon, ARRAYSIZE(icon), &index);
        }
        IPersistFile_Release(persist);
    }
    IShellLinkW_Release(link);
    if (!target[0]) return;
    lstrcpynW(name, file, ARRAYSIZE(name));
    if (wcsrchr(name, '.')) *wcsrchr(name, '.') = 0;
    if (wcschr(name, '"') || wcschr(args, '"')) /* the DDE command's own quotes: the link itself */
        _snwprintf(command, ARRAYSIZE(command), L"%ls", path);
    else _snwprintf(command, ARRAYSIZE(command), args[0] ? L"%ls %ls" : L"%ls", target, args);
    command[ARRAYSIZE(command) - 1] = 0;
    if (!icon[0]) lstrcpynW(icon, target, ARRAYSIZE(icon));
    group_for(group, name, placed, ARRAYSIZE(placed));
    see(placed, name);
    if (wait_icons && !known(placed, name, NULL) && large_icon(icon)) postponed++;
    else add_item(placed, name, command, icon, index, -1, -1, dir);
}

/* A folder of the Start menu is a group, its subfolders groups of their own */
static void mirror(const WCHAR *folder, const WCHAR *group, int depth)
{
    WCHAR pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;
    if (_snwprintf(pattern, ARRAYSIZE(pattern), L"%ls\\*", folder) < 0) return;
    if ((find = FindFirstFileW(pattern, &data)) == INVALID_HANDLE_VALUE) return;
    do
    {
        WCHAR *dot = wcsrchr(data.cFileName, '.');
        if (data.cFileName[0] == '.' || _snwprintf(path, ARRAYSIZE(path), L"%ls\\%ls", folder, data.cFileName) < 0) continue;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (depth < 4) mirror(path, data.cFileName, depth + 1);
        }
        else if (dot && !_wcsicmp(dot, L".lnk")) add_link(path, data.cFileName, group);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

/* Items made here whose shortcut is gone. Setup's have no shortcut. */
static void remove_gone(void)
{
    static WCHAR gone[128][512];
    WCHAR name[512], value[1024];
    DWORD i, size, bytes;
    int count = 0, k;
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, STATE L"\\Mirrored", 0, KEY_READ, &key)) return;
    for (i = 0; count < (int)ARRAYSIZE(gone); ++i)
    {
        size = ARRAYSIZE(name);
        bytes = sizeof(value);
        if (RegEnumValueW(key, i, name, &size, NULL, NULL, (BYTE *)value, &bytes)) break;
        for (k = 0; k < seen_count && _wcsicmp(seen[k], name); ++k) {}
        if (k == seen_count) wcscpy(gone[count++], name);
    }
    RegCloseKey(key);
    for (k = 0; k < count; ++k)
    {
        WCHAR *item = wcschr(gone[k], '\\');
        if (!item) continue;
        *item++ = 0;
        if (known(gone[k], item, NULL) && open_group(gone[k])) execute(L"[DeleteItem(\"%ls\")]", item);
        note(gone[k], item, NULL);
    }
}

static void sync_groups(void)
{
    static const int folders[] = { CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS };
    WCHAR path[MAX_PATH];
    HKEY key;
    int i;
    current_group[0] = 0;
    made_count = seen_count = postponed = 0;
    if (!connect_progman()) return;
    setup_groups();
    for (i = 0; i < (int)ARRAYSIZE(folders); ++i)
        if (SHGetFolderPathW(NULL, folders[i], NULL, 0, path) == S_OK) mirror(path, L"Programs", 0);
    remove_gone();
    /* what is a shortcut's now, for the next time */
    RegDeleteKeyW(HKEY_CURRENT_USER, STATE L"\\Mirrored");
    if (!RegCreateKeyExW(HKEY_CURRENT_USER, STATE L"\\Mirrored", 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
    {
        for (i = 0; i < seen_count; ++i) RegSetValueExW(key, seen[i], 0, REG_SZ, (BYTE *)L"", sizeof(WCHAR));
        RegCloseKey(key);
    }
    /* new groups are icons, but the first is open, as after NT Setup */
    for (i = 0; i < made_count; ++i)
        execute(L"[ShowGroup(\"%ls\",%d)]", made[i], wcscmp(made[i], L"Main") ? 6 : 1);
    if (current_group[0]) execute(L"[ShowGroup(\"Main\",5)]");
    if (wfw && made_count) save_groups();
    DdeDisconnect(conversation);
    conversation = NULL;
}

/* The MS-DOS Executive's folder of programs ------------------------------------ */

#define PROGRAMS L"C:\\PROGRAMS"

struct entry { WCHAR name[128], file[14], first[128]; BOOL folder; FILETIME time; };

/* The words of NAME in capital letters, without what a file's name in DOS cannot have */
static int plain_words(const WCHAR *name, char words[8][64])
{
    char text[128];
    BOOL lost = FALSE;
    int count = 0, length = 0, i;
    if (!WideCharToMultiByte(20127, 0, name, -1, text, sizeof(text), "\1", &lost)) return 0;
    for (i = 0; text[i] && count < 8; ++i)
    {
        if (isalnum((unsigned char)text[i]))
        {
            if (length < 63) words[count][length++] = toupper((unsigned char)text[i]);
        }
        else if (text[i] != '\'' && text[i] != 1 && length)
        {
            words[count++][length] = 0;
            length = 0;
        }
    }
    if (length && count < 8) words[count++][length] = 0;
    /* what session/linux-apps.c puts behind the names of all of them */
    if (count > 1 && !strcmp(words[count - 1], "LINUX") && strstr(text, "(Linux)")) count--;
    return count;
}

/* Names of eight letters: the first word, or where others begin with it, four
 * letters of the first and of the last; and a number behind what is there already. */
static void name_entries(struct entry *entries, int count)
{
    int i, k, n;
    for (i = 0; i < count; ++i)
    {
        char words[8][64], base[16];
        int number = plain_words(entries[i].name, words), same = 0;
        entries[i].first[0] = 0;
        if (number) MultiByteToWideChar(CP_ACP, 0, words[0], -1, entries[i].first, ARRAYSIZE(entries[i].first));
        for (k = 0; k < count; ++k)
        {
            char other[8][64];
            if (k != i && number && plain_words(entries[k].name, other) && !strcmp(other[0], words[0])) same++;
        }
        if (!number) strcpy(base, "PROGRAM");
        else if (number == 1 || !same) snprintf(base, sizeof(base), "%.8s", words[0]);
        else snprintf(base, sizeof(base), "%.4s%.4s", words[0], words[number - 1]);
        for (n = 1;; ++n)
        {
            char file[32], digits[16] = "";
            if (n > 1) snprintf(digits, sizeof(digits), "%d", n);
            snprintf(file, sizeof(file), "%.*s%s%s", (int)(8 - strlen(digits)), base, digits, entries[i].folder ? "" : ".LNK");
            MultiByteToWideChar(CP_ACP, 0, file, -1, entries[i].file, ARRAYSIZE(entries[i].file));
            for (k = 0; k < i && wcscmp(entries[k].file, entries[i].file); ++k) {}
            if (k == i) break;
        }
    }
}

/* A folder made here holds a list of what else was, so that a user's own files stay */
static void mirror_files(const WCHAR *const *sources, int source_count, const WCHAR *target, int depth)
{
    static const WCHAR state[] = L"Software\\win4wine\\ProgramFiles";
    struct entry *entries = NULL;
    WCHAR path[MAX_PATH], from[MAX_PATH], value[1024];
    WIN32_FIND_DATAW data;
    int count = 0, room = 0, s, i;
    HANDLE find;
    HKEY key;

    for (s = 0; s < source_count; ++s)
    {
        if (_snwprintf(path, ARRAYSIZE(path), L"%ls\\*", sources[s]) < 0) continue;
        if ((find = FindFirstFileW(path, &data)) == INVALID_HANDLE_VALUE) continue;
        do
        {
            WCHAR *dot = wcsrchr(data.cFileName, '.');
            BOOL folder = !!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
            if (data.cFileName[0] == '.' || (!folder && (!dot || _wcsicmp(dot, L".lnk")))) continue;
            if (!folder) *dot = 0;
            for (i = 0; i < count && (entries[i].folder != folder || _wcsicmp(entries[i].name, data.cFileName)); ++i) {}
            if (i < count) continue; /* the user's and everyone's folder of one name */
            if (count == room)
            {
                void *more = realloc(entries, (room = room * 2 + 64) * sizeof(*entries));
                if (!more) break;
                entries = more;
            }
            lstrcpynW(entries[count].name, data.cFileName, ARRAYSIZE(entries[count].name));
            entries[count].folder = folder;
            entries[count++].time = data.ftLastWriteTime;
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    name_entries(entries, count);
    CreateDirectoryW(target, NULL);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, state, 0, NULL, 0, KEY_READ | KEY_SET_VALUE, NULL, &key, NULL)) { free(entries); return; }
    for (i = 0; i < count; ++i)
    {
        if (_snwprintf(path, ARRAYSIZE(path), L"%ls\\%ls", target, entries[i].file) < 0) continue;
        if (entries[i].folder)
        {
            WCHAR folders[2][MAX_PATH];
            const WCHAR *list[2] = { folders[0], folders[1] };
            for (s = 0; s < source_count; ++s) _snwprintf(folders[s], MAX_PATH, L"%ls\\%ls", sources[s], entries[i].name);
            if (depth < 4) mirror_files(list, source_count, path, depth + 1);
        }
        else for (s = 0; s < source_count; ++s)
        {
            WIN32_FILE_ATTRIBUTE_DATA there;
            if (_snwprintf(from, ARRAYSIZE(from), L"%ls\\%ls.lnk", sources[s], entries[i].name) < 0 ||
                GetFileAttributesW(from) == INVALID_FILE_ATTRIBUTES) continue;
            if (!GetFileAttributesExW(path, GetFileExInfoStandard, &there) || CompareFileTime(&there.ftLastWriteTime, &entries[i].time))
                CopyFileW(from, path, FALSE);
            break;
        }
        RegSetValueExW(key, path, 0, REG_SZ, (BYTE *)entries[i].name, (wcslen(entries[i].name) + 1) * sizeof(WCHAR));
    }
    /* what has gone from the menu */
    for (i = 0;; ++i)
    {
        DWORD size = ARRAYSIZE(path), bytes = sizeof(value);
        int k, length = wcslen(target);
        if (RegEnumValueW(key, i, path, &size, NULL, NULL, (BYTE *)value, &bytes)) break;
        if (_wcsnicmp(path, target, length) || path[length] != '\\' || wcschr(path + length + 1, '\\')) continue;
        for (k = 0; k < count && _wcsicmp(entries[k].file, path + length + 1); ++k) {}
        if (k < count) continue;
        if (GetFileAttributesW(path) & FILE_ATTRIBUTE_DIRECTORY)
        {
            mirror_files(NULL, 0, path, depth + 1);
            RemoveDirectoryW(path);
        }
        else DeleteFileW(path);
        RegDeleteValueW(key, path);
        i = -1;
    }
    RegCloseKey(key);
    free(entries);
}

static void sync_files(void)
{
    static const int folders[] = { CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS };
    static WCHAR paths[2][MAX_PATH];
    const WCHAR *list[2];
    int i, count = 0;
    for (i = 0; i < (int)ARRAYSIZE(folders); ++i)
        if (SHGetFolderPathW(NULL, folders[i], NULL, 0, paths[count]) == S_OK) { list[count] = paths[count]; count++; }
    if (count) mirror_files(list, count, PROGRAMS, 0);
}

/* WaitForMultipleObjects that answers what is sent to this thread's windows
 * (DDE's and COM's), or a log off would wait for them. */
static DWORD wait_changes(int count, const HANDLE *change, DWORD timeout)
{
    DWORD end = GetTickCount() + timeout, result;
    MSG message;
    for (;;)
    {
        DWORD left = timeout == INFINITE ? INFINITE : (int)(end - GetTickCount()) > 0 ? end - GetTickCount() : 0;
        result = MsgWaitForMultipleObjects(count, change, FALSE, left, QS_ALLINPUT);
        if (result != WAIT_OBJECT_0 + count) return result;
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
}

static DWORD WINAPI group_thread(void *unused)
{
    static const int folders[] = { CSIDL_COMMON_PROGRAMS, CSIDL_PROGRAMS };
    HANDLE change[2];
    WCHAR path[MAX_PATH];
    int count = 0, i;
    DWORD start;
    (void)unused;
    CoInitialize(NULL);
    for (i = 0; i < (int)ARRAYSIZE(folders); ++i)
    {
        if (SHGetFolderPathW(NULL, folders[i], NULL, 0, path) != S_OK) continue;
        change[count] = FindFirstChangeNotificationW(path, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                                                 FILE_NOTIFY_CHANGE_LAST_WRITE);
        if (change[count] != INVALID_HANDLE_VALUE) count++;
    }
    for (;;)
    {
        if (old) sync_files();
        else sync_groups();
        if (!count) return 0;
        if (wait_changes(count, change, postponed ? 60000 : INFINITE) == WAIT_TIMEOUT)
        {
            wait_icons = FALSE; /* they stay as they are */
            continue;
        }
        start = GetTickCount();
        do /* until nothing changed for two seconds; the first login's many programs show as they come */
        {
            for (i = 0; i < count; ++i)
                if (!WaitForSingleObject(change[i], 0)) FindNextChangeNotification(change[i]);
        } while ((!old || GetTickCount() - start < 4000) && wait_changes(count, change, 2000) != WAIT_TIMEOUT);
    }
}

/* The Display applet ---------------------------------------------------------- */

/* It names the screen by its DOS device, looks up the driver's key by that and
 * writes the chosen mode there, for the next start of Windows NT. Here the mode
 * is set at once, and the applet's question whether to restart is answered. */
static BOOL chosen_mode(HKEY key, DEVMODEW *mode)
{
    static const WCHAR *const names[] = { L"DefaultSettings.XResolution", L"DefaultSettings.YResolution",
                                          L"DefaultSettings.BitsPerPel", L"DefaultSettings.VRefresh" };
    DWORD value[4], size, i;
    for (i = 0; i < 4; ++i)
    {
        size = sizeof(value[i]);
        if (RegGetValueW(key, NULL, names[i], RRF_RT_REG_DWORD, NULL, &value[i], &size)) return FALSE;
    }
    memset(mode, 0, sizeof(*mode));
    mode->dmSize = sizeof(*mode);
    mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    mode->dmPelsWidth = value[0];
    mode->dmPelsHeight = value[1];
    mode->dmBitsPerPel = value[2];
    if (value[3] > 1) /* 0 and 1: the hardware's default */
    {
        mode->dmFields |= DM_DISPLAYFREQUENCY;
        mode->dmDisplayFrequency = value[3];
    }
    return value[0] && value[1];
}

static DWORD WINAPI display_thread(void *unused)
{
    static const WCHAR prefix[] = L"\\Registry\\Machine\\";
    WCHAR path[512] = L"";
    DWORD size;
    BOOL first = TRUE;
    DISPLAY_DEVICEW device = { .cb = sizeof(device) };
    DEVMODEW mode;
    HANDLE change;
    HKEY key;
    DWORD i;
    (void)unused;
    for (i = 0; EnumDisplayDevicesW(NULL, i, &device, 0); ++i)
    {
        WCHAR target[32];
        _snwprintf(target, ARRAYSIZE(target), L"\\Device\\Video%u", (unsigned)i);
        if (!wcsncmp(device.DeviceName, L"\\\\.\\", 4)) DefineDosDeviceW(DDD_RAW_TARGET_PATH, device.DeviceName + 4, target);
    }
    change = CreateEventW(NULL, FALSE, FALSE, NULL);
    /* Wine makes the key anew when the monitors change, and tells no one who watches the old one. */
    for (;; Sleep(500))
    {
        size = sizeof(path);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\VIDEO", L"\\Device\\Video0", RRF_RT_REG_SZ, NULL, path, &size) ||
            _wcsnicmp(path, prefix, wcslen(prefix)) ||
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, path + wcslen(prefix), 0, KEY_READ | KEY_SET_VALUE, &key)) continue;
        if (first) RegDeleteValueW(key, L"DefaultSettings.VRefresh"); /* what a session that ended meanwhile left */
        first = FALSE;
        ResetEvent(change);
        while (!RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, change, TRUE))
        {
            HWND question = NULL;
            if (!chosen_mode(key, &mode))
            {
                LSTATUS status = ERROR_SUCCESS;
                while (!status && WaitForSingleObject(change, 2000) == WAIT_TIMEOUT)
                    status = RegQueryInfoKeyW(key, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
                if (status) break;
                continue;
            }
            RegDeleteValueW(key, L"DefaultSettings.VRefresh"); /* the last one the applet writes: taken */
            if (ChangeDisplaySettingsExW(NULL, &mode, NULL, CDS_UPDATEREGISTRY, NULL) != DISP_CHANGE_SUCCESSFUL) continue;
            for (i = 0; i < 30 && !(question = FindWindowW((const WCHAR *)32770, L"Display Settings Change")); ++i) Sleep(100);
            if (question) PostMessageW(question, WM_COMMAND, IDCANCEL, 0);
        }
        RegCloseKey(key);
    }
    return 0;
}

/* The programs --------------------------------------------------------------- */

/* The Run keys, which NT 3.51 had not, but today's programs use */
static void run_keys(HKEY root)
{
    WCHAR name[256], command[1024], full[1024];
    DWORD i, size, bytes, type;
    HKEY key;
    if (RegOpenKeyExW(root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &key)) return;
    for (i = 0;; ++i)
    {
        size = ARRAYSIZE(name);
        bytes = sizeof(command) - sizeof(WCHAR);
        memset(command, 0, sizeof(command));
        if (RegEnumValueW(key, i, name, &size, NULL, &type, (BYTE *)command, &bytes)) break;
        if (type == REG_EXPAND_SZ && ExpandEnvironmentStringsW(command, full, ARRAYSIZE(full))) run(full);
        else if (type == REG_SZ) run(command);
    }
    RegCloseKey(key);
}

static DWORD WINAPI progman_thread(void *unused)
{
    int fast = 0;
    (void)unused;
    while (fast < 5)
    {
        WCHAR line[MAX_PATH];
        STARTUPINFOW startup = { .cb = sizeof(startup) };
        PROCESS_INFORMATION process;
        DWORD started = GetTickCount();
        wcscpy(line, old ? L"C:\\WINDOWS\\MSDOS.EXE" : wfw ? L"C:\\WINDOWS\\PROGMAN.EXE" : L"C:\\windows\\system32\\progman.exe");
        if (CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, old ? L"C:\\WINDOWS" : NULL, &startup, &process))
        {
            CloseHandle(process.hThread);
            WaitForSingleObject(process.hProcess, INFINITE);
            CloseHandle(process.hProcess);
        }
        fast = GetTickCount() - started < 5000 ? fast + 1 : 0;
        Sleep(1000);
    }
    ExitProcess(1); /* the session starts the shell again */
}

int WINAPI wWinMain(HINSTANCE self, HINSTANCE previous, WCHAR *line, int show)
{
    WNDCLASSW class = { CS_DBLCLKS, filter, 0, 0, self, NULL, LoadCursorW(NULL, IDC_ARROW), NULL, NULL, DESKTOP_CLASS };
    MSG message;
    (void)previous; (void)show;
    WCHAR version[16] = L"";
    instance = self;
    wfw = GetEnvironmentVariableW(L"WIN4WINE_SHELL_VERSION", version, ARRAYSIZE(version)) == 6 && !wcscmp(version, L"wfw311");
    old = !wcscmp(version, L"win211") ? 2 : !wcscmp(version, L"win101");
    if (line && *line && old)
    {
        /* the MS-DOS Executive opens the current directory, too */
        WCHAR folder[1024];
        lstrcpynW(folder, line + (*line == '"'), ARRAYSIZE(folder));
        if (folder[0] && folder[wcslen(folder) - 1] == '"') folder[wcslen(folder) - 1] = 0;
        run_in(L"C:\\WINDOWS\\MSDOS.EXE", folder);
        return 0;
    }
    if (line && *line)
    {
        /* File Manager takes no folder: it opens the current directory */
        WCHAR folder[1024];
        lstrcpynW(folder, line + (*line == '"'), ARRAYSIZE(folder));
        if (folder[0] && folder[wcslen(folder) - 1] == '"') folder[wcslen(folder) - 1] = 0;
        run_in(wfw ? L"C:\\WINDOWS\\WINFILE.EXE" : L"C:\\windows\\system32\\winfile.exe", folder);
        return 0;
    }
    RegisterClassW(&class);
    desktop = CreateWindowExW(WS_EX_TOOLWINDOW, DESKTOP_CLASS, L"", WS_POPUP | WS_CLIPSIBLINGS,
                              GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                              GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN), NULL, NULL, self, NULL);
    if (!desktop) return 1;
    if (old == 1) EnumDisplayMonitors(NULL, NULL, add_area, 0);
    SetShellWindow(desktop);
    ShowWindow(desktop, SW_SHOWNOACTIVATE);
    if (old == 1)
    {
        WNDCLASSW line_class = { 0, line_proc, 0, 0, self, NULL, NULL, NULL, NULL, L"Win4WineTileLine" };
        RegisterClassW(&line_class);
        SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
    SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, window_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetTimer(desktop, 1, 1000, NULL); /* a window minimized without an event */
    if (!old) drop_broken_groups();
    CloseHandle(CreateThread(NULL, 0, progman_thread, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, group_thread, NULL, 0, NULL));
    if (!wfw && !old)
    {
        CloseHandle(CreateThread(NULL, 0, display_thread, NULL, 0, NULL));
        run(L"C:\\windows\\system32\\taskman.exe");
    }
    run_keys(HKEY_LOCAL_MACHINE);
    run_keys(HKEY_CURRENT_USER);
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
