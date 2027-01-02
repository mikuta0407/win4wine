/* The session user's account picture in Windows 7's shell.
 *
 * Windows 7 keeps it in the SAM, as Wine's samlib.dll does in
 * HKLM\Software\win4wine\SAM\RID (UserTile); its Start menu and its User
 * Accounts show that one. XP's shell, the logon screens and Linux have files
 * (xp-explorer/helpers/useraccounts.c): NAME.bmp in the prefix's "User Account
 * Pictures", ~/.face, and /var/lib/win4wine/pictures/NAME. A thread of the
 * proxy gives the one what was chosen in the other: at the start, and
 * whenever User Accounts writes a picture.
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

static WCHAR user[256], own[MAX_PATH], sam[64];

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

/* Chosen in Windows 7: the files get it. */
static void give(HKEY key, const BYTE *tile, DWORD length)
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
    if (!write_file(own, small, sizeof(small)))
        fprintf(stderr, "picture: %ls: error %lu\n", own, GetLastError());
    /* \??\...: Wine's name of the Linux home */
    if (got > 4 && got + 7 < ARRAYSIZE(home) && !wcsncmp(home, L"\\??\\", 4))
    {
        home[1] = '\\';
        lstrcatW(home, L"\\.face");
        write_file(home, small, sizeof(small));
    }
    /* Only where the logon screen of XP or Windows 7 is installed: else there is no such folder. */
    swprintf(path, ARRAYSIZE(path), LOGON_PICTURES L".large-%ls", user);
    write_file(path, large, sizeof(large));
    swprintf(path, ARRAYSIZE(path), LOGON_PICTURES L"%ls", user);
    write_file(path, small, sizeof(small));
    /* XP's User Accounts marks the picture that this names: no longer the one. */
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, sam, 0, KEY_SET_VALUE | KEY_WOW64_32KEY, &xp))
    {
        RegDeleteValueW(xp, L"PictureSource");
        RegCloseKey(xp);
    }
    remember(key, tile, length, small);
}

/* Chosen elsewhere: Windows 7 gets it. */
static void take(HKEY key, const BYTE *small)
{
    static BYTE tile[TILE_LIMIT];
    SHChangeDWORDAsIDList event = {FIELD_OFFSET(SHChangeDWORDAsIDList, cbZero), PICTURE_CHANGED_EVENT, 0, 0};
    DWORD length = to_tile(small, own, tile);

    if (RegSetValueExW(key, L"UserTile", 0, REG_BINARY, tile, length)) return;
    remember(key, tile, length, small);
    SHChangeNotify(SHCNE_EXTENDED_EVENT, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, &event, NULL);
}

static void share(HKEY key)
{
    static BYTE tile[TILE_LIMIT], small[SMALL_BYTES], shared[4 + SMALL_BYTES];
    DWORD length = sizeof(tile), last = sizeof(shared);
    BOOL chosen = !RegQueryValueExW(key, L"UserTile", NULL, NULL, tile, &length) && length;
    BOOL known = !RegQueryValueExW(key, L"SharedPicture", NULL, NULL, shared, &last) && last == sizeof(shared);

    if (chosen && (!known || picture_number(shared, 4) != sum(tile, length)))
        give(key, tile, length);
    else if (read_file(own, small, sizeof(small)) && picture_valid(small, PICTURE_SMALL) &&
             (!chosen || memcmp(small, shared + 4, sizeof(small))))
        take(key, small);
}

/* Names the session user's own file and key. */
static BOOL find_user(void)
{
    DWORD length = ARRAYSIZE(user), size, domain = 0;
    BYTE sid[SECURITY_MAX_SID_SIZE];
    WCHAR folder[MAX_PATH], computer[256];
    SID_NAME_USE use;

    size = sizeof(sid);
    domain = ARRAYSIZE(computer);
    if (!GetUserNameW(user, &length) || wcspbrk(user, L"\\/:") ||
        !LookupAccountNameW(NULL, user, sid, &size, computer, &domain, &use) ||
        FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, folder)))
        return FALSE;
    swprintf(sam, ARRAYSIZE(sam), L"Software\\win4wine\\SAM\\%lu",
             *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1));
    return swprintf(own, ARRAYSIZE(own), L"%ls\\Microsoft\\User Account Pictures\\%ls.bmp", folder, user) > 0;
}

static DWORD WINAPI watch(void *unused)
{
    HANDLE changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    HKEY key;

    (void)unused;
    /* Windows 7's shell is a 64-bit program, this one is not. */
    if (!changed || !find_user() ||
        RegCreateKeyExW(HKEY_LOCAL_MACHINE, sam, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, &key, NULL))
    {
        fprintf(stderr, "picture: no account: it is not shared\n");
        return 1;
    }
    do
    {
        if (RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, changed, TRUE)) return 1;
        share(key);
    } while (!WaitForSingleObject(changed, INFINITE));
    return 0;
}

void picture_start(void)
{
    HANDLE thread = CreateThread(NULL, 0, watch, NULL, 0, NULL);

    if (thread) CloseHandle(thread);
    else fprintf(stderr, "picture: no thread: error %lu\n", GetLastError());
}
