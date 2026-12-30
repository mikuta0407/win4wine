<p align="center">
  <img src="../../docs/images/screenshot-en.png" alt="win4wine: the Windows XP shell on Debian 13 with Linux and Windows applications" width="800" />
</p>
<p align="center">
  <strong>The Linux desktop, with a Windows shell.</strong><br />
  Windows 1.01 · Windows 2.11 · Windows for Workgroups 3.11 · Windows NT 3.51 · Windows 95 · Windows NT 4.0 · Windows 98 · Windows Me · Windows 2000 · Windows XP · Windows Vista · Windows 7 · Windows 8 · Windows 8.1 · Windows 10 · ReactOS
</p>
<p align="center">
  <a href="../../LICENSE"><img src="https://img.shields.io/badge/license-LGPL--2.1--or--later-blue?style=flat" alt="License: LGPL-2.1-or-later"></a>
  <img src="https://img.shields.io/badge/Debian-13-A81D33?style=flat&logo=debian&logoColor=white" alt="Debian 13">
  <img src="https://img.shields.io/badge/Wine-11.0-8B0000?style=flat" alt="Wine 11.0">
</p>
<p align="center">
  <a href="../../README.md">日本語</a> ·
  <strong>English</strong>
</p>

> [!IMPORTANT]
> A personal project. It is tested on **freshly installed Debian 13 and 12, Ubuntu 24.04 and 26.04, Fedora 45 and Arch Linux** set up with the installation script.
> A virtual machine or a spare machine is recommended.

## What it is

**It gives the Linux desktop a Windows shell** (taskbar, Start menu, desktop and Explorer).
Windows' real `explorer.exe` runs on a patched Wine. Linux applications work from the taskbar and the Start menu just as
Windows applications do.

Ten shells are supported. They can be installed side by side and chosen at the login screen.

| Shell | What you need | Looks |
|---|---|---|
| Windows XP | A Windows XP Professional SP3 (x86) ISO | Luna, classic |
| Windows 2000 | A Windows 2000 Professional SP4 ISO | Classic |
| Windows NT 3.51 | A Windows NT Workstation 3.51 (x86, English) ISO (experimental) | Windows 3.1 style |
| Windows NT 4.0 | A Windows NT Workstation 4.0 (x86, English) ISO (experimental) | Classic |
| Windows Me | A Windows Me (English) ISO (experimental) | Classic |
| Windows 98 | A Windows 98 Second Edition (English) ISO (experimental) | Classic |
| Windows 95 | A Windows 95 OSR 2.5 (English) ISO (experimental) | Classic |
| Windows for Workgroups 3.11 | A Windows for Workgroups 3.11 (English) ISO or folder (experimental) | Windows 3.1 |
| Windows 2.11 | A 7z or zip with the Windows/386 2.11 (English) disks (experimental) | Windows 2 |
| Windows 1.01 | A 7z or zip with the Windows 1.01 (English) disks, or an image (experimental) | Windows 1 (tiled windows) |
| Windows Vista | A Windows Vista SP2 (x64) ISO (experimental) | Aero, Basic, classic |
| Windows 7 | A Windows 7 SP1 (x64) ISO | Aero, Basic, classic |
| Windows 8 | A Windows 8 (8.0, x64) ISO (experimental; the desktop only) | Windows 8 |
| Windows 8.1 | A Windows 8.1 (x64) ISO (experimental; the desktop only) | Windows 8.1 |
| Windows 10 | A Windows 10 Enterprise 2015 LTSB (x64) ISO (experimental) | Windows 10 |
| Windows 10 1507 | A Windows 10 version 1507 Home or Pro (x64) ISO (experimental) | Windows 10 and some of its apps |
| ReactOS | Nothing (its official release is downloaded) | Classic |

No Microsoft files are included: only the files that are needed are extracted locally from your own ISO.
Every shell works with Japanese and English media (Windows Vista, Windows 8, Windows 8.1 and Windows 10 were tested in English only; Windows Me and before and NT 4.0 and before are English only).

## Screenshots

