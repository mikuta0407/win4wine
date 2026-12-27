/* Windows programs that do not answer, as XP handles them.
 *
 * A Wine thread draws, moves and raises its windows itself, so those of one
 * that hangs are stuck. As XP's window manager does, the proxy then shows a
 * "ghost": a window of class Ghost in its place, with its frame, its last
 * picture and "(Not Responding)" in the title, which can be moved, minimized
 * and closed. Closing it asks with XP's "End Program" dialog, XP's own
 * template and texts (winsrv.dll, dialog 10 and its message table), whether
 * to end the program. The other shells have no such file: Windows 2000 and
 * ReactOS get the same dialog from here, Windows 7 its task dialog.
 *
 * The WM pings a window when the user turns to it and lists those that do
 * not answer within a second in hung.tsv ("XID HWND CLOSES ACTIVE": CLOSES
 * counts the times it was asked to close since, and ACTIVE is 1 once its
 * ghost took the place of the active window). One hangs when IsHungAppWindow
 * says so (no look at its messages for 5 seconds), which Task Manager asks
 * too. ghosts.tsv ("GHOST HWND") tells the WM which window each ghost stands
 * for, before the ghost shows: it puts the ghost in that window's place and
 * hides the window, until it answers the ping and leaves hung.tsv; then the
 * ghost goes. A thread that hangs while it drags a window or has a menu open
 * holds the mouse, so that no click reaches the WM: such a loop is watched
 * from its start (WinEvents). Nothing is polled while all programs answer.
 *
 * Wine's user32 (user32-hung-windows) posts to the window Win4WineHungWindows: WM_APP for
 * EndTask ("Close" on a hung window's taskbar button, "End Task" in Task
 * Manager), WM_APP + 1 for a window that SwitchToThisWindow (the taskbar) got
 * no answer from.
 *
 * A Linux window's frame is the proxy's own window, which always answers.
 * EndTask for it asks the window to close as the frame's close button does.
 * The WM pings a Linux window that it asks to close, if the window answers
 * pings, and lists one that does not in hung.tsv with HWND 0. "End Program"
 * shows for one that is listed, or that is still there after CLOSE_TIMEOUT,
 * and "End Now" has the WM end the window's Linux process (the frame's
 * property Win4WineUnixPid). Without a known process it is refused as the
 * shell's windows are. The proxy's process is never ended.
 *
 * All of this has a thread of its own, which never waits for another one:
 * the rest of the proxy and the ghosts do not hold each other up. */
#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "hung.h"
#include <commctrl.h>

#define WM_HUNG_CHANGED (WM_APP + 2)
#define CHECK_TIMER 1
/* How long a program that answers may take to close (XP's HungAppTimeout) */
#define CLOSE_TIMEOUT 5000
/* How long a window that reads its messages but not the ping is checked */
#define LISTED_WATCH 30000

/* winsrv.dll */
#define IDD_END_PROGRAM 10
#define IDC_REASON 257
#define IDC_END_NOW 259
#define MSG_LOCKED 0xd
#define MSG_NOT_RESPONDING 0x13
#define MSG_WAITING 0x15
/* win32k.sys: " (Not Responding)", which XP adds to a hung window's title */
#define MSG_GHOST_TITLE 0x800000f2

struct ghost
{
    HWND hung, window;
    BOOL listed;       /* hung.tsv had it; it goes when that no longer does */
    BOOL activated;
    HBITMAP picture;   /* the hung window, frame included */
    SIZE size, offset; /* of the picture, and of its client area in it */
    HICON icon, small_icon;
};

struct listed
{
    HWND hwnd;
    unsigned long xid;
    unsigned closes;
    int active;
    DWORD since; /* listed */
};

struct ending
{
    HWND hwnd, dialog; /* the window to close, and its dialog once it shows */
    DWORD since;       /* when it was asked to close */
    BOOL responding;   /* the dialog says that the program waits for the user */
};

static const WCHAR *directory;
static HWND helper;
static CRITICAL_SECTION lock; /* ghosts' windows, which the proxy's thread reads */
static struct ghost ghosts[16];
static struct listed listed[64];
static unsigned listed_count;
static struct { HWND hwnd; unsigned closes; } closed[ARRAYSIZE(listed)]; /* closes already handled */
static struct ending endings[16];
static HWND looping; /* a window being dragged, or with a menu open */
static HMODULE winsrv, win32k;
static WCHAR ghost_suffix[64]; /* " (Not Responding)", from win32k.sys */

