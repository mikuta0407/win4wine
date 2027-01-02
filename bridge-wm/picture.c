/* The accounts' pictures in Windows 7's shell.
 *
 * Windows 7 keeps them in the SAM, as Wine's samlib.dll does in
 * HKLM\Software\win4wine\SAM\RID (UserTile); its Start menu and its User
 * Accounts show that one. XP's shell, the logon screens and Linux have files
 * (xp-explorer/helpers/useraccounts.c): NAME.bmp in the prefix's "User Account
 * Pictures", ~/.face, and /var/lib/win4wine/pictures/NAME. A thread of the
 * proxy gives the one what was chosen in the other: at the start, and
 * whenever User Accounts writes a picture.
 *
 * Another account's goes to the logon screen through the account helper
 * (session/account.c, "picture"), which asks for an administrator's password,
 * as XP's User Accounts does it; that user's next session takes it from there.
 * Refused, it stays this Windows 7's alone.
 *
 * UserTile as Windows 7 SP1 wrote it (seen in its registry after choosing a
 * picture in the Control Panel): the numbers 1 and 3, then three fields, each
 * with its number, its size in bytes (a multiple of 4) and its bytes: 1, a
 * bitmap of 126x126 with 16 bits (5, 6 and 5) a pixel; 0, "bmp"; 2, the path
 * of the file chosen.
 *
 * What the two had in common last is in SharedPicture there: a sum of UserTile
 * and the small picture. So a picture chosen in Windows 7 is told from
 * one chosen elsewhere since. */
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include "../greeter/account-picture.h"
#include "../xp-explorer/helpers/linuxhelper.h"
#include "picture.h"

#define TILE_LIMIT 32768 /* the SAM's */
#define TILE_BITMAP 80   /* where the pixels begin: both headers, the three masks and a fourth */
#define TILE_STRIDE (PICTURE_LARGE * 2)
#define TILE_BYTES (TILE_BITMAP + TILE_STRIDE * PICTURE_LARGE)
#define SMALL_BYTES PICTURE_BYTES(PICTURE_SMALL)
#define LARGE_BYTES PICTURE_BYTES(PICTURE_LARGE)
#define LOGON_PICTURES L"\\\\?\\unix\\var\\lib\\win4wine\\pictures\\"
/* SHCNE_EXTENDED_EVENT that has the Start menu read the picture again, as in useraccounts.c. */
#define PICTURE_CHANGED_EVENT 11

/* Longer than the helper's own limits: the password prompt may wait. */
#define ACCOUNT_MS 420000
#define SAM L"Software\\win4wine\\SAM"
#define SESSION_RID 1000 /* the session's user, whatever the uid */
#define LAST_RID 59999   /* as linuxaccounts.c */

struct account
{
    BOOL other; /* not the session's user */
    WCHAR name[256], file[MAX_PATH], sam[64];
};

static WCHAR folder[MAX_PATH]; /* XP's pictures */

static void put(BYTE *at, DWORD value)
{
    memcpy(at, &value, sizeof(value));
}

/* Exactly LENGTH bytes of the file PATH. */
static BOOL read_file(const WCHAR *path, BYTE *data, DWORD length)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, 0, NULL);
    DWORD done = 0;
    BOOL ok;

    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ok = GetFileSize(file, NULL) == length && ReadFile(file, data, length, &done, NULL) && done == length;
    CloseHandle(file);
    return ok;
}

/* In one piece, as a logon screen may be reading it. Every user may write in its
 * folder: the new file is never one that was there. */
static BOOL write_file(const WCHAR *path, const BYTE *data, DWORD length)
{
    WCHAR temporary[MAX_PATH + 8];
    HANDLE file;
    DWORD done = 0;
    BOOL ok;

    swprintf(temporary, ARRAYSIZE(temporary), L"%ls.new", path);
    DeleteFileW(temporary);
    file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return FALSE;
    ok = WriteFile(file, data, length, &done, NULL) && done == length;
    CloseHandle(file);
    if (!ok || !MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileW(temporary);
        return FALSE;
    }
    return TRUE;
}

static DWORD sum(const BYTE *data, DWORD length)
{
    DWORD value = 2166136261u; /* FNV-1a */
    while (length--) value = (value ^ *data++) * 16777619u;
    return value;
}

