/* "win4wine Settings": the window that updates win4wine, adds a shell and
 * chooses the one of the next login. It works in every shell, with the look
 * that the shell gives to programs.
 *
 *   win4wine-settings.exe                open the window, or bring it to the front
 *   win4wine-settings.exe /new VERSION   tell in the notification area of a newer version
 *   win4wine-settings.exe /finished      tell there that an update or a new shell is
 *                                        ready, unless the window is open
 *
 * It only shows and asks. "setup-tool" beside it (a script that
 * session/linux-apps.c writes there with this program) runs w4w setup-tool
 * (w4w/internal/setuptool), which does the work, and goes on with an update
 * when this window is closed.
 *
 * bridge-wm/build.sh builds it as .local/bridge/win4wine-settings.exe. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>
#include "linuxhelper.h"

#define REPLY_BYTES 32768
#define WM_REPLY  (WM_APP + 1) /* wParam: enum op; lParam: struct reply, to be freed */
#define WM_TRAY   (WM_APP + 2)
#define WM_JOB    (WM_APP + 3) /* to the main window: look at the job again */

enum { ICON = 1 };

enum {
    ID_TABS = 100, ID_HEAD, ID_VERSION, ID_NEW, ID_LATEST, ID_NOTES, ID_UPDATE, ID_CHECK, ID_DAILY, ID_MASTER,
    ID_LIST, ID_X11, ID_WAYLAND, ID_AERO, ID_AERO_COLOR, ID_SWITCH, ID_NEXT, ID_ADD,
    ID_KIND, ID_ISO, ID_BROWSE, ID_FOUND, ID_AFTER,
    ID_BAR, ID_TEXT, ID_LOG,
    ID_STATE = 200, /* five of them, and their texts */
    ID_STEP = 210,
};

static const struct { const WCHAR *hex; const WCHAR *ja; const WCHAR *en; DWORD dwm; } aero_colors[] = {
    { L"1f8ceb", L"スカイ（既定）", L"Sky (Default)", 0xc41f8ceb },
    { L"0063b1", L"コバルト",       L"Cobalt",        0xc40063b1 },
    { L"3b4d9b", L"トワイライト",   L"Twilight",      0xc43b4d9b },
    { L"0097a7", L"シー",           L"Sea",           0xc40097a7 },
    { L"16a34a", L"エメラルド",     L"Emerald",       0xc416a34a },
    { L"d92638", L"ルビー",         L"Ruby",          0xc4d92638 },
    { L"8b3dff", L"バイオレット",   L"Violet",        0xc48b3dff },
    { L"e58a00", L"アンバー",       L"Amber",         0xc4e58a00 },
    { L"475569", L"グラファイト",   L"Graphite",      0xc4475569 },
    { L"b8dcff", L"フロスト",       L"Frost",         0xc4b8dcff },
};

enum op { OP_STATUS = 1, OP_CHECK, OP_SETTINGS, OP_PROBE, OP_START, OP_PROGRESS, OP_SEEN, OP_SWITCH, OP_SWITCH_NOW };

static HINSTANCE instance;
static BOOL japanese;
static int dpi = 96;
static HFONT font, bold, large;
static HWND window, pages[2], progress, add_window;
static WCHAR log_file[MAX_PATH], notes_url[256];
static BOOL updating;      /* a job runs */
static BOOL asked_switch;  /* its end was told */

#define T(ja, en) (japanese ? L##ja : L##en)

static int px(int n)
{
    return MulDiv(n, dpi, 96);
}

/* Asking the Linux side ------------------------------------------------------- */

struct reply {
    DWORD error;
    char text[REPLY_BYTES]; /* "key=value" lines */
};

struct call {
    HWND window;
    enum op op;
    struct request request;
};

static DWORD WINAPI caller(void *data)
{
    struct call *call = data;
    struct reply *reply = calloc(1, sizeof(*reply));

    if (reply)
    {
        reply->error = run_helper_for(NULL, L"setup-tool", &call->request, reply->text, sizeof(reply->text), 180000);
        if (!PostMessageW(call->window, WM_REPLY, call->op, (LPARAM)reply)) free(reply);
    }
    free(call);
    return 0;
}

/* OP with its arguments (KEY, VALUE, ..., NULL); WM_REPLY brings the answer. */
static void ask(HWND owner, enum op op, const WCHAR *name, ...)
{
    struct call *call = calloc(1, sizeof(*call));
    const char *key;
    HANDLE thread;
    va_list args;

    if (!call) return;
    call->window = owner;
    call->op = op;
    add_line(&call->request, "op", name);
    add_line(&call->request, "lang", japanese ? L"ja" : L"en");
    va_start(args, name);
    while ((key = va_arg(args, const char *))) add_line(&call->request, key, va_arg(args, const WCHAR *));
    va_end(args);
    if ((thread = CreateThread(NULL, 0, caller, call, 0, NULL))) CloseHandle(thread);
    else free(call);
}

/* The next value of KEY from *POSITION on (a pointer into the reply), in TEXT. */
static BOOL next_value(const char **position, const char *key, WCHAR *text, int size)
{
    size_t length = strlen(key);
    const char *line = *position, *end;

    *text = 0;
    while (line && *line)
    {
        end = strchr(line, '\n');
        if (!strncmp(line, key, length) && line[length] == '=')
        {
            const char *value = line + length + 1;
            int count = MultiByteToWideChar(CP_UTF8, 0, value, end ? (int)(end - value) : -1, text, size - 1);

            text[count] = 0;
            *position = end ? end + 1 : value + strlen(value);
            return TRUE;
        }
        line = end ? end + 1 : NULL;
    }
    return FALSE;
}

static BOOL value(const struct reply *reply, const char *key, WCHAR *text, int size)
{
    const char *position = reply->text;
    return next_value(&position, key, text, size);
}

static int number(const struct reply *reply, const char *key)
{
    WCHAR text[32];
    return value(reply, key, text, ARRAYSIZE(text)) ? _wtoi(text) : 0;
}

/* TEXT split at "|", in place: the part N. */
static WCHAR *part(WCHAR *text, int n)
{
    WCHAR *next;

    for (;; text = next + 1, n--)
    {
        next = wcschr(text, '|');
        if (!n)
        {
            if (next) *next = 0;
            return text;
        }
        if (!next) return text + wcslen(text);
    }
}

/* The Windows name of a Unix file, "" for none. */
static void dos_name(const WCHAR *path, WCHAR *out, int size)
{
    typedef WCHAR *(CDECL *get_name)(const char *);
    get_name get = (get_name)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "wine_get_dos_file_name");
    char text[MAX_PATH * 3];
    WCHAR *name;

    *out = 0;
    if (!get || !*path || !WideCharToMultiByte(CP_UNIXCP, 0, path, -1, text, sizeof(text), NULL, NULL) ||
        !(name = get(text)))
        return;
    lstrcpynW(out, name, size);
    HeapFree(GetProcessHeap(), 0, name);
}

