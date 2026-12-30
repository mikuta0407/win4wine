/* file-dialog.exe: the session's own Open, Save and Browse for Folder dialogs, for Linux applications.
 *
 * .local/bridge/file-dialog (session/file-dialog.c) starts it and tells it on standard input what
 * the application wants, one "KEY=VALUE" a line with values escaped as in URIs, then "show":
 *   mode=open|save|folder|create-folder, title, accept (a label, mnemonics as "&"), parent (the
 *   application's window, an X id in hexadecimal), folder and select (Linux paths), place (a Linux
 *   path), file-name, suffix, filter (a name) with its glob lines, selected-filter (a number),
 *   app (whose last folder it is), multiple, hidden, confirm, no-new-folders.
 * Answers on standard output: file (a Linux path) and filter, then "accept", or "cancel". Later
 * lines: "raise". The end of the input closes the dialog. An end without an answer means that
 * there is no dialog, and the application shows its own.
 *
 * From Windows Vista on it is the item dialog (IFileDialog), before it GetOpenFileName, and that
 * of Windows 3.x in the shells before Windows 95. */
#define COBJMACROS
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hung.h"

#define MAX_FILTERS 256
#define MAX_ITEMS 512
#define FILES_SIZE 65536

static WCHAR *mode, *title, *accept_label, *folder, *file_name, *suffix, *app;
static WCHAR *selected[MAX_ITEMS], *places[64];
static unsigned select_count, place_count, filter_count, selected_filter;
static COMDLG_FILTERSPEC filters[MAX_FILTERS];
static BOOL multiple, hidden, confirm, no_new_folders;
static unsigned long parent_xid;
static HWND owner;
static DWORD main_thread;
static BOOL closing;

static char *(CDECL *unix_name)(LPCWSTR);
static WCHAR *(CDECL *dos_name)(LPCSTR);

/* ---- Requests and answers ---- */

static char *unescape(char *text)
{
    char *in = text, *out = text;
    while (*in)
    {
        unsigned value;
        if (*in == '%' && sscanf(in + 1, "%2x", &value) == 1 && in[1] && in[2]) { *out++ = (char)value; in += 3; }
        else *out++ = *in++;
    }
    *out = 0;
    return text;
}

static WCHAR *wide(const char *text)
{
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    WCHAR *result = malloc(length * sizeof(WCHAR));
    if (result) MultiByteToWideChar(CP_UTF8, 0, text, -1, result, length);
    return result;
}

static WCHAR *dos_path(const char *path)
{
    WCHAR *name = dos_name(path), *copy = name ? _wcsdup(name) : NULL;
    if (name) HeapFree(GetProcessHeap(), 0, name);
    return copy;
}

/* A line of standard input without its end, NULL at the end. stdio is not used, for its waits. */
static char *read_line(void)
{
    static char buffer[4096];
    static DWORD have, at;
    char *line = NULL;
    size_t length = 0, size = 0;
    for (;;)
    {
        if (at == have)
        {
            at = 0;
            if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer, sizeof(buffer), &have, NULL)) have = 0;
            if (!have) { free(line); return NULL; }
        }
        if (length + 1 >= size)
        {
            char *more = realloc(line, size = size ? size * 2 : 256);
            if (!more) { free(line); return NULL; }
            line = more;
        }
        if ((line[length] = buffer[at++]) == '\n') { line[length] = 0; return line; }
        length++;
    }
}

static void write_all(const char *text, DWORD left)
{
    DWORD written;
    while (left && WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), text, left, &written, NULL) && written)
        { text += written; left -= written; }
}

static void say(const char *key, const char *value)
{
    static const char digits[] = "0123456789ABCDEF";
    char *line = malloc(strlen(key) + (value ? 3 * strlen(value) : 0) + 3), *out = line;
    if (!line) return;
    out += sprintf(out, "%s", key);
    if (value)
    {
        *out++ = '=';
        for (; *value; value++)
            if ((unsigned char)*value <= 32 || *value == '%') { *out++ = '%'; *out++ = digits[*value >> 4 & 15]; *out++ = digits[*value & 15]; }
            else *out++ = *value;
    }
    *out++ = '\n';
    write_all(line, (DWORD)(out - line));
    free(line);
}

