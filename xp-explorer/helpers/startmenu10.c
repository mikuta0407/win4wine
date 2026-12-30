/* Windows 10's Start menu and search pane (win4wine), a part of startscreen.exe.
 *
 * The real ones are programs of the Windows Runtime (ShellExperienceHost.exe,
 * SearchUI.exe), which do not run in Wine. These stand in for them: written for
 * win4wine, with the measures and colours of the first Windows 10 (build
 * 10240): the user, the programs used most, those added lately, the places, all
 * programs by letter, and tiles that the user pins and unpins. Typing opens the
 * search pane, and so does Explorer's search box, which the pane then covers.
 *
 * The menu is translucent, over a blur of what is behind it: Explorer's own way
 * for its taskbar (SetWindowCompositionAttribute's accent policy), which Wine
 * hands to the session's compositor. Its picture is made here with its alpha,
 * as GDI's text has none. Where nothing composes, the menu is opaque. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <wchar.h>

#include "startscreen.h"
#include "canvas10.h"

#define KEY L"Software\\Win4Wine\\Start"
#define CONTROL_PANEL L"shell:::{26EE0668-A00A-44D7-9371-BEB064C98683}"
#define COMPUTER L"shell:::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"
#define SEARCH L"search" /* the tile */

enum { WIDTH = 889, HEIGHT = 583, LIST = 222, ROW = 36, TILES = 240, CELL = 104, PANE = 392, STRIP = 48 };
enum { TIMER_MOVE = 1 };
enum kind { NOTHING, PROGRAM, FOLDER, USER, FILES, SETTINGS, POWER, ALL, BACK, TILE, COMMAND };
enum command { SLEEP = 1, SHUTDOWN, RESTART, LOCK, SIGNOUT, PIN, UNPIN, WIDER, SMALLER, LOCATION };
enum popup { NO_POPUP, POWER_POPUP, USER_POPUP, PROGRAM_POPUP };

/* what the last picture has under the mouse, in its order */
struct element { RECT rect; enum kind kind; int index; BOOL popup, list; };
struct tile { WCHAR target[MAX_PATH]; BOOL wide; };
struct line { const WCHAR *text; enum command command; };

static HWND menu, pane, edit;
static WNDPROC edit_proc;
static int base_x, base_y;
static HFONT font, font_letter, font_symbols, font_tile_symbols, font_user;
static HFONT font_text, font_bold, font_small, font_heading, font_title;
static WCHAR user_name[128];
static COLORREF accent;
static BOOL glass, all_programs;
static struct element elements[1024];
static int element_count, hot = -1, slide, scroll, scroll_to, content, open_folder = -1;
static struct tile tiles[64];
static int tile_count;
static enum popup popup;
static int popup_index;
static POINT popup_at;
static struct line lines[6];
static int line_count;
static DWORD closed_at, pane_closed_at;

/* the search */
static WCHAR query[128];
static int results[64], result_count, result = -1;
static BOOL runs; /* the query names a program: "Run command" */

/* ---- the picture with its alpha ---- */

/* The icon's pixels, premultiplied */
static DWORD *read_icon(HICON icon, int *size)
{
    ICONINFO info;
    BITMAP bitmap;
    DWORD *pixels = NULL, *outline = NULL, any = 0;
    int count;
    HDC dc;

    if (!icon || !GetIconInfo(icon, &info)) return NULL;
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) && bitmap.bmWidth == bitmap.bmHeight &&
        (dc = GetDC(NULL)))
    {
        BITMAPINFO header = picture_info(bitmap.bmWidth, bitmap.bmHeight);
        count = bitmap.bmWidth * bitmap.bmHeight;
        pixels = calloc(count, sizeof(*pixels));
        outline = calloc(count, sizeof(*outline));
        if (pixels && outline)
        {
            GetDIBits(dc, info.hbmColor, 0, bitmap.bmHeight, pixels, &header, DIB_RGB_COLORS);
            GetDIBits(dc, info.hbmMask, 0, bitmap.bmHeight, outline, &header, DIB_RGB_COLORS);
            for (int i = 0; i < count; i++) any |= pixels[i] >> 24;
            for (int i = 0; i < count; i++)
            {
                DWORD alpha = any ? pixels[i] >> 24 : outline[i] & 0xffffff ? 0 : 255, out = alpha << 24;
                for (int shift = 0; shift < 24; shift += 8) out |= ((pixels[i] >> shift & 255) * alpha + 127) / 255 << shift;
                pixels[i] = out;
            }
            *size = bitmap.bmWidth;
        }
        else { free(pixels); pixels = NULL; }
        free(outline);
        ReleaseDC(NULL, dc);
    }
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return pixels;
}

/* ITEM's icon, SIZE wide: each pixel is the mean of what it covers */
static void draw_icon(struct item *item, int left, int top, int size, const RECT *clip)
{
    RECT all = {0, 0, wide, high};
    int from;

    if (!item->pixels && !(item->pixels = read_icon(item->icon, &item->pixels_size))) return;
    if (!clip) clip = &all;
    from = item->pixels_size;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            double sum[4] = {0}, weight = 0, x0 = (double)x * from / size, x1 = (double)(x + 1) * from / size;
            double y0 = (double)y * from / size, y1 = (double)(y + 1) * from / size;
            POINT at = {left + x, top + y};
            DWORD color = 0;

            if (!PtInRect(clip, at) || !PtInRect(&all, at)) continue;
            for (int v = (int)y0; v < from && v < y1; v++)
                for (int u = (int)x0; u < from && u < x1; u++)
                {
                    double part = (min(v + 1, y1) - max(v, y0)) * (min(u + 1, x1) - max(u, x0));
                    for (int i = 0; i < 4; i++) sum[i] += part * (item->pixels[v * from + u] >> 8 * i & 255);
                    weight += part;
                }
            for (int i = 0; i < 4; i++) color |= (DWORD)(sum[i] / weight + .5) << 8 * i;
            bits[at.y * wide + at.x] = over(bits[at.y * wide + at.x], color, 255);
        }
}

static void draw_circle(int left, int top, int size, COLORREF color)
{
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            int in = 0;
            for (int i = 0; i < 16; i++)
            {
                double u = x + (i % 4 + .5) / 4 - size / 2., v = y + (i / 4 + .5) / 4 - size / 2.;
                in += u * u + v * v <= size * size / 4.;
            }
            if (left + x < wide && top + y < high && top + y >= 0)
                bits[(top + y) * wide + left + x] = over(bits[(top + y) * wide + left + x], solid(color), in * 255 / 16);
        }
}

