/* The pages of "Linux Update" in the Control Panel's window, laid out as Windows
 * Update is: page 1 has the state and links, page 2 the list of the updates.
 * They only show the updates; they install nothing.
 *
 * They run in Explorer, so nothing here waits: a thread has "linux-update" beside
 * the DLL (session/linux-update.c) ask PackageKit, and all pages show its last
 * answer. The thread holds the DLL, and a page that has gone is told nothing.
 *
 * For tests, HKCU\Software\win4wine\LinuxUpdate, read for each question:
 *   TestFile (REG_SZ)    show the updates in this file, a Windows or a Linux path,
 *                        instead of the system's (session/linux-update.c has its format)
 *   Debug (REG_DWORD)    1: print the start of each answer to the session's log
 *
 * The left side and the colors of the texts are the theme's, by the documented
 * parts of its class CONTROLPANEL; the pictures are resources/linux-update*.svg.
 *
 * bridge-wm/build.sh builds it with linux-update-folder.c, the folder that Explorer
 * opens, as .local/bridge/linux-update.dll. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include "linux-update-page.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include <vssym32.h>
#define ANSWER_BYTES (4 * 1024 * 1024) /* thousands of updates */
#include "linuxhelper.h"

/* Longer than the helper gives PackageKit (SECONDS there). */
#define HELPER_WAIT 300000
/* An answer this new is shown again to who comes back. */
#define NEW_MS 60000
#define WM_CHANGED (WM_APP + 1) /* there is another answer, or a question */
#define WM_GO (WM_APP + 2)      /* wParam: the link that was clicked */

enum { ICON_MAIN = 1, ICON_OK, ICON_AVAILABLE };
enum { ID_HOME = 100, ID_CHECK, ID_IMPORTANT, ID_OPTIONAL, ID_LIST, /* the ones with the keyboard, in its order */
       ID_TITLE, ID_HEAD, ID_DETAIL, ID_CHECKED_LABEL, ID_CHECKED, ID_FOR_LABEL, ID_FOR, ID_WHY };

/* The layout, in pixels at 96 DPI. */
enum { NAVIGATION = 188, MARGIN = 20, PANEL_TOP = 54, PANEL_HEIGHT = 100, BAR = 8, PICTURE = 48, LINE = 22,
       ROWS_TOP = PANEL_TOP + PANEL_HEIGHT + 14, WHY_TOP = ROWS_TOP + 2 * LINE + 10, LIST_TOP = 78 };

static const WCHAR class_name[] = L"win4wine.LinuxUpdatePage";

BOOL page_japanese(void)
{
    return PRIMARYLANGID(GetUserDefaultLangID()) == LANG_JAPANESE;
}

#define T(ja, en) (page_japanese() ? L##ja : L##en)

struct update {
    BOOL important;
    const WCHAR *name, *version, *summary;
};

/* What the helper said. Nothing changes in it, so that the pages can share it. */
struct answer {
    LONG references;
    DWORD error; /* the helper did not answer */
    BOOL test;   /* from TestFile */
    ULONGLONG when; /* GetTickCount64 */
    ULONGLONG checked; /* when the package lists were read, in seconds since 1970; 0: unknown */
    const WCHAR *status, *why, *system;
    int count, important;
    struct update *updates;
    WCHAR *text; /* all the texts above */
};

struct page {
    HWND window, tooltip;
    enum place place;
    IShellBrowser *browser;
    LPCITEMIDLIST folder;
    struct answer *answer; /* the one it shows; NULL: none yet */
    HFONT font, bold, large;
    HICON pictures[ICON_AVAILABLE + 1];
    HTHEME theme;
    int dpi, picture;
    BOOL panel; /* the box with the state is there */
    COLORREF bar;
    HWND hot; /* the link under the mouse */
    LVHITTESTINFO hovered; /* what the mouse is on in the list */
    WCHAR tip[4096];
    struct page *next;
};

/* The last answer, for all the pages of all the windows. */
static SRWLOCK lock = SRWLOCK_INIT;
static struct answer *last;
static BOOL asking;       /* a question is under way */
static BOOL checking;     /* it is a check */
static BOOL check_wanted; /* one comes after it */
static struct page *pages;

/* Asking the Linux side ------------------------------------------------------- */

static void release_answer(struct answer *answer)
{
    if (!answer || InterlockedDecrement(&answer->references)) return;
    free(answer->updates);
    free(answer->text);
    free(answer);
}

/* Within the lock. */
static void tell_pages(void)
{
    struct page *page;

    for (page = pages; page; page = page->next) PostMessageW(page->window, WM_CHANGED, 0, 0);
}

/* LINE, "important or other|NAME|VERSION|DESCRIPTION", taken apart in place. */
static BOOL read_update(WCHAR *line, struct update *update)
{
    WCHAR *name, *version, *summary;

    if (!(name = wcschr(line, '|')) || !(version = wcschr(name + 1, '|')) || !(summary = wcschr(version + 1, '|')))
        return FALSE;
    *name++ = *version++ = *summary++ = 0;
    update->important = !wcscmp(line, L"important");
    update->name = name;
    update->version = version;
    update->summary = summary;
    return TRUE;
}

/* TEXT, "key=value" lines, into ANSWER. */
static BOOL read_answer(struct answer *answer, const char *text)
{
    int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0), lines = 1;
    WCHAR *line, *next, *value;

    if (!(answer->text = malloc(size * sizeof(WCHAR)))) return FALSE;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, answer->text, size);
    for (line = answer->text; *line; line++) lines += *line == '\n';
    if (!(answer->updates = malloc(lines * sizeof(*answer->updates)))) return FALSE;
    for (line = answer->text; line; line = next)
    {
        if ((next = wcschr(line, '\n'))) *next++ = 0;
        if (!(value = wcschr(line, '='))) continue;
        *value++ = 0;
        if (!wcscmp(line, L"status")) answer->status = value;
        else if (!wcscmp(line, L"error")) answer->why = value;
        else if (!wcscmp(line, L"system")) answer->system = value;
        else if (!wcscmp(line, L"checked")) answer->checked = _wcstoui64(value, NULL, 10);
        else if (!wcscmp(line, L"update") && read_update(value, &answer->updates[answer->count]))
            answer->important += answer->updates[answer->count++].important;
    }
    return TRUE;
}

