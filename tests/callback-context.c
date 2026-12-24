/* What a 32-bit program sees around a window procedure: registers, the x87 and
 * SSE control words, nested calls, large messages, and exceptions in it. Wine's
 * wow64 passes the registers through its CPU area for each call.
 *   callback-context.exe [N]    with N: also time N calls */
#include <windows.h>
#include <float.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;
static DWORD thread_fs;
#define CHECK(c, ...) do { if (!(c)) { printf("line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); failures++; } } while (0)

static unsigned int get_mxcsr(void) { unsigned int v; __asm__ volatile("stmxcsr %0" : "=m"(v)); return v; }
static void set_mxcsr(unsigned int v) { __asm__ volatile("ldmxcsr %0" : : "m"(v)); }
static unsigned short get_cw(void) { unsigned short v; __asm__ volatile("fnstcw %0" : "=m"(v)); return v; }
static void set_cw(unsigned short v) { __asm__ volatile("fldcw %0" : : "m"(v)); }

/* Same-thread messages do not go through the kernel side of Wine; those that
 * SetWindowPos sends do. The procedure then runs the message that is asked for. */
struct request { UINT msg; WPARAM wp; LPARAM lp; LRESULT ret; int calls; };

static LRESULT WINAPI kernel_send(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct request *request;

    switch (msg)
    {
    case WM_WINDOWPOSCHANGING:
        if (!(request = (struct request *)GetWindowLongPtrW(hwnd, GWLP_USERDATA))) break;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        request->calls++;
        request->ret = proc(hwnd, request->msg, request->wp, request->lp);
        return 0;
    case WM_USER: return wp + lp;
    case WM_USER + 1: /* nested */
        return wp ? 1 + kernel_send(hwnd, WM_USER + 1, wp - 1, 0) : 0;
    case WM_USER + 2: /* floating point in the procedure */
    {
        volatile double x = (double)wp;
        return (LRESULT)(sqrt(x) * 1000);
    }
    case WM_USER + 3: RaiseException(0xe0001234, 0, 0, NULL); return 77; /* a handler goes on */
    case WM_USER + 4: longjmp(*(jmp_buf *)lp, 5);
    case WM_USER + 5: /* the control words of the caller are in use, changes stay here or go out as on Windows */
        return get_cw() << 16 | (get_mxcsr() & 0xffc0);
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static LRESULT WINAPI kernel_send(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    struct request request = {msg, wp, lp, 0, 0};
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)&request);
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(request.calls == 1, "%d calls", request.calls);
    return request.ret;
}