/* The bitmap in UserTile as a large picture. */
static BOOL from_tile(const BYTE *tile, DWORD length, BYTE *large)
{
    const BYTE *bitmap = tile + 16;
    DWORD start;

    if (length < 16 + TILE_BYTES || picture_number(tile, 4) != 1 || picture_number(tile + 8, 4) != 1 ||
        picture_number(tile + 12, 4) < TILE_BYTES || picture_number(tile + 12, 4) > length - 16 || bitmap[0] != 'B' ||
        bitmap[1] != 'M' || (start = picture_number(bitmap + 10, 4)) < 54 ||
        start > picture_number(tile + 12, 4) - TILE_STRIDE * PICTURE_LARGE ||
        picture_number(bitmap + 18, 4) != PICTURE_LARGE || picture_number(bitmap + 22, 4) != PICTURE_LARGE ||
        picture_number(bitmap + 28, 2) != 16 || picture_number(bitmap + 30, 4) != BI_BITFIELDS ||
        picture_number(bitmap + 54, 4) != 0xf800 || picture_number(bitmap + 58, 4) != 0x7e0 ||
        picture_number(bitmap + 62, 4) != 0x1f)
        return FALSE;
    memset(large, 0, LARGE_BYTES);
    picture_header(large, PICTURE_LARGE);
    for (int y = 0; y < PICTURE_LARGE; y++)
        for (int x = 0; x < PICTURE_LARGE; x++)
        {
            unsigned pixel = picture_number(bitmap + start + y * TILE_STRIDE + x * 2, 2);
            BYTE *to = large + PICTURE_HEADER + y * PICTURE_STRIDE(PICTURE_LARGE) + x * 3;
            to[0] = ((pixel & 31) * 255 + 15) / 31;
            to[1] = ((pixel >> 5 & 63) * 255 + 31) / 63;
            to[2] = ((pixel >> 11) * 255 + 15) / 31;
        }
    return TRUE;
}

/* The small picture as UserTile (TILE_LIMIT bytes): its length. */
static DWORD to_tile(const BYTE *small, const WCHAR *path, BYTE *tile)
{
    BYTE *bitmap = tile + 16, *next = bitmap + TILE_BYTES;
    DWORD name = (lstrlenW(path) + 1) * sizeof(WCHAR);

    memset(tile, 0, TILE_LIMIT);
    put(tile, 1);
    put(tile + 4, 3);
    put(tile + 8, 1);
    put(tile + 12, TILE_BYTES);
    memcpy(bitmap, "BM", 2);
    put(bitmap + 2, TILE_BYTES);
    put(bitmap + 10, TILE_BITMAP);
    put(bitmap + 14, 40);
    put(bitmap + 18, PICTURE_LARGE);
    put(bitmap + 22, PICTURE_LARGE);
    put(bitmap + 26, 1 | 16 << 16);
    put(bitmap + 30, BI_BITFIELDS);
    put(bitmap + 34, TILE_STRIDE * PICTURE_LARGE);
    put(bitmap + 54, 0xf800);
    put(bitmap + 58, 0x7e0);
    put(bitmap + 62, 0x1f);
    for (int y = 0; y < PICTURE_LARGE; y++)
        for (int x = 0; x < PICTURE_LARGE; x++)
        {
            /* Between the four nearest pixels, in 1/256 */
            int v = max(0, (2 * y + 1) * 128 * PICTURE_SMALL / PICTURE_LARGE - 128);
            int u = max(0, (2 * x + 1) * 128 * PICTURE_SMALL / PICTURE_LARGE - 128);
            int y0 = v >> 8, x0 = u >> 8, y1 = min(y0 + 1, PICTURE_SMALL - 1), x1 = min(x0 + 1, PICTURE_SMALL - 1);
            unsigned colour[3];
            for (int c = 0; c < 3; c++)
            {
#define AT(row, column) small[PICTURE_HEADER + (row) * PICTURE_STRIDE(PICTURE_SMALL) + (column) * 3 + c]
                int lower = AT(y0, x0) * (256 - (u & 255)) + AT(y0, x1) * (u & 255);
                int upper = AT(y1, x0) * (256 - (u & 255)) + AT(y1, x1) * (u & 255);
#undef AT
                colour[c] = (lower * (256 - (v & 255)) + upper * (v & 255) + 32768) >> 16;
            }
            WORD pixel = (WORD)((colour[2] * 31 + 127) / 255 << 11 | (colour[1] * 63 + 127) / 255 << 5 |
                                (colour[0] * 31 + 127) / 255);
            memcpy(bitmap + TILE_BITMAP + y * TILE_STRIDE + x * 2, &pixel, sizeof(pixel));
        }
    put(next + 4, 8);
    memcpy(next + 8, L"bmp", 8);
    put(next + 16, 2);
    put(next + 20, (name + 3) / 4 * 4);
    memcpy(next + 24, path, name);
    return (DWORD)(next + 24 - tile) + (name + 3) / 4 * 4;
}

