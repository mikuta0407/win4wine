/* "Linux Update" in the Control Panel: a shell namespace extension, so that it
 * opens in the Control Panel's own window with its address bar, Back and Forward.
 * Explorer browses into the folder here; what it shows is linux-update-page.c's.
 *
 *   Linux Update               page 1
 *     important, optional      page 2, at the important or at the optional updates
 *       step                   empty, see step()
 *     step
 *
 * From Microsoft's public documentation:
 *   learn.microsoft.com/windows/win32/shell/nse-works      Understanding Shell Namespace Extensions
 *   learn.microsoft.com/windows/win32/shell/nse-implement  Implementing the Basic Folder Object Interfaces
 *   learn.microsoft.com/windows/win32/shell/nse-junction   Specifying a Namespace Extension's Location
 *   learn.microsoft.com/windows/win32/api/shobjidl_core    IShellView, IShellBrowser, IExplorerPaneVisibility
 *
 * w4w registers it (linuxUpdate in w4w/internal/win7/parts.go). bridge-wm/build.sh
 * builds it with the page as .local/bridge/linux-update.dll, for 64-bit Explorer. */
#ifndef UNICODE
#define UNICODE
#endif
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include "linux-update-page.h"
#include <shlguid.h>
#include <commctrl.h>
#include <stddef.h>

/* linuxUpdateClsid in parts.go. */
DEFINE_GUID(class_id, 0x84929f77, 0x7e25, 0x4925, 0xb0, 0x1f, 0xcd, 0xf5, 0x46, 0x58, 0xfe, 0xd2);
/* Which views are ours: only they know it. */
DEFINE_GUID(our_view, 0x5b9b5c0e, 0x2d1f, 0x4c0b, 0x9a, 0x53, 0x6e, 0x0c, 0x71, 0xd4, 0x2b, 0x8f);

#define WM_STEP (WM_APP + 100) /* to the step's page and back; linux-update-page.c has the first ones */

HINSTANCE module;
LONG objects;

/* The items ------------------------------------------------------------------- */

struct item {
    USHORT size;
    BYTE mark[3], place;
    USHORT end;
};

static const struct item all_items[] = {
    { offsetof(struct item, end), { 'w', '4', 'w' }, PLACE_IMPORTANT, 0 },
    { offsetof(struct item, end), { 'w', '4', 'w' }, PLACE_OPTIONAL, 0 },
    { offsetof(struct item, end), { 'w', '4', 'w' }, PLACE_STEP, 0 },
};
static const WCHAR *const names[] = { L"important", L"optional", L"step" }; /* for parsing */

LPCITEMIDLIST item_for(enum place place)
{
    return (LPCITEMIDLIST)&all_items[place - PLACE_IMPORTANT];
}

/* The place of ITEM's first part, or PLACE_MAIN if it is none of ours. */
static enum place place_of(LPCITEMIDLIST item)
{
    int i;

    for (i = 0; item && i < (int)ARRAYSIZE(all_items); i++)
        if (item->mkid.cb == all_items[i].size && !memcmp(item, &all_items[i], all_items[i].size))
            return all_items[i].place;
    return PLACE_MAIN;
}

/* Whether the folder PLACE has ITEM. */
static BOOL has_item(enum place place, LPCITEMIDLIST item)
{
    enum place found = place_of(item);

    return found == PLACE_STEP ? place != PLACE_STEP : found != PLACE_MAIN && place == PLACE_MAIN;
}

/* The view -------------------------------------------------------------------- */

struct view {
    IShellView IShellView_iface;
    IFolderView IFolderView_iface;
    IShellFolder *folder;
    enum place place;
    LPITEMIDLIST where;
    LONG references;
    IShellBrowser *browser;
    FOLDERSETTINGS settings;
    HWND window;
    BOOL step; /* go to the step's page, or back from it, when Explorer has shown this one */
};

static struct view *view_of(IShellView *iface)
{
    return CONTAINING_RECORD(iface, struct view, IShellView_iface);
}

