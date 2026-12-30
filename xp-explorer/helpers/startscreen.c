/* The Start screen of the Windows 8 shell's session (win4wine).
 *
 * Windows 8's own Start screen is a part of the immersive shell (twinui.dll),
 * which needs DirectComposition, the Windows Runtime and Windows' services, and
 * does not run in Wine. This one stands in for it: written for win4wine, in
 * that look, with the programs of the Start menu's folders as tiles.
 *
 * The Windows key and Ctrl+Esc open and close it (Wine tells the shell hook
 * windows, HSHELL_TASKMAN), and so does the screen's bottom left corner, which
 * shows a small Start picture under the mouse; a right click there opens a
 * menu of tools, as Win+X does. Windows 8.1 has a Start button there instead
 * (Wine's dcomp.dll), and so has Windows 10, which has a Start menu and a
 * search box instead of the screen (startmenu10.c). On the Start screen typing searches, a right click or the
 * arrow shows all programs by folder, and the user's name has Lock, Sign out,
 * Shut down and Restart. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <olectl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <stdlib.h>
#include <wchar.h>

#include "startscreen.h"

#define WM_ITEMS (WM_APP + 1)
#define WM_TYPED (WM_APP + 2)
#define TIMER_SLIDE 1
#define TIMER_TIP   2
#define TIMER_FRONT 3
#define CORNER 12
#define TILE 150
#define GAP 10
#define TOP 180
#define EXPLORER L"C:\\windows\\explorer.exe"
#define SETTINGS L"shell:AppsFolder\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel"
#define COMPUTER L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"
#define CONTROL_PANEL L"::{26EE0668-A00A-44D7-9371-BEB064C98683}"
#define LEFT 120

struct items items;
static int *shown, shown_count, selected = -1, pressed = -1;
static HWND screen, corner, tip;
static HFONT font_title, font_group, font_tile, font_name, font_glyph;
static COLORREF color_back, color_tile, color_accent;
static BOOL panels_only; /* beside Microsoft's own Windows 10 Start menu */
static BOOL windows10; /* has a Start menu instead of the screen (startmenu10.c) */
static BOOL all, tip_tracking;
static int scroll, scroll_to, canvas, width, height;
static DWORD closed_at, launched_at;
static HWND launched_over;
static WCHAR query[64], user[128];
static UINT shell_hook, taskbar_created, start_button, flyout;
static RECT user_rect, arrow_rect, search_rect;
static HBITMAP wallpaper;
static SIZE wallpaper_size;

static UINT dpi(void)
{
    HDC dc = GetDC(NULL);
    UINT value = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    return value ? value : 96;
}
int px(int value)
{
    static UINT cached;
    if (!cached) cached = dpi();
    return MulDiv(value, cached, 96);
}

/* Windows 8's colours, by uxtheme's functions without names */
COLORREF immersive_color(const WCHAR *name, COLORREF fallback)
{
    HMODULE theme = LoadLibraryW(L"uxtheme.dll");
    DWORD (WINAPI *get)(UINT, UINT, BOOL, UINT) = NULL;
    UINT (WINAPI *type)(const WCHAR *) = NULL, (WINAPI *set)(BOOL, BOOL) = NULL, index;

    if (theme)
    {
        get = (void *)GetProcAddress(theme, MAKEINTRESOURCEA(95));
        type = (void *)GetProcAddress(theme, MAKEINTRESOURCEA(96));
        set = (void *)GetProcAddress(theme, MAKEINTRESOURCEA(98));
    }
    if (!get || !type || !set || (index = type(name)) == ~0u) return fallback;
    index = get(set(FALSE, FALSE), index, FALSE, 0);
    return index >> 24 ? index & 0xffffff : fallback;
}

/* ---- the programs ---- */

static BOOL add_item(struct items *to, const WCHAR *name, const WCHAR *group, const WCHAR *target, BOOL wide)
{
    struct item *grown;

    for (int i = 0; i < to->count; i++)
        if (!lstrcmpiW(to->list[i].name, name) && !lstrcmpiW(to->list[i].group, group)) return FALSE;
    if (!(grown = realloc(to->list, (to->count + 1) * sizeof(*grown)))) return FALSE;
    to->list = grown;
    grown += to->count++;
    memset(grown, 0, sizeof(*grown));
    lstrcpynW(grown->name, name, ARRAYSIZE(grown->name));
    lstrcpynW(grown->group, group, ARRAYSIZE(grown->group));
    lstrcpynW(grown->target, target, ARRAYSIZE(grown->target));
    grown->wide = wide;
    return TRUE;
}

/* As the shell shows it: desktop.ini gives many of Windows' own another name */
static void display_name(const WCHAR *path, const WCHAR *file, WCHAR *name, int size)
{
    SHFILEINFOW info = {0};
    if (SHGetFileInfoW(path, 0, &info, sizeof(info), SHGFI_DISPLAYNAME) && info.szDisplayName[0]) file = info.szDisplayName;
    lstrcpynW(name, file, size);
}

