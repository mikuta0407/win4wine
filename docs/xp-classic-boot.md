# XP's classic logon and boot screens

Two additions on top of v0.21.0. Both draw from your own Windows files; no Microsoft files are in the repository.
The boot and shutdown screens are also Windows 7's and Windows 2000's ([below](#boot-and-shutdown-screens)).

## Requirements

The same as the XP setup, plus, for the boot screen, Plymouth with its `script` plugin
(Debian and Ubuntu: `plymouth plymouth-themes`; Fedora: `plymouth plymouth-plugin-script plymouth-plugin-label`;
Arch: `plymouth`).

## Install

`scripts/setup.sh` does it all, at the first setup or later:

```sh
scripts/setup.sh --shell xp --media /path/to/xp.iso --greeter --classic-logon   # the classic logon
scripts/setup.sh --shell xp --media /path/to/xp.iso --boot-screen               # the boot screens
```

Give `--media` once more if XP was set up before the boot screens came: they need `ntoskrnl.exe`,
which was not extracted then. The same goes for Windows 2000 (`--shell win2k`). Windows 7 (`--shell win7`) needs
its ISO once more only for `--boot-screen`; without `--media`, the place of the last ISO is used.

## Classic logon

This is what XP shows with the Welcome screen turned off: the "Log On to Windows" dialog on a blue
desktop, "Computer Locked" and "Unlock Computer" when locked, and a status dialog at startup and log off.

Control Panel's User Accounts turns it on and off, with Fast User Switching, under **Log on and log off**:

- **Use the Welcome screen**: cleared, the classic logon is used.
- **Use Fast User Switching**: needs the Welcome screen, as in XP. Switch User in the Log Off dialog sets an event for XP's winlogon; `xptray.exe` waits for it and asks the session to switch. Cleared, a Switch User request only locks, and the lock screen is the classic "Unlock Computer"
  dialog, under the Welcome screen too.

The change asks for an administrator's password. The running session takes it up at once: the lock screen,
Ctrl+Alt+Del and the Start menu's dialogs. The logon screen shows it at the next log off. No reboot.
(`scripts/setup.sh --classic-logon` or `--no-classic-logon` also sets the first one, over what User Accounts
had.) The same from a terminal:

```sh
greeter/install.sh --classic-logon on     # or off
```

Where an earlier version installed the logon screen, name the extracted files too, for the fonts it lacks:
`greeter/install.sh --classic-logon on .local/assets` (`setup.sh` does).

It sets `"classic_logon"` in `/etc/win4wine/greeter.json`.
If the classic dialogs cannot be loaded, the Welcome screen is used instead.

In the session, with classic logon on:

- Ctrl+Alt+Del shows XP's "Windows Security" dialog instead of Task Manager. In a Wayland session it
  still opens Task Manager.
- The Start menu's Shut Down and Log Off ask for Windows' classic dialogs (the session sets the
  Winlogon `LogonType` value to 0).

With or without it, XP's sounds play as follows: the startup sound at each logon, the shutdown sound
(Exit Windows) at log off, shutdown and restart, the logoff sound at Switch User and the logon sound on the
way back. Locking and unlocking are silent.

The Start menu's Shut Down offers no Disconnect (the `NoDisconnect` policy), and Unlock Computer's Cancel is
greyed unless Ctrl+Alt+Delete is required. Ending `explorer.exe` in Task Manager leaves the other windows and
the wallpaper, as in XP; run `explorer` from Task Manager to bring the shell back. A crash still restarts it,
also of an `explorer` that was run this way.

The logon text is unsmoothed, as XP's own logon screen draws Tahoma at this size. To smooth it, add
`"font_smoothing": "cleartype"` (or `"standard"`, grey) to `/etc/win4wine/greeter.json`.

The classic dialogs' buttons, fields and face are Luna's (with `"classic_logon_theme": "classic"`,
Windows Classic's). Their message boxes play XP's exclamation, its asterisk for information and its
critical stop for a wrong unlock password, through `paplay`, `pw-play` or `aplay`; `greeter/install.sh`
copies the sounds for the logon screen. Their size and place are XP's, measured at 640x480, 800x600 and
1024x768: a long message wraps so that the box is at most 5/8 of the screen wide.

While you log on, the status dialog says "Loading your personal settings..."; your desktop's wallpaper comes up
behind it, and then the taskbar and the icons on that. (XP goes on to "Applying your personal settings..." only
when there is group policy to apply; win4wine has none.) "Please wait..." is the dialog's title. The wallpaper is
also behind "Logging off..." and "Saving your settings...", until the settings are saved: from there on the
background is plain blue. The dialog's strip moves all the time, on Plymouth's shutdown screen too.

Windows that are still open when the settings are saved are hidden then, before the compositor
ends, and none is mapped after the window manager has ended. When the computer goes off, the dialog stays until the X server ends.

Between two X servers (log off), and between X and Plymouth (shutdown), the kernel would show its text console with a
cursor. `greeter/last-picture.c` keeps the last picture on the frame buffer there, with its strip moving (it turns the picture's
own strip, so Windows 2000's dialog keeps its colours): LightDM
runs it as `session-cleanup-script` and `display-stopped-script`, and systemd as `ExecStop` of `lightdm.service`, and as
`ExecStartPre` between the boot screen and the logon screen, where it shows XP's or Windows 2000's "Windows is starting up..."
or Windows 7's "Please wait..."
(`/etc/systemd/system/lightdm.service.d/win4wine.conf`). With several monitors of different sizes only the cursor is hidden.
Without a Plymouth screen at shutdown, the picture goes after a second and a half, so that the computer does not wait for it.
It also removes `/run/win4wine-shutdown-SHELL.png` when a session starts, or ends without the computer going off.

"Windows is starting up..." is winlogon.exe's line 1690, in msgina's dialog with its moving strip, or on the
Welcome screen when that is on. `greeter/install.sh` makes both from your XP files
(`/usr/local/share/win4wine/greeter/starting-up-classic`, `-welcome`; the latter for the screen's present size).
With Windows 2000's logon screen it makes `starting-up-win2k` from your Windows 2000 files, and with Windows 7's,
`starting-up-win7` from your Windows 7 files, for the screen's present size: after a change of resolution, run setup
with the logon screen again.
The picture is on virtual console 62, so that the screen does not go off when the X server ends, and the next X
server starts with it (`xserver-command=win4wine-last-picture --x-server -background none`, unless LightDM's configuration has a command
already). `--x-server` starts X, but first sets the console that LightDM chose to
graphics mode, so that its text and cursor do not show at a switch of users. LightDM also runs the program as `display-setup-script`, which moves the strip on the new X server until
the logon screen draws, and as `session-setup-script`, which notes that a session started: LightDM runs
`session-cleanup-script` after a wrong password and after a switch back to a running session too, where the
picture must not come.

`greeter/install.sh --remove` takes both away. While LightDM runs, a small script stays in the program's place: that
LightDM still starts X with it until the computer restarts.

While the password is checked, the logon dialog is greyed and its strip moves. Unlock Computer and Change
Password stay as they are, as on XP.

The dialogs are dragged by their title bars, the status dialog too: at the logon from the start, and the session's
splash goes on where it was dragged to (`_WIN4WINE_DIALOG` on the root window). "Log On to Windows" comes where the
"Welcome to Windows" dialog was dragged to; the others open at their own places. "Shut Down Windows" cannot be
dragged, as on XP. A dialog that another one
opened stays behind it, with an inactive title bar.

The fields are edited as on XP: Shift with the arrows, Home and End, Ctrl with the arrows, a double click for a
word (or the whole password), Tab selects a field's text, Ctrl+C, X and V, and Ctrl+Z for the last change and back
(in a password only with `--retain-xp-insecure-behaviors`: XP brings a cleared one back for anybody).
A password is not copied. What is copied there stays there: the session's clipboard is another.

**Help** in "Welcome to Windows" opens "Logon Help" with msgina's animation of the three keys
(`greeter/rleavi.c` reads it from your `msgina.dll`).

On the Welcome screen, Ctrl+Alt+Del pressed twice opens the classic logon, for an account that is not in the list;
Cancel or Esc goes back.

The security dialog and the lock dialogs stand in front of your desktop's wallpaper. The security dialog's
Change Password changes your Linux password (through `passwd`); without one, leave the old password empty.

Ctrl+Alt+Del before logging on and unlocking is off by default:

```sh
greeter/install.sh --ctrl-alt-del on      # or off; setup.sh: --ctrl-alt-del, --no-ctrl-alt-del
```

It is also "Require users to press Ctrl+Alt+Delete" under **Advanced** in `control userpasswords2`. As on XP it
applies to the classic logon only: the Welcome screen never asks for it. Windows 2000's logon screen, if it is installed,
follows the same setting.

Two more settings in `/etc/win4wine/greeter.json`:

| Key | Values | Meaning |
| --- | --- | --- |
| `classic_logon_theme` | `"luna"` (default), `"classic"` | The dialogs' title bars and frames. |
| `fast_user_switching` | `true` (default), `false` | Switch User; off without the Welcome screen. |
| `shutdown_event_tracker` | `false` (default), `true` | The reason fields in "Shut Down Windows". |

For example:

```json
{"classic_logon": true, "classic_logon_theme": "classic", "shutdown_event_tracker": false,
 "assets": "...", "fallback": "lightdm-gtk-greeter"}
```

Keep the `assets` line your file already has. Log off and on for a change to take effect.

## Boot and shutdown screens

```sh
scripts/setup.sh --shell xp --boot-screen       # install (and Plymouth with it), or draw again; or --shell win7, win2k
scripts/setup.sh --shell xp --no-boot-screen    # back to the previous theme (any shell)
```

One Plymouth theme holds the screens of XP, Windows 7 and Windows 2000. The screens of the shell given with
`--shell` must come out; the others' are drawn too if their files are extracted (XP's and 2000's `ntoskrnl.exe`,
7's `boot/activity.bmp`), and otherwise stay as they were installed. Give Windows 7's or 2000's media once
(`--shell win7 --media ...`, `--shell win2k --media ...`) if it was set up earlier and the last ISO has moved.

### Which shell shows

- With win4wine's logon screens installed, the boot and shutdown screens follow the shell chosen in win4wine
  Settings (or with `greeter/install.sh`), without installing again. Without them, they are those of the
  `--shell` of the last run with `--boot-screen`.
- After a switch in Settings, the next boot shows the new shell, but shutting down from the session that still runs
  shows the old one's screen (`/run/win4wine-shutdown-SHELL.png`).
- ReactOS has none: the screen stays black, with the boot's questions.
- `/etc/win4wine/boot-screen/` says which shell it is. The boot image cannot read it, so on Debian and Ubuntu,
  with a `/boot` of its own (ext2, ext3 or ext4), a small script in the boot image reads `/boot/win4wine-shell`,
  mounted read-only, also before an encrypted root is unlocked.
- Elsewhere, with the screens of only one shell installed, those show. With more than one, the screen is black until the root file system is there, 8 seconds at most.
  If the boot asks something before that (a disk's password), the screen of the shell at installation shows.

XP's kernel holds the screen's colors apart from the pictures, among other data that looks like them. The table
is chosen by the colors that it gives the logo. If none suits it, the setup asks you to pick one:
`--boot-palettes` draws the logo with each it found into `~/xp-palettes`, and `--boot-palette NUMBER`
(from `palette-NUMBER.png`) installs with that one. The number is remembered for later runs with the same kernel.

With neither option, `setup.sh` leaves them as they are. `boot/install.sh`, which it runs, can also
be run by itself, and has more options: `--home` for the Home Edition progress bar, `--size 1920x1080`.

It replaces the Plymouth theme and rebuilds the initramfs. It does not edit the boot loader: the
kernel command line needs `splash` (Fedora: `rhgb`). Keep a way to boot an older kernel or a live USB,
as for any initramfs change.

If rebuilding the initramfs fails, the theme from before is put back and the initramfs is made again with it.
If that fails too, or `--no-boot-screen` does, solve what the messages say and run `--no-boot-screen` again.

On Arch with both mkinitcpio and dracut, mkinitcpio is used if it has presets (`/etc/mkinitcpio.d`), else dracut.

The shutdown pictures (XP's Welcome screen's and classic dialog, Windows 7's screen and Windows 2000's dialog)
are drawn when you install, so use `--boot-screen` again after changing the screen resolution. Of XP's two, the theme shows the one
in use: while the classic one is, `greeter/last-picture.c` leaves `/run/win4wine-classic.png` for it.

To look at the bitmaps in your kernel:

```sh
.local/bridge/boot-art --dump .local/assets/boot/ntoskrnl.exe /tmp/boot-bitmaps
```

### Windows 2000's

Measured on Windows 2000 SP4 in a virtual machine: the picture is stretched to the full screen, as a monitor
does with its 640x480; the band (rows 416 to 425) goes right 4 pixels at a time; the progress bar has 18 cells.
Here the bar fills with Plymouth's boot progress.

### Windows 7's

`w4w extract-win7` takes the pictures of the moving flag from `bootres.dll` (a file without code, whose resource is
a WIM archive with one bitmap: 105 pictures of 200x200) into `boot/activity.bmp`, and "Starting Windows" from
`winload.exe.mui` (message 9016). `boot-art --win7` writes the pictures and a 1024x768 background with the two
lines of text, in Segoe UI, or Meiryo for text that Segoe UI lacks characters of.

The theme shows the pictures at 15 a second: 0 to 104 once, then 60 to 104 again and again, stretched to the full
screen as Windows 7's 1024x768 mode is. Measured on Windows 7 SP1 x64 (English) in a virtual machine. Microsoft's
article "Engineering the Windows 7 Boot Animation" also gives 15 frames a second and the full-screen stretching
(about 14 a second were measured). The shutdown screen is `w7-splash`'s "Shutting down..." with the 18 pictures
of its ring, 50 ms each.

The flag waits until the root file system is there, so not before the right password of an encrypted disk: until then
only "Starting Windows" shows. Where the theme cannot tell, the flag comes after 8 seconds without a question.

Between the boot screen and the logon screen comes "Please wait..." with its ring, on the logon background, as on
Windows 7 SP1 (there after about 4 seconds of black). It needs win4wine's Windows 7 logon screen.

## Encrypted disks

The theme shows the question for the disk's password below the picture (on Windows 2000's, above its band).
XP's has been used on Debian 13 with an encrypted disk; not tested on other distributions.

## Not yet checked against real XP

- The classic logon dialogs were compared with XP Professional (English, 800x600, 96 DPI, not in a domain):
  other languages and font sizes follow the dialog templates.
- The Start menu's classic dialogs under Wine.
- XP's progress bar's position and speed follow ReactOS.
- The edition text ("Professional", "Home Edition") is not drawn.

## Tests

`tests/xp_classic.py` (after `bridge-wm/build.sh`) uses made-up resource files, also for Windows 2000's
and 7's `boot-art`. `tests/boot_install.py` runs `boot/install.sh` in a temporary folder, with drawings and rebuilds
that fail. `tests/setup_tool.py` has the helper's part.
