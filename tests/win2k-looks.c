/* How the classic look is drawn: every scene goes to DIR\NAME.bmp and the
 * sizes to DIR\looks.txt. Run it on Windows (2000, XP, or 7 in the classic
 * theme) and in the session, and compare the two directories with
 * win2k_looks.py.
 *
 * Usage: win2k-looks-test [DIR]. It changes the colours and the menu font of
 * the desktop and puts them back; leave the mouse and the keyboard alone. */
#define _WIN32_WINNT 0x0500
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>

static HINSTANCE inst;
static HWND client;
static const char *dir = ".";
static const char *menu_shot;
static char name_buffer[64];

static const char *scene(const char *tag, const char *what)
{
    sprintf(name_buffer, "%s-%s", tag, what);
    return name_buffer;
}

static void save(const char *name, HDC from, int x, int y, int w, int h)
{
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER), .biWidth = w, .biHeight = h,
                                    .biPlanes = 1, .biBitCount = 24}};
    BITMAPFILEHEADER header = {.bfType = 0x4d42};
    int size = ((w * 3 + 3) & ~3) * h;
    char path[MAX_PATH];
    void *bits;
    FILE *file;
    HDC dc = CreateCompatibleDC(from);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);

    BitBlt(dc, 0, 0, w, h, from, x, y, SRCCOPY);
    GdiFlush();
    header.bfOffBits = sizeof(header) + sizeof(info.bmiHeader);
    header.bfSize = header.bfOffBits + size;
    sprintf(path, "%s\\%s.bmp", dir, name);
    if ((file = fopen(path, "wb")))
    {
        fwrite(&header, sizeof(header), 1, file);
        fwrite(&info.bmiHeader, sizeof(info.bmiHeader), 1, file);
        fwrite(bits, size, 1, file);
        fclose(file);
    }
    else printf("cannot write %s\n", path);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

static void save_screen(const char *name, const RECT *rect)
{
    HDC dc = GetDC(NULL);
    save(name, dc, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top);
    ReleaseDC(NULL, dc);
}

static void pump(DWORD ms)
{
    DWORD start = GetTickCount();
    MSG msg;

    while (GetTickCount() - start < ms)
    {
        while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
        Sleep(5);
    }
}

/* Timer 1 saves the menu and selects its first item, timer 2 saves that. */
static void CALLBACK menu_timer(HWND hwnd, UINT msg, UINT_PTR id, DWORD time)
{
    HWND menu = FindWindowA("#32768", NULL);
    char name[80];
    RECT rect;

    (void)msg; (void)time;
    if (!menu) return;
    GetWindowRect(menu, &rect);
    KillTimer(hwnd, id);
    if (id == 1)
    {
        save_screen(menu_shot, &rect);
        printf("%s %ldx%ld\n", menu_shot, rect.right - rect.left, rect.bottom - rect.top);
        SetTimer(hwnd, 2, 300, menu_timer);
        PostMessageA(hwnd, WM_KEYDOWN, VK_DOWN, 0);
        return;
    }
    sprintf(name, "%s-sel", menu_shot);
    save_screen(name, &rect);
    EndMenu();
}

static void show_menu(HWND hwnd, const char *name, HMENU menu)
{
    menu_shot = name;
    SetTimer(hwnd, 1, 600, menu_timer);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, 0, 40, 40, 0, hwnd, NULL);
    pump(200);
    DestroyMenu(menu);
}

static void text_menu(HWND hwnd, const char *name, const char *const *items)
{
    HMENU menu = CreatePopupMenu();
    int i;

    for (i = 0; items[i]; i++) AppendMenuA(menu, MF_STRING | (i == 1 ? MF_CHECKED : 0), i + 1, items[i]);
    show_menu(hwnd, name, menu);
}

static void menus(HWND hwnd, const char *tag)
{
    static const char *const shortcuts[] = {"Open\tCtrl+O", "Longer item here\tF5", "x\tAlt+Shift+F4", NULL};
    static const char *const longest[] = {"Open\tCtrl+O", "The longest item has no shortcut", NULL};
    static const char *const plain[] = {"No tabs", "At all here", NULL};
    HMENU menu = CreatePopupMenu();

    AppendMenuA(menu, MF_STRING | MF_GRAYED, 1, "Grayed item");
    AppendMenuA(menu, MF_STRING | MF_CHECKED, 2, "Checked");
    AppendMenuA(menu, MF_STRING | MF_CHECKED | MF_GRAYED, 3, "Checked grayed\tCtrl+G");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, 4, "Radio");
    AppendMenuA(menu, MF_STRING, 5, "Radio 2");
    CheckMenuRadioItem(menu, 4, 5, 4, MF_BYCOMMAND);
    AppendMenuA(menu, MF_STRING | MF_POPUP, (UINT_PTR)CreatePopupMenu(), "Submenu");
    AppendMenuA(menu, MF_STRING | MF_POPUP | MF_GRAYED, (UINT_PTR)CreatePopupMenu(), "Grayed submenu");
    show_menu(hwnd, scene(tag, "menu"), menu);
    text_menu(hwnd, scene(tag, "shortcuts"), shortcuts);
    text_menu(hwnd, scene(tag, "longest"), longest);
    text_menu(hwnd, scene(tag, "plain"), plain);
}