static HRESULT WINAPI view_QueryInterface(IShellView *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IOleWindow) || IsEqualIID(iid, &IID_IShellView) ||
        IsEqualIID(iid, &our_view)) *out = iface;
    else if (IsEqualIID(iid, &IID_IFolderView)) *out = &view_of(iface)->IFolderView_iface;
    else return E_NOINTERFACE;
    IShellView_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI view_AddRef(IShellView *iface)
{
    return InterlockedIncrement(&view_of(iface)->references);
}

/* At most 10 times in 10 seconds in this process, whatever happens: a page that
 * went back and forth for ever would leave Explorer no rest. */
static BOOL may_step(void)
{
    static SRWLOCK lock = SRWLOCK_INIT;
    static DWORD start;
    static int count;
    BOOL may;

    AcquireSRWLockExclusive(&lock);
    if (GetTickCount() - start > 10000)
    {
        start = GetTickCount();
        count = 0;
    }
    may = ++count <= 10;
    ReleaseSRWLockExclusive(&lock);
    return may;
}

/* Explorer asks which panes to show (panes_GetPaneState) only when the view before
 * was ours too, although it should always: Microsoft calls it a bug in its answer
 * in microsoft.public.platformsdk.shell, "IExplorerPaneVisibility problems in
 * Vista", January 11, 2007, and Windows 7 has it as well. So a page that the user
 * opens from somewhere else goes to an empty page of ours and back, once. With
 * SBSP_CREATENOHISTORY neither is in Back and Forward. */
static void step(IShellBrowser *browser, BOOL back)
{
    IShellBrowser_AddRef(browser); /* the view goes in this call */
    IShellBrowser_BrowseObject(browser, back ? NULL : item_for(PLACE_STEP),
                               SBSP_SAMEBROWSER | SBSP_CREATENOHISTORY | (back ? SBSP_PARENT : SBSP_RELATIVE));
    IShellBrowser_Release(browser);
}

static LRESULT CALLBACK step_procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id,
                                       DWORD_PTR data)
{
    struct view *view = (struct view *)data;

    (void)id;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, step_procedure, 0);
    if (message != WM_STEP) return DefSubclassProc(window, message, wparam, lparam);
    if (view->browser) step(view->browser, view->place == PLACE_STEP);
    return 0;
}

static HRESULT WINAPI view_DestroyViewWindow(IShellView *iface)
{
    struct view *view = view_of(iface);

    if (view->window) DestroyWindow(view->window);
    view->window = NULL;
    if (view->browser) IShellBrowser_Release(view->browser);
    view->browser = NULL;
    return S_OK;
}

static ULONG WINAPI view_Release(IShellView *iface)
{
    struct view *view = view_of(iface);
    ULONG left = InterlockedDecrement(&view->references);

    if (left) return left;
    view_DestroyViewWindow(iface);
    IShellFolder_Release(view->folder);
    CoTaskMemFree(view->where);
    free(view);
    InterlockedDecrement(&objects);
    return 0;
}

static HRESULT WINAPI view_GetWindow(IShellView *iface, HWND *window)
{
    if (!window) return E_POINTER;
    *window = view_of(iface)->window;
    return *window ? S_OK : E_FAIL;
}

static HRESULT WINAPI view_ContextSensitiveHelp(IShellView *iface, BOOL enter)
{
    (void)iface, (void)enter;
    return E_NOTIMPL;
}

static HRESULT WINAPI view_TranslateAccelerator(IShellView *iface, MSG *message)
{
    struct view *view = view_of(iface);

    return view->window && message && page_key(view->window, message) ? S_OK : S_FALSE; /* else Explorer's own keys */
}

static HRESULT WINAPI view_EnableModeless(IShellView *iface, BOOL enable)
{
    (void)iface, (void)enable;
    return S_OK;
}