static DWORD window_process(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

BOOL hung_replaced(HWND hwnd)
{
    BOOL found = FALSE;
    unsigned i;
    EnterCriticalSection(&lock);
    for (i = 0; i < ARRAYSIZE(ghosts) && !found; ++i) found = hwnd && ghosts[i].hung == hwnd;
    LeaveCriticalSection(&lock);
    return found;
}

HWND hung_window(HWND ghost)
{
    HWND found = NULL;
    unsigned i;
    EnterCriticalSection(&lock);
    for (i = 0; i < ARRAYSIZE(ghosts) && !found; ++i) if (ghost && ghosts[i].window == ghost) found = ghosts[i].hung;
    LeaveCriticalSection(&lock);
    return found;
}

void hung_changed(void)
{
    if (helper) PostMessageW(helper, WM_HUNG_CHANGED, 0, 0);
}

/* The X window that HWND is the proxy's frame of, or 0: a Linux window. */
static unsigned long frame_xid(HWND hwnd)
{
    WCHAR name[32];
    if (!hwnd || window_process(hwnd) != GetCurrentProcessId() || !GetClassNameW(hwnd, name, ARRAYSIZE(name)) ||
        wcscmp(name, L"Win4WineProxy"))
        return 0;
    return (unsigned long)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
}

static HWND find_frame(unsigned long xid)
{
    HWND hwnd = NULL;
    while (xid && (hwnd = FindWindowExW(NULL, hwnd, L"Win4WineProxy", NULL)))
        if (frame_xid(hwnd) == xid) return hwnd;
    return NULL;
}

/* The Linux process of a frame's window, or 0 when it is not known. */
static unsigned long unix_pid(HWND hwnd)
{
    return (unsigned long)(ULONG_PTR)GetPropW(hwnd, L"Win4WineUnixPid");
}

static struct ghost *find_ghost(HWND hung, HWND window)
{
    unsigned i;
    for (i = 0; i < ARRAYSIZE(ghosts); ++i)
        if (ghosts[i].window && (ghosts[i].hung == hung || ghosts[i].window == window)) return &ghosts[i];
    return NULL;
}

static const struct listed *find_listed(HWND hwnd)
{
    unsigned long xid = frame_xid(hwnd);
    unsigned i;
    for (i = 0; i < listed_count; ++i)
        if (xid ? !listed[i].hwnd && listed[i].xid == xid : hwnd && listed[i].hwnd == hwnd) return &listed[i];
    return NULL;
}

/* A Linux window hangs when it leaves the WM's ping; nothing else is known of it. */
static BOOL hangs(HWND hwnd)
{
    return frame_xid(hwnd) ? find_listed(hwnd) != NULL : IsHungAppWindow(hwnd);
}

static void read_listed(void)
{
    static struct listed before[ARRAYSIZE(listed)];
    unsigned before_count = listed_count, i;
    WCHAR path[MAX_PATH + 32];
    unsigned long hwnd;
    FILE *file;
    memcpy(before, listed, sizeof(listed));
    swprintf(path, ARRAYSIZE(path), L"%ls\\hung.tsv", directory);
    listed_count = 0;
    if (!(file = _wfopen(path, L"rb"))) return;
    while (listed_count < ARRAYSIZE(listed) &&
           fscanf(file, "%lx %lx %u %d", &listed[listed_count].xid, &hwnd, &listed[listed_count].closes,
                  &listed[listed_count].active) == 4)
    {
        struct listed *entry = &listed[listed_count++];
        entry->hwnd = (HWND)(ULONG_PTR)hwnd;
        entry->since = GetTickCount();
        for (i = 0; i < before_count; ++i) if (before[i].hwnd == entry->hwnd) entry->since = before[i].since;
    }
    fclose(file);
    /* A window that answered since counts its closes from the start again. */
    for (i = 0; i < ARRAYSIZE(closed); ++i) if (closed[i].hwnd && !find_listed(closed[i].hwnd)) closed[i].hwnd = NULL;
}

static void write_ghosts(void)
{
    WCHAR temp[MAX_PATH + 32], target[MAX_PATH + 32];
    char data[ARRAYSIZE(ghosts) * 24] = "";
    HANDLE file;
    DWORD written;
    unsigned i;
    for (i = 0; i < ARRAYSIZE(ghosts); ++i)
        if (ghosts[i].window)
            snprintf(data + strlen(data), sizeof(data) - strlen(data), "%lx %lx\n",
                     (unsigned long)(ULONG_PTR)ghosts[i].window, (unsigned long)(ULONG_PTR)ghosts[i].hung);
    swprintf(temp, ARRAYSIZE(temp), L"%ls\\ghosts.tmp", directory);
    swprintf(target, ARRAYSIZE(target), L"%ls\\ghosts.tsv", directory);
    if (!*data)
    {
        DeleteFileW(target);
        return;
    }
    file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return;
    WriteFile(file, data, (DWORD)strlen(data), &written, NULL);
    CloseHandle(file);
    MoveFileExW(temp, target, MOVEFILE_REPLACE_EXISTING);
}

/* The window's X icon, which the WM exports for the windows in hung.tsv (its
 * Win32 one is known only to its program), or its class's. Never asks it. */
static HICON hung_icon(HWND hwnd, BOOL small_icon)
{
    WCHAR path[MAX_PATH + 40];
    WIN32_FILE_ATTRIBUTE_DATA attrs;
    HICON icon = NULL;
    unsigned long xid = frame_xid(hwnd);
    DWORD_PTR own = 0;
    swprintf(path, ARRAYSIZE(path), L"%ls\\icon-%lx%ls.argb", directory,
             xid ? xid : (unsigned long)(ULONG_PTR)GetPropW(hwnd, L"__wine_x11_whole_window"),
             small_icon ? L"-small" : L"");
    if (GetFileAttributesExW(path, GetFileExInfoStandard, &attrs) && !attrs.nFileSizeHigh &&
        attrs.nFileSizeLow <= 12 + 256 * 256 * 4)
        icon = read_icon(path, attrs.nFileSizeLow);
    if (!icon)
    {
        HICON shared = small_icon ? (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM) : NULL;
        /* A frame has its window's icon, and the proxy's thread answers. */
        if (xid && SendMessageTimeoutW(hwnd, WM_GETICON, small_icon ? ICON_SMALL : ICON_BIG, 0, SMTO_ABORTIFHUNG, 200,
                                       &own) && own)
            shared = (HICON)own;
        if (!shared) shared = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
        if (!shared) shared = LoadIconW(NULL, IDI_APPLICATION);
        icon = CopyIcon(shared);
    }
    return icon;
}

/* ---- "End Program" ------------------------------------------------------ */

/* The texts without XP's file, in the session's language. */
static const WCHAR *words(const WCHAR *english, const WCHAR *japanese)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE ? japanese : english;
}

