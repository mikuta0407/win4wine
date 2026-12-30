/* file-dialogs: opens one of the common dialogs and prints what it returns.
 *   file-dialogs-test MODE [...]
 * MODE: open ro save multi hook tmpl old color font print find new newsave folder. Windows' own
 * comdlg32.dll shows them with the shells of Windows Vista to 10. */
#define COBJMACROS
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#include <stdio.h>
static LONG CALLBACK veh(EXCEPTION_POINTERS *e)
{
#ifdef _WIN64
    static int once;
    if (e->ExceptionRecord->ExceptionCode != 0xc0000005 || once++ > 2) return 0;
    CONTEXT c = *e->ContextRecord;
    printf("AV rcx %llx rdx %llx r8 %llx r9 %llx\n", c.Rcx, c.Rdx, c.R8, c.R9);
    for (int i = 0; i < 40 && c.Rip; i++) {
        HMODULE m = 0;
        char n[260] = "?";
        GetModuleHandleExA(6, (char *)c.Rip, &m);
        GetModuleFileNameA(m, n, 260);
        char *b = strrchr(n, '\\');
        printf("%s+%llx\n", b ? b + 1 : n, c.Rip - (ULONG64)m);
        DWORD64 ib;
        RUNTIME_FUNCTION *f = RtlLookupFunctionEntry(c.Rip, &ib, 0);
        if (f) {
            void *h;
            DWORD64 fr;
            RtlVirtualUnwind(0, ib, c.Rip, f, &c, &h, &fr, 0);
        } else {
            c.Rip = *(DWORD64 *)c.Rsp;
            c.Rsp += 8;
        }
    }
#else
    if (e->ExceptionRecord->ExceptionCode == 0xc0000005) {
        HMODULE m = 0;
        char n[260] = "?";
        GetModuleHandleExA(6, (char *)e->ContextRecord->Eip, &m);
        GetModuleFileNameA(m, n, 260);
        printf("AV %s+%lx\n", n, (DWORD)(e->ContextRecord->Eip - (DWORD)m));
    }
#endif
    fflush(stdout);
    return 0;
}
static UINT_PTR CALLBACK hook(HWND h, UINT m, WPARAM w, LPARAM l)
{
    char c[64];
    (void)w;
    if (m == WM_INITDIALOG || m == WM_DESTROY) {
        GetClassNameA(GetParent(h), c, 64);
        printf("hook %x parent %s\n", m, c);
    }
    if (m == WM_NOTIFY) {
        NMHDR *n = (void *)l;
        printf("notify %d", (int)n->code);
        if (n->code == CDN_SELCHANGE || n->code == CDN_FOLDERCHANGE || n->code == CDN_FILEOK) {
            WCHAR b[260] = L"";
            SendMessageW(GetParent(h), CDM_GETFILEPATH, 260, (LPARAM)b);
            printf(" %ls", b);
        }
        printf("\n");
    }
    return 0;
}
static WORD __attribute__((aligned(8))) t[64];
int main(int c, char **v)
{
    const char *m = c > 1 ? v[1] : "open";
    setvbuf(stdout, 0, _IONBF, 0);
    AddVectoredExceptionHandler(1, (void *)veh);
    static WCHAR f[4096];
    WCHAR ti[40];
    OPENFILENAMEW o = {.lStructSize = sizeof(o)};
    BOOL r = 0;
    wsprintfW(ti, L"%hs%d", m, (int)sizeof(void *) * 8);
    o.lpstrFile = f;
    o.nMaxFile = 4096;
    o.lpstrTitle = ti;
    o.lpstrInitialDir = L"C:\\";
    o.lpstrFilter = L"Text files (*.txt)\0*.txt\0All files (*.*)\0*.*\0";
    o.nFilterIndex = 2;
    o.lpstrDefExt = L"txt";
    o.Flags = OFN_EXPLORER | OFN_HIDEREADONLY;
    o.hInstance = GetModuleHandleW(0);
    if (!strcmp(m, "open"))
        r = GetOpenFileNameW(&o);
    else if (!strcmp(m, "ro")) {
        o.Flags = OFN_EXPLORER;
        r = GetOpenFileNameW(&o);
    } else if (!strcmp(m, "save")) {
        wcscpy(f, L"new name");
        o.Flags |= OFN_OVERWRITEPROMPT;
        o.nFilterIndex = 1;
        r = GetSaveFileNameW(&o);
    } else if (!strcmp(m, "multi")) {
        o.Flags |= OFN_ALLOWMULTISELECT;
        r = GetOpenFileNameW(&o);
    } else if (!strcmp(m, "hook")) {
        o.Flags |= OFN_ENABLEHOOK | OFN_ENABLESIZING;
        o.lpfnHook = hook;
        r = GetOpenFileNameW(&o);
    } else if (!strcmp(m, "tmpl")) {
        DLGTEMPLATE *d = (void *)t;
        d->style = WS_CHILD | WS_CLIPSIBLINGS | DS_CONTROL | DS_3DLOOK | WS_VISIBLE;
        d->cx = 200;
        d->cy = 30;
        d->cdit = 1;
        WORD *p = (WORD *)(d + 1);
        p += 3;
        DLGITEMTEMPLATE *i = (void *)(((UINT_PTR)p + 3) & ~3);
        i->style = WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX;
        i->x = 10;
        i->y = 8;
        i->cx = 120;
        i->cy = 12;
        i->id = 100;
        p = (WORD *)(i + 1);
        *p++ = 0xffff;
        *p++ = 0x80;
        wcscpy((WCHAR *)p, L"Extra option");
        o.hInstance = (void *)t;
        o.Flags |= OFN_ENABLETEMPLATEHANDLE | OFN_ENABLEHOOK;
        o.lpfnHook = hook;
        r = GetOpenFileNameW(&o);
    } else if (!strcmp(m, "old")) {
        o.Flags = OFN_HIDEREADONLY | OFN_LONGNAMES;
        o.Flags |= OFN_ENABLEHOOK;
        o.lpfnHook = hook;
        r = GetOpenFileNameW(&o);
    } else if (!strcmp(m, "color")) {
        static COLORREF u[16];
        CHOOSECOLORW q = {.lStructSize = sizeof(q)};
        q.lpCustColors = u;
        q.Flags = CC_RGBINIT | CC_FULLOPEN;
        q.rgbResult = RGB(40, 120, 200);
        r = ChooseColorW(&q);
        printf("%lx\n", q.rgbResult);
    } else if (!strcmp(m, "font")) {
        LOGFONTW l = {.lfHeight = -13};
        wcscpy(l.lfFaceName, L"Tahoma");
        CHOOSEFONTW q = {.lStructSize = sizeof(q)};
        q.lpLogFont = &l;
        q.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS;
        r = ChooseFontW(&q);
        printf("%ls %ld\n", l.lfFaceName, l.lfHeight);
    } else if (!strcmp(m, "print")) {
        PRINTDLGW q = {.lStructSize = sizeof(q)};
        q.Flags = PD_ALLPAGES;
        r = PrintDlgW(&q);
    } else if (!strcmp(m, "page")) {
        PAGESETUPDLGW q = {.lStructSize = sizeof(q)};
        r = PageSetupDlgW(&q);
    } else if (!strcmp(m, "find")) {
        static WCHAR s[80], y[80];
        FINDREPLACEW q = {.lStructSize = sizeof(q)};
        WNDCLASSW k = {0};
        k.lpfnWndProc = DefWindowProcW;
        k.lpszClassName = L"fdp";
        RegisterClassW(&k);
        q.hwndOwner =
            CreateWindowW(L"fdp", L"find", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 500, 300, 0, 0, 0, 0);
        q.lpstrFindWhat = s;
        q.lpstrReplaceWith = y;
        q.wFindWhatLen = q.wReplaceWithLen = 80;
        q.Flags = FR_DOWN;
        HWND h = c > 2 ? ReplaceTextW(&q) : FindTextW(&q);
        r = !!h;
        MSG g;
        while (IsWindow(h) && GetMessageW(&g, 0, 0, 0))
            if (!IsDialogMessageW(h, &g)) {
                TranslateMessage(&g);
                DispatchMessageW(&g);
            }
    } else {
        CoInitialize(0);
        IFileDialog *d = 0;
        HRESULT h = CoCreateInstance(!strcmp(m, "newsave") ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, 0,
                                     CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d);
        printf("create %lx\n", h);
        if (d) {
            IFileDialog_SetTitle(d, ti);
            if (!strcmp(m, "folder")) IFileDialog_SetOptions(d, FOS_PICKFOLDERS);
            h = IFileDialog_Show(d, 0);
            printf("show %lx\n", h);
            IShellItem *s;
            if (!h && !IFileDialog_GetResult(d, &s)) {
                WCHAR *n;
                IShellItem_GetDisplayName(s, SIGDN_FILESYSPATH, &n);
                printf("%ls\n", n);
            }
            IFileDialog_Release(d);
        }
        return 0;
    }
    printf("result %d error %lx flags %lx filter %ld file %ls", r, CommDlgExtendedError(), o.Flags, o.nFilterIndex,
           f);
    for (WCHAR *p = f + wcslen(f) + 1; *p && !strcmp(m, "multi"); p += wcslen(p) + 1) printf(" | %ls", p);
    printf("\n");
    return 0;
}
