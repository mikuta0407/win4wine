/* A property sheet page with PSP_USEFUSIONCONTEXT is created in its
 * activation context (Wine patch comctl32-propsheet-fusion-context).
 *
 * XP's Add Network Place Wizard (netplwiz.dll) gives each page its
 * manifest's context, which names Common Controls 6, and selects its
 * Completing page, which holds a SysLink, from its own code with
 * PSM_SETCURSEL, outside that context. Common Controls 6's classes are
 * only found while such a context is active, so Wine, which ignored the
 * page's hActCtx, could not create the page, removed it and ended the
 * wizard.
 *
 * The probe makes a context for Common Controls 6 from a manifest file,
 * loads comctl32 6 in it, and shows a modeless wizard of two pages; the
 * second holds a SysLink and has PSP_USEFUSIONCONTEXT with that context.
 * With no context active, PSM_SETCURSEL selects the second page: it must
 * be created and hold the SysLink. The probe itself has no manifest.
 * Runs on XP too. Exit code 0 when the case passes.
 *
 *   propsheet-actctx-test.exe
 */
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include <stdio.h>
#include <string.h>

#define ID_LINK 100

static const char manifest[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
    "<assemblyIdentity version=\"1.0.0.0\" processorArchitecture=\"*\" name=\"Probe.ActCtx\" type=\"win32\"/>\n"
    "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" "
    "version=\"6.0.0.0\" processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
    "</dependentAssembly></dependency>\n"
    "</assembly>\n";

static WORD *put_string(WORD *p, const WCHAR *s)
{
    lstrcpyW((WCHAR *)p, s);
    return p + lstrlenW(s) + 1;
}

static WORD *align_dword(WORD *p)
{
    return (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);
}

/* A page template; with_link adds a SysLink with ID_LINK. */
static DLGTEMPLATE *page_template(DWORD *buffer, size_t size, BOOL with_link)
{
    DLGTEMPLATE *t = (DLGTEMPLATE *)buffer;
    DLGITEMTEMPLATE *item;
    WORD *p;

    memset(buffer, 0, size);
    t->style = WS_CHILD | DS_CONTROL;
    t->cx = 200;
    t->cy = 100;
    t->cdit = with_link ? 1 : 0;
    p = (WORD *)(t + 1);
    *p++ = 0;   /* no menu */
    *p++ = 0;   /* the dialog class */
    *p++ = 0;   /* no caption */
    if (with_link)
    {
        p = align_dword(p);
        item = (DLGITEMTEMPLATE *)p;
        item->style = WS_CHILD | WS_VISIBLE;
        item->x = 10;
        item->y = 10;
        item->cx = 150;
        item->cy = 10;
        item->id = ID_LINK;
        p = (WORD *)(item + 1);
        p = put_string(p, L"SysLink");
        p = put_string(p, L"<a>link</a>");
        *p++ = 0; /* no creation data */
    }
    return t;
}

static INT_PTR CALLBACK page_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    (void)hwnd; (void)wparam; (void)lparam;
    return msg == WM_INITDIALOG;
}

int wmain(void)
{
    static DWORD first[64], second[128];
    typedef HPROPSHEETPAGE (WINAPI *create_page_fn)(const PROPSHEETPAGEW *);
    typedef INT_PTR (WINAPI *sheet_fn)(const PROPSHEETHEADERW *);
    typedef BOOL (WINAPI *init_fn)(const INITCOMMONCONTROLSEX *);
    WCHAR dir[MAX_PATH], path[MAX_PATH], cls[64] = L"";
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_LINK_CLASS };
    create_page_fn create_page;
    PROPSHEETPAGEW psp;
    PROPSHEETHEADERW psh;
    HPROPSHEETPAGE pages[2];
    ACTCTXW actctx;
    ULONG_PTR cookie;
    HMODULE comctl;
    HANDLE ctx, file;
    HWND sheet, page = NULL, link = NULL;
    DWORD written;
    sheet_fn sheet_w;
    init_fn init;
    int failed = 0;

    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"act", 0, path);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);

    memset(&actctx, 0, sizeof(actctx));
    actctx.cbSize = sizeof(actctx);
    actctx.lpSource = path;
    ctx = CreateActCtxW(&actctx);
    if (ctx == INVALID_HANDLE_VALUE)
    {
        printf("FAIL CreateActCtx error %lu\n", GetLastError());
        return 1;
    }
    ActivateActCtx(ctx, &cookie);
    comctl = LoadLibraryW(L"comctl32.dll");
    init = (init_fn)(void *)GetProcAddress(comctl, "InitCommonControlsEx");
    create_page = (create_page_fn)(void *)GetProcAddress(comctl, "CreatePropertySheetPageW");
    sheet_w = (sheet_fn)(void *)GetProcAddress(comctl, "PropertySheetW");
    if (!init || !create_page || !sheet_w || !init(&icc))
    {
        printf("FAIL comctl32 6 not loaded in the context\n");
        return 1;
    }
    DeactivateActCtx(0, cookie);

    memset(&psp, 0, sizeof(psp));
    psp.dwSize = sizeof(psp);
    psp.dwFlags = PSP_DLGINDIRECT;
    psp.pResource = page_template(first, sizeof(first), FALSE);
    psp.pfnDlgProc = page_proc;
    pages[0] = create_page(&psp);
    psp.dwFlags = PSP_DLGINDIRECT | PSP_USEFUSIONCONTEXT;
    psp.hActCtx = ctx;
    psp.pResource = page_template(second, sizeof(second), TRUE);
    pages[1] = create_page(&psp);

    memset(&psh, 0, sizeof(psh));
    psh.dwSize = sizeof(psh);
    psh.dwFlags = PSH_WIZARD | PSH_MODELESS;
    psh.pszCaption = L"Probe";
    psh.nPages = 2;
    psh.phpage = pages;
    sheet = (HWND)sheet_w(&psh);
    if (!sheet)
    {
        printf("FAIL PropertySheet\n");
        return 1;
    }

    /* No context is active here, as in netplwiz's Next handler. */
    SendMessageW(sheet, PSM_SETCURSEL, (WPARAM)-1, (LPARAM)pages[1]);
    if (IsWindow(sheet))
        page = (HWND)SendMessageW(sheet, PSM_GETCURRENTPAGEHWND, 0, 0);
    if (page)
        link = GetDlgItem(page, ID_LINK);
    if (link)
        GetClassNameW(link, cls, 64);
    if (!IsWindow(sheet))
    {
        printf("FAIL the sheet ended when the page with PSP_USEFUSIONCONTEXT was selected\n");
        failed++;
    }
    else if (!link)
    {
        printf("FAIL the page has no SysLink (page %p)\n", (void *)page);
        failed++;
    }
    else
        printf("PASS the page with PSP_USEFUSIONCONTEXT was created with its SysLink (%ls)\n", cls);

    if (IsWindow(sheet))
        DestroyWindow(sheet);
    ReleaseActCtx(ctx);
    DeleteFileW(path);
    return failed;
}
