#!/bin/bash
# The startup and shutdown screens of Windows and ReactOS for Plymouth, made from your own Windows files and
# ReactOS's. Which shell's are shown follows the shell of win4wine's logon screen, so that chosen in win4wine
# Settings, without another run of this (session/setup-root.c).
#   boot/install.sh [--shell SHELL] [--home] [--size WxH] [--palette OFFSET] [ASSETS]
#                     SHELL is xp (the default), win2k or reactos: its screens must come out. Those of the other
#                     shells are drawn too, where their files are there, or stay as they were;
#                     ASSETS is w4w extract's output (default: .local/assets), and the files of Windows 2000 and
#                     ReactOS are in ASSETS-win2k and ASSETS-reactos;
#                     --home takes XP Home Edition's progress bar; --size is the
#                     shutdown screens' (default: the screen's now, or 1024x768)
#                     If it asks for a color table: boot/install.sh --palettes
#                     draws XP's logo with each it found into ~/xp-palettes, and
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
name=win4wine-xp   # since it was only XP's
shells=(xp win2k reactos)
theme=$system/usr/share/plymouth/themes/$name
state=$system/etc/win4wine/plymouth-previous
remembered=$system/etc/win4wine/plymouth-palette   # "NUMBER SHA256-of-ntoskrnl.exe"
marks=$system/etc/win4wine/boot-screen      # the shell in use, for the theme
boot_shell=$system/boot/win4wine-shell      # and for an encrypted disk's first seconds (boot/initramfs)
early=("$system/etc/initramfs-tools/hooks/win4wine-boot-screen" "$system/etc/initramfs-tools/scripts/init-top/win4wine-boot-screen")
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

# Back to the theme PREVIOUS. The theme's files and the note of PREVIOUS go
# last, when the initramfs is done: until then this can be done again.
remove() {
    local previous=$1
    if command -v plymouth-set-default-theme >/dev/null; then
        use "${previous:---reset}" || return
    else
        sudo update-alternatives --remove default.plymouth "$theme/$name.plymouth" || return
        [[ -z $previous || ! -f $previous ]] || use "$previous" || return
    fi
    sudo rm -f "${early[@]}" || return
    rebuild || return
    sudo rm -rf "$theme" "$marks" && sudo rm -f "$state" "$boot_shell"
}

if [[ ${1:-} == --remove ]]; then
    [[ -d $theme ]] || die 'The boot screens are not installed'
    [[ -n $tool ]] || die 'Found no program that rebuilds the initramfs; nothing was changed'
    remove "$(cat "$state" 2>/dev/null || true)" ||
        die 'Going back failed (see above). When that is solved, run boot/install.sh --remove again'
    printf 'Removed the boot screens\n'
    exit 0
fi

shell=xp edition=() palette=() size= list=no assets=$root/.local/assets
while (($#)); do
    case $1 in
        --shell) shell=${2:?--shell needs xp, win2k or reactos}; shift 2 ;;
        --home) edition=(--home); shift ;;
        --palette) palette=(--palette "${2:?--palette needs the number of a picture}"); shift 2 ;;
        --palettes) list=yes; shift ;;
        --size) size=${2:?--size needs WxH}; shift 2 ;;
        -*) die "Unknown option $1" ;;
        *) assets=$1; shift ;;
    esac
done
[[ " ${shells[*]} " == *" $shell "* ]] || die "--shell is one of: ${shells[*]}"
[[ $EUID -ne 0 ]] || die 'Run it as yourself, not as root: it asks for sudo'
for program in boot-art xp-splash w2k-splash ros-splash win4wine-setup-root; do
    [[ -x $root/.local/bridge/$program ]] || die "$root/.local/bridge/$program is not built: run bridge-wm/build.sh first"