<table>
  <tr>
    <td align="center" colspan="2">
      <img src="../../docs/images/screenshot-win2k.png" alt="The Windows 2000 shell's Start menu with Linux and Windows applications" width="800" /><br />
      Windows 2000 (Japanese media)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-win2k.png" alt="Windows 2000's Control Panel and Display Properties beside a Linux terminal showing the same resolution" width="400" /><br />
      Windows 2000's display settings
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win2k-logon.png" alt="The Windows 2000 logon screen" width="400" /><br />
      Windows 2000's logon screen
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-classic-en.png" alt="The XP shell with the classic theme and Linux applications" width="400" /><br />
      Windows XP (classic)
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-xp-en.png" alt="XP's Date and Time and Display Properties beside a Linux terminal showing the same values" width="400" /><br />
      Windows XP's clock and display settings
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-en.png" alt="The Windows 7 shell's Start menu with Linux and Windows applications" width="400" /><br />
      Windows 7
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-classic.png" alt="The Windows 7 shell's Computer window and Start menu with the Windows Classic theme" width="400" /><br />
      Windows 7 (classic)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-personalize.png" alt="Windows 7's Personalization and Screen Saver Settings" width="400" /><br />
      Windows 7's Personalization
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-small-en.png" alt="The Windows 7 shell with the taskbar's small icons and labels" width="400" /><br />
      Windows 7's taskbar (small icons, never combine)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-win7-en.png" alt="Windows 7's Control Panel, Network and Sharing Center and User Accounts" width="400" /><br />
      Windows 7's network and user accounts
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-logon.png" alt="Choosing a user on the Windows 7 logon screen" width="400" /><br />
      Windows 7's logon screen
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="../../docs/images/screenshot-reactos-en.png" alt="The ReactOS shell and Linux applications" width="400" /><br />
      ReactOS
    </td>
  </tr>
</table>

## What it does

**Looks**
- Each Windows' own logon screen (optional), lock screen and screen savers
- Themes and colors from Control Panel's Personalization or Display Properties

**Working with Linux**
- Linux applications get Windows' window design and work from the taskbar, Alt+Tab and the Start menu
- Qt and GTK (2 and 3) applications draw their buttons, menus, lists and so on with the shell's theme ([docs/qt.md](../../docs/qt.md), [docs/gtk.md](../../docs/gtk.md))
- Tray icons show in the notification area, with network, volume and battery icons
- Control Panel configures Linux: date and time, display, sound, mouse, keyboard, power, network, user accounts and more
- USB drives mounted with drive letters, .iso images, network drives and shared folders, printers (CUPS)
- Japanese input (fcitx5 + Mozc), window snapping, larger text (DPI)

**Windows applications**
- Wine 11.0 (WoW64) runs 32-bit and 64-bit applications; their shortcuts go into the Start menu

**Also**
- A Wayland session (a patched labwc) with per-monitor scaling ([docs/wayland.md](../../docs/wayland.md), Japanese)

The details are in [docs/](../../docs/README.md) (Japanese).

## Install

### What you need