static HRESULT WINAPI view_UIActivate(IShellView *iface, UINT state)
{
    struct view *view = view_of(iface);

    if (state == SVUIA_DEACTIVATE || !view->window) return S_OK;
    if (view->step) PostMessageW(view->window, WM_STEP, 0, 0);
    view->step = FALSE;
    if (state == SVUIA_ACTIVATE_FOCUS) SetFocus(view->window);
    return S_OK;
}

static HRESULT WINAPI view_Refresh(IShellView *iface)
{
    struct view *view = view_of(iface);

    if (view->window) page_refresh(view->window);
    return S_OK;
}

static HRESULT WINAPI view_CreateViewWindow(IShellView *iface, IShellView *previous, LPCFOLDERSETTINGS settings,
                                            IShellBrowser *browser, RECT *rect, HWND *window)
{
    struct view *view = view_of(iface);
    HWND parent = NULL;
    IUnknown *ours = NULL;
    HRESULT hr;

    if (!window || !browser || !rect) return E_POINTER;
    *window = NULL;
    if (view->window) return E_UNEXPECTED;
    if (FAILED(hr = IShellBrowser_GetWindow(browser, &parent))) return hr;
    if (settings) view->settings = *settings;
    if (previous && SUCCEEDED(IShellView_QueryInterface(previous, &our_view, (void **)&ours))) IUnknown_Release(ours);
    if (!(view->window = page_create(parent, rect, view->place, browser, view->where, !ours))) return E_FAIL;
    IShellBrowser_AddRef(browser);
    view->browser = browser;
    view->step = (view->place == PLACE_STEP || (!ours && may_step())) &&
                 SetWindowSubclass(view->window, step_procedure, 0, (DWORD_PTR)view);
    *window = view->window;
    return S_OK;
}

static HRESULT WINAPI view_GetCurrentInfo(IShellView *iface, FOLDERSETTINGS *settings)
{
    if (!settings) return E_POINTER;
    *settings = view_of(iface)->settings;
    return S_OK;
}

static HRESULT WINAPI view_AddPropertySheetPages(IShellView *iface, DWORD reserved, LPFNSVADDPROPSHEETPAGE add, LPARAM data)
{
    (void)iface, (void)reserved, (void)add, (void)data;
    return E_NOTIMPL;
}

static HRESULT WINAPI view_SaveViewState(IShellView *iface)
{
    (void)iface;
    return S_OK;
}

static HRESULT WINAPI view_SelectItem(IShellView *iface, LPCITEMIDLIST item, SVSIF flags)
{
    (void)iface, (void)item, (void)flags;
    return S_OK; /* none is shown as one */
}

static HRESULT WINAPI view_GetItemObject(IShellView *iface, UINT item, REFIID iid, void **out)
{
    (void)iface, (void)item, (void)iid;
    if (out) *out = NULL;
    return E_NOINTERFACE;
}

static IShellViewVtbl view_vtbl = {
    view_QueryInterface, view_AddRef, view_Release, view_GetWindow, view_ContextSensitiveHelp, view_TranslateAccelerator,
    view_EnableModeless, view_UIActivate, view_Refresh, view_CreateViewWindow, view_DestroyViewWindow,
    view_GetCurrentInfo, view_AddPropertySheetPages, view_SaveViewState, view_SelectItem, view_GetItemObject
};

/* Explorer asks the view for its folder, and that which panes to show (documented
 * with IExplorerPaneVisibility). It has no items of its own. */
static struct view *view_of_items(IFolderView *iface)
{
    return CONTAINING_RECORD(iface, struct view, IFolderView_iface);
}

static HRESULT WINAPI items_QueryInterface(IFolderView *iface, REFIID iid, void **out)
{
    return view_QueryInterface(&view_of_items(iface)->IShellView_iface, iid, out);
}

static ULONG WINAPI items_AddRef(IFolderView *iface)
{
    return view_AddRef(&view_of_items(iface)->IShellView_iface);
}

static ULONG WINAPI items_Release(IFolderView *iface)
{
    return view_Release(&view_of_items(iface)->IShellView_iface);
}