/* And the Unix name of a Windows one. */
static BOOL unix_path(const WCHAR *path, WCHAR *out, int size)
{
    char *name = unix_name(path);
    BOOL done = name && MultiByteToWideChar(CP_UNIXCP, 0, name, -1, out, size);

    if (name) HeapFree(GetProcessHeap(), 0, name);
    return done;
}

/* Making windows -------------------------------------------------------------- */

static HWND control(HWND parent, const WCHAR *class, const WCHAR *text, DWORD style, int x, int y, int w, int h, int id)
{
    DWORD edge = !wcscmp(class, L"EDIT") || !wcscmp(class, WC_LISTVIEWW) ? WS_EX_CLIENTEDGE : 0;
    HWND made = CreateWindowExW(edge, class, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(w), px(h), parent,
                                (HMENU)(INT_PTR)id, instance, NULL);

    SendMessageW(made, WM_SETFONT, (WPARAM)font, FALSE);
    return made;
}

static HWND label(HWND parent, const WCHAR *text, int x, int y, int w, int h, int id)
{
    return control(parent, L"STATIC", text, SS_LEFT | SS_NOPREFIX, x, y, w, h, id);
}

static HWND button(HWND parent, const WCHAR *text, DWORD style, int x, int y, int w, int id)
{
    return control(parent, L"BUTTON", text, WS_TABSTOP | style, x, y, w, 26, id);
}

static HWND check_box(HWND parent, const WCHAR *text, int x, int y, int w, int id)
{
    return control(parent, L"BUTTON", text, WS_TABSTOP | BS_AUTOCHECKBOX, x, y, w, 20, id);
}