/* ---- the programs ---- */

static BOOL is_folder(const WCHAR *target)
{
    return !lstrcmpW(target, SEARCH) || !wcsncmp(target, L"shell:", 6);
}

static int find_item(const WCHAR *target)
{
    for (int i = 0; i < items.count; i++) if (!lstrcmpiW(items.list[i].target, target)) return i;
    return -1;
}

static DWORD uses(const WCHAR *target)
{
    DWORD count = 0, size = sizeof(count);
    RegGetValueW(HKEY_CURRENT_USER, KEY L"\\Use", target, RRF_RT_REG_DWORD, NULL, &count, &size);
    return count;
}

/* The programs used most. A new user's are Windows' own first ones. */
static int most_used(int *list, int size)
{
    static const WCHAR *const first[] = {L"Snipping Tool.lnk", L"Paint.lnk", L"Notepad.lnk"};
    DWORD count[8] = {0};
    int found = 0, i, k;

    for (i = 0; i < items.count; i++)
    {
        DWORD used = uses(items.list[i].target);
        if (!used) continue;
        for (k = found; k && count[k - 1] < used; k--)
            if (k < size) { count[k] = count[k - 1]; list[k] = list[k - 1]; }
        if (k < size) { count[k] = used; list[k] = i; if (found < size) found++; }
    }
    for (k = 0; k < (int)ARRAYSIZE(first) && found < min(size, 3); k++)
        for (i = 0; i < items.count; i++)
            if (!count[0] || !uses(items.list[i].target))
                if (!lstrcmpiW(PathFindFileNameW(items.list[i].target), first[k])) { list[found++] = i; break; }
    return found;
}

/* What was installed in the last days, but not what Windows came with */
static int recently_added(int *list, int size)
{
    ULARGE_INTEGER since = {{0}}, now, made;
    DWORD length = sizeof(since);
    FILETIME time;
    int found = 0, k;

    GetSystemTimeAsFileTime(&time);
    now.LowPart = time.dwLowDateTime, now.HighPart = time.dwHighDateTime;
    if (RegGetValueW(HKEY_CURRENT_USER, KEY, L"Since", RRF_RT_REG_BINARY, NULL, &since, &length))
        RegSetKeyValueW(HKEY_CURRENT_USER, KEY, L"Since", REG_BINARY, &now, sizeof(now)), since = now;
    since.QuadPart = max(since.QuadPart + 600 * 10000000ull, now.QuadPart - 7 * 86400 * 10000000ull);
    for (int i = 0; i < items.count; i++)
    {
        made.LowPart = items.list[i].created.dwLowDateTime, made.HighPart = items.list[i].created.dwHighDateTime;
        if (made.QuadPart < since.QuadPart) continue;
        for (k = found; k && CompareFileTime(&items.list[list[k - 1]].created, &items.list[i].created) < 0; k--)
            if (k < size) list[k] = list[k - 1];
        if (k < size) { list[k] = i; if (found < size) found++; }
    }
    return found;
}

static void save_tiles(void)
{
    WCHAR *text = calloc(tile_count + 1, (MAX_PATH + 1) * sizeof(*text)), *end = text;
    if (!text) return;
    for (int i = 0; i < tile_count; i++) end += swprintf(end, MAX_PATH + 1, L"%lc%ls", tiles[i].wide ? 'W' : 'M', tiles[i].target) + 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY, L"Tiles", REG_MULTI_SZ, text, (end - text + 1) * sizeof(*text));
    free(text);
}

static void read_tiles(void)
{
    static const WCHAR first[] = L"W" SEARCH L"\0W" CONTROL_PANEL L"\0";
    WCHAR *text = NULL;
    DWORD size = 0;

    if (!RegGetValueW(HKEY_CURRENT_USER, KEY, L"Tiles", RRF_RT_REG_MULTI_SZ, NULL, NULL, &size) && (text = malloc(size)) &&
        RegGetValueW(HKEY_CURRENT_USER, KEY, L"Tiles", RRF_RT_REG_MULTI_SZ, NULL, text, &size))
    {
        free(text);
        text = NULL;
    }
    tile_count = 0;
    for (const WCHAR *p = text ? text : first; *p && tile_count < (int)ARRAYSIZE(tiles); p += lstrlenW(p) + 1)
    {
        tiles[tile_count].wide = *p == 'W';
        lstrcpynW(tiles[tile_count++].target, p + 1, MAX_PATH);
    }
    free(text);
}

static int find_tile(const WCHAR *target)
{
    for (int i = 0; i < tile_count; i++) if (!lstrcmpiW(tiles[i].target, target)) return i;
    return -1;
}

/* ---- the menu's picture ---- */

static BOOL is_hot(enum kind kind, int index)
{
    return hot == element_count && elements[hot].kind == kind && elements[hot].index == index;
}

static BOOL add_element(enum kind kind, int index, RECT rect, BOOL in_popup, BOOL in_list)
{
    BOOL lit = is_hot(kind, index);
    if (element_count < (int)ARRAYSIZE(elements)) elements[element_count++] = (struct element){rect, kind, index, in_popup, in_list};
    return lit;
}

static RECT box(int x, int y, int right, int bottom)
{
    RECT rect = {px(x), px(y), px(right), px(bottom)};
    return rect;
}

static void light(const RECT *rect, const RECT *clip)
{
    shade(rect, 0xffffffff, 27, clip);
}

/* A program or a folder: a plate of the user's colour with its icon, and its
 * name. Y, not scaled, is the plate's upper edge. */
