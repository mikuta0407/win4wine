/* The accounts of XP's own User Accounts over the Linux users.
 *
 * XP's User Accounts (nusrmgr.cpl) is an HTML application, whose scripts work
 * on the objects Shell.Users, Shell.User and Shell.LocalMachine. XP's own, in
 * shgina.dll, list the accounts with NetQueryDisplayInformation, for which
 * Wine makes up an Administrator and a Guest that no Linux user stands for
 * (asking for their groups fails, and the page stops there) and which leaves
 * out every other Linux user. These objects take shgina's place for the
 * scripts: w4w extras names their classes under those ProgIDs only, so
 * that a program that asks for shgina's classes themselves gets what it did
 * (linuxshare.c's Shell.LocalMachine among them).
 *
 * They read and change accounts with netapi32's NetUser* and NetLocalGroup*,
 * which Wine passes to win4wine's account provider (linuxaccounts.c, patch
 * 0281): a polkit prompt asks for an administrator's password before a change.
 *
 * - An account's name on the screen is the Linux full name. XP's "Change my
 *   name" changes it alone, as in XP.
 * - A new account's login name is made from the name typed (login_name()). It
 *   has no password until one is made for it, and cannot log on before (with
 *   scripts/setup.sh --retain-xp-insecure-behaviors it can, as in XP). Without that
 *   option "Remove the password" fails with NERR_PasswordTooShort, for which the
 *   page has its own message.
 *   Only the value NoPassword of its key (linuxaccounts.c) says so, since
 *   nobody but root can read whether an account has one.
 * - Computer administrator is Administrators (sudo); Limited is anything else.
 * - "Delete Files" deletes a deleted account's home folder. "Keep Files" leaves
 *   it where it is, for root alone: it is not copied to the desktop, as the page says.
 * - The picture is the 48x48 bitmap that XP's Start menu shows, in the
 *   "User Account Pictures" folder. The session user's is also their Linux
 *   picture (~/.face), and is put where the logon screen can read it. For
 *   another account the root helper puts it there, as that account's.
 * - There is no Guest: no Linux user stands for it, and the pages do not show it.
 *
 * - There are no password hints: Linux has none.
 *
 * What Linux has no place for (the picture's source) is in
 * HKLM\Software\win4wine\SAM\RID, which goes with the account.
 *
 * Only scripts use the objects, so they have no type library and no vtable of
 * their own: IDispatch alone.
 *
 * Public Win32 APIs, and Wine's path functions. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <lm.h>
#include <oaidl.h>
#include <olectl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include "linuxhelper.h"
#include "logonoptions.h"

#define PASSWD_FILE L"Z:\\etc\\passwd"
/* Linux's limit of a login name, with the end. */
#define LOGIN_CHARS 33
#define PICTURE_SIZE 48
/* Where the logon screen looks (greeter/xp-greeter.c): it cannot enter a home
 * folder. greeter/install.sh makes the folder, in which each user may write. */
#define LOGON_PICTURES L"Z:\\var\\lib\\win4wine\\pictures"
/* The extended event (SHCNE_EXTENDED_EVENT) at which XP's Start menu reads the
 * user's picture again. It is not documented, and the name is ours: that
 * it works was seen with XP's Explorer under Wine (tests/user-picture-event.c). */
#define PICTURE_CHANGED_EVENT 11

static const GUID class_users = {0x0b8d3f52, 0x6a0e, 0x4c1b, {0x9d, 0x57, 0x2e, 0x7c, 0x41, 0xa8, 0x36, 0xe1}};
static const GUID class_user = {0x0b8d3f53, 0x6a0e, 0x4c1b, {0x9d, 0x57, 0x2e, 0x7c, 0x41, 0xa8, 0x36, 0xe1}};
static const GUID class_machine = {0x0b8d3f54, 0x6a0e, 0x4c1b, {0x9d, 0x57, 0x2e, 0x7c, 0x41, 0xa8, 0x36, 0xe1}};

static LONG objects;

/* ---- Accounts ------------------------------------------------------------ */

enum { TYPE_LIMITED = 1, TYPE_OWNER = 3 };

/* NAME's Administrators or not, its RID and its full name (each may be NULL). */
static DWORD account_info(const WCHAR *name, BOOL *admin, DWORD *rid, WCHAR *full, size_t chars)
{
    USER_INFO_3 *info;
    DWORD error = NetUserGetInfo(NULL, name, 3, (BYTE **)&info);

    if (error) return error;
    if (admin) *admin = info->usri3_priv == USER_PRIV_ADMIN;
    if (rid) *rid = info->usri3_user_id;
    if (full) lstrcpynW(full, info->usri3_full_name ? info->usri3_full_name : L"", (int)chars);
    NetApiBufferFree(info);
    return 0;
}

static BOOL session_user(WCHAR name[UNLEN + 1])
{
    DWORD size = UNLEN + 1;

    return GetUserNameW(name, &size);
}

static BOOL is_session_user(const WCHAR *name)
{
    WCHAR user[UNLEN + 1];

    return session_user(user) && !lstrcmpiW(user, name);
}