/* A dialog without a template file: its controls are made in WM_INITDIALOG. */
static HWND dialog(HWND parent, const WCHAR *title, DWORD style, int w, int h, DLGPROC procedure)
{
    struct { DLGTEMPLATE template; WORD none[4]; } empty = { { style | DS_3DLOOK, 0, 0, 0, 0, 10, 10 }, { 0 } };
    HWND made = CreateDialogIndirectParamW(instance, &empty.template, parent, procedure, 0);
    RECT rect = { 0, 0, px(w), px(h) }, over;

    if (!made) return NULL;
    if (style & WS_CHILD)
    {
        SetWindowPos(made, NULL, 0, 0, rect.right, rect.bottom, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        return made;
    }
    SetWindowTextW(made, title);
    SendMessageW(made, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(instance, MAKEINTRESOURCEW(ICON)));
    SendMessageW(made, WM_SETICON, ICON_SMALL,
                 (LPARAM)LoadImageW(instance, MAKEINTRESOURCEW(ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                    GetSystemMetrics(SM_CYSMICON), 0));
    AdjustWindowRectEx(&rect, GetWindowLongW(made, GWL_STYLE), FALSE, GetWindowLongW(made, GWL_EXSTYLE));
    w = rect.right - rect.left;
    h = rect.bottom - rect.top;
    if (!parent || !GetWindowRect(parent, &over)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &over, 0);
    SetWindowPos(made, NULL, max(0, (over.left + over.right - w) / 2), max(0, (over.top + over.bottom - h) / 2), w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    return made;
}

static void make_fonts(void)
{
    NONCLIENTMETRICSW metrics = { .cbSize = sizeof(metrics) };
    HDC dc = GetDC(NULL);
    LOGFONTW big;

    dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    font = CreateFontIndirectW(&metrics.lfMessageFont);
    big = metrics.lfMessageFont;
    big.lfWeight = FW_BOLD;
    bold = CreateFontIndirectW(&big);
    big.lfHeight = MulDiv(big.lfHeight, 4, 3);
    big.lfWeight = FW_NORMAL;
    large = CreateFontIndirectW(&big);
}

static HWND heading(HWND parent, const WCHAR *text)
{
    HWND made = label(parent, text, 16, 14, 490, 24, ID_HEAD);

    SendMessageW(made, WM_SETFONT, (WPARAM)large, FALSE);
    return made;
}

static void trouble(HWND owner, const WCHAR *text)
{
    MessageBoxW(owner, text, T("win4wine の設定", "win4wine Settings"), MB_OK | MB_ICONWARNING);
}

/* Whether REPLY is an error, which is told. */
static BOOL refused(HWND owner, const struct reply *reply)
{
    WCHAR text[1024];

    if (reply->error)
    {
        wsprintfW(text, T("win4wine の処理を呼び出せませんでした（エラー %lu）。", "win4wine's tool did not answer (error %lu)."),
                  reply->error);
        trouble(owner, text);
        return TRUE;
    }
    if (!value(reply, "error", text, ARRAYSIZE(text))) return FALSE;
    trouble(owner, text);
    return TRUE;
}

/* The progress of an update or a new shell ------------------------------------ */

static void show_progress(const struct reply *reply)
{
    WCHAR kind[16], status[16], target[128], text[1024], line[256];
    const char *position = reply->text;
    BOOL add, running;
    int i;

    if (!progress) return;
    value(reply, "job", kind, ARRAYSIZE(kind));
    value(reply, "jobstatus", status, ARRAYSIZE(status));
    value(reply, "target", target, ARRAYSIZE(target));
    add = !wcscmp(kind, L"add");
    running = !wcscmp(status, L"running");
    SetWindowTextW(progress, add ? T("シェルの追加", "Add a Shell") : T("win4wine の更新", "win4wine Update"));
    if (!*target) lstrcpyW(target, T("新しいバージョン", "the new version"));
    if (running)
        wsprintfW(text, add ? T("%s を追加しています…", "Adding %s...") : T("%s に更新しています…", "Updating to %s..."), target);
    else if (!wcscmp(status, L"done"))
        wsprintfW(text, add ? T("%s を追加しました", "%s was added") : T("%s に更新しました", "Updated to %s"), target);
    else if (!wcscmp(status, L"cancelled"))
        lstrcpyW(text, add ? T("追加をキャンセルしました", "Adding was cancelled") : T("更新をキャンセルしました", "The update was cancelled"));
    else
        lstrcpyW(text, add ? T("追加できませんでした", "The shell could not be added") : T("更新できませんでした", "The update failed"));
    SetDlgItemTextW(progress, ID_HEAD, text);
    for (i = 0; i < 5; i++)
    {
        HWND state = GetDlgItem(progress, ID_STATE + i), step = GetDlgItem(progress, ID_STEP + i);
        const WCHAR *word = L"";
        HFONT face = font;

        *line = 0;
        if (next_value(&position, "step", line, ARRAYSIZE(line)))
        {
            WCHAR *name = wcschr(line, '|');

            if (name) *name++ = 0;
            else name = line;
            if (!wcscmp(line, L"done")) word = T("完了", "Done");
            else if (!wcscmp(line, L"running")) word = T("処理中", "Running"), face = bold;
            else if (!wcscmp(line, L"failed")) word = T("失敗", "Failed"), face = bold;
            else word = T("未実行", "Waiting");
            GetWindowTextW(step, text, ARRAYSIZE(text));
            if (wcscmp(text, name)) SetWindowTextW(step, name);
        }
        else SetWindowTextW(step, L"");
        GetWindowTextW(state, text, ARRAYSIZE(text));
        if (wcscmp(text, word)) SetWindowTextW(state, word);
        if ((HFONT)SendMessageW(step, WM_GETFONT, 0, 0) != face)
        {
            SendMessageW(state, WM_SETFONT, (WPARAM)face, TRUE);
            SendMessageW(step, WM_SETFONT, (WPARAM)face, TRUE);
        }
    }
    SendDlgItemMessageW(progress, ID_BAR, PBM_SETPOS, number(reply, "percent"), 0);
    if (running)
        lstrcpyW(text, T("このウィンドウを閉じても、問題ありません。終了後に通知します。",
                         "You can close this window. You will be told when it is finished."));
    else if (!wcscmp(status, L"done"))
        lstrcpyW(text, add ? T("シェル選択から切り替えられます。", "You can switch to it on the Shell tab.")
                           : T("更新は次回ログイン時から反映されます。", "The update takes effect at the next login."));
    else if (!value(reply, "joberror", text, ARRAYSIZE(text)))
        *text = 0;
    SetDlgItemTextW(progress, ID_TEXT, text);
    if (value(reply, "log", text, ARRAYSIZE(text))) dos_name(text, log_file, ARRAYSIZE(log_file));
}

static INT_PTR CALLBACK progress_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    int i;

    (void)lparam;
    switch (message)
    {
    case WM_INITDIALOG:
        heading(hwnd, L"");
        for (i = 0; i < 5; i++)
        {
            label(hwnd, L"", 16, 50 + i * 22, 64, 20, ID_STATE + i);
            label(hwnd, L"", 84, 50 + i * 22, 420, 20, ID_STEP + i);
        }
        control(hwnd, PROGRESS_CLASSW, L"", 0, 16, 168, 488, 18, ID_BAR);
        label(hwnd, L"", 16, 198, 488, 36, ID_TEXT);
        button(hwnd, T("詳細ログ", "Details"), 0, 318, 244, 90, ID_LOG);
        button(hwnd, T("閉じる", "Close"), BS_DEFPUSHBUTTON, 414, 244, 90, IDCANCEL);
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(wparam) == ID_LOG && *log_file)
        {
            WCHAR quoted[MAX_PATH + 2];

            wsprintfW(quoted, L"\"%s\"", log_file);
            ShellExecuteW(hwnd, NULL, L"notepad.exe", quoted, NULL, SW_SHOWNORMAL);
        }
        else if (LOWORD(wparam) == IDCANCEL || LOWORD(wparam) == IDOK) DestroyWindow(hwnd);
        return TRUE;
    case WM_DESTROY:
        progress = NULL;
        if (window) SetForegroundWindow(window);
        return TRUE;
    }
    return FALSE;
}

static void open_progress(void)
{
    if (!progress)
        progress = dialog(window, L"", WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME, 520, 284, progress_procedure);
    ShowWindow(progress, SW_SHOWNORMAL);
    SetForegroundWindow(progress);
}

/* Another shell ---------------------------------------------------------------- */

static struct { WCHAR key[16], name[64], state[64], media[MAX_PATH]; BOOL current, wayland; } shells[8];
static BOOL on_wayland; /* the running session */
static int shell_count, added[8], added_count;
static WCHAR probed[MAX_PATH];

static int chosen_kind(HWND hwnd)
{
    int i = (int)SendDlgItemMessageW(hwnd, ID_KIND, CB_GETCURSEL, 0, 0);
    return i < 0 ? -1 : added[i];
}

static void probe(HWND hwnd)
{
    WCHAR name[MAX_PATH], path[MAX_PATH * 2];
    int kind = chosen_kind(hwnd);

    if (kind < 0 || !wcscmp(shells[kind].key, L"reactos")) return;
    GetDlgItemTextW(hwnd, ID_ISO, name, ARRAYSIZE(name));
    if (!wcscmp(name, probed)) return;
    lstrcpyW(probed, name);
    SetDlgItemTextW(hwnd, ID_FOUND, L"");
    if (*name && unix_path(name, path, ARRAYSIZE(path))) ask(hwnd, OP_PROBE, L"probe", "media", path, NULL);
}

static void kind_changed(HWND hwnd)
{
    int kind = chosen_kind(hwnd);
    BOOL media = kind >= 0 && wcscmp(shells[kind].key, L"reactos");
    WCHAR name[MAX_PATH];

    EnableWindow(GetDlgItem(hwnd, ID_ISO), media);
    EnableWindow(GetDlgItem(hwnd, ID_BROWSE), media);
    if (!media)
    {
        SetDlgItemTextW(hwnd, ID_FOUND, L"");
        *probed = 0;
        return;
    }
    GetDlgItemTextW(hwnd, ID_ISO, name, ARRAYSIZE(name));
    if (!*name && *shells[kind].media)
    {
        dos_name(shells[kind].media, name, ARRAYSIZE(name));
        SetDlgItemTextW(hwnd, ID_ISO, name);
    }
    probe(hwnd);
}

static void start_adding(HWND hwnd)
{
    WCHAR name[MAX_PATH], path[MAX_PATH * 2];
    int kind = chosen_kind(hwnd);
    BOOL media = kind >= 0 && wcscmp(shells[kind].key, L"reactos");

    if (kind < 0) return;
    GetDlgItemTextW(hwnd, ID_ISO, name, ARRAYSIZE(name));
    *path = 0;
    if (media && (!*name || !unix_path(name, path, ARRAYSIZE(path))))
    {
        SetDlgItemTextW(hwnd, ID_FOUND, T("利用できないISOが指定されています。", "This ISO cannot be used."));
        SetFocus(GetDlgItem(hwnd, ID_ISO));
        return;
    }
    EnableWindow(GetDlgItem(hwnd, IDOK), FALSE);
    ask(hwnd, OP_START, L"add", "shell", shells[kind].key, "media", path, "switch",
        IsDlgButtonChecked(hwnd, ID_AFTER) ? L"1" : L"0", NULL);
}

static INT_PTR CALLBACK add_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    struct reply *reply = (struct reply *)lparam;
    WCHAR text[512];
    HWND kind;
    int i;

    switch (message)
    {
    case WM_INITDIALOG:
        *probed = 0;
        heading(hwnd, T("追加するシェルを選んでください", "Choose the shell to add"));
        label(hwnd, T("シェル", "Shell"), 16, 54, 70, 20, 0);
        kind = control(hwnd, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 90, 50, 414, 200, ID_KIND);
        for (i = added_count = 0; i < shell_count; i++)
            if (!*shells[i].state)
            {
                added[added_count++] = i;
                SendMessageW(kind, CB_ADDSTRING, 0, (LPARAM)shells[i].name);
            }
        SendMessageW(kind, CB_SETCURSEL, 0, 0);
        label(hwnd, L"ISO", 16, 88, 70, 20, 0);
        control(hwnd, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, 90, 84, 318, 23, ID_ISO);
        button(hwnd, T("参照...", "Browse..."), 0, 414, 83, 90, ID_BROWSE);
        label(hwnd, L"", 16, 118, 488, 36, ID_FOUND);
        control(hwnd, L"STATIC", L"", SS_ETCHEDHORZ, 16, 158, 488, 2, 0);
        check_box(hwnd, T("追加完了後、切り替える", "Switch to it when it is added"), 16, 168, 480, ID_AFTER);
        label(hwnd, T("ReactOS を選択した場合は ISO は不要です。", "ReactOS needs no ISO."), 16, 196, 488, 20, 0);
        button(hwnd, T("追加する", "Add"), BS_DEFPUSHBUTTON, 302, 230, 98, IDOK);
        button(hwnd, T("キャンセル", "Cancel"), 0, 406, 230, 98, IDCANCEL);
        kind_changed(hwnd);
        return FALSE;
    case WM_COMMAND:
        switch (LOWORD(wparam))
        {
        case ID_KIND:
            if (HIWORD(wparam) == CBN_SELCHANGE)
            {
                *probed = 0;
                kind_changed(hwnd);
            }
            break;
        case ID_ISO:
            if (HIWORD(wparam) == EN_KILLFOCUS) probe(hwnd);
            break;
        case ID_BROWSE:
        {
            WCHAR name[MAX_PATH] = L"";
            OPENFILENAMEW open = { .lStructSize = sizeof(open), .hwndOwner = hwnd, .lpstrFile = name,
                                   .nMaxFile = MAX_PATH,
                                   .Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR };

            open.lpstrFilter = T("ISO ファイル (*.iso)\0*.iso\0すべてのファイル (*.*)\0*.*\0",
                                 "ISO files (*.iso)\0*.iso\0All files (*.*)\0*.*\0");
            if (GetOpenFileNameW(&open))
            {
                SetDlgItemTextW(hwnd, ID_ISO, name);
                probe(hwnd);
            }
            break;
        }
        case IDOK:
            start_adding(hwnd);
            break;
        case IDCANCEL:
            DestroyWindow(hwnd);
            break;
        }
        return TRUE;
    case WM_REPLY:
        if (wparam == OP_PROBE && !reply->error)
        {
            value(reply, "text", text, ARRAYSIZE(text));
            SetDlgItemTextW(hwnd, ID_FOUND, text);
            /* The shell that the ISO is for, where it can still be added. */
            value(reply, "shell", text, ARRAYSIZE(text));
            for (i = 0; i < added_count; i++)
                if (*text && !wcscmp(shells[added[i]].key, text)) SendDlgItemMessageW(hwnd, ID_KIND, CB_SETCURSEL, i, 0);
        }
        else if (wparam == OP_START)
        {
            EnableWindow(GetDlgItem(hwnd, IDOK), TRUE);
            if (!reply->error && value(reply, "error", text, ARRAYSIZE(text)))
                SetDlgItemTextW(hwnd, ID_FOUND, text);
            else if (!refused(hwnd, reply))
            {
                PostMessageW(window, WM_JOB, 1, 0);
                DestroyWindow(hwnd);
            }
        }
        free(reply);
        return TRUE;
    case WM_DESTROY:
        add_window = NULL;
        EnableWindow(window, TRUE);
        SetForegroundWindow(window);
        return TRUE;
    }
    return FALSE;
}