static void draw_row(enum kind kind, int index, const WCHAR *name, int x, int y, const RECT *clip, BOOL list, BOOL open)
{
    RECT rect = box(14, y - 2, LIST, y + 34), plate = box(x, y, x + 32, y + 32), label = box(x + 40, y - 2, LIST - 8, y + 34);

    if (add_element(kind, index, rect, FALSE, list)) light(&rect, clip);
    if (clip && (rect.bottom <= clip->top || rect.top >= clip->bottom)) return;
    shade(&plate, solid(accent), 255, clip);
    if (kind == FOLDER)
    {
        /* Windows 10's plain yellow folder */
        RECT back = box(x + 8, y + 6, x + 25, y + 27), front = box(x + 11, y + 6, x + 25, y + 27);
        shade(&back, 0xffe8b63e, 255, clip);
        shade(&front, 0xffffe08a, 255, clip);
        label.right -= px(16);
    }
    else draw_icon(&items.list[index], plate.left + px(4), plate.top + px(4), px(24), clip);
    write_text(font, RGB(255, 255, 255), 255, name, label, DT_VCENTER | DT_END_ELLIPSIS, clip);
    if (kind == FOLDER)
    {
        label = box(196, y - 2, 212, y + 34);
        write_text(font_user, RGB(255, 255, 255), 200, open ? L"\xe70e" : L"\xe70d", label, DT_VCENTER | DT_CENTER, clip);
    }
}

static void draw_heading(const WCHAR *name, int y)
{
    write_text(font, RGB(255, 255, 255), 150, name, box(16, y, LIST, y + 28), DT_VCENTER, NULL);
}

static void draw_place(enum kind kind, const WCHAR *symbol, const WCHAR *name, int bottom)
{
    RECT rect = {px(14), high - px(bottom + ROW), px(LIST), high - px(bottom)}, part = rect;

    if (add_element(kind, 0, rect, FALSE, FALSE) || (kind == POWER && popup == POWER_POPUP)) light(&rect, NULL);
    part.left = px(16);
    write_text(font_symbols, RGB(255, 255, 255), 255, symbol, part, DT_VCENTER, NULL);
    part.left = px(40);
    write_text(font, RGB(255, 255, 255), 255, name, part, DT_VCENTER, NULL);
}

static void paint_programs(void)
{
    int list[6], count, y = 89, bottom = MulDiv(high, 96, px(96)) - 147, shown = 0;
    RECT rect = box(14, 15 + slide, LIST, 51 + slide);

    if (add_element(USER, 0, rect, FALSE, FALSE) || popup == USER_POPUP) light(&rect, NULL);
    draw_circle(px(16), px(17 + slide), px(32), RGB(102, 102, 102));
    write_text(font_symbols, RGB(255, 255, 255), 255, L"\xe77b", box(16, 17 + slide, 48, 49 + slide), DT_VCENTER | DT_CENTER, NULL);
    write_text(font, RGB(255, 255, 255), 255, user_name, box(56, 15 + slide, LIST, 51 + slide), DT_VCENTER | DT_END_ELLIPSIS, NULL);

    count = most_used(list, ARRAYSIZE(list));
    if (count) draw_heading(L"Most used", y - 28 + slide);
    for (int i = 0; i < count && y + ROW <= bottom; i++, y += ROW, shown++)
        draw_row(PROGRAM, list[i], items.list[list[i]].name, 16, y + slide, NULL, FALSE, FALSE);
    count = recently_added(list, 3);
    if (shown) y += ROW;
    if (count && y + ROW <= bottom) draw_heading(L"Recently added", y - 28 + slide);
    for (int i = 0; i < count && y + ROW <= bottom; i++, y += ROW)
        draw_row(PROGRAM, list[i], items.list[list[i]].name, 16, y + slide, NULL, FALSE, FALSE);
    draw_place(FILES, L"\xec50", L"File Explorer", 111);
    draw_place(SETTINGS, L"\xe713", L"Settings", 75);
    draw_place(POWER, L"\xe7e8", L"Power", 39);
    draw_place(ALL, L"\xe71d", L"All apps", 3);
    if (count)
    {
        RECT label = {px(150), high - px(39), px(210), high - px(3)};
        write_text(font, RGB(118, 185, 237), 255, L"New", label, DT_VCENTER | DT_RIGHT, NULL);
    }
}

struct entry { const WCHAR *name; int index; BOOL folder; };

static int compare_entries(const void *a, const void *b)
{
    return lstrcmpiW(((const struct entry *)a)->name, ((const struct entry *)b)->name);
}

static WCHAR letter_of(const WCHAR *name)
{
    WCHAR first = *name;
    if (first >= '0' && first <= '9') return '#';
    if (!IsCharAlphaW(first)) return '&';
    return (WCHAR)(ULONG_PTR)CharUpperW((WCHAR *)(ULONG_PTR)first);
}

static void paint_all(void)
{
    struct entry *entries = calloc(items.count + 1, sizeof(*entries));
    RECT clip = {0, px(1), px(LIST + 1), high - px(40)};
    int count = 0, y = 14, scrolled = MulDiv(scroll, 96, px(96)), view = clip.bottom - clip.top;
    const WCHAR *group = NULL;
    WCHAR letter = 0;

    if (!entries) return;
    for (int i = 0; i < items.count; i++) /* sorted by folder */
    {
        const struct item *item = &items.list[i];
        if (!*item->group) entries[count++] = (struct entry){item->name, i, FALSE};
        else if (!group || lstrcmpiW(group, item->group)) entries[count++] = (struct entry){group = item->group, i, TRUE};
    }
    qsort(entries, count, sizeof(*entries), compare_entries);
    for (int i = 0; i < count; i++)
    {
        const struct entry *entry = &entries[i];
        if (letter_of(entry->name) != letter)
        {
            WCHAR heading[2] = {letter = letter_of(entry->name)};
            RECT rect = box(16, y - 2 - scrolled + slide, LIST, y + 34 - scrolled + slide);
            if (rect.bottom > clip.top && rect.top < clip.bottom)
                write_text(font_letter, RGB(255, 255, 255), 255, heading, rect, DT_VCENTER, &clip);
            y += ROW;
        }
        draw_row(entry->folder ? FOLDER : PROGRAM, entry->index, entry->name, 16, y - scrolled + slide, &clip, TRUE,
                 entry->index == open_folder);
        y += ROW;
        if (entry->folder && entry->index == open_folder)
            for (int k = entry->index; k < items.count && !lstrcmpiW(items.list[k].group, entry->name); k++, y += ROW)
                draw_row(PROGRAM, k, items.list[k].name, 28, y - scrolled + slide, &clip, TRUE, FALSE);
    }
    free(entries);
    content = px(y + 2);
    if (content > view)
    {
        RECT track = box(LIST + 1, 15, LIST + 13, 0), thumb;
        track.bottom = clip.bottom;
        shade(&track, 0xffffffff, 27, NULL);
        write_text(font_user, RGB(255, 255, 255), 200, L"\xe70e", (RECT){track.left, track.top, track.right, track.top + px(12)},
                   DT_VCENTER | DT_CENTER, NULL);
        write_text(font_user, RGB(255, 255, 255), 200, L"\xe70d", (RECT){track.left, track.bottom - px(12), track.right, track.bottom},
                   DT_VCENTER | DT_CENTER, NULL);
        InflateRect(&track, 0, -px(12));
        thumb = track;
        thumb.top += MulDiv(track.bottom - track.top, scroll, content);
        thumb.bottom = thumb.top + MulDiv(track.bottom - track.top, view, content);
        shade(&thumb, 0xffffffff, 52, NULL);
    }
    draw_place(BACK, L"\xe72b", L"Back", 3);
}

