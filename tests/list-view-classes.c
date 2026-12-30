/*
 * A program with a list view of Common Controls 6 can open a file dialog,
 * whose list is made by the shell, and the other way round. In the Windows 7
 * shell the two list views come from different comctl32.dlls: the class of
 * whichever was registered second was missing, and the dialog was empty.
 *
 * Without arguments it runs itself once for each order.
 */
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <stdio.h>

static unsigned failures;
static int shown = -1;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

static void use_common_controls(void)
{
    static const char manifest[] =
        "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\"><dependency><dependentAssembly>"
        "<assemblyIdentity type=\"win32\" name=\"Microsoft.Windows.Common-Controls\" version=\"6.0.0.0\" "
        "processorArchitecture=\"*\" publicKeyToken=\"6595b64144ccf1df\" language=\"*\"/>"
        "</dependentAssembly></dependency></assembly>";
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    ACTCTXW context = {.cbSize = sizeof(context)};
    ULONG_PTR cookie;
    DWORD written;
    HANDLE file, handle;

    GetTempPathW(MAX_PATH, directory);
    GetTempFileNameW(directory, L"w4w", 0, path);
    file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(file, manifest, sizeof(manifest) - 1, &written, NULL);
    CloseHandle(file);
    context.lpSource = path;
    handle = CreateActCtxW(&context);
    check(handle != INVALID_HANDLE_VALUE && ActivateActCtx(handle, &cookie), "the program uses Common Controls 6");
    DeleteFileW(path);
    LoadLibraryW(L"comctl32.dll");
}

static void own_list(void)
{
    LVITEMW item = {.mask = LVIF_TEXT, .pszText = (WCHAR *)L"One"};
    WCHAR text[16] = L"";
    HWND list = CreateWindowW(L"SysListView32", L"", WS_POPUP | LVS_LIST, 0, 0, 200, 200, NULL, NULL, NULL, NULL);

    check(list != NULL, "the program has a list view");
    check(SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item) == 0, "that takes an item");
    item.pszText = text;
    item.cchTextMax = ARRAYSIZE(text);
    SendMessageW(list, LVM_GETITEMTEXTW, 0, (LPARAM)&item);
    check(!wcscmp(text, L"One"), "and gives it back");
    DestroyWindow(list);
}

static BOOL CALLBACK find_list(HWND window, LPARAM found)
{
    WCHAR name[32], parent[32];

    GetClassNameW(window, name, ARRAYSIZE(name));
    GetClassNameW(GetParent(window), parent, ARRAYSIZE(parent));
    if (wcscmp(name, L"SysListView32") || wcscmp(parent, L"SHELLDLL_DefView")) return TRUE;
    *(HWND *)found = window;
    return FALSE;
}

/* The shell may fill the list in the background: look for up to 10 s. */
static void CALLBACK look(HWND window, UINT message, UINT_PTR id, DWORD time)
{
    static int tries;
    HWND list = NULL;

    (void)message;
    (void)time;
    EnumChildWindows(GetParent(window), find_list, (LPARAM)&list);
    if (list) shown = SendMessageW(list, LVM_GETITEMCOUNT, 0, 0);
    if (shown <= 0 && ++tries < 50) return;
    KillTimer(window, id);
    PostMessageW(GetParent(window), WM_COMMAND, IDCANCEL, 0);
}

static UINT_PTR CALLBACK hook(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    (void)lparam;
    if (message == WM_INITDIALOG) SetTimer(window, 1, 200, look);
    return 0;
}

static void file_dialog(void)
{
    WCHAR name[MAX_PATH] = L"";
    OPENFILENAMEW open = {.lStructSize = sizeof(open), .lpstrFile = name, .nMaxFile = MAX_PATH,
                          .lpstrInitialDir = L"C:\\", .lpfnHook = hook,
                          .Flags = OFN_EXPLORER | OFN_ENABLEHOOK | OFN_NOCHANGEDIR};

    GetOpenFileNameW(&open);
    check(shown >= 0, "the file dialog has a list");
    check(shown > 0, "with the folders of C:");
}

static void run(const WCHAR *self, const WCHAR *order, const char *what)
{
    WCHAR command[MAX_PATH + 16];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION information;
    DWORD code = 1;

    swprintf(command, ARRAYSIZE(command), L"\"%ls\" %ls", self, order);
    if (CreateProcessW(self, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &information))
    {
        if (WaitForSingleObject(information.hProcess, 30000)) TerminateProcess(information.hProcess, 1);
        GetExitCodeProcess(information.hProcess, &code);
        CloseHandle(information.hProcess);
        CloseHandle(information.hThread);
    }
    check(!code, what);
}

int main(int argc, char **argv)
{
    WCHAR self[MAX_PATH];

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1)
    {
        use_common_controls();
        if (!strcmp(argv[1], "list")) own_list();
        file_dialog();
        own_list();
    }
    else
    {
        GetModuleFileNameW(NULL, self, MAX_PATH);
        run(self, L"list", "the program's list view first");
        run(self, L"dialog", "the file dialog first");
    }
    printf("%u failures\n", failures);
    return failures != 0;
}
