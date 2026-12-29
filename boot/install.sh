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
# Both rebuild the initramfs. The boot loader is not touched: Plymouth shows
# only when the kernel's command line has "splash" (Fedora: "rhgb").
# Run it as yourself after bridge-wm/build.sh; it asks for sudo.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
PATH=$PATH:/usr/sbin:/sbin
name=win4wine-xp
theme=/usr/share/plymouth/themes/$name
state=/etc/win4wine/plymouth-previous
remembered=/etc/win4wine/plymouth-palette   # "NUMBER SHA256-of-ntoskrnl.exe"
sudo() { if [[ $EUID -eq 0 ]]; then "$@"; else command sudo "$@"; fi; }
die() { printf '%s\n' "$*" >&2; exit 1; }
rebuild() {
    if command -v update-initramfs >/dev/null; then sudo update-initramfs -u
    elif command -v dracut >/dev/null; then sudo dracut --force
    elif command -v mkinitcpio >/dev/null; then sudo mkinitcpio -P
    else die 'Cannot rebuild the initramfs: rebuild it yourself'; fi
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

if [[ ${1:-} == --remove ]]; then
    [[ -d $theme ]] || die 'The XP boot screen is not installed'
    previous=$(cat "$state" 2>/dev/null || true)
    if command -v plymouth-set-default-theme >/dev/null; then
        [[ -z $previous ]] || use "$previous"
    else
        sudo update-alternatives --remove default.plymouth "$theme/$name.plymouth"
        [[ -z $previous || ! -f $previous ]] || use "$previous"
    fi
    sudo rm -rf "$theme"
    sudo rm -f "$state"
    rebuild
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
    printf 'Open the pictures in %s, then: boot/install.sh --palette NUMBER (of palette-NUMBER.png)\n' \
        "$HOME/xp-palettes"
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
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
"$root/.local/bridge/boot-art" "${edition[@]}" "${palette[@]}" "$assets/boot/ntoskrnl.exe" "$work"
# The Welcome screen's, or with the classic logon on, msgina's status dialog.
"$root/.local/bridge/xp-splash" logoff --assets "$assets" --render "$work/shutdown.png" --size "$size" --word shutdown

previous=$(current || true)
sudo install -d -m755 "$theme" /etc/win4wine
sudo install -m644 "$work"/*.png "$root/boot/$name".{plymouth,script} "$theme/"
if [[ ${#palette[@]} -gt 0 ]]; then
    printf '%s %s\n' "${palette[1]}" "$kernel" | sudo install -m644 /dev/stdin "$remembered"
fi
# Keep the first theme that was not this one, for --remove.
if [[ -n $previous && $previous != "$name" && $previous != "$theme/$name.plymouth" ]]; then
    printf '%s\n' "$previous" | sudo install -m644 /dev/stdin "$state"
fi
if ! command -v plymouth-set-default-theme >/dev/null; then
    sudo update-alternatives --install /usr/share/plymouth/themes/default.plymouth default.plymouth \
        "$theme/$name.plymouth" 100
fi
if command -v plymouth-set-default-theme >/dev/null; then use "$name"; else use "$theme/$name.plymouth"; fi
rebuild
printf 'Installed the XP boot screen; boot/install.sh --remove goes back\n'
grep -qwE 'splash|rhgb' /proc/cmdline ||
    printf 'The kernel command line has no "splash": add it in your boot loader to see the screen\n'
if command -v mkinitcpio >/dev/null && ! grep -qE '^HOOKS=.*plymouth' /etc/mkinitcpio.conf 2>/dev/null; then
    printf 'Add the "plymouth" hook to HOOKS in /etc/mkinitcpio.conf, then run mkinitcpio -P\n'
fi
