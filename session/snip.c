/* Handle the clipboard shortcuts when Wine has the keyboard. */
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>

enum { CAPTURE = 1, HISTORY };

static void launch(WCHAR *command)
{
    STARTUPINFOW si = { .cb = sizeof(si) };
    PROCESS_INFORMATION pi;

    if (CreateProcessW(L"Z:\\usr\\bin\\env", command, NULL, NULL, FALSE,
                       CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
    {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, WCHAR *command, int show)
{
    int argc;
    WCHAR **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    WCHAR capture[32768];
    WCHAR history[] = L"/usr/bin/env xfce4-popup-clipman";
    MSG message;
    int length = -1;

    (void)instance;
    (void)previous;
    (void)command;
    (void)show;
    if (argv && argc == 2)
        length = swprintf(capture, ARRAYSIZE(capture), L"/usr/bin/env \"%ls\"", argv[1]);
    LocalFree(argv);
    if (length < 0 || !RegisterHotKey(NULL, CAPTURE, MOD_WIN | MOD_SHIFT | MOD_NOREPEAT, 'S'))
        return 1;
    RegisterHotKey(NULL, HISTORY, MOD_WIN | MOD_NOREPEAT, 'V');
    while (GetMessageW(&message, NULL, 0, 0) > 0)
    {
        if (message.message != WM_HOTKEY) continue;
        if (message.wParam == CAPTURE) launch(capture);
        if (message.wParam == HISTORY) launch(history);
    }
    return 0;
}