static void open_adding(void)
{
    if (add_window) return;
    EnableWindow(window, FALSE);
    add_window = dialog(window, T("シェルの追加", "Add a Shell"), WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME, 520, 270,
                        add_procedure);
    ShowWindow(add_window, SW_SHOW);
    SetFocus(GetDlgItem(add_window, ID_KIND));
}

/* The two pages ---------------------------------------------------------------- */

static INT_PTR CALLBACK page_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    NMHDR *notice = (NMHDR *)lparam;

    (void)hwnd;
    switch (message)
    {
    case WM_INITDIALOG:
        return FALSE;
    case WM_COMMAND: /* the main window's */
        return SendMessageW(window, message, wparam, lparam);
    case WM_NOTIFY:
        if (notice->idFrom == ID_NOTES && (notice->code == NM_CLICK || notice->code == NM_RETURN) && *notes_url)
            ShellExecuteW(window, NULL, notes_url, NULL, NULL, SW_SHOWNORMAL);
        else if (notice->idFrom == ID_LIST) return SendMessageW(window, message, wparam, lparam);
        return TRUE;
    }
    return FALSE;
}

/* The marks before the shells: radio buttons as the theme draws them. */
static HIMAGELIST radio_buttons(void)
{
    int size = px(16), i;
    HIMAGELIST list = ImageList_Create(size, size, ILC_COLOR24 | ILC_MASK, 2, 0);
    HTHEME theme = OpenThemeData(NULL, L"BUTTON");
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);

    for (i = 0; i < 2; i++)
    {
        HBITMAP bitmap = CreateCompatibleBitmap(screen, size, size);
        HGDIOBJ old = SelectObject(dc, bitmap);
        RECT all = { 0, 0, size, size }, mark = { px(1), px(1), size - px(2), size - px(2) };

        FillRect(dc, &all, GetSysColorBrush(COLOR_WINDOW));
        if (theme) DrawThemeBackground(theme, dc, 2 /* BP_RADIOBUTTON */, i ? 5 : 1, &mark, NULL);
        else DrawFrameControl(dc, &mark, DFC_BUTTON, DFCS_BUTTONRADIO | (i ? DFCS_CHECKED : 0));
        SelectObject(dc, old);
        ImageList_Add(list, bitmap, NULL);
        DeleteObject(bitmap);
    }
    if (theme) CloseThemeData(theme);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
    return list;
}