static HRESULT WINAPI items_GetCurrentViewMode(IFolderView *iface, UINT *mode)
{
    if (!mode) return E_POINTER;
    *mode = view_of_items(iface)->settings.ViewMode;
    return S_OK;
}

static HRESULT WINAPI items_SetCurrentViewMode(IFolderView *iface, UINT mode)
{
    (void)iface, (void)mode;
    return S_OK;
}

static HRESULT WINAPI items_GetFolder(IFolderView *iface, REFIID iid, void **out)
{
    return IShellFolder_QueryInterface(view_of_items(iface)->folder, iid, out);
}

static HRESULT WINAPI items_Item(IFolderView *iface, int index, LPITEMIDLIST *item)
{
    (void)iface, (void)index;
    if (item) *item = NULL;
    return E_INVALIDARG;
}

static HRESULT WINAPI items_ItemCount(IFolderView *iface, UINT flags, int *count)
{
    (void)iface, (void)flags;
    if (!count) return E_POINTER;
    *count = 0;
    return S_OK;
}

static HRESULT WINAPI items_Items(IFolderView *iface, UINT flags, REFIID iid, void **out)
{
    (void)iface, (void)flags, (void)iid;
    if (out) *out = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI items_none(IFolderView *iface, int *index)
{
    (void)iface;
    if (index) *index = -1;
    return S_FALSE;
}

static HRESULT WINAPI items_GetItemPosition(IFolderView *iface, LPCITEMIDLIST item, POINT *point)
{
    (void)iface, (void)item, (void)point;
    return E_INVALIDARG;
}

static HRESULT WINAPI items_GetSpacing(IFolderView *iface, POINT *point)
{
    (void)iface, (void)point;
    return E_NOTIMPL;
}

static HRESULT WINAPI items_GetAutoArrange(IFolderView *iface)
{
    (void)iface;
    return S_FALSE;
}

static HRESULT WINAPI items_SelectItem(IFolderView *iface, int index, DWORD flags)
{
    (void)iface, (void)index, (void)flags;
    return S_OK;
}

static HRESULT WINAPI items_SelectAndPositionItems(IFolderView *iface, UINT count, LPCITEMIDLIST *items, POINT *points,
                                                   DWORD flags)
{
    (void)iface, (void)count, (void)items, (void)points, (void)flags;
    return S_OK;
}

static IFolderViewVtbl items_vtbl = {
    items_QueryInterface, items_AddRef, items_Release, items_GetCurrentViewMode, items_SetCurrentViewMode, items_GetFolder,
    items_Item, items_ItemCount, items_Items, items_none, items_none, items_GetItemPosition, items_GetSpacing,
    items_GetSpacing, items_GetAutoArrange, items_SelectItem, items_SelectAndPositionItems
};

static HRESULT make_view(IShellFolder *folder, enum place place, LPCITEMIDLIST where, REFIID iid, void **out)
{
    struct view *view = calloc(1, sizeof(*view));
    HRESULT hr;

    if (!view) return E_OUTOFMEMORY;
    view->IShellView_iface.lpVtbl = &view_vtbl;
    view->IFolderView_iface.lpVtbl = &items_vtbl;
    IShellFolder_AddRef(folder);
    view->folder = folder;
    view->place = place;
    view->where = where ? ILClone(where) : NULL;
    view->references = 1;
    view->settings.ViewMode = FVM_ICON;
    InterlockedIncrement(&objects);
    hr = IShellView_QueryInterface(&view->IShellView_iface, iid, out);
    IShellView_Release(&view->IShellView_iface);
    return hr;
}

/* The picture of an item, in the address bar: the DLL's first -------------------- */

/* IExtractIconW, whose C declaration in mingw-w64 has no IUnknown. */
struct picture {
    const struct picture_vtbl *vtbl;
    LONG references;
};

struct picture_vtbl {
    HRESULT (WINAPI *QueryInterface)(struct picture *, REFIID, void **);
    ULONG (WINAPI *AddRef)(struct picture *);
    ULONG (WINAPI *Release)(struct picture *);
    HRESULT (WINAPI *GetIconLocation)(struct picture *, UINT, WCHAR *, UINT, int *, UINT *);
    HRESULT (WINAPI *Extract)(struct picture *, LPCWSTR, UINT, HICON *, HICON *, UINT);
};

static HRESULT WINAPI picture_QueryInterface(struct picture *picture, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IExtractIconW) ? picture : NULL;
    if (!*out) return E_NOINTERFACE;
    InterlockedIncrement(&picture->references);
    return S_OK;
}

