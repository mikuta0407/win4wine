/* Where a probe writes what it measured: to stdout, to a file, or to COM1,
 * the serial port that brings it out of the reference XP machine (115200
 * baud, 8N1, no flow control, 2-second write timeout). */
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>

static FILE *out;

/* Opens TARGET (a probe's argv[1]; NULL is stdout) as OUT; FALSE if it cannot. */
static inline BOOL open_output(const WCHAR *target)
{
    HANDLE port;
    DCB dcb = {.DCBlength = sizeof(dcb)};
    COMMTIMEOUTS timeouts = {.WriteTotalTimeoutConstant = 2000};

    if (!target || lstrcmpiW(target, L"COM1"))
        return (out = target ? _wfopen(target, L"wb") : stdout) != NULL;
    port = CreateFileW(target, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (port == INVALID_HANDLE_VALUE) return FALSE;
    GetCommState(port, &dcb);
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fOutxCtsFlow = dcb.fOutxDsrFlow = dcb.fOutX = dcb.fInX = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    SetCommState(port, &dcb);
    SetCommTimeouts(port, &timeouts);
    return (out = _fdopen(_open_osfhandle((intptr_t)port, _O_WRONLY | _O_BINARY), "wb")) != NULL;
}

/* Flushed at once: what was measured before a crash is kept. */
static inline void emit(const char *text)
{
    fputs(text, out);
    fflush(out);
}

static inline void emit_wide(const WCHAR *text)
{
    char utf8[4096];
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof(utf8), NULL, NULL)) emit(utf8);
}
