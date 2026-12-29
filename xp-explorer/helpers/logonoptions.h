/* XP's logon options, the Welcome screen and Fast User Switching, for the
 * User Accounts dialog (linuxusers.c) and XP's own User Accounts
 * (useraccounts.c). They are in /etc/win4wine/greeter.json, which the logon
 * screen reads at each logon and the running session watches, and are written
 * through the account helper (session/account.c, "logon"), which asks for an
 * administrator's password.
 *
 * Include linuxhelper.h first. */
#include <string.h>

#define LOGON_CONFIG L"Z:\\etc\\win4wine\\greeter.json"
/* The account helper is beside this DLL. */
#define ACCOUNT_PROVIDER L"C:\\xp\\bin\\linuxaccounts.dll"
/* Longer than the helper's own limits: the password prompt may wait. */
#define ACCOUNT_MS 420000

struct options
{
    BOOL welcome, switching;
};

/* Whether TEXT has "KEY": WORD. */
static inline BOOL has_flag(const char *text, const char *key, const char *word)
{
    char quoted[64];
    const char *at;

    snprintf(quoted, sizeof(quoted), "\"%s\"", key);
    if (!(at = strstr(text, quoted))) return FALSE;
    at += strlen(quoted);
    at += strspn(at, " \t\r\n");
    if (*at++ != ':') return FALSE;
    at += strspn(at, " \t\r\n");
    return !strncmp(at, word, strlen(word));
}

/* Reads the configuration into TEXT; FALSE without XP's logon screen. */
static inline BOOL read_logon_config(char *text, DWORD size)
{
    DWORD done = 0;
    HANDLE file = CreateFileW(LOGON_CONFIG, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, 0, NULL);

    text[0] = 0;
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    if (!ReadFile(file, text, size - 1, &done, NULL)) done = 0;
    CloseHandle(file);
    text[done] = 0;
    return TRUE;
}

/* The options as they are; FALSE without XP's logon screen. */
static inline BOOL read_options(struct options *options)
{
    char text[8192];
    BOOL installed = read_logon_config(text, sizeof(text));

    options->welcome = !has_flag(text, "classic_logon", "true");
    options->switching = options->welcome && !has_flag(text, "fast_user_switching", "false");
    return installed;
}

static inline void set_value(const WCHAR *key, const WCHAR *name, DWORD value)
{
    HKEY opened;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, NULL, 0, KEY_SET_VALUE, NULL, &opened, NULL)) return;
    RegSetValueExW(opened, name, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(opened);
}

/* What the Start menu's dialogs read, at once: the session's supervisor
 * writes the same when it sees the file change (session/supervisor.c). */
static inline void set_logon_values(const struct options *options)
{
    static const WCHAR winlogon[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon";
    static const WCHAR policies[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
    static const WCHAR explorer[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    static const WCHAR policy[] = L"Policy";

    set_value(winlogon, L"LogonType", options->welcome);
    set_value(policies, L"LogonType", options->welcome);
    set_value(winlogon, L"AllowMultipleTSSessions", options->switching);
    set_value(policies, L"HideFastUserSwitching", !options->switching);
    set_value(explorer, L"NoDisconnect", !options->switching);
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)policy, SMTO_ABORTIFHUNG, 2000, NULL);
}

/* Sends the account helper REQUEST: 0, or a Windows error. */
static inline DWORD ask_account_helper(struct request *request)
{
    HMODULE provider = LoadLibraryExW(ACCOUNT_PROVIDER, NULL, DONT_RESOLVE_DLL_REFERENCES);
    DWORD error;

    if (!provider) return ERROR_MOD_NOT_FOUND;
    error = run_helper_for(provider, L"account", request, NULL, 0, ACCOUNT_MS);
    FreeLibrary(provider);
    return error;
}

/* Writes OPTIONS, and the values in the registry: 0, or a Windows error. */
static inline DWORD save_options(const struct options *options)
{
    struct request request = {0};
    DWORD error;

    add_line(&request, "op", L"logon");
    add_line(&request, "welcome", options->welcome ? L"on" : L"off");
    add_line(&request, "switching", options->switching ? L"on" : L"off");
    if (!(error = ask_account_helper(&request))) set_logon_values(options);
    return error;
}