static BOOL say_file(const WCHAR *path)
{
    char *name = unix_name(path);
    if (!name) return FALSE;
    say("file", name);
    HeapFree(GetProcessHeap(), 0, name);
    return TRUE;
}

static BOOL read_request(void)
{
    char *line;
    while ((line = read_line()))
    {
        char *value = strchr(line, '=');
        if (!strcmp(line, "show")) { free(line); return mode != NULL; }
        if (value) *value++ = 0;
        else value = line + strlen(line);
        unescape(value);
        if (!strcmp(line, "mode")) mode = wide(value);
        else if (!strcmp(line, "title")) title = wide(value);
        else if (!strcmp(line, "accept")) accept_label = wide(value);
        else if (!strcmp(line, "parent")) parent_xid = strtoul(value, NULL, 16);
        else if (!strcmp(line, "folder")) folder = dos_path(value);
        else if (!strcmp(line, "file-name")) file_name = wide(value);
        else if (!strcmp(line, "suffix")) suffix = wide(value);
        else if (!strcmp(line, "app")) app = wide(value);
        else if (!strcmp(line, "select") && select_count < MAX_ITEMS)
            { if ((selected[select_count] = dos_path(value))) select_count++; }
        else if (!strcmp(line, "place") && place_count < ARRAYSIZE(places))
            { if ((places[place_count] = dos_path(value))) place_count++; }
        else if (!strcmp(line, "filter") && filter_count < MAX_FILTERS)
            filters[filter_count++].pszName = wide(value);
        else if (!strcmp(line, "glob") && filter_count)
        {
            COMDLG_FILTERSPEC *filter = &filters[filter_count - 1];
            WCHAR *glob = wide(value), *all;
            size_t length = (filter->pszSpec ? wcslen(filter->pszSpec) + 1 : 0) + wcslen(glob) + 1;
            if ((all = malloc(length * sizeof(WCHAR))))
            {
                swprintf(all, length, L"%ls%ls%ls", filter->pszSpec ? filter->pszSpec : L"", filter->pszSpec ? L";" : L"", glob);
                free((void *)filter->pszSpec);
                filter->pszSpec = all;
            }
            free(glob);
        }
        else if (!strcmp(line, "selected-filter")) selected_filter = strtoul(value, NULL, 10);
        else if (!strcmp(line, "multiple")) multiple = TRUE;
        else if (!strcmp(line, "hidden")) hidden = TRUE;
        else if (!strcmp(line, "confirm")) confirm = TRUE;
        else if (!strcmp(line, "no-new-folders")) no_new_folders = TRUE;
        free(line);
    }
    return FALSE;
}

/* ---- The dialog from outside ---- */

static BOOL CALLBACK raise_window(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if (!IsWindowVisible(hwnd) || !IsWindowEnabled(hwnd)) return TRUE;
    SwitchToThisWindow(hwnd, TRUE);
    return FALSE;
}

static BOOL CALLBACK cancel_window(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if (IsWindowVisible(hwnd) && IsWindowEnabled(hwnd)) PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0);
    return TRUE;
}

static DWORD WINAPI watch(void *unused)
{
    char *line;
    int tries;
    (void)unused;
    while ((line = read_line()))
    {
        if (!strcmp(line, "raise")) EnumThreadWindows(main_thread, raise_window, 0);
        free(line);
    }
    closing = TRUE;
    for (tries = 0; tries < 20; tries++) { EnumThreadWindows(main_thread, cancel_window, 0); Sleep(100); }
    if (owner) EnableWindow(owner, TRUE);
    ExitProcess(0);
}

static BOOL CALLBACK find_owner(HWND hwnd, LPARAM unused)
{
    (void)unused;
    if ((unsigned long)(ULONG_PTR)GetPropW(hwnd, LINUX_WINDOW) != parent_xid) return TRUE;
    owner = hwnd;
    return FALSE;
}

/* A new program's window: the application's had the input until now, and is no window of Windows'. */
static void CALLBACK to_front(HWND hwnd, UINT message, UINT_PTR id, DWORD time)
{
    static int tries;
    (void)message; (void)time;
    if (GetWindowThreadProcessId(GetForegroundWindow(), NULL) == main_thread) KillTimer(hwnd, id);
    else
    {
        EnumThreadWindows(main_thread, raise_window, 0);
        if (++tries > 20) KillTimer(hwnd, id);
    }
}