static ULONG WINAPI picture_AddRef(struct picture *picture)
{
    return InterlockedIncrement(&picture->references);
}

static ULONG WINAPI picture_Release(struct picture *picture)
{
    ULONG left = InterlockedDecrement(&picture->references);

    if (left) return left;
    free(picture);
    InterlockedDecrement(&objects);
    return 0;
}

static HRESULT WINAPI picture_GetIconLocation(struct picture *picture, UINT flags, WCHAR *file, UINT size, int *index,
                                              UINT *kind)
{
    DWORD length;

    (void)picture, (void)flags;
    if (!file || !index || !kind) return E_POINTER;
    length = GetModuleFileNameW(module, file, size);
    *index = 0;
    *kind = GIL_PERINSTANCE;
    return length && length < size ? S_OK : E_FAIL;
}

static HRESULT WINAPI picture_Extract(struct picture *picture, LPCWSTR file, UINT index, HICON *large, HICON *small,
                                      UINT size)
{
    (void)picture, (void)file, (void)index, (void)large, (void)small, (void)size;
    return S_FALSE; /* the caller takes it from the file */
}

static const struct picture_vtbl picture_vtbl = {
    picture_QueryInterface, picture_AddRef, picture_Release, picture_GetIconLocation, picture_Extract
};

static HRESULT make_picture(void **out)
{
    struct picture *picture = calloc(1, sizeof(*picture));

    if (!picture) return E_OUTOFMEMORY;
    picture->vtbl = &picture_vtbl;
    picture->references = 1;
    InterlockedIncrement(&objects);
    *out = picture;
    return S_OK;
}

/* The folder ------------------------------------------------------------------ */

struct folder {
    IShellFolder IShellFolder_iface;
    IPersistFolder2 IPersistFolder2_iface;
    IExplorerPaneVisibility IExplorerPaneVisibility_iface;
    LONG references;
    enum place place;
    LPITEMIDLIST where;
};

static struct folder *folder_of(IShellFolder *iface)
{
    return CONTAINING_RECORD(iface, struct folder, IShellFolder_iface);
}

static struct folder *folder_of_persist(IPersistFolder2 *iface)
{
    return CONTAINING_RECORD(iface, struct folder, IPersistFolder2_iface);
}

static HRESULT WINAPI folder_QueryInterface(IShellFolder *iface, REFIID iid, void **out)
{
    struct folder *folder = folder_of(iface);

    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IShellFolder)) *out = iface;
    else if (IsEqualIID(iid, &IID_IPersist) || IsEqualIID(iid, &IID_IPersistFolder) ||
             IsEqualIID(iid, &IID_IPersistFolder2)) *out = &folder->IPersistFolder2_iface;
    else if (IsEqualIID(iid, &IID_IExplorerPaneVisibility)) *out = &folder->IExplorerPaneVisibility_iface;
    else return E_NOINTERFACE;
    InterlockedIncrement(&folder->references);
    return S_OK;
}

static ULONG WINAPI folder_AddRef(IShellFolder *iface)
{
    return InterlockedIncrement(&folder_of(iface)->references);
}

static ULONG WINAPI folder_Release(IShellFolder *iface)
{
    struct folder *folder = folder_of(iface);
    ULONG left = InterlockedDecrement(&folder->references);

    if (left) return left;
    CoTaskMemFree(folder->where);
    free(folder);
    InterlockedDecrement(&objects);
    return 0;
}

