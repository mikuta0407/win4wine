# XP's classic logon and boot screens

Two additions on top of v0.21.0. Both draw from your own XP files; no Microsoft files are in the repository.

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
which was not extracted then.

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
copies the sounds for the logon screen.

The security dialog and the lock dialogs stand in front of your desktop's wallpaper. The security dialog's
Change Password changes your Linux password (through `passwd`); without one, leave the old password empty.

Ctrl+Alt+Del before logging on and unlocking is off by default:

```sh
greeter/install.sh --ctrl-alt-del on      # or off; setup.sh: --ctrl-alt-del, --no-ctrl-alt-del
```

It is also "Require users to press Ctrl+Alt+Delete" under **Advanced** in `control userpasswords2`. As on XP it
applies to the classic logon only: the Welcome screen never asks for it.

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
scripts/setup.sh --shell xp --boot-screen       # install (and Plymouth with it), or draw again
scripts/setup.sh --shell xp --no-boot-screen    # back to the previous theme
```

If it asks for a color table, `--boot-palettes` draws the logo with each it found into `~/xp-palettes`,
and `--boot-palette NUMBER` (from `palette-NUMBER.png`) installs with that one. The number is remembered
for later runs with the same kernel.

With neither option, `setup.sh` leaves them as they are. `boot/install.sh`, which it runs, can also
be run by itself, and has more options: `--home` for the Home Edition progress bar, `--size 1920x1080`.

It replaces the Plymouth theme and rebuilds the initramfs. It does not edit the boot loader: the
kernel command line needs `splash` (Fedora: `rhgb`). Keep a way to boot an older kernel or a live USB,
as for any initramfs change.

If rebuilding the initramfs fails, the theme from before is put back and the initramfs is made again with it.
If that fails too, or `--no-boot-screen` does, solve what the messages say and run `--no-boot-screen` again.

On Arch with both mkinitcpio and dracut, mkinitcpio is used if it has presets (`/etc/mkinitcpio.d`), else dracut.

The shutdown picture is drawn when you install, so use `--boot-screen` again after changing the
classic logon setting or the screen resolution.

To look at the bitmaps in your kernel:

```sh
.local/bridge/boot-art --dump .local/assets/boot/ntoskrnl.exe /tmp/boot-bitmaps
```

## Encrypted disks

The theme shows the question for the disk's password below the picture. Used on Debian 13 with an encrypted
disk; not tested on other distributions.

## Not yet checked against real XP

- The classic logon dialogs' spacing is taken from the dialog templates and was not compared with XP.
- The Luna frames, and the Start menu's classic dialogs under Wine.
- The progress bar's position and speed follow ReactOS.
- The edition text ("Professional", "Home Edition") is not drawn.

## Tests

`tests/xp_classic.py` (after `bridge-wm/build.sh`) uses made-up resource files. `tests/boot_install.py` runs
`boot/install.sh` in a temporary folder, with rebuilds that fail.