/* The Linux name of TestFile's PATH, which may be one already, in place. */
static void linux_name(WCHAR *path, int size)
{
    char *name = *path == '/' ? NULL : unix_name(path);

    if (!name) return;
    MultiByteToWideChar(CP_UNIXCP, 0, name, -1, path, size);
    HeapFree(GetProcessHeap(), 0, name);
}

/* Ask the helper, and wait. NULL: no memory. */
static struct answer *ask_helper(BOOL check)
{
    static const WCHAR key[] = L"Software\\win4wine\\LinuxUpdate";
    struct request *request = calloc(1, sizeof(*request));
    struct answer *answer = calloc(1, sizeof(*answer));
    char *text = calloc(1, ANSWER_BYTES);
    WCHAR file[MAX_PATH * 4] = L"";
    DWORD size = sizeof(file), debug = 0;

    if (answer) answer->references = 1;
    if (request && answer && text)
    {
        add_line(request, "op", check ? L"check" : L"list");
        if (!RegGetValueW(HKEY_CURRENT_USER, key, L"TestFile", RRF_RT_REG_SZ, NULL, file, &size) && *file)
        {
            answer->test = TRUE;
            linux_name(file, ARRAYSIZE(file));
            add_line(request, "test", file);
        }
        size = sizeof(debug);
        if (!RegGetValueW(HKEY_CURRENT_USER, key, L"Debug", RRF_RT_REG_DWORD, NULL, &debug, &size) && debug)
            add_line(request, "debug", L"1");
        answer->status = answer->why = answer->system = L"";
        answer->error = run_helper_for(module, L"linux-update", request, text, ANSWER_BYTES, HELPER_WAIT);
        if (!answer->error && !read_answer(answer, text)) answer->error = ERROR_NOT_ENOUGH_MEMORY;
        answer->when = GetTickCount64();
    }
    else
    {
        free(answer);
        answer = NULL;
    }
    free(text);
    free(request);
    return answer;
}

static DWORD WINAPI asker(void *unused)
{
    struct answer *answer, *old;
    BOOL check, more;

    (void)unused;
    do
    {
        AcquireSRWLockShared(&lock);
        check = checking;
        ReleaseSRWLockShared(&lock);
        answer = ask_helper(check);
        AcquireSRWLockExclusive(&lock);
        old = last;
        if (answer) last = answer;
        asking = checking = more = check_wanted;
        check_wanted = FALSE;
        tell_pages();
        ReleaseSRWLockExclusive(&lock);
        if (answer) release_answer(old);
    } while (more);
    InterlockedDecrement(&objects);
    FreeLibraryAndExitThread(module, 0);
}

/* The updates PackageKit knows of, or after CHECK those it finds now. One
 * question at a time: its answer is for all pages. A check that is wanted while
 * the list is read comes after it, once. */
static void ask(BOOL check)
{
    HMODULE held;
    HANDLE thread = NULL;

    AcquireSRWLockExclusive(&lock);
    if (asking) check_wanted = check_wanted || (check && !checking);
    else if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)asker, &held))
    {
        asking = TRUE;
        checking = check;
        InterlockedIncrement(&objects);
        if ((thread = CreateThread(NULL, 0, asker, NULL, 0, NULL))) CloseHandle(thread);
        else
        {
            asking = checking = FALSE;
            InterlockedDecrement(&objects);
            FreeLibrary(held);
        }
        tell_pages();
    }
    ReleaseSRWLockExclusive(&lock);
}

/* Whether the last answer is one to show to who comes from somewhere else. */
static BOOL is_new(void)
{
    BOOL good;

    AcquireSRWLockShared(&lock);
    good = last && !last->error && !wcscmp(last->status, L"ok") && GetTickCount64() - last->when < NEW_MS;
    ReleaseSRWLockShared(&lock);
    return good;
}

/* The list -------------------------------------------------------------------- */

static int px(const struct page *page, int n)
{
    return MulDiv(n, page->dpi, 96);
}

static HWND item(const struct page *page, int id)
{
    return GetDlgItem(page->window, id);
}

static void set_text(const struct page *page, int id, const WCHAR *text)
{
    SetWindowTextW(item(page, id), text);
    ShowWindow(item(page, id), *text ? SW_SHOWNA : SW_HIDE);
}

static int text_width(const struct page *page, HFONT font, const WCHAR *text)
{
    HDC dc = GetDC(page->window);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size = { 0 };

    GetTextExtentPoint32W(dc, text, lstrlenW(text), &size);
    SelectObject(dc, old);
    ReleaseDC(page->window, dc);
    return size.cx;
}

static int add_row(const struct page *page, const WCHAR *name, const WCHAR *version, const WCHAR *summary, BOOL heading)
{
    HWND list = item(page, ID_LIST);
    LVITEMW row = { .mask = LVIF_TEXT | LVIF_PARAM, .iItem = 0x7fffffff, .lParam = heading, .pszText = (WCHAR *)name };

    row.iItem = (int)SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&row);
    row.mask = LVIF_TEXT;
    row.iSubItem = 1;
    row.pszText = (WCHAR *)version;
    SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&row);
    row.iSubItem = 2;
    row.pszText = (WCHAR *)summary;
    SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&row);
    return row.iItem;
}

/* The columns as wide as the list, so that it never scrolls sideways: the name
 * and the version as wide as their texts, within limits, and the description the
 * rest. The list ends a text that is too long with "..."; show_tip has all of it. */
