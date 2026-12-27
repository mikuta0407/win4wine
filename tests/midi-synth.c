/* MIDI through a software synth (Wine patch winmm-drivers32-midi).
 *
 * Lists the MIDI output devices, looks for a software synth (MOD_SWSYNTH: on
 * XP "Microsoft GS Wavetable SW Synth", here the driver swsynth.dll that
 * winmm loads from Drivers32), opens it and plays a chord, a GS variation
 * program, a drum and a SysEx (GS reset), and does the same through the MIDI
 * Mapper. Prints PASS or FAIL per check; runs on a real XP too.
 *
 *   midi-synth-test.exe           the checks
 *   midi-synth-test.exe --hold N  plays the chord for N seconds (to listen)
 */
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void play(HMIDIOUT out, int hold)
{
    static BYTE reset[] = {0xf0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7f, 0x00, 0x41, 0xf7};
    MIDIHDR header = {.lpData = (char *)reset, .dwBufferLength = sizeof(reset)};
    int note;

    check(midiOutPrepareHeader(out, &header, sizeof(header)) == MMSYSERR_NOERROR, "  prepare a SysEx");
    if (midiOutLongMsg(out, &header, sizeof(header)) == MMSYSERR_NOERROR)
    {
        DWORD start = GetTickCount();
        while (!(header.dwFlags & MHDR_DONE) && GetTickCount() - start < 2000) Sleep(10);
        check(header.dwFlags & MHDR_DONE, "  SysEx (GS reset) done");
    }
    else
        check(0, "  SysEx (GS reset)");
    midiOutUnprepareHeader(out, &header, sizeof(header));
    check(midiOutShortMsg(out, 0x0000c0) == MMSYSERR_NOERROR, "  program change: piano");
    for (note = 60; note <= 67; note += note == 60 ? 4 : 3)
        check(midiOutShortMsg(out, 0x640090 | (note << 8)) == MMSYSERR_NOERROR, "  note on");
    Sleep(hold);
    for (note = 60; note <= 67; note += note == 60 ? 4 : 3) midiOutShortMsg(out, 0x000080 | (note << 8));
    /* Bank 8, program 4: a GS variation (Detuned EP 1). */
    midiOutShortMsg(out, 0x0800b0);
    check(midiOutShortMsg(out, 0x0004c0) == MMSYSERR_NOERROR, "  program change: a GS variation");
    midiOutShortMsg(out, 0x7f4890);
    Sleep(hold / 2);
    midiOutShortMsg(out, 0x004880);
    check(midiOutShortMsg(out, 0x7f2499) == MMSYSERR_NOERROR, "  a drum on channel 10");
    Sleep(hold / 2);
    check(midiOutReset(out) == MMSYSERR_NOERROR, "  reset");
}

int main(int argc, char **argv)
{
    UINT count = midiOutGetNumDevs(), i, synth = (UINT)-1;
    int hold = argc > 2 && !strcmp(argv[1], "--hold") ? atoi(argv[2]) * 1000 : 300;
    HMIDIOUT out;
    MIDIOUTCAPSA caps;

    printf("%u MIDI output devices\n", count);
    for (i = 0; i < count; i++)
    {
        if (midiOutGetDevCapsA(i, &caps, sizeof(caps))) continue;
        printf("  %u: %s (technology %u, voices %u)\n", i, caps.szPname, caps.wTechnology, caps.wVoices);
        if (caps.wTechnology == MOD_SWSYNTH && synth == (UINT)-1) synth = i;
    }
    check(synth != (UINT)-1, "a software synth is listed");
    if (synth != (UINT)-1)
    {
        DWORD start = GetTickCount();
        MMRESULT result = midiOutOpen(&out, synth, 0, 0, CALLBACK_NULL);
        printf("  opened in %lu ms\n", GetTickCount() - start);
        check(result == MMSYSERR_NOERROR, "open the software synth");
        if (result == MMSYSERR_NOERROR)
        {
            play(out, hold);
            check(midiOutClose(out) == MMSYSERR_NOERROR, "close the software synth");
        }
    }
    if (midiOutGetDevCapsA(MIDI_MAPPER, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
        printf("MIDI Mapper: %s\n", caps.szPname);
    if (midiOutOpen(&out, MIDI_MAPPER, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
    {
        check(1, "open the MIDI Mapper");
        play(out, hold);
        midiOutClose(out);
    }
    else
        check(0, "open the MIDI Mapper");
    printf("%s\n", failures ? "FAIL" : "PASS");
    return failures != 0;
}
