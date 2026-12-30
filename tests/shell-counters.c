/* The counters of the shell (semaphores named shell.{GUID}) behave as
 * semaphores do, in every process, and are read fast (patch kernelbase-shell-counters-in-shared-memory).
 *
 * shell-counters-test.exe; with arguments it is one of its own children. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAME "shell.{7C1F0B52-6A6E-4F0B-9C2D-%012lX}"
#define THREADS 4
#define ROUNDS 20000

static int failures;
static char name[64];

static void check(const char *what, BOOL good)
{
    if (!good)
    {
        printf("FAIL %s (error %lu)\n", what, GetLastError());
        failures++;
    }
}

/* as shlwapi of Windows XP does */
static LONG value(HANDLE counter)
{
    LONG count = -1;

    if (WaitForSingleObject(counter, 0) != WAIT_OBJECT_0) return 0;
    if (!ReleaseSemaphore(counter, 1, &count)) return -1;
    return count + 1;
}

static HANDLE counter(void)
{
    return CreateSemaphoreA(NULL, 0, MAXLONG, name);
}

static DWORD WINAPI add_and_read(void *arg)
{
    HANDLE semaphore = arg;
    int i;

    for (i = 0; i < ROUNDS; i++)
    {
        ReleaseSemaphore(semaphore, 1, NULL);
        value(semaphore);
    }
    return 0;
}

static int child(const char *what)
{
    HANDLE semaphore = counter(), threads[THREADS];
    int i;

    if (!strcmp(what, "add")) return !ReleaseSemaphore(semaphore, 5, NULL);
    for (i = 0; i < THREADS; i++) threads[i] = CreateThread(NULL, 0, add_and_read, semaphore, 0, NULL);
    WaitForMultipleObjects(THREADS, threads, TRUE, INFINITE);
    return 0;
}

static HANDLE run(const char *what)
{
    char path[MAX_PATH], line[MAX_PATH + 128];
    STARTUPINFOA startup;
    PROCESS_INFORMATION process;

    memset(&startup, 0, sizeof(startup));
    startup.cb = sizeof(startup);
    GetModuleFileNameA(NULL, path, sizeof(path));
    snprintf(line, sizeof(line), "\"%s\" %s %s", path, what, name);
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return NULL;
    CloseHandle(process.hThread);
    return process.hProcess;
}

int main(int argc, char **argv)
{
    HANDLE semaphore, second, process, event;
    LARGE_INTEGER frequency, start, end;
    LONG count = -1;
    int i;

    if (argc > 2)
    {
        strcpy(name, argv[2]);
        return child(argv[1]);
    }
    snprintf(name, sizeof(name), NAME, GetTickCount());

    SetLastError(0);
    semaphore = counter();
    check("create", semaphore && GetLastError() != ERROR_ALREADY_EXISTS);
    check("starts at 0", value(semaphore) == 0);
    check("add 1", ReleaseSemaphore(semaphore, 1, &count) && count == 0);
    check("read it", value(semaphore) == 1);
    check("and again", value(semaphore) == 1);
    ReleaseSemaphore(semaphore, 0, NULL);
    check("an increment of 0 changes nothing", value(semaphore) == 1);
    check("a negative one fails", !ReleaseSemaphore(semaphore, -1, NULL) && value(semaphore) == 1);

    SetLastError(0);
    second = counter();
    check("open it again", second && GetLastError() == ERROR_ALREADY_EXISTS);
    check("the same value", value(second) == 1);
    CloseHandle(second);
    second = OpenSemaphoreA(SEMAPHORE_ALL_ACCESS, FALSE, name);
    check("open it by name", second && value(second) == 1);
    CloseHandle(second);
    /* the number of the closed handle is used again */
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    check("another object is no counter", WaitForSingleObject(event, 0) == WAIT_TIMEOUT);
    SetEvent(event);
    check("an event is seen", WaitForSingleObject(event, 0) == WAIT_OBJECT_0 && WaitForSingleObject(event, 0) == WAIT_OBJECT_0);

    process = run("add");
    check("another process adds 5", process && WaitForSingleObject(process, 20000) == WAIT_OBJECT_0);
    CloseHandle(process);
    check("seen here", value(semaphore) == 6);

    process = run("many");
    second = run("many");
    add_and_read(semaphore);
    check("two processes with threads", WaitForSingleObject(process, 60000) == WAIT_OBJECT_0 &&
          WaitForSingleObject(second, 60000) == WAIT_OBJECT_0);
    check("no increment is lost", value(semaphore) == 6 + ROUNDS * (2 * THREADS + 1));

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (i = 0; i < 2000; i++) value(semaphore);
    QueryPerformanceCounter(&end);
    printf("reading a counter: %.2f us\n", (end.QuadPart - start.QuadPart) * 1e6 / frequency.QuadPart / 2000);
    CloseHandle(semaphore);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