static void paint_tiles(void)
{
    /* groups of three columns, filled from their tops */
    int columns = 3, rows = max(1, (MulDiv(high, 96, px(96)) - 54) / CELL), group = 0, used[16][3] = {{0}};

    for (int i = 0; i < tile_count; i++)
    {
        int width = tiles[i].wide ? 2 : 1, row, column, at = find_item(tiles[i].target);
        const WCHAR *name = at >= 0 ? items.list[at].name : !lstrcmpW(tiles[i].target, SEARCH) ? L"Search" : L"Control Panel";
        RECT rect, label;

        if (at < 0 && !is_folder(tiles[i].target)) continue; /* uninstalled */
        for (;;)
        {
            for (row = 0; row < min(rows, 16); row++)
            {
                for (column = 0; column + width <= columns; column++)
                    if (!used[row][column] && !used[row][column + width - 1]) break;
                if (column + width <= columns) break;
            }
            if (row < min(rows, 16)) break;
            memset(used, 0, sizeof(used));
            group++;
        }
        for (int k = 0; k < width; k++) used[row][column + k] = 1;
        rect.left = px(TILES + group * (columns * CELL + 12) + column * CELL);
        rect.top = px(54 + row * CELL + slide);
        rect.right = rect.left + px(width * CELL - 4);
        rect.bottom = rect.top + px(CELL - 4);
        if (rect.left >= wide) break;
        if (add_element(TILE, i, rect, FALSE, FALSE))
        {
            shade(&rect, solid(accent), 255, NULL);
            shade(&rect, 0xffffffff, 160, NULL);
            label = rect;
            InflateRect(&label, -px(2), -px(2));
            shade(&label, solid(accent), 255, NULL);
        }
        else shade(&rect, solid(accent), 255, NULL);
        if (!lstrcmpW(tiles[i].target, SEARCH))
            write_text(font_tile_symbols, RGB(255, 255, 255), 255, L"\xe721", rect, DT_VCENTER | DT_CENTER, NULL);
        else if (at >= 0)
            draw_icon(&items.list[at], (rect.left + rect.right) / 2 - px(20), (rect.top + rect.bottom) / 2 - px(22), px(40), NULL);
        else write_text(font_tile_symbols, RGB(255, 255, 255), 255, L"\xe713", rect, DT_VCENTER | DT_CENTER, NULL);
        label = rect;
        label.left += px(8);
        label.right -= px(6);
        label.top = label.bottom - px(26);
        write_text(font, RGB(255, 255, 255), 255, name, label, DT_VCENTER | DT_END_ELLIPSIS, NULL);
    }
}

static void paint_popup(void)
{
    int width = 0, height = line_count * px(30) + 2;
    RECT rect, row;

    for (int i = 0; i < line_count; i++) width = max(width, text_width(font_text, lines[i].text));
    width += 2 * px(13) + 2;
    rect.left = max(0, min(popup_at.x, wide - width - 1));
    rect.top = popup == POWER_POPUP ? popup_at.y - height : popup_at.y;
    rect.top = max(1, min(rect.top, high - height));
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    shade(&rect, 0xff767676, 255, NULL);
    row = rect;
    InflateRect(&row, -1, -1);
    shade(&row, 0xff2b2b2b, 255, NULL);
    row.bottom = row.top + px(30);
    for (int i = 0; i < line_count; i++, OffsetRect(&row, 0, px(30)))
    {
        RECT label = row;
        if (add_element(COMMAND, i, row, TRUE, FALSE)) shade(&row, 0xffffffff, 27, NULL);
        label.left += px(13);
        write_text(font_text, RGB(255, 255, 255), 255, lines[i].text, label, DT_VCENTER, NULL);
    }
}

static void paint_menu(HDC dc)
{
    RECT rect = {0, 0, wide, high};
    DWORD back = glass ? 0xd9141414 : 0xff171717;

    if (!bits) return;
    for (int i = 0; i < wide * high; i++) bits[i] = back;
    element_count = 0;
    if (all_programs) paint_all();
    else paint_programs();
    paint_tiles();
    if (popup) paint_popup();
    /* the light line along the upper and right edges */
    for (int x = 0; x < wide; x++) bits[x] = glass ? 0x702b2b2b : 0xff3c3c3c;
    for (int y = 0; y < high; y++) bits[y * wide + wide - 1] = bits[0];
    GdiFlush();
    BitBlt(dc, 0, 0, rect.right, rect.bottom, canvas, 0, 0, SRCCOPY);
}

/* ---- what the menu does ---- */

static void refresh(void)
{
    InvalidateRect(menu, NULL, FALSE);
}

static void hide_menu(void)
{
    if (!IsWindowVisible(menu)) return;
    closed_at = GetTickCount();
    popup = NO_POPUP;
    ShowWindow(menu, SW_HIDE);
}

static void hide_pane(void)
{
    if (!IsWindowVisible(pane)) return;
    pane_closed_at = GetTickCount();
    ShowWindow(pane, SW_HIDE);
}

static RECT taskbar(void)
{
    RECT rect;
    int width = GetSystemMetrics(SM_CXSCREEN), height = GetSystemMetrics(SM_CYSCREEN);
    if (!GetWindowRect(FindWindowW(L"Shell_TrayWnd", NULL), &rect) || rect.top < height / 2)
        SetRect(&rect, 0, height, width, height);
    return rect;
}