/* ---- Windows Vista and later ---- */

static IShellItem *item(const WCHAR *path)
{
    IShellItem *result = NULL;
    return path && SUCCEEDED(SHCreateItemFromParsingName(path, NULL, &IID_IShellItem, (void **)&result)) ? result : NULL;
}

/* Each application has its own last folder. */
static GUID app_guid(void)
{
    GUID guid = { 0x7d1f3a52, 0x0b8e, 0x4c1d, { 0x9a, 0x34, 0, 0, 0, 0, 0, 0 } };
    const WCHAR *c;
    DWORD a = 2166136261u, b = 5381;
    for (c = app ? app : L""; *c; c++) { a = (a ^ *c) * 16777619; b = b * 33 + *c; }
    guid.Data1 ^= a;
    memcpy(&guid.Data4[2], &b, 4);
    return guid;
}

static int item_dialog(void)
{
    const BOOL saving = !wcscmp(mode, L"save") || !wcscmp(mode, L"create-folder"), folders = !wcscmp(mode, L"folder");
    IFileDialog *dialog;
    IShellItem *start = NULL, *result;
    FILEOPENDIALOGOPTIONS options;
    const GUID guid = app_guid();
    HRESULT hr;
    unsigned i;
    int answer = 1;

    if (FAILED(CoCreateInstance(saving ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileDialog, (void **)&dialog))) return -1;
    IFileDialog_SetClientGuid(dialog, &guid);
    IFileDialog_GetOptions(dialog, &options);
    options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT;
    options &= ~FOS_OVERWRITEPROMPT;
    if (saving) options |= FOS_NOREADONLYRETURN | (confirm ? FOS_OVERWRITEPROMPT : 0);
    else options |= FOS_FILEMUSTEXIST;
    if (folders) options |= FOS_PICKFOLDERS;
    if (multiple && !saving) options |= FOS_ALLOWMULTISELECT;
    if (hidden) options |= FOS_FORCESHOWHIDDEN;
    IFileDialog_SetOptions(dialog, options);
    if (title && *title) IFileDialog_SetTitle(dialog, title);
    if (accept_label && *accept_label) IFileDialog_SetOkButtonLabel(dialog, accept_label);
    if (filter_count && !folders && wcscmp(mode, L"create-folder"))
    {
        IFileDialog_SetFileTypes(dialog, filter_count, filters);
        IFileDialog_SetFileTypeIndex(dialog, selected_filter + 1);
    }
    if (suffix && *suffix) IFileDialog_SetDefaultExtension(dialog, suffix);
    for (i = 0; i < place_count; i++)
    {
        IShellItem *place = item(places[i]);
        if (!place) continue;
        IFileDialog_AddPlace(dialog, place, FDAP_BOTTOM);
        IShellItem_Release(place);
    }
    if (folder) start = item(folder);
    else if (select_count)
    {
        WCHAR *slash = wcsrchr(selected[0], '\\');
        if (slash && slash > selected[0] + 2) { *slash = 0; start = item(selected[0]); *slash = '\\'; }
    }
    if (start) { IFileDialog_SetFolder(dialog, start); IShellItem_Release(start); }
    if (saving && file_name) IFileDialog_SetFileName(dialog, file_name);
    else if (!saving && select_count)
    {
        const WCHAR *name = wcsrchr(selected[0], '\\');
        IFileDialog_SetFileName(dialog, name ? name + 1 : selected[0]);
    }

    hr = IFileDialog_Show(dialog, owner);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) answer = 0;
    else if (FAILED(hr)) answer = -1;
    else if (saving)
    {
        WCHAR *path;
        if (FAILED(IFileDialog_GetResult(dialog, &result))) answer = -1;
        else
        {
            if (SUCCEEDED(IShellItem_GetDisplayName(result, SIGDN_FILESYSPATH, &path))) { if (!say_file(path)) answer = -1; CoTaskMemFree(path); }
            else answer = -1;
            IShellItem_Release(result);
        }
    }
    else
    {
        IFileOpenDialog *open;
        IShellItemArray *results;
        DWORD count = 0, n, said = 0;
        if (SUCCEEDED(IFileDialog_QueryInterface(dialog, &IID_IFileOpenDialog, (void **)&open)))
        {
            if (SUCCEEDED(IFileOpenDialog_GetResults(open, &results)))
            {
                IShellItemArray_GetCount(results, &count);
                for (n = 0; n < count; n++)
                {
                    WCHAR *path;
                    if (FAILED(IShellItemArray_GetItemAt(results, n, &result))) continue;
                    if (SUCCEEDED(IShellItem_GetDisplayName(result, SIGDN_FILESYSPATH, &path))) { said += say_file(path); CoTaskMemFree(path); }
                    IShellItem_Release(result);
                }
                IShellItemArray_Release(results);
            }
            IFileOpenDialog_Release(open);
        }
        if (!said) answer = -1;
    }
    if (answer == 1)
    {
        UINT index = 0;
        char number[16];
        if (filter_count && SUCCEEDED(IFileDialog_GetFileTypeIndex(dialog, &index)) && index)
            { sprintf(number, "%u", index - 1); say("filter", number); }
    }
    IFileDialog_Release(dialog);
    return answer;
}