static const WCHAR *reason_text(DWORD id, const WCHAR *fallback, WCHAR *text, DWORD size)
{
    if (!winsrv || !FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, winsrv, id, 0, text,
                                   size, NULL))
        lstrcpynW(text, fallback, size);
    text[wcscspn(text, L"\r\n")] = 0;
    return text;
}

static void window_title(HWND hwnd, WCHAR *title, int size)
{
    if (!GetWindowTextW(hwnd, title, size)) GetClassNameW(hwnd, title, size);
}

/* The shell's windows belong to the session, as do the proxy's: the
 * supervisor starts Wine anew without them, which ends every program. A
 * Linux window's frame stands for a process of its own, if that is known. */
static BOOL locked(HWND hwnd)
{
    DWORD pid = window_process(hwnd);
    if (frame_xid(hwnd)) return unix_pid(hwnd) <= 1;
    return !pid || pid == GetCurrentProcessId() || pid == window_process(GetShellWindow());
}

static void end_now(HWND hwnd)
{
    unsigned long xid = frame_xid(hwnd);
    HANDLE process;
    if (xid || window_process(hwnd) == GetCurrentProcessId())
    {
        /* Never this process: the WM ends the Linux one, if the window's is
         * still the one that the frame has now. */
        unsigned long pid = xid ? unix_pid(hwnd) : 0;
        fprintf(stderr, "end program: frame %p, window %lx, Linux process %lu\n", (void *)hwnd, xid, pid);
        if (pid > 1) kill_command(xid, pid);
        return;
    }
    process = OpenProcess(PROCESS_TERMINATE, FALSE, window_process(hwnd));
    fprintf(stderr, "end program: window %p, process %lu\n", (void *)hwnd, window_process(hwnd));
    if (!process || !TerminateProcess(process, 1))
        fprintf(stderr, "end program: failed, error %lu\n", GetLastError());
    if (process) CloseHandle(process);
}

static struct ending *find_ending(HWND hwnd, HWND dialog)
{
    unsigned i;
    for (i = 0; i < ARRAYSIZE(endings); ++i)
        if (endings[i].hwnd && (endings[i].hwnd == hwnd || (dialog && endings[i].dialog == dialog))) return &endings[i];
    return NULL;
}

static struct ending *new_ending(HWND hwnd)
{
    unsigned i;
    struct ending *e = find_ending(hwnd, NULL);
    for (i = 0; i < ARRAYSIZE(endings) && !e; ++i) if (!endings[i].hwnd) e = &endings[i];
    if (e) e->hwnd = hwnd;
    return e;
}