static LONG CALLBACK handler(EXCEPTION_POINTERS *p)
{
    WORD fs;
    if (p->ExceptionRecord->ExceptionCode != 0xe0001234) return EXCEPTION_CONTINUE_SEARCH;
    __asm__("movw %%fs,%0" : "=r"(fs));
    CHECK(LOWORD(p->ContextRecord->SegFs) == fs, "context has fs %lx, not %x", p->ContextRecord->SegFs, fs);
    CHECK(p->ContextRecord->Esp && p->ContextRecord->Eip, "no esp/eip in the context");
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* callee-saved registers over a message */
static LRESULT send_checked(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    unsigned int out[4];
    LRESULT ret;
    void *send = kernel_send;
    __asm__ volatile(
        "pushl %%ebp\n\tpushl %%ebx\n\tpushl %%esi\n\tpushl %%edi\n\t"
        "movl %%eax,%%edx\n\t"           /* args */
        "movl %%esp,%%ebp\n\t"
        "pushl %%ecx\n\t"                /* out */
        "pushl 12(%%edx)\n\tpushl 8(%%edx)\n\tpushl 4(%%edx)\n\tpushl (%%edx)\n\t"
        "movl 16(%%edx),%%eax\n\t"
        "movl $0x11223344,%%ebx\n\tmovl $0x55667788,%%esi\n\tmovl $0x99aabbcc,%%edi\n\t"
        "call *%%eax\n\t"
        "popl %%ecx\n\t"
        "movl %%ebx,(%%ecx)\n\tmovl %%esi,4(%%ecx)\n\tmovl %%edi,8(%%ecx)\n\t"
        "subl %%esp,%%ebp\n\tmovl %%ebp,12(%%ecx)\n\t"
        "popl %%edi\n\tpopl %%esi\n\tpopl %%ebx\n\tpopl %%ebp\n\t"
        : "=a"(ret)
        : "a"(((void *[]){ hwnd, (void *)(ULONG_PTR)msg, (void *)wp, (void *)lp, send })), "c"(out)
        : "edx", "memory", "cc");
    CHECK(out[0] == 0x11223344 && out[1] == 0x55667788 && out[2] == 0x99aabbcc, "registers %x %x %x", out[0], out[1], out[2]);
    CHECK(!out[3], "stack off by %d", (int)out[3]);
    return ret;
}

static DWORD CALLBACK run(void *arg)
{
    HWND hwnd = CreateWindowW(L"CallbackContext", L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    unsigned int mxcsr = get_mxcsr();
    unsigned short cw = get_cw();
    volatile double keep = 1.25;
    jmp_buf jump;
    CONTEXT ctx = {.ContextFlags = CONTEXT_FULL};
    WORD fs;
    LRESULT r;
    int i;

    __asm__("movw %%fs,%0" : "=r"(fs));
    if (arg) CHECK(fs, "no fs");
    else thread_fs = fs;
    CHECK(hwnd != NULL, "no window");
    r = send_checked(hwnd, WM_USER, 1000, 234); CHECK(r == 1234, "sum %ld", (long)r);
    r = send_checked(hwnd, WM_USER + 1, 15, 0); CHECK(r == 15, "nested %ld", (long)r);
    r = send_checked(hwnd, WM_USER + 2, 2, 0); CHECK(r == 1414, "sqrt %ld", (long)r);
    r = send_checked(hwnd, WM_USER + 3, 0, 0); CHECK(r == 77, "exception %ld", (long)r);
    /* leave window procedures by longjmp: callbacks that never return */
    for (i = 0; i < 20; i++)
        if (!setjmp(jump)) { kernel_send(hwnd, WM_USER + 4, 0, (LPARAM)&jump); CHECK(0, "came back"); }
    r = send_checked(hwnd, WM_USER, 1, 2); CHECK(r == 3, "after longjmp %ld", (long)r);
    /* control words go in and stay */
    set_cw(0x0c7f); set_mxcsr(0x7f80);
    r = kernel_send(hwnd, WM_USER + 5, 0, 0);
    CHECK(HIWORD(r) == 0x0c7f && LOWORD(r) == 0x7f80, "control words in the procedure %lx", (long)r);
    CHECK(get_cw() == 0x0c7f && (get_mxcsr() & 0xffc0) == 0x7f80, "control words after it %x %x", get_cw(), get_mxcsr());
    set_cw(cw); set_mxcsr(mxcsr);
    CHECK(keep * 4 == 5.0, "lost a value");
    CHECK(GetThreadContext(GetCurrentThread(), &ctx) && LOWORD(ctx.SegFs) == fs && ctx.Esp && ctx.Eip,
          "GetThreadContext fs %lx, not %x", ctx.SegFs, fs);
    SetWindowTextW(hwnd, L"text"); /* a message with data */
    { WCHAR text[8]; CHECK(GetWindowTextW(hwnd, text, 8) == 4 && !wcscmp(text, L"text"), "window text"); }
    DestroyWindow(hwnd);
    return 0;
}

/* the cheapest call from the kernel side: for the time */
static BOOL CALLBACK on_monitor(HMONITOR monitor, HDC dc, RECT *rect, LPARAM lp)
{
    ++*(int *)lp;
    return TRUE;
}

int wmain(int argc, WCHAR **argv)
{
    WNDCLASSW cls = {.lpfnWndProc = proc, .lpszClassName = L"CallbackContext"};
    HANDLE threads[8];
    LARGE_INTEGER a, b, f;
    int i, n = argc > 1 ? _wtoi(argv[1]) : 0, calls = 0;

    RegisterClassW(&cls);
    AddVectoredExceptionHandler(1, handler);
    run(NULL);
    for (i = 0; i < 8; i++) threads[i] = CreateThread(NULL, 0, run, (void *)1, 0, NULL);
    WaitForMultipleObjects(8, threads, TRUE, INFINITE);
    if (n)
    {
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        for (i = 0; i < n; i++) EnumDisplayMonitors(NULL, NULL, on_monitor, (LPARAM)&calls);
        QueryPerformanceCounter(&b);
        printf("%.2f us per call\n", (b.QuadPart - a.QuadPart) * 1e6 / f.QuadPart / calls);
    }
    printf("%d failures\n", failures);
    return !!failures;
}
