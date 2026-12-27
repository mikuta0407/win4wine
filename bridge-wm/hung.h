/* Windows programs that do not answer: hung.c, with what it uses of proxy.c. */
#ifndef WIN4WINE_HUNG_H
#define WIN4WINE_HUNG_H
#include <windows.h>

/* Start the thread for them. DIRECTORY is the IPC directory. */
void hung_start(const WCHAR *directory);
/* The WM wrote hung.tsv. */
void hung_changed(void);
/* Whether a ghost stands for the window, which is no task then. */
BOOL hung_replaced(HWND hwnd);
/* The window that this one is the ghost of, or NULL. */
HWND hung_window(HWND ghost);

/* proxy.c */
void command(const char *op, unsigned long xid);
/* Have the WM end the Linux process PID, if it is still that of window XID. */
void kill_command(unsigned long xid, unsigned long pid);
HICON read_icon(const WCHAR *path, DWORD expected_size);

#endif
