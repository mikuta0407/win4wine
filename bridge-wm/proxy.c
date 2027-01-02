/* Win32 identities and genuine nonclient frames for native X11 clients.
 * Uses public Win32 APIs only; X11 clients remain root children, paired below
 * their frame by the WM. No Microsoft image/code is copied into this helper.
 * Why it talks to the WM through files: docs/ipc-design.md. */
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#include "hung.h"
#include "picture.h"

#define MAX_CLIENTS 2048
#define MAX_SNAPPED 256
static struct { HWND kept; HWND hwnd[MAX_SNAPPED]; unsigned count; } shaken; /* Win+Home/Aero Shake */
static DWORD shake_suppress_until; /* suppress caption animation during bulk shake */
struct client { unsigned long xid; HWND hwnd; int seen; int hidden; int active; int moving; int decorated; int x, y, width, height;
    DWORD asked_activate; /* GetTickCount when "activate" was last sent for it (0: never) */
    DWORD frame_activated; /* GetTickCount when Win32 last activated the frame (0: never) */
    BOOL activated_iconic; /* Win32 activated the frame while it was minimized */
    DWORD asked_iconic; /* GetTickCount when snapshot() last sent "minimize" or "show" for it (0: answered) */
    DWORD deactivated; /* GetTickCount when the client last lost the X focus (0: never) */
    UINT animate_command; /* SC_* to animate on the next snapshot/frame_geometry transition */
    RECT workarea;
    HICON icon, small_icon; int icon_checked, icon_present; FILETIME icon_time; DWORD icon_size;
    ATOM app_id;
    ATOM relaunch[3]; /* RelaunchCommand, RelaunchIconResource, RelaunchDisplayNameResource */
};
static struct client clients[MAX_CLIENTS];
/* WM_TIMER of a frame whose caption is painted again after an activation change. */
#define CAPTION_REPAINT_TIMER 0x574e
/* WM_TIMER of a frame whose activation is reported to the WM (WM_ACTIVATE). */
#define ACTIVATE_TIMER 0x574f
static HWND previous[MAX_CLIENTS];
static unsigned previous_count;
static WCHAR previous_titles[MAX_CLIENTS][512];
static WCHAR current_titles[MAX_CLIENTS][512];
static HWND current[MAX_CLIENTS];
static unsigned current_count;
static HWND last_foreground;
static WCHAR directory[MAX_PATH];
static UINT shell_message;
static HICON default_icon;
static int syncing;
static LONG sequence; /* also counted up by hung.c's thread */
static BOOL dirty = TRUE;
static void notice_balloon(UINT owner_id, UINT event);
static void notice_tray_removed(unsigned id);
static void notice_remove_icon(void);
static void notice_show_next(void);
static void notice_cancel_pending_click(UINT owner_id);
static int notice_consume_pending_click(UINT owner_id);
/* Only geometry.tsv changed, or a frame moved: frame_geometry alone. A whole
 * pass (windows.tsv, icons, every top-level window for the shell, the tray)
 * cost about 9 ms on an Atom N550, and a Linux window that moved itself
 * brought three or four of them in each step: 53% of a core in the proxy
 * and 44% in wineserver at 60 Hz. */
static BOOL geometry_dirty;
/* Only the titles of these tasks changed: a program that shows its progress
 * or the time in its title brought a whole pass with each change. */
static HWND renamed[16];
static unsigned renamed_count;
/* A file other than geometry.tsv changed: switch.tsv, shellkeys.tsv and
 * snapping.tsv are read again (each read is wineserver requests). */
static BOOL files_changed = TRUE;
static char frames_text[MAX_CLIENTS * 96];
static BOOL frames_written;

/* Commands for the WM end in .cmd, those for the tray host in .tray. */
static void write_file_command(const char *data, const WCHAR *suffix)
{
    WCHAR temp[MAX_PATH + 64], target[MAX_PATH + 64];
    fprintf(stderr, "bridge command: %s", data);
    DWORD written;
    HANDLE file;
    LONG number = InterlockedIncrement(&sequence);
    swprintf(temp, MAX_PATH + 64, L"%ls\\%lu-%lu.tmp", directory, GetCurrentProcessId(), number);
    swprintf(target, MAX_PATH + 64, L"%ls\\%lu-%lu.%ls", directory, GetCurrentProcessId(), number, suffix);
    file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    WriteFile(file, data, (DWORD)strlen(data), &written, NULL);
    CloseHandle(file);
    if (!MoveFileExW(temp, target, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(temp);
}

static void write_command(const char *data)
{
    write_file_command(data, L"cmd");
}

void command(const char *op, unsigned long xid)
{
    char data[80];
    unsigned i;
    if (!strcmp(op, "activate"))
        for (i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].xid == xid) clients[i].asked_activate = GetTickCount() | 1;
    snprintf(data, sizeof(data), "%s %lx\n", op, xid);
    write_command(data);
}

void kill_command(unsigned long xid, unsigned long pid)
{
    char data[80];
    snprintf(data, sizeof(data), "kill %lx %lu\n", xid, pid);
    write_command(data);
}

/* Whether Wine is taking a message from the queue. Its X11 driver then turns
 * a WM_STATE that the WM gave a frame into SC_MINIMIZE or SC_RESTORE for it:
 * the WM's own doing, not a request to it. Sent back as one, a late report
 * undid what the user had done since, and the two could go on for ever. */
static BOOL taking_message;

static BOOL next_message(MSG *msg)
{
    BOOL ret;
    taking_message = TRUE;
    ret = PeekMessageW(msg, NULL, 0, 0, PM_REMOVE);
    taking_message = FALSE;
    return ret;
}

/* The X11 WM moves a native client with its frame itself (wm.c's
 * follow_frame); labwc does not. */
static BOOL wm_follows_frames;

static struct client *find_client(unsigned long xid)
{
    unsigned i;
    for (i = 0; i < MAX_CLIENTS; ++i) if (clients[i].xid == xid) return &clients[i];
    return NULL;
}

static void utf8_to_wchar(const char *src, WCHAR *dst, int dst_len)
{
    WCHAR *tmp;
    int n, len;
    if (dst_len <= 0) return;
    src = src ? src : "";
    n = MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, dst_len);
    if (n > 0) return;
    len = (int)strlen(src) + 1;
    tmp = (WCHAR *)malloc(len * sizeof(WCHAR));
    if (!tmp) { dst[0] = 0; return; }
    n = MultiByteToWideChar(CP_UTF8, 0, src, -1, tmp, len);
    if (n <= 0) { free(tmp); dst[0] = 0; return; }
    if (n > dst_len) n = dst_len;
    memcpy(dst, tmp, (n - 1) * sizeof(WCHAR));
    dst[n - 1] = 0;
    if (n > 1 && dst[n - 2] >= 0xD800 && dst[n - 2] <= 0xDBFF) dst[n - 2] = 0;
    free(tmp);
}

static void geometry_command(HWND hwnd, unsigned long xid)
{
    RECT r;
    POINT pt = {0, 0};
    char data[160];
    GetClientRect(hwnd, &r);
    ClientToScreen(hwnd, &pt);
    snprintf(data, sizeof(data), "geometry %lx %ld %ld %ld %ld\n", xid,
             pt.x, pt.y, r.right, r.bottom);
    write_command(data);
}

/* Whether frame C's client area is where geometry.tsv last put its client. */
static BOOL frame_at_client(const struct client *c)
{
    RECT r;
    POINT pt = {0, 0};
    if (!c || !c->width || !c->height) return FALSE;
    GetClientRect(c->hwnd, &r);
    ClientToScreen(c->hwnd, &pt);
    return pt.x == c->x && pt.y == c->y && r.right == c->width && r.bottom == c->height;
}

/* Whether Wine's move loop drags this window now (Wine patch win32u-external-window-snap: "Win4WineSizeMove"
 * without SIZE_MOVE_ENDED; see window snapping below). */
static BOOL snap_moving(HWND hwnd)
{
    UINT_PTR state = (UINT_PTR)GetPropW(hwnd, L"Win4WineSizeMove");
    return state && !(state & 0x1000);
}

/* Keep diagnostic readback usable with unpatched Wine10 too. This read-only
 * scalar query performs public icon/readback APIs in their owning process. */
static LRESULT icon_readback(HWND hwnd, WPARAM field)
{
    HICON icon = (HICON)SendMessageW(hwnd, WM_GETICON, ICON_SMALL, 0);
    ICONINFO info;
    BITMAP bitmap;
    HDC dc;
    HBITMAP image, previous;
    RECT rect;
    DWORD hash = 2166136261u, first = 0, center = 0, last = 0;
    int x, y;
    if (field == 0) return (LRESULT)icon;
    if (field > 5) return 0;
    if (!icon || !GetIconInfo(icon, &info)) return 0;
    if (!GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bitmap), &bitmap))
    {
        if (info.hbmColor) DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        return 0;
    }
    rect.left = rect.top = 0;
    rect.right = bitmap.bmWidth;
    rect.bottom = bitmap.bmHeight / (info.hbmColor ? 1 : 2);
    if (rect.right <= 0 || rect.right > 256 || rect.bottom <= 0 || rect.bottom > 256)
    {
        if (info.hbmColor) DeleteObject(info.hbmColor);
        DeleteObject(info.hbmMask);
        return 0;
    }
    dc = CreateCompatibleDC(NULL);
    {
        HDC screen = GetDC(NULL);
        image = CreateCompatibleBitmap(screen, rect.right, rect.bottom);
        ReleaseDC(NULL, screen);
    }
    previous = SelectObject(dc, image);
    FillRect(dc, &rect, GetStockObject(WHITE_BRUSH));
    DrawIconEx(dc, 0, 0, icon, rect.right, rect.bottom, 0, NULL, DI_NORMAL);
    for (y = 0; y < rect.bottom; ++y) for (x = 0; x < rect.right; ++x)
    {
        COLORREF color = GetPixel(dc, x, y);
        DWORD rgb = GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color);
        hash = (hash ^ rgb) * 16777619u;
        if (!x && !y) first = rgb;
        if (x == rect.right / 2 && y == rect.bottom / 2) center = rgb;
        last = rgb;
    }
    SelectObject(dc, previous); DeleteObject(image); DeleteDC(dc);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    if (field == 1) return MAKELONG(rect.right, rect.bottom);
    if (field == 2) return hash;
    if (field == 3) return first;
    if (field == 4) return center;
    if (field == 5) return last;
    return 0;
}

static void make_foreground(HWND hwnd);

/* XP's caption animation (DrawAnimatedRects, IDANI_CAPTION): the proxy's
 * Win32 frames stand for Linux windows, so it plays the same animation. */
static BOOL xp_caption_animation_shell(void)
{
    WCHAR value[16];
    DWORD len = GetEnvironmentVariableW(L"WIN4WINE_SHELL", value, ARRAYSIZE(value));
    if (!len) return TRUE; /* no WIN4WINE_SHELL = XP shell */
    if (len >= ARRAYSIZE(value)) return FALSE;
    return !lstrcmpiW(value, L"win2k");
}

static RECT caption_animation_rect(const RECT *window)
{
    RECT rect = *window;
    rect.bottom = rect.top + GetSystemMetrics(SM_CYCAPTION) + GetSystemMetrics(SM_CYFRAME);
    return rect;
}

static BOOL caption_animation_taskbar_rect(RECT *task)
{
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HWND band;
    if (!tray) return FALSE;
    band = FindWindowExW(tray, NULL, L"ReBarWindow32", NULL);
    band = FindWindowExW(band, NULL, L"MSTaskSwWClass", NULL);
    if (!band || !GetWindowRect(band, task)) return FALSE;
    if (task->right > task->left + 160) task->right = task->left + 160;
    InflateRect(task, 0, -2);
    return TRUE;
}

static BOOL min_max_animation_rects(HWND hwnd, UINT command, RECT *from, RECT *to)
{
    WINDOWPLACEMENT placement = {.length = sizeof(placement)};
    RECT window, task, work;
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    if (!xp_caption_animation_shell()) return FALSE;
    if ((style & WS_CHILD) || (style & WS_CAPTION) != WS_CAPTION) return FALSE;
    if (!(style & WS_VISIBLE) || !GetWindowRect(hwnd, &window) || !GetWindowPlacement(hwnd, &placement)) return FALSE;
    if (!caption_animation_taskbar_rect(&task)) return FALSE;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) return FALSE;
    InflateRect(&work, GetSystemMetrics(SM_CXFRAME), GetSystemMetrics(SM_CYFRAME));
    OffsetRect(&placement.rcNormalPosition, work.left + GetSystemMetrics(SM_CXFRAME),
                work.top + GetSystemMetrics(SM_CYFRAME));

    switch (command)
    {
    case SC_MINIMIZE:
        if (style & WS_MINIMIZE) return FALSE;
        *from = caption_animation_rect(&window);
        *to = task;
        return TRUE;
    case SC_MAXIMIZE:
        if (style & WS_MAXIMIZE) return FALSE;
        *from = (style & WS_MINIMIZE) ? task : caption_animation_rect(&window);
        *to = caption_animation_rect(&work);
        return TRUE;
    case SC_RESTORE:
        if (style & WS_MINIMIZE)
        {
            *from = task;
            *to = caption_animation_rect((placement.flags & WPF_RESTORETOMAXIMIZED) ? &work : &placement.rcNormalPosition);
            return TRUE;
        }
        if (!(style & WS_MAXIMIZE)) return FALSE;
        *from = caption_animation_rect(&window);
        *to = caption_animation_rect(&placement.rcNormalPosition);
        return TRUE;
    }
    return FALSE;
}

static void animate_frame_rects(HWND hwnd, const RECT *from, const RECT *to)
{
    static DWORD last_animation;
    DWORD now = GetTickCount();
    /* Do not queue animations: they block the single-threaded proxy. */
    if (last_animation && now - last_animation < 200) return;
    last_animation = now;
    DrawAnimatedRects(hwnd, IDANI_CAPTION, from, to);
    last_animation = GetTickCount();
}