static void fit_columns(const struct page *page)
{
    static const int least[] = { 170, 116 }, most[] = { 40, 25 }; /* pixels at 96 DPI; percent of the list */
    HWND list = item(page, ID_LIST);
    RECT rect;
    int i, width, left;

    SendMessageW(list, LVM_SETCOLUMNWIDTH, 2, 0); /* no horizontal scroll bar while it is measured */
    GetClientRect(list, &rect);
    left = rect.right;
    for (i = 0; i < 2; i++)
    {
        SendMessageW(list, LVM_SETCOLUMNWIDTH, i, LVSCW_AUTOSIZE);
        width = max((int)SendMessageW(list, LVM_GETCOLUMNWIDTH, i, 0), px(page, least[i]));
        width = min(width, rect.right * most[i] / 100);
        SendMessageW(list, LVM_SETCOLUMNWIDTH, i, width);
        left -= width;
    }
    SendMessageW(list, LVM_SETCOLUMNWIDTH, 2, max(left, 0));
}

/* The list down to the margin, without a part of a row at its end. */
static void fit_list(const struct page *page)
{
    HWND list = item(page, ID_LIST);
    RECT all, rect, header, row = { .left = LVIR_BOUNDS };
    int width, height;

    GetClientRect(page->window, &all);
    width = max(0, all.right - 2 * px(page, MARGIN));
    height = max(0, all.bottom - px(page, MARGIN) - px(page, LIST_TOP));
    SetWindowPos(list, NULL, px(page, MARGIN), px(page, LIST_TOP), width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    fit_columns(page);
    if (!SendMessageW(list, LVM_GETITEMRECT, 0, (LPARAM)&row) || row.bottom <= row.top) return;
    GetClientRect(list, &rect);
    GetWindowRect((HWND)SendMessageW(list, LVM_GETHEADER, 0, 0), &header);
    height -= max(0, rect.bottom - (header.bottom - header.top)) % (row.bottom - row.top);
    SetWindowPos(list, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* The text under the mouse, in the tooltip, if its column is too narrow for it. */
static void show_tip(struct page *page, NMTTDISPINFOW *tip)
{
    HWND list = item(page, ID_LIST);
    LVITEMW row = { .iSubItem = page->hovered.iSubItem, .pszText = page->tip,
                     .cchTextMax = ARRAYSIZE(page->tip) };

    tip->lpszText = tip->szText;
    *tip->szText = 0;
    if (page->hovered.iItem < 0) return;
    SendMessageW(list, LVM_GETITEMTEXTW, page->hovered.iItem, (LPARAM)&row);
    /* The list leaves 6 pixels on both sides of a text. */
    if (text_width(page, page->font, page->tip) + 12 >
        (int)SendMessageW(list, LVM_GETCOLUMNWIDTH, page->hovered.iSubItem, 0)) tip->lpszText = page->tip;
}

/* The tooltip above the mouse if there is no room below: under the mouse it would
 * close at once. Whether it was moved. */
static BOOL move_tip(const struct page *page)
{
    MONITORINFO monitor = { .cbSize = sizeof(monitor) };
    RECT rect;
    POINT mouse;
    int height;

    GetCursorPos(&mouse);
    GetWindowRect(page->tooltip, &rect);
    GetMonitorInfoW(MonitorFromPoint(mouse, MONITOR_DEFAULTTONEAREST), &monitor);
    height = rect.bottom - rect.top;
    if (rect.top > mouse.y && rect.bottom <= monitor.rcWork.bottom) return FALSE;
    SetWindowPos(page->tooltip, HWND_TOPMOST,
                 max(monitor.rcWork.left, min(rect.left, monitor.rcWork.right - (rect.right - rect.left))),
                 max(monitor.rcWork.top, mouse.y - height - px(page, 8)), 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    return TRUE;
}

/* The list: another row or column under the mouse has another tooltip. */
static LRESULT CALLBACK list_procedure(HWND list, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data)
{
    struct page *page = (struct page *)data;
    LVHITTESTINFO hit = { .pt = { (short)LOWORD(lparam), (short)HIWORD(lparam) } };

    (void)id;
    if (message == WM_MOUSEMOVE)
    {
        SendMessageW(list, LVM_SUBITEMHITTEST, 0, (LPARAM)&hit);
        if (hit.iItem != page->hovered.iItem || hit.iSubItem != page->hovered.iSubItem)
            SendMessageW(page->tooltip, TTM_POP, 0, 0);
        page->hovered = hit;
    }
    else if (message == WM_MOUSEWHEEL || message == WM_VSCROLL) SendMessageW(page->tooltip, TTM_POP, 0, 0);
    return DefSubclassProc(list, message, wparam, lparam);
}

/* The two headings in the list: bold, on the color of a button. */
static LRESULT draw_row(const struct page *page, NMLVCUSTOMDRAW *draw)
{
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
    if (draw->nmcd.dwDrawStage != CDDS_ITEMPREPAINT || !draw->nmcd.lItemlParam) return CDRF_DODEFAULT;
    SelectObject(draw->nmcd.hdc, page->bold);
    draw->clrText = GetSysColor(COLOR_BTNTEXT);
    draw->clrTextBk = GetSysColor(COLOR_BTNFACE);
    return CDRF_NEWFONT;
}

static void fill_list(const struct page *page)
{
    const struct answer *answer = page->answer;
    HWND list = item(page, ID_LIST);
    LVITEMW chosen = { .stateMask = LVIS_FOCUSED | LVIS_SELECTED, .state = LVIS_FOCUSED | LVIS_SELECTED };
    int part, i, heading, start = 0;
    WCHAR head[128];

    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LVM_DELETEALLITEMS, 0, 0);
    for (part = answer->important ? 1 : 0; part >= 0; part--)
    {
        int there = part ? answer->important : answer->count - answer->important;

        if (answer->important) /* else one plain list */
        {
            wsprintfW(head, part ? T("重要な更新 (%d)", "Important updates (%d)")
                                 : T("オプションの更新 (%d)", "Optional updates (%d)"), there);
            heading = add_row(page, head, L"", L"", TRUE);
            if (part == (page->place == PLACE_IMPORTANT)) start = heading;
            if (!there) add_row(page, T("なし", "None"), L"", L"", FALSE);
        }
        for (i = 0; i < answer->count; i++)
            if (answer->updates[i].important == part)
                add_row(page, answer->updates[i].name, answer->updates[i].version,
                        *answer->updates[i].summary ? answer->updates[i].summary : T("(説明なし)", "(no description)"),
                        FALSE);
    }
    ShowWindow(list, SW_SHOWNA);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    fit_list(page); /* now that the list has its scroll bar */
    /* From the end back up, so that the heading that was asked for is the first row. */
    SendMessageW(list, LVM_ENSUREVISIBLE, SendMessageW(list, LVM_GETITEMCOUNT, 0, 0) - 1, FALSE);
    SendMessageW(list, LVM_ENSUREVISIBLE, start, FALSE);
    SendMessageW(list, LVM_SETITEMSTATE, answer->important ? start + 1 : 0, (LPARAM)&chosen);
}

/* The state ------------------------------------------------------------------- */

static void show_state(struct page *page, int picture, COLORREF bar, const WCHAR *head, const WCHAR *detail)
{
    page->panel = TRUE;
    page->picture = picture;
    page->bar = bar;
    set_text(page, ID_HEAD, head);
    set_text(page, ID_DETAIL, detail);
}

static void show_trouble(struct page *page, const WCHAR *head, const WCHAR *detail, const WCHAR *why)
{
    show_state(page, ICON_MAIN, RGB(192, 40, 30), head, detail);
    set_text(page, ID_WHY, why);
}

/* SECONDS since 1970 as "Today at 2:08 PM". */
static void write_time(ULONGLONG seconds, WCHAR *text)
{
    ULARGE_INTEGER time;
    FILETIME file;
    SYSTEMTIME utc, then, now;
    WCHAR day[64], hour[64];
    int ago;

    time.QuadPart = (seconds + 11644473600ULL) * 10000000;
    file.dwLowDateTime = time.LowPart;
    file.dwHighDateTime = time.HighPart;
    FileTimeToSystemTime(&file, &utc);
    SystemTimeToTzSpecificLocalTime(NULL, &utc, &then);
    GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &then, NULL, hour, ARRAYSIZE(hour));
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &then, NULL, day, ARRAYSIZE(day));
    GetLocalTime(&now);
    for (ago = 0; ago < 2; ago++)
    {
        if (now.wYear == then.wYear && now.wMonth == then.wMonth && now.wDay == then.wDay)
            lstrcpyW(day, ago ? T("昨日", "Yesterday") : T("今日", "Today"));
        SystemTimeToFileTime(&now, &file);
        time.LowPart = file.dwLowDateTime;
        time.HighPart = file.dwHighDateTime;
        time.QuadPart -= 864000000000ULL; /* a day */
        file.dwLowDateTime = time.LowPart;
        file.dwHighDateTime = time.HighPart;
        FileTimeToSystemTime(&file, &now);
    }
    wsprintfW(text, T("%s %s", "%s at %s"), day, hour);
}

/* The two rows under the box on page 1, once there is an answer. */
static void show_rows(const struct page *page)
{
    const struct answer *answer = page->answer;
    WCHAR text[256];

    if (page->place != PLACE_MAIN || !answer || answer->error) return;
    if (answer->checked) write_time(answer->checked, text);
    else lstrcpyW(text, T("不明", "Not known"));
    set_text(page, ID_CHECKED_LABEL, answer->test ? T("試験用の一覧の日時:", "Test list, saved:")
                                                  : T("最近の確認:", "Most recent check:"));
    set_text(page, ID_CHECKED, text);
    if (!*answer->system) return;
    _snwprintf(text, ARRAYSIZE(text), T("%ls", "For %ls"), answer->system);
    text[ARRAYSIZE(text) - 1] = 0;
    set_text(page, ID_FOR_LABEL, T("更新の対象:", "You receive updates:"));
    set_text(page, ID_FOR, text);
}

/* With no important update there is no word of important or optional ones: PackageKit
 * cannot always tell (session/linux-update.c, security_unknown). */
static void show_updates(struct page *page)
{
    int important = page->answer->important, optional = page->answer->count - important;
    WCHAR text[128];

    if (page->place != PLACE_MAIN)
    {
        if (important) wsprintfW(text, T("重要 %d 個、オプション %d 個", "%d important, %d optional"), important, optional);
        else wsprintfW(text, optional == 1 ? T("%d 個の更新", "%d update") : T("%d 個の更新", "%d updates"), optional);
        set_text(page, ID_DETAIL, text);
        fill_list(page);
        return;
    }
    wsprintfW(text, page->answer->count == 1 ? T("%d 個の更新があります", "%d update is available")
                                             : T("%d 個の更新があります", "%d updates are available"), page->answer->count);
    show_state(page, ICON_AVAILABLE, RGB(240, 176, 0), text, L"");
    if (important)
    {
        wsprintfW(text, important == 1 ? T("%d 個の重要な更新", "%d important update")
                                       : T("%d 個の重要な更新", "%d important updates"), important);
        set_text(page, ID_IMPORTANT, text);
    }
    if (!important) set_text(page, ID_OPTIONAL, T("利用できる更新を表示", "View available updates"));
    else if (optional)
    {
        wsprintfW(text, optional == 1 ? T("%d 個のオプションの更新", "%d optional update")
                                      : T("%d 個のオプションの更新", "%d optional updates"), optional);
        set_text(page, ID_OPTIONAL, text);
    }
}

/* The control after FROM for the keyboard, or before it; FROM 0: the first, or
 * the last. NULL: there is none. */
static HWND neighbor(const struct page *page, int from, BOOL back)
{
    int id = from ? from + (back ? -1 : 1) : back ? ID_LIST : ID_HOME;

    for (; id >= ID_HOME && id <= ID_LIST; id += back ? -1 : 1)
        if (item(page, id) && (GetWindowLongW(item(page, id), GWL_STYLE) & WS_VISIBLE)) return item(page, id);
    return NULL;
}

/* The keyboard to the page's first control, or to its last when it comes backwards. */
static void take_focus(const struct page *page)
{
    BOOL tab = GetKeyState(VK_TAB) < 0;
    HWND next = neighbor(page, 0, tab && GetKeyState(VK_SHIFT) < 0);

    if (tab) SendMessageW(page->window, WM_UPDATEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
    if (next) SetFocus(next);
}

static void lay_out(const struct page *page);

/* The page as the last answer and the question under way have it. */
static void show(struct page *page)
{
    static const int changing[] = { ID_IMPORTANT, ID_OPTIONAL, ID_LIST, ID_HEAD, ID_DETAIL, ID_CHECKED_LABEL, ID_CHECKED,
                                    ID_FOR_LABEL, ID_FOR, ID_WHY };
    const struct answer *answer;
    struct answer *old = page->answer;
    HWND focus = GetFocus();
    BOOL busy, mine = focus == page->window || IsChild(page->window, focus);
    WCHAR number[64];
    int i;

    if (page->place == PLACE_STEP) return;
    AcquireSRWLockShared(&lock);
    if ((page->answer = last)) InterlockedIncrement(&last->references);
    busy = asking;
    ReleaseSRWLockShared(&lock);
    release_answer(old);
    answer = page->answer;

    for (i = 0; i < (int)ARRAYSIZE(changing); i++) ShowWindow(item(page, changing[i]), SW_HIDE);
    page->panel = FALSE;
    show_rows(page);
    if (busy)
        show_state(page, ICON_MAIN, RGB(47, 102, 189), T("更新を確認しています…", "Checking for updates..."),
                   T("数分かかることがあります。", "This can take a few minutes."));
    else if (!answer || answer->error)
    {
        wsprintfW(number, T("エラー %lu", "Error %lu"), answer ? answer->error : ERROR_NOT_ENOUGH_MEMORY);
        show_trouble(page, T("更新を確認できませんでした", "Could not check for updates"),
                     T("Linux 側のプログラム (linux-update) が応答しませんでした。",
                       "The Linux program (linux-update) did not answer."), number);
    }
    else if (!wcscmp(answer->status, L"missing"))
        show_trouble(page, T("PackageKit が見つかりません", "PackageKit was not found"),
                     T("Linux Update には PackageKit が必要です。", "Linux Update needs PackageKit to find updates."),
                     T("お使いの Linux のパッケージ管理ツールで PackageKit をインストールしてから、もう一度確認してください。",
                       "Install PackageKit with your Linux system's package manager, then check again."));
    else if (wcscmp(answer->status, L"ok"))
        show_trouble(page, T("更新を確認できませんでした", "Could not check for updates"),
                     T("理由は下のとおりです。", "The reason is below."), answer->why);
    else if (answer->count) show_updates(page);
    else
        show_state(page, ICON_OK, RGB(43, 143, 47), T("お使いの Linux は最新です", "Your Linux system is up to date"),
                   T("利用できる更新はありません。", "There are no updates available."));
    lay_out(page);
    /* The control that had the keyboard may be hidden now, or the list be there again. */
    if (mine && (focus == page->window || !IsWindowVisible(focus)))
    {
        SetFocus(page->window); /* if there is no control for it */
        take_focus(page);
    }
    NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, page->window, OBJID_CLIENT, CHILDID_SELF);
}

/* The page -------------------------------------------------------------------- */

static void place(const struct page *page, int id, int left, int top, int right, int bottom)
{
    SetWindowPos(item(page, id), NULL, left, top, max(0, right - left), max(0, bottom - top),
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

/* A link, as wide as its text, but not beyond RIGHT. */
static void place_link(const struct page *page, int id, int left, int top, int right)
{
    WCHAR text[128];

    GetWindowTextW(item(page, id), text, ARRAYSIZE(text));
    place(page, id, left, px(page, top), min(right, left + text_width(page, page->font, text) + px(page, 6)),
          px(page, top + 20));
}

/* Where the page's own part begins: page 2 has nothing at the left. */
static int content_left(const struct page *page)
{
    return page->place == PLACE_MAIN ? px(page, NAVIGATION) : 0;
}

static void panel(const struct page *page, RECT *rect)
{
    GetClientRect(page->window, rect);
    rect->left = content_left(page) + px(page, MARGIN);
    rect->right -= px(page, MARGIN);
    rect->top = px(page, PANEL_TOP);
    rect->bottom = px(page, PANEL_TOP + PANEL_HEIGHT);
}

static void lay_out(const struct page *page)
{
    int text, value, i, top, links = PANEL_TOP + 46;
    WCHAR label[128];
    RECT rect, all;

    if (page->place == PLACE_STEP) return;
    GetClientRect(page->window, &all);
    panel(page, &rect);
    place(page, ID_TITLE, rect.left, px(page, 14), rect.right, px(page, 46));
    if (page->place == PLACE_MAIN)
    {
        place_link(page, ID_HOME, px(page, 17), 16, px(page, NAVIGATION - 8));
        place_link(page, ID_CHECK, px(page, 17), 50, px(page, NAVIGATION - 8));
    }
    text = rect.left + px(page, BAR + 16 + PICTURE + 16);
    place(page, ID_HEAD, text, rect.top + px(page, 14), rect.right - px(page, 8), rect.top + px(page, 42));
    if (page->panel) place(page, ID_DETAIL, text, rect.top + px(page, 48), rect.right - px(page, 8), rect.top + px(page, 88));
    else place(page, ID_DETAIL, rect.left, px(page, 50), rect.right, px(page, 70));
    if (page->place == PLACE_MAIN)
    {
        for (i = ID_IMPORTANT; i <= ID_OPTIONAL; i++)
        {
            if (!(GetWindowLongW(item(page, i), GWL_STYLE) & WS_VISIBLE)) continue;
            place_link(page, i, text - px(page, 3), links, rect.right - px(page, 8));
            links += LINE;
        }
        value = 0;
        for (i = ID_CHECKED_LABEL; i <= ID_FOR_LABEL; i += ID_FOR_LABEL - ID_CHECKED_LABEL)
        {
            GetWindowTextW(item(page, i), label, ARRAYSIZE(label));
            value = max(value, text_width(page, page->font, label));
        }
        value += rect.left + px(page, 24);
        for (i = ID_CHECKED_LABEL, top = ROWS_TOP; i <= ID_FOR_LABEL; i += ID_FOR_LABEL - ID_CHECKED_LABEL, top += LINE)
        {
            place(page, i, rect.left, px(page, top), value, px(page, top + LINE));
            place(page, i + 1, value, px(page, top), rect.right, px(page, top + LINE));
        }
    }
    else if (GetWindowLongW(item(page, ID_LIST), GWL_STYLE) & WS_VISIBLE) fit_list(page);
    place(page, ID_WHY, rect.left, px(page, page->place == PLACE_MAIN ? WHY_TOP : ROWS_TOP), rect.right,
          all.bottom - px(page, MARGIN));
    InvalidateRect(page->window, NULL, TRUE);
}

/* The left side of page 1, in DC, whose origin is at LEFT, TOP of the page. */
static void paint_navigation(const struct page *page, HDC dc, int left, int top)
{
    RECT rect;

    GetClientRect(page->window, &rect);
    rect.right = px(page, NAVIGATION);
    OffsetRect(&rect, -left, -top);
    if (!page->theme || FAILED(DrawThemeBackground(page->theme, dc, CPANEL_NAVIGATIONPANE, 0, &rect, NULL)))
        FillRect(dc, &rect, GetSysColorBrush(COLOR_BTNFACE));
}

static void paint(const struct page *page, HDC dc)
{
    HBRUSH bar;
    RECT rect;

    if (page->place == PLACE_STEP) return;
    if (page->place == PLACE_MAIN) paint_navigation(page, dc, 0, 0);
    if (!page->panel) return;
    panel(page, &rect);
    FrameRect(dc, &rect, GetSysColorBrush(COLOR_BTNSHADOW));
    DrawIconEx(dc, rect.left + px(page, BAR + 16), (rect.top + rect.bottom - px(page, PICTURE)) / 2,
               page->pictures[page->picture], px(page, PICTURE), px(page, PICTURE), 0, NULL, DI_NORMAL);
    rect.right = rect.left + px(page, BAR);
    bar = CreateSolidBrush(page->bar);
    FillRect(dc, &rect, bar);
    DeleteObject(bar);
}

static COLORREF color(const struct page *page, int part, int state, int otherwise)
{
    COLORREF found;

    if (page->theme && SUCCEEDED(GetThemeColor(page->theme, part, state, TMT_TEXTCOLOR, &found))) return found;
    return GetSysColor(otherwise);
}

/* A link: a button for the keyboard and for screen readers, drawn as a text. */
static void draw_link(const struct page *page, const DRAWITEMSTRUCT *draw)
{
    BOOL left = draw->CtlID == ID_HOME || draw->CtlID == ID_CHECK, hot = draw->hwndItem == page->hot;
    HFONT font = page->font, line = NULL;
    RECT rect = draw->rcItem;
    LOGFONTW face;
    POINT origin = { 0, 0 };
    WCHAR text[128];
    HGDIOBJ old;

    MapWindowPoints(draw->hwndItem, page->window, &origin, 1);
    if (left) paint_navigation(page, draw->hDC, origin.x, origin.y);
    else FillRect(draw->hDC, &rect, GetSysColorBrush(COLOR_WINDOW));
    if (hot && GetObjectW(font, sizeof(face), &face))
    {
        face.lfUnderline = TRUE;
        if ((line = CreateFontIndirectW(&face))) font = line;
    }
    GetWindowTextW(draw->hwndItem, text, ARRAYSIZE(text));
    old = SelectObject(draw->hDC, font);
    SetBkMode(draw->hDC, TRANSPARENT);
    SetTextColor(draw->hDC, left ? color(page, CPANEL_TASKLINK, hot ? CPTL_HOT : CPTL_NORMAL, COLOR_HOTLIGHT)
                                 : color(page, CPANEL_CONTENTLINK, hot ? CPCL_HOT : CPCL_NORMAL, COLOR_HOTLIGHT));
    rect.left += px(page, 3);
    DrawTextW(draw->hDC, text, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(draw->hDC, old);
    if (line) DeleteObject(line);
    SetTextColor(draw->hDC, GetSysColor(COLOR_WINDOWTEXT));
    if ((draw->itemState & ODS_FOCUS) && !(SendMessageW(page->window, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
        DrawFocusRect(draw->hDC, &draw->rcItem);
}

static void set_hot(struct page *page, HWND link)
{
    if (page->hot == link) return;
    if (page->hot) InvalidateRect(page->hot, NULL, FALSE);
    if (link) InvalidateRect(link, NULL, FALSE);
    page->hot = link;
}

static LRESULT CALLBACK link_procedure(HWND link, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data)
{
    struct page *page = (struct page *)data;
    TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, link, 0 };

    (void)id;
    if (message == WM_MOUSEMOVE && page->hot != link)
    {
        set_hot(page, link);
        TrackMouseEvent(&track);
    }
    else if (message == WM_MOUSELEAVE) set_hot(page, NULL);
    else if (message == WM_SETCURSOR)
    {
        SetCursor(LoadCursorW(NULL, (const WCHAR *)IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(link, message, wparam, lparam);
}

static HWND control(const struct page *page, const WCHAR *class, const WCHAR *text, DWORD style, HFONT font, int id)
{
    HWND made = CreateWindowExW(!wcscmp(class, WC_LISTVIEWW) ? WS_EX_CLIENTEDGE : 0, class, text, WS_CHILD | style, 0, 0,
                                0, 0, page->window, (HMENU)(INT_PTR)id, module, NULL);

    SendMessageW(made, WM_SETFONT, (WPARAM)font, FALSE);
    return made;
}

static void make_link(struct page *page, const WCHAR *text, DWORD style, int id)
{
    HWND made = control(page, L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW | style, page->font, id);

    SetWindowSubclass(made, link_procedure, 0, (DWORD_PTR)page);
}

static void make_list(struct page *page)
{
    static const WCHAR *const names[][2] = {
        { L"名前", L"Name" }, { L"新しいバージョン", L"New version" }, { L"説明", L"Description" } };
    HWND list = control(page, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                        LVS_NOSORTHEADER, page->font, ID_LIST);
    TTTOOLINFOW tool = { .cbSize = sizeof(tool), .uFlags = TTF_IDISHWND | TTF_SUBCLASS, .hwnd = page->window,
                         .uId = (UINT_PTR)list, .lpszText = LPSTR_TEXTCALLBACKW };
    LVCOLUMNW column = { .mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM };
    int i;

    SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
    for (i = 0; i < 3; i++)
    {
        column.pszText = (WCHAR *)names[i][!page_japanese()];
        column.cx = px(page, 100);
        column.iSubItem = i;
        SendMessageW(list, LVM_INSERTCOLUMNW, i, (LPARAM)&column);
    }
    page->hovered.iItem = -1;
    page->tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0,
                                    0, page->window, NULL, module, NULL);
    SendMessageW(page->tooltip, WM_SETFONT, (WPARAM)page->font, FALSE);
    SendMessageW(page->tooltip, TTM_ADDTOOLW, 0, (LPARAM)&tool);
    SendMessageW(page->tooltip, TTM_SETMAXTIPWIDTH, 0, px(page, 420));
    SendMessageW(page->tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000);
    SetWindowSubclass(list, list_procedure, 0, (DWORD_PTR)page); /* after the tooltip's, to be called before it */
}

static void make_controls(struct page *page)
{
    static const int texts[] = { ID_DETAIL, ID_CHECKED_LABEL, ID_CHECKED, ID_FOR_LABEL, ID_FOR, ID_WHY };
    int i;

    if (page->place == PLACE_MAIN)
    {
        make_link(page, T("コントロール パネル ホーム", "Control Panel Home"), WS_VISIBLE, ID_HOME);
        make_link(page, T("更新の確認", "Check for updates"), WS_VISIBLE, ID_CHECK);
        make_link(page, L"", 0, ID_IMPORTANT);
        make_link(page, L"", 0, ID_OPTIONAL);
    }
    else make_list(page);
    control(page, L"STATIC", page->place == PLACE_MAIN ? L"Linux Update" : T("利用できる更新", "Available updates"),
            WS_VISIBLE | SS_NOPREFIX, page->large, ID_TITLE);
    control(page, L"STATIC", L"", SS_NOPREFIX, page->large, ID_HEAD);
    for (i = 0; i < (int)ARRAYSIZE(texts); i++) control(page, L"STATIC", L"", SS_NOPREFIX, page->font, texts[i]);
}

static void make_fonts(struct page *page)
{
    NONCLIENTMETRICSW metrics = { .cbSize = sizeof(metrics) };
    HDC dc = GetDC(page->window);
    LOGFONTW face;
    int i;

    page->dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(page->window, dc);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    face = metrics.lfMessageFont;
    /* The layout is for a font of 12 pixels at 96 DPI: a larger one makes all of it larger. */
    page->dpi = max(page->dpi, MulDiv(abs((int)face.lfHeight), 96, 12));
    page->font = CreateFontIndirectW(&face);
    face.lfWeight = FW_BOLD;
    page->bold = CreateFontIndirectW(&face);
    face.lfHeight = MulDiv(face.lfHeight, 3, 2);
    face.lfWeight = FW_NORMAL;
    page->large = CreateFontIndirectW(&face);
    for (i = ICON_MAIN; i <= ICON_AVAILABLE; i++)
        page->pictures[i] = LoadImageW(module, MAKEINTRESOURCEW(i), IMAGE_ICON, px(page, PICTURE), px(page, PICTURE), 0);
}

static void destroy(struct page *page)
{
    struct page **link;
    int i;

    AcquireSRWLockExclusive(&lock);
    for (link = &pages; *link; link = &(*link)->next)
        if (*link == page)
        {
            *link = page->next;
            break;
        }
    ReleaseSRWLockExclusive(&lock);
    if (page->tooltip) DestroyWindow(page->tooltip); /* a window of its own, not a child */
    if (page->theme) CloseThemeData(page->theme);
    for (i = ICON_MAIN; i <= ICON_AVAILABLE; i++)
        if (page->pictures[i]) DestroyIcon(page->pictures[i]);
    DeleteObject(page->font);
    DeleteObject(page->bold);
    DeleteObject(page->large);
    release_answer(page->answer);
    free(page);
}

/* The Control Panel that the page is in: the first part of where it is. */
static LPITEMIDLIST control_panel(const struct page *page)
{
    LPITEMIDLIST found = NULL;

    if (page->folder && page->folder->mkid.cb && ILGetNext(page->folder)->mkid.cb) return ILCloneFirst(page->folder);
    SHGetKnownFolderIDList(&FOLDERID_ControlPanelFolder, 0, NULL, &found); /* opened by its own name */
    return found;
}

/* What the link ID does. The page may go in BrowseObject. */
static void go(const struct page *page, int id)
{
    IShellBrowser *browser = page->browser;
    LPITEMIDLIST home;

    if (id == ID_CHECK) ask(TRUE);
    else if (id == ID_HOME)
    {
        if (!(home = control_panel(page))) return;
        IShellBrowser_AddRef(browser);
        IShellBrowser_BrowseObject(browser, home, SBSP_SAMEBROWSER | SBSP_ABSOLUTE);
        IShellBrowser_Release(browser);
        CoTaskMemFree(home);
    }
    else if (id == ID_IMPORTANT || id == ID_OPTIONAL)
    {
        IShellBrowser_AddRef(browser);
        IShellBrowser_BrowseObject(browser, item_for(id == ID_IMPORTANT ? PLACE_IMPORTANT : PLACE_OPTIONAL),
                                   SBSP_SAMEBROWSER | SBSP_RELATIVE);
        IShellBrowser_Release(browser);
    }
}

static LRESULT notify(struct page *page, NMHDR *header)
{
    if (header->code == TTN_GETDISPINFOW) show_tip(page, (NMTTDISPINFOW *)header);
    else if (header->code == TTN_SHOW) return move_tip(page);
    else if (header->idFrom == ID_LIST && header->code == (UINT)NM_CUSTOMDRAW)
        return draw_row(page, (NMLVCUSTOMDRAW *)header);
    return 0;
}

static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    struct page *page = (struct page *)GetWindowLongPtrW(window, GWLP_USERDATA);
    PAINTSTRUCT paint_struct;

    if (message == WM_NCCREATE)
    {
        if (!(page = malloc(sizeof(*page)))) return FALSE;
        *page = *(const struct page *)((CREATESTRUCTW *)lparam)->lpCreateParams;
        page->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)page);
    }
    if (!page) return DefWindowProcW(window, message, wparam, lparam);
    switch (message)
    {
    case WM_CREATE:
        if (page->place == PLACE_STEP) return 0;
        make_fonts(page);
        page->theme = OpenThemeData(window, L"CONTROLPANEL");
        make_controls(page);
        /* No focus rectangle until Tab is used. */
        SendMessageW(window, WM_UPDATEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
        return 0;
    case WM_SIZE:
        lay_out(page);
        return 0;
    case WM_PAINT:
        paint(page, BeginPaint(window, &paint_struct));
        EndPaint(window, &paint_struct);
        return 0;
    case WM_THEMECHANGED:
        if (page->theme) CloseThemeData(page->theme);
        page->theme = OpenThemeData(window, L"CONTROLPANEL");
        InvalidateRect(window, NULL, TRUE);
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkColor((HDC)wparam, GetSysColor(COLOR_WINDOW));
        SetTextColor((HDC)wparam, GetDlgCtrlID((HWND)lparam) == ID_TITLE ? color(page, CPANEL_TITLE, 0, COLOR_HOTLIGHT)
                                                                          : GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DRAWITEM:
        draw_link(page, (DRAWITEMSTRUCT *)lparam);
        return TRUE;
    case WM_NOTIFY:
        return notify(page, (NMHDR *)lparam);
    case WM_SETFOCUS:
        take_focus(page);
        return 0;
    case WM_COMMAND: /* posted: the button may not go while it tells of the click */
        if (HIWORD(wparam) == BN_CLICKED) PostMessageW(window, WM_GO, LOWORD(wparam), 0);
        return 0;
    case WM_GO:
        go(page, (int)wparam);
        return 0;
    case WM_CHANGED:
        show(page);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        destroy(page);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

/* At the first page, not in DllMain, where a call that waits stops the whole
 * Explorer. The DLL then stays, for the class has its procedure. */
static BOOL page_register(void)
{
    WNDCLASSEXW class = { .cbSize = sizeof(class), .lpfnWndProc = procedure, .hInstance = module,
                          .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1), .lpszClassName = class_name };

    HMODULE self;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            (const WCHAR *)procedure, &self)) return FALSE;
    class.hCursor = LoadCursorW(NULL, (const WCHAR *)IDC_ARROW);
    return RegisterClassExW(&class) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

HWND page_create(HWND parent, const RECT *rect, enum place place, IShellBrowser *browser, LPCITEMIDLIST its_folder,
                 BOOL fresh)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES };
    const struct page wanted = { .place = place, .browser = browser, .folder = its_folder };
    struct page *page;
    HWND window;

    if (!page_register()) return NULL;
    InitCommonControlsEx(&controls);
    window = CreateWindowExW(WS_EX_CONTROLPARENT, class_name, L"Linux Update",
                             WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_TABSTOP, rect->left, rect->top,
                             rect->right - rect->left, rect->bottom - rect->top, parent, NULL, module, (void *)&wanted);
    if (!window) return NULL;
    page = (struct page *)GetWindowLongPtrW(window, GWLP_USERDATA);
    AcquireSRWLockExclusive(&lock);
    page->next = pages;
    pages = page;
    fresh = fresh || !last;
    ReleaseSRWLockExclusive(&lock);
    if (fresh && place != PLACE_STEP && !is_new()) ask(FALSE);
    show(page);
    return window;
}

void page_refresh(HWND window)
{
    (void)window;
    ask(FALSE);
}

BOOL page_key(HWND window, const MSG *message)
{
    struct page *page = (struct page *)GetWindowLongPtrW(window, GWLP_USERDATA);
    HWND focus = GetFocus(), next;
    int id;

    if (!page || message->message != WM_KEYDOWN || !IsChild(window, focus)) return FALSE;
    id = GetDlgCtrlID(focus);
    if (message->wParam == VK_RETURN && id >= ID_HOME && id <= ID_OPTIONAL)
    {
        PostMessageW(window, WM_GO, id, 0);
        return TRUE;
    }
    if (message->wParam != VK_TAB || GetKeyState(VK_CONTROL) < 0) return FALSE;
    if (!(next = neighbor(page, id, GetKeyState(VK_SHIFT) < 0))) return FALSE; /* on to Explorer's own */
    SendMessageW(window, WM_UPDATEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEFOCUS), 0);
    SetFocus(next);
    return TRUE;
}