static HRESULT WINAPI folder_ParseDisplayName(IShellFolder *iface, HWND owner, IBindCtx *context, WCHAR *name, ULONG *eaten,
                                              LPITEMIDLIST *item, ULONG *attributes)
{
    int i;

    (void)owner, (void)context;
    if (!item) return E_POINTER;
    *item = NULL;
    for (i = 0; name && i < (int)ARRAYSIZE(names); i++)
    {
        if (wcscmp(name, names[i]) || !has_item(folder_of(iface)->place, (LPCITEMIDLIST)&all_items[i])) continue;
        if (eaten) *eaten = wcslen(name);
        if (attributes) *attributes &= SFGAO_FOLDER;
        return (*item = ILClone((LPCITEMIDLIST)&all_items[i])) ? S_OK : E_OUTOFMEMORY;
    }
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

static HRESULT WINAPI folder_EnumObjects(IShellFolder *iface, HWND owner, SHCONTF flags, IEnumIDList **out)
{
    (void)iface, (void)owner, (void)flags;
    if (out) *out = NULL;
    return S_FALSE; /* documented: none; page 1 has the ways to them */
}

static HRESULT make_folder(enum place place, LPITEMIDLIST where, REFIID iid, void **out);

static HRESULT WINAPI folder_BindToObject(IShellFolder *iface, LPCITEMIDLIST item, IBindCtx *context, REFIID iid, void **out)
{
    struct folder *folder = folder_of(iface);
    LPITEMIDLIST first, where;
    IShellFolder *inner;
    HRESULT hr;

    if (!out) return E_POINTER;
    *out = NULL;
    if (!has_item(folder->place, item) || !folder->where) return E_INVALIDARG;
    if (!(first = ILCloneFirst(item))) return E_OUTOFMEMORY;
    where = ILCombine(folder->where, first);
    CoTaskMemFree(first);
    if (!where) return E_OUTOFMEMORY;
    item = ILGetNext(item);
    if (!item->mkid.cb) return make_folder(place_of(ILFindLastID(where)), where, iid, out);
    if (FAILED(hr = make_folder(place_of(ILFindLastID(where)), where, &IID_IShellFolder, (void **)&inner))) return hr;
    hr = IShellFolder_BindToObject(inner, item, context, iid, out);
    IShellFolder_Release(inner);
    return hr;
}

static HRESULT WINAPI folder_CompareIDs(IShellFolder *iface, LPARAM how, LPCITEMIDLIST a, LPCITEMIDLIST b)
{
    int order = 0;

    (void)iface, (void)how;
    for (; !order && (a->mkid.cb || b->mkid.cb); a = ILGetNext(a), b = ILGetNext(b))
    {
        order = (int)a->mkid.cb - (int)b->mkid.cb;
        if (!order) order = memcmp(a, b, a->mkid.cb);
    }
    return MAKE_HRESULT(SEVERITY_SUCCESS, 0, (USHORT)(order < 0 ? -1 : order > 0));
}

static HRESULT WINAPI folder_CreateViewObject(IShellFolder *iface, HWND owner, REFIID iid, void **out)
{
    struct folder *folder = folder_of(iface);

    (void)owner;
    if (!out) return E_POINTER;
    *out = NULL;
    return IsEqualIID(iid, &IID_IShellView) ? make_view(iface, folder->place, folder->where, iid, out) : E_NOINTERFACE;
}

static HRESULT WINAPI folder_GetAttributesOf(IShellFolder *iface, UINT count, LPCITEMIDLIST *items, SFGAOF *attributes)
{
    (void)iface, (void)count, (void)items;
    if (!attributes) return E_POINTER;
    *attributes &= SFGAO_FOLDER; /* all of them, and the folder itself */
    return S_OK;
}

static HRESULT WINAPI folder_GetUIObjectOf(IShellFolder *iface, HWND owner, UINT count, LPCITEMIDLIST *items, REFIID iid,
                                           UINT *reserved, void **out)
{
    (void)iface, (void)owner, (void)items, (void)reserved;
    if (!out) return E_POINTER;
    *out = NULL;
    return count == 1 && IsEqualIID(iid, &IID_IExtractIconW) ? make_picture(out) : E_NOINTERFACE;
}

static HRESULT WINAPI folder_GetDisplayNameOf(IShellFolder *iface, LPCITEMIDLIST item, SHGDNF flags, STRRET *name)
{
    struct folder *folder = folder_of(iface);
    WCHAR *parent = NULL, *copy;
    const WCHAR *text;
    size_t size;

    if (!name) return E_POINTER;
    if (!has_item(folder->place, item)) return E_INVALIDARG;
    if (flags & SHGDN_FORPARSING) text = names[place_of(item) - PLACE_IMPORTANT];
    else if (place_of(item) == PLACE_STEP) text = L"Linux Update"; /* the window's title for a moment */
    else text = page_japanese() ? L"利用できる更新" : L"Available updates";
    /* The whole name for parsing: the folder's own, and the item's. */
    if ((flags & SHGDN_FORPARSING) && !(flags & SHGDN_INFOLDER) &&
        FAILED(SHGetNameFromIDList(folder->where, SIGDN_DESKTOPABSOLUTEPARSING, &parent))) return E_FAIL;
    size = (parent ? wcslen(parent) + 1 : 0) + wcslen(text) + 1;
    if ((copy = CoTaskMemAlloc(size * sizeof(WCHAR))))
    {
        copy[0] = 0;
        if (parent) wcscat(wcscpy(copy, parent), L"\\");
        wcscat(copy, text);
    }
    CoTaskMemFree(parent);
    if (!copy) return E_OUTOFMEMORY;
    name->uType = STRRET_WSTR;
    name->pOleStr = copy;
    return S_OK;
}

static HRESULT WINAPI folder_SetNameOf(IShellFolder *iface, HWND owner, LPCITEMIDLIST item, LPCWSTR name, SHGDNF flags,
                                       LPITEMIDLIST *out)
{
    (void)iface, (void)owner, (void)item, (void)name, (void)flags;
    if (out) *out = NULL;
    return E_NOTIMPL;
}

static IShellFolderVtbl folder_vtbl = {
    folder_QueryInterface, folder_AddRef, folder_Release, folder_ParseDisplayName, folder_EnumObjects, folder_BindToObject,
    folder_BindToObject, folder_CompareIDs, folder_CreateViewObject, folder_GetAttributesOf, folder_GetUIObjectOf,
    folder_GetDisplayNameOf, folder_SetNameOf
};

static HRESULT WINAPI persist_QueryInterface(IPersistFolder2 *iface, REFIID iid, void **out)
{
    return folder_QueryInterface(&folder_of_persist(iface)->IShellFolder_iface, iid, out);
}

static ULONG WINAPI persist_AddRef(IPersistFolder2 *iface)
{
    return folder_AddRef(&folder_of_persist(iface)->IShellFolder_iface);
}

static ULONG WINAPI persist_Release(IPersistFolder2 *iface)
{
    return folder_Release(&folder_of_persist(iface)->IShellFolder_iface);
}

static HRESULT WINAPI persist_GetClassID(IPersistFolder2 *iface, CLSID *clsid)
{
    (void)iface;
    if (!clsid) return E_POINTER;
    *clsid = class_id;
    return S_OK;
}

static HRESULT WINAPI persist_Initialize(IPersistFolder2 *iface, LPCITEMIDLIST where)
{
    struct folder *folder = folder_of_persist(iface);

    CoTaskMemFree(folder->where);
    folder->where = where ? ILClone(where) : NULL;
    return where && !folder->where ? E_OUTOFMEMORY : S_OK;
}

static HRESULT WINAPI persist_GetCurFolder(IPersistFolder2 *iface, LPITEMIDLIST *where)
{
    struct folder *folder = folder_of_persist(iface);

    if (!where) return E_POINTER;
    *where = NULL;
    if (!folder->where) return S_FALSE;
    return (*where = ILClone(folder->where)) ? S_OK : E_OUTOFMEMORY;
}

static IPersistFolder2Vtbl persist_vtbl = {
    persist_QueryInterface, persist_AddRef, persist_Release, persist_GetClassID, persist_Initialize, persist_GetCurFolder
};

static struct folder *folder_of_panes(IExplorerPaneVisibility *iface)
{
    return CONTAINING_RECORD(iface, struct folder, IExplorerPaneVisibility_iface);
}

static HRESULT WINAPI panes_QueryInterface(IExplorerPaneVisibility *iface, REFIID iid, void **out)
{
    return folder_QueryInterface(&folder_of_panes(iface)->IShellFolder_iface, iid, out);
}

static ULONG WINAPI panes_AddRef(IExplorerPaneVisibility *iface)
{
    return folder_AddRef(&folder_of_panes(iface)->IShellFolder_iface);
}

static ULONG WINAPI panes_Release(IExplorerPaneVisibility *iface)
{
    return folder_Release(&folder_of_panes(iface)->IShellFolder_iface);
}

static HRESULT WINAPI panes_GetPaneState(IExplorerPaneVisibility *iface, REFEXPLORERPANE pane, EXPLORERPANESTATE *state)
{
    (void)iface;
    if (!state) return E_POINTER;
    *state = EPS_DONTCARE;
    if (IsEqualGUID(pane, &EP_Commands) || IsEqualGUID(pane, &EP_DetailsPane) || IsEqualGUID(pane, &EP_PreviewPane) ||
        IsEqualGUID(pane, &EP_NavPane)) *state = EPS_DEFAULT_OFF | EPS_FORCE; /* as in the Control Panel's own pages */
    return S_OK;
}

static IExplorerPaneVisibilityVtbl panes_vtbl = {
    panes_QueryInterface, panes_AddRef, panes_Release, panes_GetPaneState
};

/* A folder that owns WHERE, its own place in the shell. */
static HRESULT make_folder(enum place place, LPITEMIDLIST where, REFIID iid, void **out)
{
    struct folder *folder = calloc(1, sizeof(*folder));
    HRESULT hr;

    if (!folder)
    {
        CoTaskMemFree(where);
        return E_OUTOFMEMORY;
    }
    folder->place = place;
    folder->where = where;
    folder->IShellFolder_iface.lpVtbl = &folder_vtbl;
    folder->IPersistFolder2_iface.lpVtbl = &persist_vtbl;
    folder->IExplorerPaneVisibility_iface.lpVtbl = &panes_vtbl;
    folder->references = 1;
    InterlockedIncrement(&objects);
    hr = folder_QueryInterface(&folder->IShellFolder_iface, iid, out);
    folder_Release(&folder->IShellFolder_iface);
    return hr;
}

/* The class ------------------------------------------------------------------- */

static HRESULT WINAPI factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory) ? iface : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI factory_AddRef(IClassFactory *iface)
{
    (void)iface;
    return 2;
}

static ULONG WINAPI factory_Release(IClassFactory *iface)
{
    (void)iface;
    return 1;
}

static HRESULT WINAPI factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    (void)iface;
    if (!out) return E_POINTER;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    return make_folder(PLACE_MAIN, NULL, iid, out);
}

static HRESULT WINAPI factory_LockServer(IClassFactory *iface, BOOL lock)
{
    (void)iface;
    if (lock) InterlockedIncrement(&objects);
    else InterlockedDecrement(&objects);
    return S_OK;
}

static IClassFactoryVtbl factory_vtbl = {
    factory_QueryInterface, factory_AddRef, factory_Release, factory_CreateInstance, factory_LockServer
};
static IClassFactory factory = { &factory_vtbl };

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualCLSID(clsid, &class_id)) return CLASS_E_CLASSNOTAVAILABLE;
    return factory_QueryInterface(&factory, iid, out);
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return objects ? S_FALSE : S_OK;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        module = self;
        DisableThreadLibraryCalls(self);
    }
    (void)reserved;
    return TRUE;
}