static void make_update_page(HWND page)
{
    heading(page, T("新しいバージョンを確認しています…", "Looking for a new version..."));
    label(page, T("現在のバージョン", "This version"), 16, 50, 120, 20, 0);
    label(page, L"", 140, 50, 360, 20, ID_VERSION);
    label(page, T("新しいバージョン", "New version"), 16, 72, 120, 20, ID_NEW);
    ShowWindow(GetDlgItem(page, ID_NEW), SW_HIDE);
    label(page, L"", 140, 72, 190, 20, ID_LATEST);
    ShowWindow(control(page, WC_LINK, T("<a>変更点を見る</a>", "<a>What is new</a>"), WS_TABSTOP, 340, 72, 160, 20, ID_NOTES), SW_HIDE);
    button(page, T("更新する", "Update"), BS_DEFPUSHBUTTON, 16, 104, 120, ID_UPDATE);
    button(page, T("もう一度確認", "Check Again"), 0, 144, 104, 120, ID_CHECK);
    EnableWindow(GetDlgItem(page, ID_UPDATE), FALSE);
    EnableWindow(GetDlgItem(page, ID_CHECK), FALSE);
    label(page, T("更新中も作業は続けられます。更新は次回ログイン時から反映されます。\n更新には管理者のパスワードが必要です。",
                  "You can go on working during the update. It takes effect at the next login.\nIt needs an administrator's password."),
          16, 144, 490, 40, 0);
    control(page, L"STATIC", L"", SS_ETCHEDHORZ, 16, 194, 490, 2, 0);
    check_box(page, T("1 日に 1 回、新しいバージョンを確認して知らせる", "Look for a new version once a day and tell me"), 16, 206, 490, ID_DAILY);
    check_box(page, T("開発中のバージョン（master）も対象にする", "Also take versions in development (master)"), 16, 230, 490, ID_MASTER);
}

static void make_shell_page(HWND page)
{
    static const int widths[] = { 210, 80, 180 };
    HWND list;
    int i;

    heading(page, T("使うシェルを選んでください", "Choose the shell to use"));
    list = control(page, WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                   16, 46, 490, 88, ID_LIST);
    SendMessageW(list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
    SendMessageW(list, LVM_SETIMAGELIST, LVSIL_SMALL, (LPARAM)radio_buttons());
    for (i = 0; i < 3; i++)
    {
        LVCOLUMNW column = { .mask = LVCF_WIDTH, .cx = px(widths[i]) };

        SendMessageW(list, LVM_INSERTCOLUMNW, i, (LPARAM)&column);
    }
    label(page, T("画面の方式", "Display"), 16, 141, 80, 18, 0);
    control(page, L"BUTTON", L"X11", WS_TABSTOP | WS_GROUP | BS_AUTORADIOBUTTON, 100, 139, 70, 20, ID_X11);
    control(page, L"BUTTON", T("Wayland（実験的）", "Wayland (experimental)"), BS_AUTORADIOBUTTON, 176, 139, 200, 20, ID_WAYLAND);
    EnableWindow(GetDlgItem(page, ID_X11), FALSE);
    EnableWindow(GetDlgItem(page, ID_WAYLAND), FALSE);
    check_box(page, T("Windows 7 で Aero ガラス効果を使う（X11）", "Use Aero glass effects in Windows 7 (X11)"), 16, 163, 290, ID_AERO);
    EnableWindow(GetDlgItem(page, ID_AERO), FALSE);
    HWND color_box = control(page, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, 312, 161, 194, 180, ID_AERO_COLOR);
    for (i = 0; i < (int)ARRAYSIZE(aero_colors); i++)
        SendMessageW(color_box, CB_ADDSTRING, 0, (LPARAM)(japanese ? aero_colors[i].ja : aero_colors[i].en));
    SendMessageW(color_box, CB_SETCURSEL, 0, 0);
    EnableWindow(color_box, FALSE);
    button(page, T("ログアウトして切り替える", "Log Off and Switch"), BS_DEFPUSHBUTTON | WS_GROUP, 16, 188, 170, ID_SWITCH);
    button(page, T("次のログインから使う", "Use From the Next Login"), 0, 192, 188, 160, ID_NEXT);
    button(page, T("シェルを追加...", "Add a Shell..."), 0, 358, 188, 148, ID_ADD);
    EnableWindow(GetDlgItem(page, ID_SWITCH), FALSE);
    EnableWindow(GetDlgItem(page, ID_NEXT), FALSE);
    EnableWindow(GetDlgItem(page, ID_ADD), FALSE);
    label(page, T("ログイン画面も、選んだシェルのものに変更されます。ファイルとシェルに依存しないアプリケーションと設定は共通です。",
                  "The login screen changes to the chosen shell's too. Files, and the programs and settings that do not belong to a shell, are the same in all of them."),
          16, 222, 490, 40, 0);
}

static int selected_shell(void)
{
    return (int)SendDlgItemMessageW(pages[1], ID_LIST, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
}

/* The buttons for the chosen shell and kind of session. */
static void choice_changed(void)
{
    int chosen = selected_shell();
    BOOL there = chosen >= 0 && *shells[chosen].state;
    BOOL other = there && (!shells[chosen].current || IsDlgButtonChecked(pages[1], ID_WAYLAND) != (UINT)on_wayland);

    /* What is in use can only be kept for the next login. */
    EnableWindow(GetDlgItem(pages[1], ID_SWITCH), other && !updating);
    EnableWindow(GetDlgItem(pages[1], ID_NEXT), there);
}

static void selection_changed(void)
{
    static int before = -1;
    int chosen = selected_shell(), i;
    BOOL there = chosen >= 0 && *shells[chosen].state, wayland = there && shells[chosen].wayland;

    for (i = 0; i < shell_count; i++)
    {
        LVITEMW item = { .mask = LVIF_IMAGE, .iItem = i, .iImage = i == chosen };

        SendDlgItemMessageW(pages[1], ID_LIST, LVM_SETITEMW, 0, (LPARAM)&item);
    }
    /* Another shell starts with the running kind of session, where it has it. */
    if (chosen != before || !wayland)
        CheckRadioButton(pages[1], ID_X11, ID_WAYLAND, wayland && on_wayland ? ID_WAYLAND : ID_X11);
    before = chosen;
    EnableWindow(GetDlgItem(pages[1], ID_X11), there);
    EnableWindow(GetDlgItem(pages[1], ID_WAYLAND), wayland);
    BOOL aero_ok = there && !wcscmp(shells[chosen].key, L"win7") && !IsDlgButtonChecked(pages[1], ID_WAYLAND);
    EnableWindow(GetDlgItem(pages[1], ID_AERO), aero_ok);
    EnableWindow(GetDlgItem(pages[1], ID_AERO_COLOR), aero_ok && IsDlgButtonChecked(pages[1], ID_AERO));
    choice_changed();
}

static void show_status(const struct reply *reply)
{
    const char *position = reply->text;
    WCHAR text[1024], language[64], last[16] = L"", in_use[16];
    HWND list = GetDlgItem(pages[1], ID_LIST);
    int chosen = selected_shell(), current = 0, missing = 0;

    value(reply, "version", text, ARRAYSIZE(text));
    SetDlgItemTextW(pages[0], ID_VERSION, text);
    CheckDlgButton(pages[0], ID_DAILY, number(reply, "daily"));
    CheckDlgButton(pages[0], ID_MASTER, number(reply, "master"));
    CheckDlgButton(pages[1], ID_AERO, number(reply, "aero"));
    if (value(reply, "aero_color", text, ARRAYSIZE(text)))
    {
        int ci = 0;
        for (int j = 0; j < (int)ARRAYSIZE(aero_colors); j++)
            if (!_wcsicmp(text, aero_colors[j].hex)) { ci = j; break; }
        SendDlgItemMessageW(pages[1], ID_AERO_COLOR, CB_SETCURSEL, ci, 0);
    }
    value(reply, "current", in_use, ARRAYSIZE(in_use));
    value(reply, "display", text, ARRAYSIZE(text));
    on_wayland = !wcscmp(text, L"wayland");
    if (chosen >= 0) lstrcpyW(last, shells[chosen].key);
    SendMessageW(list, LVM_DELETEALLITEMS, 0, 0);
    for (shell_count = 0; shell_count < (int)ARRAYSIZE(shells) && next_value(&position, "shell", text, ARRAYSIZE(text));
         shell_count++)
    {
        WCHAR copy[1024];
        LVITEMW item = { .mask = LVIF_TEXT | LVIF_IMAGE, .iItem = shell_count };

#define PART(n, to) lstrcpyW(copy, text), lstrcpynW(to, part(copy, n), ARRAYSIZE(to))
        PART(0, shells[shell_count].key);
        PART(1, shells[shell_count].name);
        PART(2, language);
        PART(3, shells[shell_count].state);
        PART(4, shells[shell_count].media);
#undef PART
        shells[shell_count].current = *in_use && !wcscmp(in_use, shells[shell_count].key);
        shells[shell_count].wayland = FALSE;
        item.pszText = shells[shell_count].name;
        SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item);
        item.mask = LVIF_TEXT;
        item.iSubItem = 1;
        item.pszText = language;
        SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&item);
        item.iSubItem = 2;
        item.pszText = shells[shell_count].state;
        SendMessageW(list, LVM_SETITEMW, 0, (LPARAM)&item);
        if (*last ? !wcscmp(last, shells[shell_count].key) : shells[shell_count].current) current = shell_count;
        missing += !*shells[shell_count].state;
    }
    for (position = reply->text; next_value(&position, "wayland", text, ARRAYSIZE(text)); )
        for (chosen = 0; chosen < shell_count; chosen++)
            if (!wcscmp(text, shells[chosen].key)) shells[chosen].wayland = TRUE;
    if (shell_count)
    {
        LVITEMW item = { .state = LVIS_SELECTED | LVIS_FOCUSED, .stateMask = LVIS_SELECTED | LVIS_FOCUSED };

        SendMessageW(list, LVM_SETITEMSTATE, current, (LPARAM)&item);
    }
    EnableWindow(GetDlgItem(pages[1], ID_ADD), missing && !updating);
    selection_changed();
}

