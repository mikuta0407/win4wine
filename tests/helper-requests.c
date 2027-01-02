/* Requests to a Linux helper (xp-explorer/helpers/linuxhelper.h) at the same
 * time, as two prefixes make them that started together: the two programs here
 * have the same process ID and the same time for the header.
 *
 *   helper-requests-test.exe [ROUNDS]
 *
 * "test-helper" beside it answers a request with its value= line:
 * tests/helper_requests.py makes it and runs this. The exit code is the number
 * of requests without an answer or with another's. */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#define GetCurrentProcessId() 1ul
#define GetTickCount() 1ul
#include "linuxhelper.h"

#define ROUNDS 20

/* One of the two: both wait for the same moment, ROUNDS times. */
static int ask(const WCHAR *who, int rounds)
{
    HANDLE ready = OpenSemaphoreW(SEMAPHORE_ALL_ACCESS, FALSE, L"helper-requests-ready");
    HANDLE start = OpenSemaphoreW(SEMAPHORE_ALL_ACCESS, FALSE, L"helper-requests-start");
    int i, failures = 0;

    for (i = 0; i < rounds; i++)
    {
        struct request request = { .length = 0 };
        char reply[256] = "", wanted[400];
        WCHAR value[32];
        DWORD error;

        swprintf(value, ARRAYSIZE(value), L"%ls-%d", who, i);
        snprintf(wanted, sizeof(wanted), "value=%ls\n", value);
        add_line(&request, "value", value);
        ReleaseSemaphore(ready, 1, NULL);
        WaitForSingleObject(start, 20000);
        error = run_helper_for(NULL, L"test-helper", &request, reply, sizeof(reply), 5000);
        if (!error && !strcmp(reply, wanted)) continue;
        printf("FAIL %ls: error %lu, answer \"%s\"\n", value, error, reply);
        failures++;
    }
    return failures;
}

int wmain(int argc, WCHAR **argv)
{
    HANDLE ready, start, children[2];
    int i, round, rounds = argc > 1 ? _wtoi(argv[1]) : ROUNDS, failures = 0;
    WCHAR program[MAX_PATH], line[MAX_PATH + 32];
    DWORD status;

    if (argc > 2) return ask(argv[2], rounds);
    ready = CreateSemaphoreW(NULL, 0, 2, L"helper-requests-ready");
    start = CreateSemaphoreW(NULL, 0, 2, L"helper-requests-start");
    GetModuleFileNameW(NULL, program, MAX_PATH);
    for (i = 0; i < 2; i++)
    {
        STARTUPINFOW startup = { .cb = sizeof(startup) };
        PROCESS_INFORMATION process;

        swprintf(line, ARRAYSIZE(line), L"\"%ls\" %d %c", program, rounds, 'a' + i);
        if (!CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process)) return 100;
        CloseHandle(process.hThread);
        children[i] = process.hProcess;
    }
    for (round = 0; round < rounds; round++)
    {
        for (i = 0; i < 2; i++) WaitForSingleObject(ready, 20000);
        ReleaseSemaphore(start, 2, NULL);
    }
    for (i = 0; i < 2; i++)
    {
        WaitForSingleObject(children[i], 20000);
        GetExitCodeProcess(children[i], &status);
        failures += (int)status;
    }
    printf("%s: %d of %d requests\n", failures ? "FAIL" : "PASS", 2 * rounds - failures, 2 * rounds);
    return failures;
}
