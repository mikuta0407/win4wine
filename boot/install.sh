#!/bin/bash
# XP's startup and shutdown screens for Plymouth, made from your own XP files.
#   boot/install.sh [--home] [--size WxH] [--palette OFFSET] [ASSETS]
#                     ASSETS is w4w extract's output (default: .local/assets);
#                     --home takes Home Edition's progress bar; --size is the
#                     shutdown screen's (default: the screen's now, or 1024x768)
#                     If it asks for a color table: boot/install.sh --palettes
#                     draws the logo with each it found into ~/xp-palettes, and
#                     --palette takes the number in the right picture's name.
#                     That number is remembered for later runs with the same kernel
#   boot/install.sh --remove   go back to the theme used before
# Both rebuild the initramfs. If installing fails, the theme and the initramfs
# from before are put back; if that or --remove fails, --remove can be run again.
# The boot loader is not touched: Plymouth shows only when the kernel's command
# line has "splash" (Fedora: "rhgb").
# Run it as yourself after bridge-wm/build.sh; it asks for sudo.
#
# For tests (tests/boot_install.py): WIN4WINE_BOOT_ROOT is put before the
# system's paths, and only PATH is searched for the system's programs.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
system=${WIN4WINE_BOOT_ROOT:-}
[[ -n $system ]] || PATH=$PATH:/usr/sbin:/sbin
name=win4wine-xp
theme=$system/usr/share/plymouth/themes/$name
state=$system/etc/win4wine/plymouth-previous
remembered=$system/etc/win4wine/plymouth-palette   # "NUMBER SHA256-of-ntoskrnl.exe"
sudo() { if [[ $EUID -eq 0 ]]; then "$@"; else command sudo "$@"; fi; }
die() { printf '%s\n' "$*" >&2; exit 1; }
# The program that makes the initramfs. Arch may have both dracut and
# mkinitcpio: mkinitcpio's presets say that the kernels' images are its own.
initramfs_tool() {
    if command -v update-initramfs >/dev/null; then echo update-initramfs
    elif command -v mkinitcpio >/dev/null && compgen -G "$system/etc/mkinitcpio.d/*.preset" >/dev/null; then echo mkinitcpio
    elif command -v dracut >/dev/null; then echo dracut
    elif command -v mkinitcpio >/dev/null; then echo mkinitcpio
    fi
}
tool=$(initramfs_tool)
rebuild() {
    case $tool in
        update-initramfs) sudo update-initramfs -u ;;
        dracut) sudo dracut --force ;;
        mkinitcpio) sudo mkinitcpio -P ;;
    esac
}
# The theme in use, as plymouth-set-default-theme names it, or (Ubuntu, without
# that program) as update-alternatives' file.
current() {
    if command -v plymouth-set-default-theme >/dev/null; then
        plymouth-set-default-theme
    else
        update-alternatives --query default.plymouth 2>/dev/null | sed -n 's/^Value: //p'
    fi
}
use() {
    if command -v plymouth-set-default-theme >/dev/null; then
        sudo plymouth-set-default-theme "$1"
    else
        sudo update-alternatives --set default.plymouth "$1"
    fi
}

# Back to the theme PREVIOUS. The XP theme's files and the note of PREVIOUS go
# last, when the initramfs is done: until then this can be done again.
remove() {
    local previous=$1
    if command -v plymouth-set-default-theme >/dev/null; then
        use "${previous:---reset}" || return
    else
        sudo update-alternatives --remove default.plymouth "$theme/$name.plymouth" || return
        [[ -z $previous || ! -f $previous ]] || use "$previous" || return
    fi
    rebuild || return
    sudo rm -rf "$theme" && sudo rm -f "$state"
}

if [[ ${1:-} == --remove ]]; then
    [[ -d $theme ]] || die 'The XP boot screen is not installed'
    [[ -n $tool ]] || die 'Found no program that rebuilds the initramfs; nothing was changed'
    remove "$(cat "$state" 2>/dev/null || true)" ||
        die 'Going back failed (see above). When that is solved, run boot/install.sh --remove again'
    printf 'Removed the XP boot screen\n'
    exit 0
fi

edition=() palette=() size= list=no assets=$root/.local/assets
while (($#)); do
    case $1 in
        --home) edition=(--home); shift ;;
        --palette) palette=(--palette "${2:?--palette needs the number of a picture}"); shift 2 ;;
        --palettes) list=yes; shift ;;
        --size) size=${2:?--size needs WxH}; shift 2 ;;
        -*) die "Unknown option $1" ;;
        *) assets=$1; shift ;;
    esac
done
[[ $EUID -ne 0 ]] || die 'Run it as yourself, not as root: it asks for sudo'
for program in boot-art xp-splash; do
    [[ -x $root/.local/bridge/$program ]] || die "$root/.local/bridge/$program is not built: run bridge-wm/build.sh first"
done
[[ -f $assets/boot/ntoskrnl.exe ]] ||
    die "Missing $assets/boot/ntoskrnl.exe: run scripts/setup.sh with your XP media again"
if [[ $list == yes ]]; then
    "$root/.local/bridge/boot-art" --palettes "$assets/boot/ntoskrnl.exe" "$HOME/xp-palettes"
    printf 'Open the pictures in %s. With the NUMBER of the right one, palette-NUMBER.png:\n' "$HOME/xp-palettes"
    printf '  scripts/setup.sh --shell xp --boot-palette NUMBER\n  (or boot/install.sh --palette NUMBER)\n'
    exit 0