/* The main window -------------------------------------------------------------- */

static void look(void)
{
    SetDlgItemTextW(pages[0], ID_HEAD, T("新しいバージョンを確認しています…", "Looking for a new version..."));
    EnableWindow(GetDlgItem(pages[0], ID_UPDATE), FALSE);
    EnableWindow(GetDlgItem(pages[0], ID_CHECK), FALSE);
    ask(window, OP_CHECK, L"check", NULL);
}

static void show_check(const struct reply *reply)
{
    WCHAR latest[128], text[512];
    BOOL found = !reply->error && !value(reply, "error", text, ARRAYSIZE(text)), newer = number(reply, "available");

    EnableWindow(GetDlgItem(pages[0], ID_CHECK), !updating);
    EnableWindow(GetDlgItem(pages[0], ID_UPDATE), found && newer && !updating);
    value(reply, "latest", latest, ARRAYSIZE(latest));
    value(reply, "url", notes_url, ARRAYSIZE(notes_url));
    ShowWindow(GetDlgItem(pages[0], ID_NEW), found && newer ? SW_SHOW : SW_HIDE);
    if (!found)
    {
        if (reply->error) lstrcpyW(text, T("新しいバージョンを確認できませんでした。", "Could not look for a new version."));
        SetDlgItemTextW(pages[0], ID_HEAD, T("確認できませんでした", "Could not check"));
        SetDlgItemTextW(pages[0], ID_LATEST, L"");
        ShowWindow(GetDlgItem(pages[0], ID_NOTES), SW_HIDE);
        if (GetForegroundWindow() == window) trouble(window, text);
        return;
    }
    if (newer) wsprintfW(text, T("新しいバージョン %s があります", "The new version %s is available"), latest);
    else lstrcpyW(text, T("ご利用の win4wine は最新です", "Your win4wine is up to date"));
    SetDlgItemTextW(pages[0], ID_HEAD, text);
    SetDlgItemTextW(pages[0], ID_LATEST, newer ? latest : L"");
    ShowWindow(GetDlgItem(pages[0], ID_NOTES), newer ? SW_SHOW : SW_HIDE);
}

static void log_off(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES privileges = { .PrivilegeCount = 1, .Privileges[0].Attributes = SE_PRIVILEGE_ENABLED };

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token))
    {
        LookupPrivilegeValueW(NULL, L"SeShutdownPrivilege", &privileges.Privileges[0].Luid);
        AdjustTokenPrivileges(token, FALSE, &privileges, 0, NULL, NULL);
        CloseHandle(token);
    }
    ExitWindowsEx(EWX_LOGOFF, 0);
}

static void job_changed(const struct reply *reply)
{
    WCHAR kind[16], status[16], target[64], text[256];
    BOOL was = updating, done;

    value(reply, "job", kind, ARRAYSIZE(kind));
    value(reply, "jobstatus", status, ARRAYSIZE(status));
    updating = *kind && !wcscmp(status, L"running");
    if (!*kind)
    {
        KillTimer(window, 1);
        return;
    }
    if (updating)
    {
        SetTimer(window, 1, 1000, NULL);
        if (!was)
        {
            asked_switch = FALSE;
            open_progress();
            EnableWindow(GetDlgItem(pages[0], ID_UPDATE), FALSE);
            EnableWindow(GetDlgItem(pages[0], ID_CHECK), FALSE);
            EnableWindow(GetDlgItem(pages[1], ID_ADD), FALSE);
            selection_changed();
        }
    }
    else if (!progress) open_progress();
    show_progress(reply);
    if (updating || asked_switch) return;
    KillTimer(window, 1);
    asked_switch = TRUE; /* once for each job */
    done = !wcscmp(status, L"done");
    ask(window, OP_SEEN, L"seen", NULL);
    ask(window, OP_STATUS, L"status", NULL);
    look();
    if (done && number(reply, "jobswitch"))
    {
        value(reply, "target", target, ARRAYSIZE(target));
        wsprintfW(text, T("%s を追加しました。ログアウトして切り替えますか?", "%s was added. Log off and switch to it now?"), target);
        if (MessageBoxW(progress ? progress : window, text, T("シェルの追加", "Add a Shell"), MB_YESNO | MB_ICONQUESTION) == IDYES)
            log_off();
    }
}

