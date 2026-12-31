#!/bin/bash
# Set up the XP shell session on this Debian 13 machine, from a fresh install
# (Arch Linux and its derivatives such as CachyOS: the packages come from pacman;
# Fedora: from dnf; Solus, experimental: from eopkg).
#
#   scripts/setup.sh --shell xp --media PATH [--greeter | --no-greeter] [--theme luna|classic]
#                    [--dpi N] [--font-smoothing standard|cleartype] [--wayland]
#                    [--wine-install DIR | --build-wine] [--jobs N] [--box64-libs DIR]
#   scripts/setup.sh --shell reactos [--lang ja|en] [--theme T] [--greeter] [--dpi N]
#                    [--wayland] [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell win7 --media ISO [--greeter] [--theme basic|classic] [--dpi N]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell win2k --media ISO [--greeter] [--dpi N] [--wayland]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#
#   --media PATH   the user's Windows XP SP3 (x86) ISO or Windows directory; with
#                  --shell win7, the user's Windows 7 SP1 x64 ISO; with --shell win2k,
#                  the user's Windows 2000 SP4 ISO or Windows directory. A shell that is
#                  set up already remembers it: only a new place needs giving
#   --shell S      xp (the default), reactos, win7 or win2k. reactos: ReactOS's shell
#                  (classic look), downloaded from the ReactOS release, so no XP media
#                  is needed. win7 (experimental): Windows 7's shell (Windows 7 Basic)
#                  from the user's Windows 7 ISO, in the language of its media.
#                  win2k (experimental): Windows 2000's shell from the user's
#                  Windows 2000 media, in its language.
#                  Each is registered as its own session ("ReactOS Shell (Wine, X11)",
#                  "Windows 7 Shell (Wine, X11)", "Windows 2000 Shell (Wine, X11)"),
#                  beside the others that are set up
#   --lang L       ja or en: the language of the ReactOS shell and its session
#                  (default: ja when the current locale is Japanese, else en;
#                  an existing prefix keeps its language: move it away to change
#                  it); with --greeter, LightDM shows ReactOS's logon screen instead
#                  of XP's Welcome screen
#   --greeter      also make LightDM show XP's Welcome screen (greeter/), with XP's
#                  cursors; LightDM becomes the display manager. With --shell win7,
#                  Windows 7's logon screen; with --shell win2k, Windows 2000's
#   --greeter-keep the same files as --greeter, but LightDM goes on showing the screen
#                  it shows now, with its default session (what the settings tool
#                  passes where --greeter was used: the screen is chosen there)
#   --classic-logon, --no-classic-logon
#                  XP only: the "Log On to Windows" dialog of a PC with the
#                  Welcome screen turned off, or the Welcome screen again. Needs
#                  XP's logon screen (--greeter, now or in an earlier run)
#   --ctrl-alt-del, --no-ctrl-alt-del
#                  XP's classic logon only: press Ctrl+Alt+Delete before logging on
#                  and unlocking, or not (the default)
#   --boot-screen, --no-boot-screen
#                  XP only: XP's startup and shutdown screens for Plymouth
#                  (boot/install.sh; installs Plymouth and rebuilds the initramfs),
#                  or remove them. With neither, they stay as they are
#   --boot-palettes, --boot-palette N
#                  if the boot screen asks for a color table: --boot-palettes draws
#                  the logo with each into ~/xp-palettes (and installs no screen),
#                  --boot-palette installs the screens with the number of the right
#                  picture, palette-N.png, which is remembered for later runs
#   --no-greeter   keep the display manager's own login screen (the default); XP's
#                  cursors are still installed for the session
#   --theme T      luna (XP's default, the default here, with XP's Start menu) or
#                  classic (with the classic Start menu), for a new prefix; given
#                  explicitly, it is applied to an existing prefix too. For the
#                  ReactOS shell: classic (the default) or one of ReactOS's visual
#                  styles, lautus, lunar or mizu. For the Windows 7 shell: basic
#                  (Windows 7 Basic, the default) or classic (Windows Classic)
#   --dpi N        the screen's DPI as XP sets it (LogPixels): 96 (normal), 120 (large)
#                  or any value from 19 to 480; for the XP shell, the Linux
#                  applications in its session and the Welcome screen
#   --font-smoothing S
#                  XP's screen font smoothing (Display Properties, Effects): standard
#                  (XP's default) or cleartype; for the XP shell and the Linux
#                  applications in its session. Given explicitly, it is applied to an
#                  existing prefix too
#   --wayland      also build win4wine's labwc (wayland/build.sh) and register the
#                  shell's Wayland session ("XP Shell (Wine, Wayland)", and so on):
#                  per-monitor and fractional scales (session.json "outputs"),
#                  Wayland applications with the shell's frames
#   --wine-install DIR
#                  use a Wine built elsewhere with this repository's patches (the
#                  .local/wine-install of another Debian 13 machine, copied anywhere)
#                  instead of building it here
#   --build-wine   build Wine here even from a release's tag, whose release
#                  has it built (downloaded otherwise; about 1.5 hours on 4 cores)
#   --jobs N       parallel jobs for the builds (default: the number of CPUs)
#   --box64-libs DIR
#                  on ARM64 (experimental), other x86-64 libraries for Box64, which
#                  runs the release's x86-64 Wine there, than those that
#                  scripts/box64-libs.sh downloads: for example the
#                  usr/lib/x86_64-linux-gnu of an x86-64 Debian 13
#   --all-users    install the XP shell's X11 session for all users of the computer, in
#                  /opt/win4wine; later runs without this option keep it so
#   --this-user-only
#                  go back from --all-users to the session of this checkout
#   --no-shadowfb  on a virtual machine whose graphics card X draws into directly
#                  (QEMU's standard VGA, Hyper-V, VirtualBox's VBoxVGA/VBoxSVGA),
#                  do not make X draw in memory first (see "Virtual machines" below)
#   --insecure-allow-no-password
#                  accounts made in User Accounts log on without a password until they
#                  get one, and "Remove the password" works, as on XP: anyone at the
#                  computer can then log on to them, to Linux too. Without it a new
#                  account cannot log on until it has a password. Later runs keep it;
#                  sudo rm /etc/win4wine/allow-no-password ends it
#
# Run it as the user who will log in to the XP shell (not as root); it uses sudo
# for packages and system files. It builds Wine with this repository's patches,
# extracts the XP files, creates the XP prefix and registers the "XP Shell"
# session. Steps already done are skipped, so it can be run again after a failure.
# Everything it builds stays in .local/ of this checkout, and the sessions run from
# there, for this user alone. With --all-users the XP shell's X11 session runs from
# a copy of it in /opt/win4wine (scripts/system-install.sh); each user's own part,
# with links to it, is in ~/.local/share/win4wine.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
local=$root/.local
media=
shell=xp
lang=
greeter=no
greeter_keep=()
classic=
boot_screen=
cad=
boot_palette=
boot_palettes=no
jobs=$(nproc)
theme=luna
theme_given=no
dpi=
smoothing=
wayland=no
prebuilt=
build_wine=no
box64_libs=
shadowfb=yes
allow_no_password=()
system=
kept=no
while (($#)); do
    case $1 in
        --media) media=${2:?--media needs a path}; shift 2 ;;
        --shell) shell=${2:?--shell needs xp, reactos, win7 or win2k}; shift 2 ;;
        --lang) lang=${2:?--lang needs ja or en}; shift 2 ;;
        --greeter) greeter=yes; greeter_keep=(); shift ;;
        --greeter-keep) greeter=yes; greeter_keep=(--keep); shift ;;
        --no-greeter) greeter=no; greeter_keep=(); shift ;;
        --classic-logon) classic=on; shift ;;
        --no-classic-logon) classic=off; shift ;;
        --boot-screen) boot_screen=on; shift ;;
        --ctrl-alt-del) cad=on; shift ;;
        --no-ctrl-alt-del) cad=off; shift ;;
        --no-boot-screen) boot_screen=off; shift ;;
        --boot-palette) boot_palette=${2:?--boot-palette needs the number of a picture}; shift 2 ;;
        --boot-palettes) boot_palettes=yes; shift ;;
        --jobs) jobs=${2:?--jobs needs a number}; shift 2 ;;
        --theme) theme=${2:?--theme needs a theme name}; theme_given=yes; shift 2 ;;
        --dpi) dpi=${2:?--dpi needs a number}; shift 2 ;;
        --font-smoothing) smoothing=${2:?--font-smoothing needs standard or cleartype}; shift 2 ;;
        --wayland) wayland=yes; shift ;;
        --no-shadowfb) shadowfb=no; shift ;;
        --insecure-allow-no-password) allow_no_password=(--allow-no-password); shift ;;
        --all-users) system=yes; shift ;;
        --this-user-only) system=no; shift ;;
        --build-wine) build_wine=yes; shift ;;
        --box64-libs) box64_libs=$(realpath -e -- "${2:?--box64-libs needs a directory}"); shift 2 ;;
        --wine-install) prebuilt=$(realpath -e -- "${2:?--wine-install needs a directory}"); shift 2 ;;
        -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) printf 'Unknown option %s (see --help)\n' "$1" >&2; exit 2 ;;
    esac
done
[[ $shell == xp || $shell == reactos || $shell == win7 || $shell == win2k ]] ||
    { printf -- '--shell is xp, reactos, win7 or win2k\n' >&2; exit 2; }
[[ -z $classic || $shell == xp ]] || { printf -- '--classic-logon is for the XP shell\n' >&2; exit 2; }
[[ -z $boot_screen || $shell == xp ]] || { printf -- '--boot-screen is for the XP shell\n' >&2; exit 2; }
[[ -z $cad || $shell == xp ]] || { printf -- '--ctrl-alt-del is for the XP shell\n' >&2; exit 2; }
[[ -z $cad || $greeter == yes || -f /etc/win4wine/greeter.json ]] ||
    { printf -- '--ctrl-alt-del needs --greeter\n' >&2; exit 2; }
if [[ -n $boot_palette || $boot_palettes == yes ]]; then
    [[ $shell == xp ]] || { printf -- '--boot-palette is for the XP shell\n' >&2; exit 2; }
    [[ $boot_screen != off ]] || { printf -- '--no-boot-screen takes no palette\n' >&2; exit 2; }
    [[ $boot_palettes == no || ( -z $boot_palette && -z $boot_screen ) ]] ||
        { printf -- '--boot-palettes only draws the pictures: give it without the other boot options\n' >&2; exit 2; }
    [[ -z $boot_palette || $boot_palette =~ ^[0-9a-f]+$ ]] ||
        { printf -- '--boot-palette is the number in a picture'\''s name, palette-N.png\n' >&2; exit 2; }
    [[ -z $boot_palette ]] || boot_screen=on
fi
[[ $classic != on || $greeter == yes || -f /etc/win4wine/greeter.json ]] ||
    { printf -- '--classic-logon needs --greeter\n' >&2; exit 2; }
[[ $system != yes || $shell == xp ]] || { printf -- '--all-users is for the XP shell\n' >&2; exit 2; }
# Without either option the kind of install that is there stays: the X11 session's.
if [[ -z $system && $shell == xp ]] && [[ -L /opt/win4wine ]] &&
    grep -qsF 'exec /opt/win4wine/' /usr/local/bin/xp-shell-session; then
    system=yes kept=yes
fi
# lacks_media SHELL: this version wants more files from SHELL's medium than were
# extracted, and the medium is not where it was; prints that place, or an empty
# line. (Without the help files of Windows 2000's dialogs, 50, the shell does.)
lacks_media() {
    local files=$local/assets-$1 wanted have was=
    [[ -f $files/manifest.json ]] || return 1
    wanted=$(sed -n 's/^const ExtractVersion = //p' "$root/w4w/internal/extract$1/extract$1.go")
    have=$(grep -o '"extract_version": *[0-9]*' "$files/media.json" | grep -o '[0-9]*$') || have=1
    [[ $have != "$wanted" && $1/$have/$wanted != win2k/49/50 ]] || return 1
    [[ ! -f $local/media/$1 ]] || was=$(cat "$local/media/$1")
    [[ ! -e $was ]] || return 1
    printf '%s\n' "$was"
}
# An update stops for that before it changes anything. The settings tool's
# (w4w setup-tool: it gives the socket) runs this once for each shell, so all
# of them are looked at in the first run, and the checkout, which the tool has
# brought to the new version, goes back to the one that is set up. The tool's
# window shows the last line.
if [[ -n ${WIN4WINE_ROOT_FD:-} ]]; then
    for updated in win7 win2k; do
        [[ -f ${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/$updated-session.json ]] || continue
        was=$(lacks_media "$updated") || continue
        [[ $updated == win7 ]] && name='Windows 7' || name='Windows 2000'
        # (in one piece: the checkout replaces this file)
        {
            if back=$(cat "$local/setup-tool/installed" 2>/dev/null); then
                if git -C "$root" symbolic-ref -q HEAD >/dev/null; then
                    git -C "$root" reset -q --keep "$back"
                else
                    git -C "$root" checkout -q --detach "$back"
                fi
            fi || true
            if [[ ${LANG:-} == ja* ]]; then
                printf '更新には %s の ISO が必要です。次の場所に置いて、もう一度更新してください: %s\n' "$name" "${was:-（INSTALL.md を参照）}"
            else
                printf 'The update needs the %s ISO. Put it here and update again: %s\n' "$name" "${was:-(see INSTALL.md)}"
            fi
            exit 2
        }
    done
elif [[ -z $media && ( $shell == win7 || $shell == win2k ) ]] && was=$(lacks_media "$shell"); then
    printf 'This version needs more files from the ISO%s: give it with --media. Nothing was changed.\n' "${was:+ (it was $was)}" >&2
    exit 2
fi
# The medium of an earlier run, which needs not be named again; when it is gone,
# what was extracted from it is enough until a version wants more (need_media).
if [[ -z $media && $shell != reactos ]]; then
    [[ ! -f $local/media/$shell ]] || media=$(cat "$local/media/$shell")
    [[ -e $media ]] || media=
    case $shell in
        xp) extracted=$local/assets ;;
        *) extracted=$local/assets-$shell ;;
    esac
    [[ -n $media || ! -f $extracted/manifest.json ]] || media=extracted
