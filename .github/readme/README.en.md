<p align="center">
  <img src="../../docs/images/screenshot-en.png" alt="win4wine: the English Windows XP shell with Linux and Windows applications on Debian 13" width="800" />
</p>
<p align="center">
  <strong>Your Linux desktop, with the Windows XP shell.</strong>
</p>
<p align="center">
  <a href="../../LICENSE"><img src="https://img.shields.io/badge/license-LGPL--2.1--or--later-blue?style=flat" alt="License: LGPL-2.1-or-later"></a>
  <img src="https://img.shields.io/badge/Debian-13-A81D33?style=flat&logo=debian&logoColor=white" alt="Debian 13">
  <img src="https://img.shields.io/badge/Wine-11.0-8B0000?style=flat" alt="Wine 11.0">
  <img src="https://img.shields.io/badge/status-experimental-orange?style=flat" alt="Status: experimental">
</p>
<p align="center">
  <a href="../../README.md">日本語</a> ·
  <strong>English</strong>
</p>

> [!IMPORTANT]
> **This is a personal, experimental project**, not a finished product for daily use.
> It has only been tested on a **freshly installed Debian 13** set up with the installation script.
> Installing it on a system already in use (with another desktop environment or display manager, for example) has not been tried.
> A virtual machine or a spare machine is recommended.

## Install

1. Get a Windows XP Professional SP3 (x86) ISO (Japanese or English) **yourself**.
2. On a freshly installed Debian 13, run as the user who will log in (`v0.18.0` is the latest release):

```sh
git clone --branch v0.18.0 https://github.com/mikuta0407/win4wine.git ~/win4wine
cd ~/win4wine
scripts/setup.sh --media /path/to/WindowsXPSP3.iso --greeter
```

3. Reboot. The XP Welcome screen logs you straight into the XP shell.

Without an XP ISO, try the ReactOS shell instead (no ISO needed):

```sh
scripts/setup.sh --shell reactos --lang en   # or --lang ja
```

and choose the session "ReactOS Shell (Wine, X11)" at the login screen.

With a Windows 7 SP1 x64 ISO, the Windows 7 shell (experimental) can be set up the same way:

```sh
scripts/setup.sh --shell win7 --media /path/to/Windows7SP1x64.iso
```

and choose the session "Windows 7 Shell (Wine, X11)". The Windows 2000 shell comes from a Windows 2000 Professional SP4 ISO:

```sh
scripts/setup.sh --shell win2k --media /path/to/Windows2000SP4.iso
```

and its session is "Windows 2000 Shell (Wine, X11)".