static void add_folder(struct items *to, const WCHAR *folder, const WCHAR *group, int depth)
{
    WCHAR path[MAX_PATH], name[MAX_PATH];
    WIN32_FIND_DATAW found;
    HANDLE find;

    if (lstrlenW(folder) + 3 > MAX_PATH) return;
    swprintf(path, MAX_PATH, L"%ls\\*", folder);
    if ((find = FindFirstFileW(path, &found)) == INVALID_HANDLE_VALUE) return;
    do
    {
        const WCHAR *extension = PathFindExtensionW(found.cFileName);

        if (found.cFileName[0] == '.' || (found.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
        if (lstrlenW(folder) + 1 + lstrlenW(found.cFileName) >= MAX_PATH) continue;
        swprintf(path, MAX_PATH, L"%ls\\%ls", folder, found.cFileName);
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            /* what starts with Windows is no program to choose */
            if (depth >= 6 || !lstrcmpiW(found.cFileName, L"Startup") || !lstrcmpiW(found.cFileName, L"StartUp")) continue;
            display_name(path, found.cFileName, name, ARRAYSIZE(name));
            add_folder(to, path, depth ? group : name, depth + 1);
            continue;
        }
        if (lstrcmpiW(extension, L".lnk") && lstrcmpiW(extension, L".url") && lstrcmpiW(extension, L".desktop")) continue;
        display_name(path, found.cFileName, name, ARRAYSIZE(name));
        extension = PathFindExtensionW(name);
        if (!lstrcmpiW(extension, L".lnk") || !lstrcmpiW(extension, L".url") || !lstrcmpiW(extension, L".desktop"))
            PathRemoveExtensionW(name);
        if (add_item(to, name, group, path, FALSE)) to->list[to->count - 1].created = found.ftCreationTime;
    }
    while (FindNextFileW(find, &found));
    FindClose(find);
}

static int compare_items(const void *a, const void *b)
{
    const struct item *left = a, *right = b;
    int order = lstrcmpiW(left->group, right->group);
    return order ? order : lstrcmpiW(left->name, right->name);
}

static HICON item_icon(const WCHAR *target)
{
    SHFILEINFOW info = {0};
    IImageList *list;
    PIDLIST_ABSOLUTE pidl = NULL;
    HICON icon = NULL;
    DWORD_PTR found;

    if (!wcsncmp(target, L"shell:", 6))
    {
        if (FAILED(SHParseDisplayName(lstrcmpW(target, SETTINGS) ? target + 6 : target, NULL, &pidl, 0, NULL))) return NULL;
        found = SHGetFileInfoW((const WCHAR *)pidl, 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_SYSICONINDEX);
        CoTaskMemFree(pidl);
    }
    else found = SHGetFileInfoW(target, 0, &info, sizeof(info), SHGFI_SYSICONINDEX);
    if (found && SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, &IID_IImageList, (void **)&list)))
    {
        IImageList_GetIcon(list, info.iIcon, ILD_TRANSPARENT, &icon);
        IImageList_Release(list);
    }
    return icon;
}

/* Reads the Start menu's folders, now and after each change in them */
static DWORD WINAPI read_items(void *unused)
{
    static const int folders[2] = {CSIDL_PROGRAMS, CSIDL_COMMON_PROGRAMS};
    WCHAR path[2][MAX_PATH], system[MAX_PATH], target[MAX_PATH + 16];
    HANDLE changes[2];
    int i, count = 0;

    (void)unused;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetSystemDirectoryW(system, MAX_PATH);
    for (i = 0; i < 2; i++)
    {
        if (FAILED(SHGetFolderPathW(NULL, folders[i], NULL, 0, path[i]))) path[i][0] = 0;
        else if ((changes[count] = FindFirstChangeNotificationW(path[i], TRUE, FILE_NOTIFY_CHANGE_FILE_NAME |
                                       FILE_NOTIFY_CHANGE_DIR_NAME)) != INVALID_HANDLE_VALUE) count++;
    }
    for (;;)
    {
        struct items *read = calloc(1, sizeof(*read));
        int first;

        if (!read) return 1;
        /* Windows 10's menu has only what is in the folders */
        if (!windows10)
        {
            add_item(read, L"Desktop", L"", L"desktop", TRUE);
            add_item(read, L"File Explorer", L"", L"shell:" COMPUTER, FALSE);
            add_item(read, L"Control Panel", L"", L"shell:" CONTROL_PANEL, FALSE);
            swprintf(target, ARRAYSIZE(target), L"%ls\\taskmgr.exe", system);
            add_item(read, L"Task Manager", L"", target, FALSE);
        }
        else if (panels_only) add_item(read, L"Settings", L"", SETTINGS, FALSE);
        first = read->count;
        for (i = 0; i < 2; i++) if (path[i][0]) add_folder(read, path[i], L"", 0);
        qsort(read->list + first, read->count - first, sizeof(*read->list), compare_items);
        for (i = 0; i < read->count; i++)
            if (lstrcmpW(read->list[i].target, L"desktop")) read->list[i].icon = item_icon(read->list[i].target);
        PostMessageW(screen, WM_ITEMS, 0, (LPARAM)read);
        if (!count) return 0;
        i = WaitForMultipleObjects(count, changes, FALSE, INFINITE) - WAIT_OBJECT_0;
        if (i < 0 || i >= count) return 1;
        /* an installer makes several */
        do { Sleep(1500); FindNextChangeNotification(changes[i]); }
        while (WaitForSingleObject(changes[i], 0) == WAIT_OBJECT_0);
    }
}

/* ---- the layout ---- */

static BOOL starts_word(const WCHAR *name, const WCHAR *what)
{
    int length = lstrlenW(what);
    for (const WCHAR *p = name; *p; p++)
        if ((p == name || !IsCharAlphaNumericW(p[-1])) && !StrCmpNIW(p, what, length)) return TRUE;
    return FALSE;
}

