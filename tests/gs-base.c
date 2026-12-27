/* A program that loads a null selector into %gs, as 16-bit programs and some copy
 * protections do, and goes on making system calls. 64-bit Windows keeps working;
 * Wine has to put back the base its 64-bit side needs. A CPU without FSGSBASE
 * (Atom N550) shows whether it does (patch ntdll-gsbase-restored).
 *
 *   gs-base-test.exe [ROUNDS]     (default 100000; 32-bit and 64-bit)
 *
 * A second thread keeps the same CPU busy, so that the probe's thread is switched
 * out at awkward moments. Prints PASS, or FAIL and exits 1 at the first fault. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static volatile LONG stop;
static unsigned long round_nr;

static DWORD WINAPI spin(void *arg)
{
    while (!stop) {}
    return 0;
}

static LONG WINAPI fault(EXCEPTION_POINTERS *info)
{
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    printf("FAIL: access violation in round %lu\n", round_nr);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_CONTINUE_SEARCH;
}

int main(int argc, char **argv)
{
    unsigned long rounds = argc > 1 ? strtoul(argv[1], NULL, 0) : 100000;
    HANDLE thread;
#ifdef _WIN64
    void *self = NtCurrentTeb();
#endif

    AddVectoredExceptionHandler(1, fault);
    SetProcessAffinityMask(GetCurrentProcess(), 1);
    thread = CreateThread(NULL, 0, spin, NULL, 0, NULL);

    for (round_nr = 0; round_nr < rounds; round_nr++)
    {
        __asm__ volatile("movw %0,%%gs" :: "r" ((unsigned short)0));
#ifdef _WIN64
        {
            void *teb;
            __asm__ volatile("movq %%gs:0x30,%0" : "=r" (teb));
            if (teb != self) { printf("FAIL: wrong TEB in round %lu\n", round_nr); return 1; }
        }
#else
        SwitchToThread();
#endif
    }
    stop = 1;
    WaitForSingleObject(thread, INFINITE);
    printf("PASS: %lu rounds\n", rounds);
    return 0;
}
