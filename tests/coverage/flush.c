/* Linked into each program by tests/coverage/gcc: the counts are written at _exit
 * and when a signal ends the program too, as the tests end most of them so. */
#include <signal.h>
#include <unistd.h>

void __gcov_dump(void);
_Noreturn void __real__exit(int status);

_Noreturn void __wrap__exit(int status)
{
    __gcov_dump();
    __real__exit(status);
}

static void dump(int number)
{
    __gcov_dump();
    signal(number, SIG_DFL);
    raise(number);
}

__attribute__((constructor)) static void start(void)
{
    static const int numbers[] = {SIGTERM, SIGINT, SIGHUP};
    for (unsigned i = 0; i < sizeof(numbers) / sizeof(*numbers); i++) {
        struct sigaction action;
        if (!sigaction(numbers[i], NULL, &action) && action.sa_handler == SIG_DFL)
            sigaction(numbers[i], &(struct sigaction){.sa_handler = dump, .sa_flags = SA_NODEFER}, NULL);
    }
}