static INT_PTR CALLBACK end_proc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp)
{
    struct ending *e;
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        WCHAR title[512], text[256];
        RECT place = {8, 8, 8, 8};
        HWND icon;
        e = (struct ending *)lp;
        e->dialog = dialog;
        /* XP's has a taskbar button of its own, beside the ghost's. */
        SetWindowLongW(dialog, GWL_EXSTYLE, GetWindowLongW(dialog, GWL_EXSTYLE) | WS_EX_APPWINDOW);
        GetWindowTextW(dialog, title, ARRAYSIZE(title) - 256); /* "End Program - " */
        window_title(e->hwnd, title + wcslen(title), 256);
        SetWindowTextW(dialog, title);
        SetDlgItemTextW(dialog, IDC_REASON, e->responding
            ? reason_text(MSG_WAITING, words(L"The program is waiting for a response from you.",
                                             L"プログラムはユーザーの応答を待っています。"), text, ARRAYSIZE(text))
            : reason_text(MSG_NOT_RESPONDING, words(L"This program is not responding.",
                                                    L"このプログラムは応答していません。"), text, ARRAYSIZE(text)));
        MapDialogRect(dialog, &place);
        icon = CreateWindowExW(0, L"Static", NULL, WS_CHILD | WS_VISIBLE | SS_ICON, place.left, place.top, 32, 32,
                               dialog, NULL, NULL, NULL);
        SendMessageW(icon, STM_SETICON, (WPARAM)hung_icon(e->hwnd, FALSE), 0);
        SetFocus(GetDlgItem(dialog, IDCANCEL)); /* the template's default */
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wp) != IDC_END_NOW && LOWORD(wp) != IDCANCEL) return FALSE;
        if ((e = find_ending(NULL, dialog)) && LOWORD(wp) == IDC_END_NOW) end_now(e->hwnd);
        DestroyWindow(dialog);
        return TRUE;
    case WM_DESTROY:
        DestroyIcon((HICON)SendMessageW(FindWindowExW(dialog, NULL, L"Static", L""), STM_GETICON, 0, 0));
        if ((e = find_ending(NULL, dialog))) memset(e, 0, sizeof(*e));
        return FALSE;
    }
    return FALSE;
}

/* A dialog template in memory: words, each control on a multiple of four bytes. */
static void put_text(WORD **at, const WCHAR *text)
{
    do *(*at)++ = *text; while (*text++);
}

static void put_control(WORD **at, DWORD style, int x, int y, int cx, int cy, int id, WORD class, const WCHAR *text)
{
    DLGITEMTEMPLATE item = {WS_CHILD | WS_VISIBLE | style, 0, x, y, cx, cy, id};
    *at = (WORD *)(((ULONG_PTR)*at + 3) & ~(ULONG_PTR)3);
    memcpy(*at, &item, sizeof(item));
    *at += sizeof(item) / sizeof(WORD);
    *(*at)++ = 0xffff;
    *(*at)++ = class;
    put_text(at, text);
    *(*at)++ = 0;
}

/* The "End Program" dialog, laid out as winsrv.dll's, from that file or from here. */
static HWND create_dialog(HWND owner, struct ending *e)
{
    enum { BUTTON = 0x80, STATIC = 0x82 };
    static DWORD buffer[512];
    DLGTEMPLATE box = {WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT | DS_NOIDLEMSG,
                       0, 5, 20, 20, 232, 134};
    WORD *at = (WORD *)buffer;
    if (winsrv) return CreateDialogParamW(winsrv, MAKEINTRESOURCEW(IDD_END_PROGRAM), owner, end_proc, (LPARAM)e);
    memcpy(at, &box, sizeof(box));
    at += sizeof(box) / sizeof(WORD);
    *at++ = 0; /* no menu, the dialog class */
    *at++ = 0;
    put_text(&at, words(L"End Program - ", L"プログラムの終了 - "));
    *at++ = 8;
    put_text(&at, L"MS Shell Dlg");
    put_control(&at, SS_LEFT | WS_GROUP, 36, 8, 185, 16, IDC_REASON, STATIC, L"");
    put_control(&at, SS_LEFT | WS_GROUP, 36, 32, 185, 16, IDC_REASON + 1, STATIC,
                words(L"To go back and check the status of the program, click Cancel.",
                      L"プログラムの状態を確かめるには、[キャンセル] をクリックしてください。"));
    put_control(&at, SS_LEFT | WS_GROUP, 36, 60, 185, 30, 0xffff, STATIC,
                words(L"If you end the program now, you will lose any unsaved data. To end it now, click End Now.",
                      L"今すぐ終了すると、保存していないデータは失われます。終了するには、[すぐに終了] を"
                      L"クリックしてください。"));
    put_control(&at, WS_TABSTOP | BS_PUSHBUTTON, 123, 112, 46, 14, IDC_END_NOW, BUTTON, words(L"&End Now", L"すぐに終了(&E)"));
    put_control(&at, WS_TABSTOP | BS_DEFPUSHBUTTON, 175, 112, 46, 14, IDCANCEL, BUTTON, words(L"Cancel", L"キャンセル"));
    return CreateDialogIndirectParamW(NULL, (DLGTEMPLATE *)buffer, owner, end_proc, (LPARAM)e);
}