/* The key of what is kept of the account NAME beside Linux. */
static DWORD account_key(const WCHAR *name, WCHAR path[64])
{
    DWORD rid, error = account_info(name, NULL, &rid, NULL, 0);

    if (!error) swprintf(path, 64, L"Software\\win4wine\\SAM\\%lu", rid);
    return error;
}

static void read_kept(const WCHAR *name, const WCHAR *value, WCHAR *text, DWORD chars)
{
    WCHAR path[64];
    DWORD size = chars * sizeof(WCHAR);

    if (account_key(name, path) ||
        RegGetValueW(HKEY_LOCAL_MACHINE, path, value, RRF_RT_REG_SZ, NULL, text, &size)) text[0] = 0;
}

static DWORD keep(const WCHAR *name, const WCHAR *value, const WCHAR *text)
{
    WCHAR path[64];
    HKEY key;
    DWORD error = account_key(name, path);

    if (error) return error;
    if ((error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))) return error;
    if (text[0]) error = RegSetValueExW(key, value, 0, REG_SZ, (const BYTE *)text, (lstrlenW(text) + 1) * sizeof(WCHAR));
    else if ((error = RegDeleteValueW(key, value)) == ERROR_FILE_NOT_FOUND) error = 0;
    RegCloseKey(key);
    return error;
}

static DWORD set_password(const WCHAR *name, const WCHAR *password, const WCHAR *old)
{
    typedef DWORD (WINAPI *logon_user)(const WCHAR *, const WCHAR *);
    USER_INFO_1003 info = {(WCHAR *)password};
    DWORD error;

    /* A change of one's own password has to know the old one. */
    if (is_session_user(name))
    {
        HMODULE provider = LoadLibraryW(ACCOUNT_PROVIDER);
        logon_user check = provider ? (logon_user)(void *)GetProcAddress(provider, "AccountProviderLogonUser") : NULL;

        error = check ? check(name, old) : ERROR_MOD_NOT_FOUND;
        if (provider) FreeLibrary(provider);
        if (error == ERROR_LOGON_FAILURE) return ERROR_INVALID_PASSWORD;
        /* A blank password that is the right one. */
        if (error && error != ERROR_ACCOUNT_RESTRICTION) return error;
    }
    return NetUserSetInfo(NULL, name, 1003, (BYTE *)&info, NULL);
}

static DWORD set_type(const WCHAR *name, LONG type)
{
    LOCALGROUP_MEMBERS_INFO_3 member = {(WCHAR *)name};

    if (type == TYPE_OWNER) return NetLocalGroupAddMembers(NULL, L"Administrators", 3, (BYTE *)&member, 1);
    if (type == TYPE_LIMITED) return NetLocalGroupDelMembers(NULL, L"Administrators", 3, (BYTE *)&member, 1);
    return ERROR_INVALID_PARAMETER;
}

/* Whether Linux has a user LOGIN, those that are no accounts here among them. */
static BOOL login_taken(const char *login)
{
    static char text[262144];
    HANDLE file = CreateFileW(PASSWD_FILE, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, 0, NULL);
    size_t length = strlen(login);
    DWORD done = 0;
    char *line;

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    if (!ReadFile(file, text, sizeof(text) - 1, &done, NULL)) done = 0;
    CloseHandle(file);
    text[done] = 0;
    for (line = text; line; line = strchr(line, '\n'))
    {
        if (*line == '\n') line++;
        if (!strncmp(line, login, length) && line[length] == ':') return TRUE;
    }
    return FALSE;
}

/* The login name for an account called NAME: its letters without accents and
 * its digits, in lower case, with a number where Linux has that name already.
 * "Zoë Smith" is zoesmith. */
static BOOL login_name(const WCHAR *name, WCHAR login[LOGIN_CHARS])
{
    WCHAR plain[512];
    char base[LOGIN_CHARS], tried[LOGIN_CHARS];
    int length = 0, i, number;

    if (!FoldStringW(MAP_COMPOSITE, name, -1, plain, ARRAYSIZE(plain))) return FALSE;
    /* Room for the number. */
    for (i = 0; plain[i] && length < LOGIN_CHARS - 5; i++)
    {
        WCHAR c = plain[i];

        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if ((c >= 'a' && c <= 'z') || (length && ((c >= '0' && c <= '9') || c == '_' || c == '-'))) base[length++] = (char)c;
    }
    if (!length) length = sprintf(base, "user");
    base[length] = 0;
    strcpy(tried, base);
    for (number = 2; login_taken(tried); number++)
    {
        if (number > 999) return FALSE;
        sprintf(tried, "%.*s%d", LOGIN_CHARS - 5, base, number);
    }
    MultiByteToWideChar(CP_ACP, 0, tried, -1, login, LOGIN_CHARS);
    return TRUE;
}

