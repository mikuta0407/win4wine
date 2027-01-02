/* What the shell's property handlers do when the tags of a media file are changed (Wine
 * patch mf-media-property-writing): which properties are writable, what the calls return,
 * what is read back, how the tags lie in the file, and whether the sound and the picture
 * are still the same bytes. Also runs on Windows; compare the outputs.
 *   media-tags-write.exe FOLDER [OUTPUT [each|keep]]
 * With "each", every property is set alone, in a fresh copy of the file. With "keep", the
 * copies get single values only and stay in the temporary folder, for another program to read.
 * The files of FOLDER are copied to the temporary folder; they are not changed themselves.
 * Build: x86_64-w64-mingw32-gcc -municode -O2 -o media-tags-write.exe media-tags-write.c -lole32 -lshell32 -luuid */
#define COBJMACROS
#include "probe-output.h"
#include <initguid.h>
#include <shlobj.h>
#include <propsys.h>

DEFINE_GUID(iid_property_store, 0x886d8eeb,0x8cf2,0x4446,0x8d,0x02,0xcd,0xba,0x1d,0xbd,0xcf,0x99);
DEFINE_GUID(iid_capabilities, 0xc8e2d566,0x186e,0x4d49,0xbf,0x41,0x69,0x09,0xea,0xd5,0x6a,0xcc);

typedef HRESULT (WINAPI *get_store_t)(PCWSTR, IBindCtx *, int, REFIID, void **);
static get_store_t get_store;

#define SUMMARY 0xf29f85e0,0x4ff9,0x1068,{0xab,0x91,0x08,0x00,0x2b,0x27,0xb3,0xd9}
#define MUSIC   0x56a3372e,0xce9c,0x11d2,{0x9f,0x0e,0x00,0x60,0x97,0xc6,0x86,0xf6}
#define MEDIA   0x64440492,0x4c8b,0x11d1,{0x8b,0x70,0x08,0x00,0x36,0xb1,0x1a,0x03}
static const struct { const char *name; PROPERTYKEY key; VARTYPE vt; } keys[] =
{
    {"Title",         {{SUMMARY}, 2},   VT_LPWSTR},
    {"Author",        {{SUMMARY}, 4},   VT_VECTOR | VT_LPWSTR},
    {"Comment",       {{SUMMARY}, 6},   VT_LPWSTR},
    {"Rating",        {{MEDIA}, 9},     VT_UI4},
    {"AlbumArtist",   {{MUSIC}, 13},    VT_LPWSTR},
    {"AlbumTitle",    {{MUSIC}, 4},     VT_LPWSTR},
    {"Year",          {{MUSIC}, 5},     VT_UI4},
    {"TrackNumber",   {{MUSIC}, 7},     VT_UI4},
    {"Genre",         {{MUSIC}, 11},    VT_VECTOR | VT_LPWSTR},
    {"Artist",        {{MUSIC}, 2},     VT_VECTOR | VT_LPWSTR},
    {"Composer",      {{MEDIA}, 19},    VT_VECTOR | VT_LPWSTR},
    {"Conductor",     {{MUSIC}, 36},    VT_VECTOR | VT_LPWSTR},
    {"PartOfSet",     {{MUSIC}, 37},    VT_LPWSTR},
    {"Writer",        {{MEDIA}, 23},    VT_VECTOR | VT_LPWSTR},
    {"SubTitle",      {{MUSIC}, 38},    VT_LPWSTR},
    {"Publisher",     {{MEDIA}, 30},    VT_LPWSTR},
    {"BeatsPerMinute", {{MUSIC}, 35},   VT_LPWSTR},
    {"Duration",      {{0x64440490,0x4c8b,0x11d1,{0x8b,0x70,0x08,0x00,0x36,0xb1,0x1a,0x03}}, 3}, VT_UI8},
};

static void print_value(const PROPVARIANT *value)
{
    char text[600];
    ULONG i;

    fprintf(out, "type %x", value->vt);
    if (value->vt == VT_LPWSTR)
    {
        WideCharToMultiByte(CP_UTF8, 0, value->pwszVal, -1, text, sizeof(text), NULL, NULL);
        fprintf(out, " \"%s\"", text);
    }
    else if (value->vt == (VT_VECTOR | VT_LPWSTR))
        for (i = 0; i < value->calpwstr.cElems; i++)
        {
            WideCharToMultiByte(CP_UTF8, 0, value->calpwstr.pElems[i], -1, text, sizeof(text), NULL, NULL);
            fprintf(out, " \"%s\"", text);
        }
    else if (value->vt == VT_UI4) fprintf(out, " %lu", value->ulVal);
}