Releases are the tags (`vX.Y.Z`) on the [Releases](https://github.com/mikuta0407/win4wine/releases) page; master is work
in progress and may not work. To install another release or to update, pick a tag as in
[Updating](INSTALL.en.md#updating).

Details: 🔗 [installation guide (INSTALL.en.md)](INSTALL.en.md). Building Wine takes about 90 minutes on 4 cores.
The theme (XP's classic one, for example) and the text size can be changed later ([Changing the look and the text size](INSTALL.en.md#changing-the-look-and-the-text-size)).

## What it is

It runs Windows XP's own `explorer.exe` on a patched Wine as the **desktop shell of Linux**.
The taskbar, Start menu, desktop and folder windows are XP's real ones, and Linux applications get XP's frames and taskbar buttons.

No Microsoft files are included. Only the files that are needed are extracted locally from your own ISO.

Without an XP ISO, the session can run **[ReactOS](https://reactos.org/)'s shell** instead (a Windows 2000-like classic look).
ReactOS is free software, so the setup script downloads it from its official release ([docs/reactos.md](../../docs/reactos.md), Japanese).

With a Windows 7 ISO, it can also run **Windows 7's shell** (the Windows 7 Basic look). It is an experimental prototype
([docs/windows7.md](../../docs/windows7.md), Japanese).

## What it does

- **XP's shell**: Luna (or Classic) taskbar, Start menu, desktop, My Computer and folder windows.
- **Linux applications**: Linux windows get XP's frames; the taskbar, Alt+Tab, minimize and maximize work as on XP.
  Linux applications are listed under All Programs.
- **Notification area**: Linux tray icons (StatusNotifierItem and XEmbed) show up in XP's notification area,
  beside XP's own network, battery and volume icons and their flyouts (Volume, Power Meter, Wireless Network
  Connection Status), fed by NetworkManager and PipeWire or PulseAudio (from XP Explorer in [AshesTom's fork](https://github.com/AshesTom/win4wine)).
  The wireless network list connects to new networks too, through XP's network key dialog. Their menus and windows
  read their words from your ISO's XP files.
- **From XP Explorer**: the folder task pane, Display Properties (the Windows XP and Windows Classic themes, styles and
  color schemes; the schemes are made from your ISO's HIVEDEF.INF and themeui.dll), image thumbnails and previews,
  XP's sounds (startup, logon and logoff too),
  Network Connections, Internet Explorer 6, Windows Media Player 9, and the Start menu's left column (Internet,
  E-mail and the most used programs), all from your own ISO's files (`w4w extras`).
- **USB sticks and disc images**: USB sticks and memory cards are mounted as they are plugged in and become a "Removable
  Disk" with a drive letter. XP's Eject and Safely Remove Hardware, the hotplug sounds and balloons, AutoPlay and the
  password dialog of an encrypted (LUKS) stick are XP's own. "Mount" on an .iso file makes it a CD drive (mounting and
  drive letters work in every shell; outside the XP shell an encrypted stick cannot be opened).
- **Network**: My Network Places lists the devices of the local network (mDNS). Map Network Drive connects SMB shares
  (through gvfs), and the workgroup's computers can be browsed. A folder's Sharing tab shares it through Samba (XP shell).
- **User accounts and access rights (XP shell)**: XP's User Accounts makes and changes Linux accounts for sharing, after
  an XP-style password prompt for administrator rights (polkit). XP's access rights follow Linux's POSIX ACLs and back,
  so "Make this folder private" holds for Linux programs too (see the note in [INSTALL.en.md](INSTALL.en.md)).
- **Printers**: CUPS's printers are listed in Printers and Faxes; Properties, the print queue, Pause, the default printer
  and Delete reach CUPS. A PDF printer is set up. Printers are added with Linux's Print Settings. The CUPS part is in Wine,
  so every shell has it.
- **Screen savers and the lock screen (X11)**: XP's, ReactOS's and Windows 7's screen savers, and a lock screen in the
  look of the shell on Win+L or when the lid is closed.
- **Folder windows**: the Details view shows Linux permissions, owner, group and path (XP shell); "Open in Linux
  Terminal" on the context menu (in the ReactOS and Windows 7 shells, on a folder window's background), XP's icons for
  file types, and Customize Notifications' list.
- **Keyboard layout**: the Linux system's (`localectl`) at first. Add input languages or change the default in
  Control Panel, Regional and Language Options, Languages, Details (XP's own), and the session's layout (labwc on
  Wayland, setxkbmap on X11) follows at once; with two or more, Left Alt+Shift switches them as on XP
  (`session/keyboard.c`).
- **Linux settings from Windows' own dialogs (all three shells)**: the XP, ReactOS and Windows 7 shells' own Date and Time
  (with Internet Time), Display resolution and DPI, Sound, Mouse and Keyboard, Power Options, System Properties' computer
  name and a network connection's TCP/IP Properties (NetworkManager) change the Linux system's settings. XP's and Windows 7's
  User Accounts show the Linux accounts. An administrator's password is asked for in the shell's own look (polkit). What is
  not linked yet is in [architecture.md](../../docs/architecture.md).
- **Japanese input**: fcitx5 + Mozc, toggled with Ctrl+Space (or Zenkaku/Hankaku), in GTK, Qt and Wine applications.
- **Japanese or English XP**: either ISO works (German XP media is recognized too). The language is detected from the ISO, and the fonts (Tahoma and others on
  English XP), the locale and the Welcome screen follow that XP (no Japanese input is set up for English XP).
- **Windows applications**: a WoW64 Wine 11.0 runs 32-bit and 64-bit programs. Run `wine setup.exe` in a terminal and
  the installer's shortcuts land in XP's Start menu.
- **XP Welcome screen**: an optional LightDM greeter that shows XP's Welcome and log-off screens.
  While the shell starts, XP's big "welcome" screen is shown.
- **XP's keys**: the Windows key, Ctrl+Esc, Win+R and Win+E.
- **Quick Launch**: right-click the taskbar, Toolbars, Quick Launch (XP and ReactOS; on Windows 7, as on the real one, New
  Toolbar with the Quick Launch folder). Shortcuts to Linux applications from the Start menu can go there too, and Show
  Desktop gives the windows back when used again, as on Windows.
- **Recovery**: if the XP shell keeps crashing, the session falls back to Wine's own explorer and an xterm.
- **Wayland session (optional, even more experimental than the X11 session)**: a patched labwc instead of the X11 WM
  (XP, ReactOS and Windows 7 shells), with a scale per monitor and scales such as 125% or 150%; the shell stays crisp,
  and Wayland applications get the shell's frames too. It is new, tested less than the X11 session and has known limits ([docs/wayland.md](../../docs/wayland.md),
  Japanese). The X11 session is the one to try first.
- **ReactOS shell (optional)**: the session with ReactOS 0.4.16's explorer instead of XP's, in Japanese or English; it can be set
  up beside the XP shell.
- **Windows 7 shell (optional, experimental)**: the session with Windows 7 SP1 x64's explorer (the Windows 7 Basic or Windows Classic look; no Aero
  glass yet). The Start menu, taskbar, notification area and folder windows work, and Linux applications are grouped per
  application on the taskbar. Tested with Japanese Windows 7, and in English with its strings replaced by the English language pack's.
- **Windows 2000 shell (optional)**: the session with Windows 2000 Professional SP4's explorer. The Start menu, taskbar, folder
  windows (with the Folders, Favorites and History bars), Control Panel (Display, Date/Time, network, users, power and more, which
  change the Linux settings), and the logon and lock screens work. Japanese and English media
  ([docs/win2k.md](../../docs/win2k.md), in Japanese).

<table>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-classic-en.png" alt="The XP shell with the classic theme and Linux applications" width="400" /><br />
      XP's classic theme (<code>--theme classic</code>)
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-reactos-en.png" alt="The ReactOS shell and Linux applications" width="400" /><br />
      The ReactOS shell (<code>--shell reactos</code>; no XP ISO needed)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-en.png" alt="The Windows 7 shell's Start menu with Linux and Windows applications" width="400" /><br />
      The Windows 7 shell (<code>--shell win7</code>; experimental)
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-small-en.png" alt="The Windows 7 shell with the taskbar's small icons and labels" width="400" /><br />
      The taskbar's "Use small icons" and "Never combine" (applies at once)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-classic.png" alt="The Windows 7 shell's Computer window and Start menu with the Windows Classic theme" width="400" /><br />
      Windows 7's Windows Classic (<code>--theme classic</code>)
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win7-personalize.png" alt="Windows 7's Personalization and Screen Saver Settings" width="400" /><br />
      Windows 7's Personalization (themes, window color, sounds, screen saver)
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="../../docs/images/screenshot-win7-logon.png" alt="Choosing a user on the Windows 7 logon screen" width="400" /><br />
      The Windows 7 logon screen (<code>--greeter</code>)
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="../../docs/images/screenshot-win2k.png" alt="The Windows 2000 shell's Start menu with Linux and Windows applications" width="800" /><br />
      The Windows 2000 shell (<code>--shell win2k</code>; experimental; Japanese media shown)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-win2k.png" alt="Windows 2000's Control Panel and Display Properties beside a Linux terminal showing the same resolution" width="400" /><br />
      Windows 2000's Display Properties change the Linux resolution
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-win2k-logon.png" alt="The Windows 2000 logon screen" width="400" /><br />
      The Windows 2000 logon screen (<code>--greeter</code>)
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-xp-en.png" alt="XP's Date and Time and Display Properties beside a Linux terminal showing the same values" width="400" /><br />
      XP's settings dialogs change the Linux clock and resolution
    </td>
    <td align="center" width="50%">
      <img src="../../docs/images/screenshot-settings-win7-en.png" alt="Windows 7's Control Panel, Network and Sharing Center and User Accounts" width="400" /><br />
      Windows 7's Control Panel (the network and the Linux accounts)
    </td>
  </tr>
</table>

## Caution

> [!WARNING]
> - **Obtain the Windows XP (and Windows 7, Windows 2000) ISO yourself.** Neither this repository nor its scripts download any Microsoft files.
>   Follow Microsoft's license terms for the ISO and the files extracted from it.
> - **Use at your own risk.** The author is not responsible for data loss or any other problems.
> - This is an unofficial project, not affiliated with Microsoft or the Wine project.
> - Only the Japanese and the English XP SP3 (x86) have been tested. XP in other languages is set up the same way as English XP
>   and might work, but it has not been tested at all (`setup.sh` warns and goes on).

## How it works

```text
LightDM ─ XP Welcome greeter (greeter/)
   └─ XP Shell session (session/supervisor.c)
        ├─ Wine 11.0 + 381 patches (wine/patches/)
        │    └─ XP's explorer.exe, shell32.dll, … (extracted from the ISO; ReactOS's or Windows 7's in their sessions)
        ├─ bridge-wm: an X11 WM + Win32 proxy windows (bridge-wm/)
        │    (Wayland session: a patched labwc instead of the WM, wayland/)
        └─ fcitx5 + Mozc, tray bridge (bridge-wm/tray.c)
```

The design documents are in Japanese; [docs/README.md](../../docs/README.md) lists them.

## Similar projects

- [loss32](https://loss32.org/): a planned Linux distribution whose desktop is made only of Win32 software on Wine,
  with parts of ReactOS. While win4wine runs XP's own shell on Debian, loss32 is built from free software only.

## Ground rules

- Binaries from Windows are never modified; differences are handled in Wine and around it.
- Microsoft binaries are never disassembled. Behavior is studied through public APIs and our own probes on a real XP.
- Microsoft files, extracted files and prefixes live only in `localres/` and `.local/`, which Git ignores.

## Contributors

- [AshesTom](https://github.com/AshesTom) ([fork](https://github.com/AshesTom/win4wine)): XP's Display Properties,
  sounds, keyboard layouts, XP's own notification area icons, the Start menu's left column, Internet Explorer 6 and
  Windows Media Player 9, the welcome screen while the shell starts, caption animation and small icons, Arch Linux
  support, `xp.sh` and more.
- [tslmy](https://github.com/tslmy): running Wine under Box64 on ARM64 machines (`scripts/box64-wine.sh`), and the fix that opens the Windows 7 Recycle Bin (NdrStubCall3 in Wine 0094).
- [youp211](https://github.com/youp211) (Mason Bramer): fourteen fixes to the Windows 7 shell, its logon screen and more, found with English Windows 7 media.
- [yuyukkuri](https://github.com/yuyukkuri): the Windows 2000 shell (PR #14, the base of its extraction, prefix, Wine patches, logon screen and more).
- [chrisnew](https://github.com/chrisnew) (Christian R.; [LunaticOS](https://github.com/chrisnew/LunaticOS)): the WM in C (`bridge-wm/wm.c`), ghost windows and End Program for programs that do not answer, frames for Linux dialogs, full screen, Alt+Tab's order, Wine fixes (marked "LunaticOS" in docs/patches.md), USB sticks and disc images, network drives and sharing, user accounts and access rights, printers, screen savers and the lock screen, and more.

## License

[LGPL-2.1-or-later](../../LICENSE), the same as Wine. It covers only the code and patches in this repository,
except `wayland/patches/labwc/` (GPL-2.0-only, as labwc) and `wayland/patches/wlroots/` (MIT, as wlroots).
The Windows XP, Windows 7 and Windows 2000 files, and their screens in the screenshots, are copyrighted by Microsoft.
The ReactOS files that the ReactOS shell uses are under ReactOS's licenses (GPL-2.0-or-later; most of its DLLs LGPL-2.1-or-later).