/* Both have the same picture now. */
static void remember(HKEY key, const BYTE *tile, DWORD length, const BYTE *small)
{
    BYTE shared[4 + SMALL_BYTES];

    put(shared, sum(tile, length));
    memcpy(shared + 4, small, SMALL_BYTES);
    RegSetValueExW(key, L"SharedPicture", 0, REG_BINARY, shared, sizeof(shared));
}

/* Has the root helper put the picture FILE of the other account NAME on the logon screen: 0, or an error. */
static DWORD send_picture(const WCHAR *name, const WCHAR *file)
{
    struct request request = {0};
    WCHAR provider[MAX_PATH], wide[1024];
    DWORD size = sizeof(provider);
    char *path;
    BOOL ok;

    /* The helper is beside the account provider. */
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"Software\\win4wine", L"AccountProvider",
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, NULL, provider, &size)) return ERROR_MOD_NOT_FOUND;
    if (!(path = unix_name(file))) return ERROR_PATH_NOT_FOUND;
    ok = MultiByteToWideChar(CP_UNIXCP, 0, path, -1, wide, ARRAYSIZE(wide)) != 0;
    HeapFree(GetProcessHeap(), 0, path);
    if (!ok) return ERROR_INVALID_PARAMETER;
    add_line(&request, "op", L"picture");
    add_line(&request, "name", name);
    add_line(&request, "file", wide);
    return run_helper_beside(provider, L"account", &request, NULL, 0, ACCOUNT_MS);
}

/* XP's file of the account, or zeros without one. */
static void read_small(const struct account *account, BYTE *small)
{
    if (!read_file(account->file, small, SMALL_BYTES)) memset(small, 0, SMALL_BYTES);
}

/* Chosen in Windows 7 for another account. */
static void give_other(const struct account *account, HKEY key, const BYTE *tile, DWORD length)
{
    static BYTE large[LARGE_BYTES], small[SMALL_BYTES];
    WCHAR draft[MAX_PATH + 6];
    DWORD error = ERROR_INVALID_DATA;

    if (from_tile(tile, length, large))
    {
        picture_shrink(large, small);
        /* A draft until an administrator's password allows it. */
        swprintf(draft, ARRAYSIZE(draft), L"%ls.draft", account->file);
        error = write_file(draft, small, sizeof(small)) ? send_picture(account->name, draft) : GetLastError();
        /* Without a logon screen of ours the picture is only this session's. */
        if (error == ERROR_NOT_SUPPORTED) error = 0;
        if (!error && !MoveFileExW(draft, account->file, MOVEFILE_REPLACE_EXISTING)) error = GetLastError();
        if (error) DeleteFileW(draft);
    }
    if (error)
    {
        fprintf(stderr, "picture: %ls: not shared: error %lu\n", account->name, error);
        read_small(account, small); /* not asked again about this one */
    }
    remember(key, tile, length, small);
}

/* Chosen in Windows 7: the files get it. */
static void give(const struct account *account, HKEY key, const BYTE *tile, DWORD length)
{
    static BYTE large[LARGE_BYTES], small[SMALL_BYTES];
    WCHAR path[MAX_PATH], home[MAX_PATH];
    DWORD got = GetEnvironmentVariableW(L"WINEHOMEDIR", home, ARRAYSIZE(home));
    HKEY xp;

    if (!from_tile(tile, length, large))
    {
        fprintf(stderr, "picture: the one chosen has another format: it stays Windows 7's alone\n");
        return;
    }
    picture_shrink(large, small);
    if (!write_file(account->file, small, sizeof(small)))
        fprintf(stderr, "picture: %ls: error %lu\n", account->file, GetLastError());
    /* \??\...: Wine's name of the Linux home */
    if (got > 4 && got + 7 < ARRAYSIZE(home) && !wcsncmp(home, L"\\??\\", 4))
    {
        home[1] = '\\';
        lstrcatW(home, L"\\.face");
        write_file(home, small, sizeof(small));
    }
    /* Only where the logon screen of XP or Windows 7 is installed: else there is no such folder. */
    swprintf(path, ARRAYSIZE(path), LOGON_PICTURES L".large-%ls", account->name);
    write_file(path, large, sizeof(large));
    swprintf(path, ARRAYSIZE(path), LOGON_PICTURES L"%ls", account->name);
    write_file(path, small, sizeof(small));
    /* XP's User Accounts marks the picture that this names: no longer the one. */
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, account->sam, 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &xp))
    {
        RegDeleteValueW(xp, L"PictureSource");
        RegCloseKey(xp);
    }
    remember(key, tile, length, small);
}