- Debian 13 or 12, Ubuntu 24.04 or 26.04, Fedora 45, or Arch Linux (mainly tested on Debian 13; on the others, each shell's install, logon, Start menu and starting applications are tested)
- The ISO for the shell (see [the table above](#what-it-is); not needed for ReactOS)

### Steps

As the user who will log in:

**1. Get it** (`v0.20.0` is the latest release)

```sh
git clone --branch v0.20.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
```

**2. Run the setup script** (one of these, with the path of your ISO)

| Shell | Command |
|---|---|
| Windows XP | `scripts/setup.sh --media /path/to/xp.iso --greeter` |
| Windows 2000 | `scripts/setup.sh --shell win2k --media /path/to/win2k.iso --greeter` |
| Windows NT 3.51 | `scripts/setup.sh --shell nt351 --media /path/to/nt351.iso` |
| Windows NT 4.0 | `scripts/setup.sh --shell nt4 --media /path/to/nt4.iso` |
| Windows Me | `scripts/setup.sh --shell winme --media /path/to/me.iso` |
| Windows 98 | `scripts/setup.sh --shell win98 --media /path/to/win98.iso` |
| Windows 95 | `scripts/setup.sh --shell win95 --media /path/to/win95.iso` |
| Windows for Workgroups 3.11 | `scripts/setup.sh --shell wfw311 --media /path/to/wfw311.iso` |
| Windows 2.11 | `scripts/setup.sh --shell win211 --media /path/to/win211.7z` |
| Windows 1.01 | `scripts/setup.sh --shell win101 --media /path/to/win101.7z` |
| Windows Vista | `scripts/setup.sh --shell vista --media /path/to/vista.iso --greeter` |
| Windows 7 | `scripts/setup.sh --shell win7 --media /path/to/win7.iso --greeter` |
| Windows 8 | `scripts/setup.sh --shell win8 --media /path/to/win8.iso` |
| Windows 8.1 | `scripts/setup.sh --shell win81 --media /path/to/win81.iso` |
| Windows 10 | `scripts/setup.sh --shell win10 --media /path/to/win10.iso` |
| Windows 10 1507 | `scripts/setup.sh --shell win1507 --media /path/to/win1507.iso` |
| ReactOS | `scripts/setup.sh --shell reactos --greeter` |

`--greeter` makes the login screen the shell's own too (without it, the current login screen stays; only Windows XP, 2000, Vista, 7 and ReactOS have one).
From a release's tag, Wine is downloaded already built (installing from master builds Wine, which needs the disk space and time for it).

**3. Reboot**

Choose the session ("Windows 2000 Shell (Wine, X11)" and so on) at the login screen.

### More

- Options, changing the theme or the text size: [INSTALL.en.md](INSTALL.en.md)
- Updating: [Updating](INSTALL.en.md#updating)
- Uninstalling, back to GDM and the like: [Uninstall](INSTALL.en.md#uninstall)
- Releases are the tags (`vX.Y.Z`) on the [Releases](https://github.com/mikuta0407/win4wine/releases) page; master is work in progress and may not work.

## Caution

> [!WARNING]
> - **Get the Windows ISOs yourself.** Neither this repository nor the setup script downloads any Microsoft files.
>   Use the ISOs and the extracted files as Microsoft's license allows.
> - **Use at your own risk.** The author is not responsible for data loss or other problems.
> - An unofficial project, not affiliated with Microsoft or the Wine project.
> - Only Japanese and English media have been tried. Media in other languages are set up as English ones (`setup.sh` warns and continues).

## How it works

```text
LightDM ─ logon screen (greeter/)
   └─ the shell's session (session/supervisor.c)
        ├─ Wine 11.0 + 655 patches (wine/patches/)
        │    └─ explorer.exe, shell32.dll, … (extracted from the ISO; ReactOS's in the ReactOS shell)
        ├─ bridge-wm: an X11 WM + Win32 proxy windows (bridge-wm/)
        │    (Wayland session: a patched labwc instead of the WM, wayland/)
        └─ fcitx5 + Mozc, tray bridge (bridge-wm/tray.c)
```

The design documents are in Japanese; [docs/README.md](../../docs/README.md) lists them.

## Similar projects

- [loss32](https://loss32.org/): a planned Linux distribution whose desktop is made only of Win32 software on Wine,
  with parts of ReactOS. While win4wine runs Windows' own shells on Debian, loss32 is built from free software only.

## Ground rules

- Binaries from Windows are never modified; differences are handled in Wine and around it.
- Microsoft binaries are never disassembled. Behavior is studied through public APIs and our own probes on real Windows.
- Microsoft files, extracted files and prefixes live only in `localres/` and `.local/`, which Git ignores.

## Contributors

- [AshesTom](https://github.com/AshesTom) ([fork](https://github.com/AshesTom/win4wine)): XP's Display Properties,
  sounds, keyboard layouts, XP's own notification area icons, the Start menu's left column, Internet Explorer 6 and
  Windows Media Player 9, the welcome screen while the shell starts, caption animation and small icons, Arch Linux
  support, `xp.sh` and more.
- [tslmy](https://github.com/tslmy): running Wine under Box64 on ARM64 machines (`scripts/box64-wine.sh`), and the fix that opens the Windows 7 Recycle Bin (NdrStubCall3 in Wine 0094).
- [youp211](https://github.com/youp211) (Mason Bramer): fourteen fixes to the Windows 7 shell, its logon screen and more, found with English Windows 7 media.
- [yuyukkuri](https://github.com/yuyukkuri): the Windows 2000 shell (PR #14, the base of its extraction, prefix, Wine patches, logon screen and more).
- [JAAYapps](https://github.com/JAAYapps): the Windows 7 Magnifier (PR #44, Wine 0113 and 0246).
- [chrisnew](https://github.com/chrisnew) (Christian R.; [LunaticOS](https://github.com/chrisnew/LunaticOS)): the WM in C (`bridge-wm/wm.c`), ghost windows and End Program for programs that do not answer, frames for Linux dialogs, full screen, Alt+Tab's order, Wine fixes (marked "LunaticOS" in docs/patches.md), USB sticks and disc images, network drives and sharing, user accounts and access rights, printers, screen savers and the lock screen, and more.

## License

[LGPL-2.1-or-later](../../LICENSE), the same as Wine. It covers only the code and patches in this repository,
except `wayland/patches/labwc/` (GPL-2.0-only, as labwc) and `wayland/patches/wlroots/` (MIT, as wlroots).
The Windows XP, Windows Vista, Windows 7, Windows 8, Windows 8.1, Windows 10, Windows 2000 and older Windows files, and their screens in the screenshots, are copyrighted by Microsoft.
The ReactOS files that the ReactOS shell uses are under ReactOS's licenses (GPL-2.0-or-later; most of its DLLs LGPL-2.1-or-later).