/* Windows 7's: a task dialog with two choices. FALSE when it cannot be shown.
 * This program has no manifest of its own; Wine's comdlg32 has one for Common
 * Controls 6 (resource 123), which has task dialogs. */
static HRESULT CALLBACK task_proc(HWND dialog, UINT msg, WPARAM wp, LPARAM lp, LONG_PTR data)
{
    struct ending *e = find_ending((HWND)data, NULL);
    (void)wp; (void)lp;
    if (msg == TDN_CREATED && e)
    {
        e->dialog = dialog;
        SetWindowLongW(dialog, GWL_EXSTYLE, GetWindowLongW(dialog, GWL_EXSTYLE) | WS_EX_APPWINDOW);
        SwitchToThisWindow(dialog, TRUE);
    }
    return S_OK;
}

static BOOL end_task_dialog(HWND hwnd, HWND owner, const WCHAR *title)
{
    HRESULT (WINAPI *show)(const TASKDIALOGCONFIG *, int *, int *, BOOL *) = NULL;
    TASKDIALOG_BUTTON buttons[] = {
        {IDC_END_NOW, words(L"Close the program", L"プログラムを終了します")},
        {IDCANCEL, words(L"Wait for the program to respond", L"プログラムの応答を待ちます")},
    };
    TASKDIALOGCONFIG config = {.cbSize = sizeof(config)};
    ACTCTXW manifest = {.cbSize = sizeof(manifest)};
    HMODULE module = LoadLibraryW(L"comdlg32.dll"), controls;
    WCHAR text[512];
    HANDLE context;
    ULONG_PTR cookie;
    int pressed = 0;
    BOOL shown = FALSE;

    if (!module) return FALSE;
    manifest.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    manifest.hModule = module;
    manifest.lpResourceName = MAKEINTRESOURCEW(123);
    context = CreateActCtxW(&manifest);
    if (context == INVALID_HANDLE_VALUE) return FALSE;
    if (ActivateActCtx(context, &cookie))
    {
        if ((controls = LoadLibraryW(L"comctl32.dll")))
            show = (HRESULT (WINAPI *)(const TASKDIALOGCONFIG *, int *, int *, BOOL *))(void *)
                GetProcAddress(controls, "TaskDialogIndirect");
        swprintf(text, ARRAYSIZE(text), words(L"%ls is not responding", L"%ls は応答していません"), title);
        config.hwndParent = owner;
        config.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION;
        config.pszWindowTitle = L"Microsoft Windows";
        config.pszMainInstruction = text;
        config.pszContent = words(L"If you close the program, you might lose information.",
                                  L"プログラムを閉じると、情報が失われる可能性があります。");
        config.cButtons = ARRAYSIZE(buttons);
        config.pButtons = buttons;
        config.pfCallback = task_proc;
        config.lpCallbackData = (LONG_PTR)hwnd;
        shown = show && SUCCEEDED(show(&config, &pressed, NULL, NULL));
        DeactivateActCtx(0, cookie);
    }
    ReleaseActCtx(context);
    if (pressed == IDC_END_NOW) end_now(hwnd);
    return shown;
}

static BOOL shell_is_win7(void)
{
    WCHAR shell[16];
    return GetEnvironmentVariableW(L"WIN4WINE_SHELL", shell, ARRAYSIZE(shell)) == 4 && !_wcsicmp(shell, L"win7");
}