static INT_PTR CALLBACK main_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    struct reply *reply = (struct reply *)lparam;
    NMHDR *notice = (NMHDR *)lparam;
    TCITEMW tab = { .mask = TCIF_TEXT };
    WCHAR told[1024];
    HWND tabs;
    RECT rect;
    int i;

    switch (message)
    {
    case WM_INITDIALOG:
        window = hwnd;
        tabs = control(hwnd, WC_TABCONTROLW, L"", WS_TABSTOP | WS_CLIPSIBLINGS, 8, 8, 540, 310, ID_TABS);
        tab.pszText = (WCHAR *)T("更新", "Update");
        SendMessageW(tabs, TCM_INSERTITEMW, 0, (LPARAM)&tab);
        tab.pszText = (WCHAR *)T("シェル選択", "Shell");
        SendMessageW(tabs, TCM_INSERTITEMW, 1, (LPARAM)&tab);
        SetRect(&rect, px(8), px(8), px(548), px(318));
        SendMessageW(tabs, TCM_ADJUSTRECT, FALSE, (LPARAM)&rect);
        for (i = 0; i < 2; i++)
        {
            pages[i] = dialog(hwnd, NULL, WS_CHILD | WS_CLIPSIBLINGS | DS_CONTROL, 10, 10, page_procedure);
            SetWindowLongW(pages[i], GWL_EXSTYLE, GetWindowLongW(pages[i], GWL_EXSTYLE) | WS_EX_CONTROLPARENT);
            EnableThemeDialogTexture(pages[i], ETDT_ENABLETAB);
            SetWindowPos(pages[i], HWND_TOP, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                         i ? SWP_NOACTIVATE : SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        make_update_page(pages[0]);
        make_shell_page(pages[1]);
        button(hwnd, T("閉じる", "Close"), 0, 458, 328, 90, IDCANCEL);
        ask(hwnd, OP_STATUS, L"status", NULL);
        ask(hwnd, OP_PROGRESS, L"progress", NULL);
        look();
        return FALSE;
    case WM_NOTIFY:
        if (notice->idFrom == ID_TABS && notice->code == TCN_SELCHANGE)
        {
            i = (int)SendMessageW(notice->hwndFrom, TCM_GETCURSEL, 0, 0);
            ShowWindow(pages[i], SW_SHOW);
            ShowWindow(pages[!i], SW_HIDE);
        }
        else if (notice->idFrom == ID_LIST && notice->code == LVN_ITEMCHANGED &&
                 (((NMLISTVIEW *)notice)->uChanged & LVIF_STATE) &&
                 (((NMLISTVIEW *)notice)->uNewState & LVIS_SELECTED))
            selection_changed();
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wparam))
        {
        case ID_UPDATE:
            EnableWindow(GetDlgItem(pages[0], ID_UPDATE), FALSE);
            ask(hwnd, OP_START, L"update", NULL);
            break;
        case ID_CHECK:
            look();
            break;
        case ID_DAILY:
        case ID_MASTER:
            ask(hwnd, LOWORD(wparam) == ID_MASTER ? OP_SETTINGS : 0, L"settings", "daily",
                IsDlgButtonChecked(pages[0], ID_DAILY) ? L"1" : L"0", "master",
                IsDlgButtonChecked(pages[0], ID_MASTER) ? L"1" : L"0", NULL);
            break;
        case ID_AERO:
        {
            BOOL on = IsDlgButtonChecked(pages[1], ID_AERO);
            EnableWindow(GetDlgItem(pages[1], ID_AERO_COLOR), on);
            ask(hwnd, 0, L"settings", "daily", IsDlgButtonChecked(pages[0], ID_DAILY) ? L"1" : L"0",
                "master", IsDlgButtonChecked(pages[0], ID_MASTER) ? L"1" : L"0",
                "aero", on ? L"1" : L"0", NULL);
            break;
        }
        case ID_AERO_COLOR:
            if (HIWORD(wparam) == CBN_SELCHANGE)
            {
                int ci = (int)SendDlgItemMessageW(pages[1], ID_AERO_COLOR, CB_GETCURSEL, 0, 0);
                if (ci >= 0 && ci < (int)ARRAYSIZE(aero_colors))
                {
                    HKEY hk;
                    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", 0, NULL, 0, KEY_SET_VALUE, NULL, &hk, NULL) == ERROR_SUCCESS)
                    {
                        DWORD c = aero_colors[ci].dwm, bal = 45, opq = 0;
                        RegSetValueExW(hk, L"ColorizationColor", 0, REG_DWORD, (const BYTE *)&c, sizeof(c));
                        RegSetValueExW(hk, L"ColorizationColorBalance", 0, REG_DWORD, (const BYTE *)&bal, sizeof(bal));
                        RegSetValueExW(hk, L"ColorizationOpaqueBlend", 0, REG_DWORD, (const BYTE *)&opq, sizeof(opq));
                        RegCloseKey(hk);
                    }
                    ask(hwnd, 0, L"settings", "daily", IsDlgButtonChecked(pages[0], ID_DAILY) ? L"1" : L"0",
                        "master", IsDlgButtonChecked(pages[0], ID_MASTER) ? L"1" : L"0",
                        "aero", IsDlgButtonChecked(pages[1], ID_AERO) ? L"1" : L"0",
                        "aero_color", aero_colors[ci].hex, NULL);
                }
            }
            break;
        case ID_X11:
        case ID_WAYLAND:
            if ((i = selected_shell()) >= 0)
            {
                BOOL aero_ok = *shells[i].state && !wcscmp(shells[i].key, L"win7") && !IsDlgButtonChecked(pages[1], ID_WAYLAND);
                EnableWindow(GetDlgItem(pages[1], ID_AERO), aero_ok);
                EnableWindow(GetDlgItem(pages[1], ID_AERO_COLOR), aero_ok && IsDlgButtonChecked(pages[1], ID_AERO));
            }
            choice_changed();
            break;
        case ID_SWITCH:
        case ID_NEXT:
            if ((i = selected_shell()) >= 0)
                ask(hwnd, LOWORD(wparam) == ID_SWITCH ? OP_SWITCH_NOW : OP_SWITCH, L"switch", "shell", shells[i].key,
                    "display", IsDlgButtonChecked(pages[1], ID_WAYLAND) ? L"wayland" : L"x11", NULL);
            break;
        case ID_ADD:
            open_adding();
            break;
        case IDCANCEL:
            DestroyWindow(hwnd);
            break;
        }
        return TRUE;
    case WM_TIMER:
        if (wparam == 1) ask(hwnd, OP_PROGRESS, L"progress", NULL);
        return TRUE;
    case WM_JOB:
        updating = asked_switch = FALSE;
        ask(hwnd, OP_PROGRESS, L"progress", NULL);
        return TRUE;
    case WM_REPLY:
        switch (wparam)
        {
        case OP_STATUS:
            if (!refused(hwnd, reply)) show_status(reply);
            break;
        case OP_CHECK:
            show_check(reply);
            break;
        case OP_SETTINGS: /* another kind of version */
            if (!refused(hwnd, reply)) look();
            break;
        case OP_START:
            if (refused(hwnd, reply)) EnableWindow(GetDlgItem(pages[0], ID_UPDATE), TRUE);
            else
            {
                updating = asked_switch = FALSE;
                ask(hwnd, OP_PROGRESS, L"progress", NULL);
            }
            break;
        case OP_PROGRESS:
            if (!reply->error) job_changed(reply);
            break;
        case OP_SWITCH:
        case OP_SWITCH_NOW:
            if (refused(hwnd, reply)) break;
            /* Done, with something to know: the login screen that stays. */
            if (value(reply, "notice", told, ARRAYSIZE(told)))
                MessageBoxW(hwnd, told, T("win4wine の設定", "win4wine Settings"), MB_OK | MB_ICONINFORMATION);
            if (wparam == OP_SWITCH_NOW) log_off();
            else ask(hwnd, OP_STATUS, L"status", NULL);
            break;
        }
        free(reply);
        return TRUE;
    case WM_DESTROY:
        window = NULL;
        PostQuitMessage(0);
        return TRUE;
    }
    return FALSE;
}