done
# files_of SHELL: the folder of its files.
files_of() { if [[ $1 == xp ]]; then printf '%s' "$assets"; else printf '%s-%s' "$assets" "$1"; fi; }
kernel_of() { printf '%s/boot/ntoskrnl.exe' "$(files_of "$1")"; }
[[ -f $(kernel_of "$shell") ]] ||
    die "Missing $(kernel_of "$shell"): run scripts/setup.sh --shell $shell$([[ $shell == reactos ]] || echo ' with your Windows media (--media)') again"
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
    printf 'Installing the boot screens failed: going back to what was there\n' >&2
    if [[ ! -d $work/before ]]; then
        remove "$previous"
    else
        # It was installed already: its files as they were, and the theme in use.
        sudo rm -rf "$theme" && sudo cp -r "$work/before" "$theme" &&
            { [[ $had_marks == yes ]] || sudo rm -rf "${early[@]}" "$marks" "$boot_shell"; } &&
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
new=$work/theme
mkdir "$new"
# A picture of one pixel: the theme cannot read text, but it can see whether a picture is there.
mark() {
    printf '\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0\0\x01\0\0\0\x01\x08\x06\0\0\0\x1f\x15\xc4\x89\0\0\0\x0bIDATx\x9cc\x60\0\x02\0\0\x05\0\x01z^\xab\x3f\0\0\0\0IEND\xaeB\x60\x82'
}
# place SHELL MS: what the theme must know of the moving strip that SHELL's splash wrote to SHELL-strip-*:
# also how long each of its pictures shows.
place() {
    local x y count
    read -r x y <"$work/place" || return 0
    count=$(compgen -G "$new/$1-strip-*.png" | wc -l)
    printf '%s_strip.%s;\n' "$1" "frames = $count" "$1" "ms = $2" "$1" "x = $x" "$1" "y = $y" \
        "$1" "width = ${size%%x*}" "$1" "height = ${size#*x}" >"$new/$1-place.script"
}
draw_xp() {
    local kernel number made_for
    # A palette's number is its place in one kernel file, so it is reused only for that file.
    kernel=$(sha256sum "$(kernel_of xp)" | cut -d' ' -f1)
    if [[ ${#palette[@]} -eq 0 && -f $remembered ]]; then
        read -r number made_for <"$remembered" || true
        [[ ${made_for:-} != "$kernel" ]] || palette=(--palette "$number")
    fi
    "$root/.local/bridge/boot-art" "${edition[@]}" "${palette[@]}" --prefix xp- "$(kernel_of xp)" "$new" || return
    [[ ${#palette[@]} -eq 0 ]] || printf '%s %s\n' "${palette[1]}" "$kernel" >"$work/palette"
    # The Welcome screen's, and msgina's status dialog for the classic logon: the theme takes the one in use.
    WIN4WINE_NO_CLASSIC=1 "$root/.local/bridge/xp-splash" logoff --assets "$assets" --render "$new/xp-shutdown.png" \
        --size "$size" --word shutdown || return
    "$root/.local/bridge/w2k-splash" logoff --xp --assets "$assets" --render "$new/xp-shutdown-classic.png" --size "$size" \
        --word shutdown --render-moving "$new/xp-strip" >"$work/place" || : >"$work/place"
    place xp 40
}
draw_win2k() {
    local files lang
    files=$(files_of win2k)
    lang=$(sed -n 's/.*"lang": *"\([a-z]*\)".*/\1/p' "$files/media.json" 2>/dev/null | head -n1) || true
    "$root/.local/bridge/boot-art" --win2k --prefix win2k- "$(kernel_of win2k)" "$new" || return
    "$root/.local/bridge/w2k-splash" logoff --assets "$files" --lang "${lang:-en}" --render "$new/win2k-shutdown.png" \
        --size "$size" --word shutdown --render-moving "$new/win2k-strip" >"$work/place" || return
    place win2k 40
}
draw_reactos() {
    local files lang
    files=$(files_of reactos)
    # ReactOS's files have every language: the logon screen's.
    lang=$(sed -n 's/.*"lang": *"\([a-z]*\)".*/\1/p' "$system/etc/win4wine/reactos-greeter.json" 2>/dev/null | head -n1) || true
    "$root/.local/bridge/boot-art" --reactos --prefix reactos- "$(kernel_of reactos)" "$new" || return
    "$root/.local/bridge/ros-splash" logoff --assets "$files" --lang "${lang:-en}" --render "$new/reactos-shutdown.png" \
        --size "$size" --word shutdown --render-moving "$new/reactos-strip" >"$work/place" || return
    # msgina's goes round in 1.2 seconds: 7 pixels every 20 ms.
    place reactos 29
}
for name_of in "${shells[@]}"; do
    if [[ -f $(kernel_of "$name_of") ]] && "draw_$name_of"; then
        mark >"$new/drawn-$name_of.png"
    elif [[ $name_of == "$shell" ]]; then
        die "The screens of $shell could not be drawn; nothing was changed"
    else
        # Not without them because of a run for another shell.
        rm -f "$new/$name_of"-*
        if [[ -f $theme/drawn-$name_of.png ]]; then
            cp "$theme/$name_of"-* "$theme/drawn-$name_of.png" "$new/"
            printf 'The boot screens of %s stay as they were\n' "$name_of"
        fi
    fi
done
mark >"$new/mark.png"
cat "$new"/*-place.script >"$work/places" 2>/dev/null || true
sed "/^\/\/ PLACES/r $work/places" "$root/boot/$name.script" >"$new/$name.script"
cp "$root/boot/$name.plymouth" "$new/"

previous=$(current || true)
if [[ -d $theme ]]; then
    cp -r "$theme" "$work/before"
    [[ ! -f $state ]] || cp "$state" "$work/state"
fi
had_marks=no   # not with the theme of an earlier version, which was only XP's
[[ ! -d $marks ]] || had_marks=yes
changing=yes
sudo rm -rf "$theme"
sudo install -d -m755 "$theme" "$marks"
sudo install -m644 "$new"/* "$theme/"
if [[ $tool == update-initramfs ]]; then
    sudo install -Dm755 "$root/boot/initramfs/hook" "${early[0]}"
    sudo install -Dm755 "$root/boot/initramfs/init-top" "${early[1]}"
    [[ -f $boot_shell ]] || sudo install -Dm644 /dev/null "$boot_shell"
fi
# The shell in use now; also for a boot image that cannot ask yet.
chosen=$(sudo env WIN4WINE_TEST_ROOT="$system" "$root/.local/bridge/win4wine-setup-root" boot-screen "$shell")
mark | sudo install -m644 /dev/stdin "$theme/default-$chosen.png"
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
[[ ! -f $work/palette ]] || sudo install -m644 "$work/palette" "$remembered"
printf 'Installed the boot screens (shown now: %s); boot/install.sh --remove goes back\n' "$chosen"
grep -qwE 'splash|rhgb' /proc/cmdline ||
    printf 'The kernel command line has no "splash": add it in your boot loader to see the screen\n'
if [[ $tool == mkinitcpio ]] && ! grep -qE '^HOOKS=.*plymouth' "$system/etc/mkinitcpio.conf" 2>/dev/null; then
    printf 'Add the "plymouth" hook to HOOKS in /etc/mkinitcpio.conf, then run mkinitcpio -P\n'
fi