static void caption(const char *name, HWND hwnd, HICON icon, UINT flags, int w, int h)
{
    BOOL (WINAPI *draw)(HWND, HDC, const RECT *, HFONT, HICON, const WCHAR *, UINT) =
        (void *)GetProcAddress(GetModuleHandleA("user32.dll"), "DrawCaptionTempW");
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT rect = {0, 0, w, h};

    FillRect(dc, &rect, GetStockObject(WHITE_BRUSH));
    draw(hwnd, dc, &rect, NULL, icon, L"Text", flags | DC_TEXT);
    save(name, dc, 0, 0, w, h);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

static HWND window(const char *class, const char *title, HMENU menu)
{
    return CreateWindowExA(WS_EX_TOPMOST, class, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 30, 30, 360, 260,
                           NULL, menu, inst, NULL);
}

/* The icon has a red 32x32 image and a green 16x16 one. */
static void window_icon(const char *name, BOOL shared)
{
    HWND hwnd = window("looks", "Icon", NULL);
    HICON icon = shared ? LoadIconA(inst, MAKEINTRESOURCEA(1)) :
                          LoadImageA(inst, MAKEINTRESOURCEA(1), IMAGE_ICON, 32, 32, 0);
    RECT rect;

    SendMessageA(hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
    SetForegroundWindow(hwnd);
    pump(300);
    GetWindowRect(hwnd, &rect);
    rect.bottom = rect.top + 30;
    save_screen(name, &rect);
    DestroyWindow(hwnd);
}

static void status_bar(const char *tag)
{
    int parts[3] = {80, 200, -1};
    HWND hwnd = window("looks", "Looks", NULL);
    HWND status = CreateStatusWindowA(WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, "Status", hwnd, 1);
    RECT rect;

    pump(200);
    GetWindowRect(status, &rect);
    printf("status %ldx%ld\n", rect.right - rect.left, rect.bottom - rect.top);
    save_screen(scene(tag, "status"), &rect);
    SendMessageA(status, SB_SETPARTS, 3, (LPARAM)parts);
    SendMessageA(status, SB_SETTEXTA, 0, (LPARAM)"One");
    SendMessageA(status, SB_SETTEXTA, 1, (LPARAM)"\tTwo");
    SendMessageA(status, SB_SETTEXTA, 2 | SBT_POPOUT, (LPARAM)"\t\tThree");
    pump(200);
    save_screen(scene(tag, "status-parts"), &rect);
    menus(hwnd, tag);
    DestroyWindow(hwnd);
}

static void mdi(const char *name, BOOL created_maximized)
{
    HMENU bar = CreateMenu(), popup = CreatePopupMenu();
    CLIENTCREATESTRUCT create = {popup, 1000};
    HWND frame, child;
    char title[100];
    RECT rect;
    int i;

    AppendMenuA(popup, MF_STRING, 900, "x");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)popup, "Window");
    AppendMenuA(bar, MF_STRING | MF_GRAYED, 901, "Gray");
    frame = window("looksframe", "Frame", bar);
    GetClientRect(frame, &rect);
    client = CreateWindowExA(0, "MDICLIENT", NULL, WS_CHILD | WS_VISIBLE, 0, 0, rect.right, rect.bottom,
                             frame, NULL, inst, &create);
    child = CreateMDIWindowA("lookschild", "Child", created_maximized ? WS_MAXIMIZE : 0, 0, 0, 200, 100, client, inst, 0);
    if (!created_maximized) SendMessageA(client, WM_MDIMAXIMIZE, (WPARAM)child, 0);
    DrawMenuBar(frame);
    SetForegroundWindow(frame);
    pump(400);
    GetWindowRect(frame, &rect);
    GetWindowTextA(frame, title, sizeof(title));
    printf("%s \"%s\"", name, title);
    for (i = 0; i < GetMenuItemCount(bar); i++)
    {
        RECT item;
        GetMenuItemRect(frame, bar, i, &item);
        printf(" %ldx%ld", item.right - item.left, item.bottom - item.top);
    }
    printf("\n");
    rect.bottom = rect.top + 50;
    save_screen(name, &rect);
    DestroyWindow(frame);
    client = NULL;
}

