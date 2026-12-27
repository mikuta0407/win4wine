/* A MIDI output device for winmm: General MIDI played by DirectMusic's
 * software synth with DirectMusic's default GM collection, which the prefix
 * points at XP's own gm.dls (w4w xp-components).
 * As XP's "Microsoft GS Wavetable SW Synth" does, it lets programs that play
 * MIDI through midiOut (MIDI files, the MCI sequencer, games) sound without a
 * synth on the Linux side.
 *
 * winmm loads it as a driver from HKLM\Software\Microsoft\Windows NT\
 * CurrentVersion\Drivers32 ("midi1"), with Wine patch winmm-drivers32-midi; the MIDI Mapper
 * uses it by its name (MIDIMap's CurrentInstrument). Public APIs only: the
 * driver interface of mmddk.h and DirectMusic's ports, collections and
 * buffers. An instrument is downloaded to the port when a channel first
 * selects it; a GS variation bank that the collection lacks falls back to
 * bank 0. One client at a time, as the MIDI Mapper opens it. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <dmusicc.h>
#include <dmusici.h>

#if defined(__MINGW64_VERSION_MAJOR) && __MINGW64_VERSION_MAJOR < 11
/* winmm's, declared in mmddk.h from MinGW-w64 11 (Debian 12 has 10). */
BOOL WINAPI DriverCallback(DWORD_PTR callback, DWORD flags, HDRVR device, DWORD msg, DWORD_PTR user,
                           DWORD_PTR param1, DWORD_PTR param2);
#endif

#define DEVICE_NAME L"GS Wavetable SW Synth"
#define MAX_DOWNLOADS 512

struct download
{
    DWORD patch;
    IDirectMusicDownloadedInstrument *instrument;
};

static struct
{
    BOOL open;
    MIDIOPENDESC desc;
    WORD flags;
    IDirectMusic8 *music;
    IDirectMusicPort *port;
    IReferenceClock *clock;
    IDirectMusicBuffer *buffer;
    IDirectMusicCollection *collection;
    struct download downloads[MAX_DOWNLOADS];
    unsigned int downloads_count;
    BYTE running_status;
    BYTE bank_msb[16], bank_lsb[16];
} synth;

static CRITICAL_SECTION lock;
static CO_MTA_USAGE_COOKIE mta;

static void notify(UINT msg, DWORD_PTR param)
{
    DriverCallback(synth.desc.dwCallback, synth.flags, (HDRVR)synth.desc.hMidi, msg, synth.desc.dwInstance,
                   param, 0);
}

static BOOL downloaded(DWORD patch)
{
    unsigned int i;
    for (i = 0; i < synth.downloads_count; i++)
        if (synth.downloads[i].patch == patch) return TRUE;
    return FALSE;
}

/* Downloads the collection's instrument PATCH to the port, once; FALSE
 * when the collection does not have it. */
static BOOL download(DWORD patch)
{
    IDirectMusicInstrument *instrument;
    IDirectMusicDownloadedInstrument *loaded;

    if (downloaded(patch)) return TRUE;
    if (synth.downloads_count == MAX_DOWNLOADS) return FALSE;
    if (FAILED(IDirectMusicCollection_GetInstrument(synth.collection, patch, &instrument))) return FALSE;
    if (SUCCEEDED(IDirectMusicPort_DownloadInstrument(synth.port, instrument, &loaded, NULL, 0)))
    {
        synth.downloads[synth.downloads_count].patch = patch;
        synth.downloads[synth.downloads_count++].instrument = loaded;
    }
    IDirectMusicInstrument_Release(instrument);
    return TRUE;
}

static void play(DWORD message)
{
    REFERENCE_TIME now;

    if (FAILED(IReferenceClock_GetTime(synth.clock, &now))) return;
    IDirectMusicBuffer_Flush(synth.buffer);
    if (SUCCEEDED(IDirectMusicBuffer_PackStructured(synth.buffer, now, 1, message)))
        IDirectMusicPort_PlayBuffer(synth.port, synth.buffer);
}

/* A program change: the instrument goes to the port first. Channel 10 plays
 * drum kits; the synth falls back to kit 0 itself. */
static void program_change(BYTE channel, BYTE program)
{
    DWORD bank = (synth.bank_msb[channel] << 16) | (synth.bank_lsb[channel] << 8);
    DWORD drums = channel == 9 ? F_INSTRUMENT_DRUMS : 0;

    if (!download(drums | bank | program) && bank)
    {
        /* A GS variation the collection lacks: its capital tone. */
        play(0xb0 | channel);
        play(0xb0 | channel | (32 << 8));
        synth.bank_msb[channel] = synth.bank_lsb[channel] = 0;
        download(drums | program);
    }
}