static void animate_frame_command(HWND hwnd, UINT command)
{
    RECT from, to;
    if (min_max_animation_rects(hwnd, command, &from, &to))
        animate_frame_rects(hwnd, &from, &to);
}
static LRESULT CALLBACK proxy_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    unsigned long xid = (unsigned long)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_APP + 0x574 && lp == 0x57344931) return icon_readback(hwnd, wp);
    if (msg == WM_NCCREATE)
    {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
    }
    if (msg == WM_NCCALCSIZE && xid)
    {
        struct client *c = find_client(xid);
        if (c && !c->decorated) return 0; /* the client area is the whole frame */
    }
    if (msg == WM_GETMINMAXINFO && xid)
    {
        unsigned i;
        for (i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].xid == xid && clients[i].workarea.right > clients[i].workarea.left)
            {
                MINMAXINFO *limits = (MINMAXINFO *)lp;
                MONITORINFO monitor = {.cbSize = sizeof(monitor)};
                RECT area = clients[i].workarea, borders = {0, 0, 0, 0};
                LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
                /* The borders come from the style, not GetWindowInfo: a
                 * minimized frame restored to maximized asks while it still
                 * has its minimized rectangles, whose empty client area gave
                 * borders of 0 and 31 (the caption ended up off screen). A
                 * frame without decorations has none. */
                if ((clients[i].decorated &&
                     !AdjustWindowRectEx(&borders, GetWindowLongW(hwnd, GWL_STYLE) & ~(WS_MINIMIZE | WS_MAXIMIZE),
                                         FALSE, GetWindowLongW(hwnd, GWL_EXSTYLE))) ||
                    !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &monitor)) return result;
                limits->ptMaxPosition.x = area.left - monitor.rcMonitor.left + borders.left;
                limits->ptMaxPosition.y = area.top - monitor.rcMonitor.top - borders.bottom;
                limits->ptMaxSize.x = area.right - area.left - 2 * borders.left;
                limits->ptMaxSize.y = area.bottom - area.top + 2 * borders.bottom;
                limits->ptMaxTrackSize.x = max(limits->ptMaxTrackSize.x, limits->ptMaxSize.x);
                limits->ptMaxTrackSize.y = max(limits->ptMaxTrackSize.y, limits->ptMaxSize.y);
                return result;
            }
    }
    /* While its client has the X focus the frame stays active: a Win32
     * activation of another process that arrives after the WM's report (a
     * window the user had activated just before) deactivates this frame. */
    if (msg == WM_NCACTIVATE && !wp && xid)
    {
        unsigned i;
        for (i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].xid == xid && clients[i].active) return DefWindowProcW(hwnd, msg, TRUE, lp);
    }
    if (msg == WM_TIMER && wp == CAPTION_REPAINT_TIMER)
    {
        KillTimer(hwnd, CAPTION_REPAINT_TIMER);
        RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
        return 0;
    }
    /* Border metrics written to frames.tsv follow theme and settings changes. */
    if (msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE || msg == WM_DISPLAYCHANGE) dirty = TRUE;
    if (!syncing && xid)
    {
        if (msg == WM_WINDOWPOSCHANGED) geometry_dirty = TRUE;
        if (msg == WM_CLOSE) { command("close", xid); return 0; }
        if (msg == WM_SYSCOMMAND)
        {
            /* From the driver (taking_message): snapshot() follows the client instead */
            if (taking_message && InSendMessageEx(NULL) == ISMEX_NOSEND &&
                ((wp & 0xfff0) == SC_MINIMIZE || ((wp & 0xfff0) == SC_RESTORE && IsIconic(hwnd))))
            { dirty = TRUE; return 0; }
            if ((wp & 0xfff0) == SC_MINIMIZE)
            {
                struct client *sc = find_client(xid);
                /* Aero Shake minimizes many windows at once: animating each would block. */
                if (sc && !(shake_suppress_until && GetTickCount() < shake_suppress_until && shaken.kept && hwnd != shaken.kept)) sc->animate_command = SC_MINIMIZE;
                command("minimize", xid);
                return 0;
            }
            if ((wp & 0xfff0) == SC_MAXIMIZE)
            {
                struct client *sc = find_client(xid);
                if (sc) sc->animate_command = GetPropW(hwnd, L"Win4WineMaximized") ? SC_RESTORE : SC_MAXIMIZE;
                command(GetPropW(hwnd, L"Win4WineMaximized") ? "restore" : "maximize", xid);
                return 0;
            }
            if ((wp & 0xfff0) == SC_RESTORE && snap_moving(hwnd))
            {
                /* Window snapping: Wine's move loop restores a maximized
                 * window dragged by its caption, and moves it on at once. */
                command("restore", xid);
                RemovePropW(hwnd, L"Win4WineMaximized");
                return DefWindowProcW(hwnd, msg, wp, lp);
            }
            if ((wp & 0xfff0) == SC_RESTORE)
            {
                struct client *sc = find_client(xid);
                if (IsIconic(hwnd))
                {
                    /* Animate before asking the WM to show the native window:
                     * otherwise the client maps before the frame is restored. */
                    WINDOWPLACEMENT pl = {.length = sizeof(pl)};
                    BOOL to_max = (GetWindowPlacement(hwnd, &pl) && (pl.flags & WPF_RESTORETOMAXIMIZED)) ||
                                  (sc && !!GetPropW(hwnd, L"Win4WineMaximized"));
                    animate_frame_command(hwnd, to_max ? SC_MAXIMIZE : SC_RESTORE);
                    if (sc) sc->animate_command = 0;
                    command("activate", xid);
                }
                else
                {
                    if (sc) sc->animate_command = SC_RESTORE;
                    command("restore", xid);
                }
                return 0;
            }
        }
        /* While Wine's move loop drags the frame, the WM keeps the client
         * with it; the final rectangle is still sent, for clients that the
         * WM could not follow (one maximized when the drag began). */
        struct client *c = find_client(xid);
        if (msg == WM_ENTERSIZEMOVE && wm_follows_frames && c) c->moving = 1;
        if (msg == WM_EXITSIZEMOVE && c && c->moving)
        {
            c->moving = 0;
            if (!IsIconic(hwnd)) geometry_command(hwnd, xid);
        }
        /* Not for the rectangle the WM last reported: the WM moved the frame
         * with its client (follow_native), and already has it. */
        /* Minimized or restored by a program: snapshot() compares it with the WM */
        if (msg == WM_SIZE) dirty = TRUE;
        if (msg == WM_WINDOWPOSCHANGED && !IsIconic(hwnd) && !(c && c->moving) && !frame_at_client(c))
            geometry_command(hwnd, xid);
        /* Reported a moment later, if the frame is still the foreground
         * window: Show Desktop's second press activates each window it
         * restores, from the bottom up, and only the last one, active again,
         * is to be raised; reported at once, every client it restored was
         * raised in turn over the Wine windows above it. */
        BOOL activated = msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE;
        if (msg == WM_ACTIVATE && c) c->activated_iconic = activated && IsIconic(hwnd);
        /* Activated while minimized and only then restored: the same, once it
         * shows. Unreported, the desktop kept the focus after Show Desktop's
         * second press, and the next Win+D did nothing. */
        if (msg == WM_SIZE && wp != SIZE_MINIMIZED && c && c->activated_iconic)
        {
            c->activated_iconic = FALSE;
            activated = TRUE;
        }
        if (activated && !IsIconic(hwnd))
        {
            /* Wine asks the WM to activate the frame too (_NET_ACTIVE_WINDOW
             * on it): the WM's answer for it is not the user's choice either.
             * Show Desktop's second press activated two Linux windows in
             * turn, the WM's late answers for them were taken for the user
             * switching to them, and the foreground went back to them from
             * the window that was active before Win+D. */
            if (c) c->frame_activated = GetTickCount() | 1;
            SetTimer(hwnd, ACTIVATE_TIMER, 80, NULL);
        }
        if (msg == WM_TIMER && wp == ACTIVATE_TIMER)
        {
            HWND foreground = GetForegroundWindow();
            KillTimer(hwnd, ACTIVATE_TIMER);
            /* The button of a window that was active, with the Start menu
             * open: Explorer activates the taskbar and then the frame, and
             * Wine did not ask the WM for the second. No window was the
             * foreground, and the taskbar kept the keyboard. */
            if (!foreground && GetActiveWindow() == hwnd && !IsIconic(hwnd))
            {
                make_foreground(hwnd);
                foreground = GetForegroundWindow();
            }
            if (foreground == hwnd && !IsIconic(hwnd)) command("activate", xid);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* The windows that take shell hook messages (Wine patch user32-shell-hook-subscriptions marks them). Finding
 * them asks wineserver about every window, a request each, and a window that
 * opens sends several messages: about 40 ms each on an Atom N550. They are
 * looked for again when one has lost its mark (the shell restarted), and at
 * most every two seconds otherwise, for a shell that registers later. */
#define MAX_SHELL_HOOKS 8
static HWND shell_hooks[MAX_SHELL_HOOKS];
static unsigned shell_hook_count;
static DWORD shell_hooks_found;

static BOOL CALLBACK find_hook(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if (shell_hook_count < MAX_SHELL_HOOKS && GetPropW(hwnd, L"Win4WineShellHook"))
        shell_hooks[shell_hook_count++] = hwnd;
    return TRUE;
}

static BOOL CALLBACK find_hook_tree(HWND hwnd, LPARAM unused)
{
    find_hook(hwnd, unused);
    /* XP registers its child task-switcher window, not the taskbar parent. */
    EnumChildWindows(hwnd, find_hook, unused);
    return TRUE;
}

static void notify(UINT event, HWND window)
{
    unsigned i;
    BOOL stale = !shell_hook_count || GetTickCount() - shell_hooks_found > 2000;
    for (i = 0; i < shell_hook_count && !stale; ++i)
        stale = !GetPropW(shell_hooks[i], L"Win4WineShellHook");
    if (stale)
    {
        shell_hook_count = 0;
        EnumWindows(find_hook_tree, 0);
        shell_hooks_found = GetTickCount();
    }
    for (i = 0; i < shell_hook_count; ++i) PostMessageW(shell_hooks[i], shell_message, event, (LPARAM)window);
}

/* The WM adds a line to shellkeys.tsv when the Windows key or Ctrl+Esc is pressed
 * under a native client: "windows VK..." with the keys pressed while
 * the Windows key was down, or "ctrl-escape". Enter them into Wine as
 * the keyboard would; Wine's foreground then handles XP's hotkeys and the
 * Start menu keys as for its own windows. "task-manager" (Ctrl+Alt+Del
 * or Ctrl+Shift+Esc) comes whatever has the keyboard, as nothing in Wine does
 * what Windows does for those keys. "logoff", "shutdown" and "reboot"
 * come from Windows 2000's security dialog. */
static void key_input(INPUT *input, WORD vk, BOOL up)
{
    memset(input, 0, sizeof(*input));
    input->type = INPUT_KEYBOARD;
    input->ki.wVk = vk;
    input->ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    input->ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    if (vk == VK_LWIN) input->ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
}

/* The keys that Wine takes as held, released: under a native client Wine has
 * no keyboard, so they are stale. A key released after the keyboard went to
 * a native client stays down in Wine (Escape, when it closed the Start menu
 * and the native window got the keyboard back), and Wine patch win32u-external-task-list-keys opens the
 * Start menu only for a Windows key with no other key down. Ctrl of Ctrl+Esc
 * is held too, and the Windows key that stands for it would not be alone.
 * The mouse buttons are left as they are. Returns the inputs written, at
 * most MAX. */
#define KEYS 256
static unsigned release_held_keys(INPUT *inputs, unsigned max)
{
    unsigned count = 0, vk;
    for (vk = VK_CANCEL; vk < KEYS && count < max; ++vk)
    {
        if (vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2) continue;
        if (GetAsyncKeyState(vk) & 0x8000) key_input(&inputs[count++], (WORD)vk, TRUE);
    }
    return count;
}

/* The running Task Manager's window, if any: its main dialog. */
static BOOL CALLBACK find_task_manager(HWND window, LPARAM found)
{
    WCHAR name[MAX_PATH], class[8];
    DWORD pid, size = MAX_PATH;
    const WCHAR *base;
    HANDLE process;
    BOOL ours = FALSE;
    if (GetWindow(window, GW_OWNER) || !GetClassNameW(window, class, ARRAYSIZE(class)) || wcscmp(class, L"#32770"))
        return TRUE;
    GetWindowThreadProcessId(window, &pid);
    if (!(process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))) return TRUE;
    if (QueryFullProcessImageNameW(process, 0, name, &size))
    {
        base = wcsrchr(name, '\\');
        ours = base && !_wcsicmp(base + 1, L"taskmgr.exe");
    }
    CloseHandle(process);
    if (ours) *(HWND *)found = window;
    return !ours;
}

static BOOL windows7_shell(void);

/* Ctrl+Alt+Del (as XP with the classic logon) and Ctrl+Shift+Esc: Task
 * Manager, the running one brought forward if there is one (Wine's does not
 * keep to one instance). Windows 7's is the 64-bit one. */
static void task_manager(void)
{
    WCHAR path[MAX_PATH + 16];
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    HWND window = NULL;
    UINT length;

    EnumWindows(find_task_manager, (LPARAM)&window);
    if (window)
    {
        if (!IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOW); /* "Hide When Minimized" */
        SwitchToThisWindow(window, TRUE);
        return;
    }
    if (windows7_shell() && (length = GetWindowsDirectoryW(path, MAX_PATH)) && length < MAX_PATH - 10)
        wcscat(path, L"\\sysnative");
    if (!windows7_shell() || GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
    {
        length = GetSystemDirectoryW(path, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
    }
    wcscat(path, L"\\taskmgr.exe");
    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    if (!CreateProcessW(path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

static BOOL shell_named(const WCHAR *name)
{
    WCHAR value[16];
    DWORD len = GetEnvironmentVariableW(L"WIN4WINE_SHELL", value, ARRAYSIZE(value));
    return len && len < ARRAYSIZE(value) && !lstrcmpiW(value, name);
}

static BOOL windows7_shell(void)
{
    return shell_named(L"win7");
}

static void shell_key_event(const char *line)
{
    char kind[16];
    unsigned vk, count = 0;
    int used;
    INPUT inputs[KEYS + 2 + 4 * 16 + 2];
    if (sscanf(line, "%15s%n", kind, &used) != 1) return;
    line += used;
    if (!strcmp(kind, "alt-f4"))
    {
        /* Alt+F4 while the desktop or the taskbar has the keyboard (the WM
         * keeps Alt+F4): XP's desktop shows "Turn off computer" on WM_CLOSE,
         * which is what Alt+F4 there comes to on XP. */
        HWND desktop = FindWindowW(L"Progman", NULL);
        if (desktop) PostMessageW(desktop, WM_CLOSE, 0, 0);
    }
    else if (!strcmp(kind, "task-manager")) task_manager();
    /* Windows 2000's security dialog (greeter/win2k-security.c): Log Off and
     * Shut Down end the session as the Start menu's do. */
    else if (!strcmp(kind, "logoff")) ExitWindowsEx(EWX_LOGOFF, 0);
    else if (!strcmp(kind, "shutdown")) ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF, 0);
    else if (!strcmp(kind, "reboot")) ExitWindowsEx(EWX_REBOOT, 0);
    /* Windows 7's Start menu closes again when the Escape key's release
     * reaches it; the Windows key alone opens it as Ctrl+Esc does. */
    else if (!strcmp(kind, "ctrl-escape") && windows7_shell())
    {
        count = release_held_keys(inputs, ARRAYSIZE(inputs) - 2);
        key_input(&inputs[count++], VK_LWIN, FALSE);
        key_input(&inputs[count++], VK_LWIN, TRUE);
    }
    else if (!strcmp(kind, "ctrl-escape"))
    {
        count = release_held_keys(inputs, ARRAYSIZE(inputs) - 4);
        key_input(&inputs[count++], VK_CONTROL, FALSE);
        key_input(&inputs[count++], VK_ESCAPE, FALSE);
        key_input(&inputs[count++], VK_ESCAPE, TRUE);
        key_input(&inputs[count++], VK_CONTROL, TRUE);
    }
    else if (!strcmp(kind, "windows"))
    {
        count = release_held_keys(inputs, ARRAYSIZE(inputs) - 2 - 4 * 16);
        key_input(&inputs[count++], VK_LWIN, FALSE);
        while (count < ARRAYSIZE(inputs) - 5 && sscanf(line, "%x%n", &vk, &used) == 1 && (vk & 0xff) && (vk & 0xff) != 0xff && vk < 0x200)
        {
            BOOL shift = !!(vk & 0x100); /* the WM's SHELL_KEY_SHIFT */
            line += used;
            if (shift) key_input(&inputs[count++], VK_SHIFT, FALSE);
            key_input(&inputs[count++], (WORD)(vk & 0xff), FALSE);
            key_input(&inputs[count++], (WORD)(vk & 0xff), TRUE);
            if (shift) key_input(&inputs[count++], VK_SHIFT, TRUE);
        }
        key_input(&inputs[count++], VK_LWIN, TRUE);
    }
    if (count) SendInput(count, inputs, sizeof(INPUT));
}

/* The lines added to shellkeys.tsv since the last call; at the START, those there are old. */
static void shell_key_events(BOOL start)
{
    static long done;
    WCHAR path[MAX_PATH + 32];
    char line[512];
    FILE *file;
    swprintf(path, MAX_PATH + 32, L"%ls\\shellkeys.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    fseek(file, done, SEEK_SET);
    while (fgets(line, sizeof(line), file) && strchr(line, '\n'))
    {
        done = ftell(file);
        if (!start) shell_key_event(line);
    }
    fclose(file);
}

/* Top-level windows by their last activation, newest first: Alt+Tab's
 * order. On Windows activating a window raises it, so the Z order is this
 * order; here a Linux window's frame is not raised in Win32 when its window
 * is activated, so the proxy keeps the order itself. */
static HWND recent[MAX_CLIENTS * 4];
static unsigned recent_count;

static void note_recent(HWND hwnd)
{
    unsigned i;
    if (!hwnd) return;
    for (i = 0; i < recent_count && recent[i] != hwnd; ++i) {}
    if (i == recent_count && recent_count < ARRAYSIZE(recent)) recent_count++;
    if (i == ARRAYSIZE(recent)) i = recent_count - 1;
    memmove(recent + 1, recent, i * sizeof(HWND));
    recent[0] = hwnd;
}

static unsigned recent_rank(HWND hwnd)
{
    unsigned i;
    for (i = 0; i < recent_count; ++i) if (recent[i] == hwnd) return i;
    return ARRAYSIZE(recent);
}

static BOOL is_task(HWND hwnd)
{
    WCHAR name[80];
    LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (hung_replaced(hwnd)) return FALSE;
    /* As Windows: tool windows and WS_EX_NOACTIVATE ones (such as Windows 7's
     * volume flyout) have no button unless WS_EX_APPWINDOW asks for one. */
    if (!IsWindowVisible(hwnd) || ((ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) && !(ex & WS_EX_APPWINDOW))) return FALSE;
    if (GetWindow(hwnd, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return FALSE;
    GetClassNameW(hwnd, name, 80);
    if (!wcsicmp(name, L"Progman") || !wcsicmp(name, L"Shell_TrayWnd") || !wcsicmp(name, L"WorkerW") || !wcsicmp(name, L"DV2ControlHost")) return FALSE;
    return TRUE;
}

static BOOL CALLBACK collect(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if (current_count < MAX_CLIENTS && is_task(hwnd))
    {
        current[current_count] = hwnd;
        GetWindowTextW(hwnd, current_titles[current_count], 512);
        current_count++;
    }
    return TRUE;
}

static int contains(HWND *list, unsigned count, HWND hwnd)
{
    unsigned i;
    for (i = 0; i < count; ++i) if (list[i] == hwnd) return 1;
    return 0;
}

/* Whether the new task WINDOW takes a former one's place: a ghost (hung.c)
 * that of its hung window, or the other way round once the program answers.
 * XP's taskbar then keeps the button where it is (winuser.h: REPLACING with
 * the new window, then REPLACED with the old one). ReactOS's taskbar ignores
 * these two (taskswnd.cpp), Windows 2000 does not know them, and Windows 7's
 * showed a button for each window too: they are told that the old one went
 * and the new one came. */
static BOOL replaces_task(HWND window)
{
    static struct { HWND ghost, hung; } pairs[16];
    static unsigned next;
    HWND old = hung_window(window);
    unsigned i;
    if (old)
    {
        pairs[next].ghost = window;
        pairs[next].hung = old;
        next = (next + 1) % ARRAYSIZE(pairs);
    }
    else
    {
        for (i = 0; i < ARRAYSIZE(pairs) && (!window || pairs[i].hung != window); ++i) {}
        if (i == ARRAYSIZE(pairs)) return FALSE;
        old = pairs[i].ghost;
        memset(&pairs[i], 0, sizeof(pairs[i]));
    }
    if (!contains(previous, previous_count, old)) return FALSE;
    if (shell_named(L"reactos") || shell_named(L"win2k") || windows7_shell())
    {
        notify(HSHELL_WINDOWDESTROYED, old);
        notify(HSHELL_WINDOWCREATED, window);
    }
    else
    {
        notify(HSHELL_WINDOWREPLACING, window);
        notify(HSHELL_WINDOWREPLACED, old);
        notify(HSHELL_REDRAW, window); /* the button's title */
    }
    for (i = 0; i < previous_count; ++i) if (previous[i] == old) previous[i] = window;
    return TRUE;
}

/* Windows 7's Explorer gathers a new button's details in another thread. When it is
 * slow to take HSHELL_WINDOWCREATED, they are there before HSHELL_WINDOWACTIVATED
 * and the button stays drawn as inactive until another window is activated. Told
 * once more, it draws the button as active. */
static HWND confirmed_task;
static UINT_PTR confirm_timer;

static void CALLBACK confirm_task(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    (void)hwnd; (void)msg; (void)time;
    KillTimer(NULL, id);
    confirm_timer = 0;
    if (confirmed_task && confirmed_task == last_foreground) notify(HSHELL_WINDOWACTIVATED, confirmed_task);
    confirmed_task = NULL;
}

static void shell_events(void)
{
    static HWND created;
    unsigned i;
    HWND foreground;
    current_count = 0;
    EnumWindows(collect, 0);
    for (i = 0; i < current_count; ++i)
    {
        unsigned j;
        for (j = 0; j < previous_count && previous[j] != current[i]; ++j) {}
        if (j == previous_count)
        {
            if (!replaces_task(current[i])) notify(HSHELL_WINDOWCREATED, created = current[i]);
        }
        else if (wcscmp(previous_titles[j], current_titles[i])) notify(HSHELL_REDRAW, current[i]);
    }
    for (i = 0; i < previous_count; ++i)
        if (!contains(current, current_count, previous[i])) notify(HSHELL_WINDOWDESTROYED, previous[i]);
    foreground = GetForegroundWindow();
    /* A native client with X focus is the active task, whether or not its
     * proxy could take the Win32 foreground. */
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && clients[i].active && contains(current, current_count, clients[i].hwnd))
            foreground = clients[i].hwnd;
    /* ReactOS: a click on the taskbar gives the tray the focus (the Wayland
     * compositor focuses the dock) before the button acts on it. Reported as
     * no active task, the click on the active window's button restored it
     * instead of minimizing it; the task that was active stays so. */
    if (foreground && shell_named(L"reactos") && foreground == FindWindowW(L"Shell_TrayWnd", NULL) &&
        contains(current, current_count, last_foreground))
        foreground = last_foreground;
    if (foreground && !contains(current, current_count, foreground))
    {
        /* An activation can create an XP task too. Only activate identities
         * included in this snapshot; owned dialogs highlight their app owner. */
        HWND owner = foreground;
        unsigned depth;
        for (depth = 0; owner && depth < MAX_CLIENTS && !contains(current, current_count, owner); ++depth)
            owner = GetWindow(owner, GW_OWNER);
        foreground = contains(current, current_count, owner) ? owner : NULL;
    }
    /* A minimized window is not the active task. While Show Desktop minimizes the
     * windows, the next one gets the foreground and may be minimized before this
     * looks at it. Told that it was active, Explorer took Show Desktop as ended,
     * and the second Win+D did not bring the windows back. */
    if (foreground && IsIconic(foreground)) foreground = NULL;
    if (foreground != last_foreground)
    {
        note_recent(foreground);
        notify(HSHELL_WINDOWACTIVATED, foreground);
        last_foreground = foreground;
        if (foreground && foreground == created && shell_named(L"win7"))
        {
            confirmed_task = foreground;
            confirm_timer = SetTimer(NULL, confirm_timer, 500, confirm_task);
        }
        created = NULL;
    }
    memcpy(previous, current, current_count * sizeof(HWND));
    memcpy(previous_titles, current_titles, current_count * sizeof(current_titles[0]));
    previous_count = current_count;
}

/* The programs of the tasks in the last list. The windows of a program that is
 * killed go without a WinEvent, and its button stayed until something else
 * changed: the main loop waits for the end of these processes too. */
static HANDLE task_process[MAXIMUM_WAIT_OBJECTS - 2]; /* besides the files and the messages */
static DWORD task_pid[ARRAYSIZE(task_process)];
static unsigned task_process_count;

static void forget_task_process(unsigned i)
{
    CloseHandle(task_process[i]);
    --task_process_count;
    task_process[i] = task_process[task_process_count];
    task_pid[i] = task_pid[task_process_count];
}

static void watch_task_processes(void)
{
    BOOL used[ARRAYSIZE(task_process)] = { FALSE };
    unsigned i, j;
    for (i = 0; i < previous_count; ++i)
    {
        DWORD pid = 0;
        HANDLE process;
        if (!GetWindowThreadProcessId(previous[i], &pid) || pid == GetCurrentProcessId()) continue;
        for (j = 0; j < task_process_count && task_pid[j] != pid; ++j) {}
        if (j == task_process_count)
        {
            if (j == ARRAYSIZE(task_process) || !(process = OpenProcess(SYNCHRONIZE, FALSE, pid))) continue;
            task_process[j] = process;
            task_pid[j] = pid;
            ++task_process_count;
        }
        used[j] = TRUE;
    }
    for (i = task_process_count; i--;) if (!used[i]) forget_task_process(i);
}

/* A window's title changed. The taskbar's list does not depend on titles, but a
 * window whose styles changed before shows it here first: then a whole pass. */
static void title_changed(HWND hwnd)
{
    if (dirty || contains(renamed, renamed_count, hwnd)) return;
    if (is_task(hwnd) != contains(previous, previous_count, hwnd)) dirty = TRUE;
    else if (!contains(previous, previous_count, hwnd)) return;
    else if (renamed_count == ARRAYSIZE(renamed)) dirty = TRUE;
    else renamed[renamed_count++] = hwnd;
}

static void title_events(void)
{
    static WCHAR title[ARRAYSIZE(previous_titles[0])];
    unsigned i, j;
    for (i = 0; i < renamed_count; ++i)
    {
        for (j = 0; j < previous_count && previous[j] != renamed[i]; ++j) {}
        if (j == previous_count) continue;
        title[0] = 0;
        GetWindowTextW(renamed[i], title, ARRAYSIZE(title));
        if (!wcscmp(previous_titles[j], title)) continue;
        wcscpy(previous_titles[j], title);
        notify(HSHELL_REDRAW, renamed[i]);
    }
    renamed_count = 0;
}

/* The WM exports bounded, little-endian ARGB pixels from public X11 icon
 * properties. These are client-owned images, never bundled theme assets. */
HICON read_icon(const WCHAR *path, DWORD expected_size)
{
    HANDLE file;
    DWORD header[3], count, bytes, i, width, height, stride;
    BITMAPINFO color_info = {0};
    struct { BITMAPINFOHEADER header; RGBQUAD colors[2]; } mask_info = {0};
    HBITMAP color = NULL, mask = NULL;
    DWORD *pixels;
    BYTE *mask_bits;
    ICONINFO info = {0};
    HICON icon = NULL;
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    if (!ReadFile(file, header, sizeof(header), &bytes, NULL) || bytes != sizeof(header) ||
        memcmp(header, "W4I1", 4)) goto done;
    width = header[1]; height = header[2];
    if (!width || !height || width > 256 || height > 256) goto done;
    count = width * height;
    if (expected_size != sizeof(header) + count * sizeof(DWORD)) goto done;
    color_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    color_info.bmiHeader.biWidth = width;
    color_info.bmiHeader.biHeight = -(LONG)height;
    color_info.bmiHeader.biPlanes = 1;
    color_info.bmiHeader.biBitCount = 32;
    color_info.bmiHeader.biCompression = BI_RGB;
    color = CreateDIBSection(NULL, &color_info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    if (!color || !ReadFile(file, pixels, count * sizeof(DWORD), &bytes, NULL) ||
        bytes != count * sizeof(DWORD)) goto done;
    mask_info.header = color_info.bmiHeader;
    mask_info.header.biBitCount = 1;
    mask_info.colors[1].rgbRed = mask_info.colors[1].rgbGreen = mask_info.colors[1].rgbBlue = 255;
    mask = CreateDIBSection(NULL, (BITMAPINFO *)&mask_info, DIB_RGB_COLORS, (void **)&mask_bits, NULL, 0);
    if (!mask) goto done;
    stride = (width + 31) / 32 * 4;
    memset(mask_bits, 0, stride * height);
    for (i = 0; i < count; ++i)
        if (!(pixels[i] >> 24)) mask_bits[(i / width) * stride + (i % width) / 8] |= 0x80 >> (i % width % 8);
    info.fIcon = TRUE; info.hbmColor = color; info.hbmMask = mask;
    icon = CreateIconIndirect(&info);
 done:
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    CloseHandle(file);
    return icon;
}

static void client_icon(struct client *c)
{
    WCHAR path[MAX_PATH + 40];
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    HICON icon = NULL, small_icon = NULL, previous, previous_small;
    int present;
    swprintf(path, MAX_PATH + 40, L"%ls\\icon-%lx.argb", directory, c->xid);
    present = GetFileAttributesExW(path, GetFileExInfoStandard, &attrs) &&
              !(attrs.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    if (c->icon_checked && present == c->icon_present &&
        (!present || (!CompareFileTime(&attrs.ftLastWriteTime, &c->icon_time) &&
                      attrs.nFileSizeLow == c->icon_size && !attrs.nFileSizeHigh))) return;
    c->icon_checked = 1; c->icon_present = present;
    if (present)
    {
        c->icon_time = attrs.ftLastWriteTime; c->icon_size = attrs.nFileSizeLow;
        if (!attrs.nFileSizeHigh && attrs.nFileSizeLow <= 12 + 256 * 256 * 4)
            icon = read_icon(path, attrs.nFileSizeLow);
        /* The caption's 16x16 image, written before the big one. */
        swprintf(path, MAX_PATH + 40, L"%ls\\icon-%lx-small.argb", directory, c->xid);
        if (icon && GetFileAttributesExW(path, GetFileExInfoStandard, &attrs) &&
            !(attrs.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
            !attrs.nFileSizeHigh && attrs.nFileSizeLow <= 12 + 256 * 256 * 4)
            small_icon = read_icon(path, attrs.nFileSizeLow);
    }
    previous = c->icon;
    previous_small = c->small_icon;
    c->icon = icon;
    c->small_icon = small_icon;
    SendMessageW(c->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)(small_icon ? small_icon : icon ? icon : default_icon));
    SendMessageW(c->hwnd, WM_SETICON, ICON_BIG, (LPARAM)(icon ? icon : default_icon));
    /* IDI_APPLICATION is shared and never owned. */
    if (previous) DestroyIcon(previous);
    if (previous_small) DestroyIcon(previous_small);
    RedrawWindow(c->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
    notify(HSHELL_REDRAW, c->hwnd);
}

static void place_frame(struct client *c)
{
    RECT outer, inner, wanted;
    POINT origin = {0, 0};
    GetWindowRect(c->hwnd, &outer);
    GetClientRect(c->hwnd, &inner);
    ClientToScreen(c->hwnd, &origin);
    wanted.left = c->x - (origin.x - outer.left);
    wanted.top = c->y - (origin.y - outer.top);
    wanted.right = wanted.left + c->width + (outer.right - outer.left - inner.right);
    wanted.bottom = wanted.top + c->height + (outer.bottom - outer.top - inner.bottom);
    if (EqualRect(&wanted, &outer)) return;
    SetWindowPos(c->hwnd, NULL, wanted.left, wanted.top, wanted.right - wanted.left,
                 wanted.bottom - wanted.top, SWP_NOACTIVATE | SWP_NOZORDER);
}

/* A line of geometry.tsv: "XID x y width height maximized" and the work area. */
static BOOL geometry_line(const char *line, unsigned long *xid, long long *x, long long *y, long long *width,
                          long long *height, long long *maximized, RECT *workarea)
{
    long long ax, ay, aw, ah;
    if (sscanf(line, "%lx %lld %lld %lld %lld %lld %lld %lld %lld %lld", xid, x, y, width, height,
               maximized, &ax, &ay, &aw, &ah) != 10 || *width <= 0 || *height <= 0 ||
        *width > 65535 || *height > 65535 || aw <= 0 || ah <= 0 || aw > 65535 || ah > 65535 ||
        *x < -65535 || *x > 65535 || *y < -65535 || *y > 65535 ||
        ax < -65535 || ax > 65535 || ay < -65535 || ay > 65535 ||
        (*maximized != 0 && *maximized != 1)) return FALSE;
    SetRect(workarea, ax, ay, ax + aw, ay + ah);
    return TRUE;
}

/* A new frame goes around its client before it shows: placed once shown, it
 * was painted twice, at its first place and size and again at the client's. */
static void place_new_frame(struct client *c)
{
    WCHAR path[MAX_PATH + 32];
    FILE *file;
    unsigned long xid;
    long long x, y, width, height, maximized;
    char line[240];
    RECT workarea;
    swprintf(path, MAX_PATH + 32, L"%ls\\geometry.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    while (fgets(line, sizeof(line), file))
        if (geometry_line(line, &xid, &x, &y, &width, &height, &maximized, &workarea) && xid == c->xid)
        {
            c->workarea = workarea;
            c->x = x; c->y = y; c->width = width; c->height = height;
            if (!maximized) place_frame(c);
            break;
        }
    fclose(file);
}

static void frame_geometry(void)
{
    WCHAR path[MAX_PATH + 32], target[MAX_PATH + 32];
    FILE *file;
    unsigned long xid;
    long long x, y, width, height, maximized;
    char line[240];
    RECT workarea;
    unsigned i;
    swprintf(path, MAX_PATH + 32, L"%ls\\geometry.tsv", directory);
    file = _wfopen(path, L"rb");
    if (!file) return;
    while (fgets(line, sizeof(line), file))
    {
        if (!geometry_line(line, &xid, &x, &y, &width, &height, &maximized, &workarea)) continue;
        for (i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].xid == xid && !clients[i].hidden)
            {
                struct client *c = &clients[i];
                c->workarea = workarea;
                if (!!GetPropW(c->hwnd, L"Win4WineMaximized") != !!maximized)
                {
                    if (maximized) SetPropW(c->hwnd, L"Win4WineMaximized", (HANDLE)1);
                    else RemovePropW(c->hwnd, L"Win4WineMaximized");
                    RedrawWindow(c->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
                }
                /* (not while a drag restores it: the WM has not had "restore" yet.
                 * Nor one minimized just now, which the WM still has maximized:
                 * Show Desktop brought it back, and later forgot it) */
                if (!!IsZoomed(c->hwnd) != !!maximized && !snap_moving(c->hwnd) && !IsIconic(c->hwnd))
                {
                    UINT command = maximized ? SC_MAXIMIZE : SC_RESTORE;
                    /* XP animates before the window changes size. */
                    if (c->animate_command == SC_MINIMIZE || c->animate_command == SC_MAXIMIZE ||
                        c->animate_command == SC_RESTORE)
                        animate_frame_command(c->hwnd, command);
                    c->animate_command = 0;
                    ShowWindow(c->hwnd, maximized ? SW_MAXIMIZE : SW_RESTORE);
                }
                c->x = x; c->y = y; c->width = width; c->height = height;
                /* Wine sizes a maximized frame itself (Wine patch winex11-external-owner-maximize) and the WM
                 * fits the client into it: placing the frame around the
                 * client's rectangle of the moment made the frame jump
                 * between that and its maximized size while it maximized. */
                if (!(maximized && IsZoomed(c->hwnd))) place_frame(c);
                break;
            }
    }
    fclose(file);
    {
        static char text[sizeof(frames_text)];
        size_t length = 0;
        text[0] = 0;
        for (i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].xid && length < sizeof(text))
            {
                RECT outer, inner;
                WINDOWINFO info = {.cbSize = sizeof(info)};
                POINT origin = {0, 0};
                GetWindowRect(clients[i].hwnd, &outer);
                GetClientRect(clients[i].hwnd, &inner);
                ClientToScreen(clients[i].hwnd, &origin);
                GetWindowInfo(clients[i].hwnd, &info);
                length += snprintf(text + length, sizeof(text) - length, "%lx %lx %ld %ld %ld %ld %d %d %u %u\n",
                        (unsigned long)(uintptr_t)clients[i].hwnd,
                        clients[i].xid, origin.x-outer.left, outer.right-origin.x-inner.right,
                        origin.y-outer.top, outer.bottom-origin.y-inner.bottom, !!GetPropW(clients[i].hwnd, L"Win4WineMaximized"), !!IsIconic(clients[i].hwnd), info.cxWindowBorders, info.cyWindowBorders);
            }
        /* Rewriting unchanged pairs would wake the WM for nothing. */
        if (frames_written && !strcmp(text, frames_text)) return;
        swprintf(path, MAX_PATH + 32, L"%ls\\frames.tmp", directory);
        swprintf(target, MAX_PATH + 32, L"%ls\\frames.tsv", directory);
        if (!(file = _wfopen(path, L"wb"))) return;
        fputs(text, file);
        fclose(file);
        if (MoveFileExW(path, target, MOVEFILE_REPLACE_EXISTING))
        {
            strcpy(frames_text, text);
            frames_written = TRUE;
        }
    }
}

/* Windows 7's taskbar (WIN4WINE_SHELL=win7) groups windows by their application
 * (AppUserModelID); all frames are this process's windows. Give each the ID of its
 * Linux application (WM_CLASS, classes.tsv from the WM), or one of its own. The
 * value is the window property that SHGetPropertyStoreForWindow writes for
 * PKEY_AppUserModel_ID on Windows 7 (its format string and id) holding a global
 * atom of the ID, as a probe with Windows 7's shell32 shows (EnumPropsEx). */
static const WCHAR app_id_property[] = L"{9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3} 5";
/* PKEY_AppUserModel_RelaunchCommand (2), RelaunchIconResource (3) and
 * RelaunchDisplayNameResource (4), kept the same way (the probe again): the
 * jump list's title and icon, and the command of a pinned button. */
static const WCHAR *const relaunch_properties[3] = {
    L"{9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3} 2",
    L"{9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3} 3",
    L"{9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3} 4",
};

/* The Linux application of class NAME from the Start menu's shortcuts
 * (session/linux-apps.c writes relaunch.tsv: key, name, command, icon). */
static void client_relaunch(struct client *c, const WCHAR *name)
{
    WCHAR key[101], *fields[4], line[2048], *p;
    char raw[4096];
    FILE *file;
    unsigned i;

    lstrcpynW(key, name, ARRAYSIZE(key));
    CharLowerW(key);
    if (!(file = _wfopen(L"C:\\xp\\linux-apps\\relaunch.tsv", L"rb"))) return;
    while (fgets(raw, sizeof(raw), file))
    {
        raw[strcspn(raw, "\r\n")] = 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, raw, -1, line, ARRAYSIZE(line))) continue;
        for (i = 0, p = line; i < 4; i++)
        {
            fields[i] = p;
            if (i < 3)
            {
                if (!(p = wcschr(p, '\t'))) break;
                *p++ = 0;
            }
        }
        if (i < 4 || wcscmp(fields[0], key)) continue;
        /* command, icon, name: an atom holds at most 255 characters */
        for (i = 0; i < 3; i++)
        {
            const WCHAR *value = fields[i == 2 ? 1 : i + 2];
            ATOM atom = *value && wcslen(value) <= 255 ? GlobalAddAtomW(value) : 0;
            if (!atom && i != 1) break;  /* no command or name: none of them */
            if (atom) SetPropW(c->hwnd, relaunch_properties[i], (HANDLE)(ULONG_PTR)atom);
            c->relaunch[i] = atom;
        }
        if (i < 3)
            for (i = 0; i < 3; i++)
                if (c->relaunch[i])
                {
                    RemovePropW(c->hwnd, relaunch_properties[i]);
                    GlobalDeleteAtom(c->relaunch[i]);
                    c->relaunch[i] = 0;
                }
        break;
    }
    fclose(file);
}


static void client_app_id(struct client *c)
{
    WCHAR path[MAX_PATH + 32], id[160], name[101];
    char line[256];
    FILE *file;
    ATOM atom;

    if (!windows7_shell()) return;
    swprintf(id, ARRAYSIZE(id), L"Win4Wine.Linux.Window.%lx", c->xid);
    swprintf(path, MAX_PATH + 32, L"%ls\\classes.tsv", directory);
    if ((file = _wfopen(path, L"rb")))
    {
        while (fgets(line, sizeof(line), file))
        {
            unsigned long xid;
            int offset = 0;
            if (sscanf(line, "%lx\t%n", &xid, &offset) != 1 || !offset || xid != c->xid) continue;
            line[strcspn(line, "\r\n")] = 0;
            if (line[offset] && MultiByteToWideChar(CP_UTF8, 0, line + offset, -1, name, ARRAYSIZE(name)))
            {
                swprintf(id, ARRAYSIZE(id), L"Win4Wine.Linux.%ls", name);
                if (!c->relaunch[0]) client_relaunch(c, name);
            }
            break;
        }
        fclose(file);
    }
    if (!(atom = GlobalAddAtomW(id))) return;
    if (atom == c->app_id) { GlobalDeleteAtom(atom); return; }
    SetPropW(c->hwnd, app_id_property, (HANDLE)(ULONG_PTR)atom);
    if (c->app_id) GlobalDeleteAtom(c->app_id);
    c->app_id = atom;
}

/* The Linux process of the window (pids.tsv from the WM or labwc: XID TAB PID,
 * 0 when it is not known), as a window property in every shell: Task Manager's
 * "Go To Process" selects that process with it (Wine's taskmgr reads it, and
 * win32u answers Windows' Task Manager with it), not this one, which owns the
 * frames of all Linux windows. */
static void client_unix_pid(struct client *c)
{
    WCHAR path[MAX_PATH + 32];
    char line[64];
    unsigned long xid, pid = 0, found;
    FILE *file;

    swprintf(path, MAX_PATH + 32, L"%ls\\pids.tsv", directory);
    if ((file = _wfopen(path, L"rb")))
    {
        while (fgets(line, sizeof(line), file))
        {
            if (sscanf(line, "%lx\t%lu", &xid, &found) != 2 || xid != c->xid) continue;
            pid = found;
            break;
        }
        fclose(file);
    }
    if (pid) SetPropW(c->hwnd, L"Win4WineUnixPid", (HANDLE)(ULONG_PTR)pid);
    else RemovePropW(c->hwnd, L"Win4WineUnixPid");
}

/* The owners of owned Linux windows (dialogs), from owners.tsv: XID TAB OWNER. */
static struct { unsigned long xid, owner; } owners[MAX_CLIENTS];
static unsigned owner_count;

static void read_owners(void)
{
    WCHAR path[MAX_PATH + 32];
    char line[64];
    FILE *file;
    owner_count = 0;
    swprintf(path, MAX_PATH + 32, L"%ls\\owners.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    while (owner_count < MAX_CLIENTS && fgets(line, sizeof(line), file))
        if (sscanf(line, "%lx\t%lx", &owners[owner_count].xid, &owners[owner_count].owner) == 2) owner_count++;
    fclose(file);
}

static unsigned long owner_of(unsigned long xid)
{
    unsigned i;
    for (i = 0; i < owner_count; ++i) if (owners[i].xid == xid) return owners[i].owner;
    return 0;
}

/* SetForegroundWindow for the proxy, which gets no input of its own: the
 * Linux windows and the WM get it. Wine's server, like Windows, refuses the
 * foreground to a process that is not in the foreground and had no input
 * since the foreground process had some; then the frame of the Linux window
 * the user switched to stayed inactive in Win32, and the next Alt+Tab
 * started from the wrong window. SwitchToThisWindow, which Alt+Tab is for, is
 * not refused and waits for no other thread (Wine patch user32-hung-windows). Never share the
 * foreground thread's input to pass that check, as Windows programs do: the
 * activation then waits for that thread, and one that hung stopped the
 * proxy, and with it Alt+Tab and every Linux window's frame. */
static void make_foreground(HWND hwnd)
{
    note_recent(hwnd);
    if (!SetForegroundWindow(hwnd)) SwitchToThisWindow(hwnd, TRUE);
}

/* The window XP activates when the active one goes: the topmost visible,
 * enabled window that can be activated, other than the frames that close;
 * without one, the desktop (Progman), never the taskbar. */
struct next_active { HWND found; };

static BOOL closing_frame(HWND hwnd)
{
    unsigned i;
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && !clients[i].seen && clients[i].hwnd == hwnd) return TRUE;
    return FALSE;
}

static BOOL CALLBACK next_active_candidate(HWND hwnd, LPARAM param)
{
    struct next_active *next = (struct next_active *)param;
    LONG style = GetWindowLongW(hwnd, GWL_STYLE), ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    WCHAR cls[32];
    if (!(style & WS_VISIBLE) || (style & (WS_DISABLED | WS_MINIMIZE)) || (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)))
        return TRUE;
    if (closing_frame(hwnd)) return TRUE;
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) &&
        (!wcscmp(cls, L"Shell_TrayWnd") || !wcscmp(cls, L"Progman") || !wcscmp(cls, L"Win4WineSwitch")))
        return TRUE;
    next->found = hwnd;
    return FALSE;
}

static BOOL taskbar_window(HWND hwnd)
{
    WCHAR cls[32];
    return GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"Shell_TrayWnd");
}

static BOOL minimized_frame(HWND hwnd)
{
    unsigned i;
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && clients[i].seen && clients[i].hwnd == hwnd) return IsIconic(hwnd);
    return FALSE;
}

/* A Linux window that had the keyboard was closed: its frame is still the
 * foreground window. Destroying it would have Wine activate the window
 * below the frame in Win32's order, often the desktop, while the WM gives
 * the X focus to the next window: the desktop's activation came last and
 * no window had the keyboard. Hand the foreground over first, as XP does:
 * to the owner of a dialog, or else to the next window.
 *
 * Or it was minimized, and no other window is shown: the WM then gives the
 * desktop the X focus and names it in _NET_ACTIVE_WINDOW, but the frame's
 * thread, busy with the click on its minimize button, does not follow, and
 * the frame stayed the foreground window: the Windows key opened no Start
 * menu. The proxy owns the foreground, so Wine lets it pass it on.
 *
 * Or the WM minimized MINIMIZED_NOW, the foreground window, in this pass (its
 * taskbar button, which gave the taskbar the X focus, so the WM chose no
 * window): as on Windows, and as Wine patch win32u-external-minimize-activates-next does for Wine windows, the next
 * window in the Z order becomes active. The minimized frame stayed the
 * foreground window and took the keys. Not for a frame that is minimized
 * already: the taskbar activates it first to restore it. On Wayland the
 * click gives the taskbar the foreground before the WM minimizes the
 * client; the taskbar kept it, and the next window stayed inactive. */
static void pass_foreground(HWND minimized_now)
{
    struct next_active next = {0};
    HWND foreground = GetForegroundWindow(), owner;
    BOOL minimized, from_taskbar;
    if (!foreground) return;
    minimized = minimized_frame(foreground);
    from_taskbar = minimized_now && taskbar_window(foreground);
    if (!minimized && !from_taskbar && !closing_frame(foreground)) return;
    owner = minimized || from_taskbar ? NULL : GetWindow(foreground, GW_OWNER);
    if (!owner || next_active_candidate(owner, (LPARAM)&next)) EnumWindows(next_active_candidate, (LPARAM)&next);
    if (next.found && minimized && foreground != minimized_now) return;
    if (!next.found) next.found = FindWindowW(L"Progman", NULL);
    if (next.found && from_taskbar) make_foreground(next.found);
    else if (next.found) SetForegroundWindow(next.found);
}

/* A frame around a Linux window that asks for no decoration (such as GTK's
 * header bar, which draws its own) keeps XP's frame style, but has no
 * non-client area (WM_NCCALCSIZE): nothing of XP's title bar or borders
 * shows, and it stays a task as before, which the taskbar can minimize and
 * Win+D, window snapping and Alt+Tab treat as any other window. */
static void set_frame_decorations(struct client *c, int decorated)
{
    if (c->decorated == decorated) return;
    c->decorated = decorated;
    SetWindowPos(c->hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(c->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
}

static void snapshot(void)
{
    WCHAR path[MAX_PATH + 32];
    char line[4096];
    FILE *file;
    unsigned i, pass, activations = 0;
    struct client *activated[MAX_CLIENTS];
    HWND minimized_now = NULL;
    swprintf(path, MAX_PATH + 32, L"%ls\\windows.tsv", directory);
    file = _wfopen(path, L"rb");
    if (!file) return; /* A missing snapshot is not an empty client list. */
    read_owners();
    for (i = 0; i < MAX_CLIENTS; ++i) clients[i].seen = 0;
    syncing = 1;
    /* Owned windows after their owners, whose frames own theirs: pass 0 takes
     * the others, the next ones each a level of dialogs, and the last the
     * owned windows whose owner has no frame (they get one of their own). */
    for (pass = 0; pass < 4; ++pass)
    {
        rewind(file);
        while (fgets(line, sizeof(line), file))
        {
            unsigned long xid, owner;
            int hidden, active, decorated = 1, offset = 0, tabs = 0;
            WCHAR title[1024];
            struct client *c = NULL, *owner_frame;
            /* windows.tsv has gained the decoration flag before the title;
             * a compositor that predates it writes the old four fields. */
            for (const char *p = line; *p && *p != '\r' && *p != '\n'; ++p) tabs += *p == '\t';
            if (tabs >= 4)
            {
                if (sscanf(line, "%lx\t%d\t%d\t%d\t%n", &xid, &hidden, &active, &decorated, &offset) != 4 ||
                    !offset) continue;
                decorated = decorated != 0;
            }
            else if (sscanf(line, "%lx\t%d\t%d\t%n", &xid, &hidden, &active, &offset) != 3 || !offset) continue;
            owner = owner_of(xid);
            if (!pass != !owner) continue;
            owner_frame = owner ? find_client(owner) : NULL;
            if (owner_frame && !owner_frame->seen) owner_frame = NULL;
            if (pass && ((c = find_client(xid)) && c->seen)) continue;
            if (pass && pass < 3 && !owner_frame) continue;
            c = NULL;
            line[strcspn(line, "\r\n")] = 0;
            if (!MultiByteToWideChar(CP_UTF8, 0, line + offset, -1, title, 1024)) continue;
            for (i = 0; i < MAX_CLIENTS; ++i) if (clients[i].xid == xid) { c = &clients[i]; break; }
            if (!c) for (i = 0; i < MAX_CLIENTS; ++i) if (!clients[i].xid) { c = &clients[i]; break; }
            if (!c) continue;
            if (!c->xid)
            {
                c->xid = xid;
                c->asked_activate = 0;
                c->asked_iconic = 0;
                c->activated_iconic = FALSE;
                c->frame_activated = 0;
                c->decorated = decorated;
                /* As an XP dialog: owned by its owner's frame, so without a
                 * taskbar button, and with only a close button. */
                if (owner_frame)
                    c->hwnd = CreateWindowExW(0, L"Win4WineProxy", title, WS_CAPTION | WS_SYSMENU | WS_THICKFRAME,
                        -32000, -32000, 1, 1, owner_frame->hwnd, NULL, GetModuleHandleW(NULL), (void *)(uintptr_t)xid);
                else
                    c->hwnd = CreateWindowExW(WS_EX_APPWINDOW, L"Win4WineProxy", title, WS_OVERLAPPEDWINDOW,
                        -32000, -32000, 1, 1, NULL, NULL, GetModuleHandleW(NULL), (void *)(uintptr_t)xid);
                if (!c->hwnd) { c->xid = 0; continue; }
                client_app_id(c);
                client_unix_pid(c);
                /* before the taskbar sees the window: Windows 7's keeps the icon of an
                 * application's first window for its button */
                client_icon(c);
                place_new_frame(c);
                ShowWindow(c->hwnd, SW_SHOWNOACTIVATE);
            }
            else if (c->decorated != decorated) set_frame_decorations(c, decorated);
            c->seen = 1;
            client_icon(c);
            WCHAR old[1024];
            GetWindowTextW(c->hwnd, old, 1024);
            if (wcscmp(old, title)) { SetWindowTextW(c->hwnd, title); notify(HSHELL_REDRAW, c->hwnd); }
            if (hidden == c->hidden && !!IsIconic(c->hwnd) != c->hidden)
            {
                /* Restored in Win32: shown again where it was, activated only
                 * when Win32 activates the frame (WM_ACTIVATE). Show Desktop
                 * restores windows without activation; activated, each
                 * client it restored was raised over the others. */
                if (!c->asked_iconic || GetTickCount() - c->asked_iconic > 1000)
                {
                    command(IsIconic(c->hwnd) ? "minimize" : "show", xid);
                    c->asked_iconic = GetTickCount() | 1;
                }
                continue; /* Wait for X11 to acknowledge a direct ShowWindow operation. */
            }
            c->hidden = hidden;
            c->asked_iconic = 0;
            if (hidden && !IsIconic(c->hwnd))
            {
                RECT from, to;
                BOOL bulk_shake = shake_suppress_until && GetTickCount() < shake_suppress_until && shaken.kept && c->hwnd != shaken.kept;
                BOOL animate = c->animate_command == SC_MINIMIZE && !bulk_shake &&
                               min_max_animation_rects(c->hwnd, SC_MINIMIZE, &from, &to);
                HWND foreground = GetForegroundWindow();
                /* Or it had the X focus until the taskbar took it, just now */
                if (foreground == c->hwnd || (taskbar_window(foreground) &&
                    (c->active || (c->deactivated && GetTickCount() - c->deactivated < 1500))))
                    minimized_now = c->hwnd;
                ShowWindow(c->hwnd, SW_SHOWMINNOACTIVE);
                /* XP animates after the window is minimized. */
                if (animate && IsIconic(c->hwnd))
                    animate_frame_rects(c->hwnd, &from, &to);
                c->animate_command = 0;
            }
            else if (!hidden && IsIconic(c->hwnd))
            {
                /* Non-syscommand restore: do not animate, or the client is already
                 * mapped by the WM while the proxy blocks. Syscommand restores
                 * animate before the WM is told to show the client. */
                c->animate_command = 0;
                ShowWindow(c->hwnd, SW_SHOWNOACTIVATE);
            }
            if (active != c->active)
            {
                c->active = active; /* before WM_NCACTIVATE, which proxy_proc checks */
                if (!active) c->deactivated = GetTickCount();
                activated[activations++] = c;
            }
        }
    }
    fclose(file);
    pass_foreground(minimized_now);
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && !clients[i].seen)
        {
            DestroyWindow(clients[i].hwnd);
            if (clients[i].icon) DestroyIcon(clients[i].icon);
            if (clients[i].small_icon) DestroyIcon(clients[i].small_icon);
            if (clients[i].app_id) GlobalDeleteAtom(clients[i].app_id);
            for (unsigned j = 0; j < 3; j++) if (clients[i].relaunch[j]) GlobalDeleteAtom(clients[i].relaunch[j]);
            memset(&clients[i], 0, sizeof(clients[i]));
        }
    /* The frames first: the WM shows a new client's frame once frames.tsv
     * pairs them, and an activation can wait for the shell. */
    frame_geometry();
    for (i = 0; i < activations; ++i)
    {
        /* The frame looks active while its client has the X focus. Win32
         * activation could not always follow (Wine refuses the foreground
         * to a process without the last input; make_foreground works
         * around it). The frame's caption is set directly, both ways;
         * it would otherwise keep the look of its last real activation.
         * SetForegroundWindow sends the shell its activation messages and
         * waits for them, while XP Explorer adds the new taskbar button. */
        struct client *c = activated[i];
        if (!c->xid) continue; /* gone in this pass */
        /* Not when the WM only answers a Win32 activation of the frame
         * that Win32 has since given to another window: Show Desktop
         * restores and activates each window in turn, and the late answer
         * took the foreground from the ones after it (the window active
         * before Win+D was not the active one again, and the next Win+D
         * restored the Linux window over the Wine ones). */
        if (c->active && !(((c->asked_activate && GetTickCount() - c->asked_activate < 2000) ||
                            (c->frame_activated && GetTickCount() - c->frame_activated < 1000)) &&
                           GetForegroundWindow() != c->hwnd))
            make_foreground(c->hwnd);
        SendMessageW(c->hwnd, WM_NCACTIVATE, c->active, 0);
        /* Activations of other processes' windows around this one
         * sometimes leave its caption painted in the previous state,
         * though WM_NCACTIVATE's state is right (seen in the classic
         * theme; a repaint shows it). Paint the caption again once
         * they are over. */
        SetTimer(c->hwnd, CAPTION_REPAINT_TIMER, 250, NULL);
    }
    syncing = 0;
}

static HWND previous_tray;
static DWORD previous_pid;
static BOOL attempted;

/* shell_layout runs on a 200 ms timer only while a visible taskbar awaits it.
 * Windows 7's taskbar lays itself out, and its Start button is not a child of
 * the taskbar, so it never had the controls waited for: the timer ran for the
 * whole session, waking the proxy and wineserver five times a second. */
static BOOL shell_layout_pending(void)
{
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL);
    DWORD pid = 0;
    if (windows7_shell()) return FALSE;
    if (!tray || !IsWindowVisible(tray)) return FALSE;
    GetWindowThreadProcessId(tray, &pid);
    return !attempted || tray != previous_tray || pid != previous_pid;
}

/* Explorer's initial WM_SIZE can run before its child layout is ready.
 * Synchronize once after the mapped taskbar and its controls settle. The shell
 * decides all child sizes; this message carries only its current client area. */
static void shell_layout(void)
{
    static HWND previous_start, previous_rebar;
    static RECT previous_rect, previous_start_rect, previous_rebar_rect;
    static BOOL stable;
    HWND tray = FindWindowW(L"Shell_TrayWnd", NULL), start, rebar;
    DWORD pid = 0;
    RECT rect, start_rect, rebar_rect;
    DWORD_PTR result;
    if (tray) GetWindowThreadProcessId(tray, &pid);
    if (tray != previous_tray || pid != previous_pid)
    {
        previous_tray = tray;
        previous_pid = pid;
        previous_start = previous_rebar = NULL;
        stable = attempted = FALSE;
    }
    if (!tray || attempted) return;
    /* A temporarily hidden taskbar keeps its completed startup state. */
    if (!IsWindowVisible(tray)) { stable = FALSE; return; }
    start = FindWindowExW(tray, NULL, L"Win4WineStartButton", NULL);
    if (!start) start = FindWindowExW(tray, NULL, L"Button", NULL);
    rebar = FindWindowExW(tray, NULL, L"ReBarWindow32", NULL);
    if (!start || !rebar || !IsWindowVisible(start) || !IsWindowVisible(rebar) ||
        !GetClientRect(tray, &rect) || rect.right <= 0 || rect.bottom <= 0 ||
        !GetWindowRect(start, &start_rect) || start_rect.right <= start_rect.left || start_rect.bottom <= start_rect.top ||
        !GetWindowRect(rebar, &rebar_rect) || rebar_rect.right <= rebar_rect.left || rebar_rect.bottom <= rebar_rect.top)
    { stable = FALSE; return; }
    if (!stable || start != previous_start || rebar != previous_rebar || !EqualRect(&rect, &previous_rect) ||
        !EqualRect(&start_rect, &previous_start_rect) || !EqualRect(&rebar_rect, &previous_rebar_rect))
    {
        previous_start = start;
        previous_rebar = rebar;
        previous_rect = rect;
        previous_start_rect = start_rect;
        previous_rebar_rect = rebar_rect;
        stable = TRUE;
        return;
    }
    /* One bounded attempt per shell lifetime, including an unresponsive shell. */
    attempted = TRUE;
    if (!IsWindow(tray) || GetWindowThreadProcessId(tray, &pid) == 0 || pid != previous_pid) return;
    fprintf(stderr, "shell layout sync hwnd=%p pid=%lu client=%ld,%ld\n",
            tray, pid, rect.right, rect.bottom);
    SendMessageTimeoutW(tray, WM_SIZE, SIZE_RESTORED, MAKELPARAM(rect.right, rect.bottom),
                        SMTO_ABORTIFHUNG, 500, &result);
}

/* XP's Alt+Tab window, as measured on the reference XP machine: 331 px wide,
 * seven 43 px cells per row, centred while there is only one row, a 2 px
 * highlight frame around the selected icon and its title in a sunken field
 * below; the window is centred in the work area. The WM owns the keyboard
 * while Alt is held and records the session, the number of Tab steps and
 * whether the switch is open, committed or cancelled in switch.tsv. */
#define SWITCH_COLUMNS 7
#define SWITCH_ROWS 3
#define SWITCH_CELL 43
#define SWITCH_MAX (SWITCH_COLUMNS * 12)
static struct
{
    unsigned session;
    int steps, count, selected, limit;
    char state;
    HWND window, items[SWITCH_MAX];
    HFONT font;
    BOOL reactos, win7;
} switcher;

/* Windows 7's Alt+Tab window without desktop composition (WIN4WINE_SWITCHER=win7),
 * as measured on a Windows 7 SP1 reference machine (Basic theme, 1024x768):
 * the visual style's AltTab class draws it. The window is the background part
 * (3), 360 px wide (seven 48 px cells and 12 px margins) and 45 + 56 px per row
 * high, centred in the work area; the cells start 45 px from the top, rows are
 * 56 px apart, a short first row is centred, and the selected cell has the
 * selection part (2) behind its 32 px icon (8 px in). The title is centred above
 * in part 3's font and text colour. The desktop is an item too, last in the
 * first row (after at most six windows), with imageres.dll's icon 110 and
 * shell32's name for the desktop; choosing it minimises the windows. */
#define W7_CELL 48
#define W7_ROW 56
#define W7_MARGIN 12
#define W7_TOP 45
#define W7_TITLE_TOP 14
#define W7_PART_BACKGROUND 3
#define W7_PART_SELECTED 2
#define W7_DESKTOP_INDEX 6
#define SWITCH_DESKTOP ((HWND)(INT_PTR)-2)
static struct
{
    HTHEME theme;
    HICON desktop_icon;
    WCHAR desktop_name[64];
    BOOL loaded;
} w7;

static void w7_resources(void)
{
    /* Windows 7's own 64-bit DLLs, read for their resources only (the proxy is
     * a 32-bit program; their MUI files hold the strings). A plain data file:
     * Wine maps its builtin DLL of the same name for LOAD_LIBRARY_AS_IMAGE_RESOURCE. */
    HMODULE module;
    if (w7.loaded) return;
    w7.loaded = TRUE;
    if ((module = LoadLibraryExW(L"C:\\windows\\sysnative\\imageres.dll", NULL, LOAD_LIBRARY_AS_DATAFILE)))
        w7.desktop_icon = LoadImageW(module, MAKEINTRESOURCEW(110), IMAGE_ICON, 32, 32, 0);
    if ((module = LoadLibraryExW(L"C:\\windows\\sysnative\\shell32.dll", NULL, LOAD_LIBRARY_AS_DATAFILE)))
        LoadStringW(module, 4162, w7.desktop_name, ARRAYSIZE(w7.desktop_name));
    if (!w7.desktop_name[0]) wcscpy(w7.desktop_name, L"Desktop");
}

/* ReactOS's Alt+Tab window (win32ss/user/user32/controls/appswitch.c), for the
 * ReactOS shell (WIN4WINE_SWITCHER=reactos): 48 px cells in a bordered dialog
 * frame with an 8 px margin, the selected icon in a 2 px highlight frame, and
 * the title centred in DEFAULT_GUI_FONT on a pushed button face. */
#define ROS_MARGIN 8
#define ROS_ITEM 40
#define ROS_SPACE 48
#define ROS_STYLE (WS_POPUP | WS_BORDER)
#define ROS_EXSTYLE (WS_EX_TOPMOST | WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW)

static HICON switch_icon(HWND hwnd);

static int ros_text_height(void)
{
    TEXTMETRICW tm;
    HDC dc = GetDC(NULL);
    GetTextMetricsW(dc, &tm);
    ReleaseDC(NULL, dc);
    return tm.tmHeight + 8;
}

static void ros_switch_paint(HDC dc, const RECT *rect)
{
    int shown = switcher.count < SWITCH_COLUMNS ? switcher.count : SWITCH_COLUMNS, i;
    int rows = switcher.count > SWITCH_COLUMNS ? (switcher.count + SWITCH_COLUMNS - 1) / SWITCH_COLUMNS : 1;
    RECT text;
    WCHAR title[512] = L"";
    HGDIOBJ old_font;

    FillRect(dc, rect, GetSysColorBrush(COLOR_3DFACE));
    for (i = 0; i < switcher.count; ++i)
    {
        int x = ROS_MARGIN + ROS_SPACE * (i % SWITCH_COLUMNS) + 4, y = ROS_MARGIN + ROS_SPACE * (i / SWITCH_COLUMNS) + 4;
        if (switcher.count < SWITCH_COLUMNS) x += (SWITCH_COLUMNS - shown) * ROS_SPACE / 2;
        if (i == switcher.selected)
        {
            HPEN pen = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_HIGHLIGHT));
            HGDIOBJ old_pen = SelectObject(dc, pen), old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, x, y, x + ROS_ITEM, y + ROS_ITEM);
            Rectangle(dc, x + 1, y + 1, x + ROS_ITEM - 1, y + ROS_ITEM - 1);
            SelectObject(dc, old_pen);
            SelectObject(dc, old_brush);
            DeleteObject(pen);
        }
        DrawIconEx(dc, x + 4, y + 4, switch_icon(switcher.items[i]), 32, 32, 0, NULL, DI_NORMAL);
    }
    SetRect(&text, ROS_MARGIN, ROS_MARGIN + rows * ROS_SPACE, rect->right - ROS_MARGIN, rect->bottom - ROS_MARGIN);
    DrawFrameControl(dc, &text, DFC_BUTTON, DFCS_BUTTONPUSH | DFCS_PUSHED);
    if (switcher.selected < switcher.count)
        GetWindowTextW(switcher.items[switcher.selected], title, ARRAYSIZE(title));
    old_font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, title, -1, &text, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

/* The desktop and the taskbar, which own dialogs but are never in the list. */
static BOOL switch_shell_window(HWND hwnd)
{
    WCHAR name[64];
    GetClassNameW(hwnd, name, ARRAYSIZE(name));
    return !wcscmp(name, L"Progman") || !wcscmp(name, L"Shell_TrayWnd");
}

/* Where HWND's chain of owners ends, short of the desktop and the taskbar. */
static HWND switch_root(HWND hwnd)
{
    HWND owner;
    unsigned depth;
    for (depth = 0; depth < MAX_CLIENTS; ++depth)
    {
        if (!(owner = GetWindow(hwnd, GW_OWNER)) || switch_shell_window(owner)) break;
        hwnd = owner;
    }
    return hwnd;
}

static BOOL switch_owned_by(HWND hwnd, HWND owner)
{
    unsigned depth;
    for (depth = 0; hwnd && depth < MAX_CLIENTS; ++depth, hwnd = GetWindow(hwnd, GW_OWNER))
        if (hwnd == owner) return TRUE;
    return FALSE;
}

struct switch_search
{
    HWND owner, found;
};

static BOOL CALLBACK find_popup(HWND hwnd, LPARAM param)
{
    struct switch_search *search = (struct switch_search *)param;
    if (hwnd == search->owner || !IsWindowVisible(hwnd) || !IsWindowEnabled(hwnd) ||
        !switch_owned_by(hwnd, search->owner)) return TRUE;
    search->found = hwnd;
    return FALSE;
}

/* The window to activate for an entry, as on XP: the popup it owns that was
 * active last, otherwise the entry itself, or, while a modal dialog has it
 * disabled, a popup that takes input. NULL if nothing does. */
static HWND switch_popup(HWND hwnd)
{
    struct switch_search search = {hwnd, NULL};
    HWND popup = GetLastActivePopup(hwnd);
    if (popup && popup != hwnd && IsWindowVisible(popup) && IsWindowEnabled(popup)) return popup;
    if (IsWindowEnabled(hwnd)) return hwnd;
    EnumWindows(find_popup, (LPARAM)&search);
    return search.found;
}

/* One entry for a chain of owners: its first window that shows. A dialog
 * whose owners are hidden (a file's properties, Run) has no taskbar button
 * but is listed; one beside its owner is reached through the owner's entry. */
static BOOL CALLBACK switch_candidate(HWND hwnd, LPARAM param)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE), ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    (void)param;
    if (switcher.count >= switcher.limit) return FALSE;
    if (hwnd == switcher.window || !(style & WS_VISIBLE) || (ex & WS_EX_NOACTIVATE)) return TRUE;
    if (switch_shell_window(hwnd) || hung_replaced(hwnd)) return TRUE;
    if (!(ex & WS_EX_APPWINDOW))
    {
        HWND owner, root = switch_root(hwnd);
        unsigned depth;
        int i;
        if (ex & WS_EX_TOOLWINDOW) return TRUE;
        for (owner = hwnd, depth = 0; owner != root && depth < MAX_CLIENTS; ++depth)
            if (IsWindowVisible(owner = GetWindow(owner, GW_OWNER))) return TRUE;
        /* Of two dialogs of a hidden owner, the upper one. */
        for (i = 0; root != hwnd && i < switcher.count; ++i)
            if (switch_root(switcher.items[i]) == root) return TRUE;
    }
    /* A minimized window's popups are hidden with it. */
    if (!IsIconic(hwnd) && !switch_popup(hwnd)) return TRUE;
    switcher.items[switcher.count++] = hwnd;
    return TRUE;
}