fi
if [[ $shell == win2k ]]; then
    [[ -n $media ]] || { printf 'Give the Windows 2000 ISO with --media (see --help)\n' >&2; exit 2; }
    [[ -z $lang ]] || { printf -- '--lang is for the ReactOS shell; the Windows 2000 shell follows its media\n' >&2; exit 2; }
    [[ $theme_given == no ]] || { printf -- '--theme is not available for the Windows 2000 shell\n' >&2; exit 2; }
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
elif [[ $shell == win7 ]]; then
    [[ -n $media ]] || { printf 'Give the Windows 7 ISO with --media (see --help)\n' >&2; exit 2; }
    [[ -z $lang ]] || { printf -- '--lang is for the ReactOS shell; the Windows 7 shell follows its media\n' >&2; exit 2; }
    [[ $theme_given == yes ]] || theme=basic
    [[ $theme == basic || $theme == classic ]] ||
        { printf -- '--theme for the Windows 7 shell is basic or classic\n' >&2; exit 2; }
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
elif [[ $shell == reactos ]]; then
    [[ -z $media ]] || { printf -- '--media is for the XP shell; the ReactOS shell needs no media\n' >&2; exit 2; }
    [[ $theme_given == yes ]] || theme=classic
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
    [[ $theme =~ ^(classic|lautus|lunar|mizu)$ ]] ||
        { printf -- '--theme for the ReactOS shell is classic, lautus, lunar or mizu\n' >&2; exit 2; }
    # An existing prefix keeps the language it was made in.
    made=
    made_in=$local/shells/reactos
    [[ -f $made_in/reactos-shell.json ]] || made_in=$local/prefix-reactos
    if [[ -f $made_in/reactos-shell.json ]]; then
        # Read without w4w, which is built after the packages; the marker is
        # prefix/reactos's own JSON ("lang": "ja").
        made=$(grep -o '"lang": *"[a-z]*"' "$made_in/reactos-shell.json" | grep -o '"[a-z]*"$' | tr -d '"')
        made=${made:-en}
    fi
    if [[ -n $made && -n $lang && $lang != "$made" ]]; then
        printf '%s is in %s; move it away to make one in %s\n' "$made_in" "$made" "$lang" >&2
        exit 2
    fi
    if [[ -z $lang ]]; then
        if [[ -n $made ]]; then
            lang=$made
        else
            [[ ${LANG:-} == ja* ]] && lang=ja || lang=en
        fi
    fi
    [[ $lang == ja || $lang == en ]] || { printf -- '--lang is ja or en\n' >&2; exit 2; }
else
    [[ -z $lang ]] || { printf -- '--lang is for the ReactOS shell; the XP shell follows its media\n' >&2; exit 2; }
    [[ -n $media ]] || { printf 'Give the XP media with --media (see --help)\n' >&2; exit 2; }
fi
[[ $shell != xp || $theme == luna || $theme == classic ]] || { printf -- '--theme is luna or classic\n' >&2; exit 2; }
[[ -z $dpi || ( $dpi =~ ^[0-9]+$ && $dpi -ge 19 && $dpi -le 480 ) ]] ||
    { printf -- '--dpi is a number from 19 to 480\n' >&2; exit 2; }
[[ -z $smoothing || $smoothing == standard || $smoothing == cleartype ]] ||
    { printf -- '--font-smoothing is standard or cleartype\n' >&2; exit 2; }
if [[ $media == extracted ]]; then
    media=
elif [[ -n $media ]]; then
    media=$(realpath -e -- "$media")
fi
[[ $EUID -ne 0 ]] || { printf 'Run this as the user who will log in, not as root\n' >&2; exit 2; }
[[ $root != *[[:space:]]* ]] || { printf 'The checkout path must not contain spaces: %s\n' "$root" >&2; exit 2; }
# Releases are the tags (vX.Y.Z); master between them is work in progress.
# A warning, not an error: developers and testers set up from master too.
if command -v git >/dev/null && git -C "$root" rev-parse --git-dir >/dev/null 2>&1; then
    if release=$(git -C "$root" describe --tags --exact-match --match 'v[0-9]*' HEAD 2>/dev/null); then
        printf 'win4wine %s\n' "$release"
    else
        printf 'Warning: this checkout (%s) is not a release, and may not work yet.\n' \
            "$(git -C "$root" describe --tags --always 2>/dev/null)" >&2
        printf '  For a release: git fetch --tags && git checkout vX.Y.Z (see INSTALL.md, "Updating")\n' >&2
    fi
fi
# Debian 13 is the tested system; Arch Linux and its derivatives (CachyOS,
# EndeavourOS, ...) get their packages from pacman instead of apt, Fedora
# from dnf. Image-based systems (Fedora Silverblue, Kinoite, Bazzite, ...)
# cannot take the session's files in /usr.
if [[ -e /run/ostree-booted ]]; then
    printf 'This is an image-based system (%s): /usr is read-only, so the session cannot be installed here.\n' \
        "$(. /etc/os-release; echo "$PRETTY_NAME")" >&2
    exit 2