static void open_menu(void)
{
    RECT bar = taskbar();
    int height = min(px(HEIGHT), bar.top);

    resize_canvas(min(px(WIDTH), GetSystemMetrics(SM_CXSCREEN)), height);
    accent = immersive_color(L"ImmersiveSystemAccent", RGB(0, 120, 215));
    glass = blur_behind(menu);
    read_tiles();
    all_programs = FALSE;
    popup = NO_POPUP;
    hot = open_folder = -1;
    scroll = scroll_to = 0;
    slide = 28;
    SetWindowPos(menu, HWND_TOPMOST, 0, bar.top - height, wide, height, SWP_SHOWWINDOW);
    take_foreground(menu);
    SetTimer(menu, TIMER_MOVE, 15, NULL);
    refresh();
}

static void open_pane(const WCHAR *with);

static void start_item(int index)
{
    WCHAR target[MAX_PATH];
    DWORD count;

    if (index < 0 || index >= items.count) return;
    lstrcpynW(target, items.list[index].target, MAX_PATH);
    count = uses(target) + 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY L"\\Use", target, REG_DWORD, &count, sizeof(count));
    hide_menu();
    hide_pane();
    open_target(target);
}

static void open_popup(enum popup which, int x, int y)
{
    popup = which;
    popup_at.x = x, popup_at.y = y;
    line_count = 0;
#define LINE(string, what) lines[line_count++] = (struct line){string, what}
    if (which == POWER_POPUP)
    {
        LINE(L"Sleep", SLEEP);
        LINE(L"Shut down", SHUTDOWN);
        LINE(L"Restart", RESTART);
    }
    else if (which == USER_POPUP)
    {
        LINE(L"Lock", LOCK);
        LINE(L"Sign out", SIGNOUT);
    }
    else
    {
        const struct element *on = &elements[popup_index];
        int tile = on->kind == TILE ? on->index : find_tile(items.list[on->index].target);
        if (tile < 0) LINE(L"Pin to Start", PIN);
        else
        {
            LINE(L"Unpin from Start", UNPIN);
            LINE(tiles[tile].wide ? L"Resize to medium" : L"Resize to wide", tiles[tile].wide ? SMALLER : WIDER);
        }
        if (on->kind != TILE || !is_folder(tiles[tile].target)) LINE(L"Open file location", LOCATION);
    }
#undef LINE
    hot = -1;
    refresh();
}

static void do_command(enum command command)
{
    const struct element on = popup == PROGRAM_POPUP ? elements[popup_index] : (struct element){.kind = NOTHING};
    const WCHAR *target = on.kind == TILE ? tiles[on.index].target : on.kind == PROGRAM ? items.list[on.index].target : L"";
    int tile = find_tile(target);
    WCHAR arguments[MAX_PATH + 16];

    popup = NO_POPUP;
    hot = -1;
    refresh();
    switch (command)
    {
    case PIN:
        if (tile_count == ARRAYSIZE(tiles)) return;
        lstrcpynW(tiles[tile_count].target, target, MAX_PATH);
        tiles[tile_count++].wide = FALSE;
        save_tiles();
        return;
    case UNPIN:
        if (tile < 0) return;
        memmove(tiles + tile, tiles + tile + 1, (--tile_count - tile) * sizeof(*tiles));
        save_tiles();
        return;
    case WIDER: case SMALLER:
        if (tile < 0) return;
        tiles[tile].wide = command == WIDER;
        save_tiles();
        return;
    case LOCATION:
        swprintf(arguments, ARRAYSIZE(arguments), L"/select,\"%ls\"", target);
        hide_menu();
        open_program(L"C:\\windows\\explorer.exe", arguments);
        return;
    default:
        break;
    }
    hide_menu();
    focus_previous();
    if (command == LOCK) LockWorkStation();
    else if (command == SLEEP)
    {
        BOOLEAN (WINAPI *suspend)(BOOLEAN, BOOLEAN, BOOLEAN) =
            (void *)GetProcAddress(LoadLibraryW(L"powrprof.dll"), "SetSuspendState");
        if (suspend) suspend(FALSE, FALSE, FALSE);
    }
    else ExitWindowsEx(command == SIGNOUT ? EWX_LOGOFF : command == SHUTDOWN ? EWX_SHUTDOWN | EWX_POWEROFF : EWX_REBOOT, 0);
}

static void show_list(BOOL on)
{
    all_programs = on;
    hot = open_folder = -1;
    scroll = scroll_to = 0;
    slide = 28;
    SetTimer(menu, TIMER_MOVE, 15, NULL);
    refresh();
}

static void activate(int which)
{
    struct element on;

    if (which < 0 || which >= element_count) return;
    on = elements[which];
    switch (on.kind)
    {
    case PROGRAM: start_item(on.index); break;
    case FOLDER: open_folder = open_folder == on.index ? -1 : on.index; refresh(); break;
    case USER: open_popup(USER_POPUP, px(24), px(55)); break;
    case FILES: hide_menu(); open_target(COMPUTER); break;
    case SETTINGS: hide_menu(); open_target(CONTROL_PANEL); break;
    case POWER: open_popup(POWER_POPUP, px(69), high - px(79)); break;
    case ALL: show_list(TRUE); break;
    case BACK: show_list(FALSE); break;
    case TILE:
        if (!lstrcmpW(tiles[on.index].target, SEARCH)) open_pane(L"");
        else if (is_folder(tiles[on.index].target)) { hide_menu(); open_target(tiles[on.index].target); }
        else start_item(find_item(tiles[on.index].target));
        break;
    case COMMAND: do_command(lines[on.index].command); break;
    default: break;
    }
}

static int element_at(int x, int y)
{
    POINT point = {x, y};
    for (int i = element_count - 1; i >= 0; i--)
    {
        if (popup && !elements[i].popup) return -1;
        if (elements[i].list && y >= high - px(40)) continue;
        if (PtInRect(&elements[i].rect, point)) return i;
    }
    return -1;
}

/* The nearest one in the arrow's direction */
static void move_hot(int dx, int dy)
{
    int best = -1, best_distance = 0x7fffffff;
    const RECT *from, *to;

    if (hot < 0 || hot >= element_count)
    {
        for (int i = 0; i < element_count && best < 0; i++) if (!popup || elements[i].popup) best = i;
    }
    else for (int i = 0; i < element_count; i++)
    {
        int along, across;
        if (popup && !elements[i].popup) continue;
        from = &elements[hot].rect, to = &elements[i].rect;
        along = dx ? (to->left - from->left) * dx : (to->top - from->top) * dy;
        across = abs(dx ? to->top - from->top : to->left - from->left);
        if (along <= 0 || (dy && across > px(CELL)) || along + 3 * across >= best_distance) continue;
        best_distance = along + 3 * across;
        best = i;
    }
    if (best < 0) return;
    hot = best;
    if (elements[hot].list)
    {
        if (elements[hot].rect.bottom > high - px(40)) scroll_to = scroll + elements[hot].rect.bottom - high + px(40);
        else if (elements[hot].rect.top < px(ROW)) scroll_to = max(0, scroll + elements[hot].rect.top - px(ROW));
        SetTimer(menu, TIMER_MOVE, 15, NULL);
    }
    refresh();
}