static void open_window(void)
{
    window = dialog(NULL, T("win4wine の設定", "win4wine Settings"),
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN, 556, 364, main_procedure);
    ShowWindow(window, SW_SHOWNORMAL);
    SetForegroundWindow(window);
    SetFocus(GetDlgItem(window, ID_TABS));
}

/* The notification area ---------------------------------------------------------- */

/* The size of Windows 2000's: it and XP take a balloon in no later one but XP's. */
static NOTIFYICONDATAW tray = { .cbSize = NOTIFYICONDATAW_V2_SIZE, .uID = 1 };

static void balloon(const WCHAR *title, const WCHAR *text, DWORD icon)
{
    tray.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_INFO;
    tray.uCallbackMessage = WM_TRAY;
    tray.hIcon = LoadImageW(instance, MAKEINTRESOURCEW(ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                            GetSystemMetrics(SM_CYSMICON), 0);
    lstrcpynW(tray.szTip, title, ARRAYSIZE(tray.szTip));
    lstrcpynW(tray.szInfoTitle, title, ARRAYSIZE(tray.szInfoTitle));
    lstrcpynW(tray.szInfo, text, ARRAYSIZE(tray.szInfo));
    tray.uTimeout = 30000;
    tray.dwInfoFlags = icon;
    Shell_NotifyIconW(NIM_ADD, &tray);
}

static void tell_finished(const struct reply *reply)
{
    WCHAR kind[16], status[16], target[64], title[128], text[256];
    BOOL add, done;

    value(reply, "job", kind, ARRAYSIZE(kind));
    value(reply, "jobstatus", status, ARRAYSIZE(status));
    value(reply, "target", target, ARRAYSIZE(target));
    if (reply->error || !*kind || !wcscmp(status, L"running"))
    {
        PostQuitMessage(0);
        return;
    }
    add = !wcscmp(kind, L"add");
    done = !wcscmp(status, L"done");
    if (done)
    {
        wsprintfW(title, add ? T("%s を追加しました", "%s was added") : T("%s に更新しました", "Updated to %s"), target);
        lstrcpyW(text, add ? T("アイコンをクリックすると、シェルを切り替えられます。", "Click the icon to switch to it.")
                           : T("更新は次回ログイン時から反映されます。", "The update takes effect at the next login."));
    }
    else
    {
        lstrcpyW(title, add ? T("追加できませんでした", "The shell could not be added") : T("更新できませんでした", "The update failed"));
        lstrcpyW(text, T("アイコンをクリックすると、詳細を表示します。", "Click the icon for details."));
    }
    balloon(title, text, done ? NIIF_INFO : NIIF_WARNING);
}

static LRESULT CALLBACK tray_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message)
    {
    case WM_REPLY:
        tell_finished((struct reply *)lparam);
        free((void *)lparam);
        return 0;
    case WM_TRAY:
        if (lparam == NIN_BALLOONUSERCLICK || lparam == WM_LBUTTONUP)
        {
            Shell_NotifyIconW(NIM_DELETE, &tray);
            KillTimer(hwnd, 1);
            if (!window) open_window();
        }
        return 0;
    case WM_TIMER: /* nobody looked: the window tells it when it is opened */
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void open_tray(const WCHAR *version)
{
    WNDCLASSW class = { .lpfnWndProc = tray_procedure, .hInstance = instance, .lpszClassName = L"Win4WineSettingsTray" };
    WCHAR title[128];

    RegisterClassW(&class);
    tray.hWnd = CreateWindowW(class.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, instance, NULL);
    SetTimer(tray.hWnd, 1, 10 * 60 * 1000, NULL);
    if (!version)
    {
        ask(tray.hWnd, OP_PROGRESS, L"progress", NULL);
        return;
    }
    wsprintfW(title, T("新しいバージョン %.60s があります", "The new version %.60s is available"), version);
    balloon(title, T("アイコンをクリックすると、win4wine を更新できます。", "Click the icon to update win4wine."), NIIF_INFO);
}

int WINAPI wWinMain(HINSTANCE self, HINSTANCE previous, WCHAR *line, int show)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_LINK_CLASS };
    int count = 0;
    WCHAR **args = CommandLineToArgvW(GetCommandLineW(), &count);
    HWND open;
    MSG message;

    (void)previous;
    (void)line;
    (void)show;
    instance = self;
    japanese = PRIMARYLANGID(GetUserDefaultLangID()) == LANG_JAPANESE;
    InitCommonControlsEx(&controls);
    open = FindWindowW(NULL, T("win4wine の設定", "win4wine Settings"));
    if (args && count > 1)
    {
        if (open) return 0; /* it shows it */
        make_fonts();
        open_tray(!wcscmp(args[1], L"/new") && count > 2 ? args[2] : NULL);
    }
    else if (open)
    {
        ShowWindow(open, SW_RESTORE);
        SetForegroundWindow(GetLastActivePopup(open));
        return 0;
    }
    else
    {
        make_fonts();
        open_window();
    }
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        if (add_window && IsDialogMessageW(add_window, &message)) continue;
        if (progress && IsDialogMessageW(progress, &message)) continue;
        if (window && IsDialogMessageW(window, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