static void layout(void)
{
    int rows, x = px(LEFT), row = 0, column_width = 0, i, kept = selected >= 0 && selected < shown_count ? shown[selected] : -1;
    const WCHAR *group = NULL;

    free(shown);
    shown = calloc(items.count + 1, sizeof(*shown));
    shown_count = 0;
    selected = -1;
    if (!shown) return;
    if (all || query[0])
    {
        int line = px(56), column = px(280);
        rows = max(1, (height - px(TOP) - px(50)) / line);
        for (i = 0; i < items.count; i++)
        {
            struct item *item = &items.list[i];
            if (query[0] && !starts_word(item->name, query)) continue;
            if (!query[0] && (!group || lstrcmpiW(group, item->group)))
            {
                /* a heading takes a line, not a column's last */
                if (group) row++;
                if (row >= rows - 1) { row = 0; x += column; }
                group = item->group;
                if (*group) row++;
            }
            if (row >= rows) { row = 0; x += column; }
            SetRect(&item->rect, x, px(TOP) + row * line, x + column - px(20), px(TOP) + (row + 1) * line - px(8));
            row++;
            if (i == kept) selected = shown_count;
            shown[shown_count++] = i;
        }
        canvas = x + column + px(LEFT);
    }
    else
    {
        /* tiles fill two columns, row by row, as on Windows */
        int size = px(TILE), gap = px(GAP), half = 0;
        rows = max(1, min(6, (height - px(TOP) - px(40)) / (size + gap)));
        for (i = 0; i < items.count; i++)
        {
            struct item *item = &items.list[i];
            if (!group || lstrcmpiW(group, item->group))
            {
                if (group) x += column_width + px(56);
                group = item->group;
                row = half = column_width = 0;
            }
            if (item->wide && half) { row++; half = 0; }
            if (row >= rows) { row = 0; x += 2 * (size + gap); column_width = 0; }
            SetRect(&item->rect, x + half * (size + gap), px(TOP) + row * (size + gap), 0, 0);
            item->rect.right = item->rect.left + (item->wide ? 2 * size + gap : size);
            item->rect.bottom = item->rect.top + size;
            column_width = max(column_width, (int)item->rect.right - x);
            if (item->wide || half) { row++; half = 0; }
            else half = 1;
            if (i == kept) selected = shown_count;
            shown[shown_count++] = i;
        }
        canvas = x + column_width + px(LEFT);
    }
    if (query[0] && shown_count) selected = 0;
    scroll_to = max(0, min(scroll_to, canvas - width));
    scroll = max(0, min(scroll, canvas - width));
}

/* ---- the picture ---- */

static void text(HDC dc, HFONT font, COLORREF color, const WCHAR *string, RECT rect, UINT format)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, string, -1, &rect, format | DT_NOPREFIX);
    SelectObject(dc, old);
}

static void fill(HDC dc, const RECT *rect, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, rect, GetStockObject(DC_BRUSH));
}

static COLORREF lighter(COLORREF color, int by)
{
    return RGB(min(255, GetRValue(color) + by), min(255, GetGValue(color) + by), min(255, GetBValue(color) + by));
}