static unsigned switch_rank(HWND hwnd)
{
    unsigned rank = ARRAYSIZE(recent), depth;
    for (depth = 0; hwnd && depth < MAX_CLIENTS; ++depth, hwnd = GetWindow(hwnd, GW_OWNER))
    {
        unsigned r = recent_rank(hwnd);
        if (r < rank) rank = r;
    }
    return rank;
}

static void switch_collect(void)
{
    HWND foreground = GetForegroundWindow();
    int i;
    RECT area;
    switcher.count = 0;
    switcher.limit = SWITCH_COLUMNS * SWITCH_ROWS;
    if (switcher.win7)
    {
        /* As many rows as the work area holds, and a cell for the desktop. */
        int rows;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        rows = (area.bottom - area.top - W7_TOP) / W7_ROW;
        rows = rows < 1 ? 1 : rows > SWITCH_MAX / SWITCH_COLUMNS ? SWITCH_MAX / SWITCH_COLUMNS : rows;
        switcher.limit = rows * SWITCH_COLUMNS - 1;
    }
    note_recent(foreground);
    EnumWindows(switch_candidate, 0);
    /* By last activation, stably; windows never activated keep their Z order
     * behind the others. An entry's rank is its own or its owner's. */
    for (i = 1; i < switcher.count; ++i)
    {
        int k;
        for (k = i; k > 0 && switch_rank(switcher.items[k - 1]) > switch_rank(switcher.items[k]); --k)
        {
            HWND item = switcher.items[k];
            switcher.items[k] = switcher.items[k - 1];
            switcher.items[k - 1] = item;
        }
    }
    /* Start from the active window, which is not always the topmost one: its
     * own entry, or that of an owner when it is a dialog without one. */
    for (; foreground; foreground = GetWindow(foreground, GW_OWNER))
    {
        for (i = 0; i < switcher.count && switcher.items[i] != foreground; ++i) {}
        if (i == switcher.count) continue;
        memmove(switcher.items + 1, switcher.items, i * sizeof(HWND));
        switcher.items[0] = foreground;
        break;
    }
    if (switcher.win7)
    {
        i = switcher.count < W7_DESKTOP_INDEX ? switcher.count : W7_DESKTOP_INDEX;
        memmove(switcher.items + i + 1, switcher.items + i, (switcher.count - i) * sizeof(HWND));
        switcher.items[i] = SWITCH_DESKTOP;
        switcher.count++;
    }
}

