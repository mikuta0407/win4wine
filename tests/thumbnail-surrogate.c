/* Pictures' thumbnails from Windows 7's thumbnail cache, several at once (Wine patch
 * combase-rpcss-cross-process-calls-one-surrogate).
 *
 * Windows 7's Personalization asks thumbcache.dll (IThumbnailCache) for each
 * theme's picture. The cache extracts it in a DLL surrogate (dllhost.exe) with
 * the picture's thumbnail provider, which returns an HBITMAP. Wine gave the
 * shell the surrogate's bare bitmap handle (black pictures) and started a
 * dllhost.exe for every picture asked at the same time, none of which ended.
 *
 * The probe asks for the thumbnails of the given pictures, one thread each, at
 * the same time and without the cache, and checks that each has pixels that
 * are not black and that at most one new dllhost.exe ran. Needs a Windows 7
 * prefix with thumbcache.dll and PhotoMetadataHandler.dll (the Win7 shell's).
 * Build it 64-bit (MINGW_CC=x86_64-w64-mingw32-gcc tests/build.sh).
 *
 *   thumbnail-surrogate-test.exe PICTURE...   PASS/FAIL per picture and for
 *                                             the surrogates; exit code 0 on PASS */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <stdio.h>

DEFINE_GUID(clsid_local_thumbnail_cache, 0x50ef4544, 0xac9f, 0x4a8e, 0xb2, 0x1b, 0x8a, 0x26, 0x18, 0x0d, 0xb1, 0x3f);
DEFINE_GUID(iid_thumbnail_cache, 0xf676c15d, 0x596a, 0x4ce2, 0x82, 0x34, 0x33, 0x99, 0x6f, 0x44, 0x5d, 0xb1);

/* thumbcache.h (documented; not in MinGW's headers) */
typedef struct shared_bitmap shared_bitmap;
struct shared_bitmap_vtbl {
    HRESULT (WINAPI *QueryInterface)(shared_bitmap *, REFIID, void **);
    ULONG (WINAPI *AddRef)(shared_bitmap *);
    ULONG (WINAPI *Release)(shared_bitmap *);
    HRESULT (WINAPI *GetSharedBitmap)(shared_bitmap *, HBITMAP *);
    HRESULT (WINAPI *GetSize)(shared_bitmap *, SIZE *);
    HRESULT (WINAPI *GetFormat)(shared_bitmap *, int *);
    HRESULT (WINAPI *InitializeBitmap)(shared_bitmap *, HBITMAP, int);
    HRESULT (WINAPI *Detach)(shared_bitmap *, HBITMAP *);
};
struct shared_bitmap { const struct shared_bitmap_vtbl *lpVtbl; };

typedef struct thumbnail_cache thumbnail_cache;
struct thumbnail_cache_vtbl {
    HRESULT (WINAPI *QueryInterface)(thumbnail_cache *, REFIID, void **);
    ULONG (WINAPI *AddRef)(thumbnail_cache *);
    ULONG (WINAPI *Release)(thumbnail_cache *);
    HRESULT (WINAPI *GetThumbnail)(thumbnail_cache *, IShellItem *, UINT, DWORD, shared_bitmap **, DWORD *, BYTE *);
    HRESULT (WINAPI *GetThumbnailByID)(thumbnail_cache *, BYTE, UINT, shared_bitmap **, DWORD *);
};
struct thumbnail_cache { const struct thumbnail_cache_vtbl *lpVtbl; };

#define WTS_FORCEEXTRACTION 0x4
#define WTS_EXTRACTDONOTCACHE 0x20

struct job { const WCHAR *path; HANDLE start; int ok; };

static int dllhosts(DWORD *ids, int max)
{
    PROCESSENTRY32W entry;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    int count = 0;
    memset(&entry, 0, sizeof(entry));
    entry.dwSize = sizeof(entry);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    if (Process32FirstW(snap, &entry))
        do if (!_wcsicmp(entry.szExeFile, L"dllhost.exe") && count < max) ids[count++] = entry.th32ProcessID;
        while (Process32NextW(snap, &entry));
    CloseHandle(snap);
    return count;
}

