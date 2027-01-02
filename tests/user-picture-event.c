/* The extended shell event at which XP's Start menu reads the user's picture again
 * (xp-explorer/helpers/useraccounts.c PICTURE_CHANGED_EVENT).
 *
 *   mshta.exe [EVENT]       sends it; 11 without one
 *
 * Replace the picture in "User Account Pictures" (the user's name.bmp) in the
 * running session, then run this: the next Start menu has the new picture after
 * event 11. Under win4wine it has to be named mshta.exe, which uses XP's shell32
 * as User Accounts does: Wine's own keeps events within the program. It should
 * run on XP too, where it has not been tried.
 *
 *   i686-w64-mingw32-gcc -municode -O1 tests/user-picture-event.c -o mshta.exe -lshell32 */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <shlobj.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

int wmain(int argc, WCHAR **argv)
{
    SHChangeDWORDAsIDList event = {offsetof(SHChangeDWORDAsIDList, cbZero), argc > 1 ? _wtoi(argv[1]) : 11, 0, 0};
    SHChangeNotify(SHCNE_EXTENDED_EVENT, SHCNF_IDLIST | SHCNF_FLUSH, &event, NULL);
    printf("sent %lu\n", event.dwItem1);
    return 0;
}
