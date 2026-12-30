# Installation

[日本語](../../INSTALL.md) · **English**

> [!WARNING]
> - Obtain the Windows XP (and Windows Vista, Windows 7, Windows 8, Windows 8.1, Windows 10, Windows 2000 and older Windows) ISO yourself, and use this at your own risk (see [Caution in the README](README.en.md#caution)).
> - This is an experimental project. It has only been tested on **freshly installed Debian 13 and 12, Ubuntu 24.04 and 26.04, Fedora 45 and Arch Linux** set up with `scripts/setup.sh`;
>   installing it on a system already in use has not been tried. The script installs packages and may change LightDM's
>   settings (see "2. What the script does"). A virtual machine or a spare machine is recommended.

## Requirements

- A machine (real or virtual) with one of these distributions. No desktop environment is needed.
  Mainly tested on **Debian 13 (trixie) amd64**; on the others, every shell's install, logon, Start menu and starting
  applications have been tested (2026-12, virtual machines).
  - Debian 13
  - Debian 12: the released Wine needs glibc 2.38 or newer, so `scripts/setup.sh` builds Wine there (about 20 minutes on 4 cores).
    For the Wayland session, newer wayland, libdrm and libseat than the system's are built into labwc. On QEMU's standard VGA
    (bochs), the 6.1 kernel cannot open the Wayland session (tested with bookworm-backports' 6.12).
  - Ubuntu 24.04 and 26.04
  - Fedora 45: packages come from dnf. Image-based systems such as Silverblue are not supported.
  - Arch Linux and its derivatives (CachyOS, ...): packages come from pacman.

  On Arch Linux and Fedora the display manager in use stays unless `--greeter` is given. The checkout path must not contain spaces.
  For an ARM64 machine, see "ARM64 machines (Box64, experimental)" below.
- A **Windows XP Professional SP3 (x86) ISO** (or an XP Windows directory), **Japanese or English**; which one is
  detected from the ISO.
- Network access (packages and the Wine source) and **about 40 GB of free space** (Wine's source and build).
- A user who can use sudo.
- **Recommended: the home folder on ext4 with the `ea_inode` feature.** Without it a folder's Windows access list (DACL) can
  be longer than an extended attribute holds (about 4 KB), and then the lists that the Sharing tab's "private" and the
  shares' rights need are not kept. `scripts/setup.sh` warns when the feature is missing. Check it with
  `sudo dumpe2fs -h /dev/DEVICE | grep ea_inode` (the device of `findmnt -T ~`). Make the file system with
  `mkfs.ext4 -O ea_inode`, or add it to an existing one, after a backup and with the file system unmounted (the root file
  system from a live system), with `sudo tune2fs -O ea_inode /dev/DEVICE` and then `sudo e2fsck -f /dev/DEVICE`. Without
  it everything else works, with shorter lists.

## 1. Set everything up

Run it as the user who will use the XP shell (not as root). It uses sudo for packages and system files.
`--branch` picks the release tag to install (`v0.20.0` is the latest release; the list is on the
[Releases](https://github.com/mikuta0407/win4wine/releases) page). master is work in progress and may not work
(`setup.sh` warns about it).

```sh
git clone --branch v0.20.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter
```

| Option | Meaning |
|---|---|
| `--media PATH` | the XP ISO or Windows directory (required); with `--shell win7`, a Windows 7 SP1 x64 ISO; with `--shell vista`, a Windows Vista SP2 x64 ISO; with `--shell win8`, a Windows 8 (8.0) x64 ISO; with `--shell win81`, a Windows 8.1 x64 ISO; with `--shell win10`, a Windows 10 Enterprise 2015 LTSB x64 ISO; with `--shell win1507`, a Windows 10 version 1507 (Home, Pro) x64 ISO; with `--shell win2k`, a Windows 2000 SP4 ISO; with `--shell nt4`, a Windows NT Workstation 4.0 ISO; with `--shell nt351`, a Windows NT Workstation 3.51 ISO; with `--shell winme`, `win98` or `win95`, that Windows' ISO; with `--shell wfw311`, a Windows for Workgroups 3.11 ISO or folder; with `--shell win211` or `win101`, a 7z, zip or folder with the disks' images |
| `--greeter` | make the login screen XP's Welcome screen (LightDM becomes the display manager) |
| `--no-greeter` | keep the current login screen (default); only XP's cursors are installed |
| `--theme luna\|classic` | `luna` (default: XP's "Windows XP" theme, the XP-style Start menu, the Bliss wallpaper) or `classic` (XP's "Windows Classic" theme, the classic Start menu, no wallpaper). For the Windows 7 and Windows Vista shells: `basic` (default), `aero` (Aero's glass) or `classic` ("Windows Classic") |
| `--dpi N` | the screen's DPI (XP's "DPI setting"): 96 (normal), 120 (large) or any value from 19 to 480; for the XP shell, the Linux applications in its session and the Welcome screen |
| `--wayland` | also install the Wayland session "XP Shell (Wine, Wayland)" (builds labwc and wlroots): a scale per monitor, scales such as 125% or 150%, XP frames for Wayland applications; with `--greeter` it becomes the Welcome screen's default session. **Even more experimental than the X11 session** (tested less, with known limits; [docs/wayland.md](../../docs/wayland.md)) |
| `--wine-install DIR` | use a Wine built on another Debian 13 machine (a copy of its `.local/wine-install`) instead of building it here |
| `--build-wine` | build Wine here even from a release's tag, instead of downloading the release's build |
| `--box64-libs DIR` | on ARM64, x86-64 libraries for Box64 (see "ARM64 machines" below) |
| `--jobs N` | parallel jobs for the Wine build (default: the number of CPUs) |
| `--no-shadowfb` | on a virtual machine, leave the way X draws as it is (step 8 of "2. What the script does") |
| `--shell reactos` | set up ReactOS's shell instead of XP's (no `--media`; see "The ReactOS shell" below) |
| `--shell win7` | set up Windows 7's shell (experimental); `--media` is a Windows 7 ISO (see "The Windows 7 shell" below) |
| `--shell vista` | set up Windows Vista's shell (experimental); `--media` is a Windows Vista ISO (see "The Windows Vista shell" below) |
| `--shell win8` | set up Windows 8's desktop (experimental); `--media` is a Windows 8 ISO (see "The Windows 8, 8.1 and 10 desktops" below) |
| `--shell win81` | set up Windows 8.1's desktop (experimental); `--media` is a Windows 8.1 ISO (see the same section) |
| `--shell win10` | set up Windows 10's desktop (experimental); `--media` is a Windows 10 Enterprise 2015 LTSB ISO (see the same section) |
| `--shell win1507` | set up the desktop of Windows 10 version 1507 (Home, Pro) with its Calculator, Alarms and Voice Recorder (experimental); `--media` is its ISO (see the same section) |
| `--shell win2k` | set up Windows 2000's shell; `--media` is a Windows 2000 ISO (see "The Windows 2000 shell" below) |
| `--shell nt4` | set up Windows NT 4.0's shell (experimental); `--media` is a Windows NT Workstation 4.0 ISO (see "The Windows NT 4.0 shell" below) |
| `--shell nt351` | set up Windows NT 3.51's shell (experimental); `--media` is a Windows NT Workstation 3.51 ISO (see "The Windows NT 3.51 shell" below) |
| `--shell winme`, `win98`, `win95` | set up Windows Me's, 98's or 95's shell (experimental; see "The Windows Me, 98 and 95 shells" below) |
| `--shell wfw311`, `win211`, `win101` | set up the shell of Windows for Workgroups 3.11, 2.11 or 1.01 (experimental; see "The Windows 3.11, 2.11 and 1.01 shells" below) |
| `--lang ja\|en` | the ReactOS shell's language (default: `ja` if the current locale is Japanese, else `en`) |

If it fails, just run it again: finished steps are skipped. Everything it builds stays in `.local/` of this checkout.

## 2. What the script does

1. Installs packages (Wine's build dependencies, Xorg, fcitx5 + Mozc, …), and LightDM if there is no display manager.
2. Sets up Wine (`.local/wine-install`). From a release's tag it downloads the Wine and w4w built for that release, checked against the release's SHA256SUMS: Wine for x86_64 (run under Box64 on ARM64, see "ARM64
   machines" below) or i386 (untested). Elsewhere (master, for example) it fetches
   Wine 11.0, applies the patches and builds it (about 90 minutes on 4 cores; log in `.local/wine-build.log`). While it builds, only the step, the number and share of files compiled, an estimate of the time left and the last few lines of output are shown.
3. Builds the bridge (the WM, the tray bridge and the proxy windows). The WM (`bridge-wm/wm.c`) and the tray bridge
   (`bridge-wm/tray.c`) need gcc and the headers of libxcb, GLib and GdkPixbuf (setup.sh installs them); the setup stops
   if they do not build.
4. Extracts only the needed files from the ISO (`.local/assets`), and finds out the XP's language (Japanese or English).
5. Generates the locale of that language (`ja_JP.UTF-8` or `en_US.UTF-8`).
6. Creates the XP prefix (`.local/prefix`), with that XP's fonts and settings (see "English XP" below).
7. Writes `~/.config/win4wine/session.json` and registers the session "XP Shell (Wine, X11)".
8. On a virtual machine whose virtual graphics card is slow to read back from (QEMU's standard VGA, Hyper-V, VirtualBox's
   VBoxVGA and VBoxSVGA), makes X draw in memory first (`/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf`, modesetting's
   ShadowFB). Moving windows then costs the X server about half or less. It applies to every X session of the machine.
   `--no-shadowfb` skips it; virtio-gpu and VMware's virtual cards are left as they are.
9. With `--greeter`, installs XP's Welcome screen, and the PAM file the XP shell's lock screen uses
   (`/etc/pam.d/win4wine-lock`).
10. With `--wayland`, builds labwc and wlroots with their patches (`.local/labwc-install`; log in `.local/labwc-build.log`)
   and registers the session "XP Shell (Wine, Wayland)" too.
11. Last, it updates the prefixes of all the desktops you have set up (one in use is updated at its next logon). It can be run from a terminal inside a session.

For USB sticks, network drives and sharing, user accounts and printers (features from LunaticOS) it also changes the
machine's settings:

- **Samba (XP shell)**: when the package is installed, `smbd` and `nmbd` are stopped and kept from starting at boot (the session runs
  them while something is shared). `.local/bridge/samba-setup` (`session/samba-setup.c`) turns off `[homes]`, `[printers]` and `[print$]` in
  `/etc/samba/smb.conf` and lets visitors in as `win4wine-net`, a system account without a login that it makes when missing
  (the file as it was is kept as `smb.conf.win4wine-orig`), and a
  polkit rule (`/etc/polkit-1/rules.d/50-win4wine-samba.rules`) lets this user start and stop `smbd` and `nmbd`. The
  user joins the group that shares need (`sambashare` on Debian, `usershares` on Fedora; from the next login). On Fedora,
  SELinux's `samba_enable_home_dirs` is turned on (for folders in the home folder). Arch Linux has no `smb.conf`: sharing is off there.
- **User accounts (XP shell)**: a root helper (`/usr/local/libexec/win4wine-account`) through which XP's User Accounts changes Linux
  accounts, and a polkit action that runs it only after an administrator's password
  (`/usr/share/polkit-1/actions/org.win4wine.account.policy`; `.local/bridge/account-setup` of `session/account-setup.c`). The accounts made are for
  sharing and stay off the login screen.
- **Printers**: CUPS is enabled and the user joins the printer administrators' group (`lpadmin` on Debian, `sys` on Arch
  Linux and Fedora). Without a printer, a "PDF" printer that makes PDF files is added and made the default. Printers are added with
  Linux's Print Settings (`system-config-printer`); XP's Add Printer is hidden, as Windows drivers cannot print here.

## English XP

Give an English XP SP3 ISO to `--media` and the setup follows English XP; the options are the same.

- The locale is `en_US.UTF-8`. Japanese input (fcitx5) is not set up (`session.json` gets no `input_method`).
- The fonts are English XP's: with Luna, Trebuchet MS in title bars and Tahoma 8 pt elsewhere, Franklin Gothic Medium for
  the Start button and the user name in the Start menu; with the classic theme, Tahoma 8 pt. Linux applications get Tahoma.
- The command prompt uses the raster font Terminal (8×12), as on English XP.
- The Welcome screen has English XP's text and fonts (Arial, Tahoma, Franklin Gothic Medium).
- The font files come from the ISO (Franklin Gothic, Arial bold and italic, Microsoft Sans Serif and Terminal of the English ISO).
- Mixing Japanese and English XP on one machine is not intended. There is one Welcome screen per machine: the last one set
  up with `--greeter`.
- XP in languages other than Japanese and English is set up the same way as English XP (with the locale `en_US.UTF-8`).
  It has not been tested at all, so `setup.sh` warns (and goes on).

To switch from Japanese to English XP (or back), move the extracted files and the prefix away and run `setup.sh` again with
the other ISO: `setup.sh` does not make them again while they exist. The Wine build is reused, and `setup.sh` updates the
locale and the input method in `session.json`. Log off, and on the text console (Ctrl+Alt+F2) or over SSH:

```sh
cd ~/win4wine
mv .local/assets .local/assets-ja
mv .local/prefix .local/prefix-ja
scripts/setup.sh --media /path/to/English-XP.iso --greeter
```

Once it works, you can delete the `-ja` folders.

## The ReactOS shell

Without an XP ISO, set up ReactOS's shell (classic look):

```sh
scripts/setup.sh --shell reactos --lang en
```

- It downloads the ReactOS 0.4.16 release (about 200 MB) from GitHub, checks its SHA-256 and extracts only the shell's files into
  `.local/assets-reactos`; the zip stays in `.local/dl`.
- The prefix is `.local/prefix-reactos`, the settings `~/.config/win4wine/reactos-session.json` and the session
  "**ReactOS Shell (Wine, X11)**". The XP shell's settings and session are left alone, so both can be set up (Wine and the bridge are shared).
- With `--greeter`, the login screen becomes ReactOS's logon screen.
- `--theme` is `classic` (the default, a Windows 2000-like classic look) or one of ReactOS's themes, `lautus`, `lunar` or
  `mizu`; run setup.sh again with `--theme` to change it later.
- With `--wayland`, the Wayland session "ReactOS Shell (Wine, Wayland)" is installed too (even more experimental than X11).
- Details: [docs/reactos.md](../../docs/reactos.md) (Japanese).

## The Windows 7 shell (experimental)

With a Windows 7 SP1 x64 ISO, Windows 7's shell (the Windows 7 Basic look) can be set up:

```sh
scripts/setup.sh --shell win7 --media /path/to/Windows7SP1x64.iso
```

- Only the shell's files and the MUI files of the ISO's language are extracted from its `sources/install.wim` into
  `.local/assets-win7` (the Professional edition's image, else the last one). The ISO decides the language.
- The prefix is `.local/prefix-win7`, the settings `~/.config/win4wine/win7-session.json` and the session
  "**Windows 7 Shell (Wine, X11)**". It can be set up beside the XP and ReactOS shells (they share Wine and the bridge).
- Windows 7's Aero cursors are installed; with `--greeter` the login screen is Windows 7's logon screen too.
- With `--wayland`, the Wayland session "Windows 7 Shell (Wine, Wayland)" is installed too (even more experimental than X11;
  [docs/wayland.md](../../docs/wayland.md)).
- The default is the Aero look: window frames, a taskbar and a Start menu of glass that blurs what is behind it, and
  shadows. Personalization in the Control Panel switches to Windows 7 Basic, Windows Classic or another Aero theme at any
  time, at once. `--theme basic` or `--theme classic` sets it up with that look to start with. `--dpi` is available too.
- Only the X11 session has glass; the Wayland session stays with Basic, and so do the frames of windows that draw
  with OpenGL or Direct3D.
- Tested with Japanese Windows 7 Professional SP1. English was tried with that media's strings (MUI) replaced by those of the English language pack (KB2483139); English installation media itself has not been tried yet. The language follows the media, and English Windows 7 is set up with the English locale (`en_US.UTF-8`). Details: [docs/windows7.md](../../docs/windows7.md) (Japanese).

## The Windows Vista shell (experimental)

With a Windows Vista SP2 x64 ISO, Windows Vista's shell (with its Aero look) can be set up:

```sh
scripts/setup.sh --shell vista --media /path/to/WindowsVistaSP2x64.iso
```

- It works as the Windows 7 shell does, with the same `--greeter`, `--wayland`, `--theme aero|basic|classic` and `--dpi`.
- The files are in `.local/assets-vista`, the prefix is `.local/prefix-vista`, the settings
  `~/.config/win4wine/vista-session.json` and the session "**Windows Vista Shell (Wine, X11)**". It can be set up beside
  the other shells.
- Tested with English Windows Vista Ultimate SP2 only.

## The Windows 8, 8.1 and 10 desktops (experimental)

With a Windows 8 (8.0), Windows 8.1 or Windows 10 Enterprise 2015 LTSB x64 ISO, its desktop can be set up:

```sh
scripts/setup.sh --shell win8 --media /path/to/Windows8x64.iso
scripts/setup.sh --shell win81 --media /path/to/Windows8.1x64.iso
scripts/setup.sh --shell win10 --media /path/to/Windows10LTSB2015x64.iso
scripts/setup.sh --shell win1507 --media /path/to/Win10_1507_x64.iso
```

- The taskbar, the desktop and File Explorer with its ribbon are Windows 8's own, and the flat frames and colours are
  drawn from Windows 8's theme.
- **In Windows 8.0 the Start screen, the charms, search and app switching are Windows 8's own too.** Of Microsoft's apps, PC
  settings ("Change PC settings" in the Settings charm) and Reader (PDF; in "All apps" and in search) work. The other apps
  are not set up. Apps run without Windows' sandbox, so they can do as much as any other program. A double click on a PDF does
  not open Reader.
- **In Windows 8.1 they are Windows 8.1's own as well**, with Start's tiles (pinning, sizes), two apps side by side, Win+Tab
  and Alt+Tab. The apps that work are PC settings, Calculator, Alarms, Sound Recorder and Reader. Those written in HTML
  (Mail, Weather, ...) and the Store are not set up. When Sound Recorder first uses the microphone you are asked once if
  it may (PC settings, Privacy changes the answer). Alarms ring only while you are logged in. Search sends nothing to
  Bing ("Use Bing to search online" is turned off).
- **In Windows 10 the Start menu, Task View, the action center, the clock, the volume panel and the Settings app are Windows
  10's own**, with Start's tiles and "All apps", which lists Linux programs in folders too. The search box and the network icon
  open panels of win4wine's: Cortana is not on the LTSB disc, and Windows' list of networks needs its own Wi-Fi service. Some
  pages of Settings stay empty. Version 1507 also has its Calculator, Alarms & Clock and Voice Recorder, with the messages of
  alarms and timers (while you are logged in). There are no other Store apps.
- X11 session only (no `--wayland`), and no `--theme` or `--greeter` (Windows 8's logon screen).
- The files are in `.local/assets-win8`, the prefix is `.local/prefix-win8`, the settings
  `~/.config/win4wine/win8-session.json` and the session "**Windows 8 Shell (Wine, X11)**". For
  Windows 8.1 the names have `win81` and the session is "**Windows 8.1 Shell (Wine, X11)**"; for
  Windows 10, `win10` and "**Windows 10 Shell (Wine, X11)**", and for its version 1507 `win1507` and "**Windows 10 1507 Shell (Wine, X11)**". They can be set up beside each other and the other shells.
- The Personalization page is not available, and "Set as desktop background" in File Explorer goes back to the
  previous picture: Windows 8's shell checks Windows' activation, which Wine does not have. win4wine does not work
  around that check.
- **Windows 8.1 and 10 have no wallpaper.** Without that activation their shells remove even the wallpaper that comes with them. The
  background is a plain blue; `Background` in `HKCU\Control Panel\Colors` changes the color. The edition's name, such as
  "Windows 8.1 Pro", stands in the bottom right corner.
- Extracting Windows 10 needs about 3 GB of free space for the unpacked `install.wim`. A desktop of Windows 10 that was set up
  before its Start menu worked gets it when `scripts/setup.sh --shell win10 --media ...` is run again.
- Tested with English Windows 8 (build 9200), Windows 8.1 with Update (build 9600), Windows 10 Enterprise 2015 LTSB
  and Windows 10 Pro version 1507 (both build 10240) only. Other editions of Windows 10 were not tried.

## The Windows 2000 shell

With a Windows 2000 Professional SP4 ISO (with SP4 integrated), Windows 2000's shell can be set up:

```sh
scripts/setup.sh --shell win2k --media /path/to/Windows2000SP4.iso
```

- Only the files the shell uses are extracted from the ISO's `I386` into `.local/assets-win2k`. The media decides the language
  (Japanese and English). Media with an unofficial extended kernel integrated do not work ("メディア" in
  [docs/win2k.md](../../docs/win2k.md)).
- The prefix is `.local/prefix-win2k`, the settings `~/.config/win4wine/win2k-session.json` and the session
  "**Windows 2000 Shell (Wine, X11)**". It can be set up beside the other shells (they share Wine and the bridge).
- Windows 2000's cursors are installed; with `--greeter` the login screen is Windows 2000's logon screen too.
- With `--wayland`, the Wayland session "Windows 2000 Shell (Wine, Wayland)" is installed too (even more experimental than X11).
  `--dpi` is available; `--theme` is not (Windows 2000's Appearance tab changes the look).
- Based on yuyukkuri's PR #14. What works and the limits: [docs/win2k.md](../../docs/win2k.md) (Japanese).

## The Windows NT 4.0 shell

With the ISO of a Windows NT Workstation 4.0 CD (x86, English), Windows NT 4.0's shell can be set up (experimental):

```bash
scripts/setup.sh --shell nt4 --media /path/to/nt4.iso
```

- Only the files the shell uses are extracted from the CD's `I386` into `.local/assets-nt4`. English media only.
- The prefix is `.local/prefix-nt4`, the settings `~/.config/win4wine/nt4-session.json` and the session
  "**Windows NT 4.0 Shell (Wine, X11)**". It can be set up beside the other shells (they share Wine and the bridge).
- X11 only, without `--greeter`, `--theme` and `--wayland`; `--dpi` is available.
- Limits: Help topics open in Wine's viewer, without the contents list. Dial-Up Networking, the Clipbook, User Manager,
  Event Viewer, Performance Monitor, Backup and Disk Administrator need Windows' own services and are left out. Programs see
  "Service Pack 6a", Wine's Windows NT 4.0, whatever the CD has.
- More: [docs/nt4.md](../../docs/nt4.md) (Japanese).

## The Windows NT 3.51 shell

With the ISO of a Windows NT Workstation 3.51 CD (x86, English), its Program Manager desktop can be set up (experimental):

```bash
scripts/setup.sh --shell nt351 --media /path/to/nt351.iso
```

- Only the files the shell uses are extracted from the CD's `I386` into `.local/assets-nt351`. English media only.
- The prefix is `.local/prefix-nt351`, the settings `~/.config/win4wine/nt351-session.json` and the session
  "**Windows NT 3.51 Shell (Wine, X11)**". It can be set up beside the other shells.
- X11 only, without `--greeter`, `--theme` and `--wayland`; `--dpi` is available.
- Double-click the desktop or press **Ctrl+Esc** for the Task List; folders open in File Manager.
- Limits: Write and the Help viewer are Wine's. User Manager, Event Viewer, Performance Monitor, Backup, Disk Administrator and
  Mail need Windows' own services and are left out. Tested with the checked (debug) build 1057 only.
- More: [docs/nt351.md](../../docs/nt351.md) (Japanese).

## The Windows Me, 98 and 95 shells

With the ISO of a Windows Me, 98 Second Edition or 95 CD (English), its shell can be set up (experimental):

```bash
scripts/setup.sh --shell win98 --media /path/to/win98.iso
```

- Only the files the shell uses are extracted, by the CD's own Setup INFs, into `.local/assets-win98` (`winme`, `win95`).
- The prefix is `.local/prefix-win98`, the settings `~/.config/win4wine/win98-session.json` and the session
  "**Windows 98 Shell (Wine, X11)**". It can be set up beside the other shells.
- X11 only, without `--greeter`, `--theme` and `--wayland`; `--dpi` is available.
- Their 16-bit parts run on the processor itself, without an emulator. DOS programs do not run.
- More: [docs/win9x.md](../../docs/win9x.md) (Japanese).

## The Windows 3.11, 2.11 and 1.01 shells

With the disks of Windows for Workgroups 3.11, Windows/386 2.11 or Windows 1.01 (English), the desktop of Program Manager or of
the MS-DOS Executive can be set up (experimental):

```bash
scripts/setup.sh --shell wfw311 --media /path/to/wfw311.iso
scripts/setup.sh --shell win211 --media /path/to/win211.7z
scripts/setup.sh --shell win101 --media /path/to/win101.img
```

- 3.11 is an ISO, or a folder with the files of all disks; 2.11 and 1.01 are a 7z, a zip or a folder with the disks' images. For
  1.01 one image of a disk with Windows installed on it will do too.
- The prefix is `.local/prefix-NAME` and the settings `~/.config/win4wine/NAME-session.json` (NAME is `wfw311`, `win211` or `win101`).
- X11 only, without `--greeter`, `--theme` and `--wayland`.
- In Windows 1.01's session the windows are tiled, as there: Linux programs' too.
- More: [docs/windows1-3.md](../../docs/windows1-3.md) (Japanese).

## ARM64 machines (Box64, experimental)

On ARM64 Linux, the Wine built for x86-64 runs under [Box64](https://github.com/ptitSeb/box64).
labwc (`wayland/build.sh`) and `w4w` (Go, `w4w/build.sh`) are the ARM64 machine's own.

- Tested on an AYN Thor (Snapdragon 8 Gen 2) running a Fedora 44 based OS, with Box64 0.4.5, the Wayland session, and the
  ReactOS, English XP and English Windows 7 shells (this repository at 45d7286). `setup.sh` was not used: the prefixes were
  made with `prefix/create.py`, `prefix/reactos.py` and `prefix/win7.py`, and a launcher of its own ran `session/supervisor.py`.
  labwc was built for ARM64 with `wayland/build.sh`'s versions, patches and options. `setup.sh` on ARM64 Debian 13 is untested.
- Under FEX, a prefix made with the same Wine lacked its 32-bit DLLs (`syswow64`), and the 32-bit shells did not run
  ([docs/history/investigations.md](../../docs/history/investigations.md), Japanese).

From a release's tag, `setup.sh` downloads the release's x86-64 Wine, makes a directory that runs it under Box64
(`.local/wine-box64`) and uses that (untested). Install Box64 (step 3 below) and give the x86-64 libraries (step 2) with
`--box64-libs`:

```sh
scripts/setup.sh --shell reactos --box64-libs /path/to/debian/usr/lib/x86_64-linux-gnu
```

To set it up by hand:

1. Build Wine on an x86-64 Debian 13 machine (or in `scripts/debian.sh`'s chroot there): `./wine/build.sh`, or unpack a
   release's `win4wine-wine-…-linux-amd64.tar.xz`.
2. Copy its `.local/wine-install` and that x86-64 Debian 13 file system (for the chroot, `.local/debian`) to the ARM64
   machine. Box64 loads from it the libraries it does not replace with its native ARM64 ones (`libgcc_s.so.1`, ...).
3. Install Box64 ([Box64's build guide](https://github.com/ptitSeb/box64/blob/main/docs/COMPILE.md)).
4. Make a directory that runs this Wine under Box64:

   ```sh
   scripts/box64-wine.sh /path/to/wine-install .local/wine-box64 \
       --libs /path/to/debian/usr/lib/x86_64-linux-gnu
   ```

5. Use it as the Wine: with `setup.sh`, `--wine-install .local/wine-box64` (untested on ARM64 Debian 13); for a manual
   installation ([docs/development.md](../../docs/development.md), Japanese), give
   `.local/wine-box64/bin/wine` to session.json's `wine` and to the prefix tools' `--wine`.

- `.local/wine-box64/bin/wine` and `wineserver` are small scripts that run Wine's own programs under Box64. They cannot be
  links: the session follows links and would run the x86-64 Wine directly, which fails. `lib/` and `share/` link to Wine's.
- The shell starts more slowly under Box64; on the Thor, session.json's `readiness_timeout` was set to 90.

## 3. Log in

Restart the display manager (or reboot).

- With `--greeter`: choose your user on XP's Welcome screen and type the password.
- Otherwise: choose the session "**XP Shell (Wine, X11)**" (with `--wayland`, also "**XP Shell (Wine, Wayland)**") on the login screen.

## Usage

| To | Do |
|---|---|
| toggle Japanese input | Ctrl+Space or Zenkaku/Hankaku, or click the icon in the notification area |
| start a Linux application | Start → All Programs (names end in "(Linux)") |
| install a Windows application | `wine setup.exe` in a terminal; the session's `PATH` starts with this Wine |
| start a Windows application from outside the session (ssh, another desktop) | `win4wine-wine setup.exe` (`~/.local/bin`): it runs with the session's prefix, Wine and settings, and looks as in the session. With more than one shell set up, choose with `--shell xp`, `reactos` or `win7`. Plain `wine` uses `~/.wine` and Wine's own look |
| open the Start menu | the Windows key, Ctrl+Esc |
| Run / Explorer | Win+R / Win+E |
| log off or shut down | Start → Log Off / Turn Off Computer |

## Settings (`~/.config/win4wine/session.json`)

| Key | Default | Meaning |
|---|---|---|
| `wine`, `prefix` | (written by setup.sh) | absolute paths of the Wine and prefix to use |
| `locale` | `ja_JP.UTF-8` (`en_US.UTF-8` for English XP) | the session's locale |
| `input_method` | `fcitx5` (none for English XP) | the input method; leave it out to start none |
| `linux_font` | `MS UI Gothic` (`Tahoma` for English XP and for the ReactOS and Windows 7 shells in English) | font of Linux applications; `null` leaves it alone |
| `linux_menu` | `true` | list Linux applications in the Start menu |
| `welcome_screen` | `true` | show XP's screens after login and while logging off (Windows 7's "Welcome", "Logging off" and so on for the Windows 7 shell) |
| `cursor_theme` | `win4wine-xp` | cursor theme; `null` for none |
| `shutdown_command`, `reboot_command` | `systemctl --no-ask-password poweroff` / `reboot` | commands run by Turn Off Computer |
| `outputs` | (none) | the Wayland session's settings per output, e.g. `{"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}}` (`mode` too; `wlr-randr` lists the names) |
| `shell` | `xp` | `reactos` for ReactOS's shell (setup.sh writes it into `reactos-session.json`), `win7` for Windows 7's (`win7-session.json`), `vista` for Windows Vista's (`vista-session.json`), `win8` for Windows 8's desktop (`win8-session.json`), `win81` for Windows 8.1's (`win81-session.json`), `win10` for Windows 10's (`win10-session.json`), `win1507` for its version 1507's (`win1507-session.json`), `win2k` for Windows 2000's (`win2k-session.json`), `nt4` for Windows NT 4.0's (`nt4-session.json`), `nt351` for Windows NT 3.51's (`nt351-session.json`), and `winme`, `win98`, `win95`, `wfw311`, `win211`, `win101` for those Windows' (`NAME-session.json`) |
| `primary` | the leftmost output | the output the Wayland session makes Win32's primary monitor; XP's desktop and taskbar are on it |
| `composite` | `true` | the X server keeps the contents of Wine's windows (Composite's automatic redirection): moving or closing a window no longer shows the Wine windows below black until they repaint. `false` turns it off |
| `aero` | `true` | Runs the compositor (`glass`) in the sessions of the shells from Windows Vista to 10 (X11). In Windows 7 and Vista the theme chosen in Personalization says whether there is glass; `false` means never. The frames of Windows 8, 8.1 and 10 need it |
| `removable` | `true` | mount USB sticks and memory cards as they are plugged in and show them in My Computer (needs `udisks2`; every shell). The XP shell asks for the password of LUKS-encrypted ones. `false` leaves them unmounted; `{"forget_autoplay": true}` also drops at each logon what AutoPlay's "Always do the selected action" kept |
| `network_places` | `true` | show the local network's web pages, printers, SSH servers and computers in My Network Places (XP shell; mDNS needs `avahi-daemon`). `false` turns it off; `{"show": ["web", "printer"], "limit": 10}` shows only some kinds (`web`, `printer`, `ssh`, `computer`) or fewer entries (30 by default); `"grace"` is the seconds a device that left stays (60) |
| `screen_saver` | `true` | start the screen saver chosen in XP's Display Properties after its wait time (XP shell, X11) |
| `lock_screen` | `true` | lock the screen on Win+L, `LockWorkStation` and "On resume, password protect", in the look of XP's Welcome screen (XP shell, X11; needs `/etc/pam.d/win4wine-lock`, which `greeter/install.sh --lock` installs) |
| `lock_on_suspend` | `true` | with the lock screen: lock before the machine sleeps and when logind asks (`loginctl lock-session`) |
| `permission_prompt` | `true` | when Linux wants an administrator's password (XP's User Accounts, `pkexec`, `systemctl` and other users of polkit), fade the desktop to grey and ask in a dialog of XP's look (XP shell, X11; needs `polkitd`). `false`: no prompt, and what needs a password is refused, so XP's User Accounts can change nothing |
| `huge_pages` | `true` | `false`: no transparent huge pages for the session's processes, which saves a little memory (about 10 MB on LunaticOS's EeePC). The X server is not covered |
| `dpms` | `0` | seconds idle after which the monitor goes off (the X server's power saving); `0` never. Used only while the prefix has no power schemes: XP's Power Options sets the monitor's time and standby otherwise |
| `window_snap` | `true` | windows snap to half of the screen (like Windows 7's Aero Snap; XP has no such thing; `false` turns it off): Win+Left/Right for the left or right half, Win+Up to maximize, Win+Down to restore or minimize; on the desktops of Windows 7 and later Win+Home or shaking a window by its title bar minimizes all others; dragging a title bar to the left or right edge of the screen snaps it to that half, to the top edge maximizes it; dragging a maximized window's title bar restores it. Takes effect at the next login |
| `tear_free` | `false` | `true` draws windows in step with the screen on desktops without Aero too, without tearing (only where a graphics card does the drawing) |

## Changing the look and the text size

Display Properties (right-click the desktop → Properties) do not open in the XP shell or the ReactOS shell (their parts are
not installed: XP shows an error, ReactOS nothing). The theme (the look), the DPI (the size of text and screen elements) and the font smoothing (ClearType) are changed with `setup.sh`, while the
session's Wine is not running: log off first.

1. Start → Log Off, back to the login screen.
2. Press Ctrl+Alt+F2 for a text console and log in as the same user (or log in over SSH from another machine).
3. Run one of these:

   ```sh
   cd ~/win4wine
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --theme classic   # XP's "Windows Classic"; --theme luna goes back
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --dpi 120          # text size; 96 is normal (XP's "Normal size")
   scripts/setup.sh --media /path/to/WindowsXPSP3.iso --font-smoothing cleartype   # ClearType; --font-smoothing standard goes back
   scripts/setup.sh --shell reactos --theme lautus                      # the ReactOS shell: classic, lautus, lunar or mizu
   ```

4. Log out of the console with `exit`, press Ctrl+Alt+F7 for the login screen and log in again.

- A theme brings its wallpaper, as choosing a theme on XP does (none for classic, Bliss for luna).
- Steps already done are skipped, so later runs are quick (Wine is rebuilt only where its patches changed).
- A higher DPI makes text and metrics larger while icons stay 32×32, as on XP. Linux applications get the same DPI for their
  text (GTK also doubles its widgets from 192).
- `--font-smoothing cleartype` is what choosing ClearType under XP's "Use the following method to smooth edges of screen fonts"
  does (the default is XP's Standard). As on XP, MS UI Gothic's small text (menus and the like, up to 22 pixels) stays a bitmap,
  while Tahoma, Arial and other text and large text become ClearType. Linux applications draw their text in the screen's RGB
  subpixel order too (in the X11 session).

In the Wayland session Linux applications draw at each output's scale (`scale` in `outputs`) and the XP shell at its DPI,
crisp on every output; set the DPI to the scale of the output you mostly use (144 for 1.5). See [docs/wayland.md](../../docs/wayland.md) (Japanese).

## Updating

```sh
cd ~/win4wine
git fetch --tags
git checkout v0.20.0   # the release tag to install (from the Releases page)
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter   # the options you used the first time
```

git reports a "detached HEAD" after checking out a tag; that is fine. An install cloned from master moves to a release
the same way. To try master, the work in progress, use `git checkout master && git pull`.

Steps already done are skipped. It installs packages that are now needed, rebuilds what changed patches touch in Wine and
rebuilds the bridge. The new versions are used from the next login.

- Installs from before 2026-12 ran the Python WM (`wm.py`). Updating as above installs libxcb1-dev and builds the C WM
  (`wm.c`), which the session runs from the next login (it takes far less CPU, when dragging windows for one). The Python
  WM is gone; a `"wm"` in `session.json` is ignored. The tray bridge is in C too (`tray.c`), and its headers (libxcb's
  composite, damage, shape and xtest, GLib, GdkPixbuf) are installed as well. The watches that run for the whole
  session (USB sticks, My Network Places, network drives, Linux applications, the polkit agent, logind) are in C too
  and so is the waiting lock screen; they are built with the bridge: about 150 MB less memory than the Python
  ones together.
- The 2026-12 update brought USB sticks, network drives and sharing, user accounts, printers, screen savers and the lock
  screen. Updating installs Samba, CUPS and other packages and changes the machine's settings (see "What the script does").
  For the lock screen, run it with `--greeter`.
- **Access rights (XP shell)**: from this update on, changing a file's or folder's access rights in the XP session (the
  Sharing tab, "Make this folder private" and so on) changes its Linux permissions (POSIX ACLs and mode) the same way, and
  a `chmod` on Linux shows in XP. Before updating, `.local/bin/w4w dacl-backup save ~/dacl-backup.json` keeps the lists Wine
  stored, and `.local/bin/w4w dacl-backup restore ~/dacl-backup.json` puts them back (`getfacl -R` keeps the Linux permissions).

## Troubleshooting

- Session logs: `~/.local/state/win4wine/` (the previous run's in `*.log.1`).
- If the XP shell keeps crashing, the session switches to Wine's own explorer and an xterm.
- If the WM (`wm.c`) ends, the session starts it again, which takes over the windows shown and those minimized. When it
  ends three times within a minute, the session ends. Its log is `wm.log`, and a bug report is welcome.
- Before 2026-10-13, `setup.sh` could fail while setting a new prefix's look (`Setting the theme failed`).
  Update, then run `scripts/setup.sh --media ISO --theme luna` (or `classic`) again.
- If the Welcome screen does not appear: `/var/log/lightdm/seat0-greeter.log`. When something it needs is missing, it falls back to LightDM's usual greeter.

## Uninstall

```sh
greeter/install.sh --remove                     # stop using the Welcome screen (back to LightDM's previous greeter)
sudo rm /usr/share/xsessions/xp-shell.desktop /usr/local/bin/xp-shell-session   # unregister the session
sudo rm /usr/share/wayland-sessions/xp-shell-wayland.desktop /usr/local/bin/xp-shell-wayland-session   # and the Wayland one
sudo rm /usr/share/xsessions/reactos-shell.desktop /usr/local/bin/reactos-shell-session   # and the ReactOS shell's
sudo rm /usr/share/wayland-sessions/reactos-shell-wayland.desktop /usr/local/bin/reactos-shell-wayland-session
sudo rm /usr/share/xsessions/windows7-shell.desktop /usr/local/bin/windows7-shell-session   # and the Windows 7 shell's
sudo rm /usr/share/xsessions/windowsvista-shell.desktop /usr/local/bin/windowsvista-shell-session   # and the Windows Vista shell's
sudo rm /usr/share/xsessions/windows8-shell.desktop /usr/local/bin/windows8-shell-session   # and Windows 8's
sudo rm /usr/share/xsessions/windows81-shell.desktop /usr/local/bin/windows81-shell-session   # and Windows 8.1's
sudo rm /usr/share/xsessions/windows10-shell.desktop /usr/local/bin/windows10-shell-session   # and Windows 10's
sudo rm /usr/share/xsessions/windows1507-shell.desktop /usr/local/bin/windows1507-shell-session   # and Windows 10 1507's
sudo rm /usr/share/wayland-sessions/windows7-shell-wayland.desktop /usr/local/bin/windows7-shell-wayland-session
sudo rm /usr/share/xsessions/win2k-shell.desktop /usr/local/bin/win2k-shell-session   # and the Windows 2000 shell's
sudo rm /usr/share/wayland-sessions/win2k-shell-wayland.desktop /usr/local/bin/win2k-shell-wayland-session
sudo rm /usr/share/xsessions/windowsnt4-shell.desktop /usr/local/bin/windowsnt4-shell-session   # and the Windows NT 4.0 shell's
sudo rm /usr/share/xsessions/windowsnt351-shell.desktop /usr/local/bin/windowsnt351-shell-session   # and the Windows NT 3.51 shell's
sudo rm /usr/share/xsessions/windowsme-shell.desktop /usr/local/bin/windowsme-shell-session   # and the Windows Me shell's
sudo rm /usr/share/xsessions/windows98-shell.desktop /usr/local/bin/windows98-shell-session   # and the Windows 98 shell's
sudo rm /usr/share/xsessions/windows95-shell.desktop /usr/local/bin/windows95-shell-session   # and the Windows 95 shell's
sudo rm /usr/share/xsessions/windows311-shell.desktop /usr/local/bin/windows311-shell-session   # and the Windows for Workgroups 3.11 shell's
sudo rm /usr/share/xsessions/windows211-shell.desktop /usr/local/bin/windows211-shell-session   # and the Windows 2.11 shell's
sudo rm /usr/share/xsessions/windows101-shell.desktop /usr/local/bin/windows101-shell-session   # and the Windows 1.01 shell's
.local/bridge/linux-apps .local/prefix --wine .local/wine-install/bin/wine --remove   # remove the Start menu entries it made
sudo rm -f /etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf   # remove the virtual machine's X setting (from the next start of X)
sudo .local/bridge/samba-setup --undo     # put Samba's settings back
sudo .local/bridge/account-setup --undo   # remove the user accounts helper and its polkit action
.local/bridge/shell-verbs .local/prefix-reactos --wine .local/wine-install/bin/wine --remove   # the ReactOS shell's context menu items (Windows 7: .local/prefix-win7)
```

The builds, extracted files and prefix go away with `.local/` of this checkout.
Packages the script installed (LightDM, Samba and CUPS included), the switch of display manager, the groups
(`sambashare`, `lpadmin`) and CUPS's "PDF" printer are not undone.

### Back to GDM or another display manager

With `--greeter` the display manager becomes LightDM. To go back to GNOME's GDM, for example, run the following and reboot.
If no login screen comes up, log in on the text console (Ctrl+Alt+F3) and run it there.

```sh
# Debian, Ubuntu (choose gdm3 in the list)
sudo dpkg-reconfigure gdm3
# Arch Linux
sudo systemctl enable --force gdm.service
```

For KDE's SDDM, read `sddm` for `gdm3` and `sddm.service` for `gdm.service`.