/* ---- Before Windows Vista ---- */

static UINT_PTR CALLBACK explorer_hook(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    (void)wp;
    if (message == WM_NOTIFY && ((OFNOTIFYW *)lp)->hdr.code == CDN_INITDONE && accept_label && *accept_label)
        SendMessageW(GetParent(hwnd), CDM_SETCONTROLTEXT, IDOK, (LPARAM)accept_label);
    return 0;
}

static UINT_PTR CALLBACK old_hook(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    (void)wp; (void)lp;
    if (message == WM_INITDIALOG && accept_label && *accept_label) SetDlgItemTextW(hwnd, IDOK, accept_label);
    return message == WM_INITDIALOG;
}

static int CALLBACK browse_hook(HWND hwnd, UINT message, LPARAM lp, LPARAM data)
{
    (void)lp;
    if (message == BFFM_INITIALIZED && data) SendMessageW(hwnd, BFFM_SETSELECTIONW, TRUE, data);
    if (message == BFFM_INITIALIZED && title && *title) SetWindowTextW(hwnd, title);
    return 0;
}

static int folder_dialog(void)
{
    BROWSEINFOW info = { .hwndOwner = owner, .lpszTitle = title && *title ? title : NULL, .lpfn = browse_hook };
    WCHAR path[MAX_PATH] = L"";
    ITEMIDLIST *list;
    int answer;
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | (no_new_folders ? BIF_NONEWFOLDERBUTTON : 0);
    info.lParam = (LPARAM)(select_count ? selected[0] : folder);
    if (!(list = SHBrowseForFolderW(&info))) return 0;
    answer = SHGetPathFromIDListW(list, path) && say_file(path) ? 1 : -1;
    CoTaskMemFree(list);
    return answer;
}

/* Whether the shell is one of NAMES (session/shells.c) */
static BOOL shell_is(const WCHAR *names)
{
    WCHAR name[32] = L"";
    GetEnvironmentVariableW(L"WIN4WINE_SHELL_VERSION", name, ARRAYSIZE(name));
    for (; *names; names += wcslen(names) + 1) if (!wcscmp(name, names)) return TRUE;
    return FALSE;
}