static HICON window_icon(HWND hwnd)
{
    DWORD_PTR icon = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 100, &icon)) icon = 0;
    if (!icon) icon = GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon && !SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 100, &icon)) icon = 0;
    if (!icon) icon = GetClassLongPtrW(hwnd, GCLP_HICONSM);
    return (HICON)icon;
}

static HICON switch_icon(HWND hwnd)
{
    HICON icon = NULL;
    unsigned depth;
    if (hwnd == SWITCH_DESKTOP) return w7.desktop_icon ? w7.desktop_icon : default_icon;
    /* A dialog without an icon of its own shows its owner's. */
    for (depth = 0; !icon && hwnd && depth < MAX_CLIENTS; ++depth, hwnd = GetWindow(hwnd, GW_OWNER))
        icon = window_icon(hwnd);
    return icon ? icon : default_icon;
}

static int switch_rows(void)
{
    return switcher.count > SWITCH_COLUMNS ? (switcher.count + SWITCH_COLUMNS - 1) / SWITCH_COLUMNS : 1;
}

static void w7_switch_paint(HDC dc, const RECT *rect)
{
    int shown = switcher.count < SWITCH_COLUMNS ? switcher.count : SWITCH_COLUMNS, i;
    int left = W7_MARGIN + (SWITCH_COLUMNS - shown) * W7_CELL / 2;
    WCHAR title[512] = L"";
    RECT text;
    LOGFONTW lf;
    COLORREF color = 0;
    HFONT font = NULL;
    HGDIOBJ old_font = NULL;

    if (!w7.theme) w7.theme = OpenThemeData(switcher.window, L"AltTab");
    if (w7.theme) DrawThemeBackground(w7.theme, dc, W7_PART_BACKGROUND, 0, rect, NULL);
    else FillRect(dc, rect, GetSysColorBrush(COLOR_3DFACE));
    for (i = 0; i < switcher.count; ++i)
    {
        int x = left + i % SWITCH_COLUMNS * W7_CELL, y = W7_TOP + i / SWITCH_COLUMNS * W7_ROW;
        if (i == switcher.selected)
        {
            RECT cell = {x, y, x + W7_CELL, y + W7_CELL};
            if (w7.theme) DrawThemeBackground(w7.theme, dc, W7_PART_SELECTED, 0, &cell, NULL);
            else FrameRect(dc, &cell, GetSysColorBrush(COLOR_HIGHLIGHT));
        }
        DrawIconEx(dc, x + 8, y + 8, switch_icon(switcher.items[i]), 32, 32, 0, NULL, DI_NORMAL);
    }
    if (switcher.selected < switcher.count)
    {
        if (switcher.items[switcher.selected] == SWITCH_DESKTOP) lstrcpynW(title, w7.desktop_name, ARRAYSIZE(title));
        else GetWindowTextW(switcher.items[switcher.selected], title, ARRAYSIZE(title));
    }
    if (w7.theme && SUCCEEDED(GetThemeFont(w7.theme, dc, W7_PART_BACKGROUND, 0, TMT_FONT, &lf)))
        font = CreateFontIndirectW(&lf);
    if (w7.theme) GetThemeColor(w7.theme, W7_PART_BACKGROUND, 0, TMT_TEXTCOLOR, &color);
    old_font = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    SetRect(&text, W7_MARGIN, W7_TITLE_TOP, rect->right - W7_MARGIN, W7_TOP);
    DrawTextW(dc, title, -1, &text, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, old_font);
    if (font) DeleteObject(font);
}

static void switch_paint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rect, field;
    int shown = switcher.count < SWITCH_COLUMNS ? switcher.count : SWITCH_COLUMNS;
    int left = 15 + (SWITCH_COLUMNS - shown) * SWITCH_CELL / 2, i, rows = switch_rows();
    WCHAR title[512] = L"";
    HGDIOBJ old_font;

    GetClientRect(hwnd, &rect);
    if (switcher.reactos)
    {
        ros_switch_paint(dc, &rect);
        EndPaint(hwnd, &ps);
        return;
    }
    if (switcher.win7)
    {
        w7_switch_paint(dc, &rect);
        EndPaint(hwnd, &ps);
        return;
    }
    FillRect(dc, &rect, GetSysColorBrush(COLOR_3DFACE));
    DrawEdge(dc, &rect, EDGE_RAISED, BF_RECT);
    for (i = 0; i < switcher.count; ++i)
    {
        int x = left + i % SWITCH_COLUMNS * SWITCH_CELL, y = 19 + i / SWITCH_COLUMNS * SWITCH_CELL;
        if (i == switcher.selected)
        {
            RECT frame = {x + 1, y, x + 1 + SWITCH_CELL, y + SWITCH_CELL};
            HBRUSH brush = GetSysColorBrush(COLOR_HIGHLIGHT);
            FrameRect(dc, &frame, brush);
            InflateRect(&frame, -1, -1);
            FrameRect(dc, &frame, brush);
        }
        DrawIconEx(dc, x + 6, y + 5, switch_icon(switcher.items[i]), 32, 32, 0, NULL, DI_NORMAL);
    }
    SetRect(&field, 15, 72 + (rows - 1) * SWITCH_CELL, 316, 97 + (rows - 1) * SWITCH_CELL);
    DrawEdge(dc, &field, EDGE_SUNKEN, BF_RECT);
    if (switcher.selected < switcher.count)
        GetWindowTextW(switcher.items[switcher.selected], title, ARRAYSIZE(title));
    InflateRect(&field, -2, -2);
    field.left += 2;
    old_font = SelectObject(dc, switcher.font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    DrawTextW(dc, title, -1, &field, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old_font);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK switch_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) { switch_paint(hwnd); return 0; }
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void switch_show(void)
{
    RECT area;
    int width = 30 + SWITCH_COLUMNS * SWITCH_CELL, height = 64 + switch_rows() * SWITCH_CELL;
    if (!switcher.font)
    {
        NONCLIENTMETRICSW metrics = {.cbSize = sizeof(metrics)};
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
        metrics.lfCaptionFont.lfWeight = FW_BOLD;
        switcher.font = CreateFontIndirectW(&metrics.lfCaptionFont);
    }
    if (switcher.win7)
    {
        width = 2 * W7_MARGIN + SWITCH_COLUMNS * W7_CELL;
        height = W7_TOP + W7_ROW * switch_rows();
        w7_resources();
    }
    else if (switcher.reactos)
    {
        /* Centred on the screen, as ReactOS does. */
        int rows = switch_rows();
        RECT frame;
        SetRect(&frame, 0, 0, SWITCH_COLUMNS * ROS_SPACE + 2 * ROS_MARGIN,
                rows * ROS_SPACE + 2 * ROS_MARGIN + ros_text_height());
        OffsetRect(&frame, (GetSystemMetrics(SM_CXSCREEN) - frame.right) / 2,
                   (GetSystemMetrics(SM_CYSCREEN) - frame.bottom) / 2);
        AdjustWindowRectEx(&frame, ROS_STYLE, FALSE, ROS_EXSTYLE);
        if (!switcher.window)
            switcher.window = CreateWindowExW(ROS_EXSTYLE, L"Win4WineSwitch", L"", ROS_STYLE,
                                              0, 0, 0, 0, NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (!switcher.window) return;
        SetWindowPos(switcher.window, HWND_TOPMOST, frame.left, frame.top, frame.right - frame.left,
                     frame.bottom - frame.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(switcher.window, NULL, FALSE);
        UpdateWindow(switcher.window);
        return;
    }
    if (!switcher.window)
        switcher.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Win4WineSwitch", L"", WS_POPUP,
                                          0, 0, width, height, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!switcher.window) return;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    SetWindowPos(switcher.window, HWND_TOPMOST, area.left + (area.right - area.left - width) / 2,
                 area.top + (area.bottom - area.top - height) / 2, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(switcher.window, NULL, FALSE);
    UpdateWindow(switcher.window);
}

static void switch_commit(void)
{
    HWND target = switcher.selected < switcher.count ? switcher.items[switcher.selected] : NULL;
    HWND popup;
    unsigned i;
    if (switcher.window) ShowWindow(switcher.window, SW_HIDE);
    if (!target) return;
    if (target == SWITCH_DESKTOP)
    {
        int j;
        for (j = 0; j < switcher.count; ++j)
            if (switcher.items[j] != SWITCH_DESKTOP && !IsIconic(switcher.items[j]))
                ShowWindowAsync(switcher.items[j], SW_MINIMIZE);
        return;
    }
    if (!IsIconic(target) && (popup = switch_popup(target))) target = popup;
    /* The WM activates the chosen window as for a click; Wine gives a
     * managed window X focus only through the WM. Linux windows are named by
     * their own X window, Wine windows by the one Wine created. */
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && clients[i].hwnd == target)
        {
            /* The frame stands for the Linux window in Win32 (see below). */
            make_foreground(target);
            command("switch", clients[i].xid);
            return;
        }
    if (IsIconic(target)) ShowWindowAsync(target, SW_RESTORE);
    command("switch", (unsigned long)(uintptr_t)GetPropW(target, L"__wine_x11_whole_window"));
    /* Win32's foreground too: Wine may let the WM's focus pass without
     * activating the window, and the foreground stayed where it was (a Linux
     * window's frame), so the next Alt+Tab started from there and chose
     * the window that was already active. After the WM's command: made
     * first, it left a Linux window that had the keyboard in front in the
     * Wayland session (labwc), with the Wine window chosen behind it. */
    make_foreground(target);
}

static void switch_events(void)
{
    WCHAR path[MAX_PATH + 32];
    unsigned session;
    int steps;
    char state;
    FILE *file;
    swprintf(path, MAX_PATH + 32, L"%ls\\switch.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    if (fscanf(file, "%u %d %c", &session, &steps, &state) != 3) state = 0;
    fclose(file);
    if (!state || (session == switcher.session && steps == switcher.steps && state == switcher.state)) return;
    if (session != switcher.session)
    {
        if (switcher.window) ShowWindow(switcher.window, SW_HIDE);
        switch_collect();
    }
    else if (switcher.state != 'o') return; /* This session already ended. */
    switcher.session = session;
    switcher.steps = steps;
    switcher.state = state;
    if (!switcher.count) return;
    switcher.selected = ((steps % switcher.count) + switcher.count) % switcher.count;
    if (state == 'o' && switcher.count > 1) switch_show();
    else if (state == 'c') switch_commit();
    else if (switcher.window) ShowWindow(switcher.window, SW_HIDE);
}

/* Linux tray icons. bridge-wm/tray.c hosts StatusNotifierItems and lists
 * them in tray.tsv with a W4I1 image each; they join the XP notification
 * area through the public Shell_NotifyIcon. Clicks go back as *.tray files,
 * and a context menu that the tray bridge fetched over D-Bus is shown here. */
#define MAX_TRAY 64
#define TRAY_CALLBACK (WM_APP + 0x10)
#define MAX_MENU 256
static struct tray_icon
{
    unsigned id;
    int seen, added, failed, menu_pending;
    char status;
    unsigned pid; /* the application process, for its notifications */
    WCHAR app_id[128], icon_name[128];
    HICON icon, retired;
    FILETIME icon_time;
    DWORD icon_size;
    WCHAR tip[128];
    POINT menu_point;
    unsigned menu_shown;
} tray_icons[MAX_TRAY];
static HWND tray_window;
static UINT taskbar_created;

static void tray_notify(struct tray_icon *t, DWORD op)
{
    NOTIFYICONDATAW data = {0};
    data.cbSize = sizeof(data);
    data.hWnd = tray_window;
    data.uID = t->id;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = TRAY_CALLBACK;
    data.hIcon = t->icon ? t->icon : default_icon;
    lstrcpynW(data.szTip, t->tip, ARRAYSIZE(data.szTip));
    if (op == NIM_DELETE) data.uFlags = 0;
    /* Before the shell's taskbar exists every attempt fails; the next
     * change or TaskbarCreated tries again. Report only the first. An add
     * the shell took while still starting may have answered FALSE: then
     * the icon exists and only NIM_MODIFY succeeds. */
    if (!Shell_NotifyIconW(op, &data) && (op != NIM_ADD || !Shell_NotifyIconW(NIM_MODIFY, &data)))
    {
        if (!t->failed) fprintf(stderr, "Shell_NotifyIcon %lu for tray icon %u failed\n", op, t->id);
        t->failed = 1;
        return;
    }
    t->failed = 0;
    if (op == NIM_ADD) t->added = 1;
}

static void tray_remove(struct tray_icon *t)
{
    if (t->added) tray_notify(t, NIM_DELETE);
    if (t->icon) DestroyIcon(t->icon);
    if (t->retired) DestroyIcon(t->retired);
    memset(t, 0, sizeof(*t));
}

/* Returns whether the image changed. */
static int tray_icon_image(struct tray_icon *t)
{
    WCHAR path[MAX_PATH + 40];
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    HICON icon;
    swprintf(path, MAX_PATH + 40, L"%ls\\tray-%u.argb", directory, t->id);
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &attrs) || attrs.nFileSizeHigh ||
        attrs.nFileSizeLow > 12 + 64 * 64 * 4)
        return 0;
    if (t->icon && !CompareFileTime(&attrs.ftLastWriteTime, &t->icon_time) && attrs.nFileSizeLow == t->icon_size)
        return 0;
    if (!(icon = read_icon(path, attrs.nFileSizeLow))) return 0;
    /* The shell keeps showing the previous image until NIM_MODIFY has the
     * new handle; destroying it first could hand the same value back. */
    if (t->retired) DestroyIcon(t->retired);
    t->retired = t->icon;
    t->icon = icon;
    t->icon_time = attrs.ftLastWriteTime;
    t->icon_size = attrs.nFileSizeLow;
    return 1;
}