static void end_program(HWND hwnd, BOOL responding)
{
    struct ghost *ghost = find_ghost(hwnd, NULL);
    struct ending *e;
    HWND owner = ghost ? ghost->window : NULL, dialog;
    WCHAR title[256], text[256];

    if (locked(hwnd))
    {
        /* Asked once: the message box below runs the timer's checks. */
        if ((e = find_ending(hwnd, NULL)) && !e->dialog) memset(e, 0, sizeof(*e));
        window_title(hwnd, title, ARRAYSIZE(title));
        reason_text(MSG_LOCKED, words(L"This program cannot be closed because it is locked by the system.",
                                      L"このプログラムはシステムで使われているため、終了できません。"), text, ARRAYSIZE(text));
        MessageBoxW(owner, text, title, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
        return;
    }
    if (!(e = new_ending(hwnd))) return;
    if (!(dialog = e->dialog))
    {
        e->responding = responding;
        if (shell_is_win7())
        {
            BOOL shown;
            window_title(hwnd, title, ARRAYSIZE(title));
            shown = end_task_dialog(hwnd, owner, title);
            if ((e = find_ending(hwnd, NULL))) memset(e, 0, sizeof(*e));
            if (shown || !(e = new_ending(hwnd))) return;
            e->responding = responding;
        }
        if (!(dialog = create_dialog(owner, e)))
        {
            fprintf(stderr, "end program: no dialog, error %lu\n", GetLastError());
            memset(e, 0, sizeof(*e));
            return;
        }
        ShowWindow(dialog, SW_SHOW);
    }
    /* The user asked for it from another program, such as the taskbar. */
    SwitchToThisWindow(dialog, TRUE);
}

/* ---- Ghosts ------------------------------------------------------------- */

static LRESULT CALLBACK ghost_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct ghost *ghost = find_ghost(NULL, hwnd);
    switch (msg)
    {
    case WM_CLOSE:
        if (ghost) end_program(ghost->hung, FALSE);
        return 0;
    case WM_SYSCOMMAND:
        /* Its program decides its size when maximized. */
        if ((wp & 0xfff0) == SC_MAXIMIZE || ((wp & 0xfff0) == SC_RESTORE && !IsIconic(hwnd))) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rect;
        GetClientRect(hwnd, &rect);
        if (ghost && ghost->picture)
        {
            HDC memory = CreateCompatibleDC(dc);
            HGDIOBJ old = SelectObject(memory, ghost->picture);
            /* The client area with its menu bar, without the frame's other side. */
            int width = ghost->size.cx - 2 * ghost->offset.cx;
            int height = ghost->size.cy - ghost->offset.cy - ghost->offset.cx;
            BitBlt(dc, 0, 0, width, height, memory, ghost->offset.cx, ghost->offset.cy, SRCCOPY);
            ExcludeClipRect(dc, 0, 0, width, height);
            SelectObject(memory, old);
            DeleteDC(memory);
        }
        FillRect(dc, &rect, GetSysColorBrush(COLOR_WINDOW));
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* Windows with a title bar; a game's full screen window, say, may be loading
 * and has nothing to move. */
static BOOL can_have_ghost(HWND hwnd)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
    return (style & (WS_CAPTION | WS_VISIBLE)) == (WS_CAPTION | WS_VISIBLE) &&
           !(style & (WS_CHILD | WS_MINIMIZE)) && window_process(hwnd) != GetCurrentProcessId();
}

static void create_ghost(HWND hung)
{
    DWORD style = GetWindowLongW(hung, GWL_STYLE), ex = GetWindowLongW(hung, GWL_EXSTYLE);
    WCHAR title[512];
    struct ghost *ghost = NULL;
    POINT origin = {0, 0};
    RECT rect;
    HWND window;
    HDC source;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(ghosts) && !ghost; ++i) if (!ghosts[i].window) ghost = &ghosts[i];
    if (!ghost || !GetWindowRect(hung, &rect)) return;
    GetWindowTextW(hung, title, ARRAYSIZE(title) - 64);
    wcscat(title, ghost_suffix);
    /* Never owned by the hung window: their threads would share their input. */
    window = CreateWindowExW(ex & (WS_EX_TOPMOST | WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW | WS_EX_APPWINDOW), L"Ghost",
                             title, style & (WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX |
                                             WS_MAXIMIZEBOX),
                             rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!window) return;
    memset(ghost, 0, sizeof(*ghost));
    ghost->size.cx = rect.right - rect.left;
    ghost->size.cy = rect.bottom - rect.top;
    ClientToScreen(window, &origin);
    ghost->offset.cx = origin.x - rect.left;
    ghost->offset.cy = origin.y - rect.top;
    /* From the X server, which keeps the windows' pictures (Composite). */
    if ((source = GetWindowDC(hung)))
    {
        HDC memory = CreateCompatibleDC(source);
        HGDIOBJ old;
        ghost->picture = CreateCompatibleBitmap(source, ghost->size.cx, ghost->size.cy);
        old = SelectObject(memory, ghost->picture);
        if (!BitBlt(memory, 0, 0, ghost->size.cx, ghost->size.cy, source, 0, 0, SRCCOPY))
        {
            SelectObject(memory, old);
            DeleteObject(ghost->picture);
            ghost->picture = NULL;
        }
        else SelectObject(memory, old);
        DeleteDC(memory);
        ReleaseDC(hung, source);
    }
    ghost->icon = hung_icon(hung, FALSE);
    ghost->small_icon = hung_icon(hung, TRUE);
    SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)ghost->icon);
    SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)ghost->small_icon);
    if (style & WS_MAXIMIZE) SetWindowLongW(window, GWL_STYLE, GetWindowLongW(window, GWL_STYLE) | WS_MAXIMIZE);
    EnterCriticalSection(&lock);
    ghost->hung = hung;
    ghost->window = window;
    LeaveCriticalSection(&lock);
    fprintf(stderr, "ghost %p for window %p\n", (void *)window, (void *)hung);
    write_ghosts();
    ShowWindow(window, SW_SHOWNA);
}

