/* Native property pages for the Win4Wine Control Panel applet. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <wchar.h>

#include "win4wine-cpl.h"

#define MAX_RUNS 20
#define MAX_TEXT 600
#define WINDOW_PAGE 1
#define LOGON_PAGE 2
#define BOOT_PAGE 4

struct text_run
{
    WCHAR text[MAX_TEXT + 1];
    BOOL bold, italic;
};

struct settings
{
    WCHAR file[MAX_PATH], script[1024];
    struct text_run runs[MAX_RUNS];
    unsigned count, dirty;
    BOOL japanese, loading;
};

static const WCHAR *tr(struct settings *settings, const WCHAR *ja, const WCHAR *en)
{
    return settings->japanese ? ja : en;
}

static void read_text(struct settings *settings, const WCHAR *section, const WCHAR *key,
                      WCHAR *text, unsigned size)
{
    WCHAR hex[MAX_TEXT * 4 + 1], digit[5] = {0};
    DWORD length = GetPrivateProfileStringW(section, key, L"", hex, ARRAYSIZE(hex), settings->file);
    unsigned offset = 0;
    for (; offset + 1 < size && (offset + 1) * 4 <= length; ++offset)
    {
        wmemcpy(digit, hex + 4 * offset, 4);
        text[offset] = (WCHAR)wcstoul(digit, NULL, 16);
    }
    text[offset] = 0;
}

static BOOL write_text(struct settings *settings, const WCHAR *key, const WCHAR *text)
{
    WCHAR hex[MAX_TEXT * 4 + 1];
    unsigned offset = 0;
    for (; text[offset] && offset < MAX_TEXT; ++offset)
        swprintf(hex + offset * 4, 5, L"%04x", (unsigned)text[offset]);
    hex[offset * 4] = 0;
    return WritePrivateProfileStringW(L"logon", key, hex, settings->file);
}

static BOOL run_backend(struct settings *settings, const WCHAR *action)
{
    WCHAR command[1500], path[MAX_PATH], directory[MAX_PATH], *separator;
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process;
    DWORD status = (DWORD)-1;
    HANDLE changed_file;
    ULONGLONG deadline;
    lstrcpynW(path, settings->file + 2, ARRAYSIZE(path));
    for (WCHAR *p = path; *p; ++p)
        if (*p == '\\') *p = '/';
    lstrcpynW(directory, settings->file, ARRAYSIZE(directory));
    if (!(separator = wcsrchr(directory, '\\'))) return FALSE;
    *separator = 0;
    if (!WritePrivateProfileStringW(L"result", NULL, NULL, settings->file)) return FALSE;
    WritePrivateProfileStringW(NULL, NULL, NULL, settings->file);
    changed_file = FindFirstChangeNotificationW(directory, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
    if (changed_file == INVALID_HANDLE_VALUE) return FALSE;
    if (swprintf(command, ARRAYSIZE(command), L"/usr/bin/env python3 \"%ls\" %ls \"%ls\"",
                 settings->script, action, path) < 0 ||
        !CreateProcessW(L"Z:\\usr\\bin\\env", command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                        NULL, NULL, &startup, &process))
    {
        FindCloseChangeNotification(changed_file);
        return FALSE;
    }
    if (process.hThread) CloseHandle(process.hThread);
    if (process.hProcess) CloseHandle(process.hProcess);
    /* Wine starts Unix executables without a Win32 process handle. Wait
     * for the backend's atomic replacement of the response instead. */
    deadline = GetTickCount64() + (!wcscmp(action, L"read") ? 10000 : 300000);
    for (;;)
    {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline || WaitForSingleObject(changed_file, deadline - now) != WAIT_OBJECT_0) break;
        if (!FindNextChangeNotification(changed_file)) break;
        WritePrivateProfileStringW(NULL, NULL, NULL, settings->file);
        status = GetPrivateProfileIntW(L"result", L"code", -1, settings->file);
        if (status != (DWORD)-1) break;
    }
    FindCloseChangeNotification(changed_file);
    return status == 0;
}

static void show_error(HWND window, struct settings *settings)
{
    WCHAR error[MAX_TEXT + 1];
    read_text(settings, L"result", L"error", error, ARRAYSIZE(error));
    MessageBoxW(window, error[0] ? error : tr(settings, L"Win4Wine の設定を読み書きできませんでした。",
                L"Win4Wine could not read or save its settings."), L"Win4Wine", MB_ICONERROR);
}