static LRESULT CALLBACK menu_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    int i, x = GET_X_LPARAM(lparam), y = GET_Y_LPARAM(lparam);
    PAINTSTRUCT ps;

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint_menu(BeginPaint(window, &ps));
        EndPaint(window, &ps);
        return 0;
    case WM_TIMER:
        i = scroll_to = max(0, min(scroll_to, content - (high - px(41))));
        slide = slide * 2 / 3;
        if (abs(i - scroll) <= 2) scroll = i;
        else scroll += (i - scroll) / 3 ? (i - scroll) / 3 : i > scroll ? 1 : -1;
        if (!slide && scroll == i) KillTimer(window, TIMER_MOVE);
        refresh();
        return 0;
    case WM_MOUSEWHEEL:
        if (!all_programs || popup) return 0;
        scroll_to = max(0, scroll_to - GET_WHEEL_DELTA_WPARAM(wparam) * px(3 * ROW) / WHEEL_DELTA);
        SetTimer(window, TIMER_MOVE, 15, NULL);
        return 0;
    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        if (wparam & MK_LBUTTON && GetCapture() == window)
        {
            /* the scroll bar */
            scroll = scroll_to = max(0, min(base_x + MulDiv(y - base_y, content, high - px(79)), content - (high - px(41))));
            refresh();
            return 0;
        }
        if ((i = element_at(x, y)) != hot) { hot = i; refresh(); }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (hot >= 0) { hot = -1; refresh(); }
        return 0;
    case WM_LBUTTONDOWN:
        if (all_programs && !popup && x > px(LIST) && x < px(LIST + 14) && y < high - px(40))
        {
            base_x = scroll, base_y = y;
            SetCapture(window);
        }
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) { ReleaseCapture(); return 0; }
        i = element_at(x, y);
        if (popup && i < 0) { popup = NO_POPUP; refresh(); }
        else activate(i);
        return 0;
    case WM_RBUTTONUP:
        popup = NO_POPUP;
        i = element_at(x, y);
        if (i >= 0 && (elements[i].kind == PROGRAM || elements[i].kind == TILE))
        {
            popup_index = i;
            open_popup(PROGRAM_POPUP, x, y);
        }
        else refresh();
        return 0;
    case WM_CHAR:
        if (wparam > ' ') open_pane((WCHAR[]){(WCHAR)wparam, 0});
        return 0;
    case WM_KEYDOWN:
        switch (wparam)
        {
        case VK_ESCAPE:
            if (popup) { popup = NO_POPUP; refresh(); }
            else { hide_menu(); focus_previous(); }
            break;
        case VK_RETURN: activate(hot); break;
        case VK_LEFT:  move_hot(-1, 0); break;
        case VK_RIGHT: move_hot(1, 0); break;
        case VK_UP:    move_hot(0, -1); break;
        case VK_DOWN:  move_hot(0, 1); break;
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE) hide_menu();
        return 0;
    case WM_CLOSE: case WM_DISPLAYCHANGE:
        hide_menu();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* ---- the search pane ---- */

static BOOL starts_word(const WCHAR *name, const WCHAR *what, int *at)
{
    int length = lstrlenW(what);
    for (const WCHAR *p = name; *p; p++)
        if ((p == name || !IsCharAlphaNumericW(p[-1])) && !StrCmpNIW(p, what, length)) { *at = p - name; return TRUE; }
    return FALSE;
}

static void search(void)
{
    WCHAR path[MAX_PATH];
    int at;

    GetWindowTextW(edit, query, ARRAYSIZE(query));
    StrTrimW(query, L" ");
    result_count = 0;
    runs = query[0] && (PathIsURLW(query) || SearchPathW(NULL, query, L".exe", MAX_PATH, path, NULL));
    for (int from = 0; query[0] && from < 2; from++) /* names that begin with it come first */
        for (int i = 0; i < items.count && result_count < (int)ARRAYSIZE(results); i++)
            if (starts_word(items.list[i].name, query, &at) && !at == !from)
            {
                int k = 0;
                while (k < result_count && lstrcmpiW(items.list[results[k]].name, items.list[i].name)) k++;
                if (k == result_count) results[result_count++] = i;
            }
    if (result_count) runs = FALSE;
    result = result_count || runs ? 0 : -1;
    InvalidateRect(pane, NULL, FALSE);
}

static void fill(HDC dc, const RECT *rect, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, rect, GetStockObject(DC_BRUSH));
}

static void print(HDC dc, HFONT with, COLORREF color, const WCHAR *string, RECT rect, UINT format)
{
    HGDIOBJ old = SelectObject(dc, with);
    SetTextColor(dc, color);
    DrawTextW(dc, string, -1, &rect, format | DT_NOPREFIX);
    SelectObject(dc, old);
}