static void remove_ghost(struct ghost *ghost)
{
    struct ghost old = *ghost;
    fprintf(stderr, "ghost %p of window %p goes\n", (void *)old.window, (void *)old.hung);
    EnterCriticalSection(&lock);
    memset(ghost, 0, sizeof(*ghost));
    LeaveCriticalSection(&lock);
    DestroyWindow(old.window);
    write_ghosts();
    if (old.picture) DeleteObject(old.picture);
    DestroyIcon(old.icon);
    DestroyIcon(old.small_icon);
}

/* ---- The thread --------------------------------------------------------- */

/* The closes of a listed window already answered with the dialog. */
static unsigned *handled_closes(HWND hwnd)
{
    unsigned i, unused = 0;
    for (i = 0; i < ARRAYSIZE(closed); ++i)
    {
        if (closed[i].hwnd == hwnd) return &closed[i].closes;
        if (!closed[i].hwnd || !find_listed(closed[i].hwnd)) unused = i;
    }
    closed[unused].hwnd = hwnd;
    closed[unused].closes = 0;
    return &closed[unused].closes;
}

static void check(void)
{
    const struct listed *entry;
    BOOL watch = FALSE;
    unsigned i;

    for (i = 0; i < ARRAYSIZE(ghosts); ++i)
    {
        struct ghost *ghost = &ghosts[i];
        if (!ghost->window) continue;
        if ((entry = find_listed(ghost->hung)))
        {
            ghost->listed = TRUE;
            /* The WM gave it the X focus. Wine would change Win32's
             * foreground in the thread that has it, which may be the hung one. */
            if (entry->active && !ghost->activated && !IsIconic(ghost->window))
            {
                struct ending *e = find_ending(ghost->hung, NULL);
                SwitchToThisWindow(e && e->dialog ? e->dialog : ghost->window, TRUE);
            }
            ghost->activated = entry->active;
        }
        /* Gone from hung.tsv, or never seen there and answering again: the WM
         * lists the window when the ghost maps and unlists it at its answer,
         * which can both come between two checks (a ghost for a menu's loop). */
        else if (ghost->listed || !IsWindow(ghost->hung) || !IsHungAppWindow(ghost->hung)) remove_ghost(ghost);
        else watch = TRUE; /* until the WM has it */
    }
    if (looping && !IsWindow(looping)) looping = NULL;
    if (looping)
    {
        watch = TRUE;
        if (!find_ghost(looping, NULL) && can_have_ghost(looping) && IsHungAppWindow(looping))
        {
            create_ghost(looping);
            looping = NULL;
        }
    }
    for (i = 0; i < listed_count; ++i)
    {
        /* A Linux window (no HWND) has a frame, which needs no ghost. */
        HWND hwnd = listed[i].hwnd ? listed[i].hwnd : find_frame(listed[i].xid);
        unsigned *handled, closes = listed[i].closes;
        BOOL ghost, wanted;
        if (!hwnd) continue;
        handled = handled_closes(hwnd);
        ghost = find_ghost(hwnd, NULL) != NULL;
        wanted = !ghost && can_have_ghost(hwnd);
        if (!IsWindow(hwnd) || (!wanted && closes <= *handled)) continue;
        if (!hangs(hwnd))
        {
            /* It may answer soon, or hang (5 s without reading its messages);
             * one that reads them but leaves the ping is no longer asked. */
            watch |= GetTickCount() - listed[i].since < LISTED_WATCH;
            continue;
        }
        if (wanted) create_ghost(hwnd);
        if (closes > *handled)
        {
            *handled = closes;
            /* The close button of a Linux window whose process is not known
             * says nothing, as before; EndTask says that it cannot. */
            if (!frame_xid(hwnd) || !locked(hwnd)) end_program(hwnd, FALSE);
        }
    }
    for (i = 0; i < ARRAYSIZE(endings); ++i)
    {
        struct ending *e = &endings[i];
        HWND hwnd = e->hwnd;
        if (!hwnd) continue;
        if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) || (e->dialog && !e->responding && !hangs(hwnd)))
        {
            /* It closed, or it answers again. */
            /* (a task dialog ends by its button) */
            if (e->dialog && shell_is_win7()) PostMessageW(e->dialog, TDM_CLICK_BUTTON, IDCANCEL, 0);
            else if (e->dialog) DestroyWindow(e->dialog);
            else memset(e, 0, sizeof(*e));
            continue;
        }
        watch = TRUE;
        if (!e->dialog)
        {
            BOOL hung = hangs(hwnd);
            if (hung || GetTickCount() - e->since >= CLOSE_TIMEOUT) end_program(hwnd, !hung);
        }
    }
    if (watch) SetTimer(helper, CHECK_TIMER, 500, NULL);
    else KillTimer(helper, CHECK_TIMER);
}