static void tray_menu(struct tray_icon *t)
{
    WCHAR path[MAX_PATH + 40], label[256];
    char line[1024];
    unsigned seq = 0, count = 0, items[MAX_MENU];
    HMENU stack[9] = {0};
    int depth, item, offset, chosen;
    char flags[8];
    FILE *file;
    swprintf(path, MAX_PATH + 40, L"%ls\\menu-%u.tsv", directory, t->id);
    if (!(file = _wfopen(path, L"rb"))) return;
    if (!fgets(line, sizeof(line), file) || sscanf(line, "%u", &seq) != 1 || seq <= t->menu_shown)
    {
        fclose(file);
        return;
    }
    t->menu_pending = 0;
    t->menu_shown = seq;
    stack[0] = CreatePopupMenu();
    while (stack[0] && count < MAX_MENU && fgets(line, sizeof(line), file))
    {
        UINT mf = MF_STRING;
        offset = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (sscanf(line, "%d\t%d\t%7s\t%n", &depth, &item, flags, &offset) != 3 || depth < 0 || depth > 7) continue;
        if (!offset) offset = strlen(line);
        utf8_to_wchar(line + offset, label, ARRAYSIZE(label));
        while (depth > 0 && !stack[depth]) --depth;
        if (strchr(flags, 's')) { AppendMenuW(stack[depth], MF_SEPARATOR, 0, NULL); continue; }
        if (strchr(flags, 'd')) mf |= MF_GRAYED;
        if (strchr(flags, 'c') || strchr(flags, 'r')) mf |= MF_CHECKED;
        items[count] = item;
        /* An entry followed by deeper ones opens a submenu; the next line decides. */
        AppendMenuW(stack[depth], mf, ++count, label);
        stack[depth + 1] = NULL;
        {
            long position = ftell(file);
            char next[64];
            int next_depth;
            if (fgets(next, sizeof(next), file) && sscanf(next, "%d", &next_depth) == 1 && next_depth == depth + 1)
            {
                HMENU sub = CreatePopupMenu();
                MENUITEMINFOW info = {.cbSize = sizeof(info), .fMask = MIIM_SUBMENU, .hSubMenu = sub};
                SetMenuItemInfoW(stack[depth], count, FALSE, &info);
                stack[depth + 1] = sub;
            }
            fseek(file, position, SEEK_SET);
        }
    }
    fclose(file);
    if (!stack[0]) return;
    /* The usual notification-area idiom: the owner must be foreground for
     * the menu to close when the user clicks elsewhere. */
    SetForegroundWindow(tray_window);
    chosen = TrackPopupMenuEx(stack[0], TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                              t->menu_point.x, t->menu_point.y, tray_window, NULL);
    PostMessageW(tray_window, WM_NULL, 0, 0);
    DestroyMenu(stack[0]);
    if (chosen > 0 && (unsigned)chosen <= count)
    {
        char data[80];
        snprintf(data, sizeof(data), "event %u %u %u\n", t->id, seq, items[chosen - 1]);
        write_file_command(data, L"tray");
    }
}