/* The name, with what was typed in bold */
static void print_match(HDC dc, const WCHAR *name, RECT rect)
{
    int at = 0, length = lstrlenW(query), from[4];
    SIZE size;

    if (!starts_word(name, query, &at)) length = 0;
    from[0] = 0, from[1] = at, from[2] = at + length, from[3] = lstrlenW(name);
    for (int i = 0; i < 3; i++)
    {
        HGDIOBJ old = SelectObject(dc, i == 1 ? font_bold : font_text);
        SetTextColor(dc, RGB(0, 0, 0));
        DrawTextW(dc, name + from[i], from[i + 1] - from[i], &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (GetTextExtentPoint32W(dc, name + from[i], from[i + 1] - from[i], &size)) rect.left += size.cx;
        SelectObject(dc, old);
    }
}

/* The Nth result's place: the best match is a high one */
static RECT result_rect(int n)
{
    return n ? box(STRIP, 98 + (n - 1) * ROW, PANE, 98 + n * ROW) : box(STRIP, 0, PANE, 64);
}

static void paint_icon(HDC dc, struct item *item, RECT rect, int x, int size)
{
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    int at = px(size), y = (rect.top + rect.bottom - at) / 2, had_wide = wide, had_high = high;
    DWORD *had = bits, *pixels;
    BITMAPINFO info = picture_info(at, at);
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    HGDIOBJ old;

    if (bitmap)
    {
        old = SelectObject(memory, bitmap);
        bits = pixels, wide = high = at;
        draw_icon(item, 0, 0, at, NULL);
        bits = had, wide = had_wide, high = had_high;
        GdiAlphaBlend(dc, px(x), y, at, at, memory, 0, 0, at, at, blend);
        SelectObject(memory, old);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
}

static void paint_pane(HDC dc, int height)
{
    int body = height - px(40);
    RECT rect = {0, 0, px(STRIP), body}, label;

    SetBkMode(dc, TRANSPARENT);
    fill(dc, &rect, RGB(16, 16, 16));
    rect = box(0, 49, STRIP, 97);
    fill(dc, &rect, RGB(6, 78, 135));
    print(dc, font_symbols, RGB(255, 255, 255), L"\xe700", box(0, 1, STRIP, 49), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    print(dc, font_symbols, RGB(255, 255, 255), L"\xe80f", rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    print(dc, font_symbols, RGB(255, 255, 255), L"\xe713", box(0, 97, STRIP, 145), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetRect(&rect, px(STRIP), body, px(PANE), height);
    fill(dc, &rect, RGB(243, 243, 243));
    SetRect(&rect, px(STRIP), 0, px(PANE), body);
    if (!query[0])
    {
        fill(dc, &rect, RGB(23, 23, 23));
        print(dc, font_title, RGB(255, 255, 255), L"Start typing to search for\napps, files, and settings.", box(59, 23, PANE - 8, 120), 0);
        return;
    }
    fill(dc, &rect, RGB(255, 255, 255));
    for (int i = 0; i < max(result_count, runs); i++)
    {
        struct item *item = runs ? NULL : &items.list[results[i]];
        rect = result_rect(i);
        if (rect.bottom > body - px(45)) break;
        if (i == 1) print(dc, font_heading, RGB(0, 0, 0), L"Apps", box(60, 64, PANE, 99), DT_SINGLELINE | DT_VCENTER);
        if (i == result) fill(dc, &rect, RGB(179, 206, 226));
        label = rect;
        label.left = px(i ? 88 : 104);
        label.right -= px(8);
        if (!i)
        {
            label.bottom = px(48);
            print(dc, font_small, RGB(80, 80, 80), runs ? L"Run command" : L"Desktop app",
                  box(104, 34, PANE - 8, 54), DT_SINGLELINE | DT_VCENTER);
        }
        if (item) paint_icon(dc, item, rect, 60, i ? 16 : 32);
        if (item) print_match(dc, item->name, label);
        else print(dc, font_bold, RGB(0, 0, 0), query, label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
    SetRect(&rect, px(STRIP), body - px(45), px(PANE), body - px(44));
    fill(dc, &rect, RGB(230, 230, 230));
    SetRect(&rect, px(STRIP), body - px(44), px(PANE), body);
    if (result == max(result_count, runs)) fill(dc, &rect, RGB(179, 206, 226));
    rect.left = px(60);
    print(dc, font_symbols, RGB(0, 90, 158), L"\xe782", rect, DT_SINGLELINE | DT_VCENTER);
    rect.left = px(88);
    print(dc, font_text, RGB(0, 0, 0), L"Search my stuff", rect, DT_SINGLELINE | DT_VCENTER);
}

static int result_at(int x, int y)
{
    RECT client, rect;
    POINT point = {x, y};
    int count = max(result_count, runs);

    GetClientRect(pane, &client);
    if (!query[0] || x < px(STRIP) || y >= client.bottom - px(40)) return -1;
    if (y >= client.bottom - px(84)) return count;
    for (int i = 0; i < count; i++) if (rect = result_rect(i), PtInRect(&rect, point)) return i;
    return -1;
}

static void open_result(int which)
{
    WCHAR arguments[ARRAYSIZE(query) * 3 + 32], *end = arguments;

    if (!query[0] || which < 0) return;
    if (which < result_count) { start_item(results[which]); return; }
    hide_pane();
    if (runs && !which) { open_program(query, NULL); return; }
    /* Explorer's own search, in the user's folder */
    end += swprintf(end, 32, L"\"search-ms:query=");
    for (const WCHAR *p = query; *p; p++)
        if (*p == ' ' || *p == '&' || *p == '%' || *p == '"') end += swprintf(end, 4, L"%%%02X", *p);
        else *end++ = *p;
    lstrcpyW(end, L"\"");
    open_program(L"C:\\windows\\explorer.exe", arguments);
}

static void open_pane(const WCHAR *with)
{
    RECT bar = taskbar(), found;
    HWND search_box = FindWindowExW(FindWindowW(L"Shell_TrayWnd", NULL), NULL, L"TrayDummySearchControl", NULL);
    int body = min(px(HEIGHT), bar.top), left = 0, height = bar.bottom - bar.top;
    HRGN region, input;

    if (search_box && GetWindowRect(search_box, &found) && found.right > found.left) left = found.left - px(STRIP);
    hide_menu();
    ShowWindow(pane, SW_HIDE);
    /* the pane, and below it the box, right of the Start button */
    region = CreateRectRgn(0, 0, px(PANE), body);
    input = CreateRectRgn(px(STRIP), body, px(PANE), body + height);
    CombineRgn(region, region, input, RGN_OR);
    DeleteObject(input);
    SetWindowRgn(pane, region, FALSE);
    SetWindowPos(edit, NULL, px(STRIP + 12), body + (height - px(20)) / 2, px(PANE - STRIP - 24), px(20), SWP_NOZORDER);
    SetWindowTextW(edit, with);
    search();
    SetWindowPos(pane, HWND_TOPMOST, left, bar.top - body, px(PANE), body + height, SWP_SHOWWINDOW);
    take_foreground(pane);
    SetFocus(edit);
    SendMessageW(edit, EM_SETSEL, lstrlenW(with), lstrlenW(with));
}

static LRESULT CALLBACK search_edit_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    LRESULT ret;

    if (message == WM_KEYDOWN && (wparam == VK_UP || wparam == VK_DOWN))
    {
        if (!query[0]) return 0;
        result = max(0, min(result + (wparam == VK_DOWN ? 1 : -1), max(result_count, runs)));
        InvalidateRect(pane, NULL, FALSE);
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_RETURN) { open_result(result < 0 ? 0 : result); return 0; }
    if (message == WM_KEYDOWN && wparam == VK_ESCAPE)
    {
        if (query[0]) SetWindowTextW(window, L"");
        else { hide_pane(); focus_previous(); }
        return 0;
    }
    if (message == WM_CHAR && (wparam == VK_RETURN || wparam == VK_ESCAPE)) return 0;
    ret = CallWindowProcW(edit_proc, window, message, wparam, lparam);
    if (message == WM_PAINT && !GetWindowTextLengthW(window))
    {
        RECT rect;
        HDC dc = GetDC(window);
        GetClientRect(window, &rect);
        SetBkMode(dc, TRANSPARENT);
        rect.left += 2;
        print(dc, font_text, RGB(110, 110, 110), L"Search Windows", rect, DT_SINGLELINE | DT_VCENTER);
        ReleaseDC(window, dc);
    }
    return ret;
}

static LRESULT CALLBACK pane_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    static HBRUSH brush;
    PAINTSTRUCT ps;
    RECT rect;
    int i;

    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        HDC dc = BeginPaint(window, &ps), memory = CreateCompatibleDC(dc);
        HBITMAP bitmap;
        HGDIOBJ old;
        GetClientRect(window, &rect);
        bitmap = CreateCompatibleBitmap(dc, rect.right, rect.bottom);
        old = SelectObject(memory, bitmap);
        paint_pane(memory, rect.bottom);
        BitBlt(dc, 0, 0, rect.right, rect.bottom, memory, 0, 0, SRCCOPY);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_CTLCOLOREDIT:
        if (!brush) brush = CreateSolidBrush(RGB(243, 243, 243));
        SetBkColor((HDC)wparam, RGB(243, 243, 243));
        SetTextColor((HDC)wparam, RGB(0, 0, 0));
        return (LRESULT)brush;
    case WM_COMMAND:
        if (HIWORD(wparam) == EN_CHANGE && (HWND)lparam == edit)
        {
            search();
            InvalidateRect(edit, NULL, TRUE);
        }
        return 0;
    case WM_MOUSEMOVE:
        i = result_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        if (i >= 0 && i != result) { result = i; InvalidateRect(window, NULL, FALSE); }
        return 0;
    case WM_LBUTTONUP:
        if (GET_X_LPARAM(lparam) < px(STRIP) && GET_Y_LPARAM(lparam) >= px(97) && GET_Y_LPARAM(lparam) < px(145))
        {
            hide_pane();
            open_target(CONTROL_PANEL);
        }
        else open_result(result_at(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)));
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE) hide_pane();
        else SetFocus(edit);
        return 0;
    case WM_CLOSE: case WM_DISPLAYCHANGE:
        hide_pane();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* ---- for startscreen.c ---- */

void menu10_toggle(BOOL box_clicked)
{
    DWORD now = GetTickCount();

    if (box_clicked)
    {
        if (!IsWindowVisible(pane)) open_pane(L"");
        return;
    }
    if (IsWindowVisible(menu) || IsWindowVisible(pane)) { hide_menu(); hide_pane(); focus_previous(); }
    /* the click or the key took the foreground away already, which closed it */
    else if (now - closed_at > 400 && now - pane_closed_at > 400) open_menu();
}

void menu10_search(const WCHAR *with)
{
    if (!IsWindowVisible(pane)) open_pane(with);
    else SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)with);
}

void menu10_changed(void)
{
    popup = NO_POPUP;
    hot = open_folder = -1;
    if (IsWindowVisible(pane)) search();
    refresh();
}

BOOL menu10_create(HINSTANCE instance, const WCHAR *user)
{
    WNDCLASSW class = {0};

    lstrcpynW(user_name, user, ARRAYSIZE(user_name));
    font = make_font(L"Segoe UI", 12, FW_NORMAL, ANTIALIASED_QUALITY);
    font_letter = make_font(L"Segoe UI", 20, FW_NORMAL, ANTIALIASED_QUALITY);
    font_symbols = make_font(L"Segoe MDL2 Assets", 16, FW_NORMAL, ANTIALIASED_QUALITY);
    font_tile_symbols = make_font(L"Segoe MDL2 Assets", 32, FW_NORMAL, ANTIALIASED_QUALITY);
    font_user = make_font(L"Segoe MDL2 Assets", 10, FW_NORMAL, ANTIALIASED_QUALITY);
    font_text = make_font(L"Segoe UI", 15, FW_NORMAL, ANTIALIASED_QUALITY);
    font_bold = make_font(L"Segoe UI", 15, FW_BOLD, ANTIALIASED_QUALITY);
    font_small = make_font(L"Segoe UI", 13, FW_NORMAL, ANTIALIASED_QUALITY);
    font_heading = make_font(L"Segoe UI", 13, FW_BOLD, ANTIALIASED_QUALITY);
    font_title = make_font(L"Segoe UI", 24, FW_NORMAL, ANTIALIASED_QUALITY);
    class.hInstance = instance;
    class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    class.lpfnWndProc = menu_proc;
    class.lpszClassName = L"Win4WineStartMenu";
    RegisterClassW(&class);
    class.lpfnWndProc = pane_proc;
    class.lpszClassName = L"Win4WineStartSearch";
    RegisterClassW(&class);
    menu = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Win4WineStartMenu", L"Start", WS_POPUP, 0, 0, px(WIDTH), px(HEIGHT),
                           NULL, NULL, instance, NULL);
    pane = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Win4WineStartSearch", L"Search", WS_POPUP | WS_CLIPCHILDREN, 0, 0,
                           px(PANE), px(HEIGHT), NULL, NULL, instance, NULL);
    edit = CreateWindowExW(0, L"EDIT", NULL, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 1, 1, pane, NULL, instance, NULL);
    if (!menu || !pane || !edit) return FALSE;
    SendMessageW(edit, WM_SETFONT, (WPARAM)font_text, 0);
    SendMessageW(edit, EM_LIMITTEXT, ARRAYSIZE(query) - 1, 0);
    edit_proc = (WNDPROC)SetWindowLongPtrW(edit, GWLP_WNDPROC, (LONG_PTR)search_edit_proc);
    return TRUE;
}