static LRESULT CALLBACK helper_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    HWND target = (HWND)wp;
    struct ending *e;
    switch (msg)
    {
    case WM_HUNG_CHANGED:
        read_listed();
        /* fall through */
    case WM_TIMER:
        check();
        return 0;
    case WM_APP: /* EndTask */
        /* A Linux window's frame is asked first, whatever is known of its
         * process: its close button does the same. */
        if (!IsWindow(target) || (frame_xid(target) ? hangs(target) : locked(target) || IsHungAppWindow(target)))
        {
            if (IsWindow(target)) end_program(target, FALSE);
        }
        else if ((e = new_ending(target)) && !e->dialog)
        {
            e->since = GetTickCount();
            PostMessageW(target, WM_CLOSE, 0, 0);
        }
        check();
        return 0;
    case WM_APP + 1: /* SwitchToThisWindow: the WM raises and pings it */
        if (IsWindow(target) && !IsIconic(target))
            command("switch", (unsigned long)(ULONG_PTR)GetPropW(target, L"__wine_x11_whole_window"));
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* A thread that moves or sizes a window or has a menu open holds the mouse:
 * if it hangs then, no click reaches the WM. */
static void CALLBACK loop_event(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object, LONG child, DWORD thread,
                                DWORD time)
{
    HWND owner;
    (void)hook; (void)object; (void)child; (void)thread; (void)time;
    if (event == EVENT_SYSTEM_MOVESIZEEND || event == EVENT_SYSTEM_MENUEND)
    {
        looping = NULL;
        return;
    }
    if (event != EVENT_SYSTEM_MOVESIZESTART && event != EVENT_SYSTEM_MENUSTART) return;
    looping = hwnd ? GetAncestor(hwnd, GA_ROOT) : NULL;
    while (looping && (owner = GetWindow(looping, GW_OWNER)) && IsWindowVisible(owner)) looping = owner;
    if (looping && can_have_ghost(looping)) SetTimer(helper, CHECK_TIMER, 1000, NULL);
    else looping = NULL;
}

static DWORD WINAPI hung_thread(void *unused)
{
    WNDCLASSW cls = {0};
    MSG msg;
    (void)unused;

    winsrv = LoadLibraryExW(L"C:\\xp\\tray\\winsrv.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!winsrv) fprintf(stderr, "hung windows: no winsrv.dll, End Program with texts of its own\n");
    win32k = LoadLibraryExW(L"C:\\xp\\tray\\win32k.sys", NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!win32k || !FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, win32k, MSG_GHOST_TITLE,
                                   0, ghost_suffix, ARRAYSIZE(ghost_suffix), NULL))
        lstrcpynW(ghost_suffix, words(L" (Not Responding)", L" (応答なし)"), ARRAYSIZE(ghost_suffix));
    ghost_suffix[wcscspn(ghost_suffix, L"\r\n")] = 0;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL, IDC_WAIT);
    cls.lpfnWndProc = ghost_proc;
    cls.lpszClassName = L"Ghost";
    RegisterClassW(&cls);
    cls.lpfnWndProc = helper_proc;
    cls.lpszClassName = L"Win4WineHungWindows";
    RegisterClassW(&cls);
    /* Not message-only: FindWindow must find it. */
    helper = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                             cls.hInstance, NULL);
    if (!helper) return 1;
    SetWinEventHook(EVENT_SYSTEM_MENUSTART, EVENT_SYSTEM_MENUEND, NULL, loop_event, 0, 0,
                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND, NULL, loop_event, 0, 0,
                    WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    write_ghosts();  /* none: those of an earlier proxy went with it */
    hung_changed(); /* a WM that was there before the proxy */
    while (GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        unsigned i;
        BOOL done = FALSE;
        for (i = 0; i < ARRAYSIZE(endings) && !done; ++i)
            done = endings[i].dialog && IsDialogMessageW(endings[i].dialog, &msg);
        if (done) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

void hung_start(const WCHAR *ipc)
{
    HANDLE thread;
    directory = ipc;
    InitializeCriticalSection(&lock);
    thread = CreateThread(NULL, 0, hung_thread, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
    else fprintf(stderr, "hung windows are not watched: %lu\n", GetLastError());
}
