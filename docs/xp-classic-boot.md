# XP's boot screens

XP's startup and shutdown screens for Plymouth, drawn from your own XP files; no Microsoft files are in the repository.

## Requirements

The same as the XP setup, plus, for the boot screen, Plymouth with its `script` plugin
(Debian and Ubuntu: `plymouth plymouth-themes`; Fedora: `plymouth plymouth-plugin-script plymouth-plugin-label`;
Arch: `plymouth`).

## Install

`scripts/setup.sh` does it all, at the first setup or later:

```sh
scripts/setup.sh --shell xp --media /path/to/xp.iso --boot-screen               # the boot screens
```

Give `--media` once more if XP was set up before the boot screens came: they need `ntoskrnl.exe`,
which was not extracted then.

## Boot and shutdown screens

```sh
scripts/setup.sh --shell xp --boot-screen       # install (and Plymouth with it), or draw again
scripts/setup.sh --shell xp --no-boot-screen    # back to the previous theme
```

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

The shutdown picture is drawn when you install, so use `--boot-screen` again after changing the
screen resolution.

To look at the bitmaps in your kernel:

```sh
.local/bridge/boot-art --dump .local/assets/boot/ntoskrnl.exe /tmp/boot-bitmaps
```

## Encrypted disks

The theme shows the question for the disk's password below the picture. Used on Debian 13 with an encrypted
disk; not tested on other distributions.

## Not yet checked against real XP

- The progress bar's position and speed follow ReactOS.
- The edition text ("Professional", "Home Edition") is not drawn.

## Tests

`tests/xp_classic.py` (after `bridge-wm/build.sh`) uses made-up resource files. `tests/boot_install.py` runs
`boot/install.sh` in a temporary folder, with rebuilds that fail.