static int common_dialog(BOOL old)
{
    const BOOL saving = !wcscmp(mode, L"save") || !wcscmp(mode, L"create-folder");
    OPENFILENAMEW info = { .lStructSize = sizeof(info), .hwndOwner = owner };
    WCHAR *files = calloc(FILES_SIZE, sizeof(WCHAR)), *types = NULL, *at;
    size_t length = 2;
    unsigned i;
    int answer = 1;
    BOOL ok;

    if (!files) return -1;
    for (i = 0; i < filter_count; i++)
        length += wcslen(filters[i].pszName) + (filters[i].pszSpec ? wcslen(filters[i].pszSpec) : 3) + 2;
    if (filter_count && wcscmp(mode, L"create-folder") && (types = at = calloc(length, sizeof(WCHAR))))
        for (i = 0; i < filter_count; i++)
        {
            at += swprintf(at, length - (at - types), L"%ls", filters[i].pszName) + 1;
            at += swprintf(at, length - (at - types), L"%ls", filters[i].pszSpec ? filters[i].pszSpec : L"*.*") + 1;
        }
    if (saving && file_name) lstrcpynW(files, file_name, MAX_PATH);
    else if (!saving && select_count) lstrcpynW(files, selected[0], MAX_PATH);
    info.lpstrFilter = types;
    info.nFilterIndex = selected_filter + 1;
    info.lpstrFile = files;
    info.nMaxFile = FILES_SIZE;
    info.lpstrInitialDir = folder;
    info.lpstrTitle = title && *title ? title : NULL;
    info.lpstrDefExt = suffix && *suffix ? suffix : NULL;
    info.lpfnHook = old ? old_hook : explorer_hook;
    info.Flags = OFN_ENABLEHOOK | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_DONTADDTORECENT |
                 (old ? 0 : OFN_EXPLORER | OFN_ENABLESIZING) | (hidden ? OFN_FORCESHOWHIDDEN : 0) |
                 (saving ? OFN_NOREADONLYRETURN | (confirm ? OFN_OVERWRITEPROMPT : 0) : OFN_FILEMUSTEXIST) |
                 (multiple && !saving ? OFN_ALLOWMULTISELECT : 0);
    /* The bar with the desktop and the documents came with Windows 2000 and Me. */
    if (shell_is(L"nt4\00095\00098\0")) info.FlagsEx = OFN_EX_NOPLACESBAR;
    ok = saving ? GetSaveFileNameW(&info) : GetOpenFileNameW(&info);
    if (!ok && CommDlgExtendedError() == FNERR_INVALIDFILENAME)
    {
        *files = 0;
        ok = saving ? GetSaveFileNameW(&info) : GetOpenFileNameW(&info);
    }
    if (!ok) answer = CommDlgExtendedError() ? -1 : 0;
    else if ((info.Flags & OFN_ALLOWMULTISELECT) && (old ? !!wcschr(files, ' ') : info.nFileOffset && !files[info.nFileOffset - 1]))
    {
        /* The folder, then the names: with a space between them in the dialog of Windows 3.x */
        WCHAR path[2 * MAX_PATH], *next, *name = old ? wcschr(files, ' ') : files + wcslen(files);
        int said = 0;
        if (old) for (next = name; next; next = wcschr(next + 1, ' ')) *next = 0;
        for (name++; *name; name += wcslen(name) + 1)
        {
            swprintf(path, ARRAYSIZE(path), L"%ls%ls%ls", files, files[wcslen(files) - 1] == '\\' ? L"" : L"\\", name);
            said += say_file(path);
        }
        if (!said) answer = -1;
    }
    else if (!say_file(files)) answer = -1;
    if (answer == 1 && filter_count && info.nFilterIndex)
    {
        char number[16];
        sprintf(number, "%lu", info.nFilterIndex - 1);
        say("filter", number);
    }
    free(types);
    free(files);
    return answer;
}

/* ---- */

static BOOL is_vista(void)
{
    OSVERSIONINFOW version = { .dwOSVersionInfoSize = sizeof(version) };
    LONG (WINAPI *get)(OSVERSIONINFOW *) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll"), "RtlGetVersion");
    return get && !get(&version) && version.dwMajorVersion >= 6;
}

static BOOL is_before_95(void)
{
    return shell_is(L"nt351\0wfw311\0win211\0win101\0");
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command, int show)
{
    HMODULE kernel = GetModuleHandleW(L"kernel32");
    MSG message;
    int answer;
    (void)instance; (void)previous; (void)command; (void)show;

    unix_name = (void *)GetProcAddress(kernel, "wine_get_unix_file_name");
    dos_name = (void *)GetProcAddress(kernel, "wine_get_dos_file_name");
    if (!unix_name || !dos_name || !read_request()) return 1;
    main_thread = GetCurrentThreadId();
    if (parent_xid) EnumWindows(find_owner, 0);
    if (FAILED(OleInitialize(NULL))) return 1;
    PeekMessageW(&message, NULL, 0, 0, PM_NOREMOVE);
    CloseHandle(CreateThread(NULL, 0, watch, NULL, 0, NULL));
    SetTimer(NULL, 0, 100, to_front);

    if (is_vista()) answer = item_dialog();
    else if (!wcscmp(mode, L"folder")) answer = folder_dialog();
    else answer = common_dialog(is_before_95());
    if (answer == 1 && !closing) say("accept", NULL);
    else if (answer == 0 && !closing) say("cancel", NULL);
    ExitProcess(answer < 0);
}