/* 1 when the bitmap has a pixel that is not black */
static int has_picture(HBITMAP bitmap, LONG *width, LONG *height)
{
    BITMAPINFO info;
    BITMAP bm;
    HDC dc;
    DWORD *bits;
    LONG i;
    int lit = 0;
    if (!GetObjectW(bitmap, sizeof(bm), &bm)) return 0;
    *width = bm.bmWidth; *height = bm.bmHeight;
    memset(&info, 0, sizeof(info));
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = bm.bmWidth;
    info.bmiHeader.biHeight = -bm.bmHeight;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    bits = calloc(bm.bmWidth * bm.bmHeight, sizeof(*bits));
    dc = GetDC(NULL);
    if (bits && GetDIBits(dc, bitmap, 0, bm.bmHeight, bits, &info, DIB_RGB_COLORS))
        for (i = 0; i < bm.bmWidth * bm.bmHeight && !lit; i++) lit = (bits[i] & 0xffffff) != 0;
    ReleaseDC(NULL, dc);
    free(bits);
    return lit;
}

static DWORD WINAPI extract(void *param)
{
    struct job *job = param;
    thumbnail_cache *cache = NULL;
    shared_bitmap *shared = NULL;
    IShellItem *item = NULL;
    HBITMAP bitmap = NULL;
    DWORD flags = 0;
    BYTE id[16];
    LONG width = 0, height = 0;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&clsid_local_thumbnail_cache, NULL, CLSCTX_INPROC_SERVER, &iid_thumbnail_cache, (void **)&cache);
    if (SUCCEEDED(hr)) hr = SHCreateItemFromParsingName(job->path, NULL, &IID_IShellItem, (void **)&item);
    WaitForSingleObject(job->start, INFINITE);
    if (SUCCEEDED(hr)) hr = cache->lpVtbl->GetThumbnail(cache, item, 96, WTS_FORCEEXTRACTION | WTS_EXTRACTDONOTCACHE,
                                                        &shared, &flags, id);
    if (SUCCEEDED(hr)) hr = shared->lpVtbl->GetSharedBitmap(shared, &bitmap);
    job->ok = SUCCEEDED(hr) && has_picture(bitmap, &width, &height);
    printf("%s %ls: hr %#lx, %ldx%ld\n", job->ok ? "PASS" : "FAIL", job->path, hr, width, height);
    if (shared) shared->lpVtbl->Release(shared);
    if (item) IShellItem_Release(item);
    if (cache) cache->lpVtbl->Release(cache);
    CoUninitialize();
    return 0;
}

int wmain(int argc, WCHAR **argv)
{
    DWORD before[64], after[64];
    struct job jobs[16];
    HANDLE threads[16], start = CreateEventW(NULL, TRUE, FALSE, NULL);
    int count = argc - 1, i, j, old, now, started = 0, failed = 0;

    if (count < 1 || count > 16) {
        fprintf(stderr, "usage: thumbnail-surrogate-test PICTURE... (1 to 16)\n");
        return 2;
    }
    old = dllhosts(before, 64);
    for (i = 0; i < count; i++) {
        jobs[i].path = argv[i + 1];
        jobs[i].start = start;
        threads[i] = CreateThread(NULL, 0, extract, &jobs[i], 0, NULL);
    }
    Sleep(500);
    SetEvent(start);
    WaitForMultipleObjects(count, threads, TRUE, 120000);
    now = dllhosts(after, 64);
    for (i = 0; i < now; i++) {
        for (j = 0; j < old && before[j] != after[i]; j++);
        if (j == old) started++;
    }
    for (i = 0; i < count; i++) failed += !jobs[i].ok;
    printf("%s new dllhost.exe: %d\n", started <= 1 ? "PASS" : "FAIL", started);
    return failed || started > 1;
}
