/* Does WlanCloseHandle of one handle wait for the notification callback of another?
 *
 *   x86_64-w64-mingw32-gcc -Wall -Wextra -O2 -o wlan-notify.exe tests/wlan-notify.c -lwlanapi
 *
 * Needs a wireless interface. In Wine only the Windows 7 shell's session has one
 * (run it there). Windows 7's network windows hold a lock of their own while they
 * open and close a handle, and their callback waits for that lock: 1 is a deadlock
 * when it does. The end of a registration itself waits for its callback (2), as
 * the documentation of WlanRegisterNotification says. */
#include <windows.h>
#include <wlanapi.h>
#include <stdio.h>

static CRITICAL_SECTION own;
static HANDLE entered;
static volatile LONG finished, slow;

static void WINAPI callback(PWLAN_NOTIFICATION_DATA data, void *context)
{
    (void)data; (void)context;
    SetEvent(entered);
    if (slow) Sleep(700);
    EnterCriticalSection(&own);
    LeaveCriticalSection(&own);
    InterlockedIncrement(&finished);
}

/* Asks for a scan, whose end is notified, and waits for the callback to run. */
static BOOL get_callback(HANDLE handle, const GUID *guid)
{
    ResetEvent(entered);
    WlanScan(handle, guid, NULL, NULL, NULL);
    return !WaitForSingleObject(entered, 20000);
}

static DWORD WINAPI hold(void *arg)
{
    HANDLE *ready = arg, handle;
    DWORD version, ret;

    /* The callback waits for "own", which this thread has while it uses another handle. */
    EnterCriticalSection(&own);
    SetEvent(*ready);
    if (WaitForSingleObject(entered, 20000)) { LeaveCriticalSection(&own); return 2; }
    Sleep(200);
    if (!(ret = WlanOpenHandle(2, NULL, &version, &handle))) ret = WlanCloseHandle(handle, NULL);
    LeaveCriticalSection(&own);
    return ret;
}

int main(void)
{
    WLAN_INTERFACE_INFO_LIST *list = NULL;
    HANDLE handle, thread, ready;
    DWORD version, before;
    int failures = 0;
    GUID guid;

    InitializeCriticalSection(&own);
    entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (WlanOpenHandle(2, NULL, &version, &handle) || WlanEnumInterfaces(handle, NULL, &list) || !list->dwNumberOfItems)
    {
        printf("no wireless interface\n");
        return 2;
    }
    guid = list->InterfaceInfo[0].InterfaceGuid;
    WlanRegisterNotification(handle, WLAN_NOTIFICATION_SOURCE_ACM, FALSE, callback, NULL, NULL, NULL);

    thread = CreateThread(NULL, 0, hold, &ready, 0, NULL);
    WaitForSingleObject(ready, INFINITE);
    WlanScan(handle, &guid, NULL, NULL, NULL);
    if (WaitForSingleObject(thread, 30000))
    {
        printf("1. another handle: DEADLOCK\n");
        fflush(stdout);
        ExitProcess(1);
    }
    GetExitCodeThread(thread, &version);
    printf("1. another handle: %s\n", version ? "no callback came" : "closed while the callback waited");
    failures += version != 0;

    Sleep(4000);
    slow = 1;
    if (!get_callback(handle, &guid)) printf("2. no callback came\n"), failures++;
    else
    {
        before = finished;
        WlanRegisterNotification(handle, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, NULL, NULL, NULL, NULL);
        printf("2. end of the registration: %s\n", finished != (LONG)before ? "waited for the callback" : "DID NOT WAIT");
        failures += finished == (LONG)before;
    }
    WlanCloseHandle(handle, NULL);
    printf("%d failures\n", failures);
    return failures != 0;
}