/* A new account called NAME, without a password; its login name in LOGIN. */
static DWORD add_account(const WCHAR *name, WCHAR login[LOGIN_CHARS])
{
    USER_INFO_2 info = {0};

    if (!name[0] || !login_name(name, login)) return NERR_BadUsername;
    info.usri2_name = login;
    info.usri2_full_name = (WCHAR *)name;
    info.usri2_password = (WCHAR *)L"";
    info.usri2_priv = USER_PRIV_USER;
    info.usri2_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT;
    return NetUserAdd(NULL, 2, (BYTE *)&info, NULL);
}

/* Deletes the account NAME, with FILES its home folder too: NetUserDel has no
 * such choice, so the provider is asked itself. */
static DWORD delete_account(const WCHAR *name, BOOL files)
{
    typedef DWORD (WINAPI *delete_files)(const WCHAR *);
    HMODULE provider;
    delete_files with_files;
    DWORD error;

    if (!files) return NetUserDel(NULL, name);
    if (!(provider = LoadLibraryW(ACCOUNT_PROVIDER))) return ERROR_MOD_NOT_FOUND;
    with_files = (delete_files)(void *)GetProcAddress(provider, "AccountProviderUserDelFiles");
    error = with_files ? with_files(name) : ERROR_PROC_NOT_FOUND;
    FreeLibrary(provider);
    return error;
}

/* ---- Pictures ------------------------------------------------------------ */

static BOOL pictures_folder(WCHAR path[MAX_PATH])
{
    return SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, SHGFP_TYPE_CURRENT, path)) &&
           PathAppendW(path, L"Microsoft\\User Account Pictures");
}

/* Where the account's own picture is, or would be. */
static BOOL picture_file(const WCHAR *name, WCHAR path[MAX_PATH])
{
    WCHAR file[LOGIN_CHARS + 4];

    swprintf(file, ARRAYSIZE(file), L"%.32ls.bmp", name);
    return pictures_folder(path) && PathAppendW(path, file);
}

/* The account's picture, or where it has none one of XP's own: always the same
 * for the account, and mostly another than the others'. */