/* Chosen elsewhere: Windows 7 gets it. */
static void take(const struct account *account, HKEY key, const BYTE *small)
{
    static BYTE tile[TILE_LIMIT];
    SHChangeDWORDAsIDList event = {FIELD_OFFSET(SHChangeDWORDAsIDList, cbZero), PICTURE_CHANGED_EVENT, 0, 0};
    DWORD length = to_tile(small, account->file, tile);

    if (RegSetValueExW(key, L"UserTile", 0, REG_BINARY, tile, length)) return;
    remember(key, tile, length, small);
    if (!account->other) SHChangeNotify(SHCNE_EXTENDED_EVENT, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, &event, NULL);
}

/* STARTING: the session does; nobody is asked for a password then. */
static void share(const struct account *account, HKEY key, BOOL starting)
{
    static BYTE tile[TILE_LIMIT], small[SMALL_BYTES], shared[4 + SMALL_BYTES];
    DWORD length = sizeof(tile), last = sizeof(shared);
    BOOL chosen = !RegQueryValueExW(key, L"UserTile", NULL, NULL, tile, &length) && length;
    BOOL known = !RegQueryValueExW(key, L"SharedPicture", NULL, NULL, shared, &last) && last == sizeof(shared);

    if (chosen && (!known || picture_number(shared, 4) != sum(tile, length)))
    {
        if (!account->other) give(account, key, tile, length);
        else if (!starting) give_other(account, key, tile, length);
        else
        {
            read_small(account, small);
            remember(key, tile, length, small);
        }
    }
    else if (read_file(account->file, small, sizeof(small)) && picture_valid(small, PICTURE_SMALL) &&
             (!chosen || memcmp(small, shared + 4, sizeof(small))))
        take(account, key, small);
}

/* Shares the picture of the account NAME, with the relative identifier RID. */
static void share_account(const WCHAR *name, unsigned long rid, BOOL starting)
{
    struct account account = {.other = rid != SESSION_RID};
    HKEY key;

    if (wcspbrk(name, L"\\/:") || lstrlenW(name) >= (int)ARRAYSIZE(account.name)) return;
    lstrcpyW(account.name, name);
    swprintf(account.sam, ARRAYSIZE(account.sam), SAM L"\\%lu", rid);
    if (swprintf(account.file, ARRAYSIZE(account.file), L"%ls\\%ls.bmp", folder, name) <= 0) return;
    /* Another account without a picture needs no key. Windows 7's shell is a 64-bit program, this one is not. */
    if (account.other && GetFileAttributesW(account.file) == INVALID_FILE_ATTRIBUTES)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, account.sam, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, &key)) return;
    }
    else if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, account.sam, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL,
                             &key, NULL))
        return;
    share(&account, key, starting);
    RegCloseKey(key);
}

/* The other accounts, numbered as the account provider numbers them
 * (xp-explorer/helpers/linuxaccounts.c): Windows 7's is a 64-bit DLL, which
 * this program cannot ask through LookupAccountSid. */
static void share_others(const WCHAR *user, BOOL starting)
{
    FILE *file = _wfopen(L"Z:\\etc\\passwd", L"rb");
    char line[1024];

    while (file && fgets(line, sizeof(line), file))
    {
        char *password = strchr(line, ':'), *uid = password ? strchr(password + 1, ':') : NULL;
        unsigned long rid = uid ? strtoul(uid + 1, NULL, 10) : 0;
        WCHAR name[256];

        if (rid <= SESSION_RID || rid > LAST_RID) continue;
        *password = 0;
        if (MultiByteToWideChar(CP_UTF8, 0, line, -1, name, ARRAYSIZE(name)) && lstrcmpiW(name, user))
            share_account(name, rid, starting);
    }
    if (file) fclose(file);
}

static DWORD WINAPI watch(void *unused)
{
    HANDLE changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    WCHAR user[256], data[MAX_PATH];
    DWORD length = ARRAYSIZE(user);
    BOOL starting = TRUE;
    HKEY all;

    (void)unused;
    if (!changed || !GetUserNameW(user, &length) ||
        FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, data)) ||
        swprintf(folder, ARRAYSIZE(folder), L"%ls\\Microsoft\\User Account Pictures", data) <= 0 ||
        RegCreateKeyExW(HKEY_LOCAL_MACHINE, SAM, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &all, NULL))
    {
        fprintf(stderr, "picture: no account: it is not shared\n");
        return 1;
    }
    do
    {
        if (RegNotifyChangeKeyValue(all, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE))
            return 1;
        share_account(user, SESSION_RID, starting);
        share_others(user, starting);
        starting = FALSE;
    } while (!WaitForSingleObject(changed, INFINITE));
    return 0;
}

void picture_start(void)
{
    HANDLE thread = CreateThread(NULL, 0, watch, NULL, 0, NULL);

    if (thread) CloseHandle(thread);
    else fprintf(stderr, "picture: no thread: error %lu\n", GetLastError());
}
