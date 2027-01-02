/* A surface of DirectDrawEx with DDSCAPS_OWNDC gives its DC more than once, and can be locked while the
 * DC is held (Wine patch ddrawex-owndc-permanent-dc).
 *
 *     x86_64-w64-mingw32-gcc -O2 -o ddrawex-owndc.exe ddrawex-owndc.c -lole32 -lgdi32
 *     ddrawex-owndc.exe        exit status: the number of failures
 *
 * On Windows up to 8.1 (later ones may lack ddrawex.dll) and in Wine. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>

DEFINE_GUID(CLSID_factory, 0x4fd2a832, 0x86c8, 0x11d0, 0x8f, 0xca, 0x00, 0xc0, 0x4f, 0xd9, 0x18, 0x9d);
DEFINE_GUID(IID_factory, 0x4fd2a833, 0x86c8, 0x11d0, 0x8f, 0xca, 0x00, 0xc0, 0x4f, 0xd9, 0x18, 0x9d);

typedef struct factory factory;
struct factory
{
    struct
    {
        HRESULT (WINAPI *QueryInterface)(factory *, REFIID, void **);
        ULONG (WINAPI *AddRef)(factory *);
        ULONG (WINAPI *Release)(factory *);
        HRESULT (WINAPI *CreateDirectDraw)(factory *, GUID *, HWND, DWORD, DWORD, IUnknown *, IDirectDraw **);
    } *vtable;
};

static int failures;

static void check(const char *what, HRESULT hr, HRESULT wanted)
{
    printf("%s %s: %#lx\n", hr == wanted ? "ok  " : "FAIL", what, hr);
    failures += hr != wanted;
}

int main(void)
{
    DDSURFACEDESC desc = {.dwSize = sizeof(desc)}, locked = {.dwSize = sizeof(locked)};
    IDirectDrawSurface *surface = NULL;
    IDirectDraw *ddraw = NULL;
    factory *f = NULL;
    HDC dc = NULL, again = NULL;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoCreateInstance(&CLSID_factory, NULL, CLSCTX_INPROC_SERVER, &IID_factory, (void **)&f);
    check("the factory", hr, S_OK);
    if (FAILED(hr)) return failures;
    hr = f->vtable->CreateDirectDraw(f, NULL, GetDesktopWindow(), DDSCL_NORMAL, 0, NULL, &ddraw);
    check("CreateDirectDraw", hr, DD_OK);
    if (FAILED(hr)) return failures;

    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = desc.dwHeight = 16;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY | DDSCAPS_OWNDC;
    hr = IDirectDraw_CreateSurface(ddraw, &desc, &surface, NULL);
    check("CreateSurface", hr, DD_OK);
    if (FAILED(hr)) return failures;

    check("GetDC", IDirectDrawSurface_GetDC(surface, &dc), DD_OK);
    check("GetDC again", IDirectDrawSurface_GetDC(surface, &again), DD_OK);
    check("the same DC", dc && dc == again ? S_OK : E_FAIL, S_OK);
    SetPixel(dc, 1, 0, RGB(255, 0, 0));
    GdiFlush();
    hr = IDirectDrawSurface_Lock(surface, NULL, &locked, DDLOCK_WAIT, NULL);
    check("Lock while the DC is held", hr, DD_OK);
    if (SUCCEEDED(hr))
    {
        check("what the DC drew", ((DWORD *)locked.lpSurface)[1] & 0xffffff ? S_OK : E_FAIL, S_OK);
        IDirectDrawSurface_Unlock(surface, NULL);
    }
    check("ReleaseDC", IDirectDrawSurface_ReleaseDC(surface, dc), DD_OK);
    memset(&locked, 0, sizeof(locked));
    locked.dwSize = sizeof(locked);
    check("GetSurfaceDesc", IDirectDrawSurface_GetSurfaceDesc(surface, &locked), DD_OK);
    printf("caps %#lx\n", locked.ddsCaps.dwCaps);
    check("DDSCAPS_OWNDC stays", locked.ddsCaps.dwCaps & DDSCAPS_OWNDC ? S_OK : E_FAIL, S_OK);

    IDirectDrawSurface_Release(surface);
    IDirectDraw_Release(ddraw);
    f->vtable->Release(f);
    CoUninitialize();
    return failures;
}