static void draw_glyph(HDC dc, const RECT *rect, const WCHAR *glyph)
{
    HGDIOBJ pen = SelectObject(dc, CreatePen(PS_SOLID, px(2), RGB(255, 255, 255)));
    HGDIOBJ brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, rect->left, rect->top, rect->right, rect->bottom);
    SelectObject(dc, brush);
    DeleteObject(SelectObject(dc, pen));
    text(dc, font_glyph, RGB(255, 255, 255), glyph, *rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_picture(HDC dc, const RECT *rect)
{
    HDC memory;
    HGDIOBJ old;

    if (!wallpaper || !(memory = CreateCompatibleDC(dc))) return;
    old = SelectObject(memory, wallpaper);
    SetStretchBltMode(dc, HALFTONE);
    StretchBlt(dc, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top, memory, 0, 0,
               wallpaper_size.cx, wallpaper_size.cy, SRCCOPY);
    SelectObject(memory, old);
    DeleteDC(memory);
}

static void paint(HDC dc)
{
    const COLORREF white = RGB(255, 255, 255);
    RECT rect = {0, 0, width, height}, label;
    const WCHAR *group = NULL;
    int i, icon = px(48);

    fill(dc, &rect, color_back);
    SetBkMode(dc, TRANSPARENT);
    for (i = 0; i < shown_count; i++)
    {
        struct item *item = &items.list[shown[i]];
        BOOL first = !query[0] && (!group || lstrcmpiW(group, item->group));

        group = item->group;
        rect = item->rect;
        OffsetRect(&rect, -scroll, 0);
        if (first && *group)
        {
            label = rect;
            label.right = label.left + (all ? px(260) : 2 * px(TILE));
            if (all) { label.top -= px(56); label.bottom = rect.top - px(8); }
            else { label.top = px(TOP) - px(40); label.bottom = px(TOP) - px(8); }
            if (label.right > 0 && label.left < width)
                text(dc, font_group, white, group, label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        }
        if (rect.right <= 0 || rect.left >= width) continue;
        if (all || query[0])
        {
            RECT plate = {rect.left, rect.top, rect.left + rect.bottom - rect.top, rect.bottom};
            if (i == selected) fill(dc, &rect, lighter(color_back, 32));
            fill(dc, &plate, color_tile);
            if (item->icon)
                DrawIconEx(dc, plate.left + px(8), plate.top + px(8), item->icon, px(32), px(32), 0, NULL, DI_NORMAL);
            else draw_picture(dc, &plate);
            label = rect;
            label.left = plate.right + px(10);
            text(dc, font_tile, white, item->name, label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            continue;
        }
        if (i == selected)
        {
            RECT around = rect;
            InflateRect(&around, px(3), px(3));
            fill(dc, &around, lighter(color_back, 96));
        }
        if (i == pressed) InflateRect(&rect, -px(3), -px(3));
        fill(dc, &rect, color_tile);
        if (!item->icon && item->wide) draw_picture(dc, &rect);
        else if (item->icon)
            DrawIconEx(dc, (rect.left + rect.right - icon) / 2, (rect.top + rect.bottom - icon) / 2 - px(10), item->icon,
                       icon, icon, 0, NULL, DI_NORMAL);
        label = rect;
        InflateRect(&label, -px(10), -px(8));
        label.top = label.bottom - px(34);
        {
            RECT measure = label;
            HGDIOBJ old = SelectObject(dc, font_tile);
            DrawTextW(dc, item->name, -1, &measure, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);
            SelectObject(dc, old);
            if (measure.bottom < label.bottom) label.top = label.bottom - (measure.bottom - measure.top);
        }
        text(dc, font_tile, white, item->name, label, DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
    }
    /* the title and the user stay where they are */
    SetRect(&rect, px(LEFT), px(40), width / 2, px(120));
    text(dc, font_title, white, query[0] || all ? L"Apps" : L"Start", rect, DT_SINGLELINE | DT_VCENTER);
    if (query[0])
    {
        HGDIOBJ old = SelectObject(dc, font_name);
        SIZE size = {0};
        SetRect(&search_rect, width - px(400), px(60), width - px(60), px(100));
        fill(dc, &search_rect, white);
        label = search_rect;
        label.left += px(10);
        text(dc, font_name, RGB(32, 32, 32), query, label, DT_SINGLELINE | DT_VCENTER);
        GetTextExtentPoint32W(dc, query, lstrlenW(query), &size);
        SelectObject(dc, old);
        SetRect(&label, label.left + size.cx + 1, label.top + px(8), label.left + size.cx + 2, label.bottom - px(8));
        fill(dc, &label, RGB(32, 32, 32));
        if (!shown_count)
        {
            SetRect(&label, px(LEFT), px(TOP), width - px(LEFT), px(TOP) + px(40));
            text(dc, font_name, white, L"No apps match your search.", label, DT_SINGLELINE);
        }
        SetRectEmpty(&user_rect);
    }
    else
    {
        SetRect(&user_rect, width - px(400), px(56), width - px(60), px(104));
        label = user_rect;
        label.left = label.right - px(40);
        label.top += px(4);
        label.bottom = label.top + px(40);
        fill(dc, &label, color_accent);
        text(dc, font_glyph, white, L"\xe13d", label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        label.right = label.left - px(12);
        label.left = user_rect.left;
        text(dc, font_name, white, user, label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SetRect(&arrow_rect, px(LEFT), height - px(44), px(LEFT) + px(32), height - px(12));
    if (query[0]) SetRectEmpty(&arrow_rect);
    else draw_glyph(dc, &arrow_rect, all ? L"\xe110" : L"\xe1fd");
}

/* ---- what it does ---- */

static BOOL CALLBACK find_window(HWND window, LPARAM found)
{
    LONG extended = GetWindowLongW(window, GWL_EXSTYLE);
    if (!IsWindowVisible(window) || IsIconic(window) || (extended & (WS_EX_TOPMOST | WS_EX_NOACTIVATE))) return TRUE;
    *(HWND *)found = window;
    return FALSE;
}

/* Back to the topmost window, which may be the desktop. The one from before is
 * not known: Wine gives the taskbar the foreground for the Windows key. */
static HWND top_window(void)
{
    HWND window = NULL;
    EnumWindows(find_window, (LPARAM)&window);
    return window ? window : FindWindowW(L"Progman", NULL);
}

void focus_previous(void)
{
    SetForegroundWindow(top_window());
}

/* A started program's window gets the foreground, which its process may not
 * take itself: it was started by one that had given it up. */
void open_program(const WCHAR *file, const WCHAR *arguments)
{
    launched_over = top_window();
    launched_at = GetTickCount();
    AllowSetForegroundWindow(ASFW_ANY);
    ShellExecuteW(NULL, NULL, file, arguments, NULL, SW_SHOWNORMAL);
    SetTimer(screen, TIMER_FRONT, 100, NULL);
}

static void front_program(void)
{
    HWND top = top_window();
    if (IsWindowVisible(screen) || GetTickCount() - launched_at > 10000) KillTimer(screen, TIMER_FRONT);
    else if (top != launched_over)
    {
        KillTimer(screen, TIMER_FRONT);
        if (GetForegroundWindow() != top) SetForegroundWindow(top);
    }
}

static void hide_screen(void)
{
    if (!IsWindowVisible(screen)) return;
    closed_at = GetTickCount();
    ShowWindow(screen, SW_HIDE);
}

static void close_screen(void)
{
    BOOL front = GetForegroundWindow() == screen;
    if (!IsWindowVisible(screen)) return;
    hide_screen();
    if (front) focus_previous();
}

static void read_look(void)
{
    WCHAR path[MAX_PATH] = {0};
    HBITMAP bitmap = NULL;
    BITMAP info;
    HDC dc = GetDC(NULL), from, to;

    color_back = immersive_color(L"ImmersiveStartBackground", RGB(24, 0, 82));
    color_tile = immersive_color(L"ImmersiveStartDesktopTilesBackground", lighter(color_back, 40));
    color_accent = immersive_color(L"ImmersiveStartHighlight", lighter(color_back, 80));
    if (wallpaper) DeleteObject(wallpaper);
    wallpaper = NULL;
    /* the desktop, small, for its tile */
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, path, 0);
    wallpaper_size.cx = 2 * px(TILE) + px(GAP);
    wallpaper_size.cy = px(TILE);
    if (path[0])
    {
        /* by its content: the desktop's own copy has no extension */
        IPicture *picture = NULL;
        IStream *stream;
        OLE_HANDLE handle = 0;
        if (SUCCEEDED(SHCreateStreamOnFileW(path, STGM_READ | STGM_SHARE_DENY_NONE, &stream)))
        {
            if (SUCCEEDED(OleLoadPicture(stream, 0, FALSE, &IID_IPicture, (void **)&picture)))
            {
                if (SUCCEEDED(IPicture_get_Handle(picture, &handle)))
                    bitmap = CopyImage((HANDLE)(ULONG_PTR)handle, IMAGE_BITMAP, 0, 0, 0);
                IPicture_Release(picture);
            }
            IStream_Release(stream);
        }
    }
    if (bitmap && GetObjectW(bitmap, sizeof(info), &info) && (wallpaper = CreateCompatibleBitmap(dc, wallpaper_size.cx,
                                                                                                wallpaper_size.cy)))
    {
        HGDIOBJ old_from, old_to;
        int high = min(info.bmHeight, MulDiv(info.bmWidth, wallpaper_size.cy, wallpaper_size.cx));
        from = CreateCompatibleDC(dc);
        to = CreateCompatibleDC(dc);
        old_from = SelectObject(from, bitmap);
        old_to = SelectObject(to, wallpaper);
        SetStretchBltMode(to, HALFTONE);
        StretchBlt(to, 0, 0, wallpaper_size.cx, wallpaper_size.cy, from, 0, (info.bmHeight - high) / 2, info.bmWidth,
                   high, SRCCOPY);
        SelectObject(from, old_from);
        SelectObject(to, old_to);
        DeleteDC(from);
        DeleteDC(to);
    }
    if (bitmap) DeleteObject(bitmap);
    ReleaseDC(NULL, dc);
}

/* The key's or the click's message comes from another process, which has the foreground */
void take_foreground(HWND window)
{
    DWORD foreground = GetWindowThreadProcessId(GetForegroundWindow(), NULL), own = GetCurrentThreadId();
    if (foreground && foreground != own) AttachThreadInput(own, foreground, TRUE);
    SetForegroundWindow(window);
    SetFocus(window);
    if (foreground && foreground != own) AttachThreadInput(own, foreground, FALSE);
}

static void open_screen(void)
{
    ShowWindow(tip, SW_HIDE);
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
    query[0] = 0;
    all = FALSE;
    selected = pressed = -1;
    scroll = scroll_to = 0;
    read_look();
    layout();
    /* it comes in from the right */
    scroll = -px(80);
    SetWindowPos(screen, HWND_TOPMOST, 0, 0, width, height, SWP_SHOWWINDOW);
    take_foreground(screen);
    SetTimer(screen, TIMER_SLIDE, 15, NULL);
}

static void toggle_screen(void)
{
    if (windows10) { menu10_toggle(FALSE); return; }
    if (IsWindowVisible(screen)) close_screen();
    /* the key took the foreground away already, which closed it */
    else if (GetTickCount() - closed_at > 400) open_screen();
}

void open_target(const WCHAR *target)
{
    if (!lstrcmpW(target, SETTINGS)) open_program(EXPLORER, target);
    else if (!wcsncmp(target, L"shell:", 6)) open_program(EXPLORER, target + 6);
    else open_program(target, NULL);
}

static void launch(int index)
{
    struct item *item;
    WCHAR target[MAX_PATH];

    if (index < 0 || index >= shown_count) return;
    item = &items.list[shown[index]];
    lstrcpynW(target, item->target, ARRAYSIZE(target));
    if (!lstrcmpW(target, L"desktop"))
    {
        close_screen();
        PostMessageW(FindWindowW(L"Shell_TrayWnd", NULL), WM_COMMAND, 407, 0); /* Show the desktop */
        return;
    }
    /* the program's window takes the foreground, which nothing else has then */
    hide_screen();
    open_target(target);
}

static void leave_menu(void)
{
    HMENU menu = CreatePopupMenu();
    int chosen;

    AppendMenuW(menu, MF_STRING, 1, L"&Lock");
    AppendMenuW(menu, MF_STRING, 2, L"Sign &out");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 3, L"Sh&ut down");
    AppendMenuW(menu, MF_STRING, 4, L"&Restart");
    chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, user_rect.right, user_rect.bottom, 0, screen, NULL);
    DestroyMenu(menu);
    if (!chosen) return;
    close_screen();
    if (chosen == 1) LockWorkStation();
    else ExitWindowsEx(chosen == 2 ? EWX_LOGOFF : chosen == 3 ? EWX_SHUTDOWN | EWX_POWEROFF : EWX_REBOOT, 0);
}

/* The corner's right click */
static void tools_menu(void)
{
    HMENU menu = CreatePopupMenu();
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HWND owner = corner ? corner : tip;
    int chosen;

    AppendMenuW(menu, MF_STRING, 1, L"Programs and &Features");
    AppendMenuW(menu, MF_STRING, 2, L"Command Prompt");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 3, L"&Task Manager");
    AppendMenuW(menu, MF_STRING, 4, L"Control &Panel");
    AppendMenuW(menu, MF_STRING, 5, L"File &Explorer");
    AppendMenuW(menu, MF_STRING, 6, L"&Run");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 7, L"&Desktop");
    SetForegroundWindow(owner);
    chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_BOTTOMALIGN, 0, GetSystemMetrics(SM_CYSCREEN) - px(40), 0, owner,
                            NULL);
    DestroyMenu(menu);
    if (chosen == 1) open_program(L"control.exe", L"appwiz.cpl");
    else if (chosen == 2) open_program(L"cmd.exe", NULL);
    else if (chosen == 3) open_program(L"taskmgr.exe", NULL);
    else if (chosen == 4) open_program(EXPLORER, CONTROL_PANEL);
    else if (chosen == 5) open_program(EXPLORER, COMPUTER);
    else if (chosen == 6) PostMessageW(tray, WM_COMMAND, 401, 0);
    else if (chosen == 7) PostMessageW(tray, WM_COMMAND, 407, 0);
}

static int item_at(int x, int y)
{
    POINT point = {x + scroll, y};
    for (int i = 0; i < shown_count; i++)
        if (PtInRect(&items.list[shown[i]].rect, point)) return i;
    return -1;
}

static void show_selected(void)
{
    RECT *rect;
    if (selected < 0) return;
    rect = &items.list[shown[selected]].rect;
    if (rect->left < scroll_to + px(LEFT)) scroll_to = rect->left - px(LEFT);
    if (rect->right > scroll_to + width - px(LEFT)) scroll_to = rect->right - width + px(LEFT);
    scroll_to = max(0, min(scroll_to, canvas - width));
    SetTimer(screen, TIMER_SLIDE, 15, NULL);
}

/* The nearest tile in the arrow's direction */
static void move_selection(int dx, int dy)
{
    int best = -1, best_distance = 0x7fffffff, i;
    RECT *from, *to;

    if (selected < 0) { selected = shown_count ? 0 : -1; return; }
    from = &items.list[shown[selected]].rect;
    for (i = 0; i < shown_count; i++)
    {
        int x, y, along, across;
        to = &items.list[shown[i]].rect;
        x = to->left - from->left;
        y = to->top - from->top;
        along = dx ? x * dx : y * dy;
        across = abs(dx ? y : x);
        if (along <= 0 || (dy && across > px(TILE)) || along + 3 * across >= best_distance) continue;
        best_distance = along + 3 * across;
        best = i;
    }
    if (best >= 0) selected = best;
}

static LRESULT CALLBACK screen_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    PAINTSTRUCT ps;
    POINT point = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    int i;

    if (message == start_button && start_button)
    {
        if (wparam) tools_menu();
        else if (windows10) menu10_toggle(lparam != 0);
        else toggle_screen();
        return 0;
    }
    if (message == flyout && flyout)
    {
        if (windows10) flyouts10_show(wparam, lparam != 0);
        return 0;
    }
    if (message == shell_hook && shell_hook)
    {
        if ((wparam & 0x7fff) == HSHELL_TASKMAN) toggle_screen();
        return 0;
    }
    switch (message)
    {
    case WM_TYPED:
        menu10_search((WCHAR[2]){wparam});
        return 0;
    case WM_ITEMS:
    {
        struct items *read = (struct items *)lparam;
        for (i = 0; i < items.count; i++)
        {
            if (items.list[i].icon) DestroyIcon(items.list[i].icon);
            free(items.list[i].pixels);
        }
        free(items.list);
        items = *read;
        free(read);
        if (windows10) menu10_changed();
        layout();
        InvalidateRect(window, NULL, FALSE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        HDC dc = BeginPaint(window, &ps), memory = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
        HGDIOBJ old = SelectObject(memory, bitmap);
        paint(memory);
        BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_HOTKEY:
        if (panels_only) { menu10_toggle(TRUE); return 0; }
        hide_screen();
        if (wparam == 'E') open_program(EXPLORER, COMPUTER);
        else if (wparam == 'X') tools_menu();
        else if (wparam == 'R') PostMessageW(FindWindowW(L"Shell_TrayWnd", NULL), WM_COMMAND, 401, 0);
        else if (wparam == 'D') PostMessageW(FindWindowW(L"Shell_TrayWnd", NULL), WM_COMMAND, 407, 0);
        return 0;
    case WM_TIMER:
        if (wparam == TIMER_FRONT) { front_program(); return 0; }
        i = scroll_to - scroll;
        if (abs(i) <= 1) { scroll = scroll_to; KillTimer(window, TIMER_SLIDE); }
        else scroll += i / 4 ? i / 4 : i / abs(i);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_MOUSEWHEEL:
        scroll_to = max(0, min(scroll_to - GET_WHEEL_DELTA_WPARAM(wparam) * px(TILE) / WHEEL_DELTA, canvas - width));
        SetTimer(window, TIMER_SLIDE, 15, NULL);
        return 0;
    case WM_MOUSEMOVE:
        i = item_at(point.x, point.y);
        if (i != selected && !(query[0] && i < 0)) { selected = i; InvalidateRect(window, NULL, FALSE); }
        return 0;
    case WM_LBUTTONDOWN:
        pressed = item_at(point.x, point.y);
        SetCapture(window);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP:
        i = pressed;
        pressed = -1;
        ReleaseCapture();
        InvalidateRect(window, NULL, FALSE);
        if (i >= 0) { if (i == item_at(point.x, point.y)) launch(i); }
        else if (PtInRect(&user_rect, point)) leave_menu();
        else if (PtInRect(&arrow_rect, point)) goto all_programs;
        else if (point.x < px(CORNER) && point.y >= height - px(CORNER)) close_screen();
        return 0;
    case WM_RBUTTONUP:
    all_programs:
        query[0] = 0;
        all = !all;
        selected = -1;
        scroll_to = 0;
        layout();
        scroll = -px(40);
        SetTimer(window, TIMER_SLIDE, 15, NULL);
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_CHAR:
        i = lstrlenW(query);
        if (wparam == VK_BACK) { if (i) query[i - 1] = 0; }
        else if (wparam < ' ' || i + 1 >= (int)ARRAYSIZE(query) || (wparam == ' ' && !i)) return 0;
        else { query[i] = (WCHAR)wparam; query[i + 1] = 0; }
        scroll = scroll_to = 0;
        layout();
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_KEYDOWN:
        switch (wparam)
        {
        case VK_ESCAPE:
            if (!query[0] && !all) { close_screen(); return 0; }
            query[0] = 0;
            all = FALSE;
            layout();
            break;
        case VK_RETURN: launch(selected); return 0;
        case VK_LEFT:  move_selection(-1, 0); break;
        case VK_RIGHT: move_selection(1, 0); break;
        case VK_UP:    move_selection(0, -1); break;
        case VK_DOWN:  move_selection(0, 1); break;
        case VK_HOME:  selected = shown_count ? 0 : -1; break;
        case VK_END:   selected = shown_count - 1; break;
        default: return 0;
        }
        show_selected();
        InvalidateRect(window, NULL, FALSE);
        return 0;
    case WM_ACTIVATE:
        /* its own menu does not take the activation away */
        if (LOWORD(wparam) == WA_INACTIVE) hide_screen();
        return 0;
    case WM_CLOSE:
        close_screen();
        return 0;
    case WM_DISPLAYCHANGE:
        close_screen();
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* ---- the corner ---- */

static void hide_tip(void)
{
    ShowWindow(tip, SW_HIDE);
    KillTimer(tip, TIMER_TIP);
    tip_tracking = FALSE;
}

static LRESULT CALLBACK tip_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    PAINTSTRUCT ps;
    RECT rect, tile;
    POINT cursor;
    HDC dc;

    switch (message)
    {
    case WM_PAINT:
        dc = BeginPaint(window, &ps);
        GetClientRect(window, &rect);
        fill(dc, &rect, lighter(color_back, 90));
        InflateRect(&rect, -px(2), -px(2));
        fill(dc, &rect, color_back);
        for (int i = 0; i < 15; i++)
        {
            SetRect(&tile, px(18 + 24 * (i % 5)), px(34 + 24 * (i / 5)), 0, 0);
            tile.right = tile.left + px(20);
            tile.bottom = tile.top + px(20);
            fill(dc, &tile, i % 4 ? color_tile : color_accent);
        }
        SetBkMode(dc, TRANSPARENT);
        SetRect(&tile, px(18), px(6), rect.right, px(32));
        text(dc, font_name, RGB(255, 255, 255), L"Start", tile, DT_SINGLELINE | DT_VCENTER);
        EndPaint(window, &ps);
        return 0;
    case WM_LBUTTONUP:
        hide_tip();
        toggle_screen();
        return 0;
    case WM_RBUTTONUP:
        hide_tip();
        tools_menu();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_TIMER:
        GetCursorPos(&cursor);
        GetWindowRect(window, &rect);
        if (!PtInRect(&rect, cursor)) hide_tip();
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static LRESULT CALLBACK corner_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    int high = GetSystemMetrics(SM_CYSCREEN);

    switch (message)
    {
    case WM_MOUSEMOVE:
        if (tip_tracking || IsWindowVisible(screen)) return 0;
        tip_tracking = TRUE;
        SetWindowPos(tip, HWND_TOPMOST, 0, high - px(118), px(150), px(118), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetTimer(tip, TIMER_TIP, 150, NULL);
        return 0;
    case WM_LBUTTONUP:
        hide_tip();
        toggle_screen();
        return 0;
    case WM_RBUTTONUP:
        hide_tip();
        tools_menu();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* A click on this window of the taskbar opens the Start screen: Wine's dcomp.dll
 * catches it inside Explorer, as it does for Windows 8.1's Start button. */
static void attach(HWND window, WPARAM search)
{
    HMODULE module = LoadLibraryW(L"dcomp.dll");
    HOOKPROC proc = module ? (HOOKPROC)(void *)GetProcAddress(module, "StartButtonHook") : NULL;
    DWORD_PTR result;
    HHOOK hook;

    if (!window || !proc) return;
    if (!(hook = SetWindowsHookExW(WH_CALLWNDPROC, proc, module, GetWindowThreadProcessId(window, NULL)))) return;
    SendMessageTimeoutW(window, RegisterWindowMessageW(L"Win4WineStartAttach"), search, 0, SMTO_NORMAL, 5000, &result);
    UnhookWindowsHookEx(hook);
}

/* Owned by the taskbar, so that a window over the taskbar covers it too */
static void make_corner(HINSTANCE instance)
{
    int side = px(CORNER), high = GetSystemMetrics(SM_CYSCREEN);

    if (corner && IsWindow(corner)) DestroyWindow(corner);
    corner = NULL;
    /* Windows 8.1's taskbar has a Start button there, whose clicks come here (Wine's dcomp.dll) */
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL), button = FindWindowExW(tray, NULL, L"Start", NULL);
    if (button)
    {
        /* Windows 10's has a search box too */
        HWND search = FindWindowExW(tray, NULL, L"TrayDummySearchControl", NULL);
        if (search)
        {
            if (!panels_only) attach(button, 0);
            attach(FindWindowExW(search, NULL, L"Button", NULL), 1);
        }
        return;
    }
    corner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, L"Win4WineStartCorner", NULL,
                             WS_POPUP, 0, high - side, side, side, tray, NULL, instance, NULL);
    SetLayeredWindowAttributes(corner, 0, 1, LWA_ALPHA);
    ShowWindow(corner, SW_SHOWNOACTIVATE);
}

/* TaskbarCreated goes to top-level windows; this one is never shown */
static LRESULT CALLBACK watch_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if ((message == taskbar_created && taskbar_created) || message == WM_DISPLAYCHANGE)
        make_corner((HINSTANCE)GetWindowLongPtrW(window, GWLP_HINSTANCE));
    return DefWindowProcW(window, message, wparam, lparam);
}

static HFONT make_font(const WCHAR *face, int size, int weight)
{
    return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}

/* A new user's Explorer sets the wallpaper itself, but makes its copy of the
 * picture (TranscodedWallpaper), which it paints the desktop with, only after
 * the desktop is there, and leaves that black. Tell the desktop to load it. */
static DWORD WINAPI first_wallpaper(void *unused)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    WCHAR path[MAX_PATH];
    FILETIME now;

    (void)unused;
    if (!ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Windows\\Themes\\TranscodedWallpaper", path, MAX_PATH)) return 0;
    for (int i = 0; i < 20; i++)
    {
        Sleep(500);
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) continue;
        GetSystemTimeAsFileTime(&now);
        if (((ULARGE_INTEGER){{now.dwLowDateTime, now.dwHighDateTime}}).QuadPart -
            ((ULARGE_INTEGER){{data.ftLastWriteTime.dwLowDateTime, data.ftLastWriteTime.dwHighDateTime}}).QuadPart >
            60 * 10000000ull) return 0; /* from an earlier session */
        Sleep(1000);
        PostMessageW(GetShellWindow(), 0x34, 4, 0);
        return 0;
    }
    return 0;
}

/* With Microsoft's own Windows 10 Start menu this program has only the search
 * pane, whose own is Cortana's program (SearchUI.exe), and the network's panel. */

/* A key typed into the Start menu goes on in the search pane */
static LRESULT CALLBACK typing_hook(int code, WPARAM wparam, LPARAM lparam)
{
    const KBDLLHOOKSTRUCT *key = (const KBDLLHOOKSTRUCT *)lparam;
    WCHAR name[32], typed[4];
    BYTE state[256] = {0};
    HWND front;

    if (code == HC_ACTION && wparam == WM_KEYDOWN && key->vkCode > VK_SPACE && MapVirtualKeyW(key->vkCode, MAPVK_VK_TO_CHAR) &&
        GetAsyncKeyState(VK_CONTROL) >= 0 && GetAsyncKeyState(VK_MENU) >= 0 && GetAsyncKeyState(VK_LWIN) >= 0 &&
        GetAsyncKeyState(VK_RWIN) >= 0 && (front = GetForegroundWindow()) &&
        GetClassNameW(front, name, ARRAYSIZE(name)) && !lstrcmpW(name, L"Windows.UI.Core.CoreWindow") &&
        GetWindowTextW(front, name, ARRAYSIZE(name)) && !lstrcmpW(name, L"Start"))
    {
        if (GetAsyncKeyState(VK_SHIFT) < 0) state[VK_SHIFT] = 0x80;
        if (GetKeyState(VK_CAPITAL) & 1) state[VK_CAPITAL] = 1;
        if (ToUnicode(key->vkCode, key->scanCode, state, typed, ARRAYSIZE(typed), 0) == 1 && typed[0] > ' ')
        {
            PostMessageW(screen, WM_TYPED, typed[0], 0);
            return 1;
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

static int run(void)
{
    MSG message;

    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *arguments, int show)
{
    WNDCLASSW class = {0};
    DWORD length = ARRAYSIZE(user);

    (void)previous; (void)show;
    panels_only = !lstrcmpiW(arguments, L"/panels");
    CreateMutexW(NULL, FALSE, L"Win4WineStartScreen");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    /* Windows' broker service sets this event at the logon. Windows 10's Explorer
     * waits for it before it fills its taskbar (the buttons, the icons, the clock). */
    HANDLE logon = panels_only ? NULL : CreateEventW(NULL, TRUE, TRUE, L"BINotifiedNewSessionEvent");
    if (logon) SetEvent(logon);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (!GetUserNameW(user, &length)) lstrcpyW(user, L"User");
    font_title = make_font(L"Segoe UI Light", 56, FW_LIGHT);
    font_group = make_font(L"Segoe UI Light", 20, FW_LIGHT);
    font_name = make_font(L"Segoe UI Light", 22, FW_LIGHT);
    font_tile = make_font(L"Segoe UI", 12, FW_NORMAL);
    font_glyph = make_font(L"Segoe UI Symbol", 16, FW_NORMAL);
    {
        OSVERSIONINFOW version = {.dwOSVersionInfoSize = sizeof(version)};
        LONG (WINAPI *get)(OSVERSIONINFOW *) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
        windows10 = get && !get(&version) && version.dwMajorVersion >= 10;
    }
    if (windows10) windows10 = menu10_create(instance, user) && flyouts10_create(instance);
    read_look();
    class.hInstance = instance;
    class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    class.lpfnWndProc = screen_proc;
    class.lpszClassName = L"Win4WineStartScreen";
    RegisterClassW(&class);
    class.lpfnWndProc = tip_proc;
    class.lpszClassName = L"Win4WineStartTip";
    RegisterClassW(&class);
    class.lpfnWndProc = corner_proc;
    class.lpszClassName = L"Win4WineStartCorner";
    RegisterClassW(&class);
    class.lpfnWndProc = watch_proc;
    class.lpszClassName = L"Win4WineStartWatch";
    RegisterClassW(&class);
    screen = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Win4WineStartScreen", L"Start", WS_POPUP, 0, 0,
                             GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, instance, NULL);
    tip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"Win4WineStartTip", NULL, WS_POPUP, 0, 0, 1, 1,
                          NULL, NULL, instance, NULL);
    CreateWindowExW(0, L"Win4WineStartWatch", NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!screen || !tip) return 1;
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    shell_hook = RegisterWindowMessageW(L"SHELLHOOK");
    start_button = RegisterWindowMessageW(L"Win4WineStart");
    flyout = RegisterWindowMessageW(L"Win4WineFlyout");
    if (panels_only)
    {
        for (const char *key = "SQ"; *key; key++) RegisterHotKey(screen, *key, MOD_WIN | MOD_NOREPEAT, *key);
        SetWindowsHookExW(WH_KEYBOARD_LL, typing_hook, instance, 0);
        make_corner(instance);
        CloseHandle(CreateThread(NULL, 0, read_items, NULL, 0, NULL));
        return run();
    }
    RegisterShellHookWindow(screen);
    /* Windows 8's immersive shell has these keys; those that Explorer has are refused here. */
    for (const char *key = "EXRD"; *key; key++) RegisterHotKey(screen, *key, MOD_WIN | MOD_NOREPEAT, *key);
    make_corner(instance);
    /* After logon the desktop is in the foreground, but the X server's focus is
     * still the taskbar's, which was there first: it only follows a change. */
    if (GetForegroundWindow() == FindWindowW(L"Progman", NULL)) SetForegroundWindow(FindWindowW(L"Shell_TrayWnd", NULL));
    Sleep(100);
    SetForegroundWindow(FindWindowW(L"Progman", NULL));
    CloseHandle(CreateThread(NULL, 0, first_wallpaper, NULL, 0, NULL));
    CloseHandle(CreateThread(NULL, 0, read_items, NULL, 0, NULL));
    if (!lstrcmpiW(arguments, L"open")) toggle_screen();
    return run();
}