static void picture_of(const WCHAR *name, WCHAR url[MAX_PATH + 16])
{
    WCHAR folder[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAW found;
    DWORD rid, count = 0, left;
    HANDLE search;

    url[0] = 0;
    if (!pictures_folder(folder) || !picture_file(name, path)) return;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
    {
        if (!PathAppendW(folder, L"Default Pictures") || !PathCombineW(path, folder, L"*.bmp")) return;
        if ((search = FindFirstFileW(path, &found)) == INVALID_HANDLE_VALUE) return;
        do count++;
        while (FindNextFileW(search, &found));
        FindClose(search);
        if (account_info(name, NULL, &rid, NULL, 0)) rid = 0;
        if ((search = FindFirstFileW(path, &found)) == INVALID_HANDLE_VALUE) return;
        for (left = rid % count; left && FindNextFileW(search, &found); left--) ;
        FindClose(search);
        if (!PathCombineW(path, folder, found.cFileName)) return;
    }
    swprintf(url, MAX_PATH + 16, L"file:///%ls", path);
}

/* Draws PICTURE into 48x48 white pixels, as large as fits, and writes them as
 * the bitmap PATH. */
static DWORD write_picture(IPicture *picture, const WCHAR *path)
{
    BITMAPINFOHEADER header = {sizeof(header), PICTURE_SIZE, PICTURE_SIZE, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
    const DWORD bytes = PICTURE_SIZE * PICTURE_SIZE * 3;
    BITMAPFILEHEADER start = {0x4d42, sizeof(start) + sizeof(header) + bytes, 0, 0, sizeof(start) + sizeof(header)};
    RECT all = {0, 0, PICTURE_SIZE, PICTURE_SIZE};
    OLE_XSIZE_HIMETRIC width = 0;
    OLE_YSIZE_HIMETRIC height = 0;
    WCHAR temporary[MAX_PATH + 10];
    HBITMAP bitmap;
    HGDIOBJ before;
    HANDLE file;
    HRESULT hr;
    DWORD error = 0, done;
    void *bits;
    HDC dc;
    int w, h;

    IPicture_get_Width(picture, &width);
    IPicture_get_Height(picture, &height);
    if (width <= 0 || height <= 0) return ERROR_INVALID_PARAMETER;
    w = width >= height ? PICTURE_SIZE : max(1, MulDiv(PICTURE_SIZE, width, height));
    h = height >= width ? PICTURE_SIZE : max(1, MulDiv(PICTURE_SIZE, height, width));
    if (!(dc = CreateCompatibleDC(NULL))) return ERROR_NOT_ENOUGH_MEMORY;
    if (!(bitmap = CreateDIBSection(dc, (BITMAPINFO *)&header, DIB_RGB_COLORS, &bits, NULL, 0)))
    {
        DeleteDC(dc);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    before = SelectObject(dc, bitmap);
    FillRect(dc, &all, GetStockObject(WHITE_BRUSH));
    SetStretchBltMode(dc, HALFTONE);
    /* The source's height is upwards. */
    hr = IPicture_Render(picture, dc, (PICTURE_SIZE - w) / 2, (PICTURE_SIZE - h) / 2, w, h, 0, height, width, -height,
                         NULL);
    GdiFlush();
    if (FAILED(hr)) error = ERROR_INVALID_PARAMETER;
    else
    {
        /* In one piece: the Start menu may be reading it. */
        swprintf(temporary, ARRAYSIZE(temporary), L"%ls.new", path);
        file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) error = GetLastError();
        else
        {
            if (!WriteFile(file, &start, sizeof(start), &done, NULL) ||
                !WriteFile(file, &header, sizeof(header), &done, NULL) ||
                !WriteFile(file, bits, bytes, &done, NULL) || done != bytes) error = ERROR_WRITE_FAULT;
            CloseHandle(file);
            if (!error && !MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING)) error = GetLastError();
            if (error) DeleteFileW(temporary);
        }
    }
    SelectObject(dc, before);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return error;
}

/* Copies FILE to TARGET in one piece, as a logon screen may be reading it.
 * Failing is harmless: the picture is only missing there. */
static void copy_picture(const WCHAR *file, const WCHAR *target)
{
    WCHAR temporary[MAX_PATH + 4];

    swprintf(temporary, ARRAYSIZE(temporary), L"%ls.new", target);
    if (!CopyFileW(file, temporary, FALSE) || !MoveFileExW(temporary, target, MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(temporary);
}

/* The session user's new picture FILE goes to Linux too, and the Start menu
 * reads it again. */
static void show_picture(const WCHAR *name, const WCHAR *file)
{
    SHChangeDWORDAsIDList event = {FIELD_OFFSET(SHChangeDWORDAsIDList, cbZero), PICTURE_CHANGED_EVENT, 0, 0};
    WCHAR target[MAX_PATH];

    if (!is_session_user(name)) return;
    copy_picture(file, L"H:\\.face");
    if (PathCombineW(target, LOGON_PICTURES, name)) copy_picture(file, target);
    SHChangeNotify(SHCNE_EXTENDED_EVENT, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, &event, NULL);
}

/* Has the root helper give the other account NAME the picture FILE on the
 * logon screen: 0, or a Windows error. */
static DWORD send_picture(const WCHAR *name, const WCHAR *file)
{
    struct request request = {0};
    WCHAR wide[1024];
    char *path = unix_name(file);
    BOOL ok;

    if (!path) return ERROR_PATH_NOT_FOUND;
    ok = MultiByteToWideChar(CP_UNIXCP, 0, path, -1, wide, ARRAYSIZE(wide)) != 0;
    HeapFree(GetProcessHeap(), 0, path);
    if (!ok) return ERROR_INVALID_PARAMETER;
    add_line(&request, "op", L"picture");
    add_line(&request, "name", name);
    add_line(&request, "file", wide);
    return ask_account_helper(&request);
}

/* Gives the account the picture SOURCE, a file or its URL. */
static DWORD set_picture(const WCHAR *name, const WCHAR *source)
{
    WCHAR path[MAX_PATH], file[MAX_PATH], draft[MAX_PATH + 6];
    DWORD size = MAX_PATH, error;
    IPicture *picture = NULL;
    BOOL own = is_session_user(name);

    if (!_wcsnicmp(source, L"file:", 5))
    {
        if (FAILED(PathCreateFromUrlW(source, path, &size, 0))) return ERROR_INVALID_PARAMETER;
    }
    else lstrcpynW(path, source, MAX_PATH);
    /* Only files: a URL would be fetched. */
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return ERROR_FILE_NOT_FOUND;
    if (!picture_file(name, file)) return ERROR_PATH_NOT_FOUND;
    if (FAILED(OleLoadPicturePath(path, NULL, 0, 0, &IID_IPicture, (void **)&picture)) || !picture)
        return ERROR_INVALID_PARAMETER;  /* the page says that it is no picture */
    /* Another's is a draft until an administrator's password allows it. */
    swprintf(draft, ARRAYSIZE(draft), L"%ls%ls", file, own ? L"" : L".draft");
    error = write_picture(picture, draft);
    IPicture_Release(picture);
    if (error) return error;
    if (!own)
    {
        error = send_picture(name, draft);
        /* Without XP's logon screen the picture is only this session's. */
        if (error == ERROR_NOT_SUPPORTED) error = 0;
        if (!error && !MoveFileExW(draft, file, MOVEFILE_REPLACE_EXISTING)) error = GetLastError();
        if (error)
        {
            DeleteFileW(draft);
            return error;
        }
    }
    show_picture(name, file);
    return keep(name, L"PictureSource", path);
}

/* ---- Objects ------------------------------------------------------------- */

enum kind { USERS, USER, MACHINE };

/* The members the scripts use; the default one is DISPID_VALUE. */
enum
{
    USERS_ITEM = DISPID_VALUE, USERS_LENGTH = 1, USERS_CURRENT, USERS_CREATE, USERS_REMOVE,
    USER_SETTING = DISPID_VALUE, USER_LOGGED_ON = 1, USER_PASSWORD_REQUIRED, USER_INTERACTIVE, USER_RESET, USER_CHANGE,
    MACHINE_NAME = DISPID_VALUE, MACHINE_ACCOUNT = 1, MACHINE_GUEST, MACHINE_ENABLE_GUEST, MACHINE_DISABLE_GUEST,
    MACHINE_WELCOME, MACHINE_SWITCHING, MACHINE_OFFLINE,
};

static const struct member
{
    enum kind kind;
    const WCHAR *name;
    DISPID id;
} members[] =
{
    {USERS, L"item", USERS_ITEM},
    {USERS, L"length", USERS_LENGTH},
    {USERS, L"currentUser", USERS_CURRENT},
    {USERS, L"create", USERS_CREATE},
    {USERS, L"remove", USERS_REMOVE},
    {USER, L"setting", USER_SETTING},
    {USER, L"isLoggedOn", USER_LOGGED_ON},
    {USER, L"passwordRequired", USER_PASSWORD_REQUIRED},
    {USER, L"interactiveLogonAllowed", USER_INTERACTIVE},
    {USER, L"isPasswordResetAvailable", USER_RESET},
    {USER, L"changePassword", USER_CHANGE},
    {MACHINE, L"MachineName", MACHINE_NAME},
    {MACHINE, L"AccountName", MACHINE_ACCOUNT},
    {MACHINE, L"isGuestEnabled", MACHINE_GUEST},
    {MACHINE, L"EnableGuest", MACHINE_ENABLE_GUEST},
    {MACHINE, L"DisableGuest", MACHINE_DISABLE_GUEST},
    {MACHINE, L"isFriendlyUIEnabled", MACHINE_WELCOME},
    {MACHINE, L"isMultipleUsersEnabled", MACHINE_SWITCHING},
    {MACHINE, L"isOfflineFilesEnabled", MACHINE_OFFLINE},
};

struct object
{
    IDispatch IDispatch_iface;
    LONG references;
    enum kind kind;
    WCHAR name[UNLEN + 1];  /* USER's login name */
};

static HRESULT new_object(enum kind kind, const WCHAR *name, IDispatch **out);

static HRESULT windows_error(DWORD error)
{
    return error ? HRESULT_FROM_WIN32(error) : S_OK;
}

static HRESULT give_text(VARIANT *result, const WCHAR *text)
{
    if (!(V_BSTR(result) = SysAllocString(text))) return E_OUTOFMEMORY;
    V_VT(result) = VT_BSTR;
    return S_OK;
}

static HRESULT give_flag(VARIANT *result, BOOL flag)
{
    V_VT(result) = VT_BOOL;
    V_BOOL(result) = flag ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT give_number(VARIANT *result, LONG number)
{
    V_VT(result) = VT_I4;
    V_I4(result) = number;
    return S_OK;
}

static HRESULT give_user(VARIANT *result, const WCHAR *name)
{
    HRESULT hr;

    V_VT(result) = VT_DISPATCH;
    V_DISPATCH(result) = NULL;
    if (!name) return S_OK;
    if (FAILED(hr = new_object(USER, name, &V_DISPATCH(result)))) V_VT(result) = VT_EMPTY;
    return hr;
}

/* The argument INDEX, counted from the first, as TYPE: empty when left out. */
static HRESULT argument(const DISPPARAMS *given, UINT index, VARTYPE type, VARIANT *value)
{
    VARIANT direct;
    HRESULT hr;

    VariantInit(value);
    if (index >= given->cArgs) return DISP_E_PARAMNOTOPTIONAL;
    VariantInit(&direct);
    if (FAILED(hr = VariantCopyInd(&direct, &given->rgvarg[given->cArgs - 1 - index]))) return hr;
    if (V_VT(&direct) == VT_NULL || V_VT(&direct) == VT_EMPTY)
    {
        VariantClear(&direct);
        if (type != VT_BSTR) return DISP_E_TYPEMISMATCH;
        return give_text(value, L"");
    }
    hr = VariantChangeType(value, &direct, 0, type);
    VariantClear(&direct);
    return hr;
}

/* The account number INDEX, or with NAME the one of that name. */
static HRESULT users_item(LONG index, const WCHAR *name, VARIANT *result)
{
    USER_INFO_0 *list;
    DWORD count, total, i;
    HRESULT hr;
    DWORD error = NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, (BYTE **)&list, MAX_PREFERRED_LENGTH, &count, &total,
                              NULL);

    if (error) return windows_error(error);
    for (i = 0; i < count; i++)
        if (name ? !lstrcmpiW(list[i].usri0_name, name) : (LONG)i == index) break;
    hr = give_user(result, i < count ? list[i].usri0_name : NULL);
    NetApiBufferFree(list);
    return hr;
}

static HRESULT users_invoke(DISPID id, const DISPPARAMS *given, VARIANT *result)
{
    WCHAR name[UNLEN + 1], login[LOGIN_CHARS], path[MAX_PATH];
    USER_INFO_0 *list;
    DWORD count, total, error;
    VARIANT value;
    HRESULT hr;
    BOOL files;

    switch (id)
    {
    case USERS_ITEM:
        if (given->cArgs && SUCCEEDED(argument(given, 0, VT_BSTR, &value)))
        {
            WCHAR *end;
            LONG index = wcstol(V_BSTR(&value), &end, 10);
            BOOL number = end != V_BSTR(&value) && !*end;

            hr = users_item(index, number ? NULL : V_BSTR(&value), result);
            VariantClear(&value);
            return hr;
        }
        return DISP_E_PARAMNOTOPTIONAL;
    case USERS_LENGTH:
        if ((error = NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, (BYTE **)&list, MAX_PREFERRED_LENGTH, &count, &total,
                                 NULL))) return windows_error(error);
        NetApiBufferFree(list);
        return give_number(result, count);
    case USERS_CURRENT:
        if (!session_user(name) || account_info(name, NULL, NULL, NULL, 0)) return give_user(result, NULL);
        return give_user(result, name);
    case USERS_CREATE:
        if (FAILED(hr = argument(given, 0, VT_BSTR, &value))) return hr;
        error = add_account(V_BSTR(&value), login);
        VariantClear(&value);
        return error ? windows_error(error) : give_user(result, login);
    case USERS_REMOVE:
        /* The second argument is where to copy the files, or null to delete
         * them. Only a null that is really there deletes; otherwise the home
         * folder stays where it is. */
        VariantInit(&value);
        if (given->cArgs >= 2 && FAILED(hr = VariantCopyInd(&value, &given->rgvarg[given->cArgs - 2]))) return hr;
        files = V_VT(&value) == VT_NULL;
        VariantClear(&value);
        if (FAILED(hr = argument(given, 0, VT_BSTR, &value))) return hr;
        lstrcpynW(name, V_BSTR(&value), ARRAYSIZE(name));
        VariantClear(&value);
        if ((error = delete_account(name, files))) return windows_error(error);
        if (picture_file(name, path)) DeleteFileW(path);
        return give_flag(result, TRUE);
    }
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT get_setting(const WCHAR *name, const WCHAR *setting, VARIANT *result)
{
    WCHAR text[1024];
    DWORD error;
    BOOL admin;

    if (!lstrcmpiW(setting, L"LoginName")) return give_text(result, name);
    if (!lstrcmpiW(setting, L"DisplayName"))
    {
        error = account_info(name, NULL, NULL, text, ARRAYSIZE(text));
        return error ? windows_error(error) : give_text(result, text);
    }
    if (!lstrcmpiW(setting, L"AccountType"))
    {
        error = account_info(name, &admin, NULL, NULL, 0);
        return error ? windows_error(error) : give_number(result, admin ? TYPE_OWNER : TYPE_LIMITED);
    }
    if (!lstrcmpiW(setting, L"Picture"))
    {
        picture_of(name, text);
        return give_text(result, text);
    }
    if (!lstrcmpiW(setting, L"Hint")) return give_text(result, L"");
    if (!lstrcmpiW(setting, L"PictureSource"))
    {
        read_kept(name, setting, text, ARRAYSIZE(text));
        return give_text(result, text);
    }
    return windows_error(ERROR_INVALID_PARAMETER);
}

static HRESULT put_setting(const WCHAR *name, const WCHAR *setting, const DISPPARAMS *given)
{
    USER_INFO_1011 full;
    VARIANT value;
    HRESULT hr;

    /* The new value is the last argument. */
    if (!lstrcmpiW(setting, L"AccountType"))
    {
        if (FAILED(hr = argument(given, 1, VT_I4, &value))) return hr;
        return windows_error(set_type(name, V_I4(&value)));
    }
    if (FAILED(hr = argument(given, 1, VT_BSTR, &value))) return hr;
    if (!lstrcmpiW(setting, L"DisplayName"))
    {
        full.usri1011_full_name = V_BSTR(&value);
        hr = windows_error(NetUserSetInfo(NULL, name, 1011, (BYTE *)&full, NULL));
    }
    else if (!lstrcmpiW(setting, L"Picture")) hr = windows_error(set_picture(name, V_BSTR(&value)));
    else if (!lstrcmpiW(setting, L"Hint")) hr = S_OK;  /* the pages set it with each password */
    else hr = windows_error(ERROR_INVALID_PARAMETER);
    VariantClear(&value);
    return hr;
}

static HRESULT user_invoke(const WCHAR *name, DISPID id, BOOL put, const DISPPARAMS *given, VARIANT *result)
{
    WCHAR text[64];
    VARIANT first, second;
    DWORD rid, error;
    HRESULT hr;

    switch (id)
    {
    case USER_SETTING:
        if (FAILED(hr = argument(given, 0, VT_BSTR, &first))) return hr;
        hr = put ? put_setting(name, V_BSTR(&first), given) : get_setting(name, V_BSTR(&first), result);
        VariantClear(&first);
        return hr;
    case USER_LOGGED_ON:
        /* Linux makes a user's runtime directory for as long as there is a session. */
        if (is_session_user(name)) return give_flag(result, TRUE);
        if ((error = account_info(name, NULL, &rid, NULL, 0))) return windows_error(error);
        swprintf(text, ARRAYSIZE(text), L"Z:\\run\\user\\%lu", rid);
        return give_flag(result, GetFileAttributesW(text) != INVALID_FILE_ATTRIBUTES);
    case USER_PASSWORD_REQUIRED:
        read_kept(name, L"NoPassword", text, ARRAYSIZE(text));
        return give_flag(result, !text[0]);
    case USER_INTERACTIVE:
        return give_flag(result, TRUE);
    case USER_RESET:
        return give_flag(result, FALSE);
    case USER_CHANGE:
        if (FAILED(hr = argument(given, 0, VT_BSTR, &first))) return hr;
        if (SUCCEEDED(hr = argument(given, 1, VT_BSTR, &second)))
        {
            hr = windows_error(set_password(name, V_BSTR(&first), V_BSTR(&second)));
            SecureZeroMemory(V_BSTR(&second), SysStringByteLen(V_BSTR(&second)));
            VariantClear(&second);
        }
        SecureZeroMemory(V_BSTR(&first), SysStringByteLen(V_BSTR(&first)));
        VariantClear(&first);
        return SUCCEEDED(hr) ? give_flag(result, TRUE) : hr;
    }
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT machine_invoke(DISPID id, BOOL put, const DISPPARAMS *given, VARIANT *result)
{
    WCHAR name[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = ARRAYSIZE(name);
    struct options options;
    VARIANT value;
    HRESULT hr;

    switch (id)
    {
    case MACHINE_NAME:
        return GetComputerNameW(name, &size) ? give_text(result, name) : windows_error(GetLastError());
    case MACHINE_ACCOUNT:
        /* The names of the two accounts that XP always has: the pages keep new
         * accounts from taking them. */
        if (FAILED(hr = argument(given, 0, VT_I4, &value))) return hr;
        if (V_I4(&value) == DOMAIN_USER_RID_ADMIN) return give_text(result, L"Administrator");
        if (V_I4(&value) == DOMAIN_USER_RID_GUEST) return give_text(result, L"Guest");
        return windows_error(ERROR_INVALID_PARAMETER);
    case MACHINE_GUEST:
        /* No answer: the page then leaves Guest out, which "off" would show
         * with an offer to turn it on. */
        return windows_error(ERROR_NOT_SUPPORTED);
    case MACHINE_ENABLE_GUEST:
        return windows_error(ERROR_NOT_SUPPORTED);
    case MACHINE_DISABLE_GUEST:
        return S_OK;
    case MACHINE_WELCOME:
    case MACHINE_SWITCHING:
        if (!read_options(&options) && put) return windows_error(ERROR_NOT_SUPPORTED);
        if (!put) return give_flag(result, id == MACHINE_WELCOME ? options.welcome : options.switching);
        if (FAILED(hr = argument(given, 0, VT_BOOL, &value))) return hr;
        if (id == MACHINE_WELCOME) options.welcome = V_BOOL(&value) != VARIANT_FALSE;
        else options.switching = V_BOOL(&value) != VARIANT_FALSE;
        /* Switching needs the Welcome screen. The page sets switching first, and
         * offers it only with the Welcome screen: that comes on with it. */
        if (id == MACHINE_SWITCHING && options.switching) options.welcome = TRUE;
        if (!options.welcome) options.switching = FALSE;
        return windows_error(save_options(&options));
    case MACHINE_OFFLINE:
        return give_flag(result, FALSE);
    }
    return DISP_E_MEMBERNOTFOUND;
}

/* ---- COM ----------------------------------------------------------------- */

static struct object *from_dispatch(IDispatch *self)
{
    return CONTAINING_RECORD(self, struct object, IDispatch_iface);
}

static HRESULT WINAPI object_QueryInterface(IDispatch *self, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IDispatch)) return E_NOINTERFACE;
    IDispatch_AddRef(self);
    *out = self;
    return S_OK;
}

static ULONG WINAPI object_AddRef(IDispatch *self)
{
    return InterlockedIncrement(&from_dispatch(self)->references);
}

static ULONG WINAPI object_Release(IDispatch *self)
{
    struct object *object = from_dispatch(self);
    ULONG references = InterlockedDecrement(&object->references);

    if (!references)
    {
        HeapFree(GetProcessHeap(), 0, object);
        InterlockedDecrement(&objects);
    }
    return references;
}

static HRESULT WINAPI object_GetTypeInfoCount(IDispatch *self, UINT *count)
{
    (void)self;
    if (!count) return E_POINTER;
    *count = 0;
    return S_OK;
}

static HRESULT WINAPI object_GetTypeInfo(IDispatch *self, UINT index, LCID locale, ITypeInfo **info)
{
    (void)self; (void)index; (void)locale;
    if (info) *info = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI object_GetIDsOfNames(IDispatch *self, REFIID iid, LPOLESTR *names, UINT count, LCID locale,
                                           DISPID *ids)
{
    enum kind kind = from_dispatch(self)->kind;
    UINT i;

    (void)iid; (void)locale;
    if (!names || !ids || !count) return E_INVALIDARG;
    for (i = 0; i < count; i++) ids[i] = DISPID_UNKNOWN;
    /* No argument has a name. */
    if (count > 1) return DISP_E_UNKNOWNNAME;
    for (i = 0; i < ARRAYSIZE(members); i++)
        if (members[i].kind == kind && !lstrcmpiW(members[i].name, names[0]))
        {
            ids[0] = members[i].id;
            return S_OK;
        }
    return DISP_E_UNKNOWNNAME;
}

static HRESULT WINAPI object_Invoke(IDispatch *self, DISPID id, REFIID iid, LCID locale, WORD flags,
                                    DISPPARAMS *given, VARIANT *result, EXCEPINFO *exception, UINT *wrong)
{
    struct object *object = from_dispatch(self);
    BOOL put = (flags & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) != 0;
    VARIANT answer;
    HRESULT hr;

    (void)iid; (void)locale; (void)wrong;
    if (!given) return E_INVALIDARG;
    VariantInit(&answer);
    if (put && object->kind == USERS) hr = DISP_E_MEMBERNOTFOUND;
    else if (put && object->kind == USER && id != USER_SETTING) hr = DISP_E_MEMBERNOTFOUND;
    else if (put && object->kind == MACHINE && id != MACHINE_WELCOME && id != MACHINE_SWITCHING)
        hr = DISP_E_MEMBERNOTFOUND;
    /* The page may let go of the object in a call that waits for a password. */
    else
    {
        IDispatch_AddRef(self);
        if (object->kind == USERS) hr = users_invoke(id, given, &answer);
        else if (object->kind == USER) hr = user_invoke(object->name, id, put, given, &answer);
        else hr = machine_invoke(id, put, given, &answer);
        IDispatch_Release(self);
    }
    if (FAILED(hr))
    {
        VariantClear(&answer);
        /* DISP_E_*: about the call itself. Others the script reads as error.number. */
        if (HRESULT_FACILITY(hr) == FACILITY_DISPATCH || !exception) return hr;
        memset(exception, 0, sizeof(*exception));
        exception->scode = hr;
        return DISP_E_EXCEPTION;
    }
    if (result) *result = answer;
    else VariantClear(&answer);
    return S_OK;
}

static IDispatchVtbl object_methods =
{
    object_QueryInterface, object_AddRef, object_Release,
    object_GetTypeInfoCount, object_GetTypeInfo, object_GetIDsOfNames, object_Invoke
};

static HRESULT new_object(enum kind kind, const WCHAR *name, IDispatch **out)
{
    struct object *object = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*object));

    if (!object) return E_OUTOFMEMORY;
    object->IDispatch_iface.lpVtbl = &object_methods;
    object->references = 1;
    object->kind = kind;
    if (name) lstrcpynW(object->name, name, ARRAYSIZE(object->name));
    InterlockedIncrement(&objects);
    *out = &object->IDispatch_iface;
    return S_OK;
}

struct factory
{
    IClassFactory IClassFactory_iface;
    const GUID *clsid;
    enum kind kind;
};

static HRESULT WINAPI factory_QueryInterface(IClassFactory *self, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IClassFactory)) return E_NOINTERFACE;
    *out = self;
    return S_OK;
}

