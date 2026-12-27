/* Threads that make one request to the server after the other can be stopped,
 * looked at, given APCs and ended at any moment (patch ntdll-server-calls-without-signal-masks, which no longer
 * blocks the signals with two system calls for each request).
 *
 * suspend-while-calling-test.exe [SECONDS] */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THREADS 4

struct worker
{
    HANDLE thread;
    volatile LONG calls;    /* requests made */
    volatile LONG wrong;    /* requests with a wrong answer */
    volatile LONG apcs;     /* APCs run */
    volatile LONG stop;
};

static struct worker workers[THREADS];
static int failures;

static void check(const char *what, BOOL good)
{
    if (!good)
    {
        printf("FAIL %s (error %lu)\n", what, GetLastError());
        failures++;
    }
}

static VOID CALLBACK apc(ULONG_PTR arg)
{
    struct worker *worker = (struct worker *)arg;
    HANDLE event = CreateEventW(NULL, TRUE, TRUE, NULL);

    if (WaitForSingleObject(event, 0) != WAIT_OBJECT_0) InterlockedIncrement(&worker->wrong);
    CloseHandle(event);
    InterlockedIncrement(&worker->apcs);
}

static DWORD WINAPI work(void *arg)
{
    struct worker *worker = arg;

    while (!worker->stop)
    {
        LONG previous = -1;
        HANDLE semaphore = CreateSemaphoreW(NULL, 3, 10, NULL);

        if (!ReleaseSemaphore(semaphore, 2, &previous) || previous != 3) InterlockedIncrement(&worker->wrong);
        if (WaitForSingleObject(semaphore, 0) != WAIT_OBJECT_0) InterlockedIncrement(&worker->wrong);
        if (!ReleaseSemaphore(semaphore, 1, &previous) || previous != 4) InterlockedIncrement(&worker->wrong);
        if (!CloseHandle(semaphore)) InterlockedIncrement(&worker->wrong);
        InterlockedIncrement(&worker->calls);
        if (!(worker->calls % 64)) SleepEx(0, TRUE);
    }
    while (SleepEx(20, TRUE) == WAIT_IO_COMPLETION) ;
    return 0;
}

/* makes requests that hold no lock of this process */
static DWORD WINAPI release(void *arg)
{
    struct worker *worker = arg;

    while (!worker->stop)
    {
        ReleaseSemaphore(worker->thread, 1, NULL);
        worker->calls++;
    }
    return 0;
}

int main(int argc, char **argv)
{
    DWORD seconds = argc > 1 ? atoi(argv[1]) : 8, start, code;
    LONG stops = 0, moved = 0, queued[THREADS] = { 0 };
    LARGE_INTEGER frequency, from, to;
    HANDLE semaphore, thread;
    int i;

    for (i = 0; i < THREADS; i++) workers[i].thread = CreateThread(NULL, 0, work, &workers[i], 0, NULL);
    for (start = GetTickCount(); GetTickCount() - start < seconds * 1000;)
        for (i = 0; i < THREADS; i++)
        {
            struct worker *worker = &workers[i];
            CONTEXT context;
            LONG calls;

            memset(&context, 0, sizeof(context));
            context.ContextFlags = CONTEXT_FULL;
            if (SuspendThread(worker->thread) == (DWORD)-1) { check("suspend", FALSE); continue; }
            if (!GetThreadContext(worker->thread, &context)) check("get the context", FALSE);
            /* it stands still now */
            calls = worker->calls;
            if (!(stops % 50)) Sleep(1);
            if (worker->calls != calls) moved++;
#ifdef _WIN64
            if (!context.Rip || !context.Rsp) moved++;
#else
            if (!context.Eip || !context.Esp) moved++;
#endif
            if (!(stops % 3) && QueueUserAPC(apc, worker->thread, (ULONG_PTR)worker)) queued[i]++;
            if (ResumeThread(worker->thread) != 1) check("resume", FALSE);
            stops++;
        }
    for (i = 0; i < THREADS; i++) workers[i].stop = 1;
    for (i = 0; i < THREADS; i++)
    {
        check("the thread ends", WaitForSingleObject(workers[i].thread, 10000) == WAIT_OBJECT_0);
        check("its requests had the right answers", !workers[i].wrong);
        check("it did its work", workers[i].calls > 100);
        check("every APC ran", workers[i].apcs == queued[i]);
        CloseHandle(workers[i].thread);
    }
    check("a stopped thread stands still", !moved);
    check("threads were stopped often", stops > 500);
    printf("%ld stops, %ld rounds of requests\n", stops, workers[0].calls + workers[1].calls + workers[2].calls + workers[3].calls);

    /* end threads in the middle of it */
    semaphore = CreateSemaphoreW(NULL, 0, 0x7fffffff, NULL);
    for (i = 0; i < 100; i++)
    {
        struct worker ended;

        memset(&ended, 0, sizeof(ended));
        ended.thread = semaphore;
        thread = CreateThread(NULL, 0, release, &ended, 0, NULL);
        while (ended.calls < 10 + i) Sleep(0);
        if (!TerminateThread(thread, 77)) check("terminate", FALSE);
        if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0) check("it ends", FALSE);
        if (!GetExitCodeThread(thread, &code) || code != 77) check("its exit code", FALSE);
        CloseHandle(thread);
    }

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&from);
    for (i = 0; i < 20000; i++) ReleaseSemaphore(semaphore, 1, NULL);
    QueryPerformanceCounter(&to);
    printf("a request: %.2f us\n", (to.QuadPart - from.QuadPart) * 1e6 / frequency.QuadPart / 20000);
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