static void short_message(DWORD message)
{
    BYTE status = message & 0xff, channel;

    if (status < 0x80)
    {
        /* running status */
        if (!synth.running_status) return;
        message = (message << 8) | synth.running_status;
        status = synth.running_status;
    }
    else if (status < 0xf0)
        synth.running_status = status;
    else
        return;  /* system messages: nothing for a synth here */
    channel = status & 0x0f;
    switch (status & 0xf0)
    {
    case 0xb0:
        if (((message >> 8) & 0x7f) == 0) synth.bank_msb[channel] = (message >> 16) & 0x7f;
        if (((message >> 8) & 0x7f) == 32) synth.bank_lsb[channel] = (message >> 16) & 0x7f;
        break;
    case 0xc0:
        program_change(channel, (message >> 8) & 0x7f);
        break;
    }
    play(message & 0xffffff);
}

static void long_message(MIDIHDR *header)
{
    REFERENCE_TIME now;

    if (header->dwBufferLength && header->dwBufferLength <= 4096 &&
        SUCCEEDED(IReferenceClock_GetTime(synth.clock, &now)))
    {
        IDirectMusicBuffer_Flush(synth.buffer);
        if (SUCCEEDED(IDirectMusicBuffer_PackUnstructured(synth.buffer, now, 1, header->dwBufferLength,
                                                          (BYTE *)header->lpData)))
            IDirectMusicPort_PlayBuffer(synth.port, synth.buffer);
    }
}

static void all_off(void)
{
    BYTE channel;
    for (channel = 0; channel < 16; channel++)
    {
        play(0xb0 | channel | (123 << 8));  /* all notes off */
        play(0xb0 | channel | (121 << 8));  /* reset all controllers */
    }
}

static void release(void)
{
    unsigned int i;

    for (i = 0; i < synth.downloads_count; i++)
    {
        IDirectMusicPort_UnloadInstrument(synth.port, synth.downloads[i].instrument);
        IDirectMusicDownloadedInstrument_Release(synth.downloads[i].instrument);
    }
    synth.downloads_count = 0;
    if (synth.port) IDirectMusicPort_Activate(synth.port, FALSE);
    if (synth.collection) IDirectMusicCollection_Release(synth.collection);
    if (synth.buffer) IDirectMusicBuffer_Release(synth.buffer);
    if (synth.clock) IReferenceClock_Release(synth.clock);
    if (synth.port) IDirectMusicPort_Release(synth.port);
    if (synth.music) IDirectMusic8_Release(synth.music);
    synth.collection = NULL;
    synth.buffer = NULL;
    synth.clock = NULL;
    synth.port = NULL;
    synth.music = NULL;
}

static HRESULT create(void)
{
    DMUS_PORTPARAMS8 params = {.dwSize = sizeof(params)};
    DMUS_BUFFERDESC buffer = {.dwSize = sizeof(buffer), .cbBuffer = 4096};  /* GUID_NULL: KSDATAFORMAT_SUBTYPE_MIDI */
    DMUS_OBJECTDESC desc = {.dwSize = sizeof(desc)};
    IDirectMusicLoader8 *loader;
    GUID port;
    HRESULT hr;

    if (!mta)
    {
        /* A multithreaded apartment for the caller's thread, whatever it set up;
         * not in MinGW's import library. */
        HRESULT (WINAPI *increment)(CO_MTA_USAGE_COOKIE *) =
            (void *)GetProcAddress(LoadLibraryW(L"combase.dll"), "CoIncrementMTAUsage");
        if (!increment) return E_NOTIMPL;
        if (FAILED(hr = increment(&mta))) return hr;
    }
    if (FAILED(hr = CoCreateInstance(&CLSID_DirectMusic, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusic8,
                                     (void **)&synth.music)))
        return hr;
    if (FAILED(hr = IDirectMusic8_SetDirectSound(synth.music, NULL, NULL))) return hr;
    if (FAILED(hr = IDirectMusic8_GetDefaultPort(synth.music, &port))) return hr;
    if (FAILED(hr = IDirectMusic8_CreatePort(synth.music, &port, (DMUS_PORTPARAMS *)&params, &synth.port, NULL)))
        return hr;
    if (FAILED(hr = IDirectMusicPort_GetLatencyClock(synth.port, &synth.clock))) return hr;
    if (FAILED(hr = IDirectMusic8_CreateMusicBuffer(synth.music, &buffer, &synth.buffer, NULL))) return hr;
    if (FAILED(hr = CoCreateInstance(&CLSID_DirectMusicLoader, NULL, CLSCTX_INPROC_SERVER, &IID_IDirectMusicLoader8,
                                     (void **)&loader)))
        return hr;
    desc.dwValidData = DMUS_OBJ_OBJECT | DMUS_OBJ_CLASS;
    desc.guidObject = GUID_DefaultGMCollection;
    desc.guidClass = CLSID_DirectMusicCollection;
    hr = IDirectMusicLoader8_GetObject(loader, &desc, &IID_IDirectMusicCollection, (void **)&synth.collection);
    IDirectMusicLoader8_Release(loader);
    if (FAILED(hr)) return hr;
    if (FAILED(hr = IDirectMusicPort_Activate(synth.port, TRUE))) return hr;
    /* What plays before any program change: the piano and drum kit 0. */
    download(0);
    download(F_INSTRUMENT_DRUMS);
    return S_OK;
}