/* Static factories: nothing to count. */
static ULONG WINAPI factory_AddRef(IClassFactory *self)
{
    (void)self;
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *self)
{
    (void)self;
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *self, IUnknown *outer, REFIID iid, void **out)
{
    struct factory *factory = CONTAINING_RECORD(self, struct factory, IClassFactory_iface);
    WCHAR user[UNLEN + 1];
    IDispatch *object;
    HRESULT hr;

    if (!out) return E_POINTER;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    /* A Shell.User of nobody in particular is the session's. */
    if (factory->kind == USER && !session_user(user)) return E_FAIL;
    if (FAILED(hr = new_object(factory->kind, factory->kind == USER ? user : NULL, &object))) return hr;
    hr = IDispatch_QueryInterface(object, iid, out);
    IDispatch_Release(object);
    return hr;
}

static HRESULT WINAPI factory_LockServer(IClassFactory *self, BOOL lock)
{
    (void)self;
    if (lock) InterlockedIncrement(&objects);
    else InterlockedDecrement(&objects);
    return S_OK;
}

static IClassFactoryVtbl factory_methods =
{
    factory_QueryInterface, factory_AddRef, factory_Release, factory_CreateInstance, factory_LockServer
};
static struct factory factories[] =
{
    {{&factory_methods}, &class_users, USERS},
    {{&factory_methods}, &class_user, USER},
    {{&factory_methods}, &class_machine, MACHINE},
};

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    size_t i;

    for (i = 0; i < ARRAYSIZE(factories); i++)
        if (IsEqualGUID(clsid, factories[i].clsid))
            return factory_QueryInterface(&factories[i].IClassFactory_iface, iid, out);
    if (out) *out = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return objects ? S_FALSE : S_OK;
}