static void print_properties(const WCHAR *path, const char *when)
{
    IPropertyStore *store;
    PROPVARIANT value;
    unsigned int i;
    HRESULT hr = get_store(path, NULL, 1, &iid_property_store, (void **)&store);

    fprintf(out, " %s: %08lx\n", when, hr);
    if (FAILED(hr)) return;
    for (i = 0; i < ARRAYSIZE(keys) - 1; i++)
    {
        PropVariantInit(&value);
        IPropertyStore_GetValue(store, &keys[i].key, &value);
        if (value.vt)
        {
            fprintf(out, "  %s ", keys[i].name);
            print_value(&value);
            fprintf(out, "\n");
        }
        PropVariantClear(&value);
    }
    IPropertyStore_Release(store);
}

static DWORD be32(const BYTE *p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static DWORD hash(const BYTE *p, size_t size)
{
    DWORD h = 2166136261u;
    while (size--) h = (h ^ *p++) * 16777619u;
    return h;
}

static void print_bytes(const BYTE *p, DWORD size, DWORD most)
{
    DWORD i;
    for (i = 0; i < size && i < most; i++) fprintf(out, "%02x", p[i]);
    fprintf(out, size > most ? "...\n" : "\n");
}

static void print_boxes(const BYTE *p, size_t size, int depth)
{
    size_t pos = 0;

    while (pos + 8 <= size)
    {
        DWORD length = be32(p + pos);
        BOOL leaf = TRUE;

        if (length < 8 || length > size - pos) { fprintf(out, "  bad box\n"); return; }
        if (!memcmp(p + pos + 4, "moov", 4) || !memcmp(p + pos + 4, "udta", 4) || !memcmp(p + pos + 4, "ilst", 4)) leaf = FALSE;
        fprintf(out, "  %*s%02x%.3s %lu", depth * 2, "", p[pos + 4], p + pos + 5, length);
        if (!memcmp(p + pos + 4, "mdat", 4)) fprintf(out, " hash %08lx", hash(p + pos + 8, length - 8));
        if (!memcmp(p + pos + 4, "meta", 4) && length > 12)
        {
            fprintf(out, "\n");
            print_boxes(p + pos + 12, length - 12, depth + 1);
        }
        else if (!leaf)
        {
            fprintf(out, "\n");
            if (p[pos + 4] == 'i')
            {
                size_t item = pos + 8;
                while (item + 8 <= pos + length && be32(p + item) >= 8 && be32(p + item) <= pos + length - item)
                {
                    fprintf(out, "  %*s%02x%.3s %lu ", depth * 2 + 2, "", p[item + 4], p + item + 5, be32(p + item));
                    print_bytes(p + item + 8, be32(p + item) - 8, 120);
                    item += be32(p + item);
                }
            }
            else print_boxes(p + pos + 8, length - 8, depth + 1);
        }
        else fprintf(out, "\n");
        pos += length;
    }
}

static void print_layout(const WCHAR *path)
{
    FILE *file = _wfopen(path, L"rb");
    BYTE *data;
    size_t size, pos;

    if (!file) return;
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    data = calloc(1, size + 16);
    size = fread(data, 1, size, file);
    fclose(file);

    fprintf(out, " size %u\n", (unsigned int)size);
    if (size > 138 && !memcmp(data + size - 128, "TAG", 3))
    {
        fprintf(out, "  ID3v1 ");
        print_bytes(data + size - 128, 128, 128);
        size -= 128;
    }
    if (!memcmp(data, "ID3", 3))
    {
        DWORD length = data[6] << 21 | data[7] << 14 | data[8] << 7 | data[9];

        fprintf(out, "  ID3v2.%u flags %x size %lu\n", data[3], data[5], length);
        if (length + 10 > size) { free(data); return; }
        for (pos = 10; pos + 10 < length + 10 && data[pos]; )
        {
            DWORD frame = data[3] == 4 ? (DWORD)(data[pos + 4] << 21 | data[pos + 5] << 14 | data[pos + 6] << 7 | data[pos + 7])
                                       : be32(data + pos + 4);
            fprintf(out, "   %.4s %lu flags %02x%02x ", data + pos, frame, data[pos + 8], data[pos + 9]);
            if (frame > length) break;
            print_bytes(data + pos + 10, frame, 80);
            pos += 10 + frame;
        }
        fprintf(out, "   padding %lu\n", (DWORD)(length + 10 - pos));
        fprintf(out, "  sound hash %08lx\n", hash(data + length + 10, size - length - 10));
    }
    else if (be32(data) == 0x3026b275)
    {
        DWORD header = *(DWORD *)(data + 16);

        fprintf(out, "  ASF header %lu objects %lu file size %lu\n", header, *(DWORD *)(data + 24), (DWORD)size);
        if (header > size) { fprintf(out, "  bad header\n"); free(data); return; }
        for (pos = 30; pos + 24 <= header; pos += *(DWORD *)(data + pos + 16))
        {
            DWORD length = *(DWORD *)(data + pos + 16);
            fprintf(out, "   %08lx %lu ", *(DWORD *)(data + pos), length);
            if (length < 24 || length > header) break;
            print_bytes(data + pos + 24, length - 24, *(DWORD *)(data + pos) == 0x75b22633 || *(DWORD *)(data + pos) == 0xd2d0a440 ? 700 : 32);
        }
        fprintf(out, "  data hash %08lx\n", hash(data + header, size - header));
    }
    else if (!memcmp(data + 4, "ftyp", 4)) print_boxes(data, size, 0);
    else fprintf(out, "  no tag, hash %08lx\n", hash(data, size));
    free(data);
}

static HRESULT set_string(IPropertyStore *store, unsigned int key, const WCHAR *first, const WCHAR *second)
{
    WCHAR *strings[2] = {(WCHAR *)first, (WCHAR *)second};
    PROPVARIANT value;

    PropVariantInit(&value);
    if (keys[key].vt == VT_LPWSTR)
    {
        value.vt = VT_LPWSTR;
        value.pwszVal = strings[0];
    }
    else
    {
        value.vt = VT_VECTOR | VT_LPWSTR;
        value.calpwstr.cElems = second ? 2 : 1;
        value.calpwstr.pElems = strings;
    }
    return IPropertyStore_SetValue(store, &keys[key].key, &value);
}

static HRESULT set_number(IPropertyStore *store, unsigned int key, DWORD number)
{
    PROPVARIANT value;

    PropVariantInit(&value);
    value.vt = VT_UI4;
    value.ulVal = number;
    return IPropertyStore_SetValue(store, &keys[key].key, &value);
}

static HRESULT set_key(IPropertyStore *store, unsigned int key)
{
    switch (key)
    {
    case 0: return set_string(store, key, L"\xd55c\xae00", NULL); /* not in the Japanese or Western code page */
    case 8: return set_string(store, key, L"My own genre", NULL);
    default: return keys[key].vt == VT_UI4 ? set_number(store, key, 50) : set_string(store, key, L"Text", NULL);
    }
}

static void write_each(const WCHAR *original, const WCHAR *path, const WCHAR *name)
{
    IPropertyStore *store;
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(keys); i++) /* the last one: two artists */
    {
        CopyFileW(original, path, FALSE);
        SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
        fprintf(out, "[%ls] %s alone\n", name, keys[i].vt == VT_UI8 ? "Two authors" : keys[i].name);
        if (FAILED(hr = get_store(path, NULL, 3, &iid_property_store, (void **)&store)))
        {
            fprintf(out, " open for writing: %08lx\n", hr);
            return;
        }
        fprintf(out, " set: %08lx", keys[i].vt == VT_UI8 ? set_string(store, 1, L"One", L"Two") : set_key(store, i));
        fprintf(out, " commit: %08lx\n", IPropertyStore_Commit(store));
        IPropertyStore_Release(store);
        print_properties(path, "read back");
        print_layout(path);
        fflush(out);
    }
}

