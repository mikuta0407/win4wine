/* "Linux Update" in the Control Panel: what its folder (linux-update-folder.c)
 * and its pages (linux-update-page.c) need of each other. */
#include <windows.h>
#include <shlobj.h>

enum place {
    PLACE_MAIN,      /* page 1: the state, and links to page 2 */
    PLACE_IMPORTANT, /* page 2, the list, at the important updates */
    PLACE_OPTIONAL,  /* page 2, at the optional ones */
    PLACE_STEP       /* an empty page, only passed through: see step() in linux-update-folder.c */
};

/* linux-update-folder.c */
extern HINSTANCE module;
extern LONG objects; /* what holds the DLL */
LPCITEMIDLIST item_for(enum place place);

/* linux-update-page.c */
BOOL page_japanese(void);
/* The page PLACE in PARENT; NULL if it cannot be made. ITS_FOLDER is where the
 * page is, and both it and BROWSER must outlive the page. FRESH: the user comes
 * from somewhere else, so the updates are asked for again if they are not new. */
HWND page_create(HWND parent, const RECT *rect, enum place place, IShellBrowser *browser, LPCITEMIDLIST its_folder,
                 BOOL fresh);
void page_refresh(HWND window);
BOOL page_key(HWND window, const MSG *message); /* whether the page has used the key */