static void tray_metadata(void)
{
    WCHAR path[MAX_PATH + 32];
    char line[1024];
    FILE *file;
    unsigned i;
    for (i = 0; i < MAX_TRAY; ++i)
    {
        tray_icons[i].pid = 0;
        tray_icons[i].app_id[0] = 0;
        tray_icons[i].icon_name[0] = 0;
    }
    swprintf(path, MAX_PATH + 32, L"%ls\\tray-ids.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    while (fgets(line, sizeof(line), file))
    {
        unsigned id, pid;
        int offset = 0;
        char *rest, *tab;
        line[strcspn(line, "\r\n")] = 0;
        if (sscanf(line, "%u\t%u\t%n", &id, &pid, &offset) != 2) continue;
        rest = line + offset;
        if (!(tab = strchr(rest, '\t'))) continue;
        *tab = 0;
        for (i = 0; i < MAX_TRAY; ++i)
            if (tray_icons[i].id == id)
            {
                tray_icons[i].pid = pid;
                utf8_to_wchar(rest, tray_icons[i].app_id, ARRAYSIZE(tray_icons[i].app_id));
                utf8_to_wchar(tab + 1, tray_icons[i].icon_name, ARRAYSIZE(tray_icons[i].icon_name));
                break;
            }
    }
    fclose(file);
}

static void tray_sync(void)
{
    WCHAR path[MAX_PATH + 32];
    char line[1024];
    FILE *file;
    unsigned i;
    if (!tray_window) return;
    for (i = 0; i < MAX_TRAY; ++i) tray_icons[i].seen = 0;
    swprintf(path, MAX_PATH + 32, L"%ls\\tray.tsv", directory);
    if ((file = _wfopen(path, L"rb")))
    {
        while (fgets(line, sizeof(line), file))
        {
            unsigned id;
            char status;
            int offset = 0, changed;
            WCHAR tip[128];
            struct tray_icon *t = NULL;
            line[strcspn(line, "\r\n")] = 0;
            if (sscanf(line, "%u\t%c\t%n", &id, &status, &offset) != 2 || !id) continue;
            if (!offset) offset = strlen(line);
            utf8_to_wchar(line + offset, tip, ARRAYSIZE(tip));
            for (i = 0; i < MAX_TRAY && !t; ++i) if (tray_icons[i].id == id) t = &tray_icons[i];
            for (i = 0; i < MAX_TRAY && !t; ++i) if (!tray_icons[i].id) { t = &tray_icons[i]; t->id = id; }
            if (!t) continue;
            t->seen = 1;
            changed = tray_icon_image(t) | (wcscmp(t->tip, tip) != 0) | (t->status != status);
            wcscpy(t->tip, tip);
            t->status = status;
            if (!t->added) tray_notify(t, NIM_ADD);
            else if (changed) tray_notify(t, NIM_MODIFY);
            if (t->retired && t->added)
            {
                DestroyIcon(t->retired);
                t->retired = NULL;
            }
        }
        fclose(file);
    }
    for (i = 0; i < MAX_TRAY; ++i)
    {
        if (tray_icons[i].id && !tray_icons[i].seen)
        {
            unsigned gone = tray_icons[i].id;
            tray_remove(&tray_icons[i]);
            notice_tray_removed(gone);
        }
        else if (tray_icons[i].menu_pending) tray_menu(&tray_icons[i]);
    }
    tray_metadata();
}

static LRESULT CALLBACK tray_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == TRAY_CALLBACK)
    {
        const char *op = NULL;
        unsigned i;
        POINT pt;
        UINT event = LOWORD(lp);
        if (event == NIN_BALLOONSHOW || event == NIN_BALLOONUSERCLICK || event == NIN_BALLOONTIMEOUT ||
            event == NIN_BALLOONHIDE)
        {
            notice_balloon(wp, event);
            return 0;
        }
        if (event == WM_RBUTTONUP)
            notice_cancel_pending_click(wp);
        if (event == WM_LBUTTONUP && notice_consume_pending_click(wp))
            return 0;
        GetCursorPos(&pt);
        switch (event)
        {
        case WM_LBUTTONUP: op = "activate"; break;
        case WM_MBUTTONUP: op = "secondary"; break;
        case WM_RBUTTONUP: op = "context"; break;
        }
        for (i = 0; op && i < MAX_TRAY; ++i)
            if (tray_icons[i].id == wp)
            {
                char data[80];
                if (!strcmp(op, "context"))
                {
                    tray_icons[i].menu_pending = 1;
                    tray_icons[i].menu_point = pt;
                }
                snprintf(data, sizeof(data), "%s %u %ld %ld\n", op, tray_icons[i].id, pt.x, pt.y);
                write_file_command(data, L"tray");
                break;
            }
        return 0;
    }
    if (msg == taskbar_created && msg)
    {
        /* A restarted shell has an empty notification area. */
        unsigned i;
        for (i = 0; i < MAX_TRAY; ++i) tray_icons[i].added = 0;
        dirty = TRUE;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void tray_start(void)
{
    WNDCLASSW cls = {0};
    WCHAR path[MAX_PATH + 32];
    char size[16];
    FILE *file;
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    cls.lpfnWndProc = tray_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"Win4WineTray";
    if (!RegisterClassW(&cls)) return;
    tray_window = CreateWindowExW(WS_EX_TOOLWINDOW, L"Win4WineTray", L"", WS_POPUP, 0, 0, 0, 0,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);
    /* The tray bridge renders the images at the notification area's icon size. */
    swprintf(path, MAX_PATH + 32, L"%ls\\tray-size.tmp", directory);
    snprintf(size, sizeof(size), "%d\n", GetSystemMetrics(SM_CXSMICON));
    if ((file = _wfopen(path, L"wb")))
    {
        WCHAR target[MAX_PATH + 32];
        fputs(size, file);
        fclose(file);
        swprintf(target, MAX_PATH + 32, L"%ls\\tray-size", directory);
        if (!MoveFileExW(path, target, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(path);
    }
}

/* Linux notifications. session/notify.c owns org.freedesktop.Notifications
 * and writes notify.tsv, one line per notification:
 * "ID TAB SEQ TAB TIMEOUT TAB FLAGS TAB PID TAB APP TAB TITLE TAB BODY TAB DESKTOP",
 * where FLAGS has any of a (actions), e (error), l (low urgency), s (silent).
 * A notification whose process (or Id/IconName) matches a tray item is shown
 * on that item's icon; otherwise a temporary notification-area icon uses the
 * application icon. Windows 7 gets its large balloon icon through
 * NIIF_LARGE_ICON. Clicks go back as *.notify files. */
#define MAX_NOTICES 32
#define MAX_NOTICE_ACTIONS 8
#define NOTICE_CALLBACK (WM_APP + 0x11)
#define NOTICE_ADVANCE (WM_APP + 0x12)
#define NOTICE_RETRY_TIMER 0x574f
#define NOTICE_TIMEOUT_TIMER 0x5750
#define NOTICE_CLICK_TIMER 0x5751
#define NOTICE_ID 0x4e54
#define NOTICE_ACTIONS 0x01
#define NOTICE_ERROR 0x02
#define NOTICE_LOW 0x04
#define NOTICE_SILENT 0x08

struct notice_action
{
    WCHAR label[128];
};

struct notice
{
    unsigned id, seq, shown_seq;
    int active, seen, current, done, tied;
    int up; /* the shell has said that this balloon is on the screen, */
    DWORD up_time; /* and when */
    int waiting; /* critical: its balloon has ended, but nobody has closed it */
    unsigned line;
    DWORD timeout, flags;
    unsigned pid;
    HICON icon, retired;
    HICON image, retired_image;
    FILETIME icon_time, image_time;
    DWORD icon_size, image_size;
    HWND owner; /* the notification area icon the balloon belongs to */
    UINT owner_id;
    unsigned action_seq, action_count;
    struct notice_action actions[MAX_NOTICE_ACTIONS];
    WCHAR app[128], title[128], body[256], tip[256], desktop[128];
};

static struct notice notices[MAX_NOTICES];
static HWND notice_window;
static int notice_added;
static int notice_hiding;
static unsigned notice_menu_open; /* the ID of the notification whose menu is open */
static int notice_win7;
static struct { unsigned id, seq, owner_id; int pending; } notice_click;

static struct notice *notice_find(unsigned id)
{
    unsigned i;
    for (i = 0; i < MAX_NOTICES; ++i)
        if (notices[i].active && notices[i].id == id) return &notices[i];
    return NULL;
}

static struct notice *notice_current(void)
{
    unsigned i;
    for (i = 0; i < MAX_NOTICES; ++i)
        if (notices[i].active && notices[i].current) return &notices[i];
    return NULL;
}

static void notice_cancel_pending_click(UINT owner_id)
{
    if (notice_click.pending && notice_click.owner_id == owner_id)
    {
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
    }
}

static int notice_consume_pending_click(UINT owner_id)
{
    struct notice *n;
    char data[80];
    if (!notice_click.pending || notice_click.owner_id != owner_id) return 0;
    KillTimer(notice_window, NOTICE_CLICK_TIMER);
    notice_click.pending = 0;
    n = notice_find(notice_click.id);
    if (!n || n->done || n->seq != notice_click.seq || !n->current) return 1;
    snprintf(data, sizeof(data), "click %u %u\n", n->id, n->seq);
    write_file_command(data, L"notify");
    n->done = 1;
    PostMessageW(notice_window, NOTICE_ADVANCE, 0, 0);
    return 1;
}

static void notice_release(struct notice *notice)
{
    if (notice->icon) DestroyIcon(notice->icon);
    if (notice->retired) DestroyIcon(notice->retired);
    if (notice->image) DestroyIcon(notice->image);
    if (notice->retired_image) DestroyIcon(notice->retired_image);
    memset(notice, 0, sizeof(*notice));
}

static void notice_load(unsigned id, const WCHAR *suffix, HICON *icon, HICON *retired, FILETIME *time, DWORD *size)
{
    WCHAR path[MAX_PATH + 40];
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    HICON loaded = NULL;
    int present;
    swprintf(path, MAX_PATH + 40, L"%ls\\notify-%u%ls.argb", directory, id, suffix);
    present = GetFileAttributesExW(path, GetFileExInfoStandard, &attrs) &&
              !(attrs.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
              !attrs.nFileSizeHigh && attrs.nFileSizeLow <= 12 + 256 * 256 * 4;
    if (present && (!*icon || CompareFileTime(&attrs.ftLastWriteTime, time) || attrs.nFileSizeLow != *size))
    {
        if (!(loaded = read_icon(path, attrs.nFileSizeLow))) return;
        if (*retired) DestroyIcon(*retired);
        *retired = *icon;
        *icon = loaded;
        *time = attrs.ftLastWriteTime;
        *size = attrs.nFileSizeLow;
    }
    else if (!present && *icon)
    {
        if (*retired) DestroyIcon(*retired);
        *retired = *icon;
        *icon = NULL;
    }
}

static void notice_icon(struct notice *notice)
{
    notice_load(notice->id, L"", &notice->icon, &notice->retired, &notice->icon_time, &notice->icon_size);
}

static void notice_image(struct notice *notice)
{
    notice_load(notice->id, L"-image", &notice->image, &notice->retired_image, &notice->image_time,
                &notice->image_size);
}

static void notice_actions(struct notice *notice)
{
    WCHAR path[MAX_PATH + 40], raw[128], escaped[128];
    char line[1024];
    unsigned seq, index;
    FILE *file;
    if (notice->action_seq == notice->seq) return;
    notice->action_count = 0;
    notice->action_seq = notice->seq;
    if (!(notice->flags & NOTICE_ACTIONS)) return;
    swprintf(path, MAX_PATH + 40, L"%ls\\notify-%u.actions", directory, notice->id);
    if (!(file = _wfopen(path, L"rb"))) return;
    if (!fgets(line, sizeof(line), file) || sscanf(line, "%u", &seq) != 1 || seq != notice->seq)
    {
        fclose(file);
        return;
    }
    while (notice->action_count < MAX_NOTICE_ACTIONS && fgets(line, sizeof(line), file))
    {
        int offset = 0, i = 0, j = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (sscanf(line, "%u\t%n", &index, &offset) != 1) continue;
        if (!offset) offset = strlen(line);
        utf8_to_wchar(line + offset, raw, ARRAYSIZE(raw)); if (!raw[0] && line[offset]) continue;
        /* '&' is a mnemonic in a Win32 menu. */
        while (raw[i] && j < (int)ARRAYSIZE(escaped) - 1)
        {
            if (raw[i] == L'&' && j < (int)ARRAYSIZE(escaped) - 2) escaped[j++] = L'&';
            escaped[j++] = raw[i++];
        }
        escaped[j] = 0;
        wcscpy(notice->actions[notice->action_count++].label, escaped);
    }
    fclose(file);
}

static const WCHAR *wcsistr(const WCHAR *hay, const WCHAR *needle)
{
    if (!*needle) return hay;
    for (; *hay; ++hay)
    {
        const WCHAR *h = hay, *n = needle;
        while (*h && *n && towlower(*h) == towlower(*n))
        {
            ++h;
            ++n;
        }
        if (!*n) return hay;
    }
    return NULL;
}

/* The tray icon of the application that sent this notification. The process
 * is the surest match; an application's tray item and its notifications often
 * come from different connections in the same process. The item's Id and
 * IconName, and the tooltip, are the fallback for helper processes. */
static struct tray_icon *notice_tray(struct notice *notice)
{
    unsigned i;
    WCHAR desktop[128];
    lstrcpynW(desktop, notice->desktop, ARRAYSIZE(desktop));
    {
        size_t length = wcslen(desktop), suffix = wcslen(L".desktop");
        if (length > suffix && !wcsicmp(desktop + length - suffix, L".desktop")) desktop[length - suffix] = 0;
    }
    for (i = 0; i < MAX_TRAY; ++i)
        if (tray_icons[i].id && tray_icons[i].added && notice->pid && tray_icons[i].pid == notice->pid)
            return &tray_icons[i];
    for (i = 0; i < MAX_TRAY; ++i)
    {
        if (!tray_icons[i].id || !tray_icons[i].added) continue;
        if (*desktop && (!wcsicmp(desktop, tray_icons[i].app_id) || !wcsicmp(desktop, tray_icons[i].icon_name)))
            return &tray_icons[i];
        if (*notice->app && wcsicmp(notice->app, L"Notification") &&
            (!wcsicmp(notice->app, tray_icons[i].app_id) || !wcsicmp(notice->app, tray_icons[i].icon_name) ||
             wcsistr(tray_icons[i].tip, notice->app)))
            return &tray_icons[i];
    }
    return NULL;
}

/* The shell should end the balloon itself; this timer keeps a missing callback
 * from stopping the queue. */
static void notice_start_timeout(struct notice *notice)
{
    UINT timeout = notice->timeout ? (notice->timeout < 10000 ? 10000 :
                                     notice->timeout > 30000 ? 30000 : notice->timeout) : 30000;
    SetTimer(notice_window, NOTICE_TIMEOUT_TIMER, timeout + 2000, NULL);
}

static void notice_dismiss(struct notice *notice)
{
    NOTIFYICONDATAW data = {0};
    KillTimer(notice_window, NOTICE_TIMEOUT_TIMER);
    if (notice_click.pending && notice_click.id == notice->id && notice_click.seq == notice->seq)
    {
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
    }
    if (!notice->tied)
    {
        notice_remove_icon();
        return;
    }
    data.cbSize = notice_win7 ? sizeof(data) : NOTIFYICONDATAW_V3_SIZE;
    data.hWnd = notice->owner;
    data.uID = notice->owner_id;
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_NONE;
    notice_hiding = 1;
    Shell_NotifyIconW(NIM_MODIFY, &data);
    notice_hiding = 0;
}

static void notice_balloon(UINT owner_id, UINT event)
{
    struct notice *notice;
    char data[80];
    if (notice_hiding || notice_menu_open || !(notice = notice_current()) || notice->owner_id != owner_id || notice->done) return;
    /* Windows 7 tells the end of a balloon taken away with its icon later, when
     * the next one, with the same icon ID, is already current: an end before
     * this balloon's NIN_BALLOONSHOW is the previous one's. */
    if ((event == NIN_BALLOONHIDE || event == NIN_BALLOONTIMEOUT) && !notice->up) return;
    /* The balloon's close button gives NIN_BALLOONTIMEOUT too. A balloon left
     * alone stays for 9 seconds or more, so an earlier end is the user's. */
    if (event == NIN_BALLOONTIMEOUT && GetTickCount() - notice->up_time < 8000) event = NIN_BALLOONHIDE;
    switch (event)
    {
    case NIN_BALLOONSHOW:
        notice->up = 1;
        notice->up_time = GetTickCount();
        break;
    case NIN_BALLOONUSERCLICK:
        /* XP sends NIN_BALLOONUSERCLICK before WM_RBUTTONUP for a right-click
         * on the balloon. Wait briefly so a right-click can open the menu. */
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.id = notice->id;
        notice_click.seq = notice->seq;
        notice_click.owner_id = owner_id;
        notice_click.pending = 1;
        SetTimer(notice_window, NOTICE_CLICK_TIMER, 350, NULL);
        break;
    case NIN_BALLOONTIMEOUT:
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
        KillTimer(notice_window, NOTICE_TIMEOUT_TIMER);
        if (notice->flags & NOTICE_ERROR)
        {
            /* Critical: it does not expire. Its icon stays, but gives way to
             * the notifications behind it, and comes back after them. */
            notice->waiting = 1;
            notice_show_next();
            break;
        }
        if (notice->timeout)
        {
            snprintf(data, sizeof(data), "closed %u %u 1\n", notice->id, notice->seq);
            write_file_command(data, L"notify");
        }
        notice->done = 1;
        PostMessageW(notice_window, NOTICE_ADVANCE, 0, 0);
        break;
    case NIN_BALLOONHIDE:
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
        snprintf(data, sizeof(data), "closed %u %u 2\n", notice->id, notice->seq);
        write_file_command(data, L"notify");
        notice->done = 1;
        PostMessageW(notice_window, NOTICE_ADVANCE, 0, 0);
        break;
    }
}

static void notice_tray_removed(unsigned id)
{
    struct notice *notice = notice_current();
    if (!notice || !notice->tied || notice->owner_id != id) return;
    notice->tied = 0;
    notice->current = 0;
    notice->done = 1;
    notice->owner = NULL;
    notice->owner_id = 0;
    notice_remove_icon();
    notice_show_next();
}

static void notice_remove_icon(void)
{
    NOTIFYICONDATAW data = {0};
    if (!notice_added) return;
    data.cbSize = NOTIFYICONDATAW_V3_SIZE;
    data.hWnd = notice_window;
    data.uID = NOTICE_ID;
    notice_hiding = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    notice_hiding = 0;
    notice_added = 0;
}

static void notice_show(struct notice *notice)
{
    NOTIFYICONDATAW data = {0};
    struct tray_icon *tied;
    notice_icon(notice);
    notice_image(notice);
    notice_actions(notice);
    notice->up = 0;
    tied = notice_tray(notice);
    if (tied)
    {
        notice->tied = 1;
        notice->owner = tray_window;
        notice->owner_id = tied->id;
        notice_remove_icon();
        data.cbSize = notice_win7 ? sizeof(data) : NOTIFYICONDATAW_V3_SIZE;
        data.hWnd = tray_window;
        data.uID = tied->id;
        data.uFlags = NIF_INFO;
        data.uCallbackMessage = TRAY_CALLBACK;
        data.hIcon = tied->icon ? tied->icon : default_icon;
    }
    else
    {
        notice->tied = 0;
        notice->owner = notice_window;
        notice->owner_id = NOTICE_ID;
        notice_remove_icon();
        if (*notice->title && *notice->app)
            swprintf(notice->tip, ARRAYSIZE(notice->tip), L"%ls - %ls", notice->app, notice->title);
        else
            lstrcpynW(notice->tip, *notice->title ? notice->title : notice->app, ARRAYSIZE(notice->tip));
        data.cbSize = notice_win7 ? sizeof(data) : NOTIFYICONDATAW_V3_SIZE;
        data.hWnd = notice_window;
        data.uID = NOTICE_ID;
        data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        data.uCallbackMessage = NOTICE_CALLBACK;
        data.hIcon = notice->icon ? notice->icon : default_icon;
        lstrcpynW(data.szTip, notice->tip, ARRAYSIZE(data.szTip));
        if (!Shell_NotifyIconW(NIM_ADD, &data))
        {
            /* The shell's taskbar may still be starting; TaskbarCreated or the
             * retry timer brings the notification then. */
            SetTimer(notice_window, NOTICE_RETRY_TIMER, 1000, NULL);
            return;
        }
        notice_added = 1;
        data.uFlags |= NIF_INFO;
    }
    if (notice_win7)
    {
        /* Windows 7 shows a large picture in the balloon, apart from the
         * notification area's small icon. */
        data.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
        data.hBalloonIcon = notice->image ? notice->image :
                            notice->icon ? notice->icon : tied && tied->icon ? tied->icon : default_icon;
        if (notice->flags & NOTICE_SILENT) data.dwInfoFlags |= NIIF_NOSOUND;
    }
    else
    {
        data.dwInfoFlags = notice->flags & NOTICE_ERROR ? NIIF_ERROR :
                           notice->flags & NOTICE_LOW ? NIIF_NONE : NIIF_INFO;
        if (notice->flags & NOTICE_SILENT) data.dwInfoFlags |= NIIF_NOSOUND;
    }
    /* XP's balloon stays between 10 and 30 seconds whatever it is asked. */
    data.uTimeout = notice->timeout ? (notice->timeout < 10000 ? 10000 :
                                       notice->timeout > 30000 ? 30000 : notice->timeout) : 30000;
    lstrcpynW(data.szInfoTitle, notice->title, ARRAYSIZE(data.szInfoTitle));
    lstrcpynW(data.szInfo, notice->body, ARRAYSIZE(data.szInfo));
    notice->current = 1;
    notice->done = 0;
    notice->waiting = 0;
    if (!Shell_NotifyIconW(NIM_MODIFY, &data))
        fprintf(stderr, "Shell_NotifyIcon balloon for notice %u failed\n", notice->id);
    notice->shown_seq = notice->seq;
    {
        char cmd[80];
        /* Tell the notification host when the real timeout starts. */
        snprintf(cmd, sizeof(cmd), "shown %u %u\n", notice->id, notice->seq);
        write_file_command(cmd, L"notify");
    }
    notice_start_timeout(notice);
}

static void notice_show_next(void)
{
    struct notice *best = NULL;
    unsigned i;
    struct notice *current = notice_current();
    if (notice_menu_open || (current && !current->waiting)) return;
    for (i = 0; i < MAX_NOTICES; ++i)
    {
        struct notice *n = &notices[i];
        if (!n->active || n->done || (current && n->waiting)) continue;
        if (!best || n->waiting < best->waiting || (n->waiting == best->waiting && n->line < best->line)) best = n;
    }
    if (current)
    {
        if (!best) return;
        notice_dismiss(current);
        current->current = 0;
        current->tied = 0;
        current->owner = NULL;
        current->owner_id = 0;
    }
    if (best) notice_show(best);
    else notice_remove_icon();
}

static void notice_advance(void)
{
    unsigned i;
    KillTimer(notice_window, NOTICE_TIMEOUT_TIMER);
    KillTimer(notice_window, NOTICE_CLICK_TIMER);
    notice_click.pending = 0;
    for (i = 0; i < MAX_NOTICES; ++i)
        if (notices[i].active && notices[i].current)
        {
            notice_dismiss(&notices[i]);
            notices[i].current = 0;
            notices[i].done = 1;
            notices[i].tied = 0;
            notices[i].owner = NULL;
            notices[i].owner_id = 0;
        }
    notice_remove_icon();
    notice_show_next();
}

static void notice_menu(struct notice *notice)
{
    HMENU menu;
    POINT point;
    char data[96];
    unsigned i, id = notice->id, seq = notice->seq;
    int chosen;
    if (notice->done) return;
    notice_actions(notice);
    if (!notice->action_count)
    {
        snprintf(data, sizeof(data), "closed %u %u 2\n", notice->id, notice->seq);
        write_file_command(data, L"notify");
        notice->done = 1;
        PostMessageW(notice_window, NOTICE_ADVANCE, 0, 0);
        return;
    }
    menu = CreatePopupMenu();
    if (!menu) return;
    for (i = 0; i < notice->action_count; ++i) AppendMenuW(menu, MF_STRING, i + 1, notice->actions[i].label);
    GetCursorPos(&point);
    /* Neither timeout may close the notification while the menu is open: ours,
     * and the notification host's. */
    KillTimer(notice_window, NOTICE_TIMEOUT_TIMER);
    KillTimer(notice_window, NOTICE_CLICK_TIMER);
    notice_click.pending = 0;
    snprintf(data, sizeof(data), "menu %u %u\n", id, seq);
    write_file_command(data, L"notify");
    SetForegroundWindow(notice_window);
    notice_menu_open = id;
    chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, point.x, point.y, notice_window,
                              NULL);
    notice_menu_open = 0;
    PostMessageW(notice_window, WM_NULL, 0, 0);
    DestroyMenu(menu);
    /* Its program may have closed or replaced it meanwhile, and another
     * notification may have its place in the list. */
    notice = notice_find(id);
    if (!notice || notice->seq != seq || !notice->current || notice->done)
    {
        notice_show_next();
        return;
    }
    if (chosen > 0 && (unsigned)chosen <= notice->action_count)
    {
        snprintf(data, sizeof(data), "action %u %u %d\n", id, seq, chosen - 1);
        write_file_command(data, L"notify");
        notice->done = 1;
        PostMessageW(notice_window, NOTICE_ADVANCE, 0, 0);
        return;
    }
    /* No action was chosen: the timeouts start again. */
    snprintf(data, sizeof(data), "shown %u %u\n", id, seq);
    write_file_command(data, L"notify");
    if (!notice->waiting) notice_start_timeout(notice);
    notice_show_next();
}

static int notice_fields(char *line, char **field, int count)
{
    char *start = line;
    int i;
    for (i = 0; i < count; ++i)
    {
        char *tab;
        if (i == count - 1)
        {
            field[i] = start;
            return 1;
        }
        if (!(tab = strchr(start, '\t'))) return 0;
        *tab = 0;
        field[i] = start;
        start = tab + 1;
    }
    return 1;
}

static void notice_sync(void)
{
    WCHAR path[MAX_PATH + 32];
    char line[4096];
    FILE *file;
    unsigned i, number = 0;
    if (!notice_window) return;
    for (i = 0; i < MAX_NOTICES; ++i) notices[i].seen = 0;
    swprintf(path, MAX_PATH + 32, L"%ls\\notify.tsv", directory);
    if ((file = _wfopen(path, L"rb")))
    {
        while (fgets(line, sizeof(line), file) && number < MAX_NOTICES)
        {
            char *field[9], *end;
            unsigned id, seq, pid;
            unsigned long timeout;
            struct notice *notice = NULL;
            line[strcspn(line, "\r\n")] = 0;
            /* ID, SEQ, TIMEOUT, FLAGS, PID, APP, TITLE, BODY, DESKTOP.
             * FLAGS and DESKTOP may be empty, so the fields are split rather
             * than read with sscanf. */
            if (!notice_fields(line, field, 9)) continue;
            id = strtoul(field[0], &end, 10);
            if (end == field[0] || *end || !id) continue;
            seq = strtoul(field[1], &end, 10);
            if (end == field[1] || *end) continue;
            timeout = strtoul(field[2], &end, 10);
            if (end == field[2] || *end) continue;
            pid = strtoul(field[4], &end, 10);
            if (end == field[4] || *end) pid = 0;
            if (!(notice = notice_find(id)))
                for (i = 0; i < MAX_NOTICES && !notice; ++i)
                    if (!notices[i].active) notice = &notices[i];
            if (!notice) continue;
            if (!notice->active)
            {
                memset(notice, 0, sizeof(*notice));
                notice->id = id;
                notice->active = 1;
            }
            notice->seen = 1;
            notice->line = number++;
            if (notice->seq != seq)
            {
                if (notice->current)
                {
                    notice_dismiss(notice);
                    notice->current = 0;
                }
                if (notice_menu_open == id) EndMenu();
                notice->seq = seq;
                notice->done = 0;
                notice->waiting = 0;
                notice->tied = 0;
                notice->owner = NULL;
                notice->owner_id = 0;
                notice->pid = pid;
                notice->timeout = (DWORD)timeout;
                notice->flags = 0;
                if (strchr(field[3], 'a')) notice->flags |= NOTICE_ACTIONS;
                if (strchr(field[3], 'e')) notice->flags |= NOTICE_ERROR;
                if (strchr(field[3], 'l')) notice->flags |= NOTICE_LOW;
                if (strchr(field[3], 's')) notice->flags |= NOTICE_SILENT;
                utf8_to_wchar(field[5], notice->app, ARRAYSIZE(notice->app));
                utf8_to_wchar(field[6], notice->title, ARRAYSIZE(notice->title));
                utf8_to_wchar(field[7], notice->body, ARRAYSIZE(notice->body));
                utf8_to_wchar(field[8], notice->desktop, ARRAYSIZE(notice->desktop));
                notice->action_seq = 0;
                notice->icon_size = 0;
                notice->image_size = 0;
            }
        }
        fclose(file);
    }
    for (i = 0; i < MAX_NOTICES; ++i)
    {
        if (!notices[i].active || notices[i].seen) continue;
        if (notice_menu_open == notices[i].id) EndMenu();
        if (notices[i].current)
        {
            notice_dismiss(&notices[i]);
            notices[i].current = 0;
        }
        notice_release(&notices[i]);
    }
    notice_show_next();
}

static LRESULT CALLBACK notice_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct notice *notice;
    if (msg == NOTICE_ADVANCE)
    {
        notice_advance();
        return 0;
    }
    if (msg == taskbar_created && msg)
    {
        /* A restarted shell has neither our icon nor its balloon. */
        notice_added = 0;
        KillTimer(notice_window, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
        for (unsigned i = 0; i < MAX_NOTICES; ++i)
            if (notices[i].active && notices[i].current)
            {
                notices[i].current = 0;
                notices[i].done = 0;
                notices[i].tied = 0;
                notices[i].owner = NULL;
                notices[i].owner_id = 0;
            }
        dirty = TRUE;
        return 0;
    }
    if (msg == WM_TIMER && wp == NOTICE_RETRY_TIMER)
    {
        KillTimer(hwnd, NOTICE_RETRY_TIMER);
        dirty = TRUE;
        return 0;
    }
    if (msg == WM_TIMER && wp == NOTICE_TIMEOUT_TIMER)
    {
        struct notice *current;
        KillTimer(hwnd, NOTICE_TIMEOUT_TIMER);
        if ((current = notice_current()) && !current->done)
        {
            current->up = 1; /* whether or not the shell said so */
            current->up_time = GetTickCount() - 30000;
            notice_balloon(current->owner_id, NIN_BALLOONTIMEOUT);
        }
        return 0;
    }
    if (msg == WM_TIMER && wp == NOTICE_CLICK_TIMER)
    {
        KillTimer(hwnd, NOTICE_CLICK_TIMER);
        if (notice_click.pending)
        {
            struct notice *n = notice_find(notice_click.id);
            notice_click.pending = 0;
            if (n && !n->done && n->seq == notice_click.seq && n->current)
            {
                char data[80];
                snprintf(data, sizeof(data), "click %u %u\n", n->id, n->seq);
                write_file_command(data, L"notify");
                n->done = 1;
                PostMessageW(hwnd, NOTICE_ADVANCE, 0, 0);
            }
        }
        return 0;
    }
    if (msg != NOTICE_CALLBACK || notice_hiding) return DefWindowProcW(hwnd, msg, wp, lp);
    if (notice_menu_open) return 0;
    if (LOWORD(lp) == NIN_BALLOONSHOW || LOWORD(lp) == NIN_BALLOONUSERCLICK || LOWORD(lp) == NIN_BALLOONTIMEOUT ||
        LOWORD(lp) == NIN_BALLOONHIDE)
    {
        notice_balloon(NOTICE_ID, LOWORD(lp));
        return 0;
    }
    if (!(notice = notice_current()) || notice->tied || notice->done) return 0;
    if (notice_click.pending && notice_click.id == notice->id && notice_click.seq == notice->seq &&
        LOWORD(lp) == WM_RBUTTONUP)
    {
        KillTimer(hwnd, NOTICE_CLICK_TIMER);
        notice_click.pending = 0;
        notice_menu(notice);
        return 0;
    }
    switch (LOWORD(lp))
    {
    case WM_LBUTTONUP:
    {
        char data[80];
        if (notice_click.pending && notice_click.id == notice->id && notice_click.seq == notice->seq)
        {
            KillTimer(hwnd, NOTICE_CLICK_TIMER);
            notice_click.pending = 0;
        }
        snprintf(data, sizeof(data), "click %u %u\n", notice->id, notice->seq);
        write_file_command(data, L"notify");
        notice->done = 1;
        PostMessageW(hwnd, NOTICE_ADVANCE, 0, 0);
        break;
    }
    case WM_RBUTTONUP:
        notice_menu(notice);
        break;
    }
    return 0;
}

static void notice_start(void)
{
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = notice_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"Win4WineNotice";
    if (!RegisterClassW(&cls)) return;
    notice_window = CreateWindowExW(WS_EX_TOOLWINDOW, L"Win4WineNotice", L"", WS_POPUP, 0, 0, 0, 0,
                                    NULL, NULL, GetModuleHandleW(NULL), NULL);
}

/* Window snapping (session.json "window_snap", on by default), as Windows 7 does:
 * Win+Left and Win+Right put the foreground window on half of its monitor's
 * work area, Win+Up maximizes it and Win+Down restores or minimizes it.
 * Dragging a caption to the left or right edge of the screen snaps the
 * window there, to the top edge maximizes it; an outline shows where.
 * Wine's move loop reports drags (Wine patch win32u-external-window-snap: EVENT_SYSTEM_MOVESIZESTART/END
 * and "Win4WineSizeMove") and gives a snapped window its size back when its
 * caption is dragged away ("Win4WineSnapRestore"), and restores a maximized
 * window dragged by its caption. Native clients' frames snap like Wine's
 * windows; the WM moves their clients after them.
 * In the Wayland session labwc drags windows, snaps them at the edges and
 * keeps which are snapped: Win+arrows ask it to snap or unsnap a window
 * ("snap HWND SIDE", "unsnap HWND"), tiled.tsv says which windows are, and
 * snapping.tsv where a dragged one would go, for this outline.
 * Also as Windows 7: Win+Shift+Up stretches a window to the work area's
 * height (Win+Shift+Down or Win+Down gives its height back), as does
 * dragging its top or bottom border to the work area's edge; Win+Shift+Left
 * and Right move it to the next monitor; Win+Home
 * or shaking a window by its caption minimizes all the other windows, and the
 * same again brings them back. The Windows 7 session has it all by default. */
#define SIZE_MOVE_ENDED     0x1000
#define SIZE_MOVE_MOVED     0x0100
#define SIZE_MOVE_CANCELLED 0x0200
enum snap_side { SNAP_NONE, SNAP_LEFT, SNAP_RIGHT, SNAP_TOP };
static struct snapped { HWND hwnd; enum snap_side side; RECT restore, rect; } snapped[MAX_SNAPPED];
static BOOL snap_enabled, snap_compositor;
static struct
{
    HWND hwnd, preview[4];  /* the outline's sides */
    BOOL snapped;  /* whether the window was snapped when its drag began */
    BOOL zoomed;   /* or maximized */
    RECT restore;  /* then its size and place to restore */
    RECT shown;
    UINT_PTR timer;
} snap_drag;
static struct { HWND hwnd; enum snap_side side; HMONITOR monitor; BOOL known; RECT restore; int tries; UINT_PTR timer; } snap_pending;
/* Windows stretched to the work area's height: where they were before. */
static struct { HWND hwnd; RECT restore, rect; } stretched[MAX_SNAPPED];
/* A caption drag's turns, for a shake: the pointer going back and forth. */
static struct { int last_x, extreme_x, direction, turns; DWORD first_turn; BOOL done; } shake_track;
/* A top or bottom border's drag: the window's rectangle when it began. */
static struct { HWND hwnd; RECT start; } border_drag;

static BOOL snap_window(HWND hwnd)
{
    WCHAR name[80];
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if (!hwnd || !IsWindowVisible(hwnd) || (style & WS_CHILD) || (style & WS_CAPTION) != WS_CAPTION) return FALSE;
    GetClassNameW(hwnd, name, 80);
    return wcsicmp(name, L"Progman") && wcsicmp(name, L"Shell_TrayWnd") && wcsicmp(name, L"WorkerW") &&
           wcsicmp(name, L"DV2ControlHost") && wcsicmp(name, L"Win4WineSwitch");
}

/* A native client's frame is maximized by the WM, and Win32 learns it later. */
static BOOL snap_zoomed(HWND hwnd)
{
    return IsZoomed(hwnd) || GetPropW(hwnd, L"Win4WineMaximized");
}

static RECT snap_box(HMONITOR monitor, enum snap_side side)
{
    MONITORINFO info = {.cbSize = sizeof(info)};
    RECT box;
    GetMonitorInfoW(monitor, &info);
    box = info.rcWork;
    if (side == SNAP_LEFT) box.right = box.left + (box.right - box.left) / 2;
    else if (side == SNAP_RIGHT) box.left = box.left + (box.right - box.left) / 2;
    return box;
}

/* labwc's word on a window (tiled.tsv): which half it is snapped to. */
static struct snapped *snap_tiled(HWND hwnd)
{
    static struct snapped entry;
    WCHAR path[MAX_PATH + 32];
    unsigned long window;
    int right;
    FILE *file;
    swprintf(path, MAX_PATH + 32, L"%ls\\tiled.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return NULL;
    memset(&entry, 0, sizeof(entry));
    while (fscanf(file, "%lx %d", &window, &right) == 2)
        if ((HWND)(ULONG_PTR)window == hwnd)
        {
            entry.hwnd = hwnd;
            entry.side = right ? SNAP_RIGHT : SNAP_LEFT;
        }
    fclose(file);
    return entry.hwnd ? &entry : NULL;
}

/* RESTORE: where unsnapping it puts it, if labwc does not know that yet. */
static void snap_command(const char *op, HWND hwnd, enum snap_side side, const RECT *restore)
{
    char data[160];
    if (side == SNAP_NONE) snprintf(data, sizeof(data), "%s %lx\n", op, (unsigned long)(ULONG_PTR)hwnd);
    else if (!restore) snprintf(data, sizeof(data), "%s %lx %d\n", op, (unsigned long)(ULONG_PTR)hwnd, side == SNAP_RIGHT);
    else snprintf(data, sizeof(data), "%s %lx %d %ld %ld %ld %ld\n", op, (unsigned long)(ULONG_PTR)hwnd,
                  side == SNAP_RIGHT, restore->left, restore->top, restore->right - restore->left,
                  restore->bottom - restore->top);
    write_command(data);
}

/* The entry of a window that is still where it was snapped. */
static struct snapped *snap_find(HWND hwnd)
{
    unsigned i;
    if (snap_compositor) return snap_tiled(hwnd);
    for (i = 0; i < MAX_SNAPPED; ++i)
    {
        RECT rect;
        if (!snapped[i].hwnd) continue;
        if (!IsWindow(snapped[i].hwnd)) { memset(&snapped[i], 0, sizeof(snapped[i])); continue; }
        if (snapped[i].hwnd != hwnd) continue;
        GetWindowRect(hwnd, &rect);
        /* A client with size increments may stop short of the box's far edges. */
        if (snap_zoomed(hwnd) || (rect.left == snapped[i].rect.left && rect.top == snapped[i].rect.top))
            return &snapped[i];
        RemovePropW(hwnd, L"Win4WineSnapRestore");
        memset(&snapped[i], 0, sizeof(snapped[i]));
        return NULL;
    }
    return NULL;
}

static void snap_forget(HWND hwnd)
{
    unsigned i;
    if (snap_compositor) return;
    RemovePropW(hwnd, L"Win4WineSnapRestore");
    for (i = 0; i < MAX_SNAPPED; ++i) if (snapped[i].hwnd == hwnd) memset(&snapped[i], 0, sizeof(snapped[i]));
}

static void snap_place(HWND hwnd, enum snap_side side, HMONITOR monitor, const RECT *restore)
{
    struct snapped *entry;
    RECT box = snap_box(monitor, side);
    unsigned i;
    if (snap_compositor)
    {
        /* labwc snaps it on its output, and keeps where it was. */
        snap_command("snap", hwnd, side, restore);
        return;
    }
    entry = snap_find(hwnd);
    if (!entry)
        for (i = 0; i < MAX_SNAPPED && !entry; ++i) if (!snapped[i].hwnd) entry = &snapped[i];
    if (!entry) return;
    entry->hwnd = hwnd;
    entry->side = side;
    entry->restore = *restore;
    entry->rect = box;
    SetPropW(hwnd, L"Win4WineSnapRestore", (HANDLE)(UINT_PTR)MAKELONG(restore->right - restore->left,
                                                                       restore->bottom - restore->top));
    SetWindowPos(hwnd, NULL, box.left, box.top, box.right - box.left, box.bottom - box.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

/* A maximized window is restored first; a native client's frame follows its
 * client's restore when the WM reports it. */
static void CALLBACK snap_pending_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    (void)hwnd; (void)msg; (void)time;
    if (id != snap_pending.timer) return;
    if (!IsWindow(snap_pending.hwnd) || (snap_zoomed(snap_pending.hwnd) && ++snap_pending.tries < 40)) return;
    KillTimer(NULL, snap_pending.timer);
    snap_pending.timer = 0;
    if (snap_zoomed(snap_pending.hwnd)) return;
    if (!snap_pending.known) GetWindowRect(snap_pending.hwnd, &snap_pending.restore);
    snap_place(snap_pending.hwnd, snap_pending.side, snap_pending.monitor, &snap_pending.restore);
}

static void snap_to(HWND hwnd, enum snap_side side, HMONITOR monitor)
{
    struct snapped *entry = snap_find(hwnd);
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    RECT restore;
    if (side == SNAP_TOP)
    {
        if ((style & WS_MAXIMIZEBOX) && !snap_zoomed(hwnd)) PostMessageW(hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
        return;
    }
    if (!(style & WS_THICKFRAME)) return;
    if (entry) restore = entry->restore;
    if (snap_zoomed(hwnd))
    {
        /* Wine gives other processes no normal position: the window's
         * restored rectangle is the place to restore it to later. */
        DWORD_PTR result;
        SendMessageTimeoutW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0, SMTO_ABORTIFHUNG, 1000, &result);
        if (snap_zoomed(hwnd))
        {
            if (snap_pending.timer) KillTimer(NULL, snap_pending.timer);
            snap_pending.hwnd = hwnd;
            snap_pending.side = side;
            snap_pending.monitor = monitor;
            snap_pending.known = entry != NULL;
            snap_pending.restore = restore;
            snap_pending.tries = 0;
            snap_pending.timer = SetTimer(NULL, 0, 50, snap_pending_timer);
            return;
        }
    }
    if (!entry) GetWindowRect(hwnd, &restore);
    snap_place(hwnd, side, monitor, &restore);
}

static void snap_unsnap(struct snapped *entry)
{
    HWND hwnd = entry->hwnd;
    RECT restore = entry->restore;
    if (snap_compositor)
    {
        snap_command("unsnap", hwnd, SNAP_NONE, NULL);
        return;
    }
    snap_forget(hwnd);
    SetWindowPos(hwnd, NULL, restore.left, restore.top, restore.right - restore.left,
                 restore.bottom - restore.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

/* The monitor beside this one, or NULL at the edge of the screen. */
static HMONITOR snap_neighbour(HMONITOR monitor, int direction)
{
    MONITORINFO info = {.cbSize = sizeof(info)};
    POINT pt;
    GetMonitorInfoW(monitor, &info);
    pt.x = direction < 0 ? info.rcMonitor.left - 1 : info.rcMonitor.right;
    pt.y = (info.rcMonitor.top + info.rcMonitor.bottom) / 2;
    return MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
}

/* The entry of a window still stretched to the work area's height. */
static unsigned stretched_find(HWND hwnd)
{
    unsigned i;
    for (i = 0; i < MAX_SNAPPED; ++i)
    {
        RECT rect;
        if (stretched[i].hwnd != hwnd) continue;
        GetWindowRect(hwnd, &rect);
        if (IsWindow(hwnd) && !snap_zoomed(hwnd) && EqualRect(&rect, &stretched[i].rect)) return i;
        RemovePropW(hwnd, L"Win4WineSnapRestore");
        memset(&stretched[i], 0, sizeof(stretched[i]));
        return MAX_SNAPPED;
    }
    return MAX_SNAPPED;
}

/* Windows 7's vertical maximizing: the work area's height, the same left and
 * width; again (or Win+Down) gives the height back. Dragging the caption
 * gives it back too (Wine patch win32u-external-window-snap, "Win4WineSnapRestore"). */
static void stretch_toggle(HWND hwnd, BOOL only_restore)
{
    MONITORINFO info = {.cbSize = sizeof(info)};
    unsigned i = stretched_find(hwnd);
    RECT rect;
    if (i < MAX_SNAPPED)
    {
        RECT restore = stretched[i].restore;
        RemovePropW(hwnd, L"Win4WineSnapRestore");
        memset(&stretched[i], 0, sizeof(stretched[i]));
        GetWindowRect(hwnd, &rect);
        SetWindowPos(hwnd, NULL, rect.left, restore.top, rect.right - rect.left, restore.bottom - restore.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        return;
    }
    if (only_restore || snap_zoomed(hwnd) || !(GetWindowLongW(hwnd, GWL_STYLE) & WS_THICKFRAME)) return;
    for (i = 0; i < MAX_SNAPPED && stretched[i].hwnd; ++i) ;
    if (i == MAX_SNAPPED) return;
    GetWindowRect(hwnd, &rect);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
    snap_forget(hwnd);
    stretched[i].hwnd = hwnd;
    stretched[i].restore = rect;
    SetRect(&stretched[i].rect, rect.left, info.rcWork.top, rect.right, info.rcWork.bottom);
    SetPropW(hwnd, L"Win4WineSnapRestore", (HANDLE)(UINT_PTR)MAKELONG(rect.right - rect.left, rect.bottom - rect.top));
    SetWindowPos(hwnd, NULL, rect.left, info.rcWork.top, rect.right - rect.left, info.rcWork.bottom - info.rcWork.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

/* A maximized native client on its way to another monitor: the WM restores
 * it, its frame moves with it, and the WM maximizes it there. */
static struct { HWND hwnd; HMONITOR from, to; BOOL moved; int tries; UINT_PTR timer; } monitor_move;

static void place_on_monitor(HWND hwnd, HMONITOR monitor, HMONITOR next)
{
    MONITORINFO from = {.cbSize = sizeof(from)}, to = {.cbSize = sizeof(to)};
    RECT rect;
    GetMonitorInfoW(monitor, &from);
    GetMonitorInfoW(next, &to);
    GetWindowRect(hwnd, &rect);
    OffsetRect(&rect, to.rcWork.left - from.rcWork.left, to.rcWork.top - from.rcWork.top);
    if (rect.right > to.rcWork.right) OffsetRect(&rect, to.rcWork.right - rect.right, 0);
    if (rect.left < to.rcWork.left) OffsetRect(&rect, to.rcWork.left - rect.left, 0);
    if (rect.bottom > to.rcWork.bottom) OffsetRect(&rect, 0, to.rcWork.bottom - rect.bottom);
    if (rect.top < to.rcWork.top) OffsetRect(&rect, 0, to.rcWork.top - rect.top);
    SetWindowPos(hwnd, NULL, rect.left, rect.top, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void CALLBACK monitor_move_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    const struct client *c = NULL;
    BOOL wait;
    unsigned i;
    (void)hwnd; (void)msg; (void)time;
    if (id != monitor_move.timer) return;
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && clients[i].hwnd == monitor_move.hwnd) c = &clients[i];
    /* first until it is restored, then until its client has followed it */
    wait = c && (snap_zoomed(c->hwnd) || !frame_at_client(c));
    if (wait && ++monitor_move.tries < 40) return;
    if (!wait && c && !monitor_move.moved)
    {
        place_on_monitor(c->hwnd, monitor_move.from, monitor_move.to);
        monitor_move.moved = TRUE;
        monitor_move.tries = 0;
        return;
    }
    KillTimer(NULL, monitor_move.timer);
    monitor_move.timer = 0;
    if (c && monitor_move.moved) PostMessageW(c->hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
}

/* Win+Shift+Left/Right: the same place on the next monitor, maximized if it was. */
static void move_to_monitor(HWND hwnd, int direction)
{
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), next = snap_neighbour(monitor, direction);
    BOOL zoomed = snap_zoomed(hwnd);
    DWORD_PTR result;
    if (!next || (monitor_move.timer && monitor_move.hwnd == hwnd)) return;
    snap_forget(hwnd);
    if (zoomed) SendMessageTimeoutW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0, SMTO_ABORTIFHUNG, 1000, &result);
    if (zoomed && snap_zoomed(hwnd))
    {
        if (monitor_move.timer) KillTimer(NULL, monitor_move.timer);
        monitor_move.hwnd = hwnd;
        monitor_move.from = monitor;
        monitor_move.to = next;
        monitor_move.moved = FALSE;
        monitor_move.tries = 0;
        monitor_move.timer = SetTimer(NULL, 0, 50, monitor_move_timer);
        return;
    }
    place_on_monitor(hwnd, monitor, next);
    if (zoomed) PostMessageW(hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
}

/* The window manager raises a window it maps again: the kept one goes back
 * on top once the others are restored. */
static HWND shake_raise;
static void CALLBACK shake_raise_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    (void)hwnd; (void)msg; (void)time;
    KillTimer(NULL, id);
    if (IsWindow(shake_raise)) SetForegroundWindow(shake_raise);
    shake_raise = NULL;
}

static BOOL CALLBACK shake_each(HWND hwnd, LPARAM keep)
{
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    if (hwnd == (HWND)keep || !snap_window(hwnd) || IsIconic(hwnd) || !(style & WS_MINIMIZEBOX) ||
        GetWindow(hwnd, GW_OWNER) || shaken.count == MAX_SNAPPED)
        return TRUE;
    shaken.hwnd[shaken.count++] = hwnd;
    PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    return TRUE;
}

/* Win+Home and Aero Shake: minimize every other window; the same with the
 * same window brings back those it minimized. */
static void shake(HWND hwnd)
{
    unsigned i;
    if (shaken.kept == hwnd && shaken.count)
    {
        for (i = shaken.count; i-- > 0;)
            if (IsWindow(shaken.hwnd[i]) && IsIconic(shaken.hwnd[i]))
                ShowWindowAsync(shaken.hwnd[i], SW_SHOWNOACTIVATE);
        shaken.count = 0;
        shaken.kept = NULL;
        shake_raise = hwnd;
        SetTimer(NULL, 0, 300, shake_raise_timer);
        return;
    }
    shaken.count = 0;
    shaken.kept = hwnd;
    shake_suppress_until = GetTickCount() + 2000;
    EnumWindows(shake_each, (LPARAM)hwnd);
}

static void snap_hotkey(UINT vk, UINT modifiers)
{
    HWND hwnd = GetForegroundWindow();
    struct snapped *entry;
    HMONITOR monitor, next;
    LONG style;
    unsigned i;
    /* A native client with X focus is the foreground, as for the taskbar. */
    for (i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].xid && clients[i].active && !clients[i].hidden) hwnd = clients[i].hwnd;
    if (hwnd) hwnd = GetAncestor(hwnd, GA_ROOT);
    if (!snap_window(hwnd) || IsIconic(hwnd)) return;
    if (vk == VK_HOME) { shake(hwnd); return; }
    if (modifiers & MOD_SHIFT)
    {
        if (vk == VK_UP) stretch_toggle(hwnd, stretched_find(hwnd) < MAX_SNAPPED || snap_find(hwnd));
        else if (vk == VK_DOWN) stretch_toggle(hwnd, TRUE);
        else move_to_monitor(hwnd, vk == VK_LEFT ? -1 : 1);
        return;
    }
    style = GetWindowLongW(hwnd, GWL_STYLE);
    entry = snap_find(hwnd);
    monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    switch (vk)
    {
    case VK_LEFT:
    case VK_RIGHT:
    {
        enum snap_side side = vk == VK_LEFT ? SNAP_LEFT : SNAP_RIGHT, other = vk == VK_LEFT ? SNAP_RIGHT : SNAP_LEFT;
        if (entry && entry->side == other && !snap_zoomed(hwnd)) snap_unsnap(entry);
        else if (entry && entry->side == side && !snap_zoomed(hwnd))
        {
            /* On to the next monitor's near half; labwc does that itself. */
            if (snap_compositor) snap_command("snap", hwnd, side, NULL);
            else if ((next = snap_neighbour(monitor, vk == VK_LEFT ? -1 : 1))) snap_to(hwnd, other, next);
        }
        else snap_to(hwnd, side, monitor);
        break;
    }
    case VK_UP:
        if (stretched_find(hwnd) < MAX_SNAPPED) stretch_toggle(hwnd, TRUE);
        snap_to(hwnd, SNAP_TOP, monitor);
        break;
    case VK_DOWN:
        if (snap_zoomed(hwnd)) PostMessageW(hwnd, WM_SYSCOMMAND, SC_RESTORE, 0);
        else if (stretched_find(hwnd) < MAX_SNAPPED) stretch_toggle(hwnd, TRUE);
        else if (entry) snap_unsnap(entry);
        else if (style & WS_MINIMIZEBOX) PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        break;
    }
}

/* Where a caption dragged to this point would snap. Only the outer edges of
 * the screen count, not the edges between two monitors. */
static enum snap_side snap_edge(HWND hwnd, POINT pt, HMONITOR *monitor)
{
    MONITORINFO info = {.cbSize = sizeof(info)};
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    POINT beyond = pt;
    *monitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(*monitor, &info);
    if (pt.y <= info.rcMonitor.top && (style & WS_MAXIMIZEBOX))
    {
        beyond.y = info.rcMonitor.top - 1;
        if (!MonitorFromPoint(beyond, MONITOR_DEFAULTTONULL)) return SNAP_TOP;
    }
    if (!(style & WS_THICKFRAME)) return SNAP_NONE;
    beyond = pt;
    if (pt.x <= info.rcMonitor.left)
    {
        beyond.x = info.rcMonitor.left - 1;
        if (!MonitorFromPoint(beyond, MONITOR_DEFAULTTONULL)) return SNAP_LEFT;
    }
    if (pt.x >= info.rcMonitor.right - 1)
    {
        beyond.x = info.rcMonitor.right;
        if (!MonitorFromPoint(beyond, MONITOR_DEFAULTTONULL)) return SNAP_RIGHT;
    }
    return SNAP_NONE;
}

/* The outline: a frame in the selection colour with XP's halftone, a little
 * inside the box so that it is never under the pointer at the edge. Its four
 * sides are windows of their own: Xwayland shows a window region's outside. */
static LRESULT CALLBACK snap_preview_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT)
    {
        static const WORD pattern[8] = {0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa, 0x55, 0xaa};
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        HBITMAP bitmap = CreateBitmap(8, 8, 1, 1, pattern);
        HBRUSH brush = CreatePatternBrush(bitmap);
        RECT rect, window;
        /* One pattern across the sides */
        GetWindowRect(hwnd, &window);
        SetBrushOrgEx(dc, -window.left & 7, -window.top & 7, NULL);
        GetClientRect(hwnd, &rect);
        SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHT));
        SetBkColor(dc, GetSysColor(COLOR_WINDOW));
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        DeleteObject(bitmap);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void snap_show_preview(const RECT *box)
{
    int thickness = max(4, GetSystemMetrics(SM_CXSIZEFRAME)), inset = 2 * thickness;
    RECT rect, sides[4];
    unsigned i;
    if (!box)
    {
        for (i = 0; i < ARRAYSIZE(snap_drag.preview); ++i)
            if (snap_drag.preview[i]) ShowWindow(snap_drag.preview[i], SW_HIDE);
        SetRectEmpty(&snap_drag.shown);
        return;
    }
    rect = *box;
    InflateRect(&rect, -inset, -inset);
    if (EqualRect(&rect, &snap_drag.shown)) return;
    snap_drag.shown = rect;
    SetRect(&sides[0], rect.left, rect.top, rect.right, rect.top + thickness);
    SetRect(&sides[1], rect.left, rect.bottom - thickness, rect.right, rect.bottom);
    SetRect(&sides[2], rect.left, rect.top + thickness, rect.left + thickness, rect.bottom - thickness);
    SetRect(&sides[3], rect.right - thickness, rect.top + thickness, rect.right, rect.bottom - thickness);
    for (i = 0; i < ARRAYSIZE(sides); ++i)
    {
        if (!snap_drag.preview[i])
            snap_drag.preview[i] = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                                                   L"Win4WineSnapPreview", L"", WS_POPUP, 0, 0, 0, 0,
                                                   NULL, NULL, GetModuleHandleW(NULL), NULL);
        if (!snap_drag.preview[i]) continue;
        SetWindowPos(snap_drag.preview[i], HWND_TOPMOST, sides[i].left, sides[i].top, sides[i].right - sides[i].left,
                     sides[i].bottom - sides[i].top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        /* Now: the proxy's own frames are dragged in a move loop of this thread. */
        RedrawWindow(snap_drag.preview[i], NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

/* Aero Shake: three turns of at least 24 pixels (at 96 DPI) within a second. */
static void shake_step(HWND hwnd, int x)
{
    int min = MulDiv(24, GetDpiForWindow(hwnd) ? GetDpiForWindow(hwnd) : 96, 96);
    int direction = x > shake_track.last_x ? 1 : x < shake_track.last_x ? -1 : 0;
    DWORD now = GetTickCount();
    if (shake_track.done || !direction) return;
    if (direction != shake_track.direction)
    {
        if (shake_track.direction && abs(shake_track.last_x - shake_track.extreme_x) >= min)
        {
            if (!shake_track.turns || now - shake_track.first_turn > 1000)
            {
                shake_track.turns = 0;
                shake_track.first_turn = now;
            }
            if (++shake_track.turns >= 3)
            {
                shake_track.done = TRUE;
                shake(hwnd);
            }
        }
        shake_track.extreme_x = shake_track.last_x;
        shake_track.direction = direction;
    }
    shake_track.last_x = x;
}

/* A top or bottom border dragged to the work area's edge: the window takes
 * the work area's height, and gives back its height from before the drag. */
static void border_drag_end(HWND hwnd, UINT hit)
{
    MONITORINFO info = {.cbSize = sizeof(info)};
    unsigned i;
    POINT pt;
    RECT rect;
    GetCursorPos(&pt);
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &info);
    if (hit == HTTOP ? pt.y > info.rcWork.top : pt.y < info.rcWork.bottom - 1) return;
    for (i = 0; i < MAX_SNAPPED && stretched[i].hwnd && stretched[i].hwnd != hwnd; ++i) ;
    if (i == MAX_SNAPPED) return;
    GetWindowRect(hwnd, &rect);
    stretched[i].hwnd = hwnd;
    stretched[i].restore = border_drag.start;
    SetRect(&stretched[i].rect, rect.left, info.rcWork.top, rect.right, info.rcWork.bottom);
    SetPropW(hwnd, L"Win4WineSnapRestore", (HANDLE)(UINT_PTR)MAKELONG(border_drag.start.right - border_drag.start.left,
                                                                       border_drag.start.bottom - border_drag.start.top));
    SetWindowPos(hwnd, NULL, rect.left, info.rcWork.top, rect.right - rect.left, info.rcWork.bottom - info.rcWork.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

static void snap_drag_end(void)
{
    if (snap_drag.timer) KillTimer(NULL, snap_drag.timer);
    snap_show_preview(NULL);
    snap_drag.timer = 0;
    snap_drag.hwnd = NULL;
}

/* The pointer, while a caption is dragged; timers run in the move loop too. */
static void CALLBACK snap_drag_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    UINT_PTR state;
    HMONITOR monitor;
    enum snap_side side;
    POINT pt;
    (void)hwnd; (void)msg; (void)time;
    if (id != snap_drag.timer) return;
    state = (UINT_PTR)GetPropW(snap_drag.hwnd, L"Win4WineSizeMove");
    if (!IsWindow(snap_drag.hwnd) || (state & SIZE_MOVE_ENDED) || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000))
    {
        /* EVENT_SYSTEM_MOVESIZEEND snaps; this only hides the outline. */
        snap_show_preview(NULL);
        return;
    }
    GetCursorPos(&pt);
    shake_step(snap_drag.hwnd, pt.x);
    side = snap_edge(snap_drag.hwnd, pt, &monitor);
    if (side == SNAP_NONE) snap_show_preview(NULL);
    else
    {
        RECT box = snap_box(monitor, side);
        snap_show_preview(&box);
    }
}

static void snap_move_size(DWORD event, HWND hwnd)
{
    UINT_PTR state = (UINT_PTR)GetPropW(hwnd, L"Win4WineSizeMove");
    if (event == EVENT_SYSTEM_MOVESIZESTART)
    {
        /* A drag that already ended was a click. */
        if (!(state & SIZE_MOVE_ENDED) && ((state & 0xff) == HTTOP || (state & 0xff) == HTBOTTOM) && snap_window(hwnd))
        {
            border_drag.hwnd = hwnd;
            GetWindowRect(hwnd, &border_drag.start);
            return;
        }
        if ((state & SIZE_MOVE_ENDED) || (state & 0xff) != HTCAPTION || !snap_window(hwnd)) return;
        struct snapped *entry = snap_find(hwnd);
        memset(&shake_track, 0, sizeof(shake_track));
        {
            POINT pt;
            GetCursorPos(&pt);
            shake_track.last_x = shake_track.extreme_x = pt.x;
        }
        snap_drag_end();
        snap_drag.hwnd = hwnd;
        snap_drag.snapped = entry != NULL;
        snap_drag.zoomed = snap_zoomed(hwnd);
        if (entry) snap_drag.restore = entry->restore;
        else GetWindowRect(hwnd, &snap_drag.restore);
        snap_drag.timer = SetTimer(NULL, 0, 30, snap_drag_timer);
        return;
    }
    if (!(state & SIZE_MOVE_ENDED)) return;
    RemovePropW(hwnd, L"Win4WineSizeMove");
    if ((state & 0xff) != HTCAPTION)
    {
        /* Resizing a snapped window keeps its new size. */
        if (state & SIZE_MOVE_MOVED) snap_forget(hwnd);
        if (hwnd == border_drag.hwnd && (state & SIZE_MOVE_MOVED) && !(state & SIZE_MOVE_CANCELLED))
            border_drag_end(hwnd, state & 0xff);
        border_drag.hwnd = NULL;
        return;
    }
    if (hwnd != snap_drag.hwnd) return;
    if ((state & SIZE_MOVE_MOVED) && !(state & SIZE_MOVE_CANCELLED))
    {
        HMONITOR monitor;
        POINT pt;
        RECT restore = snap_drag.restore;
        enum snap_side side;
        if (snap_drag.zoomed && !snap_drag.snapped)
        {
            /* Wine restored it on the way, at "Win4WineSizeMoveRestored"
             * (left and top plus 0x8000); its size has not changed since. */
            UINT_PTR origin = (UINT_PTR)RemovePropW(hwnd, L"Win4WineSizeMoveRestored");
            GetWindowRect(hwnd, &restore);
            if (origin) OffsetRect(&restore, (int)LOWORD(origin) - 0x8000 - restore.left,
                                   (int)HIWORD(origin) - 0x8000 - restore.top);
        }
        GetCursorPos(&pt);
        side = snap_edge(hwnd, pt, &monitor);
        if (snap_drag.snapped && side != SNAP_LEFT && side != SNAP_RIGHT) snap_forget(hwnd);
        if (side == SNAP_TOP)
        {
            /* Restoring it later gives back its place before the drag. */
            SetWindowPos(hwnd, NULL, restore.left, restore.top, restore.right - restore.left,
                         restore.bottom - restore.top, SWP_NOZORDER | SWP_NOACTIVATE);
            snap_to(hwnd, SNAP_TOP, monitor);
        }
        else if (side != SNAP_NONE)
        {
            snap_forget(hwnd);
            snap_place(hwnd, side, monitor, &restore);
        }
    }
    snap_drag_end();
}

/* labwc writes snapping.tsv as it drags a window: "NUMBER X Y WIDTH HEIGHT",
 * the box it would snap to, or an empty one. */
static void snap_compositor_events(BOOL start)
{
    static unsigned seen;
    WCHAR path[MAX_PATH + 32];
    unsigned number;
    long x, y, width, height;
    FILE *file;
    if (!snap_compositor) return;
    swprintf(path, MAX_PATH + 32, L"%ls\\snapping.tsv", directory);
    if (!(file = _wfopen(path, L"rb"))) return;
    if (fscanf(file, "%u %ld %ld %ld %ld", &number, &x, &y, &width, &height) != 5) number = seen;
    fclose(file);
    if (number == seen) return;
    seen = number;
    if (start || width <= 0 || height <= 0 || width > 65535 || height > 65535) snap_show_preview(NULL);
    else
    {
        RECT box = {x, y, x + width, y + height};
        snap_show_preview(&box);
    }
}

static void snap_start(void)
{
    static const UINT keys[] = {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN};
    WNDCLASSW cls = {0};
    WCHAR value[8];
    DWORD len = GetEnvironmentVariableW(L"WIN4WINE_WINDOW_SNAP", value, ARRAYSIZE(value));
    unsigned i;
    snap_enabled = len && len < ARRAYSIZE(value) && !wcscmp(value, L"1");
    if (!snap_enabled) return;
    snap_compositor = GetEnvironmentVariableW(L"WAYLAND_DISPLAY", NULL, 0) != 0;
    cls.lpfnWndProc = snap_preview_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL, IDC_ARROW);
    cls.lpszClassName = L"Win4WineSnapPreview";
    RegisterClassW(&cls);
    for (i = 0; i < ARRAYSIZE(keys); ++i)
    {
        if (!RegisterHotKey(NULL, (int)keys[i], MOD_WIN, keys[i]))
            fprintf(stderr, "snap: Win+%02x is taken: %lu\n", keys[i], GetLastError());
        if (!RegisterHotKey(NULL, 0x100 + (int)keys[i], MOD_WIN | MOD_SHIFT, keys[i]))
            fprintf(stderr, "snap: Win+Shift+%02x is taken: %lu\n", keys[i], GetLastError());
    }
    if (!RegisterHotKey(NULL, VK_HOME, MOD_WIN, VK_HOME))
        fprintf(stderr, "snap: Win+Home is taken: %lu\n", GetLastError());
}

/* After windows are restored (Show Desktop's second press restores all it
 * minimized, each in its own process), the WM stacks them as Win32 has them:
 * each was mapped and raised when its process got to it, which mixed them.
 * The X windows of the visible top-level windows, top first: a frame's
 * native client for a frame, Wine's own X window for the others. */
static UINT_PTR stacking_timer;

/* The order of the windows when a run of minimizations began (Show Desktop's
 * first press minimizes them all), top first, and the restores since the
 * last "stack". Show Desktop's second press restores them bottom up, each
 * placed at the top in turn, but their threads and the activations that come
 * with them (the WM's answers, Wine's own for the X focus) raised some again
 * later: the windows came back in another order, Linux ones among themselves
 * mostly. XP has them as they were. */
struct order
{
    HWND windows[64], foreground;
    unsigned count;
};
static struct order minimized;
static unsigned restores;
static DWORD last_minimize;

/* The order when nothing had changed for a moment. The first minimization's
 * event comes too late to look: the next window has become the active one by
 * then, and is on top. */
static struct order settled;
static UINT_PTR settled_timer;

static BOOL CALLBACK order_window(HWND hwnd, LPARAM lparam)
{
    struct order *order = (struct order *)lparam;
    if (order->count >= ARRAYSIZE(order->windows)) return FALSE;
    if (IsWindowVisible(hwnd) && !(GetWindowLongW(hwnd, GWL_EXSTYLE) & (WS_EX_TOPMOST | WS_EX_TOOLWINDOW)) &&
        (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION && !GetWindow(hwnd, GW_OWNER))
        order->windows[order->count++] = hwnd;
    return TRUE;
}

static void get_order(struct order *order)
{
    order->count = 0;
    order->foreground = GetForegroundWindow();
    EnumWindows(order_window, (LPARAM)order);
}

static void CALLBACK settled_timer_proc(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    (void)hwnd; (void)msg; (void)id; (void)time;
    KillTimer(NULL, settled_timer);
    settled_timer = 0;
    get_order(&settled);
}

static void order_changes(void)
{
    if (settled_timer) KillTimer(NULL, settled_timer);
    settled_timer = SetTimer(NULL, 0, 200, settled_timer_proc);
}

/* After two or more windows came back at once: put them back in the order
 * they had, each below the one above it (the first, the window that was
 * active, is the top one). Not for one window that the taskbar restored, which
 * comes to the top.
 *
 * And the window that was active is the active one again. Windows 7's
 * taskbar restores each window from its own thread, without waiting: a
 * window restored before the active one sometimes activated itself after
 * it (Control Panel instead of Mousepad), and the next Show Desktop
 * restored that one on top. */
static void restore_order(void)
{
    HWND list[ARRAYSIZE(minimized.windows)];
    unsigned i, count = 0;
    for (i = 0; i < minimized.count; ++i)
        if (IsWindow(minimized.windows[i]) && IsWindowVisible(minimized.windows[i]) && !IsIconic(minimized.windows[i]))
            list[count++] = minimized.windows[i];
    if (count && list[0] == minimized.foreground && GetForegroundWindow() != list[0] &&
        !IsHungAppWindow(list[0]))
        make_foreground(list[0]);
    for (i = 1; i < count; ++i)
    {
        if (IsHungAppWindow(list[i])) continue;
        SetWindowPos(list[i], list[i - 1], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

static BOOL CALLBACK stacking_window(HWND hwnd, LPARAM lparam)
{
    char *data = (char *)lparam;
    size_t length = strlen(data);
    unsigned long id = 0;
    unsigned i;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)) return TRUE;
    for (i = 0; i < MAX_CLIENTS; ++i) if (clients[i].xid && clients[i].hwnd == hwnd) id = clients[i].xid;
    if (!id) id = (unsigned long)(ULONG_PTR)GetPropW(hwnd, L"__wine_x11_whole_window");
    if (id && length + 12 < 2048) snprintf(data + length, 2048 - length, " %lx", id);
    return TRUE;
}

static void CALLBACK stacking_timer_proc(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    char data[2048] = "stack";
    (void)hwnd; (void)msg; (void)id; (void)time;
    KillTimer(NULL, stacking_timer);
    stacking_timer = 0;
    if (restores >= 2) restore_order();
    restores = 0;
    minimized.count = 0;
    order_changes();
    EnumWindows(stacking_window, (LPARAM)data);
    strcat(data, "\n");
    write_command(data);
}

/* Our Wine's flag for SetWinEventHook (include/wine/shared_changes.h): nothing
 * about child windows, which a new window has dozens of. Others ignore it. */
#define TOPLEVEL_ONLY 0x1000

/* Out-of-context WinEvents arrive as messages for this thread. Only top-level
 * windows can be tasks; a destroyed one is matched against the last list. */
static void CALLBACK win_event(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child,
                               DWORD thread, DWORD time)
{
    (void)hook; (void)thread; (void)time;
    if (event == EVENT_SYSTEM_MINIMIZESTART && object == OBJID_WINDOW && hwnd &&
        GetAncestor(hwnd, GA_PARENT) == GetDesktopWindow())
    {
        if (GetTickCount() - last_minimize > 1500)
        {
            if (settled.count) minimized = settled;
            else get_order(&minimized);
        }
        order_changes();
        last_minimize = GetTickCount();
        restores = 0;
    }
    if (event == EVENT_SYSTEM_MINIMIZEEND && object == OBJID_WINDOW && hwnd &&
        GetAncestor(hwnd, GA_PARENT) == GetDesktopWindow())
    {
        ++restores;
        if (stacking_timer) KillTimer(NULL, stacking_timer);
        stacking_timer = SetTimer(NULL, 0, 400, stacking_timer_proc);
    }
    if (event == EVENT_SYSTEM_FOREGROUND)
    {
        dirty = TRUE;
        order_changes();
    }
    else if (event == EVENT_SYSTEM_MOVESIZESTART || event == EVENT_SYSTEM_MOVESIZEEND) snap_move_size(event, hwnd);
    else if (object != OBJID_WINDOW || child != CHILDID_SELF || !hwnd) return;
    else if (event == EVENT_OBJECT_DESTROY) dirty |= contains(previous, previous_count, hwnd);
    else if (GetAncestor(hwnd, GA_PARENT) != GetDesktopWindow()) return;
    else if (event == EVENT_OBJECT_NAMECHANGE) title_changed(hwnd);
    else dirty = TRUE;
}

/* The session's keyboard layout follows XP's input languages (session/keyboard.c).
 * XP's Text Services and Input Languages (input.dll) writes HKCU\Keyboard
 * Layout\Preload, Substitutes and Toggle; each change runs "PROGRAM apply
 * --klids KLID,... --toggle N", which sets the session's XKB layout (labwc or
 * setxkbmap). Wine runs a Unix executable named in CreateProcess natively, as
 * linux-launch.c does. A thread of its own, as it waits for that program; a
 * failure ends only the thread, because the supervisor restarts the shell when
 * the proxy ends. */
#define KEYBOARD_KEY L"Keyboard Layout"

/* "KLID,KLID,..." from Preload in order, each through Substitutes. */
static void keyboard_layouts(WCHAR *out, size_t size)
{
    HKEY preload, substitutes = NULL;
    *out = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, KEYBOARD_KEY L"\\Preload", 0, KEY_READ, &preload)) return;
    RegOpenKeyExW(HKEY_CURRENT_USER, KEYBOARD_KEY L"\\Substitutes", 0, KEY_READ, &substitutes);
    for (int i = 1; i < 32; i++)
    {
        WCHAR name[12], klid[KL_NAMELENGTH], substitute[KL_NAMELENGTH];
        DWORD length = sizeof(klid), type;
        swprintf(name, ARRAYSIZE(name), L"%d", i);
        if (RegQueryValueExW(preload, name, NULL, &type, (BYTE *)klid, &length) || type != REG_SZ) break;
        klid[ARRAYSIZE(klid) - 1] = 0;
        length = sizeof(substitute);
        if (substitutes && !RegQueryValueExW(substitutes, klid, NULL, &type, (BYTE *)substitute, &length) &&
            type == REG_SZ)
        {
            substitute[ARRAYSIZE(substitute) - 1] = 0;
            wcscpy(klid, substitute);
        }
        if (wcslen(out) + wcslen(klid) + 2 >= size) break;
        if (*out) wcscat(out, L",");
        wcscat(out, klid);
    }
    if (substitutes) RegCloseKey(substitutes);
    RegCloseKey(preload);
}

/* XP's switching key: Toggle\Hotkey, "1" (Left Alt+Shift) when absent. */
static void keyboard_toggle(WCHAR *out, size_t size)
{
    DWORD length = (DWORD)(size * sizeof(WCHAR));
    if (RegGetValueW(HKEY_CURRENT_USER, KEYBOARD_KEY L"\\Toggle", L"Hotkey", RRF_RT_REG_SZ, NULL, out, &length) || !*out)
        wcscpy(out, L"1");
}

static void keyboard_apply(const WCHAR *script)
{
    WCHAR klids[512], hotkey[8], line[2048];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;

    keyboard_layouts(klids, ARRAYSIZE(klids));
    if (!*klids) return;
    keyboard_toggle(hotkey, ARRAYSIZE(hotkey));
    /* KLIDs and the hotkey are hexadecimal digits, the program a path without quotes. */
    swprintf(line, ARRAYSIZE(line), L"/usr/bin/env -u WINEDEBUG \"%ls\" apply --klids %ls --toggle %ls",
             script, klids, hotkey);
    if (CreateProcessW(L"Z:\\usr\\bin\\env", line, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                       &startup, &process))
    {
        WaitForSingleObject(process.hProcess, 30000);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
}

static DWORD WINAPI keyboard_watch(void *script)
{
    HANDLE changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    WCHAR last[512] = L"", current[512], hotkey[8], state[528];
    HKEY key;

    if (changed &&
        !RegCreateKeyExW(HKEY_CURRENT_USER, KEYBOARD_KEY, 0, NULL, 0, KEY_NOTIFY | KEY_READ, NULL, &key, NULL))
    {
        while (!RegNotifyChangeKeyValue(key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE))
        {
            /* input.dll writes several values in a row: apply once they are all there. */
            keyboard_layouts(current, ARRAYSIZE(current));
            keyboard_toggle(hotkey, ARRAYSIZE(hotkey));
            swprintf(state, ARRAYSIZE(state), L"%ls/%ls", current, hotkey);
            if (*last && wcscmp(state, last)) keyboard_apply(script);
            wcscpy(last, state);
            WaitForSingleObject(changed, INFINITE);
            Sleep(500);
        }
        RegCloseKey(key);
    }
    if (changed) CloseHandle(changed);
    fprintf(stderr, "keyboard layouts are no longer followed\n");
    return 1;
}

/* Windows broadcasts a change of the power source or the battery's charge
 * (WM_POWERBROADCAST); Wine does not. Windows 7's battery icon reads them only
 * then. In a thread: some machines take long to read their battery. */
static DWORD WINAPI power_watch(void *arg)
{
    SYSTEM_POWER_STATUS last, now;
    (void)arg;
    if (!GetSystemPowerStatus(&last)) return 1;
    for (;;)
    {
        Sleep(last.BatteryFlag & BATTERY_FLAG_NO_BATTERY ? 30000 : 2000);
        if (!GetSystemPowerStatus(&now)) continue;
        if (now.ACLineStatus != last.ACLineStatus || now.BatteryFlag != last.BatteryFlag ||
            now.BatteryLifePercent != last.BatteryLifePercent)
            PostMessageW(HWND_BROADCAST, WM_POWERBROADCAST, PBT_APMPOWERSTATUSCHANGE, 0);
        last = now;
    }
}

int wmain(int argc, WCHAR **argv)
{
    WNDCLASSW cls = {0};
    MSG msg;
    HANDLE changes, watch, lock;
    OVERLAPPED watching = {0};
    static DWORD notes[4096];
    WCHAR path[MAX_PATH + 32];
    UINT_PTR layout_timer = 0;
    if ((argc != 2 && argc != 3) || wcslen(argv[1]) >= MAX_PATH) return 2;
    wcscpy(directory, argv[1]);
    {
        WCHAR style[16];
        DWORD len = GetEnvironmentVariableW(L"WIN4WINE_SWITCHER", style, ARRAYSIZE(style));
        switcher.reactos = len && len < ARRAYSIZE(style) && !wcscmp(style, L"reactos");
        switcher.win7 = len && len < ARRAYSIZE(style) && !wcscmp(style, L"win7");
        len = GetEnvironmentVariableW(L"WIN4WINE_SHELL", style, ARRAYSIZE(style));
        notice_win7 = len && len < ARRAYSIZE(style) && !wcsicmp(style, L"win7");
    }
    shell_message = RegisterWindowMessageW(L"SHELLHOOK");
    default_icon = LoadIconW(NULL, IDI_APPLICATION);
    cls.hIcon = default_icon;
    cls.lpfnWndProc = proxy_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpszClassName = L"Win4WineProxy";
    if (!RegisterClassW(&cls)) return 3;
    cls.hIcon = NULL;
    cls.hCursor = LoadCursorW(NULL, IDC_ARROW);
    cls.lpfnWndProc = switch_proc;
    cls.lpszClassName = L"Win4WineSwitch";
    if (!RegisterClassW(&cls)) return 3;
    tray_start();
    notice_start();
    wm_follows_frames = !GetEnvironmentVariableW(L"WAYLAND_DISPLAY", NULL, 0);
    /* The WM tests this lock to know whether the proxy is running.
     * wineserver backs it with a POSIX lock that ends with this process. */
    swprintf(path, MAX_PATH + 32, L"%ls\\proxy.lock", directory);
    lock = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (lock == INVALID_HANDLE_VALUE || !LockFile(lock, 0, 0, 1, 0))
        fprintf(stderr, "proxy lock unavailable: %lu\n", GetLastError());
    /* Wake when the WM writes a file or a Win32 window changes; never poll.
     * ReadDirectoryChangesW names the files, so that the proxy's own files
     * and geometry.tsv alone cost no whole pass (see geometry_dirty). */
    watch = CreateFileW(directory, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    changes = CreateEventW(NULL, TRUE, FALSE, NULL);
    watching.hEvent = changes;
    if (watch == INVALID_HANDLE_VALUE || !changes ||
        !ReadDirectoryChangesW(watch, notes, sizeof(notes), FALSE,
                               FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE, NULL, &watching, NULL))
    {
        /* Without names: a whole pass on every change, as before. */
        fprintf(stderr, "ReadDirectoryChangesW unavailable: %lu\n", GetLastError());
        if (watch != INVALID_HANDLE_VALUE) CloseHandle(watch);
        if (changes) CloseHandle(changes);
        watch = INVALID_HANDLE_VALUE;
        changes = FindFirstChangeNotificationW(directory, FALSE,
                                               FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
        if (changes == INVALID_HANDLE_VALUE) return 4;
    }
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, win_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, NULL, win_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE, NULL, win_event, 0, 0, WINEVENT_OUTOFCONTEXT | TOPLEVEL_ONLY);
    SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, NULL, win_event, 0, 0, WINEVENT_OUTOFCONTEXT | TOPLEVEL_ONLY);
    snap_start();
    if (snap_enabled)
        SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, NULL, win_event, 0, 0, WINEVENT_OUTOFCONTEXT);
    shell_key_events(TRUE);
    snap_compositor_events(TRUE);
    hung_start(directory);
    /* In the session, the Unix path of the keyboard program (session/keyboard.c) comes too. */
    if (argc == 3)
    {
        HANDLE thread = CreateThread(NULL, 0, keyboard_watch, argv[2], 0, NULL);
        if (thread) CloseHandle(thread);
        else fprintf(stderr, "keyboard layouts are not followed: %lu\n", GetLastError());
    }
    {
        HANDLE thread = CreateThread(NULL, 0, power_watch, NULL, 0, NULL);
        if (thread) CloseHandle(thread);
        else fprintf(stderr, "the battery is not followed: %lu\n", GetLastError());
    }
    if (notice_win7) picture_start();
    for (;;)
    {
        HANDLE waits[1 + ARRAYSIZE(task_process)];
        DWORD waited;

        if (files_changed)
        {
            files_changed = FALSE;
            switch_events();
            shell_key_events(FALSE);
            snap_compositor_events(FALSE);
        }
        if (dirty)
        {
            dirty = FALSE;
            geometry_dirty = FALSE;
            renamed_count = 0;
            snapshot();
            shell_events();
            watch_task_processes();
            tray_sync();
            notice_sync();
        }
        else if (geometry_dirty)
        {
            geometry_dirty = FALSE;
            syncing = 1;
            frame_geometry();
            syncing = 0;
        }
        if (renamed_count) title_events();
        if (shell_layout_pending() != !!layout_timer)
        {
            if (layout_timer) { KillTimer(NULL, layout_timer); layout_timer = 0; }
            else layout_timer = SetTimer(NULL, 0, 200, NULL);
        }
        /* Paint and other messages wait for the frames to move: a native
         * client that moved first exposes part of its frame, and repainting
         * that first would hold back the move. */
        while (next_message(&msg))
        {
            if (msg.message == WM_QUIT)
            {
                unsigned i;
                for (i = 0; i < MAX_CLIENTS; ++i) if (clients[i].xid)
                {
                    DestroyWindow(clients[i].hwnd);
                    if (clients[i].icon) DestroyIcon(clients[i].icon);
                    if (clients[i].small_icon) DestroyIcon(clients[i].small_icon);
                }
                for (i = 0; i < MAX_TRAY; ++i) if (tray_icons[i].id) tray_remove(&tray_icons[i]);
                notice_remove_icon();
                for (i = 0; i < MAX_NOTICES; ++i) notice_release(&notices[i]);
                return 0;
            }
            if (msg.message == WM_HOTKEY && !msg.hwnd)
            {
                snap_hotkey(HIWORD(msg.lParam), LOWORD(msg.lParam));
                continue;
            }
            if (msg.message == WM_TIMER && !msg.hwnd && msg.wParam == layout_timer)
            {
                shell_layout();
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (dirty || geometry_dirty || renamed_count) continue; /* Changes made by this pass. */
        waits[0] = changes;
        memcpy(waits + 1, task_process, task_process_count * sizeof(HANDLE));
        waited = MsgWaitForMultipleObjects(1 + task_process_count, waits, FALSE, INFINITE, QS_ALLINPUT);
        if (waited > WAIT_OBJECT_0 && waited <= WAIT_OBJECT_0 + task_process_count)
        {
            forget_task_process(waited - WAIT_OBJECT_0 - 1);
            dirty = TRUE;
        }
        else if (waited == WAIT_OBJECT_0)
        {
            DWORD size = 0;
            BOOL done = watch != INVALID_HANDLE_VALUE && GetOverlappedResult(watch, &watching, &size, FALSE);
            if (watch == INVALID_HANDLE_VALUE)
            {
                FindNextChangeNotification(changes);
                dirty = files_changed = TRUE;
                hung_changed();
                continue;
            }
            if (!done || !size)
            {
                dirty = files_changed = TRUE; /* an overflow or an error: everything */
                hung_changed();
            }
            else
            {
                FILE_NOTIFY_INFORMATION *note = (FILE_NOTIFY_INFORMATION *)notes;
                for (;;)
                {
                    WCHAR name[MAX_PATH];
                    DWORD length = min(note->FileNameLength / sizeof(WCHAR), MAX_PATH - 1), n;
                    memcpy(name, note->FileName, length * sizeof(WCHAR));
                    name[length] = 0;
                    n = length;
                    /* The proxy's own files (commands for the WM and the tray
                     * host, which remove them, and frames.tsv) and temporary
                     * files, which are renamed to their real names, change
                     * nothing here. */
                    if ((n > 4 && (!_wcsicmp(name + n - 4, L".cmd") || !_wcsicmp(name + n - 4, L".tmp"))) ||
                        (n > 5 && !_wcsicmp(name + n - 5, L".tray")) ||
                        (n > 7 && !_wcsicmp(name + n - 7, L".notify")) ||
                        (n > 9 && !_wcsicmp(name + n - 9, L".tmp-tray")) ||
                        (n > 11 && !_wcsicmp(name + n - 11, L".tmp-notify")) ||
                        !_wcsicmp(name, L"frames.tsv") ||
                        !_wcsicmp(name, L"proxy.lock") || !_wcsicmp(name, L"ghosts.tsv")) {}
                    else if (!_wcsicmp(name, L"hung.tsv")) hung_changed();
                    else if (!_wcsicmp(name, L"geometry.tsv")) geometry_dirty = TRUE;
                    else dirty = files_changed = TRUE;
                    if (!note->NextEntryOffset) break;
                    note = (FILE_NOTIFY_INFORMATION *)((char *)note + note->NextEntryOffset);
                }
            }
            ResetEvent(changes);
            if (!ReadDirectoryChangesW(watch, notes, sizeof(notes), FALSE,
                                       FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE, NULL, &watching,
                                       NULL))
            {
                /* Should not happen: go on without names, as before. */
                fprintf(stderr, "ReadDirectoryChangesW: %lu\n", GetLastError());
                CloseHandle(watch);
                CloseHandle(changes);
                watch = INVALID_HANDLE_VALUE;
                changes = FindFirstChangeNotificationW(directory, FALSE,
                                                       FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
                if (changes == INVALID_HANDLE_VALUE) return 4;
                dirty = files_changed = TRUE;
            }
        }
    }
}