static void write_tags(const WCHAR *path, const WCHAR *name, BOOL keep)
{
    IPropertyStoreCapabilities *capabilities;
    IPropertyStore *store;
    PROPVARIANT empty;
    unsigned int i;
    HRESULT hr;

    fprintf(out, "[%ls]\n", name);
    /* 2: GPS_READWRITE, with the handler's properties only */
    hr = get_store(path, NULL, 3, &iid_property_store, (void **)&store);
    fprintf(out, " open for writing: %08lx\n", hr);
    if (FAILED(hr)) return;
    if (SUCCEEDED(IPropertyStore_QueryInterface(store, &iid_capabilities, (void **)&capabilities)))
    {
        fprintf(out, " writable:");
        for (i = 0; i < ARRAYSIZE(keys); i++)
            if (IPropertyStoreCapabilities_IsPropertyWritable(capabilities, &keys[i].key) == S_OK) fprintf(out, " %s", keys[i].name);
        fprintf(out, "\n");
        IPropertyStoreCapabilities_Release(capabilities);
    }
    fprintf(out, " set: %08lx", set_string(store, 0, L"New title \x65b0\x3057\x3044\x984c", NULL));
    fprintf(out, " %08lx", set_string(store, 1, L"Artist One", keep ? NULL : L"\x6b4c\x624b"));
    fprintf(out, " %08lx", set_string(store, 2, L"A comment", NULL));
    fprintf(out, " %08lx", set_number(store, 3, 75));
    fprintf(out, " %08lx", set_string(store, 4, L"Album artist", NULL));
    fprintf(out, " %08lx", set_string(store, 5, L"New album", NULL));
    fprintf(out, " %08lx", set_number(store, 6, 2020));
    fprintf(out, " %08lx", set_number(store, 7, 7));
    fprintf(out, " %08lx", set_string(store, 8, L"Jazz", keep ? NULL : L"My own genre"));
    fprintf(out, " %08lx", set_string(store, 10, L"Composer", NULL));
    fprintf(out, " %08lx\n", set_string(store, 12, L"1/2", NULL));
    hr = IPropertyStore_Commit(store);
    IPropertyStore_Release(store);
    fprintf(out, " commit: %08lx\n", hr);
    print_properties(path, "read back");
    print_layout(path);
    if (keep) return;

    /* takes two away */
    hr = get_store(path, NULL, 3, &iid_property_store, (void **)&store);
    if (FAILED(hr)) return;
    PropVariantInit(&empty);
    fprintf(out, " remove: %08lx", IPropertyStore_SetValue(store, &keys[0].key, &empty));
    fprintf(out, " %08lx", IPropertyStore_SetValue(store, &keys[8].key, &empty));
    hr = IPropertyStore_Commit(store);
    IPropertyStore_Release(store);
    fprintf(out, " commit: %08lx\n", hr);
    print_properties(path, "read back");
    print_layout(path);
}

