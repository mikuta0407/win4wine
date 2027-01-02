/*
 * A class derived from Button or Edit (GetClassInfo, RegisterClass with
 * another name, and CallWindowProc) has working windows. In the Windows 7 shell
 * a program with Windows 7's Common Controls 6 crashed (its Task Manager's
 * frames) or got no window (Windows Media Player's box for editing a song).
 *
 * It runs itself from Windows' own directory, where Windows 7's programs are.
 */
#include <windows.h>
#include <stdio.h>

static WNDPROC button;
static unsigned failures;

static void check(BOOL ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

static LRESULT CALLBACK derived(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    return CallWindowProcW(button, window, message, wparam, lparam);
}

static LRESULT CALLBACK derivedA(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    return CallWindowProcA(button, window, message, wparam, lparam);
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

static void test(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WCHAR text[32] = L"";
    WNDCLASSA classA;
    WNDCLASSW class;
    HWND parent, window;

    use_common_controls();
    parent = CreateWindowW(L"Static", L"", WS_POPUP, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    check(GetClassInfoW(instance, L"Button", &class) && !wcscmp(class.lpszClassName, L"Button"), "GetClassInfoW");
    button = class.lpfnWndProc;
    class.lpfnWndProc = derived;
    class.hInstance = instance;
    class.lpszClassName = L"Win4WineFrame";
    check(RegisterClassW(&class) != 0, "registered a derived class");
    window = CreateWindowW(L"Win4WineFrame", L"Frame", WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0, 0, 99, 99, parent, NULL, instance, NULL);
    check(window != NULL, "it has a window");
    GetWindowTextW(window, text, 32);
    check(!wcscmp(text, L"Frame"), "with its text");
    check(SendMessageW(window, WM_GETDLGCODE, 0, 0) & DLGC_STATIC, "that is a button's frame");
    window = CreateWindowW(L"Win4WineFrame", L"Check", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 99, 20, parent, NULL, instance, NULL);
    SendMessageW(window, BM_CLICK, 0, 0);
    check(SendMessageW(window, BM_GETCHECK, 0, 0) == BST_CHECKED, "or a check box");

    check(GetClassInfoA(instance, "BUTTON", &classA) && !strcmp(classA.lpszClassName, "BUTTON"), "GetClassInfoA");
    button = classA.lpfnWndProc;
    classA.lpfnWndProc = derivedA;
    classA.hInstance = instance;
    classA.lpszClassName = "Win4WineFrameA";
    check(RegisterClassA(&classA) != 0, "registered a derived ANSI class");
    window = CreateWindowA("Win4WineFrameA", "Frame", WS_CHILD | WS_VISIBLE, 0, 0, 99, 99, parent, NULL, instance, NULL);
    check(window != NULL, "it has a window too");

    check(GetClassInfoW(instance, L"EDIT", &class) && !wcscmp(class.lpszClassName, L"EDIT"), "GetClassInfoW of Edit");
    button = class.lpfnWndProc;
    class.lpfnWndProc = derived;
    class.hInstance = instance;
    class.lpszClassName = L"DerivedEdit";
    check(RegisterClassW(&class) != 0, "registered a class derived from Edit");
    window = CreateWindowW(L"DerivedEdit", L"", WS_CHILD | WS_VISIBLE | WS_BORDER, 0, 0, 99, 20, parent, NULL, instance, NULL);
    check(window != NULL, "it has a window");
    SetWindowTextW(window, L"a song");
    SendMessageW(window, EM_SETSEL, 2, 6);
    SendMessageW(window, EM_REPLACESEL, FALSE, (LPARAM)L"title");
    GetWindowTextW(window, text, 32);
    check(!wcscmp(text, L"a title"), "whose text can be edited");

    check(GetClassInfoA(instance, "Edit", &classA) && !strcmp(classA.lpszClassName, "Edit"), "GetClassInfoA of Edit");
    button = classA.lpfnWndProc;
    classA.lpfnWndProc = derivedA;
    classA.hInstance = instance;
    classA.lpszClassName = "DerivedEditA";
    check(RegisterClassA(&classA) != 0, "registered an ANSI class derived from Edit");
    window = CreateWindowA("DerivedEditA", "song", WS_CHILD | WS_VISIBLE, 0, 0, 99, 20, parent, NULL, instance, NULL);
    check(window != NULL && GetWindowTextLengthW(window) == 4, "it has a window with its text");
    DestroyWindow(parent);
}

int main(int argc, char **argv)
{
    WCHAR self[MAX_PATH], copy[MAX_PATH], command[MAX_PATH + 16];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION information;
    DWORD code = 1;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2 || strcmp(argv[1], "run"))
    {
        GetModuleFileNameW(NULL, self, MAX_PATH);
        GetSystemDirectoryW(copy, MAX_PATH);
        lstrcatW(copy, L"\\w4w-button-base.exe");
        check(CopyFileW(self, copy, FALSE), "copied to the system directory");
        swprintf(command, ARRAYSIZE(command), L"\"%ls\" run", copy);
        if (CreateProcessW(copy, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &information))
        {
            WaitForSingleObject(information.hProcess, 30000);
            GetExitCodeProcess(information.hProcess, &code);
            CloseHandle(information.hProcess);
            CloseHandle(information.hThread);
        }
        Sleep(200);
        DeleteFileW(copy);
        check(!code, "derived classes work there");
    }
    else test();
    printf("%u failures\n", failures);
    return failures != 0;
}