static void scenes(const char *tag)
{
    HICON icon = LoadIconA(inst, MAKEINTRESOURCEA(1));

    caption(scene(tag, "button-active"), NULL, NULL, DC_INBUTTON | DC_ACTIVE, 100, 22);
    caption(scene(tag, "button"), NULL, NULL, DC_INBUTTON, 100, 22);
    caption(scene(tag, "caption-no-icon"), NULL, NULL, DC_ICON | DC_ACTIVE, 140, 18);
    caption(scene(tag, "caption-icon"), NULL, icon, DC_ICON | DC_ACTIVE, 140, 18);
    status_bar(tag);
    mdi(scene(tag, "mdi"), FALSE);
    mdi(scene(tag, "mdi-created"), TRUE);
}

/* DrawFrameControl's check mark and bullet, 8 to 40 pixels */
static void marks(void)
{
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, 33 * 40, 2 * 48);
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT rect = {0, 0, 33 * 40, 2 * 48};
    int i;

    FillRect(dc, &rect, GetStockObject(WHITE_BRUSH));
    for (i = 8; i <= 40; i++)
    {
        SetRect(&rect, (i - 8) * 40, 0, (i - 8) * 40 + i, i);
        DrawFrameControl(dc, &rect, DFC_MENU, DFCS_MENUCHECK);
        OffsetRect(&rect, 0, 48);
        DrawFrameControl(dc, &rect, DFC_MENU, DFCS_MENUBULLET);
    }
    save("marks", dc, 0, 0, 33 * 40, 2 * 48);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(NULL, screen);
}

static void big_menu_font(void)
{
    NONCLIENTMETRICSA old = {.cbSize = sizeof(old)}, big;

    SystemParametersInfoA(SPI_GETNONCLIENTMETRICS, sizeof(old), &old, 0);
    big = old;
    big.lfMenuFont.lfHeight = -20;
    big.iMenuHeight = big.iMenuWidth = 26;
    SystemParametersInfoA(SPI_SETNONCLIENTMETRICS, sizeof(big), &big, 0);
    pump(300);
    scenes("big");
    SystemParametersInfoA(SPI_SETNONCLIENTMETRICS, sizeof(old), &old, 0);
}

static LRESULT CALLBACK frame_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    return DefFrameProcA(hwnd, client, msg, wparam, lparam);
}

int main(int argc, char **argv)
{
    static const int index[] = {COLOR_BTNFACE, COLOR_BTNHIGHLIGHT, COLOR_BTNSHADOW, COLOR_GRAYTEXT, COLOR_MENU,
                                COLOR_3DLIGHT, COLOR_3DDKSHADOW, COLOR_HIGHLIGHT, COLOR_HIGHLIGHTTEXT, COLOR_MENUTEXT};
    static const COLORREF dark[] = {RGB(168,152,144), RGB(216,208,200), RGB(120,96,88), RGB(0,136,0), RGB(168,152,144),
                                    RGB(168,152,144), RGB(0,0,0), RGB(88,64,96), RGB(255,255,255), RGB(0,0,0)};
    enum { COUNT = sizeof(index) / sizeof(index[0]) };
    WNDCLASSA class = {0};
    COLORREF old[COUNT];
    char path[MAX_PATH];
    int i;

    if (argc > 1) dir = argv[1];
    sprintf(path, "%s\\looks.txt", dir);
    if (!freopen(path, "w", stdout)) return 2;
    inst = GetModuleHandleA(NULL);
    InitCommonControls();
    class.hInstance = inst;
    class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    class.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    class.lpfnWndProc = DefWindowProcA;
    class.lpszClassName = "looks";
    RegisterClassA(&class);
    class.lpfnWndProc = frame_proc;
    class.lpszClassName = "looksframe";
    RegisterClassA(&class);
    class.lpfnWndProc = DefMDIChildProcA;
    class.lpszClassName = "lookschild";
    RegisterClassA(&class);

    marks();
    window_icon("icon-shared", TRUE);
    window_icon("icon-own", FALSE);
    scenes("std");
    for (i = 0; i < COUNT; i++) old[i] = GetSysColor(index[i]);
    SetSysColors(COUNT, index, dark);
    pump(500);
    scenes("dark");
    SetSysColors(COUNT, index, old);
    pump(300);
    big_menu_font();
    printf("done\n");
    return 0;
}
