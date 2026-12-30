/* What startscreen.c, startmenu10.c and flyouts10.c share: the programs, and starting them */
#ifndef STARTSCREEN_H
#define STARTSCREEN_H

struct item
{
    WCHAR name[128], group[128], target[MAX_PATH];
    HICON icon;
    DWORD *pixels; /* the icon's, premultiplied, once drawn by startmenu10.c */
    int pixels_size;
    BOOL wide;
    FILETIME created;
    RECT rect; /* on the Start screen's canvas, not scrolled */
};
struct items { struct item *list; int count; };

extern struct items items;

int px(int value);
COLORREF immersive_color(const WCHAR *name, COLORREF fallback);
void take_foreground(HWND window);
void focus_previous(void);
void open_program(const WCHAR *file, const WCHAR *arguments);
void open_target(const WCHAR *target);

/* startmenu10.c */
BOOL menu10_create(HINSTANCE instance, const WCHAR *user);
void menu10_toggle(BOOL search); /* the menu, or the search box's pane */
void menu10_search(const WCHAR *with); /* the pane, with a text */
void menu10_changed(void);       /* other items */

/* flyouts10.c */
BOOL flyouts10_create(HINSTANCE instance);
void flyouts10_show(int which, BOOL show); /* 1: the clock's, 2: the volume's, 3: the network's */

#endif