static DWORD open_device(MIDIOPENDESC *desc, DWORD flags)
{
    if (!desc) return MMSYSERR_INVALPARAM;
    if (synth.open) return MMSYSERR_ALLOCATED;
    if (FAILED(create()))
    {
        release();
        return MMSYSERR_ERROR;
    }
    synth.desc = *desc;
    synth.flags = HIWORD(flags & CALLBACK_TYPEMASK);
    synth.running_status = 0;
    ZeroMemory(synth.bank_msb, sizeof(synth.bank_msb));
    ZeroMemory(synth.bank_lsb, sizeof(synth.bank_lsb));
    synth.open = TRUE;
    notify(MOM_OPEN, 0);
    return MMSYSERR_NOERROR;
}

static DWORD capabilities(MIDIOUTCAPSW *caps, DWORD_PTR size)
{
    MIDIOUTCAPSW mine = {.wMid = 0xffff, .wPid = 0xffff, .vDriverVersion = 0x0100, .wTechnology = MOD_SWSYNTH,
                         .wVoices = 32, .wNotes = 32, .wChannelMask = 0xffff};

    if (!caps) return MMSYSERR_INVALPARAM;
    lstrcpynW(mine.szPname, DEVICE_NAME, MAXPNAMELEN);
    memcpy(caps, &mine, min(size, sizeof(mine)));
    return MMSYSERR_NOERROR;
}

DWORD WINAPI modMessage(UINT device, UINT msg, DWORD_PTR user, DWORD_PTR param1, DWORD_PTR param2)
{
    MIDIHDR *header = (MIDIHDR *)param1;
    DWORD result = MMSYSERR_NOERROR;

    (void)user;
    if (msg == MODM_GETNUMDEVS) return 1;
    if (msg == DRVM_INIT || msg == DRVM_EXIT || msg == DRVM_ENABLE || msg == DRVM_DISABLE)
        return MMSYSERR_NOERROR;
    if (device) return MMSYSERR_BADDEVICEID;
    EnterCriticalSection(&lock);
    switch (msg)
    {
    case MODM_GETDEVCAPS:
        result = capabilities((MIDIOUTCAPSW *)param1, param2);
        break;
    case MODM_OPEN:
        result = open_device((MIDIOPENDESC *)param1, param2);
        break;
    case MODM_CLOSE:
        if (!synth.open) { result = MMSYSERR_ERROR; break; }
        all_off();
        release();
        synth.open = FALSE;
        notify(MOM_CLOSE, 0);
        break;
    case MODM_DATA:
        if (synth.open) short_message(param1);
        else result = MMSYSERR_ERROR;
        break;
    case MODM_LONGDATA:
        if (!synth.open) { result = MMSYSERR_ERROR; break; }
        if (!header || !(header->dwFlags & MHDR_PREPARED)) { result = MIDIERR_UNPREPARED; break; }
        long_message(header);
        header->dwFlags &= ~MHDR_INQUEUE;
        header->dwFlags |= MHDR_DONE;
        notify(MOM_DONE, (DWORD_PTR)header);
        break;
    case MODM_RESET:
        if (synth.open) all_off();
        break;
    case MODM_PREPARE:
        /* Wine's winmm leaves this to the driver (Windows' does it itself). */
        if (!header || param2 < sizeof(MIDIHDR) - sizeof(header->dwReserved)) { result = MMSYSERR_INVALPARAM; break; }
        header->dwFlags = (header->dwFlags | MHDR_PREPARED) & ~(MHDR_DONE | MHDR_INQUEUE);
        break;
    case MODM_UNPREPARE:
        if (!header) { result = MMSYSERR_INVALPARAM; break; }
        if (header->dwFlags & MHDR_INQUEUE) { result = MIDIERR_STILLPLAYING; break; }
        header->dwFlags &= ~MHDR_PREPARED;
        break;
    default:
        /* No volume. */
        result = MMSYSERR_NOTSUPPORTED;
        break;
    }
    LeaveCriticalSection(&lock);
    return result;
}

LRESULT WINAPI DriverProc(DWORD_PTR id, HDRVR driver, UINT msg, LPARAM param1, LPARAM param2)
{
    (void)id;
    (void)param1;
    (void)param2;
    switch (msg)
    {
    case DRV_LOAD:
    case DRV_FREE:
    case DRV_OPEN:
    case DRV_CLOSE:
    case DRV_ENABLE:
    case DRV_DISABLE:
        return 1;
    case DRV_QUERYCONFIGURE:
    case DRV_CONFIGURE:
        return 0;
    case DRV_INSTALL:
    case DRV_REMOVE:
        return DRV_OK;
    default:
        return DefDriverProc(id, driver, msg, param1, param2);
    }
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        InitializeCriticalSection(&lock);
    }
    return TRUE;
}
