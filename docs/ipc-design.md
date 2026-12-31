# How win4wine's programs should talk to each other

2026-12-30 · Based on win4wine [4e86e4c7](https://github.com/win4wine/win4wine/tree/4e86e4c73dce60da4b653af1defe991abacec8ff) · Drafted and measured with Claude

**Keep files as the way win4wine's programs talk.** They meet every need below, and they are fast enough: a new title on a Linux window reaches its XP frame in 1.4 ms, and one picture on a 60 Hz screen lasts 16.7 ms.

This answers the open question in [issue 165](https://github.com/win4wine/win4wine/issues/165) and the [design.md](design.md) section that invites proposals. It compares approaches only. Bugs in today's code are handled separately.

## Recommendation

- **State, events and pictures:** keep them in files.
- **Window positions:** keep them in files too. If many programs on a slow computer move their own windows, send them through a [FIFO](https://man7.org/linux/man-pages/man7/fifo.7.html) (a named pipe) in a private subfolder.
- **TCP, Unix sockets, X11 messages:** each needs extra development work and gives about the same speed as a FIFO.

**When a FIFO would help:** on emulated slow computers, it saved 17 to 29% of the CPU time in most tests where a program moved its own window. When a user dragged a title bar, it saved 6% at most. Dragging is probably the common case, so files stay.

## What the programs need

| Need | Where it comes from |
| --- | --- |
| Latest state, complete for a late reader | Window list, positions, frames, tray icons |
| Each event exactly once, in order | Keys, clicks, commands such as `minimize` |
| Pictures up to 256 KB | Icons up to 256 × 256 pixels |
| A window manager (WM) that never waits for proxy.exe | The WM serves every window, also while proxy.exe is busy |
| Restart of one side | The supervisor [restarts the WM](../session/supervisor.c) while proxy.exe keeps running |
| Functions that Wine offers to Windows programs | proxy.exe is a Windows program |
| Access for this user only | The directory has mode 0700 |
| Both session types | X11 uses `wm.c`; Wayland uses labwc, which itself starts the supervisor |

## Comparison

"Cost" has two meanings here, so it has two columns: CPU time while the programs run, and development work to build and maintain the approach.

| Approach | CPU time per message | Development work | Who can connect | After one side restarts | Verdict |
| --- | --- | --- | --- | --- | --- |
| Files (today) | 525 µs | None, it exists | This user | State is still in the directory | **Recommended** |
| FIFO in a private subfolder | 275 µs | Small: a reader thread, a rule for a full pipe, a private subfolder | This user | Send the full state again | Second choice, for window positions |
| Inherited socket pair | 330 µs | Medium: new startup code | Only the two programs | The connection survives; send the full state again | Fits the X11 session; hard on Wayland |
| TCP on the same computer | 340 µs | Medium: access checks on both sides, reconnecting | **Every user on the computer** | Reconnect, check again, send the full state again | Fast to run, more work to make safe |
| Unix socket | Could not run | Large: a Wine patch | This user | Reconnect, send the full state again | Wine has to support it first |
| X11 messages | 290 µs | Large: a Wine patch | Every program on the X display | Window properties stay; messages are gone | Best order, most work |
| Shared memory | 260 µs, with a FIFO as wake-up | Medium: locking, plus the wake-up | This user | State is still in the memory file | Useful for pictures only |
| Linux program in between | One more step per message | Large: one more program | Depends on its transport | It could keep the state | Still needs one of the transports above |

## The approaches

### Files

Every writer writes a temporary file and renames it, so a reader always sees a complete file. Linux programs wake up through [inotify](https://man7.org/linux/man-pages/man7/inotify.7.html), and proxy.exe through [ReadDirectoryChangesW](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-readdirectorychangesw).

- **State:** one table per subject, replaced as a whole. A program that starts late reads the tables and is up to date.
- **Events:** commands and clicks get one numbered file each, deleted after use. They wait in the directory while the reader is busy or restarting. Keys for the shell go through one file of their own, `shellkeys.tsv`.
- **Tests:** a test can play one side by writing files, and a person can read them.
- **Price:** about twice the CPU time of a FIFO per message.

### FIFO in a private subfolder

proxy.exe opens the FIFO with the normal Windows file functions, and Wine does the rest. The directory's permissions protect it in the same way as the files.

A pipe carries a stream, so three things need code: a thread that reads it, a rule for a full pipe, and a full copy of the state for each new reader.

**It needs its own subfolder.** On Linux 6.8 (Ubuntu 24.04), each write into a FIFO also wakes the programs that watch its directory. proxy.exe then read all tables at every step, and a window move cost about 70% more CPU time than with files. Linux 6.18 and 7.0 sent no such notice. A private subfolder avoids the problem on all three.

### Inherited socket pair

The supervisor creates two connected sockets. It gives one end to the WM and the other to proxy.exe as standard input and output.

- In a test, the connection survived two killed WMs, because the supervisor kept a copy of the WM's end.
- 279 short messages fit while proxy.exe is stopped. After that, the sender needs a rule.
- A 256 × 256 icon is too big for one message.
- On Wayland, labwc starts the supervisor, so labwc would already be running when the pair is created.

### TCP on the same computer

TCP is fast. A round trip takes 365 µs, and files take 820 µs. Its cost is the work to keep other users out.

In a test, a different user on the same computer connected to the port and sent a `minimize` command. The same user got "Permission denied" on the FIFO, because the directory is private.

A safe version needs:

1. **A check by the WM.** It can ask for a secret that is stored in the private directory. It can also look up the owner of the connection in `/proc/net/tcp`, which took 0.8 ms once per connection. The usual check for Unix sockets, [`SO_PEERCRED`](https://man7.org/linux/man-pages/man7/unix.7.html), returned no user for TCP.
2. **A check by proxy.exe.** When the WM ends, another user can take over its port and wait for proxy.exe there.
3. **A place to publish the port number,** and code to reconnect.

This can all be built. A FIFO gives the same speed, and the directory already protects it.

### Unix socket

This is the usual choice between two Linux programs. Wine 11.0 refuses it in proxy.exe (error 10047), and Wine's own [socket test](https://github.com/wine-mirror/wine/blob/wine-11.0/dlls/ws2_32/tests/sock.c#L14755) marks it as missing. win4wine would have to write and maintain that part of Wine.

### X11 messages

This is the only approach where messages and window moves arrive in one order. With every other approach, a moved frame and its new position travel on separate paths. On a busy computer, this caused 1 extra position command in 600 moves, and the window still ended in the right place.

Wine's X11 driver handles a [fixed list of messages](https://github.com/wine-mirror/wine/blob/wine-11.0/dlls/winex11.drv/event.c#L1706). A message that carries win4wine's data needs a Wine patch. The test used a message from that list as a wake-up without data.

### Shared memory

Both programs map the same file. Small messages gain nothing over a FIFO, because the reader still needs a wake-up. Pictures gain most: a 256 × 256 icon arrives in 0.12 to 0.18 ms, and in about 0.4 ms as a file. Icons change rarely, so users would hardly notice.

## Measurements

All numbers come from win4wine's own Wine 11.0 and programs, release v0.22.0, with the 32-bit proxy.exe.

**One small message.** CPU time covers the Linux program, the Windows program, Wine's server process and, for X11, the X server.

| Transport | Round trip, median | Round trip, 95th percentile | CPU time, one way |
| --- | --- | --- | --- |
| Files | 820 µs | 1,010 µs | 525 µs |
| FIFO | 230 µs | 355 µs | 275 µs |
| Inherited socket pair | 245 µs | 370 µs | 330 µs |
| TCP | 365 µs | 525 µs | 340 µs |
| Shared memory, FIFO as wake-up | 220 µs | 395 µs | 260 µs |
| X11 message without data, answer in the window title | 460 µs | 720 µs | 290 µs |

**The real WM and proxy.exe.** CPU time per step of a moving window, for the WM, proxy.exe and Wine's server process together:

| Case | Files | Window positions through a FIFO | Change |
| --- | --- | --- | --- |
| Window moves itself, 5 windows open | 1.13 ms | 0.93 ms | −18% |
| Window moves itself, 30 windows open | 1.71 ms | 1.50 ms | −12% |
| Window moves itself, ReactOS shell running | 1.24 ms | 1.13 ms | −9% |
| Title bar dragged, 6 windows open | 0.90 ms | 0.94 ms | Within the noise |
| Title bar dragged, 31 windows open | 1.15 ms | 1.17 ms | Within the noise |
| Title bar dragged, ReactOS shell running | 1.43 ms | 1.36 ms | Within the noise |

Most of the time goes to window work inside Wine, which every approach has to do.

**Delay that a user could notice.** Time from a new title on a Linux window to the same title on its XP frame, with files:

| Case | Median | 95th percentile |
| --- | --- | --- |
| Idle computer | 1.4 ms | 1.7 ms |
| ReactOS shell running | 1.6 ms | 2.0 ms |
| One core shared with 3 busy programs | 3.2 ms | 4.2 ms |

**Setup:** Ubuntu 24.04, 4 cores at 2.3 GHz, a virtual X screen, two to four runs per number. The restart and full-socket tests of the socket pair ran on plain Wine 9.0.

### On a slow computer

The emulator QEMU can run a [fixed number of instructions per second](https://qemu.googlesource.com/qemu/+/refs/heads/staging-8.1/docs/devel/tcg-icount.rst). This table shows CPU time per step of a moving window, on an emulated x86 computer with one core:

| Speed | Case | Files | FIFO in its own subfolder | Change |
| --- | --- | --- | --- | --- |
| 1,000 million instructions a second | Window moves itself, 5 windows open | 1.73 ms | 1.42 ms | −18% |
|  | Window moves itself, 30 windows open | 4.78 ms | 3.38 ms | −29% |
|  | Title bar dragged, 6 windows open | 1.33 ms | 1.26 ms | −6% |
| 250 million | Window moves itself, 5 windows open | 7.4 ms | 5.2 ms | −29% |
|  | Window moves itself, 30 windows open | 15.8 ms | 13.2 ms | −17% |
|  | Title bar dragged, 6 windows open | 5.5 ms | 5.3 ms | −4% |
| 125 million | Window moves itself, 5 windows open | 14.4 ms | 10.7 ms | −26% |
|  | Title bar dragged, 6 windows open | 9.8 ms | 10.0 ms | Within the noise |

With files, a new title reached its XP frame in 2.2 ms, 7.4 ms and 15.5 ms at these three speeds. The FIFO doesn't carry titles.

**How to read the speeds:** [architecture.md](architecture.md) says that `wm.c` uses at most 1 ms per step of a drag on an Atom N550. Here it used 0.35 ms at the first speed and 1.34 ms at the second, so an N550 probably sits between them (an estimate).

**What the emulator leaves out:** every instruction takes the same time, so slow memory and caches don't count. Compare files with the FIFO inside one row. A real slow computer will show other absolute numbers.

### On ARM64 with Box64

win4wine's Wine is built for x86, so an ARM64 computer runs it through [Box64](https://github.com/ptitSeb/box64), which translates its instructions. This test ran the native ARM64 WM and the x86 proxy.exe (Box64 0.3.8) on an ARM64 computer emulated by QEMU, with 5 or 6 windows open:

| Case | Files | FIFO in its own subfolder | Change |
| --- | --- | --- | --- |
| Window moves itself 8 times a second | 62 ms | 51 ms | −18% |
| Window moves itself 60 times a second | 27.7 ms | 27.6 ms | None |
| Title bar dragged, 8 steps a second | 52 ms | 52 ms | None |

At 60 steps a second, proxy.exe couldn't keep up. It skipped most positions and showed the newest one, with both transports.

This is the slowest computer in the study, because the emulator and Box64 each translate the code. QEMU ran at its own speed here, since the fixed speed didn't work together with Box64. The absolute numbers say nothing about real ARM64 devices.

## Still untested

| What | Why | Could it change the recommendation? |
| --- | --- | --- |
| A real slow computer, and a real ARM64 device with [Box64](https://github.com/ptitSeb/box64) | Both were emulated here | Unlikely: a title bar drag gained at most 6% on every emulated computer |
| The Wayland session | The test computer could not download the sources of the patched labwc | Unlikely: labwc uses the same files with the same proxy.exe |
| X11 messages that carry data | They need a patched build of Wine | Unlikely: the version without data used about as much CPU time as a FIFO |
| The original XP shell | It needs Microsoft's files; the ReactOS shell took its place | Unlikely: the ReactOS shell gave the same picture |

The Linux program in between was compared by reasoning alone.
