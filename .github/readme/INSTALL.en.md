# Installation

[日本語](../../INSTALL.md) · **English**

> [!WARNING]
> - Bring your own Windows ISO, and use win4wine at your own risk ([README's notes](../../README.md#caution)).
> - The setup installs packages and changes the settings of the login screen, Samba and others. Try it on a virtual machine or a test machine first ([list of the changes](setup.en.md#changes-to-the-machine)).
> - It is tested on freshly installed systems.

## Requirements

| Item | Details |
|---|---|
| OS | Debian 13 (recommended) or 12, Ubuntu 24.04 or 26.04, Fedora 45, Arch Linux (Solus is experimental; NixOS is [experimental](nixos.en.md) and installed differently) |
| CPU | x86_64 (ARM64 is [experimental](setup.en.md#arm64-machines)) |
| Free disk space | A release: 10 GB or more<br>Building from source (master, Debian 12): 40 GB or more |
| User | a normal user who can use `sudo` |
| ISO | the one for the shell you want (below) |

| Shell | ISO |
|---|---|
| Windows XP | Windows XP Professional SP3 (32-bit) |
| Windows 2000 | Windows 2000 Professional SP4 |
| Windows 7 (experimental) | Windows 7 SP1 (64-bit) |
| ReactOS | none (downloaded for you) |

- Japanese and English ISOs are supported. The language is detected.
- No desktop environment (GNOME and the like) is needed.
- On Debian 12, Wine has to be built (about 20 minutes on 4 cores).
- Image-based systems such as Fedora Silverblue are not supported.

## Installing

Run everything as the user who will log in, not as root.

### 1. Download

```sh
git clone --branch v0.22.0 https://github.com/win4wine/win4wine.git ~/win4wine
cd ~/win4wine
```

`v0.22.0` is the latest release; the others are on the [Releases](https://github.com/win4wine/win4wine/releases) page. The path must not contain spaces.

### 2. Set up

Run the command for the shell you want.

| Shell | Command |
|---|---|
| Windows XP | `scripts/setup.sh --shell xp --media /path/to/xp.iso --greeter` |
| Windows 2000 | `scripts/setup.sh --shell win2k --media /path/to/win2k.iso --greeter` |
| Windows 7 | `scripts/setup.sh --shell win7 --media /path/to/win7.iso --greeter` |
| ReactOS | `scripts/setup.sh --shell reactos --greeter` |

- `--greeter` gives the login screen that shell's look. Leave it out to keep your present login screen.
- For several shells, run it once for each.
- It is installed for you alone. With `--all-users`, XP (X11) is installed for all users of the computer ([details](setup.en.md#installing-for-all-users-xp)).
- If it fails, run the same command again. Finished steps are skipped.

### 3. Restart and log in

- With `--greeter`: choose your user and enter the password.
- Without it: choose "XP Shell (Wine, X11)" or another shell from the login screen's list of sessions.

## Usage

| To do this | Do that |
|---|---|
| Start a Linux application | Start → All Programs (their names end in "(Linux)") |
| Install a Windows program | double-click its installer, or `wine setup.exe` in a terminal |
| Switch Japanese input | Hankaku/Zenkaku or Ctrl+Space |
| Switch or add shells, update | Start → All Programs → Settings → win4wine Settings |
| Start a Windows program from another desktop or SSH | `win4wine-wine setup.exe` |

### Shells and programs

All shells share your installed programs and your data.

| Shared by all shells | Separate for each shell |
|---|---|
| installed programs and their settings | the programs that come with Windows |
| the desktop and documents | background, colors, theme and mouse pointers |
| what you added to the Start menu, file associations | Explorer's settings |

### Switching shells

Use "Shell" in win4wine Settings. With `--greeter`, the login screen's look changes along. For a shell that also has its Wayland session, "Display" chooses X11 or Wayland, also for the shell in use.
The login screen of a shell set up without `--greeter` is added by an update in win4wine Settings. Until then the login screen stays as it was when you switch (the window says so).

You can use one shell at a time. Log out before you log in to another.

## Updating

### From the desktop

Start → All Programs → Settings → "win4wine Settings" → "Update"

- It updates all installed shells.
- **Keep the Windows ISO where it was.** A new version may use more files from it. If the ISO is not there, the update changes nothing and says where to put it.
- You can go on working. The new version is used from the next login. The computer may be a little slower until the update has finished.
- XP installed for all users is updated only by the user who installed it.
- If your version has no win4wine Settings, update from a terminal as below.

### From a terminal

```sh
cd ~/win4wine
git fetch --tags
git checkout v0.22.0   # the version to update to
scripts/setup.sh --shell xp --greeter   # the options you used the first time; --media can be left out if the ISO is where it was
```

- With several shells, run `setup.sh` once for each.
- **After `git checkout`, always run `setup.sh` before you log out.** Otherwise the next login may fail.
- git reports a "detached HEAD". That is fine.

> [!IMPORTANT]
> The first login after an update can take longer than usual. Please do not turn the computer off.

### From a version with separate environments

Earlier versions kept programs and data separately for each shell. `setup.sh` merges them into the shared environment.

- **Order**: they are merged in the order in which you run `setup.sh` for the shells. Where two have the same program or file, the first one stays.
- **Disk space**: about 5 GB for the first shell and 3 GB for each further one, however large your programs and data are. Without the space nothing is merged, and the old environment stays in use. Free some space and run `setup.sh` again.
- **The old environments** are not deleted. Once everything works, delete these folders.

| Shell | Old environment |
|---|---|
| Windows XP | `~/win4wine/.local/prefix` |
| Windows 7 | `~/win4wine/.local/prefix-win7` |
| Windows 2000 | `~/win4wine/.local/prefix-win2k` |
| ReactOS | `~/win4wine/.local/prefix-reactos` |

## Changing the look and the text size

| Shell | Where |
|---|---|
| Windows XP, Windows 2000 | right-click the desktop → Properties |
| Windows 7 | right-click the desktop → Personalize |
| ReactOS | `setup.sh`'s options |

To use `setup.sh`, log out, log in on the text console (Ctrl+Alt+F2) and run one of these. Ctrl+Alt+F7 goes back to the login screen.

```sh
cd ~/win4wine
scripts/setup.sh --shell xp --theme classic            # XP's "Windows Classic" (luna goes back)
scripts/setup.sh --shell xp --dpi 120                  # larger text (96 is normal)
scripts/setup.sh --shell xp --font-smoothing cleartype # ClearType (standard goes back)
scripts/setup.sh --shell reactos --theme lautus        # another ReactOS theme
```

## Options of `setup.sh`

| Option | Meaning |
|---|---|
| `--shell NAME` | the shell: `xp`, `win2k`, `win7` or `reactos` (`xp` without this option) |
| `--media PATH` | the ISO; can be left out from the second run on |
| `--greeter` / `--no-greeter` | change the login screen / leave it (default) |
| `--wayland` | add a Wayland session too (experimental; [details](../../docs/wayland.md), in Japanese) |
| `--theme NAME` | the theme<br>XP: `luna` (default), `classic`<br>Windows 7: `basic` (default), `classic`<br>ReactOS: `classic` (default), `lautus`, `lunar`, `mizu` |
| `--dpi N` | the screen's DPI: 96 (normal), 120 and so on, from 19 to 480 |
| `--font-smoothing NAME` | font smoothing (XP only): `standard` (default), `cleartype` |
| `--classic-logon` / `--no-classic-logon` | the classic logon in place of the Welcome screen / the Welcome screen again (XP only; [details](../../docs/xp-classic-boot.md)) |
| `--boot-screen` / `--no-boot-screen` | install the startup and shutdown screens of XP, Windows 7 and Windows 2000 for Plymouth / go back (installed with the XP, Windows 7 or Windows 2000 shell; rebuilds the initramfs). Afterwards they follow the shell chosen in win4wine Settings ([details](../../docs/xp-classic-boot.md#boot-and-shutdown-screens)). If Windows 2000 was set up earlier, give `--media` once. If Windows 7 was, the boot screens need its ISO once more (`--media` if it is no longer where it was) |
| `--all-users` | install XP's X11 session for all users ([details](setup.en.md#installing-for-all-users-xp)). Later runs without it keep it so |
| `--this-user-only` | go back from `--all-users` to an installation for yourself |
| `--lang ja\|en` | ReactOS's language (your system's without this option) |

The remaining options, about building for example, are in [setup.en.md](setup.en.md#other-options).

## Troubleshooting

| Problem | What to check |
|---|---|
| Something is wrong in the session | logs: `~/.local/state/win4wine/` (the previous run's are `*.log.1`) |
| No login screen, or LightDM's usual one | log: `/var/log/lightdm/seat0-greeter.log` |
| Logging in leads back to the login screen | run `scripts/setup.sh` again with the options you used the first time |
| A plain, unfamiliar desktop with a terminal | the stand-in for a shell that crashed several times; see the logs |

If that does not help, please open an [issue](https://github.com/win4wine/win4wine/issues) with the logs.

## Uninstall

1. Log out and log in on the text console (Ctrl+Alt+F2).
2. Run these commands.

   ```sh
   cd ~/win4wine
   # Put the boot screen back (if you used --boot-screen)
   boot/install.sh --remove
   # Put the login screen back
   greeter/install.sh --remove
   # Remove the sessions
   sudo rm -f /usr/share/xsessions/{xp,win2k,windows7,reactos}-shell.desktop
   sudo rm -f /usr/share/wayland-sessions/{xp,win2k,windows7,reactos}-shell-wayland.desktop
   sudo rm -f /usr/local/bin/{xp,win2k,windows7,reactos}-shell{,-wayland}-session
   # Take back Samba's settings, the administrators' helpers and the virtual machine's screen setting
   sudo .local/bridge/samba-setup --undo
   sudo .local/bridge/account-setup --undo
   sudo rm -f /etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf
   # Remove the login screen's pictures
   sudo rm -rf /var/lib/win4wine/pictures
   # Remove the installation for all users
   sudo rm -rf /opt/win4wine /opt/win4wine-2*
   sudo rm -f /usr/local/bin/win4wine-wine
   ```

3. Delete `~/win4wine`. **Your installed Windows programs, their settings and files saved only on the Windows side go with it.** Move what you need first. With the installation for all users they are in each user's `~/.local/share/win4wine`; delete that too.

These stay; undo them by hand if you like.

- The packages that were installed (LightDM, Samba, CUPS and others)
- The groups your user joined (`sambashare`, `lpadmin` and others) and the printer "PDF"
- Settings and logs (`~/.config/win4wine`, `~/.local/state/win4wine`)
- Shared Documents of an installation for all users (`/srv/shared-documents`), with everyone's files in it

### Back to GDM or another display manager

`--greeter` makes LightDM the display manager. To go back to GNOME's GDM, run the following and restart.

```sh
sudo dpkg-reconfigure gdm3                  # Debian, Ubuntu (choose gdm3 in the list)
sudo systemctl enable --force gdm.service   # Arch Linux
```

For KDE's SDDM, use `sddm` for `gdm3` and `sddm.service` for `gdm.service`.

## More

| About | Document |
|---|---|
| Changes to the machine, the configuration file, English XP, Docker, ARM64, ntsync | [setup.en.md](setup.en.md) |
| Each shell's features and limits (in Japanese) | [Windows 2000](../../docs/win2k.md), [Windows 7](../../docs/windows7.md), [ReactOS](../../docs/reactos.md) |
| Wayland sessions (in Japanese) | [wayland.md](../../docs/wayland.md) |
| Building from source and development (in Japanese) | [development.md](../../docs/development.md) |