fi
# On NixOS the system belongs to nix/module.nix: win4wine-setup (nix/) runs this
# in a copy of the checkout with everything built, which .win4wine-nix marks, and
# this makes only what is the user's: the files of the medium and the prefixes.
if [[ -f $root/.win4wine-nix ]]; then
    distro=nixos
    [[ $greeter == no ]] || { printf -- '--greeter is not available on NixOS\n' >&2; exit 2; }
    ((!${#allow_no_password[@]})) || { printf -- '--insecure-allow-no-password is not available on NixOS\n' >&2; exit 2; }
    [[ $system != yes ]] || { printf -- '--all-users is not available on NixOS\n' >&2; exit 2; }
elif [[ -e /etc/NIXOS ]]; then
    printf 'On NixOS win4wine is a module, and win4wine-setup sets up a shell: see docs/nixos.md\n' >&2
    exit 2
elif command -v eopkg >/dev/null && [[ $(. /etc/os-release; echo "${ID:-}") == solus ]]; then
    # Before pacman: Solus's package "pacman" is the Pac-Man game.
    distro=solus
    printf 'Warning: Solus is experimental\n' >&2
    [[ $greeter == no ]] || { printf -- '--greeter is not available on Solus yet\n' >&2; exit 2; }
    [[ $wayland == no ]] || { printf -- '--wayland is not available on Solus yet\n' >&2; exit 2; }
elif command -v pacman >/dev/null && ! command -v apt-get >/dev/null; then
    distro=arch
elif command -v dnf >/dev/null && ! command -v apt-get >/dev/null; then
    distro=fedora
else
    distro=debian
    if ! grep -q '^VERSION_CODENAME=trixie' /etc/os-release; then
        printf 'Warning: written for Debian 13 (trixie); this is %s\n' "$(. /etc/os-release; echo "$PRETTY_NAME")" >&2
    fi
fi
[[ $kept == no ]] || printf 'Installing for all users, as before (--this-user-only goes back)\n'
step() { printf '\n=== %s\n' "$*"; }
# On ARM64, Box64 runs the x86-64 Wine. Asked for first, before the packages
# and downloads; not for --wine-install, whose bin/wine names its own Box64.
# BOX64_MIN: Debian 13's 0.3.4 prints Wine's version, but the first Windows
# program loses its connection to wineserver.
BOX64_MIN=0.3.6
arm64=no
[[ $(uname -m) != aarch64 && $(uname -m) != arm64 ]] || arm64=yes
if [[ $arm64 == yes && -z $prebuilt ]]; then
    if ! command -v box64 >/dev/null; then
        printf 'Wine runs under Box64 on ARM64: install Box64 %s or later and run this again (see docs/setup.md, "ARM64")\n' \
            "$BOX64_MIN" >&2
        exit 1
    fi
    box64_version=$(box64 --version 2>/dev/null | grep -om1 'v[0-9][0-9.]*' | tr -d v) || box64_version=
    if [[ -n $box64_version && $(printf '%s\n' "$BOX64_MIN" "$box64_version" | sort -V | head -n 1) != "$BOX64_MIN" ]]; then
        printf '%s is Box64 %s, which cannot run this Wine: install %s or later and run this again (see docs/setup.md, "ARM64")\n' \
            "$(command -v box64)" "$box64_version" "$BOX64_MIN" >&2
        exit 1
    fi
fi
need_media() {
    [[ -n $media ]] || { printf 'This version needs more files from the ISO: give it with --media\n' >&2; exit 2; }
}
# Japanese input (session.json "input_method": "fcitx5"), only for a Japanese
# shell: the packages also start fcitx5 in the other desktops of the machine
# (its autostart entry), where its own layout (us) replaces the desktop's.
# Also a system Japanese font: Linux applications use the shell's fonts in the
# prefix, but sandboxed ones (Ubuntu's Firefox snap, Flatpak) cannot read them,
# and ReactOS's own fonts lack Japanese in places (the folder window's address bar).
install_input_method() {
    [[ $distro != nixos ]] || return 0
    if [[ $distro == arch ]]; then
        mapfile -t missing < <(pacman -T fcitx5 fcitx5-mozc fcitx5-gtk fcitx5-qt fcitx5-configtool noto-fonts-cjk || true)
        ((${#missing[@]} == 0)) || sudo pacman -S --needed --noconfirm "${missing[@]}"
    elif [[ $distro == fedora ]]; then
        fedora_install fcitx5 fcitx5-mozc fcitx5-gtk3 fcitx5-gtk4 fcitx5-qt5 fcitx5-qt6 fcitx5-configtool \
            google-noto-sans-cjk-fonts
    elif [[ $distro == solus ]]; then
        printf 'Japanese input is not set up on Solus yet: install fcitx5 and a Japanese font yourself\n'
    else
        missing=()
        for package in fcitx5 fcitx5-mozc fcitx5-frontend-gtk3 fcitx5-frontend-gtk4 \
                fcitx5-frontend-qt5 fcitx5-frontend-qt6 fcitx5-config-qt fonts-noto-cjk; do
            dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || missing+=("$package")
        done
        ((${#missing[@]} == 0)) ||
            sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${missing[@]}"
    fi
}
mkdir -p "$local"

# The same packages on Arch Linux (pacman). Arch's display manager is the
# target of display-manager.service.
arch_display_manager() {
    basename "$(readlink -f /etc/systemd/system/display-manager.service 2>/dev/null)" .service
}
arch_install() {
    mapfile -t missing < <(pacman -T "$@" || true)
    if ((${#missing[@]})); then
        sudo pacman -S --needed --noconfirm "${missing[@]}"
    else
        printf 'All installed\n'
    fi
}
arch_packages() {
    packages=(
        git ca-certificates xz
        # Wine's libraries (these packages have their headers too)
        libunwind libxfixes
        libx11 libxext libxrender libxrandr libxi libxcursor libxinerama libxcomposite
        # (libpulse: Wine plays through PipeWire or PulseAudio and sets the system volume)
        freetype2 fontconfig gnutls libglvnd alsa-lib libpulse dbus systemd-libs libcups
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        # (plugins-bad-libs has the reader of MPEG files, .mpg)
        gstreamer gst-plugins-base gst-plugins-good gst-plugins-bad-libs gst-plugins-ugly gst-libav
        # extraction, prefix creation (xvfb-run is in xorg-server-xvfb)
        cabextract xorg-server-xvfb xorg-xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xorg-server xorg-xsetroot xorg-setxkbmap xorg-xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c; these packages have their headers)
        libxcb glib2 gdk-pixbuf2 librsvg pango cairo wayland libxkbcommon
        # w4w (w4w/: prefix creation and media extraction): a release's binary,
        # or built with Go (installed only then)
        curl
        # My Network Places: mDNS (session/network-places.c; enable avahi-daemon.service)
        avahi
        # "Mount" on .iso files (session/iso-mount.c) and USB sticks (session/removable.c)
        udisks2 polkit
        # Network drives over SMB and sftp (gvfs), the Sharing tab (Samba's usershares)
        # (the keyring holds their saved passwords)
        gvfs gvfs-smb smbclient samba gnome-keyring
        # XP's printers are CUPS's, with a printer that makes PDFs and the Linux
        # program that adds printers. Without cups-browsed.
        cups cups-pdf system-config-printer
    )
    # 7z: 7zip, unless p7zip (which conflicts with it) already gives one
    command -v 7z >/dev/null || packages+=(7zip)
    # A sound server for Wine and the session's sounds and volume, where a minimal system has none
    command -v pipewire-pulse >/dev/null || command -v pulseaudio >/dev/null ||
        packages+=(pipewire pipewire-pulse wireplumber)
    if [[ $wayland == yes ]]; then
        packages+=(
            # labwc and wlroots (wayland/build.sh), Xwayland, the outputs' settings
            base-devel pkgconf git meson ninja wayland-protocols wayland libxkbcommon libxml2
            cairo pango glib2 libinput pixman libpng
            librsvg libdrm mesa seatd libdisplay-info
            libliftoff lcms2 hwdata libxcb xcb-util-errors xcb-util-wm xcb-util-renderutil
            xorg-xwayland wlr-randr
        )
    fi
    if [[ $greeter == yes ]]; then
        # (Arch's lightdm has the liblightdm-gobject the logon screens load)
        packages+=(lightdm lightdm-gtk-greeter)
    elif [[ -z $(arch_display_manager) ]]; then
        # No display manager yet: LightDM with its usual login screen.
        packages+=(lightdm lightdm-gtk-greeter)
    fi
    [[ $boot_screen != on ]] || packages+=(plymouth)
    arch_install "${packages[@]}"
    if [[ $(arch_display_manager) != lightdm ]] && [[ $greeter == yes || -z $(arch_display_manager) ]]; then
        printf 'Making LightDM the display manager (it was %s)\n' "$(arch_display_manager || true)"
        sudo systemctl enable --force lightdm.service
    fi
}

# The same packages on Fedora (dnf), whose display manager is also the target
# of display-manager.service.
fedora_install() {
    local package missing=()
    for package in "$@"; do
        rpm -q --whatprovides "$package" >/dev/null 2>&1 || missing+=("$package")
    done
    if ((${#missing[@]})); then
        sudo dnf install -y --setopt=install_weak_deps=False "${missing[@]}"
    else
        printf 'All installed\n'
    fi
}
fedora_packages() {
    packages=(
        git ca-certificates
        # Wine's libraries
        # (pulseaudio-libs: Wine plays through PipeWire or PulseAudio and sets the system volume)
        libX11 libXext libXrender libXrandr libXi libXcursor libXinerama libXcomposite libXfixes
        freetype fontconfig gnutls libglvnd-glx libglvnd-egl alsa-lib pulseaudio-libs
        dbus-libs systemd-libs cups-libs libunwind
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        # (plugins-bad has the reader of MPEG files, .mpg)
        gstreamer1 gstreamer1-plugins-base gstreamer1-plugins-good
        gstreamer1-plugins-bad-free gstreamer1-plugins-ugly-free gstreamer1-plugin-libav
        # extraction, prefix creation
        cabextract xorg-x11-server-Xvfb xorg-x11-xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xorg-x11-server-Xorg xorg-x11-drv-libinput xsetroot setxkbmap xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c)
        libxcb glib2 gdk-pixbuf2 librsvg2 pango cairo libwayland-client libxkbcommon
        # w4w (w4w/: prefix creation and media extraction): a release's binary,
        # or built with Go (installed only then)
        curl xz
        # My Network Places: mDNS (session/network-places.c)
        avahi nss-mdns
        # "Mount" on .iso files (session/iso-mount.c) and USB sticks (session/removable.c)
        udisks2 polkit
        # Network drives over SMB and sftp (gvfs), the Sharing tab (Samba's usershares)
        # (the keyring holds their saved passwords)
        gvfs gvfs-smb gvfs-fuse samba-client samba samba-usershares gnome-keyring gnome-keyring-pam
        # XP's printers are CUPS's, with a printer that makes PDFs and the Linux
        # program that adds printers.
        cups cups-pdf system-config-printer
    )
    command -v 7z >/dev/null || packages+=(7zip)
    # A sound server for Wine and the session's sounds and volume, where a minimal system has none
    command -v pipewire-pulse >/dev/null || command -v pulseaudio >/dev/null ||
        packages+=(pipewire pipewire-pulseaudio wireplumber)
    if [[ $wayland == yes ]]; then
        packages+=(
            # labwc and wlroots (wayland/build.sh), Xwayland, the outputs' settings
            gcc gcc-c++ make pkgconf-pkg-config git
            glib2-devel gdk-pixbuf2-devel pango-devel cairo-devel libxcb-devel
            meson ninja-build wayland-protocols-devel wayland-devel libxkbcommon-devel libxml2-devel
            libinput-devel pixman-devel libpng-devel librsvg2-devel libdrm-devel
            mesa-libgbm-devel mesa-libEGL-devel mesa-libGLES-devel libseat-devel libdisplay-info-devel
            libliftoff-devel lcms2-devel hwdata hwdata-devel
            xcb-util-errors-devel xcb-util-wm-devel xcb-util-renderutil-devel
            xorg-x11-server-Xwayland xorg-x11-server-Xwayland-devel wlr-randr
        )
    fi
    if [[ $greeter == yes ]]; then
        # (the logon screens load liblightdm-gobject; lightdm-gtk is their fallback)
        packages+=(lightdm lightdm-gtk lightdm-gobject)
    elif [[ -z $(arch_display_manager) ]]; then
        # No display manager yet: LightDM with its usual login screen.
        packages+=(lightdm lightdm-gtk)
    fi
    [[ $boot_screen != on ]] || packages+=(plymouth plymouth-plugin-script plymouth-plugin-label)
    fedora_install "${packages[@]}"
    if [[ $(arch_display_manager) != lightdm ]] && [[ $greeter == yes || -z $(arch_display_manager) ]]; then
        printf 'Making LightDM the display manager (it was %s)\n' "$(arch_display_manager || true)"
        sudo systemctl enable --force lightdm.service
    fi
    # A server install starts in text mode.
    [[ $(systemctl get-default) == graphical.target ]] || sudo systemctl set-default graphical.target
}

# The same packages on Solus (eopkg).
solus_install() {
    local package installed missing=()
    installed=$(eopkg list-installed -N | awk '{ print $1 }')
    for package in "$@"; do
        grep -qxF -- "$package" <<< "$installed" || missing+=("$package")
    done
    if ((${#missing[@]})); then
        sudo eopkg install -y "${missing[@]}"
    else
        printf 'All installed\n'
    fi
}
solus_packages() {
    packages=(
        git ca-certs curl xz
        # Wine's libraries (pulseaudio has libpulse; the sound server is PipeWire)
        libx11 libxext libxrender libxrandr libxi libxcursor libxinerama libxcomposite libxfixes
        freetype2 fontconfig libgnutls libglvnd alsa-lib pulseaudio dbus systemd libunwind
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        gstreamer gstreamer-plugins-base gstreamer-plugins-good gstreamer-plugins-bad
        gstreamer-plugins-ugly gstreamer-plugin-libav
        # extraction, prefix creation
        cabextract 7zip xorg-server-xvfb xauth
        # the session: X, root cursor, keyboard layout, Mouse Properties' settings
        # (xinput). Solus has no xterm.
        xorg-server xorg-driver-input-libinput xsetroot setxkbmap xinput
        # the programs in C (bridge-wm/*.c, session/*.c, greeter/*.c)
        libxcb glib2 gdk-pixbuf librsvg pango libcairo wayland libxkbcommon
        # My Network Places, "Mount" and USB sticks, network drives (samba has smbclient)
        avahi nss-mdns udisks polkit gvfs samba
        # Printers. Solus has no cups-pdf.
        cups system-config-printer
        pipewire wireplumber
    )
    solus_install "${packages[@]}"
    command -v xterm >/dev/null ||
        printf 'Warning: Solus has no xterm: the recovery terminal and the messages of the session do not show\n' >&2
    # Solus's display manager is the target of display-manager.service in /usr/lib.
    systemctl cat display-manager.service >/dev/null 2>&1 ||
        printf 'Warning: there is no display manager; install one to log in to the session\n' >&2
}

# debian_install NAME...: those that are missing, where NAME may be a library
# that the 64-bit time_t transition (Debian 13, Ubuntu 24.04) renamed to NAMEt64
debian_install() {
    local package names=()
    missing=()
    for package in "$@"; do
        [[ -n $package ]] || continue
        # (dpkg-query fails when it does not know one of the two names)
        [[ $(dpkg-query -W -f='${Status}\n' "$package" "${package}t64" 2>/dev/null) == *'install ok installed'* ]] ||
            missing+=("$package")
    done
    if ((${#missing[@]} == 0)); then
        printf 'All installed\n'
        return
    fi
    sudo apt-get update
    for package in "${missing[@]}"; do
        if [[ $package == lib* && $package != *-dev ]] && apt-cache show "${package}t64" >/dev/null 2>&1; then
            package=${package}t64
        fi
        names+=("$package")
    done
    sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${names[@]}"
}
# What building Wine and .local/bridge here needs besides: compilers and
# headers, about 1.7 GB. Only then: a release has them built.
build_ready=no
build_packages() {
    [[ $build_ready == no ]] || return 0
    build_ready=yes
    printf 'Installing what building needs\n'
    if [[ $distro == arch ]]; then
        # (i686 and x86_64 MinGW: Wine's PE modules, the Win32 helpers)
        arch_install base-devel flex bison pkgconf gettext mingw-w64-gcc
    elif [[ $distro == fedora ]]; then
        # (glibc-static: libc.a, which Debian and Arch have with their C library's
        # headers. Wine's configure links wine-preloader with -static-pie only
        # where an empty program links so; its other way is the likely cause of the failed link here)
        fedora_install gcc gcc-c++ glibc-static make flex bison pkgconf-pkg-config gettext mingw32-gcc mingw64-gcc \
            libX11-devel libXext-devel libXrender-devel libXrandr-devel libXi-devel libXcursor-devel \
            libXinerama-devel libXcomposite-devel \
            freetype-devel fontconfig-devel gnutls-devel libglvnd-devel alsa-lib-devel pulseaudio-libs-devel \
            dbus-devel systemd-devel cups-devel gstreamer1-devel gstreamer1-plugins-base-devel \
            libxcb-devel glib2-devel gdk-pixbuf2-devel pango-devel cairo-devel
    elif [[ $distro == solus ]]; then
        # The component system.devel: Solus's basic development tools (gcc, make, flex, gettext, ...)
        if [[ $(eopkg list-available -N -U -c system.devel) == *' - '* ]]; then
            sudo eopkg install -y -c system.devel
        fi
        solus_install mingw-w64 mingw-w64-gcc mingw-w64-binutils mingw-w64-32bit \
            libx11-devel libxext-devel libxrender-devel libxrandr-devel libxi-devel libxcursor-devel \
            libxinerama-devel libxcomposite-devel libxfixes-devel \
            freetype2-devel fontconfig-devel libgnutls-devel libglvnd-devel alsa-lib-devel pulseaudio-devel \
            cups-devel gstreamer-devel gstreamer-plugins-base-devel \
            libxcb-devel glib2-devel gdk-pixbuf-devel pango-devel libcairo-devel wayland-devel
        # mingw-w64-binutils adds this folder to PATH, but only from the next login on.
        [[ :$PATH: == *:/usr/share/mingw-w64/bin:* ]] || export PATH=$PATH:/usr/share/mingw-w64/bin
    else
        # (gettext: msgfmt, for Wine's own programs and dialogs in the session's
        # language; libxcomposite-dev: Direct3D and OpenGL drawn into child windows,
        # e.g. Windows 7's card games)
        debian_install build-essential flex bison pkg-config gettext gcc-mingw-w64-i686 gcc-mingw-w64-x86-64 \
            libx11-dev libxext-dev libxrender-dev libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev \
            libxcomposite-dev libfreetype-dev libfontconfig-dev libgnutls28-dev libgl-dev libasound2-dev \
            libpulse-dev libdbus-1-dev libudev-dev libcups2-dev \
            libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
            libxcb1-dev libxcb-composite0-dev libxcb-damage0-dev libxcb-shape0-dev libxcb-xtest0-dev \
            libxcb-randr0-dev libxcb-present-dev libxcb-render0-dev libxcb-xfixes0-dev \
            libglib2.0-dev libgdk-pixbuf-2.0-dev libcairo2-dev libpango1.0-dev
    fi
}

step 'Packages'
if [[ $distro == arch ]]; then
    arch_packages
elif [[ $distro == fedora ]]; then
    fedora_packages
elif [[ $distro == solus ]]; then
    solus_packages
elif [[ $distro == nixos ]]; then
    printf 'NixOS: from the configuration of the system\n'
else
    packages=(
        git ca-certificates
        # Wine's libraries (libcups2 is libcups2t64 on Debian 13: debian_install)
        # (libpulse0: Wine plays through PipeWire or PulseAudio and sets the system volume)
        libx11-6 libxext6 libxrender1 libxrandr2 libxi6 libxcursor1 libxinerama1 libxcomposite1 libxfixes3
        libfreetype6 libfontconfig1 libgnutls30 libgl1 libegl1 libasound2 libpulse0 libdbus-1-3 libudev1 libcups2
        libunwind8
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        libgstreamer1.0-0 libgstreamer-plugins-base1.0-0
        # (plugins-ugly has the ASF reader of .wma files, plugins-bad the reader of .mpg files, libav their decoders)
        gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly gstreamer1.0-libav
        # extraction, prefix creation
        cabextract xvfb xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xserver-xorg x11-xserver-utils x11-xkb-utils xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c)
        libxcb1 libxcb-composite0 libxcb-damage0 libxcb-shape0 libxcb-xtest0 libxcb-randr0
        libxcb-present0 libxcb-render0 libxcb-xfixes0 libwayland-client0 libxkbcommon0
        libglib2.0-0 libgdk-pixbuf-2.0-0 libcairo2 libpango-1.0-0 libpangocairo-1.0-0 librsvg2-common
        # w4w (w4w/: prefix creation and media extraction): a release's binary,
        # or built with Go (installed only then)
        curl ca-certificates xz-utils
        # My Network Places: mDNS (session/network-places.c)
        avahi-daemon
        # "Mount" on .iso files (session/iso-mount.c) and USB sticks (session/removable.c),
        # without a password in the session
        udisks2 polkitd pkexec libpam-systemd
        # System Properties' Computer Name renames the computer (session/settings.c):
        # the new name resolves without /etc/hosts. Arch Linux's systemd has it.
        libnss-myhostname
        # Network drives over SMB and sftp (gvfs), the Sharing tab (Samba's usershares)
        # (the keyring holds their saved passwords)
        gvfs gvfs-backends gvfs-fuse smbclient samba gnome-keyring libpam-gnome-keyring
        # XP's printers are CUPS's, with a printer that makes PDFs and the Linux
        # program that adds printers. Without cups-browsed.
        cups cups-client printer-driver-cups-pdf system-config-printer
        locales
    )
    if [[ $wayland == yes ]]; then
        packages+=(
            # labwc and wlroots (wayland/build.sh), Xwayland, the outputs' settings
            build-essential pkg-config
            meson ninja-build wayland-protocols libwayland-dev libxkbcommon-dev libxml2-dev
            libcairo2-dev libpango1.0-dev libglib2.0-dev libinput-dev libpixman-1-dev libpng-dev
            librsvg2-dev libdrm-dev libgbm-dev libegl-dev libgles-dev libseat-dev libdisplay-info-dev
            libliftoff-dev liblcms2-dev hwdata libxcb1-dev libxcb-composite0-dev libxcb-dri3-dev
            libxcb-errors-dev libxcb-ewmh-dev libxcb-icccm4-dev libxcb-present-dev libxcb-randr0-dev
            libxcb-render0-dev libxcb-render-util0-dev libxcb-res0-dev libxcb-shm0-dev
            libxcb-xfixes0-dev libxcb-xinput-dev xwayland wlr-randr
            # (libseat built into labwc where the system's is too old: Debian 12)
            libsystemd-dev
        )
    fi
    if [[ $greeter == yes ]]; then
        # (the logon screens load liblightdm-gobject; lightdm-gtk-greeter is their fallback)
        packages+=(lightdm lightdm-gtk-greeter liblightdm-gobject-1-0)
    elif [[ ! -e /etc/X11/default-display-manager ]]; then
        # No display manager yet: LightDM with its usual login screen.
        packages+=(lightdm lightdm-gtk-greeter)
    fi
    # 7z: newer releases have it in 7zip, which only provides p7zip-full
    command -v 7z >/dev/null || packages+=(p7zip-full)
    # A sound server for Wine and the session's sounds and volume, where a
    # minimal system (a server or cloud image) has none
    command -v pipewire-pulse >/dev/null || command -v pulseaudio >/dev/null ||
        packages+=(pipewire pipewire-pulse wireplumber)
    # wlroots' optional xcb-errors (Ubuntu 24.04 has no package of it)
    if [[ " ${packages[*]} " == *' libxcb-errors-dev '* ]] && ! apt-cache show libxcb-errors-dev >/dev/null 2>&1; then
        packages=("${packages[@]/libxcb-errors-dev}")
    fi
    [[ $boot_screen != on ]] || packages+=(plymouth plymouth-themes)
    debian_install "${packages[@]}"
    # Samba runs only while something is shared (session/smb-share.c); Debian
    # starts it as soon as it is installed.
    if [[ " ${missing[*]} " == *' samba '* ]]; then
        sudo systemctl disable --now smbd.service nmbd.service
    fi
    if [[ $greeter == yes && $(cat /etc/X11/default-display-manager 2>/dev/null) != /usr/sbin/lightdm ]]; then
        printf 'Making LightDM the display manager (it was %s)\n' "$(cat /etc/X11/default-display-manager 2>/dev/null || echo none)"
        echo /usr/sbin/lightdm | sudo tee /etc/X11/default-display-manager >/dev/null
        sudo systemctl enable --force lightdm.service
    fi
fi

# A sound server installed above starts with the next logon; the user's
# systemd may outlive it (another session, lingering), so start it now when
# nothing answers yet.
if [[ -n ${XDG_RUNTIME_DIR:-} && ! -S $XDG_RUNTIME_DIR/pulse/native ]] && command -v pipewire-pulse >/dev/null; then
    systemctl --user start pipewire.socket pipewire-pulse.socket 2>/dev/null || true
fi

if [[ $distro != nixos ]]; then  # (to the end of the printers)
# Sharing a folder is a Samba usershare, which needs the group of their
# folder (from the next logon): Debian's sambashare, Fedora's usershares
# (samba-usershares). On Arch Linux and Solus usershares are not set up, and the
# Sharing tab says that sharing is unavailable. Sharing is the XP and
# Windows 2000 shells' (w4w extras and w4w win2k register its provider): the
# other shells leave Samba's configuration alone.
usershares=$(stat -c %G /var/lib/samba/usershares 2>/dev/null) || usershares=
if [[ ( $shell == xp || $shell == win2k ) && -n $usershares && $usershares != root ]] &&
        ! id -nG "$(id -un)" | tr ' ' '\n' | grep -qx "$usershares"; then
    sudo usermod -aG "$usershares" "$(id -un)"
fi
# SELinux (Fedora) keeps Samba out of home folders, where XP's shared folders are.
if [[ ( $shell == xp || $shell == win2k ) && -f /etc/samba/smb.conf ]] && command -v getsebool >/dev/null &&
        selinuxenabled 2>/dev/null && getsebool samba_enable_home_dirs 2>/dev/null | grep -q -- '--> off$'; then
    printf 'SELinux: letting Samba share folders in home folders (samba_enable_home_dirs)\n'
    sudo setsebool -P samba_enable_home_dirs on
fi
# Managing printers needs this group (Debian's and Solus's lpadmin, Arch Linux's sys), and
# then no password (from the next logon).
printers=lpadmin
[[ $distro == debian || $distro == solus ]] || printers=sys
if getent group $printers >/dev/null && ! id -nG "$(id -un)" | tr ' ' '\n' | grep -qx $printers; then
    sudo usermod -aG $printers "$(id -un)"
fi
# A PDF printer, the default when there is none; Debian makes it only while
# CUPS runs. Printing is not worth stopping the setup for.
if [[ $distro != debian ]]; then
    pdf_model=(-P /usr/share/cups/model/CUPS-PDF_opt.ppd)
else
    pdf_model=(-m lsb/usr/cups-pdf/CUPS-PDF_opt.ppd)
fi
# Its files are named after the job's title, the document's name that the
# program gave (TitlePref 1): cups-pdf's default takes the PostScript title,
# which Wine writes in the Windows code page, and a Japanese one became
# "203e_203X_..." (octal escapes).
if [[ $distro == solus ]]; then
    sudo systemctl enable --now cups.socket cups.path cups.service ||
        printf 'Warning: CUPS could not be started (see journalctl -u cups)\n' >&2
    printf 'No PDF printer: Solus has no cups-pdf\n'
elif ! { sudo systemctl enable --now cups.socket cups.path cups.service &&
       { LC_ALL=C lpstat -v 2>/dev/null | grep -q 'cups-pdf:/' ||
         sudo lpadmin -p PDF -E -v cups-pdf:/ "${pdf_model[@]}" -o printer-is-shared=no -o TitlePref-default=1; } &&
       { LC_ALL=C lpstat -d 2>/dev/null | grep -q '^system default destination:' || sudo lpadmin -d PDF; }; }; then
    printf 'Warning: the PDF printer could not be set up (see journalctl -u cups)\n' >&2
fi
# A PDF printer that an earlier setup made, with cups-pdf's default still
if LC_ALL=C lpoptions -p PDF -l 2>/dev/null | grep -q '^TitlePref/.*: \*0'; then
    sudo lpadmin -p PDF -o TitlePref-default=1 || true
fi
fi

# The Unix locale of the session and its Wine prefix, in the shell's language:
# for the XP shell that of its media (Japanese or English XP), for the
# ReactOS shell --lang.
make_locale() {
    case $lang in
        ja) locale=ja_JP.UTF-8 ;;
        de) locale=de_DE.UTF-8 ;;
        *) locale=en_US.UTF-8 ;;
    esac
    [[ $lang != ja ]] || install_input_method
    step "Locale $locale"
    if [[ $distro == nixos ]]; then
        locale -a | grep -qix "${locale%.UTF-8}.utf8" ||
            { printf 'Add "%s/UTF-8" to i18n.extraLocales in the configuration of the system\n' "$locale" >&2; exit 1; }
    elif [[ $distro == fedora ]]; then
        # Fedora has no locale-gen: each language's locales are a glibc langpack.
        fedora_install "glibc-langpack-${locale%%_*}"
    elif ! locale -a | grep -qix "${locale%.UTF-8}.utf8"; then
        sudo sed -i "s/^# *\\($locale UTF-8\\)/\\1/" /etc/locale.gen
        grep -q "^$locale UTF-8" /etc/locale.gen || echo "$locale UTF-8" | sudo tee -a /etc/locale.gen >/dev/null
        sudo locale-gen
    else
        printf '%s exists\n' "$locale"
    fi
    # Wine names files in the locale's character set: without UTF-8 (ssh to a
    # machine without LANG, as Arch Linux's sshd starts commands) the media's
    # Japanese folder names cannot be made.
    if [[ $(locale charmap 2>/dev/null) != UTF-8 ]]; then
        export LC_ALL=$locale
    fi
}

step 'Tools'
# A release checkout (its tag, with w4w/ and wine/ as tagged) takes the
# release's own builds: w4w, Wine and .local/bridge for this machine (ARM64: x86_64's Wine,
# run under Box64), which
# .github/workflows/wine.yml attaches to the release with their SHA256SUMS.
# Anything else, or a failed download, builds them here.
w4w=$local/bin/w4w
release_tag=$(git -C "$root" describe --tags --exact-match 2>/dev/null) || release_tag=
release_url=https://github.com/win4wine/win4wine/releases/download/$release_tag
# release_asset NAME DEST: the release's file NAME at DEST, checked against the
# release's SHA256SUMS
release_asset() {
    local want
    [[ -n $release_tag ]] || return 1
    if [[ ! -s $local/release-sums/$release_tag ]]; then
        mkdir -p "$local/release-sums"
        curl -fsSL --retry 3 -o "$local/release-sums/$release_tag" "$release_url/SHA256SUMS" ||
            { rm -f "$local/release-sums/$release_tag"; return 1; }
    fi
    want=$(awk -v name="$1" '$2 == name { print $1 }' "$local/release-sums/$release_tag")
    [[ -n $want ]] || return 1
    [[ -f $2 && $(sha256sum < "$2" | cut -d' ' -f1) == "$want" ]] && return 0
    mkdir -p "$(dirname "$2")"
    curl -fL --retry 3 --progress-bar -o "$2.download" "$release_url/$1" || { rm -f "$2.download"; return 1; }
    if [[ $(sha256sum < "$2.download" | cut -d' ' -f1) != "$want" ]]; then
        printf '%s does not match the release'"'"'s SHA256SUMS\n' "$1" >&2
        rm -f "$2.download"
        return 1
    fi
    mv -f "$2.download" "$2"
}
w4w_release() {
    local arch
    git -C "$root" diff --quiet HEAD -- w4w || return 1
    case $(uname -m) in
        x86_64) arch=amd64 ;;
        i?86) arch=386 ;;
        aarch64|arm64) arch=arm64 ;;
        *) return 1 ;;
    esac
    release_asset "w4w-linux-$arch" "$w4w" || return 1
    chmod 755 "$w4w"
    printf 'w4w: the %s release'"'"'s build\n' "$release_tag"
}
if [[ $distro != nixos ]] && ! w4w_release; then
    # (w4w/build.sh --go: a Go as new as w4w/go.mod asks, in PATH or one of the
    # distribution's versioned ones)
    if ! "$root/w4w/build.sh" --go >/dev/null; then
        printf 'Installing Go to build w4w\n'
        go_need=$(sed -n 's/^go \(1\.[0-9]*\).*/\1/p' "$root/w4w/go.mod")
        if [[ $distro == arch ]]; then
            sudo pacman -S --needed --noconfirm go
        elif [[ $distro == fedora ]]; then
            sudo dnf install -y golang
        elif [[ $distro == solus ]]; then
            solus_install golang
        else
            # Where golang-go is older (Ubuntu 24.04: 1.22; Debian 12: 1.19), the
            # versioned package if the system has one (Ubuntu 24.04's updates)
            go_package=golang-go
            go_candidate=$(apt-cache policy golang-go | sed -n 's/^ *Candidate: \([0-9]*:\)\{0,1\}1\.\([0-9][0-9]*\).*/\2/p')
            [[ -z $go_candidate ]] || ((go_candidate >= ${go_need#1.})) || go_package=golang-$go_need-go
            # (waits for another apt, such as the unattended upgrades just after a boot)
            sudo env DEBIAN_FRONTEND=noninteractive apt-get -o DPkg::Lock::Timeout=600 install -y \
                --no-install-recommends "$go_package" ||
                { printf 'Installing %s failed (see above); run this again when apt works\n' "$go_package" >&2; exit 1; }
        fi
        if ! "$root/w4w/build.sh" --go >/dev/null; then
            printf 'Building w4w needs Go %s or later, which the packages of this system (%s) do not have.\n' \
                "$go_need" "$(. /etc/os-release; echo "$PRETTY_NAME")" >&2
            printf '  Either set up from a release, which has w4w built: git fetch --tags && git checkout vX.Y.Z\n' >&2
            printf '  or install Go from https://go.dev/dl/ and put its bin directory in PATH, then run this again.\n' >&2
            exit 1
        fi
    fi
    "$root/w4w/build.sh"
fi
# Access lists longer than about 4 KB are kept only on a file system
# with ea_inode: ext4 without it refuses an attribute that big. A note, not an error: a home folder
# on another file system works, with shorter lists. Checked without root, with a temporary file.
if ! "$w4w" xattr-probe "$HOME"; then
    printf 'Note: on the file system of %s, very long lists of access rights of shared folders\n' "$HOME" >&2
    printf '      are not kept in full. Everything else works, and nothing needs to be done.\n' >&2
    printf '      (Ext4 without the optional ea_inode feature: see docs/setup.md)\n' >&2
fi

# extract_media WANT OUTPUT COMMAND [OPTIONS...]: `w4w COMMAND` takes the files from $media.
# An ISO that has the path WANT is read in place, mounted in a mount namespace that only
# this w4w is in: the mount goes with it, however it ends. Where that does not work
# (containers), w4w copies from the ISO to TMPDIR, kept out of a small /tmp.
# (On NixOS nothing here uses sudo.)
extract_media() {
    local want=$1 output=$2
    shift 2
    mkdir -p "$local/tmp"
    # sudo keeps little of the environment; 7z needs the locale for the names.
    set -- env PATH="$PATH" LC_ALL="${LC_ALL:-${LC_CTYPE:-${LANG:-}}}" TMPDIR="$local/tmp" "$w4w" "$@"
    if [[ ! -f $media || $distro == nixos ]] || ! sudo unshare -m true 2>/dev/null; then
        "$@" "$media" "$output"
        return
    fi
    mkdir -p "$local/tmp/iso"
    # ISO 9660 before UDF, as w4w (ExtractISO). The files' own permissions may keep the user out.
    sudo unshare -m bash -c '
        media=$1 mount=$2 want=$3 uid=$4 gid=$5 output=$6
        shift 6
        for type in "iso9660 -o overriderockperm" udf; do
            mount -t $type -o loop,ro,nosuid,nodev,mode=0444,dmode=0555 "$media" "$mount" 2>/dev/null || continue
            if [[ -n $(cd "$mount" && find . -maxdepth 2 -ipath "./$want") ]]; then
                media=$mount
                break
            fi
            umount "$mount"
        done
        exec setpriv --reuid "$uid" --regid "$gid" --init-groups "$@" "$media" "$output"
    ' bash "$media" "$local/tmp/iso" "$want" "$(id -u)" "$(id -g)" "$output" "$@"
}

# Before Wine, whose build can take hours: a medium that is not XP with SP3 ends the setup here.
if [[ $shell == xp ]]; then
    step 'XP files'
    assets=$local/assets
    if [[ -f $assets/manifest.json ]]; then
        # An earlier setup took files from any medium. They would be used again, whatever --media is now.
        "$w4w" media --check "$assets" || {
            printf 'These files are from an earlier setup. Move them and the prefix away, and run this again with the right --media:\n' >&2
            printf '    mv %s %s-old\n' "$assets" "$assets" >&2
            for made in "$local/shells/xp" "$local/prefix"; do
                [[ ! -e $made ]] || printf '    mv %s %s-old\n' "$made" "$made" >&2
            done
            exit 1
        }
        printf 'Extracted already: %s\n' "$assets"
    else
        need_media
        extract_media i386 "$assets" extract
    fi
    # Files that XP Explorer's additions brought, for an extraction made before them.
    read -r -a added <<< "$("$w4w" extract --missing "$assets")"
    # Only the boot screens need the kernel.
    if [[ -z $media && $boot_screen != on && $boot_palettes == no ]]; then
        for i in "${!added[@]}"; do
            [[ ${added[i]} != boot ]] || unset "added[i]"
        done
    fi
    if [[ -z $media && ${added[*]} =~ ^(web/wallpaper|help|web/wallpaper help)$ ]]; then
        printf 'XP'"'"'s other wallpapers or the help of the dialogs ("What'"'"'s This?") need the ISO: give it with --media to add them\n'
    elif ((${#added[@]})); then
        need_media
        printf 'Adding %s to the extraction\n' "${added[*]}"
        extract_media i386 "$assets" extract "${added[@]/#/--only=}"
    fi
    lang=$("$w4w" media --warn "$assets")
    case $lang in
        ja) name=Japanese ;;
        de) name=German ;;
        *) name=English ;;
    esac
    printf 'Windows XP in %s\n' "$name"
    make_locale
fi

step 'Wine'
wine=$local/wine-install/bin/wine
# The Wine for this machine: amd64 on x86_64, and on ARM64 under Box64
# (scripts/box64-wine.sh); 386 on i386 (untested)
case $(uname -m) in
    x86_64|aarch64|arm64) wine_arch=amd64 ;;
    i?86) wine_arch=386 ;;
    *) wine_arch= ;;
esac
# wine_built DIR: DIR is a Wine install made by wine/build.sh
wine_built() {
    [[ -x $1/bin/wine ]] && [[ -f $1/lib/wine/x86_64-windows/win4wine-controls.dll ||
                               -f $1/lib/wine/i386-windows/win4wine-controls.dll ]]
}
# A session that runs keeps the Wine it runs from: a new one waits beside it,
# as .local/wine-install.next, and the next login takes it (w4w wine-install).
wine_next=$local/wine-install.next
# All shells' sessions run in one prefix, which has the user's programs, their
# settings and the desktop. Each shell's own prefix in .local/shells is the
# template of its part there (w4w shared).
shared=$local/shared
# choose_prefix NAME OLD MARKER: the prefix to make or update for this shell:
# its template; or OLD, which its sessions ran in before (no template), while
# the disk has no room for both
choose_prefix() {
    local free need=4096
    template=$local/shells/$1 old=$2
    prefix=$template
    [[ -f $template/$3 ]] || template_new=yes
    [[ ! -f $template/$3 && -f $old/$3 ]] || return 0
    free=$(df -Pm "$local" | awk 'NR == 2 { print $4 }')
    [[ ! -f $shared/system.reg ]] || need=2048
    # What the take-over copies: files from 1 MB on are shared with OLD, on the same disk.
    if [[ $(stat -Lc %d "$old") == "$(stat -c %d "$local")" ]]; then
        need=$((need + $(find "$old/" -xdev -type f -size -1048576c -printf '%b\n' | awk '{ s += $1 } END { print int(s / 2048) }')))
    else
        need=$((need + $(du -sm "$old/" | cut -f1)))
    fi
    if ((free < need)); then
        printf 'The shells share their programs once %s has more room (%s MB are free, %s MB are needed); until then %s stays in use\n' \
            "$local" "$free" "$need" "$old"
        prefix=$old template='' template_new=no
        return 0
    fi
    # The new template takes the DPI of the prefix that it replaces.
    if [[ -z $dpi ]]; then
        dpi=$(awk '/^\[/ { in_key = index(tolower($0), "[control panel\\\\desktop]") == 1 }
                   in_key && tolower($0) ~ /^"logpixels"=dword:/ { print substr($0, index($0, ":") + 1); exit }' \
            "$old/user.reg")
        [[ -z $dpi ]] || dpi=$((16#$dpi))
        [[ $dpi != 96 ]] || dpi=
        dpi_old=$dpi
    fi
}
dpi_old=''
template_new=no
theme_asked=$theme_given
# in_use PREFIX: a Wine runs in it; one that is ending gets a few seconds
in_use() {
    local n
    for n in 1 2 3 4 5 6; do
        "$w4w" wine-install --prefix-in-use "$1" || return 1
        sleep 1
    done
}
# choose_template_wine: the Wine for what is done to $prefix from here on. A new
# one that waits for the session to end already works on the template, in which
# no session runs, from the place where it waits. The present one would take the
# template back to its own version. template_ready=no: all of it is the login's.
choose_template_wine() {
    template_wine=$wine template_ready=yes gently=()
    [[ -n $template ]] || template_ready=no
    [[ $wine_waits == yes ]] || return 0
    # On ARM64 Box64's Wine names .local/wine-install; --wine-install gives a Wine of its own.
    if [[ -z $template || $arm64 == yes || -n $prebuilt ]] || in_use "$template"; then
        template_ready=no
        return 0
    fi
    template_wine=$wine_next/bin/wine
    gently=(nice -n 10)  # the user goes on working
}
# prepare_template COMMAND...: what the login does to a shell's prefix after an update, now
prepare_template() {
    [[ $template_ready == yes ]] || return 0
    printf 'Preparing the shell (log: %s)\n' "$prefix_log"
    WIN4WINE_LOCALE=$locale "${gently[@]}" xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "$@" "$prefix" --wine "$template_wine" >> "$prefix_log" 2>&1 ||
        { tail -20 "$prefix_log" >&2; printf 'Preparing the shell failed; see %s\n' "$prefix_log" >&2; exit 1; }
    WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
}
# template_outdated PREFIX WINE: the login still has to update PREFIX for WINE
template_outdated() {
    local time
    time=$(stat -c %Y "$(dirname "$(dirname "$2")")/share/wine/wine.inf" 2>/dev/null) || return 1
    [[ $(tr -d '\r' 2>/dev/null < "$1/.update-timestamp") != "$time" ]]
}
# leave_settings: the theme, the DPI and the font smoothing cannot change under
# a running session (only Windows 7's theme can); a new template, in which none
# runs, takes them, and the next login brings them
leave_settings() {
    local left=()
    [[ $template_new == no ]] || return 0
    [[ $theme_given == no || $shell == win7 ]] || left+=(--theme)
    [[ -z $dpi ]] || left+=(--dpi)
    [[ -z $smoothing ]] || left+=(--font-smoothing)
    ((${#left[@]})) && { in_use "$shared" || in_use "${old:-$prefix}"; } || return 0
    printf 'The session is running, so %s changed nothing: log off and run this from a text console (see INSTALL.md)\n' "${left[*]}"
    dpi= smoothing=
    [[ $shell == win7 ]] || theme_given=no theme_asked=no
}
# The x86-64 libraries for Box64, unless --box64-libs gave others
box64_libraries() {
    [[ -z $box64_libs ]] || return 0
    "$root/scripts/box64-libs.sh" "$local/box64-libs" ||
        { printf 'The x86-64 libraries for Box64 could not be downloaded; run this again\n' >&2; exit 1; }
    box64_libs=$local/box64-libs
}
# wine_runs DIR: the Wine in DIR runs here; what it printed is in wine_output
wine_runs() {
    if [[ $arm64 == yes ]]; then
        box64_libraries
        wine_output=$(BOX64_LOG=0 BOX64_LD_LIBRARY_PATH=$box64_libs box64 "$1/bin/wine" --version 2>&1)
    else
        wine_output=$("$1/bin/wine" --version 2>&1)
    fi
}
# The release's Wine, built with this checkout's patches, as .local/wine-install
wine_release() {
    local name=win4wine-wine-$release_tag archive unpack
    [[ -n $release_tag && $build_wine == no && -n $wine_arch ]] || return 1
    git -C "$root" diff --quiet HEAD -- wine || return 1
    archive=$local/release-wine/$name-linux-$wine_arch.tar.xz
    printf 'Downloading the %s release'"'"'s Wine\n' "$release_tag"
    release_asset "$name-linux-$wine_arch.tar.xz" "$archive" || return 1
    unpack=$local/wine-install.unpack
    rm -rf "$unpack"
    mkdir -p "$unpack"
    tar -C "$unpack" -xJf "$archive" || { rm -rf "$unpack"; return 1; }
    if ! wine_built "$unpack/$name" ||
          [[ $(cat "$unpack/$name/win4wine-patches" 2>/dev/null) != "$patches" ]]; then
        printf 'The release'"'"'s Wine was not built with the patches of this checkout\n' >&2
        rm -rf "$unpack"
        return 1
    fi
    # Built on Debian 13: an older system's C library (Debian 12's glibc 2.36)
    # cannot run it, and Wine is built here instead.
    if ! wine_runs "$unpack/$name"; then
        if [[ $arm64 == yes ]]; then
            # (Wine is not built on ARM64)
            printf '%s\nThe release'"'"'s Wine does not run under Box64 %s with the libraries in %s\n' \
                "$wine_output" "$box64_version" "$box64_libs" >&2
            rm -rf "$unpack"
            exit 1
        fi
        printf 'The release'"'"'s Wine does not run on this system (it needs glibc %s or newer); building it here\n' 2.38 >&2
        rm -rf "$unpack"
        return 1
    fi
    rm -rf "$wine_next"
    mv "$unpack/$name" "$wine_next"
    rm -rf "$unpack" "$local/release-wine"
    "$w4w" wine-install --take "$local/wine-install" || wine_waits=yes
    wine_downloaded=yes
}
# The patches of this checkout; a build records those it was made with.
patches=$("$w4w" patch-state --digest "$root/wine/patches")
# On ARM64, .local/wine-box64 runs the x86-64 Wine in .local/wine-install
# under Box64 (scripts/box64-wine.sh), and becomes the session's Wine.
box64_wine() {
    [[ $arm64 == yes ]] || return 0
    # Its programs name .local/wine-install, whichever Wine that is.
    [[ $wine_waits == no || ! -x $local/wine-box64/bin/wine ]] || { wine=$local/wine-box64/bin/wine; return 0; }
    box64_libraries
    rm -rf "$local/wine-box64"
    "$root/scripts/box64-wine.sh" "$local/wine-install" "$local/wine-box64" --libs "$box64_libs"
    wine=$local/wine-box64/bin/wine
}
# wine_current DIR: DIR is a Wine with this checkout's patches
wine_current() { wine_built "$1" && [[ $(cat "$1/win4wine-patches" 2>/dev/null) == "$patches" ]]; }
wine_waits=no
if wine_current "$local/wine-install"; then
    rm -rf "$wine_next"  # of another checkout
elif wine_current "$wine_next"; then
    "$w4w" wine-install --take "$local/wine-install" || wine_waits=yes
fi
if [[ -n $prebuilt ]]; then
    wine_built "$prebuilt" ||
        { printf '%s is not a Wine install built by wine/build.sh\n' "$prebuilt" >&2; exit 1; }
    wine=$prebuilt/bin/wine
    printf 'Using %s: %s\n' "$prebuilt" "$("$wine" --version)"
    [[ $(cat "$prebuilt/win4wine-patches" 2>/dev/null) == "$patches" ]] ||
        printf 'Warning: %s was not built with the patches of this checkout\n' "$prebuilt" >&2
elif [[ $wine_waits == yes ]] || wine_current "$local/wine-install" || wine_release; then
    # Kept whatever its kind: a rebuild takes hours on a slow machine.
    new=$local/wine-install
    [[ $wine_waits == no ]] || new=$wine_next
    kind=$(cat "$new/win4wine-build" 2>/dev/null || echo debug)
    box64_wine
    if [[ -n ${wine_downloaded:-} ]]; then
        printf 'Downloaded: %s (the %s release'"'"'s build)\n' "$("$wine" --version)" "$release_tag"
    else
        printf 'Built: %s (%s build)\n' "$("$wine" --version)" "$kind"
    fi
    [[ $kind == release ]] ||
        printf 'For a release, smaller and faster to start, delete .local/wine-install and run this again\n'
else
    if [[ $wine_arch == amd64 && $(uname -m) != x86_64 ]]; then
        printf 'Wine for ARM64 is the x86-64 build of a release'"'"'s tag (git checkout of a tag),\n' >&2
        printf 'or one given with --wine-install (see INSTALL.md)\n' >&2
        exit 1
    fi
    if [[ -x $wine ]]; then
        printf 'The patches changed since the last build; rebuilding what they touch\n'
    fi
    build_packages
    printf 'Building Wine with %s jobs (log: .local/wine-build.log); this takes a long time\n' "$jobs"
    # Optimised, without debug symbols (wine/build.sh)
    JOBS=$jobs WIN4WINE_RELEASE=1 "$w4w" progress "$local/wine-build.log" Wine -- "$root/wine/build.sh" ||
        { tail -20 "$local/wine-build.log" >&2; printf 'Wine build failed; see .local/wine-build.log\n' >&2; exit 1; }
    "$w4w" wine-install --take "$local/wine-install" || wine_waits=yes
    "$wine" --version
fi
if [[ $wine_waits == yes ]]; then
    printf 'Programs run from the present Wine (a session?): the next login after they end takes the new one\n'
fi

step 'Bridge'
# bridge_current DIR: DIR is a bridge of this checkout's sources whose programs
# find their libraries here. Built on Debian 13; older systems build it.
bridge_state=$("$root/bridge-wm/build.sh" --state) || bridge_state=
bridge_current() {
    local program magic found
    [[ -n $bridge_state && $(cat "$1/win4wine-sources" 2>/dev/null) == "$bridge_state" ]] || return 1
    for program in "$1"/*; do
        magic=
        [[ ! -f $program ]] || IFS= read -r -N 4 magic 2>/dev/null < "$program" || true
        [[ $magic == $'\x7fELF' ]] || continue
        found=$(ldd -r "$program" 2>&1) || return 1
        ! grep -q 'not found\|undefined symbol' <<< "$found" || return 1
    done
}
# The release's .local/bridge. Each program is replaced by a new file: a
# running session keeps its own.
bridge_release() {
    local name=win4wine-bridge-$release_tag arch archive unpack=$local/bridge.unpack
    [[ -n $release_tag && -n $bridge_state ]] || return 1
    case $(uname -m) in
        x86_64) arch=amd64 ;;
        aarch64|arm64) arch=arm64 ;;
        *) return 1 ;;
    esac
    archive=$local/release-bridge/$name-linux-$arch.tar.xz
    release_asset "$name-linux-$arch.tar.xz" "$archive" || return 1
    rm -rf "$unpack"
    mkdir -p "$unpack" "$local/bridge"
    tar -C "$unpack" -xJf "$archive" || { rm -rf "$unpack"; return 1; }
    if ! bridge_current "$unpack/$name"; then
        printf 'The release'"'"'s bridge does not fit this checkout or system; building it here\n' >&2
        rm -rf "$unpack"
        return 1
    fi
    rm -f "$local/bridge/win4wine-sources"
    mv "$unpack/$name/win4wine-sources" "$unpack/"
    mv -f "$unpack/$name"/* "$local/bridge/"
    mv "$unpack/win4wine-sources" "$local/bridge/"  # last: all of it is there
    rm -rf "$unpack" "$local/release-bridge"
}
if [[ $distro == nixos ]] || bridge_current "$local/bridge"; then
    printf '.local/bridge: up to date\n'
elif bridge_release; then
    printf 'Downloaded .local/bridge (the %s release'"'"'s build)\n' "$release_tag"
else
    build_packages
    printf 'Building .local/bridge\n'
    JOBS=$jobs "$root/bridge-wm/build.sh" || { printf 'Building .local/bridge failed\n' >&2; exit 1; }
    printf 'Built .local/bridge\n'
fi

if [[ $distro != nixos ]]; then  # (to the end of polkit's helper)
# Only folders shared from XP (and Windows 2000), visitors acting as an account of their own, and
# the session may start and stop Samba (session/samba-setup.c; "--undo" takes
# it back). Arch Linux's and Solus's samba come without /etc/samba/smb.conf: sharing stays off there.
if [[ ( $shell == xp || $shell == win2k ) && -f /etc/samba/smb.conf ]] && ! sudo "$local/bridge/samba-setup" --user "$(id -un)" --check; then
    sudo "$local/bridge/samba-setup" --user "$(id -un)"
fi
# XP's and Windows 7's User Accounts and Windows 2000's Users and Passwords
# change accounts, and XP's Network Connections repairs a connection, through root copies of .local/bridge/win4wine-account
# and win4wine-network (session/account-root.c, session/network-root.c), which
# polkit runs after an administrator's password. account-setup
# (session/account-setup.c) installs them, now that they are built.
# The settings tool (w4w setup-tool) updates with another, win4wine-setup-root, from every shell.
if ! sudo "$local/bridge/account-setup" --user "$(id -un)" --check "${allow_no_password[@]}"; then
    sudo "$local/bridge/account-setup" --user "$(id -un)" "${allow_no_password[@]}"
fi
# polkit 126 and later (Arch Linux) have no setuid helper; the permission prompt
# (greeter/permission.c) asks the helper through polkit's socket instead. The
# socket comes up at boot, so when polkit was installed just now, every password
# would fail until a reboot.
if [[ ! -u /usr/lib/polkit-1/polkit-agent-helper-1 ]] && systemctl cat polkit-agent-helper.socket >/dev/null 2>&1 &&
        ! systemctl is-active -q polkit-agent-helper.socket; then
    sudo systemctl start polkit-agent-helper.socket
fi
fi

labwc=$local/labwc-install/bin/labwc
if [[ $wayland == yes ]]; then
    step 'Wayland compositor'
    labwc_patches=$("$w4w" patch-state --digest "$root/wayland/patches/labwc" "$root/wayland/patches/wlroots")
    if [[ -x $labwc && $(cat "$local/labwc-install/win4wine-patches" 2>/dev/null) == "$labwc_patches" ]]; then
        printf 'Built: %s\n' "$("$labwc" --version)"
    else
        [[ ! -x $labwc ]] || printf 'The patches changed since the last build; rebuilding what they touch\n'
        printf 'Building labwc and wlroots (log: .local/labwc-build.log)\n'
        JOBS=$jobs "$w4w" progress "$local/labwc-build.log" labwc -- "$root/wayland/build.sh" ||
            { tail -20 "$local/labwc-build.log" >&2; printf 'labwc build failed; see .local/labwc-build.log\n' >&2; exit 1; }
        "$labwc" --version
    fi
fi

if [[ $shell == xp ]]; then
    step 'XP prefix'
    choose_prefix xp "$local/prefix" xp-shell.json
    prefix_log=$local/prefix.log
    if [[ -f $prefix/xp-shell.json ]]; then
        # Made from other files than those extracted now, such as SP2's
        "$w4w" media --check "$prefix" || {
            printf 'This prefix is from an earlier setup. Move it away and run this again:\n    mv %s %s-old\n' "$prefix" "$prefix" >&2
            exit 1
        }
        printf 'Created already: %s\n' "$prefix"
    else
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" > "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Prefix creation failed; see .local/prefix.log\n' >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
        # Until the theme is set, a later run sets it too
        touch "$prefix/.theme-pending"
    fi
    [[ ! -f $prefix/.theme-pending ]] || theme_given=yes
    leave_settings
    choose_template_wine
    if [[ $theme_given == yes ]]; then
        WINEPREFIX=$prefix WINE=$template_wine xvfb-run -a -s '-screen 0 1280x800x24' \
            "$w4w" display --theme "$theme" --menu "$([[ $theme == luna ]] && echo xp || echo classic)" \
            >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the theme failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        rm -f "$prefix/.theme-pending"
        printf 'Theme: %s\n' "$theme"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$template_wine "$w4w" display --dpi "$dpi" >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the DPI failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
    if [[ -n $smoothing ]]; then
        WINEPREFIX=$prefix WINE=$template_wine "$w4w" display --font-smoothing "$smoothing" \
            >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the font smoothing failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        printf 'Font smoothing: %s\n' "$smoothing"
    fi
    # XP Explorer's additions (w4w extras): the notification area's
    # network, battery and volume icons, the folder task pane, Display
    # Properties, XP's sounds, IE6, Windows Media Player, the Start menu's
    # left column and Regional and Language Options, whose input languages
    # start as the system's keyboard layout. Again when they change or after
    # a Wine build.
    # They need the prefix to themselves: where a session runs in it, the next
    # login adds them (additions_wait, below).
    if [[ $wine_waits == no || $template_ready == yes ]] && "$w4w" extras "$prefix" --check "$template_wine"; then
        printf 'XP Explorer additions: up to date\n'
    elif [[ $wine_waits == yes && $template_ready == no ]] || in_use "$prefix"; then
        printf 'XP Explorer additions: the next login adds them\n'
    else
        printf 'Adding the XP Explorer additions (log: .local/prefix.log)\n'
        touch "$prefix/.additions-pending"  # should this be cut off
        "${gently[@]}" "$root/scripts/xp-additions.sh" "$prefix" "$template_wine" >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'The XP Explorer additions failed; see .local/prefix.log\n' >&2; exit 1; }
        printf 'Added\n'
    fi
    prepare_template stage
elif [[ $shell == win7 ]]; then
    step 'Windows 7 files'
    assets=$local/assets-win7
    wanted=$("$w4w" extract-version win7)
    have=$("$w4w" json-get "$assets/media.json" extract_version 1 2>/dev/null || echo 0)
    if [[ -f $assets/manifest.json && $have == "$wanted" ]]; then
        printf 'Extracted already: %s\n' "$assets"
    else
        need_media
        rm -rf "$assets.new"
        extract_media sources/install.wim "$assets.new" extract-win7
        # An earlier extraction: replaced; the prefix's stage takes the new files.
        rm -rf "$assets"
        mv "$assets.new" "$assets"
    fi
    lang=$("$w4w" json-get "$assets/media.json" lang)
    printf 'Windows 7 in %s\n' "$([[ $lang == ja ]] && echo Japanese || echo English)"
    make_locale

    step 'Windows 7 shell prefix'
    choose_prefix win7 "$local/prefix-win7" win7-shell.json
    prefix_log=$local/prefix-win7.log
    leave_settings
    choose_template_wine
    if [[ -f $prefix/win7-shell.json && $theme_given == yes ]]; then
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" win7 theme "$prefix" "$theme" --wine "$template_wine" \
            >> "$local/prefix-win7.log" 2>&1 ||
            { tail -20 "$local/prefix-win7.log" >&2; printf 'Setting the theme failed; see .local/prefix-win7.log\n' >&2; exit 1; }
        printf 'Theme: %s\n' "$theme"
    elif [[ -f $prefix/win7-shell.json ]]; then
        printf 'Created already: %s\n' "$prefix"
    else
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" win7 create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" --theme "$theme" > "$local/prefix-win7.log" 2>&1 ||
            { tail -20 "$local/prefix-win7.log" >&2; printf 'Prefix creation failed; see .local/prefix-win7.log\n' >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$template_wine "$w4w" display --dpi "$dpi" >> "$local/prefix-win7.log" 2>&1 ||
            { tail -20 "$local/prefix-win7.log" >&2; printf 'Setting the DPI failed; see .local/prefix-win7.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
    prepare_template win7 stage
elif [[ $shell == win2k ]]; then
    step 'Windows 2000 files'
    assets=$local/assets-win2k
    wanted=$("$w4w" extract-version win2k)
    have=$("$w4w" json-get "$assets/media.json" extract_version 1 2>/dev/null || echo 0)
    if [[ -f $assets/manifest.json && $have == "$wanted" ]]; then
        printf 'Extracted already: %s\n' "$assets"
    elif [[ -f $assets/manifest.json && -z $media && $have == 49 && $wanted == 50 ]]; then
        # 50 only added the help files.
        printf 'The help of the dialogs ("What'"'"'s This?") needs the ISO: give it with --media to add it\n'
    else
        need_media
        rm -rf "$assets.new"
        extract_media i386 "$assets.new" extract-win2k
        rm -rf "$assets"
        mv "$assets.new" "$assets"
    fi
    lang=$("$w4w" json-get "$assets/media.json" lang)
    printf 'Windows 2000 in %s\n' "$([[ $lang == ja ]] && echo Japanese || echo English)"
    make_locale

    step 'Windows 2000 shell prefix'
    choose_prefix win2k "$local/prefix-win2k" win2k-shell.json
    prefix_log=$local/prefix-win2k.log
    leave_settings
    choose_template_wine
    if [[ -f $prefix/win2k-shell.json ]]; then
        printf 'Created already: %s\n' "$prefix"
    else
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" win2k create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" --lang "$lang" > "$local/prefix-win2k.log" 2>&1 ||
            { tail -20 "$local/prefix-win2k.log" >&2; printf 'Prefix creation failed; see .local/prefix-win2k.log\n' >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$template_wine "$w4w" display --dpi "$dpi" >> "$local/prefix-win2k.log" 2>&1 ||
            { tail -20 "$local/prefix-win2k.log" >&2; printf 'Setting the DPI failed; see .local/prefix-win2k.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
    prepare_template win2k stage
else
    step 'ReactOS files'
    assets=$local/assets-reactos
    if [[ -f $assets/manifest.json ]] && ! "$w4w" extract-reactos "$assets" --missing; then
        # Extracted before ReactOS's settings dialogs were wanted: again, from the kept zip.
        rm -rf "$assets.old" && mv "$assets" "$assets.old"
        mkdir -p "$local/tmp"
        TMPDIR=$local/tmp "$w4w" extract-reactos "$assets" --cache "$local/dl" && rm -rf "$assets.old"
    elif [[ -f $assets/manifest.json ]]; then
        printf 'Extracted already: %s\n' "$assets"
    else
        # The release zip is kept in .local/dl; 7z needs room for the ISO, out of a small /tmp.
        mkdir -p "$local/tmp"
        TMPDIR=$local/tmp "$w4w" extract-reactos "$assets" --cache "$local/dl"
    fi
    make_locale

    step 'ReactOS shell prefix'
    choose_prefix reactos "$local/prefix-reactos" reactos-shell.json
    prefix_log=$local/prefix-reactos.log
    leave_settings
    choose_template_wine
    if [[ ! -f $prefix/reactos-shell.json ]]; then
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" reactos create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" --lang "$lang" --theme "$theme" > "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Prefix creation failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    elif [[ $theme_given == yes ]]; then
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" reactos theme "$prefix" "$theme" --wine "$template_wine" \
            >> "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Setting the theme failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        printf 'Theme: %s\n' "$theme"
    else
        printf 'Created already: %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$template_wine "$w4w" display --dpi "$dpi" >> "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Setting the DPI failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$template_wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
    prepare_template reactos stage
fi

# The XP prefix's additions for the Wine to come, whichever shell this run is
# for: the login applies them where this file is (session/supervisor.c).
additions_wait=no
xp_prefix=$local/shells/xp
[[ -f $xp_prefix/xp-shell.json ]] || xp_prefix=$local/prefix
if [[ -f $xp_prefix/xp-shell.json ]]; then
    new=$wine
    [[ $wine_waits == no ]] || new=$wine_next/bin/wine
    if "$w4w" extras "$xp_prefix" --check "$new"; then
        rm -f "$xp_prefix/.additions-pending"
    else
        touch "$xp_prefix/.additions-pending"
        additions_wait=yes
    fi
fi

# The prefix that the sessions run in: this shell's part, and once the programs
# of the prefix that it had for itself, which stays as it is.
import_waits=no
# The XP shell for all users: this user's prefix is made at the login, and
# after that it is the one to change; the checkout's stays as it was.
if [[ $system == yes && -z $template ]]; then
    printf 'The install for all users needs the prefix that all shells share (see above)\n' >&2
    exit 1
fi
personal=${XDG_DATA_HOME:-$HOME/.local/share}/win4wine/prefix
if [[ $system == yes && ( -f $personal/system.reg || ( ! -f $old/system.reg && ! -f $shared/system.reg ) ) ]]; then
    if [[ -f $personal/system.reg && $theme_asked$dpi$smoothing != no ]]; then
        if in_use "$personal"; then
            printf 'A session is running: log off, and the next login takes the changes\n'
        else
            change() {
                WINEPREFIX=$personal WINE=$wine xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" display "$@" >> "$prefix_log" 2>&1 ||
                    { tail -20 "$prefix_log" >&2; printf 'Changing the settings failed; see %s\n' "$prefix_log" >&2; exit 1; }
                WINEPREFIX=$personal "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
            }
            [[ -z $dpi || -n $dpi_old ]] || change --dpi "$dpi"
            [[ -z $smoothing ]] || change --font-smoothing "$smoothing"
            [[ $theme_asked == no ]] || change --theme "$theme" --menu "$([[ $theme == luna ]] && echo xp || echo classic)"
        fi
    fi
elif [[ -n $template ]]; then
    step 'Programs of all shells'
    mkdir -p "$shared"
    moved=no
    if [[ -f $old/system.reg ]]; then
        [[ -f $shared/.win4wine/import.json ]] && grep -qF "\"$old\"" "$shared/.win4wine/import.json" || moved=yes
        "$w4w" shared later "$shared" "$shell" "$template" "$old"
    fi
    # What was asked for, also where the user has changed it since
    set_shared() {
        WINEPREFIX=$shared WINE=$wine xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "$@" >> "$prefix_log" 2>&1 ||
            { tail -20 "$prefix_log" >&2; printf 'Changing the settings failed; see %s\n' "$prefix_log" >&2; exit 1; }
        WINEPREFIX=$shared "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
    }
    if in_use "$shared"; then
        [[ $shell != win7 || $theme_asked == no || $("$w4w" shared active "$shared") != win7 ]] ||
            set_shared win7 theme "$shared" "$theme" --wine "$wine"
        printf 'A session is running: the next login takes the changes\n'
        import_waits=$moved
    else
        "$w4w" shared prepare "$shared" "$shell" "$template"
        if [[ $moved == yes ]] && in_use "$old"; then
            printf 'A session is running in %s: the next login takes over its programs\n' "$old"
            import_waits=yes
        elif [[ $moved == yes ]]; then
            printf 'Taken over from %s, which is not used any more; delete it when all is well\n' "$old"
        fi
        if [[ $wine_waits == no ]]; then
            [[ -z $dpi || -n $dpi_old ]] || set_shared display --dpi "$dpi"
            [[ -z $smoothing ]] || set_shared display --font-smoothing "$smoothing"
            if [[ $theme_asked == yes ]]; then
                case $shell in
                    xp) set_shared display --theme "$theme" --menu "$([[ $theme == luna ]] && echo xp || echo classic)" ;;
                    win7) set_shared win7 theme "$shared" "$theme" --wine "$wine" ;;
                    reactos) set_shared reactos theme "$shared" "$theme" --wine "$wine" ;;
                esac
            fi
        fi
    fi
fi

# For the next run, which then needs no --media
if [[ -n $media ]]; then
    mkdir -p "$local/media"
    printf '%s\n' "$media" > "$local/media/$shell"
fi

step 'Session'
case $shell in
    xp) config_name=session.json ;;
    reactos) config_name=reactos-session.json ;;
    win7) config_name=win7-session.json ;;
    win2k) config_name=win2k-session.json ;;
esac
config=${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/$config_name
# Kept, with the Wine and the language of the prefix brought up to date (a
# new prefix may be made with another Wine, or in another language); else new.
if [[ $system == yes ]]; then
    # A Wine or additions that wait for the end of a session are not in the
    # checkout yet, and all users would get them half.
    if [[ $wine_waits == yes || $additions_wait == yes ]]; then
        printf '*** A session runs from the checkout: log off, log in and run this again with --all-users to install for all users ***\n' >&2
        mkdir -p "$local/setup-tool"
        touch "$local/setup-tool/all-users-waits"  # for the settings tool
        [[ -f $config || -d /opt/win4wine ]] ||
            "$w4w" session-config "$config" "$wine" "$shared" "$shell" "$locale" "$template" "$old"
        [[ ! -d /opt/win4wine ]] || export WIN4WINE_SYSTEM_ROOT=/opt/win4wine
    else
        "$root/scripts/system-install.sh" "$locale"
        rm -f "$local/setup-tool/all-users-waits"
        export WIN4WINE_SYSTEM_ROOT=/opt/win4wine
    fi
    # The Wayland session still runs from the checkout, in the prefix that
    # session.json names; the X11 session makes that file only at its login.
    [[ $wayland == no || -f $config || ! -d /opt/win4wine ]] ||
        "$w4w" shared personal /opt/win4wine/.local/session.json "$config"
elif [[ -n $template ]]; then
    if [[ $shell == xp ]] && grep -qsF "\"$personal\"" "$config"; then
        # --this-user-only after an install for all users: back to the checkout's prefix.
        if [[ -f $config.before-system ]]; then
            mv -f -- "$config.before-system" "$config"
        else
            old=$personal # which session-config replaces
        fi
        printf 'The session uses the prefix of the checkout again; %s stays\n' "$personal"
    fi
    "$w4w" session-config "$config" "$wine" "$shared" "$shell" "$locale" "$template" "$old"
else
    "$w4w" session-config "$config" "$wine" "$prefix" "$shell" "$locale"
fi
if [[ $distro == nixos ]]; then
    printf 'NixOS: the configuration of the system has the sessions\n'
elif [[ $wayland == yes && $shell == reactos ]]; then
    "$root/session/install.sh" --reactos --wayland "$labwc"
elif [[ $wayland == yes && $shell == win7 ]]; then
    "$root/session/install.sh" --win7 --wayland "$labwc"
elif [[ $wayland == yes && $shell == win2k ]]; then
    "$root/session/install.sh" --win2k --wayland "$labwc"
elif [[ $wayland == yes ]]; then
    "$root/session/install.sh" --wayland "$labwc"
elif [[ $shell == reactos ]]; then
    "$root/session/install.sh" --reactos
elif [[ $shell == win7 ]]; then
    "$root/session/install.sh" --win7
elif [[ $shell == win2k ]]; then
    "$root/session/install.sh" --win2k
else
    "$root/session/install.sh"
fi

step 'Virtual machines'
# Without a GPU of its own, X's modesetting driver draws straight into the
# graphics memory of these virtual cards, and every window moved is read back
# from it, which is slow (most of the X server's work while dragging a window
# in QEMU). Drawing in memory first (ShadowFB) leaves only writes to it.
# Cards whose memory is the guest's own (virtio-gpu, VMware's) need nothing.
drivers=()
for card in /sys/class/drm/card*/device/driver; do
    [[ -e $card ]] || continue
    driver=$(basename "$(readlink -f "$card")")
    case $driver in
        bochs-drm|bochs|hyperv_drm|vboxvideo|cirrus|cirrus-qemu) drivers+=("$driver") ;;
    esac
done
xorg_conf=/etc/X11/xorg.conf.d/20-win4wine-shadowfb.conf
if [[ $distro == nixos ]]; then
    printf 'NixOS: nothing changed\n'
elif [[ ${#drivers[@]} -eq 0 ]]; then
    printf 'No virtual graphics card that needs it\n'
elif [[ $shadowfb == no ]]; then
    printf 'Left X as it is (--no-shadowfb)\n'
else
    sudo mkdir -p /etc/X11/xorg.conf.d
    sudo tee "$xorg_conf" >/dev/null <<EOF
# Written by win4wine's scripts/setup.sh: X draws in memory first on virtual
# graphics cards whose memory is slow to read back (moving windows). Remove
# this file to undo; it applies to every X session from the next start of X.
Section "OutputClass"
    Identifier "win4wine: shadow framebuffer on virtual graphics cards"
    MatchDriver "$(IFS='|'; echo "${drivers[*]}")"
    Driver "modesetting"
    Option "ShadowFB" "true"
EndSection
EOF
    printf 'Wrote %s (%s)\n' "$xorg_conf" "${drivers[*]}"
fi

step 'Login screen and cursors'
# A Python logon screen of an earlier version, whichever shell's, becomes the C one.
[[ $distro == nixos ]] || "$root/greeter/install.sh" --update
# install_cursors NAME ARGUMENTS...: the cursor theme win4wine-NAME that
# cursor-theme makes from ARGUMENTS ("THEME" is its folder), for all users; on
# NixOS, which has no /usr/share, for this user
install_cursors() {
    local name=win4wine-$1 theme icons=/usr/share/icons run=sudo
    shift
    [[ $distro != nixos ]] || { icons=${XDG_DATA_HOME:-$HOME/.local/share}/icons run=env; mkdir -p "$icons"; }
    theme=$(mktemp -d)
    "$local/bridge/cursor-theme" "${@/#THEME/$theme/$name}"
    $run rm -rf "$icons/$name"
    $run cp -r "$theme/$name" "$icons/"
    $run chmod -R a+rX "$icons/$name"
    rm -rf "$theme"
}
if [[ $shell == win7 ]]; then
    # Windows 7's Aero cursors for the session (and the logon screen).
    install_cursors win7 --win7 "$assets/cursors/user32.dll" "$assets/cursors" THEME
    printf 'Installed Windows 7 cursors\n'
    if [[ $greeter == yes ]]; then
        "$root/greeter/install.sh" "${greeter_keep[@]}" --win7 "$assets" \
            "$([[ $wayland == yes ]] && echo windows7-shell-wayland || echo windows7-shell)"
    fi
elif [[ $shell == win2k ]]; then
    # Windows 2000's cursors for the session: no shadow, as in Windows 2000 itself.
    install_cursors win2k "$assets/resources/user32.dll" THEME --reactos
    if [[ $greeter == yes ]]; then
        printf 'Installed Windows 2000 cursors\n'
        "$root/greeter/install.sh" "${greeter_keep[@]}" --win2k "$assets" \
            "$([[ $wayland == yes ]] && echo win2k-shell-wayland || echo win2k-shell)"
    else
        printf 'Installed Windows 2000 cursors; the display manager keeps its login screen\n'
    fi
elif [[ $shell == reactos ]]; then
    if [[ $greeter == yes ]]; then
        "$root/greeter/install.sh" "${greeter_keep[@]}" --reactos "$assets" "$lang" \
            "$([[ $wayland == yes ]] && echo reactos-shell-wayland || echo reactos-shell)"
    fi
    # ReactOS's cursors for the session (and the logon screen).
    install_cursors reactos "$assets/resources/user32.dll" THEME --reactos
    printf 'Installed ReactOS cursors\n'
elif [[ $greeter == yes ]]; then
    "$root/greeter/install.sh" "${greeter_keep[@]}" "$assets" "$([[ $wayland == yes ]] && echo xp-shell-wayland || echo xp-shell)"
    if [[ -n $dpi ]]; then
        # XP's Welcome screen takes the machine's DPI.
        sudo "$w4w" greeter-dpi /etc/win4wine/greeter.json "$dpi"
    fi
else
    # XP's cursors for the session only; LightDM, if any, keeps its own greeter.
    install_cursors xp "$assets/resources/user32.dll" THEME
    printf 'Installed XP cursors; the display manager keeps its login screen\n'
fi

if [[ -n $classic ]]; then
    "$root/greeter/install.sh" --classic-logon "$classic" "$assets"
fi
[[ -z $cad ]] || "$root/greeter/install.sh" --ctrl-alt-del "$cad"

# After the classic logon's setting: the shutdown screen's picture follows it.
boot_failed=no
boot_theme=/usr/share/plymouth/themes/win4wine-xp
if [[ $boot_palettes == yes ]]; then
    step 'Boot screen color tables'
    "$root/boot/install.sh" --palettes "$assets" || boot_failed=yes
    printf 'Then: scripts/setup.sh --shell xp --boot-palette NUMBER\n'
elif [[ $boot_screen == on ]]; then
    step 'Startup and shutdown screens'
    # The rest is set up either way, so a failure here does not end the setup.
    "$root/boot/install.sh" ${boot_palette:+--palette "$boot_palette"} "$assets" || boot_failed=yes
elif [[ $boot_screen == off && -d $boot_theme ]]; then
    step 'Startup and shutdown screens'
    "$root/boot/install.sh" --remove || boot_failed=yes
elif [[ -z $boot_screen && -n $classic && -d $boot_theme ]]; then
    printf 'The shutdown screen is as it was; --boot-screen draws it again for this logon setting\n'
fi

step 'Done'
if [[ $distro == nixos ]]; then
    printf 'Log out and choose the session of this shell at the login screen.\n'
elif [[ ${#greeter_keep[@]} -gt 0 ]]; then
    printf 'The login screen stays the one it was: "Shell" in win4wine Settings changes it.\n'
elif [[ $shell == reactos && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the ReactOS logon screen logs in to the ReactOS shell.\n'
elif [[ $shell == reactos ]]; then
    printf 'Restart the display manager (or reboot) and choose "ReactOS Shell (Wine, X11)" at the login screen.\n'
elif [[ $shell == win7 && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the Windows 7 logon screen logs in to the Windows 7 shell.\n'
elif [[ $shell == win7 ]]; then
    printf 'Restart the display manager (or reboot) and choose "Windows 7 Shell (Wine, X11)" at the login screen.\n'
elif [[ $shell == win2k && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the Windows 2000 logon screen logs in to the Windows 2000 shell.\n'
elif [[ $shell == win2k ]]; then
    printf 'Restart the display manager (or reboot) and choose "Windows 2000 Shell (Wine, X11)" at the login screen.\n'
elif [[ $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the XP logon screen logs in to the XP shell.\n'
else
    printf 'Restart the display manager (or reboot) and choose "XP Shell (Wine, X11)" at the login screen.\n'
fi
if [[ $wayland == yes && $shell == reactos ]]; then
    printf 'The Wayland session is "ReactOS Shell (Wine, Wayland)"; outputs and scales: reactos-session.json "outputs".\n'
elif [[ $wayland == yes && $shell == win7 ]]; then
    printf 'The Wayland session is "Windows 7 Shell (Wine, Wayland)"; outputs and scales: win7-session.json "outputs".\n'
elif [[ $wayland == yes && $shell == win2k ]]; then
    printf 'The Wayland session is "Windows 2000 Shell (Wine, Wayland)"; outputs and scales: win2k-session.json "outputs".\n'
elif [[ $wayland == yes ]]; then
    printf 'The Wayland session is "XP Shell (Wine, Wayland)"; outputs and scales: session.json "outputs".\n'
fi
# The settings tool (w4w setup-tool) sees by this that a checkout was set up to the end.
if [[ $distro != nixos ]] && head=$(git -C "$root" rev-parse HEAD 2>/dev/null); then
    mkdir -p "$local/setup-tool"
    printf '%s\n' "$head" > "$local/setup-tool/installed"
fi
printf 'Logs of the session: ~/.local/state/win4wine/\n'
[[ $boot_failed == no ]] ||
    printf '*** Changing the startup and shutdown screens failed: see "Startup and shutdown screens" above ***\n' >&2
# The shells whose next login updates their prefix: those that this run was not
# for, and the ones it had to leave
waiting=()
new=$wine
[[ $wine_waits == no || -n $prebuilt ]] || new=$wine_next/bin/wine
for name in xp win7 win2k reactos; do
    [[ -f $local/shells/$name/$name-shell.json ]] || continue
    case $name in xp) title=XP ;; win7) title='Windows 7' ;; win2k) title='Windows 2000' ;; reactos) title=ReactOS ;; esac
    if template_outdated "$local/shells/$name" "$new" || [[ $name == xp && $additions_wait == yes ]]; then
        waiting+=("$title")
    fi
done
[[ $wine_waits == no ]] || printf 'The running session keeps its present Wine until you log out.\n'
# Last, so that it is not missed
if [[ ${#waiting[@]} -gt 0 || $import_waits == yes || ( -z $template && ( $wine_waits == yes || $additions_wait == yes ) ) ]]; then
    printf '\n*** The next login%s takes longer than usual ***\n' \
        "$([[ ${#waiting[@]} -eq 0 || $import_waits == yes || -z $template ]] || { printf ' to the shell of '; printf '%s\n' "${waiting[@]}" | paste -sd, | sed 's/,/, /g'; })"
    printf 'That login shows its welcome screen for a minute or more, several minutes on a slow machine.\n'
    printf 'Please wait, and do not turn the computer off. Later logins are as fast as before.\n'
fi