fi
command -v plymouth >/dev/null || die 'Install Plymouth first (with its script and label plugins)'
plugins=$(plymouth --get-splash-plugin-path 2>/dev/null || true)
[[ -z $plugins || -f ${plugins%/}/script.so ]] || die "Install Plymouth's script plugin first (plymouth-plugin-script, or plymouth-themes)"
if [[ -z $size ]]; then
    size=$(xrandr --current 2>/dev/null | sed -n 's/^ *\([0-9]*x[0-9]*\).*\*.*/\1/p' | head -n1 || true)
    size=${size:-1024x768}
fi
[[ $size =~ ^[0-9]+x[0-9]+$ ]] || die '--size is WIDTHxHEIGHT'

# A palette's number is its place in one kernel file, so it is reused only for that file.
kernel=$(sha256sum "$assets/boot/ntoskrnl.exe" | cut -d' ' -f1)
if [[ ${#palette[@]} -eq 0 && -f $remembered ]]; then
    read -r number made_for <"$remembered" || true
    [[ ${made_for:-} != "$kernel" ]] || palette=(--palette "$number")
fi
[[ -n $tool ]] || die 'Found no program that rebuilds the initramfs; nothing was changed'
work=$(mktemp -d)
changing=no
# At the end, however it comes: a change that was not finished is taken back.
finish() {
    local status=$?
    trap - EXIT
    set +e
    [[ $changing == no ]] || go_back
    rm -rf -- "$work"
    exit "$status"
}
go_back() {
    printf 'Installing the XP boot screen failed: going back to what was there\n' >&2
    if [[ ! -d $work/before ]]; then
        remove "$previous"
    else
        # It was installed already: its files as they were, and the theme in use.
        sudo rm -rf "$theme" && sudo cp -r "$work/before" "$theme" &&
            if [[ -f $work/state ]]; then sudo install -m644 "$work/state" "$state"; else sudo rm -f "$state"; fi &&
            { [[ -z $previous ]] || use "$previous"; } && rebuild
    fi
    if (($? == 0)); then
        printf 'The boot screen is the one from before\n' >&2
    else
        printf 'Going back failed too (see above). When that is solved, run boot/install.sh --remove, or install again\n' >&2
    fi
}
trap finish EXIT
"$root/.local/bridge/boot-art" "${edition[@]}" "${palette[@]}" "$assets/boot/ntoskrnl.exe" "$work"
# The Welcome screen's, and msgina's status dialog for the classic logon: the theme takes the one in use.
WIN4WINE_NO_CLASSIC=1 "$root/.local/bridge/xp-splash" logoff --assets "$assets" --render "$work/shutdown.png" --size "$size" --word shutdown
"$root/.local/bridge/w2k-splash" logoff --xp --assets "$assets" --render "$work/shutdown-classic.png" --size "$size" \
    --word shutdown --render-moving "$work/strip" >"$work/place" || : >"$work/place"
cp "$root/boot/$name.script" "$work/$name.script"
# The dialog's moving strip.
if read -r strip_x strip_y <"$work/place"; then
    sed -e "s/^strip_frames = 0;/strip_frames = 41;/" -e "s/^strip_x = 0;/strip_x = $strip_x;/" -e "s/^strip_y = 0;/strip_y = $strip_y;/" \
        -e "s/^screen_width = 1;/screen_width = ${size%%x*};/" -e "s/^screen_height = 1;/screen_height = ${size#*x};/" \
        "$root/boot/$name.script" >"$work/$name.script"
fi

previous=$(current || true)
if [[ -d $theme ]]; then
    cp -r "$theme" "$work/before"
    [[ ! -f $state ]] || cp "$state" "$work/state"
fi
changing=yes
sudo install -d -m755 "$theme" "$(dirname "$state")"
sudo rm -f "$theme"/strip-*.png
sudo install -m644 "$work"/*.png "$root/boot/$name.plymouth" "$work/$name.script" "$theme/"
# Keep the first theme that was not this one, for --remove.
if [[ -n $previous && $previous != "$name" && $previous != "$theme/$name.plymouth" ]]; then
    printf '%s\n' "$previous" | sudo install -m644 /dev/stdin "$state"
fi
if ! command -v plymouth-set-default-theme >/dev/null; then
    sudo update-alternatives --install "$system/usr/share/plymouth/themes/default.plymouth" default.plymouth \
        "$theme/$name.plymouth" 100
fi
if command -v plymouth-set-default-theme >/dev/null; then use "$name"; else use "$theme/$name.plymouth"; fi
rebuild
changing=no
if [[ ${#palette[@]} -gt 0 ]]; then
    printf '%s %s\n' "${palette[1]}" "$kernel" | sudo install -m644 /dev/stdin "$remembered"
fi
printf 'Installed the XP boot screen; boot/install.sh --remove goes back\n'
grep -qwE 'splash|rhgb' /proc/cmdline ||
    printf 'The kernel command line has no "splash": add it in your boot loader to see the screen\n'
if [[ $tool == mkinitcpio ]] && ! grep -qE '^HOOKS=.*plymouth' "$system/etc/mkinitcpio.conf" 2>/dev/null; then
    printf 'Add the "plymouth" hook to HOOKS in /etc/mkinitcpio.conf, then run mkinitcpio -P\n'
fi