int wmain(int argc, WCHAR **argv)
{
    WCHAR path[MAX_PATH], copy[MAX_PATH], temp[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;

    if (argc < 2 || !open_output(argc > 2 ? argv[2] : NULL)) return 1;
    CoInitialize(NULL);
    get_store = (void *)GetProcAddress(LoadLibraryW(L"shell32.dll"), "SHGetPropertyStoreFromParsingName");
    GetTempPathW(ARRAYSIZE(temp), temp);
    swprintf(path, MAX_PATH, L"%ls\\*", argv[1]);
    find = FindFirstFileW(path, &data);
    if (!get_store || find == INVALID_HANDLE_VALUE) return 1;
    do
    {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        swprintf(path, MAX_PATH, L"%ls\\%ls", argv[1], data.cFileName);
        swprintf(copy, MAX_PATH, L"%lstagwrite-%ls", temp, data.cFileName);
        if (!CopyFileW(path, copy, FALSE)) continue;
        SetFileAttributesW(copy, FILE_ATTRIBUTE_NORMAL);
        if (argc > 3 && !lstrcmpW(argv[3], L"each")) write_each(path, copy, data.cFileName);
        else write_tags(copy, data.cFileName, argc > 3);
        fflush(out);
        if (argc < 4 || lstrcmpW(argv[3], L"keep")) DeleteFileW(copy);
    } while (FindNextFileW(find, &data));
    emit("== end\n");
    CoUninitialize();
    return 0;
}