static struct settings *init_page(HWND page, LPARAM data)
{
    const PROPSHEETPAGEW *definition = (const PROPSHEETPAGEW *)data;
    struct settings *settings = (struct settings *)definition->lParam;
    SetWindowLongPtrW(page, DWLP_USER, (LONG_PTR)settings);
    return settings;
}

static void changed(HWND page, struct settings *settings, unsigned flag)
{
    settings->dirty |= flag;
    PropSheet_Changed(GetParent(page), page);
}

static INT_PTR applied(HWND page, struct settings *settings, unsigned flag, BOOL success)
{
    if (!success) show_error(page, settings);
    else settings->dirty &= ~flag;
    SetWindowLongPtrW(page, DWLP_MSGRESULT, success ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
    return TRUE;
}

static INT_PTR CALLBACK windows_page(HWND page, UINT message, WPARAM command, LPARAM data)
{
    struct settings *settings = (struct settings *)GetWindowLongPtrW(page, DWLP_USER);
    if (message == WM_INITDIALOG)
    {
        settings = init_page(page, data);
        SetDlgItemTextW(page, IDC_SNAP, tr(settings, L"ウィンドウスナップを有効にする", L"Enable window snapping"));
        SetDlgItemTextW(page, IDC_NOTE, tr(settings, L"変更は次回のログオンから有効です。", L"Changes take effect at the next login."));
        CheckDlgButton(page, IDC_SNAP, GetPrivateProfileIntW(L"window", L"snap", 0, settings->file)
                       ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(command) == IDC_SNAP && HIWORD(command) == BN_CLICKED)
    {
        changed(page, settings, WINDOW_PAGE);
        return TRUE;
    }
    if (message == WM_NOTIFY && ((NMHDR *)data)->code == PSN_APPLY && (settings->dirty & WINDOW_PAGE))
    {
        BOOL snap = IsDlgButtonChecked(page, IDC_SNAP) == BST_CHECKED;
        BOOL written = WritePrivateProfileStringW(L"window", L"snap", snap ? L"1" : L"0", settings->file);
        return applied(page, settings, WINDOW_PAGE, written && run_backend(settings, L"window"));
    }
    return FALSE;
}

static void read_runs(struct settings *settings, const WCHAR *section)
{
    WCHAR key[20];
    unsigned count = GetPrivateProfileIntW(section, L"count", 0, settings->file);
    settings->count = min(count, MAX_RUNS);
    for (unsigned i = 0; i < settings->count; ++i)
    {
        swprintf(key, ARRAYSIZE(key), L"text%u", i);
        read_text(settings, section, key, settings->runs[i].text, ARRAYSIZE(settings->runs[i].text));
        swprintf(key, ARRAYSIZE(key), L"bold%u", i);
        settings->runs[i].bold = GetPrivateProfileIntW(section, key, 0, settings->file) != 0;
        swprintf(key, ARRAYSIZE(key), L"italic%u", i);
        settings->runs[i].italic = GetPrivateProfileIntW(section, key, 0, settings->file) != 0;
    }
}

static BOOL write_runs(struct settings *settings)
{
    WCHAR key[20], count[4];
    swprintf(count, ARRAYSIZE(count), L"%u", settings->count);
    if (!WritePrivateProfileStringW(L"logon", L"count", count, settings->file)) return FALSE;
    for (unsigned i = 0; i < settings->count; ++i)
    {
        swprintf(key, ARRAYSIZE(key), L"text%u", i);
        if (!write_text(settings, key, settings->runs[i].text)) return FALSE;
        swprintf(key, ARRAYSIZE(key), L"bold%u", i);
        if (!WritePrivateProfileStringW(L"logon", key, settings->runs[i].bold ? L"1" : L"0", settings->file))
            return FALSE;
        swprintf(key, ARRAYSIZE(key), L"italic%u", i);
        if (!WritePrivateProfileStringW(L"logon", key, settings->runs[i].italic ? L"1" : L"0", settings->file))
            return FALSE;
    }
    return TRUE;
}

static const WCHAR *run_label(struct settings *settings, unsigned index)
{
    const WCHAR *text = settings->runs[index].text;
    return *text ? text : tr(settings, L"(空の区間)", L"(Empty run)");
}

static void show_run(HWND page, struct settings *settings)
{
    int index = SendDlgItemMessageW(page, IDC_RUNS, LB_GETCURSEL, 0, 0);
    const struct text_run *run = index >= 0 ? &settings->runs[index] : NULL;
    settings->loading = TRUE;
    SetDlgItemTextW(page, IDC_TEXT, run ? run->text : L"");
    CheckDlgButton(page, IDC_BOLD, run && run->bold ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(page, IDC_ITALIC, run && run->italic ? BST_CHECKED : BST_UNCHECKED);
    for (int id = IDC_TEXT; id <= IDC_ITALIC; ++id) EnableWindow(GetDlgItem(page, id), run != NULL);
    EnableWindow(GetDlgItem(page, IDC_REMOVE), run != NULL);
    EnableWindow(GetDlgItem(page, IDC_ADD), settings->count < MAX_RUNS);
    settings->loading = FALSE;
}

static void show_runs(HWND page, struct settings *settings, unsigned index)
{
    HWND list = GetDlgItem(page, IDC_RUNS);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (unsigned i = 0; i < settings->count; ++i)
        SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)run_label(settings, i));
    SendMessageW(list, LB_SETCURSEL, index, 0);
    show_run(page, settings);
}

static void edit_run(HWND page, struct settings *settings, unsigned control)
{
    HWND list = GetDlgItem(page, IDC_RUNS);
    int index = SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (index < 0 || settings->loading) return;
    struct text_run *run = &settings->runs[index];
    if (control == IDC_TEXT)
    {
        GetDlgItemTextW(page, IDC_TEXT, run->text, ARRAYSIZE(run->text));
        SendMessageW(list, LB_DELETESTRING, index, 0);
        SendMessageW(list, LB_INSERTSTRING, index, (LPARAM)run_label(settings, index));
        SendMessageW(list, LB_SETCURSEL, index, 0);
    }
    run->bold = IsDlgButtonChecked(page, IDC_BOLD) == BST_CHECKED;
    run->italic = IsDlgButtonChecked(page, IDC_ITALIC) == BST_CHECKED;
    changed(page, settings, LOGON_PAGE);
}

static INT_PTR CALLBACK logon_page(HWND page, UINT message, WPARAM command, LPARAM data)
{
    struct settings *settings = (struct settings *)GetWindowLongPtrW(page, DWLP_USER);
    if (message == WM_INITDIALOG)
    {
        settings = init_page(page, data);
        SetDlgItemTextW(page, IDC_LOGON_LABEL, tr(settings, L"ロゴ下の文言", L"Text below the logo"));
        SetDlgItemTextW(page, IDC_BOLD, tr(settings, L"太字", L"Bold"));
        SetDlgItemTextW(page, IDC_ITALIC, tr(settings, L"斜体", L"Italic"));
        SetDlgItemTextW(page, IDC_ADD, tr(settings, L"追加", L"Add"));
        SetDlgItemTextW(page, IDC_REMOVE, tr(settings, L"削除", L"Remove"));
        SetDlgItemTextW(page, IDC_RESET, tr(settings, L"既定値に戻す", L"Restore defaults"));
        SendDlgItemMessageW(page, IDC_TEXT, EM_SETLIMITTEXT, MAX_TEXT, 0);
        read_runs(settings, L"logon");
        show_runs(page, settings, 0);
        if (!GetPrivateProfileIntW(L"logon", L"enabled", 0, settings->file))
        {
            SetDlgItemTextW(page, IDC_LOGON_LABEL, tr(settings, L"ログオン画面の編集には Win4Wine の LightDM greeter が必要です。",
                                                     L"Editing requires the Win4Wine LightDM greeter."));
            for (int id = IDC_RUNS; id <= IDC_RESET; ++id) EnableWindow(GetDlgItem(page, id), FALSE);
        }
        return TRUE;
    }
    if (message == WM_COMMAND)
    {
        unsigned control = LOWORD(command);
        int index = SendDlgItemMessageW(page, IDC_RUNS, LB_GETCURSEL, 0, 0);
        if (control == IDC_RUNS && HIWORD(command) == LBN_SELCHANGE) show_run(page, settings);
        else if ((control == IDC_TEXT && HIWORD(command) == EN_CHANGE) ||
                 ((control == IDC_BOLD || control == IDC_ITALIC) && HIWORD(command) == BN_CLICKED))
            edit_run(page, settings, control);
        else if (control == IDC_ADD && settings->count < MAX_RUNS)
        {
            ZeroMemory(&settings->runs[settings->count], sizeof(settings->runs[0]));
            ++settings->count;
            show_runs(page, settings, settings->count - 1);
            SetFocus(GetDlgItem(page, IDC_TEXT));
            changed(page, settings, LOGON_PAGE);
        }
        else if (control == IDC_REMOVE && index >= 0)
        {
            --settings->count;
            memmove(settings->runs + index, settings->runs + index + 1,
                    (settings->count - index) * sizeof(settings->runs[0]));
            show_runs(page, settings, index < (int)settings->count ? (unsigned)index : settings->count - 1);
            changed(page, settings, LOGON_PAGE);
        }
        else if (control == IDC_RESET)
        {
            read_runs(settings, L"defaults");
            show_runs(page, settings, 0);
            changed(page, settings, LOGON_PAGE);
        }
        return TRUE;
    }
    if (message == WM_NOTIFY && ((NMHDR *)data)->code == PSN_APPLY && (settings->dirty & LOGON_PAGE))
        return applied(page, settings, LOGON_PAGE, write_runs(settings) && run_backend(settings, L"logon"));
    return FALSE;
}

static INT_PTR CALLBACK boot_page(HWND page, UINT message, WPARAM command, LPARAM data)
{
    static const WCHAR *const styles[] = {L"standard", L"blackwingcat"};
    struct settings *settings = (struct settings *)GetWindowLongPtrW(page, DWLP_USER);
    if (message == WM_INITDIALOG)
    {
        WCHAR active[32];
        settings = init_page(page, data);
        SetDlgItemTextW(page, IDC_BOOT_LABEL, tr(settings, L"起動画面のスタイル", L"Boot screen style"));
        SetDlgItemTextW(page, IDC_NOTE, tr(settings, L"適用すると起動イメージを再生成します。",
                                          L"Applying this setting rebuilds the boot image."));
        GetPrivateProfileStringW(L"boot", L"style", L"", active, ARRAYSIZE(active), settings->file);
        const WCHAR *labels[] = {tr(settings, L"標準", L"Standard"), tr(settings, L"黒翼猫", L"BlackWingCat")};
        for (unsigned i = 0; i < ARRAYSIZE(styles); ++i)
        {
            if (!GetPrivateProfileIntW(L"boot", styles[i], 0, settings->file)) continue;
            LRESULT item = SendDlgItemMessageW(page, IDC_STYLE, CB_ADDSTRING, 0, (LPARAM)labels[i]);
            SendDlgItemMessageW(page, IDC_STYLE, CB_SETITEMDATA, item, i);
            if (!wcscmp(active, styles[i])) SendDlgItemMessageW(page, IDC_STYLE, CB_SETCURSEL, item, 0);
        }
        if (SendDlgItemMessageW(page, IDC_STYLE, CB_GETCOUNT, 0, 0) == 0)
        {
            EnableWindow(GetDlgItem(page, IDC_STYLE), FALSE);
            SetDlgItemTextW(page, IDC_NOTE, tr(settings, L"対応する Plymouth テーマを導入すると選択できます。",
                                              L"Install a supported Plymouth theme to choose a boot style."));
        }
        else if (SendDlgItemMessageW(page, IDC_STYLE, CB_GETCURSEL, 0, 0) == CB_ERR)
        {
            const WCHAR *label = tr(settings, L"選択してください", L"Choose a style");
            LRESULT item = SendDlgItemMessageW(page, IDC_STYLE, CB_INSERTSTRING, 0, (LPARAM)label);
            SendDlgItemMessageW(page, IDC_STYLE, CB_SETITEMDATA, item, ARRAYSIZE(styles));
            SendDlgItemMessageW(page, IDC_STYLE, CB_SETCURSEL, item, 0);
        }
        return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(command) == IDC_STYLE && HIWORD(command) == CBN_SELCHANGE)
    {
        LRESULT item = SendDlgItemMessageW(page, IDC_STYLE, CB_GETCURSEL, 0, 0);
        LRESULT style = SendDlgItemMessageW(page, IDC_STYLE, CB_GETITEMDATA, item, 0);
        if (style >= 0 && style < (LRESULT)ARRAYSIZE(styles)) changed(page, settings, BOOT_PAGE);
        else
        {
            settings->dirty &= ~BOOT_PAGE;
            PropSheet_UnChanged(GetParent(page), page);
        }
        return TRUE;
    }
    if (message == WM_NOTIFY && ((NMHDR *)data)->code == PSN_APPLY && (settings->dirty & BOOT_PAGE))
    {
        LRESULT item = SendDlgItemMessageW(page, IDC_STYLE, CB_GETCURSEL, 0, 0);
        LRESULT style = SendDlgItemMessageW(page, IDC_STYLE, CB_GETITEMDATA, item, 0);
        BOOL written = style >= 0 && style < (LRESULT)ARRAYSIZE(styles) &&
                       WritePrivateProfileStringW(L"boot", L"style", styles[style], settings->file);
        return applied(page, settings, BOOT_PAGE, written && run_backend(settings, L"boot"));
    }
    return FALSE;
}

void win4wine_properties(HWND owner, HINSTANCE instance)
{
    struct settings settings = {0};
    WCHAR directory[MAX_PATH] = L"Z:";
    DWORD length = GetEnvironmentVariableW(L"XDG_RUNTIME_DIR", directory + 2, ARRAYSIZE(directory) - 2);
    if (!length)
        length = GetEnvironmentVariableW(L"WINEPREFIX", directory + 2, ARRAYSIZE(directory) - 2);
    settings.japanese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
    for (WCHAR *p = directory + 2; *p; ++p)
        if (*p == '/') *p = '\\';
    if (!length || length >= ARRAYSIZE(directory) - 2 ||
        !(length = GetEnvironmentVariableW(L"WIN4WINE_SETTINGS_SCRIPT", settings.script, ARRAYSIZE(settings.script))) ||
        length >= ARRAYSIZE(settings.script) ||
        !GetTempFileNameW(directory, L"w4w", 0, settings.file))
    {
        MessageBoxW(owner, tr(&settings, L"Win4Wine セッション内で設定を開いてください。",
                    L"Open these settings from a Win4Wine session."), L"Win4Wine", MB_ICONINFORMATION);
        return;
    }

    if (run_backend(&settings, L"read"))
    {
        const UINT templates[] = {IDD_WINDOWS, IDD_LOGON, IDD_BOOT};
        const DLGPROC dialogs[] = {windows_page, logon_page, boot_page};
        const WCHAR *titles[] = {tr(&settings, L"ウィンドウ", L"Windows"), tr(&settings, L"ログオン画面", L"Logon screen"),
                                 tr(&settings, L"起動画面", L"Boot screen")};
        PROPSHEETPAGEW pages[ARRAYSIZE(templates)] = {0};
        for (unsigned i = 0; i < ARRAYSIZE(templates); ++i)
        {
            pages[i].dwSize = sizeof(pages[i]);
            pages[i].dwFlags = PSP_USETITLE;
            pages[i].hInstance = instance;
            pages[i].pszTemplate = MAKEINTRESOURCEW(templates[i]);
            pages[i].pszTitle = titles[i];
            pages[i].pfnDlgProc = dialogs[i];
            pages[i].lParam = (LPARAM)&settings;
        }
        PROPSHEETHEADERW sheet = {.dwSize = sizeof(sheet), .dwFlags = PSH_PROPSHEETPAGE | PSH_USEHICON,
                                 .hwndParent = owner, .hInstance = instance,
                                 .hIcon = win4wine_icon(),
                                 .pszCaption = tr(&settings, L"Win4Wine 設定", L"Win4Wine Settings"),
                                 .nPages = ARRAYSIZE(pages), .ppsp = pages};
        InitCommonControls();
        if (PropertySheetW(&sheet) == -1) show_error(owner, &settings);
    }
    else show_error(owner, &settings);
    DeleteFileW(settings.file);
}
