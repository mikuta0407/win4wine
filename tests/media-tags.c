/* What the shell's property handlers return for the media files of a folder, and
 * where the version resources of files with an MUI file come from (Wine patches
 * mf-media-property-handlers and dlls-version-resource-of-mui-file). Also runs on
 * Windows; compare the outputs.
 *   media-tags.exe FOLDER [OUTPUT]
 * Build: i686-w64-mingw32-gcc -municode -O2 -o media-tags.exe media-tags.c -lole32 -lshell32 -lversion -luuid */
#define COBJMACROS
#include "probe-output.h"
#include <initguid.h>
#include <shlobj.h>
#include <propsys.h>

DEFINE_GUID(iid_property_store, 0x886d8eeb,0x8cf2,0x4446,0x8d,0x02,0xcd,0xba,0x1d,0xbd,0xcf,0x99);

typedef HRESULT (WINAPI *get_store_t)(PCWSTR, IBindCtx *, int, REFIID, void **);

static void print_string(const WCHAR *string)
{
    char text[1024] = "";

    WideCharToMultiByte(CP_UTF8, 0, string, -1, text, sizeof(text), NULL, NULL);
    fprintf(out, " \"%s\"", text);
}

/* a picture: how long, and its first bytes */
static void print_stream(IStream *stream)
{
    BYTE bytes[12];
    STATSTG stat = {0};
    ULONG i, size = 0;

    IStream_Stat(stream, &stat, STATFLAG_NONAME);
    IStream_Read(stream, bytes, sizeof(bytes), &size);
    fprintf(out, " %lu bytes ", stat.cbSize.LowPart);
    for (i = 0; i < size; i++) fprintf(out, "%02x", bytes[i]);
}

static void print_guid(const GUID *guid)
{
    WCHAR text[50];

    StringFromGUID2(guid, text, 50);
    fprintf(out, " %ls", text);
}

static void properties(const WCHAR *path, const WCHAR *name, get_store_t get)
{
    IPropertyStore *store;
    DWORD count = 0, i, j;
    HRESULT hr;

    /* 1: GPS_HANDLERPROPERTIESONLY */
    hr = get(path, NULL, 1, &iid_property_store, (void **)&store);
    fprintf(out, "[%ls] %08lx\n", name, hr);
    if (FAILED(hr)) return;
    IPropertyStore_GetCount(store, &count);
    for (i = 0; i < count; i++)
    {
        PROPERTYKEY key;
        PROPVARIANT value;

        PropVariantInit(&value);
        IPropertyStore_GetAt(store, i, &key);
        IPropertyStore_GetValue(store, &key, &value);
        print_guid(&key.fmtid);
        fprintf(out, " %lu type %x:", key.pid, value.vt);
        switch (value.vt)
        {
        case VT_LPWSTR: print_string(value.pwszVal); break;
        case VT_VECTOR | VT_LPWSTR:
            for (j = 0; j < value.calpwstr.cElems; j++) print_string(value.calpwstr.pElems[j]);
            break;
        case VT_UI8: fprintf(out, " %lu ms", (ULONG)(value.uhVal.QuadPart / 10000)); break;
        case VT_BOOL: fprintf(out, " %d", value.boolVal); break;
        case VT_CLSID: print_guid(value.puuid); break;
        case VT_STREAM: print_stream(value.pStream); break;
        default: fprintf(out, " %lu", value.ulVal); break;
        }
        fprintf(out, "\n");
        PropVariantClear(&value);
    }
    IPropertyStore_Release(store);
}

static void version(const WCHAR *file)
{
    HMODULE module = LoadLibraryExW(file, NULL, LOAD_LIBRARY_AS_DATAFILE);
    VS_FIXEDFILEINFO *fixed;
    DWORD size, handle;
    HRSRC resource;
    BYTE *data;
    UINT len;

    fprintf(out, "[%ls]%s\n", file, module ? "" : " not loaded");
    if (!module) return;
    if ((resource = FindResourceW(module, MAKEINTRESOURCEW(1), (WCHAR *)RT_VERSION)))
    {
        /* the fixed part follows the header and "VS_VERSION_INFO" */
        fixed = (VS_FIXEDFILEINFO *)((BYTE *)LockResource(LoadResource(module, resource)) + 40);
        fprintf(out, " FindResource: size %lu version %08lx.%08lx type %lx\n", SizeofResource(module, resource),
                fixed->dwFileVersionMS, fixed->dwFileVersionLS, fixed->dwFileType);
    }
    size = GetFileVersionInfoSizeW(file, &handle);
    data = calloc(1, size + 1);
    if (size && GetFileVersionInfoW(file, 0, size, data) && VerQueryValueW(data, L"\\", (void **)&fixed, &len))
    {
        DWORD *translation;

        fprintf(out, " GetFileVersionInfo: size %lu version %08lx.%08lx type %lx", size,
                fixed->dwFileVersionMS, fixed->dwFileVersionLS, fixed->dwFileType);
        if (VerQueryValueW(data, L"\\VarFileInfo\\Translation", (void **)&translation, &len))
            fprintf(out, " translation %08lx", *translation);
        fprintf(out, "\n");
    }
    free(data);
}

int wmain(int argc, WCHAR **argv)
{
    WIN32_FIND_DATAW data;
    WCHAR path[MAX_PATH];
    get_store_t get;
    HANDLE find;

    if (argc < 2 || !open_output(argc > 2 ? argv[2] : NULL)) return 1;
    CoInitialize(NULL);
    version(L"shell32.dll");
    version(L"wmp.dll");
    if (!(get = (void *)GetProcAddress(LoadLibraryW(L"shell32.dll"), "SHGetPropertyStoreFromParsingName")))
        get = (void *)GetProcAddress(LoadLibraryW(L"propsys.dll"), "SHGetPropertyStoreFromParsingName");
    swprintf(path, MAX_PATH, L"%ls\\*", argv[1]);
    find = FindFirstFileW(path, &data);
    if (!get || find == INVALID_HANDLE_VALUE) return 1;
    do
    {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        swprintf(path, MAX_PATH, L"%ls\\%ls", argv[1], data.cFileName);
        properties(path, data.cFileName, get);
    } while (FindNextFileW(find, &data));
    CoUninitialize();
    return 0;
}
