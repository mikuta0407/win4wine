# Setup in detail

[日本語](../../docs/setup.md) · **English**

This adds to the [installation instructions](INSTALL.en.md). You do not need it for a normal install.

- [Changes to the machine](#changes-to-the-machine)
- [What `setup.sh` does](#what-setupsh-does)
- [Other options](#other-options)
- [Configuration file](#configuration-file)
- [Access rights of files (XP)](#access-rights-of-files-xp)
- [Japanese and English XP](#japanese-and-english-xp)
- [ntsync](#ntsync)
- [Docker](#docker)
- [ARM64 machines](#arm64-machines)

## Changes to the machine

Besides installing packages, `setup.sh` makes these changes.

| What | Change |
|---|---|
| Login screen | `--greeter` switches to LightDM. Where there is no login screen at all, LightDM is installed without it too |
| Sessions | each shell's session is registered in `/usr/share/xsessions` and the like |
| Installation for all users (XP) | with `--all-users`, copied to `/opt/win4wine` ([below](#installing-for-all-users-xp)) |
| Samba (XP) | `/etc/samba/smb.conf` is changed for shared folders (below) |
| User accounts (XP, 7) | a helper is added with which Windows' windows change Linux accounts |
| win4wine Settings | a helper is added that updates win4wine and adds shells |
| Printers | CUPS is enabled. Without a printer, "PDF", which makes PDF files, is added (not on Solus, which has no cups-pdf) |
| Virtual machines' screens | with some virtual graphics cards, the way X draws is changed (below) |
| Language | the locale of the shell's language (`ja_JP.UTF-8` or `en_US.UTF-8`) is generated |

### Samba

- `smbd` and `nmbd` no longer start at boot (if Samba was newly installed). The session starts them while a folder is shared.
- `[homes]`, `[printers]` and `[print$]` in `smb.conf` are turned off. The file as it was is kept as `smb.conf.win4wine-orig`.
- Visitors use `win4wine-net`, an account of its own that cannot log in.
- Your user joins the group that shares need (`sambashare` on Debian and Ubuntu, `usershares` on Fedora).
- Your user may start and stop `smbd` and `nmbd` (`/etc/polkit-1/rules.d/50-win4wine-samba.rules`).
- On Fedora, SELinux's `samba_enable_home_dirs` is turned on.
- Arch Linux and Solus have no `/etc/samba/smb.conf`, so sharing is not available there.

### Administrators' helpers

| File | For |
|---|---|
| `/usr/local/libexec/win4wine-account` | changing user accounts |
| `/usr/local/libexec/win4wine-setup-root` | updating, adding shells, switching the login screen |
| `/usr/share/polkit-1/actions/org.win4wine.*.policy` | the authentication for both |

Both ask for an administrator's password. Only switching to the login screen of an installed shell works without one.

Accounts made in User Accounts are for shared folders. They are not on the login screen.

### Printers

Your user joins the group that manages printers (`lpadmin` on Debian, Ubuntu and Solus, `sys` on Arch Linux and Fedora).

Add printers with Linux's Print Settings (`system-config-printer`). XP's Add Printer is hidden, because Windows drivers cannot print here.

### Virtual machines' screens

This is for QEMU's standard VGA, Hyper-V, and VirtualBox's VBoxVGA and VBoxSVGA. X's ShadowFB is turned on, which makes moving windows cheaper (`/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf`).

It applies to every X session of the machine. `--no-shadowfb` leaves it out.

## What `setup.sh` does

1. Installs the packages.
2. Sets up Wine (`.local/wine-install`).
3. Sets up the bridge, the programs that connect to Linux, such as the window manager (`.local/bridge`).
4. Takes the needed files from the ISO (`.local/assets*`).
5. Makes the shell's template (`.local/shells/<shell>`) and the Wine prefix that all shells share (`.local/shared`).
6. Writes the configuration file and registers the session.
7. Adds the login screen and the Wayland session if you asked for them.

Except for what is registered in the system, everything stays in `~/win4wine/.local`.

Wine and the bridge come from:

| Setup | Wine | Bridge |
|---|---|---|
| A release (x86_64) | downloaded | downloaded |
| A release (Debian 12) | built | built |
| A release (ARM64) | downloaded (for x86-64) | downloaded |
| master | built (about 90 minutes on 4 cores) | built |

- Downloads are checked against the release's SHA256SUMS.
- Building installs about 1.7 GB of further packages, such as compilers.
- The build's log is `.local/wine-build.log`.

### Installing for all users (XP)

With `--all-users`, XP's X11 session runs from a copy, in `/opt/win4wine`, of what was built in `~/win4wine/.local` (owned by root; `scripts/system-install.sh`). The other shells and the Wayland sessions still run from `~/win4wine`.

- Later runs of `setup.sh` keep this kind of installation without the option.
- Each user gets a small prefix of their own at the first login, `~/.local/share/win4wine/prefix`. XP's and Wine's files in it are links to `/opt/win4wine`.
- If you used XP from `~/win4wine` before, your programs are copied there once. After that, the other shells no longer share their programs with XP.
- Desktop, My Documents, My Pictures, My Music, My Videos and Downloads are your Linux folders, and Shared Documents is `/srv/shared-documents`. What the copied prefix had in them is moved there.
- `/opt/win4wine` is a link to the newest `/opt/win4wine-DATE`. A later install removes the older ones that no session uses.
- Updates and new shells are up to the user who installed it, in win4wine Settings or with `setup.sh`. The daily look for a new version also tells only that user. The other users' win4wine Settings says who updates it.
- If a session of another shell runs during an update, you may be told to log in again and run it once more.
- `win4wine-wine` runs each shell with the installation that it belongs to.

#### Going back to an installation for yourself

1. Log out of XP, and run this in a terminal of another desktop or the text console.

   ```sh
   cd ~/win4wine
   scripts/setup.sh --shell xp --this-user-only
   ```

   XP uses the prefix in `~/win4wine/.local/shared` again. It is as you left it before `--all-users`; programs installed since then have to be installed again.

   XP's X11 session then runs from the home folder of the user who ran the command. **The other users can no longer log in to XP on X11.**
2. Your files stay in the Linux folders. My Documents is your home folder again, so `Documents` is in it. Copy what XP should show on its desktop and in My Pictures and so on, for example:

   ```sh
   user=~/win4wine/.local/shared/drive_c/users/$USER
   cp -an ~/Desktop/. "$user/Desktop/"
   cp -an ~/Pictures/. "$user/Pictures/"
   cp -an /srv/shared-documents/. ~/win4wine/.local/shared/drive_c/users/Public/Documents/
   ```

   The Linux folders keep a small `desktop.ini` each, which gave them their look in XP. You can delete it.
3. When nobody needs the installation for all users any more, delete it. **Each user's programs in it, their settings and their files on drive C: go with it.** The files in the Linux folders stay.

   ```sh
   sudo rm -rf /opt/win4wine /opt/win4wine-2*
   sudo rm -f /usr/local/bin/win4wine-wine
   rm -rf ~/.local/share/win4wine/prefix        # each user
   ```

   Other users also delete `~/.config/win4wine/session.json`. `/srv/shared-documents` has everyone's files: look before you delete it.

### The Windows user folder

In a new installation, your Linux home is the user folder of Windows (`%USERPROFILE%`, `C:\users\you`).

| In Windows | Where it is |
|---|---|
| Desktop, Documents, Pictures, Music, Videos, Downloads | the same Linux folders (as `~/.config/user-dirs.dirs` says; made if missing) |
| `AppData`, Favorites and so on | outside of your home (`C:\users\you.WIN4WINE` in the prefix) |

- There is no drive `H:`. `C:\users\you` is the same folder.
- Windows programs also see the settings of Linux ones, such as `~/.gitconfig` and `~/.ssh`.
- Deleting the prefix does not delete the files in your home.
- While one of the folders cannot be used, such as a link to a disk that is not mounted, the login goes on without it. It works again when the disk is back.

An installation from before stays as it is after an update. The next time you run `setup.sh` in a terminal, it asks once whether to change. To change later, run:

```sh
scripts/setup.sh --shell xp --linux-home   # the shell you use; it is for all shells
```

With an installation for all users, this changes only the environment of the person who runs `setup.sh`. The others run this, each for themselves:

```sh
/opt/win4wine/.local/bin/w4w shared home ~/.local/share/win4wine/prefix
```

While a session runs, the change waits for the next login.

- Files that were only in the old Desktop, Pictures and so on move to the Linux folders. One whose name is taken becomes `name (2)`.
- Files and programs' settings right in the old user folder move to your home. Those whose name is taken there stay in `C:\users\you.WIN4WINE`.
- My Documents is then your Linux documents folder, not the whole home.
- Drive `H:` goes away. If a program's settings or a shortcut have a path in `H:\`, change it to `C:\users\you\`.
- **There is no command to go back.** If the installation matters to you, copy `.local/shared` first.

### Files and sessions

| Shell | Template | Configuration file (`~/.config/win4wine/`) | Session |
|---|---|---|---|
| Windows XP | `.local/shells/xp` | `session.json` | XP Shell |
| Windows 2000 | `.local/shells/win2k` | `win2k-session.json` | Windows 2000 Shell |
| Windows 7 | `.local/shells/win7` | `win7-session.json` | Windows 7 Shell |
| ReactOS | `.local/shells/reactos` | `reactos-session.json` | ReactOS Shell |

"(Wine, X11)" or "(Wine, Wayland)" follows the session's name.

When the separate environments of an earlier version are merged, files from 1 MB on are not copied. Both environments share them (as hard links, or reflinks on Btrfs and XFS). Deleting the old environment does not affect the merged one. An old environment on another disk than `~/win4wine/.local` is copied, and needs that much space.

When you switch shells, the next login exchanges only the shell's own part of the shared Wine prefix.

## Other options

| Option | Meaning |
|---|---|
| `--wine-install DIR` | use a Wine built on another machine |
| `--build-wine` | build Wine also from a release |
| `--jobs N` | parallel jobs of the build (the number of CPUs by default) |
| `--no-shadowfb` | leave a virtual machine's screen setting alone |
| `--box64-libs DIR` | on ARM64, x86-64 libraries to use instead of the downloaded ones |

## Configuration file

XP's is `~/.config/win4wine/session.json`; the other shells' are in [the table above](#files-and-sessions). Changes apply from the next login.

### Display and input

| Key | Default | Meaning |
|---|---|---|
| `locale` | the shell's language | the locale (`ja_JP.UTF-8` and so on). Windows 7 starts only in the language of its medium, or in any locale with an English medium (otherwise the log and the recovery terminal name the locale that works) |
| `input_method` | `fcitx5` for Japanese | the Japanese input method; none without this key |
| `linux_font` | `MS UI Gothic` for Japanese, `Tahoma` for English | Linux applications' font; `null` leaves it alone |
| `cursor_theme` | `win4wine-xp` | the cursor theme; `null` leaves it alone |
| `welcome_screen` | `true` | show "Welcome" and similar screens while logging in and out |
| `composite` | `true` | no black areas where a window was moved away |
| `tear_free` | automatic | no tearing (X11); automatically off on virtual machines |
| `window_snap` | `true` | snap windows to the edges of the screen (below) |

### Monitors and power

| Key | Default | Meaning |
|---|---|---|
| `outputs` | none | settings for each monitor (Wayland; below) |
| `primary` | the leftmost monitor | the monitor with the desktop and the taskbar (Wayland) |
| `dpms` | `0` | seconds until the monitor is turned off; `0` never. Windows' own power settings come first where there are any |
| `screen_saver` | `true` | use XP's screen savers (X11) |
| `lock_screen` | `true` | use the lock screen in XP's look (X11; needs `--greeter`) |
| `lock_on_suspend` | `true` | lock before the machine sleeps |
| `shutdown_command`, `reboot_command` | use `systemctl` | the commands for shutting down and restarting |

### Working with Linux

| Key | Default | Meaning |
|---|---|---|
| `linux_menu` | `true` | list Linux applications in the Start menu |
| `removable` | `true` | mount USB sticks and memory cards (needs `udisks2`) |
| `network_places` | `true` | show the network's web pages, printers and servers in My Network Places (XP; needs `avahi-daemon`) |
| `permission_prompt` | `true` | ask for an administrator's password when one is needed. With `false`, everything that needs one is refused |
| `huge_pages` | `true` | `false` saves a little memory |

### Written by `setup.sh`

| Key | Meaning |
|---|---|
| `shell` | the shell: `xp`, `win2k`, `win7` or `reactos` |
| `wine`, `prefix`, `template` | absolute paths of Wine, the shared prefix and the shell's template. Without `template`, `prefix` belongs to this shell alone |

### Finer settings

These can be given instead of `true`.

```json
{
  "outputs": {"HDMI-A-1": {"scale": 1.5}, "DP-1": {"scale": 1, "position": "2560,0"}},
  "removable": {"forget_autoplay": true},
  "network_places": {"show": ["web", "printer"], "limit": 10, "grace": 60}
}
```

- `outputs`: `scale` (without it, the shell's DPI decides; give it together with `position`), `position` and `mode` (the resolution). `wlr-randr` lists the monitors' names.
- `removable`: with `forget_autoplay`, AutoPlay's "Always do the selected action" is forgotten at each login.
- `network_places`: `show` is the kinds to show (`web`, `printer`, `ssh`, `computer`), `limit` the most entries (30 by default), and `grace` the seconds for which a device that is gone stays (60 by default).

### Snapping windows

Windows 7's shortcuts work in every shell.

| Do this | To |
|---|---|
| Win+Left / Win+Right, drag to the left or right edge | fill half of the screen |
| Win+Up, drag to the top edge | maximize |
| Win+Down | restore, minimize |
| Win+Shift+Up | maximize the height only |
| Win+Shift+Left / Win+Shift+Right | move to the next monitor |
| Win+Home, shake a window | minimize the other windows |

### Stretching small programs

With a higher DPI, Windows programs that do not follow it are stretched. They have the size of the others, but their text is a little blurred.
Games (programs that use DirectX or OpenGL) are not stretched, for that would break their full screen.
You can turn that off for a program. It takes effect when the program starts again.

```sh
cd ~/win4wine
export WINEPREFIX=$PWD/.local/shared WINE=$PWD/.local/wine-install/bin/wine
.local/bin/w4w display --scaling off --program old.exe   # do not stretch old.exe
.local/bin/w4w display --scaling on --program game.exe   # stretch a game too
.local/bin/w4w display --scaling auto --program old.exe  # as before
.local/bin/w4w display --scaling off                     # do not stretch any program
```

### Starting win4wine Settings directly

win4wine Settings is one of the Start menu's Linux applications. With `linux_menu` set to `false`, start it with:

```sh
~/.local/bin/win4wine-wine 'C:\xp\linux-apps\win4wine-settings.exe'
```

## Access rights of files (XP)

Changing a file's or folder's access rights in XP also changes its Linux permissions (POSIX ACLs and mode), for example on the Sharing tab or with "Make this folder private". Changes made on Linux, with `chmod` for example, show in XP too.

These commands save and restore the access rights on the Windows side.

```sh
.local/bin/w4w dacl-backup save ~/dacl-backup.json
.local/bin/w4w dacl-backup restore ~/dacl-backup.json
```

### `ea_inode`

`setup.sh` may show a note about `ea_inode`. On ext4 without this feature, long lists of access rights cannot always be stored in full. Only the finer access rights of shared folders are affected; everything else works.

To turn it on, **make a backup first, and unmount the file system** (for the root file system, use a live system).

```sh
findmnt -T ~                                      # your home folder's device
sudo dumpe2fs -h /dev/DEVICE | grep ea_inode      # it is on if this prints a line
sudo tune2fs -O ea_inode /dev/DEVICE
sudo e2fsck -f /dev/DEVICE
```

## Japanese and English XP

These follow the ISO's language.

| | Japanese | English |
|---|---|---|
| Locale | `ja_JP.UTF-8` | `en_US.UTF-8` |
| Japanese input | fcitx5 | none |
| Linux applications' font | MS UI Gothic | Tahoma |

- XP in other languages is set up like the English one. This is not tested.
- Using both languages on one machine is not supported.

To change the language, log out and run this on the text console.

```sh
cd ~/win4wine
mv .local/assets .local/assets-old
mv .local/shells/xp .local/shells/xp-old
scripts/setup.sh --shell xp --media /path/to/another-language-XP.iso --greeter
```

Once it works, you can delete the `-old` folders. For ReactOS, move `.local/shells/reactos` away and run it with `--lang`.

## ntsync

This Linux feature speeds up Windows programs whose threads synchronize a lot, such as games. Everyday use does not get faster. It needs Linux 6.14 or later.

```sh
sudo modprobe ntsync                                      # turn it on now
echo ntsync | sudo tee /etc/modules-load.d/ntsync.conf    # and at every start
```

It is used from the next login. To stop using it, delete `/etc/modules-load.d/ntsync.conf` and restart.

## Docker

> [!NOTE]
> This is experimental. In a container, only the ReactOS and XP shells have been tested.

The [Dockerfile](../../Dockerfile) builds win4wine with nothing but Docker (23 or later) on the machine. The first build of Wine takes long (30 minutes on 4 cores); later ones compile only what changed.

### A desktop in the browser

```sh
docker build --platform linux/amd64 -t win4wine .
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user win4wine
```

Wait for `Ready` and open <http://localhost:6080/vnc.html?autoconnect=1&resize=scale>. This is the ReactOS shell. For another, mount its ISO and name the shell (`xp`, `win2k` or `win7`). The ISO does not become part of the image.

```sh
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user \
    -v /path/to/xp.iso:/media.iso:ro win4wine xp
```

The first setup copies the ISO's contents (about 2.9 GB for Windows 7) into the volume for a while. On Linux, mount the ISO first and give the folder, and it does not.

```sh
sudo mount -o loop,ro /path/to/win7.iso /mnt
docker run --rm -it -p 127.0.0.1:6080:6080 -v win4wine:/home/user \
    -v /mnt:/media.iso:ro win4wine win7
```

| `docker run` option | Meaning |
|---|---|
| `-v win4wine:/home/user` | the volume that keeps your programs and files, shared by all shells. Use it in one container at a time |
| `-e GEOMETRY=1600x900` | the screen's size (1280x800 by default) |
| `-e SHELL_LANG=ja` | ReactOS's language, when the shell is first set up (`en` by default). Later starts keep it |
| `-e TZ=Asia/Tokyo` | the clock's time zone (UTC by default) |
| `-e VNC_PASSWORD=...` | a password. Set one before you publish the port beyond `127.0.0.1`: whoever reaches it controls the session |
| `-p 127.0.0.1:5900:5900` | for a VNC viewer |

- Logging off ends the container.
- To update, build the image again. win4wine Settings cannot update or add shells in a container. If a new version needs more files from the ISO, it says so: start it with the ISO mounted again.
- There is no sound, printing, file sharing, lock screen or Wayland session.

### Builds for another machine

This writes `wine-install`, `bridge` and `bin/w4w` to `out`, laid out as in `.local/`.

```sh
docker build --target dist --output out .                          # for this machine's CPU
docker build --target dist --output out --platform linux/arm64 .   # for ARM64
```

For ARM64, Wine is still the x86-64 one, for Box64 (next section). To build for another CPU than the machine's own, Docker needs QEMU. Docker Desktop has it; on Linux, run `docker run --privileged --rm tonistiigi/binfmt --install all`.

## ARM64 machines

> [!NOTE]
> This is experimental.

Wine for x86-64 runs under [Box64](https://github.com/ptitSeb/box64). It worked with:

| System | Box64 | Shells |
|---|---|---|
| Debian 13 (a virtual machine on an Apple M6 Mac), `setup.sh` | 0.4.4 | X11 sessions of ReactOS (Japanese), Japanese XP and Japanese Windows 7; Wayland sessions of the latter two |
| AYN Thor (Snapdragon 8 Gen 2), an OS based on Fedora 44, by hand | 0.4.5 | Wayland sessions of ReactOS, English XP and English Windows 7 |

Under FEX, the 32-bit shells did not run ([notes](../../docs/history/investigations.md), in Japanese).

### From a release

1. Install Box64 0.3.6 or later. Debian 13's package (0.3.4) is too old to run Wine. On Debian, build it like this ([other systems](https://github.com/ptitSeb/box64/blob/main/docs/COMPILE.md)):

   ```sh
   sudo apt install curl git build-essential cmake python3
   git clone --depth 1 --branch v0.4.4 https://github.com/ptitSeb/box64.git
   cd box64
   curl -fsSL https://raw.githubusercontent.com/win4wine/win4wine/master/scripts/box64-xim.patch | git apply
   cmake -B build -D ARM_DYNAREC=ON -D CMAKE_BUILD_TYPE=RelWithDebInfo
   make -C build -j"$(nproc)"
   sudo make -C build install
   ```

   `box64-xim.patch` shows the text you are composing (Japanese input, for example) in the text field. Without it, only the finished text appears.

2. Run `setup.sh` as in [INSTALL.en.md](INSTALL.en.md). It downloads the x86-64 libraries that Wine needs (Debian 13's `libunwind8` and `libgcc-s1`) to `.local/box64-libs`.

### With a Wine you built

1. Run `./wine/build.sh` on x86-64 Debian 13.
2. Copy its `.local/wine-install` to the ARM64 machine.
3. Download the libraries, and make a folder that runs it under Box64.

   ```sh
   scripts/box64-libs.sh .local/box64-libs
   scripts/box64-wine.sh /path/to/wine-install .local/wine-box64 --libs .local/box64-libs
   ```

4. Run `setup.sh` with `--wine-install .local/wine-box64`. To set everything up by hand, see "手作業での導入" in [development.md](../../docs/development.md).

- Do not replace `.local/wine-box64/bin/wine` with a link to Wine itself: that would run the x86-64 Wine directly and fail.
- The session waits 30 seconds for the shell, and longer while it uses the CPU (5 minutes in all). If that is not enough, set the first number in the configuration file, for example `"readiness_timeout": 90`.
