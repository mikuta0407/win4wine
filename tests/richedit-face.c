/* What EM_GETCHARFORMAT returns for an empty RichEdit (msftedit's RICHEDIT50W, as
 * XP's WordPad uses), whose format bar shows the face name and script from it.
 *
 * Prints, for CHARFORMATW and CHARFORMAT2W, with SCF_DEFAULT and SCF_SELECTION,
 * before and after an EM_SETCHARFORMAT of Arial 10 (Western) as WordPad sets it:
 * the returned mask, face name and charset; PASS when an empty face name
 * (CFM_FACE with "") gives the text a face, as XP's RichEdit does (Arial). Also the stock fonts' LOGFONT face
 * names and charsets (WordPad takes its default from DEFAULT_GUI_FONT's). Runs
 * on XP too.
 *
 *   richedit-face-test.exe             msftedit.dll's RICHEDIT50W
 *   richedit-face-test.exe riched20    riched20.dll's RichEdit20W
 *
 * To see XP's own answers without an XP, put XP's msftedit.dll or riched20.dll
 * (I386/MSFTEDIT.DL_ or RICHED20.DL_ on the XP CD, cabextract) beside the probe and run it with
 * WINEDLLOVERRIDES=msftedit=n (or riched20=n): only their public messages are used.
 */
#include <windows.h>
#include <richedit.h>
#include <stdio.h>

static int failures;

/* Prints the format and returns its face name's first character. */
static WCHAR show(HWND edit, const char *when, UINT size, WPARAM which)
{
    CHARFORMAT2W format;
    LRESULT mask;

    memset(&format, 0xcc, sizeof(format));
    format.cbSize = size;
    mask = SendMessageW(edit, EM_GETCHARFORMAT, which, (LPARAM)&format);
    printf("%-6s %-11s %-13s mask=%08lx dwMask=%08lx face=\"%ls\" charset=%u height=%ld\n", when,
           size == sizeof(CHARFORMATW) ? "CHARFORMATW" : "CHARFORMAT2W",
           which == SCF_DEFAULT ? "SCF_DEFAULT" : "SCF_SELECTION", (unsigned long)mask,
           (unsigned long)format.dwMask, (format.dwMask & CFM_FACE) ? format.szFaceName : L"(no CFM_FACE)",
           format.bCharSet, format.yHeight);
    return (format.dwMask & CFM_FACE) ? format.szFaceName[0] : 0;
}

static void show_all(HWND edit, const char *when)
{
    show(edit, when, sizeof(CHARFORMATW), SCF_DEFAULT);
    show(edit, when, sizeof(CHARFORMATW), SCF_SELECTION);
    show(edit, when, sizeof(CHARFORMAT2W), SCF_DEFAULT);
    show(edit, when, sizeof(CHARFORMAT2W), SCF_SELECTION);
}

static const WCHAR *edit_class = L"RICHEDIT50W";

int wmain(int argc, WCHAR **argv)
{
    static const struct { int id; const char *name; } stock[] = {
        {OEM_FIXED_FONT, "OEM_FIXED_FONT"}, {ANSI_FIXED_FONT, "ANSI_FIXED_FONT"},
        {ANSI_VAR_FONT, "ANSI_VAR_FONT"}, {SYSTEM_FONT, "SYSTEM_FONT"},
        {DEVICE_DEFAULT_FONT, "DEVICE_DEFAULT_FONT"}, {SYSTEM_FIXED_FONT, "SYSTEM_FIXED_FONT"},
        {DEFAULT_GUI_FONT, "DEFAULT_GUI_FONT"},
    };
    CHARFORMATW format = {0};
    HWND edit;

    for (int i = 0; i < (int)ARRAYSIZE(stock); i++)
    {
        LOGFONTW font = {0};
        int size = GetObjectW(GetStockObject(stock[i].id), sizeof(font), &font);
        printf("%-20s size=%d face=\"%ls\" charset=%u height=%ld\n", stock[i].name, size, font.lfFaceName,
               font.lfCharSet, font.lfHeight);
    }

    if (argc > 1 && !lstrcmpiW(argv[1], L"riched20")) edit_class = L"RichEdit20W";
    if (!LoadLibraryW(edit_class[4] == 'E' ? L"msftedit.dll" : L"riched20.dll"))
    {
        printf("FAIL %ls does not load\n", edit_class);
        return 1;
    }
    edit = CreateWindowExW(0, edit_class, L"", WS_POPUP | ES_MULTILINE, 0, 0, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    if (!edit)
    {
        printf("FAIL no %ls window\n", edit_class);
        return 1;
    }
    show_all(edit, "new");
    format.cbSize = sizeof(format);
    format.dwMask = CFM_FACE | CFM_CHARSET | CFM_SIZE;
    format.yHeight = 200;
    format.bCharSet = ANSI_CHARSET;
    format.bPitchAndFamily = VARIABLE_PITCH | FF_SWISS;
    lstrcpyW(format.szFaceName, L"Arial");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&format);
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&format);
    show_all(edit, "Arial");
    DestroyWindow(edit);

    /* What XP's WordPad sends to a new control: CHARFORMATW with CFM_FACE (and
     * the effects, size, offset and charset: 0xf000001f), 10 points, charset 0,
     * and an empty face name. Then the same with other charsets, and after a
     * named face. */
    for (int i = 0; i < 6; i++)
    {
        static const BYTE charsets[] = {ANSI_CHARSET, RUSSIAN_CHARSET, GREEK_CHARSET, SHIFTJIS_CHARSET,
                                        SYMBOL_CHARSET, ANSI_CHARSET};
        char when[16];

        edit = CreateWindowExW(0, edit_class, L"", WS_POPUP | ES_MULTILINE, 0, 0, 300, 200, NULL, NULL,
                               GetModuleHandleW(NULL), NULL);
        memset(&format, 0, sizeof(format));
        format.cbSize = sizeof(format);
        if (i == 5)
        {
            format.dwMask = CFM_FACE;
            lstrcpyW(format.szFaceName, L"Times New Roman");
            SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&format);
            SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&format);
            format.szFaceName[0] = 0;
        }
        format.dwMask = 0xf000001f;
        format.yHeight = 200;
        format.bCharSet = charsets[i];
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&format);
        SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&format);
        sprintf(when, i == 5 ? "TNR+%u" : "e%u", charsets[i]);
        if (!show(edit, when, sizeof(CHARFORMAT2W), SCF_DEFAULT) ||
            !show(edit, when, sizeof(CHARFORMAT2W), SCF_SELECTION))
            failures++;
        DestroyWindow(edit);
    }
    /* XP's msftedit and riched20 answer "Arial" in each of these cases. */
    printf("%s an empty face name gives the text a face\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
