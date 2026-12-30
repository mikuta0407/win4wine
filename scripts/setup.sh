#!/bin/bash
# Set up the XP shell session on this Debian 13 machine, from a fresh install
# (Arch Linux and its derivatives such as CachyOS: the packages come from pacman;
# Fedora: from dnf).
#
#   scripts/setup.sh --shell xp --media PATH [--greeter | --no-greeter] [--theme luna|classic]
#                    [--dpi N] [--font-smoothing standard|cleartype] [--wayland]
#                    [--wine-install DIR | --build-wine] [--jobs N] [--box64-libs DIR]
#   scripts/setup.sh --shell reactos [--lang ja|en] [--theme T] [--greeter] [--dpi N]
#                    [--wayland] [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell win7 --media ISO [--greeter] [--theme aero|basic|classic] [--dpi N]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell vista --media ISO [--greeter] [--theme aero|basic|classic] [--dpi N]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell win8|win81|win10|win1507 --media ISO [--dpi N]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell nt4|winme|win98|win95|nt351|wfw311|win211|win101 --media ISO [--dpi N]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#   scripts/setup.sh --shell win2k --media ISO [--greeter] [--dpi N] [--wayland]
#                    [--wine-install DIR | --build-wine] [--jobs N]
#
#   --media PATH   the user's Windows XP SP3 (x86) or XP x64 ISO, or Windows directory; with
#                  --shell win7, the user's Windows 7 SP1 x64 ISO; with --shell vista,
#                  the user's Windows Vista SP2 x64 ISO; with --shell win8, the user's
#                  Windows 8 x64 ISO (8.0); with --shell win81, the user's
#                  Windows 8.1 x64 ISO; with --shell win10, the user's Windows 10
#                  Enterprise 2015 LTSB x64 ISO, or that of its version 1507 (Home, Pro) with
#                  --shell win1507; with --shell win2k,
#                  the user's Windows 2000 SP4 ISO or Windows directory; with
#                  --shell nt4, the user's Windows NT Workstation 4.0 ISO (x86, English);
#                  with --shell nt351, the user's Windows NT Workstation 3.51 ISO
#                  (x86, English); with --shell winme, win98 or win95, the user's
#                  Windows Me, 98 Second Edition or 95 CD (English); with --shell
#                  wfw311, the user's Windows for Workgroups 3.11 CD or disks (English);
#                  with --shell win211 or win101, a folder or an archive (7z, zip) with
#                  the images of the user's Windows/386 2.11 or Windows 1.01 disks, or
#                  one image of a disk with Windows 1.01 installed on it. Not needed
#                  again when the files are in .local/assets-NAME already
#   --shell S      xp (the default), reactos, win7, vista, win8, win81, win10, win1507,
#                  win2k, nt4,
#                  winme, win98, win95, nt351, wfw311, win211 or win101. reactos: ReactOS's shell
#                  (classic look), downloaded from the ReactOS release, so no XP media
#                  is needed. win7 (experimental): Windows 7's shell (Windows 7 Basic)
#                  from the user's Windows 7 ISO, in the language of its media.
#                  vista (experimental): Windows Vista's shell (Windows Vista Basic)
#                  from the user's Windows Vista ISO, in the language of its media.
#                  win8 (experimental): Windows 8's desktop from the user's Windows 8
#                  ISO, in the language of its media, with win4wine's own Start screen;
#                  X11 session only, without a logon screen of its own.
#                  win81 (experimental): the same with Windows 8.1's desktop.
#                  win10 (experimental): the same with the desktop of Windows 10
#                  Enterprise 2015 LTSB; win1507: with that of Windows 10 version 1507
#                  (Home, Pro) and its Calculator, Alarms and Voice Recorder.
#                  win2k (experimental): Windows 2000's shell from the user's
#                  Windows 2000 media, in its language.
#                  nt4 (experimental): Windows NT 4.0's shell from the user's Windows
#                  NT Workstation 4.0 CD; X11 session only, without a logon screen of
#                  its own.
#                  nt351 (experimental): the same with Windows NT 3.51's Program
#                  Manager and File Manager.
#                  winme, win98, win95 (experimental): the same with the desktops of
#                  Windows Me, 98 and 95.
#                  wfw311 (experimental): the same with Windows 3.11's Program Manager.
#                  win211, win101 (experimental): the same with the MS-DOS Executive of
#                  Windows 2.11 and, with tiled windows, of Windows 1.01.
#                  Each is registered as its own session ("ReactOS Shell (Wine, X11)",
#                  "Windows 7 Shell (Wine, X11)", "Windows Vista Shell (Wine, X11)",
#                  "Windows 8 Shell (Wine, X11)", "Windows 8.1 Shell (Wine, X11)",
#                  "Windows 10 Shell (Wine, X11)",
#                  "Windows 2000 Shell (Wine, X11)", "Windows NT 4.0 Shell (Wine, X11)",
#                  "Windows NT 3.51 Shell (Wine, X11)", and so on),
#                  beside the others that are set up
#   --lang L       ja or en: the language of the ReactOS shell and its session
#                  (default: ja when the current locale is Japanese, else en;
#                  an existing prefix keeps its language: move it away to change
#                  it); with --greeter, LightDM shows ReactOS's logon screen instead
#                  of XP's Welcome screen
#   --greeter      also make LightDM show XP's Welcome screen (greeter/), with XP's
#                  cursors; LightDM becomes the display manager. With --shell win7,
#                  Windows 7's logon screen; with --shell vista, Windows Vista's;
#                  with --shell win2k, Windows 2000's
#   --no-greeter   keep the display manager's own login screen (the default); XP's
#                  cursors are still installed for the session
#   --theme T      luna (XP's default, the default here, with XP's Start menu) or
#                  classic (with the classic Start menu), for a new prefix; given
#                  explicitly, it is applied to an existing prefix too. For the
#                  ReactOS shell: classic (the default) or one of ReactOS's visual
#                  styles, lautus, lunar or mizu. For the Windows 7 and Vista shells:
#                  aero (the default; its glass needs the X11 session), basic (Windows 7
#                  or Vista Basic, without glass) or classic (Windows Classic).
#                  Personalization in the Control Panel changes it later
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
#   --jobs N       parallel jobs for the Wine build (default: the number of CPUs)
#   --box64-libs DIR
#                  on ARM64 (experimental), x86-64 libraries for Box64, which runs
#                  the release's x86-64 Wine there: for example the
#                  usr/lib/x86_64-linux-gnu of an x86-64 Debian 13 (see INSTALL.md)
#   --no-shadowfb  on a virtual machine whose graphics card X draws into directly
#                  (QEMU's standard VGA, Hyper-V, VirtualBox's VBoxVGA/VBoxSVGA),
#                  do not make X draw in memory first (see "Virtual machines" below)
#
# Run it as the user who will log in to the XP shell (not as root); it uses sudo
# for packages and system files. It builds Wine with this repository's patches,
# extracts the XP files, creates the XP prefix and registers the "XP Shell"
# session. Steps already done are skipped, so it can be run again after a failure.
# Everything it builds stays in .local/ of this checkout.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
local=$root/.local
# From a terminal in a win4wine session: the session's variables would make Wine
# set up the new prefix as that session's shell (w4w drops them too).
if [[ -n ${WIN4WINE_EXTERNAL_SHELL+x} ]]; then
    unset "${!WIN4WINE_@}" WINEDLLOVERRIDES WINEPREFIX
fi
media=
shell=xp
lang=
greeter=no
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
shells='xp reactos win7 vista win8 win81 win10 win1507 win2k nt4 winme win98 win95 nt351 wfw311 win211 win101'
while (($#)); do
    case $1 in
        --media) media=${2:?--media needs a path}; shift 2 ;;
        --shell) shell=${2:?--shell needs one of: ${shells// /, }}; shift 2 ;;
        --lang) lang=${2:?--lang needs ja or en}; shift 2 ;;
        --greeter) greeter=yes; shift ;;
        --no-greeter) greeter=no; shift ;;
        --jobs) jobs=${2:?--jobs needs a number}; shift 2 ;;
        --theme) theme=${2:?--theme needs a theme name}; theme_given=yes; shift 2 ;;
        --dpi) dpi=${2:?--dpi needs a number}; shift 2 ;;
        --font-smoothing) smoothing=${2:?--font-smoothing needs standard or cleartype}; shift 2 ;;
        --wayland) wayland=yes; shift ;;
        --no-shadowfb) shadowfb=no; shift ;;
        --build-wine) build_wine=yes; shift ;;
        --box64-libs) box64_libs=$(realpath -e -- "${2:?--box64-libs needs a directory}"); shift 2 ;;
        --wine-install) prebuilt=$(realpath -e -- "${2:?--wine-install needs a directory}"); shift 2 ;;
        -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
        *) printf 'Unknown option %s (see --help)\n' "$1" >&2; exit 2 ;;
    esac
done
[[ " $shells " == *" $shell "* ]] || { printf -- '--shell is one of: %s\n' "${shells// /, }" >&2; exit 2; }
# Windows Vista's, 8's, 8.1's and 10's shells are set up as Windows 7's, between them.
# Those older than Windows 2000's are set up as it; only it has a logon screen
# and a Wayland session (older).
aero=no classic=no older=no glass=
case $shell in
    win7) aero=yes product='Windows 7' aero_session=windows7-shell ;;
    vista) aero=yes product='Windows Vista' aero_session=windowsvista-shell ;;
    win8) aero=yes product='Windows 8' aero_session=windows8-shell ;;
    win81) aero=yes product='Windows 8.1' aero_session=windows81-shell ;;
    win10) aero=yes product='Windows 10' aero_session=windows10-shell ;;
    win1507) aero=yes product='Windows 10 1507' aero_session=windows1507-shell ;;
    win2k) classic=yes product='Windows 2000' ;;
    nt4) classic=yes older=yes product='Windows NT 4.0' ;;
    winme) classic=yes older=yes product='Windows Me' ;;
    win98) classic=yes older=yes product='Windows 98' ;;
    win95) classic=yes older=yes product='Windows 95' ;;
    nt351) classic=yes older=yes product='Windows NT 3.51' ;;
    wfw311) classic=yes older=yes product='Windows for Workgroups 3.11' ;;
    win211) classic=yes older=yes product='Windows 2.11' ;;
    win101) classic=yes older=yes product='Windows 1.01' ;;
esac
if [[ $classic == yes ]]; then
    [[ -n $media || -f $root/.local/assets-$shell/manifest.json ]] ||
        { printf 'Give the %s ISO with --media (see --help)\n' "$product" >&2; exit 2; }
    [[ -z $lang ]] || { printf -- '--lang is for the ReactOS shell; the %s shell follows its media\n' "$product" >&2; exit 2; }
    [[ $theme_given == no ]] || { printf -- '--theme is not available for the %s shell\n' "$product" >&2; exit 2; }
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
    if [[ $older == yes ]]; then
        [[ $greeter == no ]] || { printf -- '--greeter is not available for the %s shell; log in with another login screen\n' "$product" >&2; exit 2; }
        [[ $wayland == no ]] || { printf -- '--wayland is not available for the %s shell\n' "$product" >&2; exit 2; }
    fi
elif [[ $aero == yes ]]; then
    [[ -n $media || -f $root/.local/assets-$shell/manifest.json ]] ||
        { printf 'Give the %s ISO with --media (see --help)\n' "$product" >&2; exit 2; }
    [[ -z $lang ]] || { printf -- '--lang is for the ReactOS shell; the %s shell follows its media\n' "$product" >&2; exit 2; }
    if [[ $shell == win8 || $shell == win81 || $shell == win10 || $shell == win1507 ]]; then
        [[ $theme_given == no ]] || { printf -- '--theme is not available for the %s shell, which has one look\n' "$product" >&2; exit 2; }
        [[ $greeter == no ]] || { printf -- '--greeter is not available for the %s shell; log in with another login screen\n' "$product" >&2; exit 2; }
        [[ $wayland == no ]] || { printf -- '--wayland is not available for the %s shell, whose frames need the X11 compositor\n' "$product" >&2; exit 2; }
    fi
    [[ $theme_given == yes ]] || theme=aero
    [[ $shell == win7 || $shell == vista ]] || theme=basic   # their one look
    [[ $theme == aero || $theme == basic || $theme == classic ]] ||
        { printf -- '--theme for the %s shell is aero, basic or classic\n' "$product" >&2; exit 2; }
    # The X11 session always runs the compositor (bridge-wm/glass.c): the theme
    # chosen here, or in Personalization, says whether there is glass.
    glass=true
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
elif [[ $shell == reactos ]]; then
    [[ -z $media ]] || { printf -- '--media is for the XP shell; the ReactOS shell needs no media\n' >&2; exit 2; }
    [[ $theme_given == yes ]] || theme=classic
    [[ -z $smoothing ]] || { printf -- '--font-smoothing is for the XP shell\n' >&2; exit 2; }
    [[ $theme =~ ^(classic|lautus|lunar|mizu)$ ]] ||
        { printf -- '--theme for the ReactOS shell is classic, lautus, lunar or mizu\n' >&2; exit 2; }
    # An existing prefix keeps the language it was made in.
    made=
    if [[ -f $local/prefix-reactos/reactos-shell.json ]]; then
        # Read without w4w, which is built after the packages; the marker is
        # prefix/reactos's own JSON ("lang": "ja").
        made=$(grep -o '"lang": *"[a-z]*"' "$local/prefix-reactos/reactos-shell.json" | grep -o '"[a-z]*"$' | tr -d '"')
        made=${made:-en}
    fi
    if [[ -n $made && -n $lang && $lang != "$made" ]]; then
        printf '%s is in %s; move it away to make one in %s\n' "$local/prefix-reactos" "$made" "$lang" >&2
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
[[ -z $media ]] || media=$(realpath -e -- "$media")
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
if command -v pacman >/dev/null && ! command -v apt-get >/dev/null; then
    distro=arch
elif command -v dnf >/dev/null && ! command -v apt-get >/dev/null; then
    distro=fedora
else
    distro=debian
    if ! grep -q '^VERSION_CODENAME=trixie' /etc/os-release; then
        printf 'Warning: written for Debian 13 (trixie); this is %s\n' "$(. /etc/os-release; echo "$PRETTY_NAME")" >&2
    fi
fi
step() { printf '\n=== %s\n' "$*"; }
# Japanese input (session.json "input_method": "fcitx5"), only for a Japanese
# shell: the packages also start fcitx5 in the other desktops of the machine
# (its autostart entry), where its own layout (us) replaces the desktop's.
# Also a system Japanese font: Linux applications use the shell's fonts in the
# prefix, but sandboxed ones (Ubuntu's Firefox snap, Flatpak) cannot read them,
# and ReactOS's own fonts lack Japanese in places (the folder window's address bar).
install_input_method() {
    if [[ $distro == arch ]]; then
        mapfile -t missing < <(pacman -T fcitx5 fcitx5-mozc fcitx5-gtk fcitx5-qt fcitx5-configtool noto-fonts-cjk || true)
        ((${#missing[@]} == 0)) || sudo pacman -S --needed --noconfirm "${missing[@]}"
    elif [[ $distro == fedora ]]; then
        fedora_install fcitx5 fcitx5-mozc fcitx5-gtk3 fcitx5-gtk4 fcitx5-qt5 fcitx5-qt6 fcitx5-configtool \
            google-noto-sans-cjk-fonts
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
arch_packages() {
    packages=(
        # Wine build (WoW64: 64-bit Unix libraries, i686 and x86_64 MinGW for the PE modules)
        base-devel flex bison pkgconf git ca-certificates gettext
        libx11 libxext libxrender libxrandr libxi libxcursor libxinerama libxcomposite libxdamage libxpresent
        # (libpulse: Wine plays through PipeWire or PulseAudio and sets the system volume)
        freetype2 fontconfig gnutls libglvnd alsa-lib libpulse dbus systemd-libs libcups
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        gstreamer gst-plugins-base gst-plugins-good gst-plugins-ugly gst-libav
        mingw-w64-gcc
        # extraction, prefix creation (xvfb-run is in xorg-server-xvfb)
        cabextract xorg-server-xvfb xorg-xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xorg-server xorg-xsetroot xorg-setxkbmap xorg-xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c; these packages have their headers)
        libxcb glib2 gdk-pixbuf2 librsvg pango cairo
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
            meson ninja wayland-protocols wayland libxkbcommon libxml2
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
    # The Qt style (qt/build.sh), where Qt 5 or 6 is installed (with its headers, on Arch)
    if pacman -Q qt5-base >/dev/null 2>&1 || pacman -Q qt6-base >/dev/null 2>&1; then
        packages+=(cmake)
    fi
    # The GTK style (gtk/build.sh), whose GTK 3 library is built here
    if pacman -Q gtk3 >/dev/null 2>&1; then
        packages+=(meson ninja wayland-protocols)
    fi
    # GTK 2's library with the shell's file dialogs
    if pacman -Q gtk2 >/dev/null 2>&1; then
        packages+=(autoconf automake libtool gtk-doc)
    fi
    mapfile -t missing < <(pacman -T "${packages[@]}" || true)
    if ((${#missing[@]})); then
        sudo pacman -S --needed --noconfirm "${missing[@]}"
    else
        printf 'All installed\n'
    fi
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
        # Wine build (WoW64: 64-bit Unix libraries, i686 and x86_64 MinGW for the PE modules)
        gcc gcc-c++ glibc-static make flex bison pkgconf-pkg-config git ca-certificates gettext
        libX11-devel libXext-devel libXrender-devel libXrandr-devel libXi-devel libXcursor-devel
        libXinerama-devel libXcomposite-devel libXdamage-devel libXpresent-devel
        # (pulseaudio-libs: Wine plays through PipeWire or PulseAudio and sets the system volume)
        freetype-devel fontconfig-devel gnutls-devel libglvnd-devel alsa-lib-devel pulseaudio-libs-devel
        dbus-devel systemd-devel cups-devel libunwind
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        gstreamer1-devel gstreamer1-plugins-base-devel gstreamer1-plugins-good
        gstreamer1-plugins-ugly-free gstreamer1-plugin-libav
        mingw32-gcc mingw64-gcc
        # extraction, prefix creation
        cabextract xorg-x11-server-Xvfb xorg-x11-xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xorg-x11-server-Xorg xorg-x11-drv-libinput xsetroot setxkbmap xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c)
        libxcb-devel glib2-devel gdk-pixbuf2-devel librsvg2 pango-devel cairo-devel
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
    fedora_install "${packages[@]}"
    if [[ $(arch_display_manager) != lightdm ]] && [[ $greeter == yes || -z $(arch_display_manager) ]]; then
        printf 'Making LightDM the display manager (it was %s)\n' "$(arch_display_manager || true)"
        sudo systemctl enable --force lightdm.service
    fi
    # A server install starts in text mode.
    [[ $(systemctl get-default) == graphical.target ]] || sudo systemctl set-default graphical.target
}

step 'Packages'
if [[ $distro == arch ]]; then
    arch_packages
elif [[ $distro == fedora ]]; then
    fedora_packages
else
    packages=(
        # Wine build (WoW64: 64-bit Unix libraries, i686 and x86_64 MinGW for the PE modules)
        build-essential flex bison pkg-config git ca-certificates
        # Wine's translations (msgfmt): Wine's own programs and dialogs in the session's language
        gettext
        # (libxcomposite-dev: Direct3D and OpenGL drawn into child windows, e.g. Windows 7's card games)
        libx11-dev libxext-dev libxrender-dev libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev libxcomposite-dev
        # (and libxdamage-dev and libxpresent-dev: the compositor of the Aero look, bridge-wm/glass.c)
        libxdamage-dev libxpresent-dev
        # (libpulse-dev: Wine plays through PipeWire or PulseAudio and sets the system volume)
        libfreetype-dev libfontconfig-dev libgnutls28-dev libgl-dev libasound2-dev libpulse-dev libdbus-1-dev libudev-dev libcups2-dev
        # (GStreamer: Windows Media decoding, e.g. the sounds of Windows 7's games)
        libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev
        # (plugins-ugly has the ASF reader of .wma files, libav their decoder)
        gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-ugly gstreamer1.0-libav
        gcc-mingw-w64-i686 gcc-mingw-w64-x86-64
        # extraction, prefix creation
        cabextract xvfb xauth
        # the session: X, the WM and tray bridge, recovery terminal, root cursor,
        # Mouse Properties' settings (xinput)
        xserver-xorg x11-xserver-utils x11-xkb-utils xinput xterm
        # the WM, the tray bridge, the session's programs, the lock screens, the
        # logon screens and the permission prompt, all in C (bridge-wm/*.c,
        # session/*.c, greeter/*.c)
        libxcb1-dev libxcb-composite0-dev libxcb-damage0-dev libxcb-shape0-dev libxcb-xtest0-dev libxcb-randr0-dev libxcb-res0-dev libxcb-xinput-dev
        libxcb-present-dev libxcb-render0-dev libxcb-xfixes0-dev
        libglib2.0-dev libgdk-pixbuf-2.0-dev libcairo2-dev libpango1.0-dev librsvg2-common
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
    missing=()
    for package in "${packages[@]}"; do
        [[ -n $package ]] || continue
        dpkg-query -W -f='${Status}' "$package" 2>/dev/null | grep -q 'install ok installed' || missing+=("$package")
    done
    if ((${#missing[@]})); then
        sudo apt-get update
        sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends "${missing[@]}"
    else
        printf 'All installed\n'
    fi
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

# Sharing a folder is a Samba usershare, which needs the group of their
# folder (from the next logon): Debian's sambashare, Fedora's usershares
# (samba-usershares). On Arch Linux usershares are not set up, and the
# Sharing tab says that sharing is unavailable. Sharing is the XP and
# Windows 2000 shells' (w4w extras and w4w win2k register its provider): the
# other shells leave Samba's configuration alone.
usershares=$(stat -c %G /var/lib/samba/usershares 2>/dev/null) || usershares=
if [[ ( $shell == xp || $classic == yes ) && -n $usershares && $usershares != root ]] &&
        ! id -nG "$(id -un)" | tr ' ' '\n' | grep -qx "$usershares"; then
    sudo usermod -aG "$usershares" "$(id -un)"
fi
# SELinux (Fedora) keeps Samba out of home folders, where XP's shared folders are.
if [[ ( $shell == xp || $classic == yes ) && -f /etc/samba/smb.conf ]] && command -v getsebool >/dev/null &&
        selinuxenabled 2>/dev/null && getsebool samba_enable_home_dirs 2>/dev/null | grep -q -- '--> off$'; then
    printf 'SELinux: letting Samba share folders in home folders (samba_enable_home_dirs)\n'
    sudo setsebool -P samba_enable_home_dirs on
fi
# Managing printers needs this group (Debian's lpadmin, Arch Linux's sys), and
# then no password (from the next logon).
printers=lpadmin
[[ $distro == debian ]] || printers=sys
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
if ! { sudo systemctl enable --now cups.socket cups.path cups.service &&
       { LC_ALL=C lpstat -v 2>/dev/null | grep -q 'cups-pdf:/' ||
         sudo lpadmin -p PDF -E -v cups-pdf:/ "${pdf_model[@]}" -o printer-is-shared=no -o TitlePref-default=1; } &&
       { LC_ALL=C lpstat -d 2>/dev/null | grep -q '^system default destination:' || sudo lpadmin -d PDF; }; }; then
    printf 'Warning: the PDF printer could not be set up (see journalctl -u cups)\n' >&2
fi
# A PDF printer that an earlier setup made, with cups-pdf's default still
if LC_ALL=C lpoptions -p PDF -l 2>/dev/null | grep -q '^TitlePref/.*: \*0'; then
    sudo lpadmin -p PDF -o TitlePref-default=1 || true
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
    if [[ $distro == fedora ]]; then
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
# release's own builds: w4w and Wine for this machine (ARM64: x86_64's Wine,
# run under Box64), which
# .github/workflows/wine.yml attaches to the release with their SHA256SUMS.
# Anything else, or a failed download, builds them here.
w4w=$local/bin/w4w
release_tag=$(git -C "$root" describe --tags --exact-match 2>/dev/null) || release_tag=
release_url=https://github.com/mikuta0407/win4wine/releases/download/$release_tag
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
if ! w4w_release; then
    # (w4w/build.sh --go: a Go as new as w4w/go.mod asks, in PATH or one of the
    # distribution's versioned ones)
    if ! "$root/w4w/build.sh" --go >/dev/null; then
        printf 'Installing Go to build w4w\n'
        go_need=$(sed -n 's/^go \(1\.[0-9]*\).*/\1/p' "$root/w4w/go.mod")
        if [[ $distro == arch ]]; then
            sudo pacman -S --needed --noconfirm go
        elif [[ $distro == fedora ]]; then
            sudo dnf install -y golang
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
# with ea_inode: ext4 without it refuses an attribute that big. A warning, not an error: a home folder
# on another file system works, with shorter lists. Checked without root, with a temporary file.
if ! "$w4w" xattr-probe "$HOME"; then
    printf 'Warning: the file system of %s cannot keep extended attributes of 8 KB. Ext4 needs\n' "$HOME" >&2
    printf '         the ea_inode feature for the long access lists of shared folders: see INSTALL.md.\n' >&2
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
# in_use: a Wine runs in the prefix $prefix; one that is ending gets a few seconds
in_use() {
    local n
    for n in 1 2 3 4 5 6; do
        "$w4w" wine-install --prefix-in-use "$prefix" || return 1
        sleep 1
    done
}
# leave_settings: the theme, the DPI and the font smoothing cannot change under
# a running session (only Windows 7's theme can)
leave_settings() {
    local left=()
    [[ $theme_given == no || $shell == win7 ]] || left+=(--theme)
    [[ -z $dpi ]] || left+=(--dpi)
    [[ -z $smoothing ]] || left+=(--font-smoothing)
    ((${#left[@]})) && in_use || return 0
    printf 'The session is running, so %s changed nothing: log off and run this from a text console (see INSTALL.md)\n' "${left[*]}"
    dpi= smoothing=
    [[ $shell == win7 ]] || theme_given=no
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
    if ! "$unpack/$name/bin/wine" --version >/dev/null 2>&1; then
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
    [[ $(uname -m) == aarch64 || $(uname -m) == arm64 ]] || return 0
    command -v box64 >/dev/null ||
        { printf 'Box64 runs Wine on ARM64: install box64 (see INSTALL.md) and run this again\n' >&2; exit 1; }
    # Its programs name .local/wine-install, whichever Wine that is.
    [[ $wine_waits == no || ! -x $local/wine-box64/bin/wine ]] || { wine=$local/wine-box64/bin/wine; return 0; }
    rm -rf "$local/wine-box64"
    "$root/scripts/box64-wine.sh" "$local/wine-install" "$local/wine-box64" \
        ${box64_libs:+--libs "$box64_libs"}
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
"$root/bridge-wm/build.sh" || { printf 'Building .local/bridge failed\n' >&2; exit 1; }
printf 'Built .local/bridge\n'

# Only folders shared from XP (and Windows 2000), visitors acting as an account of their own, and
# the session may start and stop Samba (session/samba-setup.c; "--undo" takes
# it back). Arch Linux's samba comes without an smb.conf: sharing stays off there.
if [[ ( $shell == xp || $classic == yes ) && -f /etc/samba/smb.conf ]] && ! sudo "$local/bridge/samba-setup" --user "$(id -un)" --check; then
    sudo "$local/bridge/samba-setup" --user "$(id -un)"
fi
# XP's and Windows 7's User Accounts and Windows 2000's Users and Passwords
# change accounts, and XP's Network Connections repairs a connection, through root copies of .local/bridge/win4wine-account
# and win4wine-network (session/account-root.c, session/network-root.c), which
# polkit runs after an administrator's password. account-setup
# (session/account-setup.c) installs them, now that they are built.
if [[ $shell == xp || $aero == yes || $classic == yes ]] && ! sudo "$local/bridge/account-setup" --user "$(id -un)" --check; then
    sudo "$local/bridge/account-setup" --user "$(id -un)"
fi
# polkit 126 and later (Arch Linux) have no setuid helper; the permission prompt
# (greeter/permission.c) asks the helper through polkit's socket instead. The
# socket comes up at boot, so when polkit was installed just now, every password
# would fail until a reboot.
if [[ ! -u /usr/lib/polkit-1/polkit-agent-helper-1 ]] && systemctl cat polkit-agent-helper.socket >/dev/null 2>&1 &&
        ! systemctl is-active -q polkit-agent-helper.socket; then
    sudo systemctl start polkit-agent-helper.socket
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
    step 'XP files'
    assets=$local/assets
    if [[ -f $assets/manifest.json ]]; then
        printf 'Extracted already: %s\n' "$assets"
    else
        # 7z needs room for the whole medium; keep it out of a small /tmp.
        mkdir -p "$local/tmp"
        TMPDIR=$local/tmp "$w4w" extract "$media" "$assets"
    fi
    # Files that XP Explorer's additions brought, for an extraction made before them.
    read -r -a added <<< "$("$w4w" extract --missing "$assets")"
    if ((${#added[@]})); then
        printf 'Adding %s to the extraction\n' "${added[*]}"
        mkdir -p "$local/tmp"
        TMPDIR=$local/tmp "$w4w" extract "${added[@]/#/--only=}" "$media" "$assets"
    fi
    lang=$("$w4w" media --warn "$assets")
    case $lang in
        ja) name=Japanese ;;
        de) name=German ;;
        *) name=English ;;
    esac
    printf 'Windows XP in %s\n' "$name"
    make_locale

    step 'XP prefix'
    prefix=$local/prefix
    if [[ -f $prefix/xp-shell.json ]]; then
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
    if [[ $theme_given == yes ]]; then
        WINEPREFIX=$prefix WINE=$wine xvfb-run -a -s '-screen 0 1280x800x24' \
            "$w4w" display --theme "$theme" --menu "$([[ $theme == luna ]] && echo xp || echo classic)" \
            >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the theme failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        rm -f "$prefix/.theme-pending"
        printf 'Theme: %s\n' "$theme"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$wine "$w4w" display --dpi "$dpi" >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the DPI failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
    if [[ -n $smoothing ]]; then
        WINEPREFIX=$prefix WINE=$wine "$w4w" display --font-smoothing "$smoothing" \
            >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'Setting the font smoothing failed; see .local/prefix.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        printf 'Font smoothing: %s\n' "$smoothing"
    fi
    # XP Explorer's additions (w4w extras): the notification area's
    # network, battery and volume icons, the folder task pane, Display
    # Properties, XP's sounds, IE6, Windows Media Player, the Start menu's
    # left column and Regional and Language Options, whose input languages
    # start as the system's keyboard layout. Again when they change or after
    # a Wine build.
    # They need the prefix to themselves: under a running session, the next
    # login adds them (additions_wait, below).
    if [[ $wine_waits == no ]] && "$w4w" extras "$prefix" --check "$wine"; then
        printf 'XP Explorer additions: up to date\n'
    elif [[ $wine_waits == yes ]] || in_use; then
        printf 'XP Explorer additions: the next login adds them\n'
    else
        printf 'Adding the XP Explorer additions (log: .local/prefix.log)\n'
        "$root/scripts/xp-additions.sh" "$prefix" "$wine" >> "$local/prefix.log" 2>&1 ||
            { tail -20 "$local/prefix.log" >&2; printf 'The XP Explorer additions failed; see .local/prefix.log\n' >&2; exit 1; }
        printf 'Added\n'
    fi
elif [[ $aero == yes ]]; then
    step "$product files"
    assets=$local/assets-$shell
    wanted=$("$w4w" extract-version "$shell")
    have=$("$w4w" json-get "$assets/media.json" extract_version 1 2>/dev/null || echo 0)
    if [[ -f $assets/manifest.json && $have == "$wanted" ]]; then
        printf 'Extracted already: %s\n' "$assets"
    else
        # 7z needs room for install.wim; keep it out of a small /tmp.
        [[ -n $media ]] || { printf 'The files in %s are of another version; give the %s ISO again with --media\n' "$assets" "$product" >&2; exit 2; }
        mkdir -p "$local/tmp"
        rm -rf "$assets.new"
        extract=("$w4w" "extract-$shell" "$media" "$assets.new")
        # Windows 8.1's and 10's component manifests are compressed; a Windows program expands them.
        [[ $shell != win81 && $shell != win10 && $shell != win1507 ]] || extract+=(--wine "$wine")
        TMPDIR=$local/tmp "${extract[@]}"
        # An earlier extraction: replaced; the prefix's stage takes the new files.
        rm -rf "$assets"
        mv "$assets.new" "$assets"
    fi
    lang=$("$w4w" json-get "$assets/media.json" lang)
    printf '%s in %s\n' "$product" "$([[ $lang == ja ]] && echo Japanese || echo English)"
    make_locale

    step "$product shell prefix"
    prefix=$local/prefix-$shell
    leave_settings
    if [[ -f $prefix/$shell-shell.json && $theme_given == yes ]]; then
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "$shell" theme "$prefix" "$theme" --wine "$wine" \
            >> "$local/prefix-$shell.log" 2>&1 ||
            { tail -20 "$local/prefix-$shell.log" >&2; printf 'Setting the theme failed; see .local/prefix-%s.log\n' "$shell" >&2; exit 1; }
        printf 'Theme: %s\n' "$theme"
    elif [[ -f $prefix/$shell-shell.json ]]; then
        printf 'Created already: %s\n' "$prefix"
    else
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "$shell" create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" --theme "$theme" > "$local/prefix-$shell.log" 2>&1 ||
            { tail -20 "$local/prefix-$shell.log" >&2; printf 'Prefix creation failed; see .local/prefix-%s.log\n' "$shell" >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$wine "$w4w" display --dpi "$dpi" >> "$local/prefix-$shell.log" 2>&1 ||
            { tail -20 "$local/prefix-$shell.log" >&2; printf 'Setting the DPI failed; see .local/prefix-%s.log\n' "$shell" >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
elif [[ $classic == yes ]]; then
    step "$product files"
    assets=$local/assets-$shell
    wanted=$("$w4w" extract-version "$shell")
    have=$("$w4w" json-get "$assets/media.json" extract_version 1 2>/dev/null || echo 0)
    if [[ -f $assets/manifest.json && $have == "$wanted" ]]; then
        printf 'Extracted already: %s\n' "$assets"
    else
        [[ -n $media ]] || { printf 'The files in %s are of another version; give the %s ISO again with --media\n' "$assets" "$product" >&2; exit 2; }
        mkdir -p "$local/tmp"
        rm -rf "$assets.new"
        TMPDIR=$local/tmp "$w4w" "extract-$shell" "$media" "$assets.new"
        rm -rf "$assets"
        mv "$assets.new" "$assets"
    fi
    lang=$("$w4w" json-get "$assets/media.json" lang)
    printf '%s in %s\n' "$product" "$([[ $lang == ja ]] && echo Japanese || echo English)"
    make_locale

    step "$product shell prefix"
    prefix=$local/prefix-$shell
    leave_settings
    if [[ -f $prefix/$shell-shell.json ]]; then
        printf 'Created already: %s\n' "$prefix"
    else
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        # The older ones' media are English
        language=(--lang "$lang")
        [[ $older == no ]] || language=()
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "$shell" create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" "${language[@]}" > "$local/prefix-$shell.log" 2>&1 ||
            { tail -20 "$local/prefix-$shell.log" >&2; printf 'Prefix creation failed; see .local/prefix-%s.log\n' "$shell" >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$wine "$w4w" display --dpi "$dpi" >> "$local/prefix-$shell.log" 2>&1 ||
            { tail -20 "$local/prefix-$shell.log" >&2; printf 'Setting the DPI failed; see .local/prefix-%s.log\n' "$shell" >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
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
    prefix=$local/prefix-reactos
    leave_settings
    if [[ ! -f $prefix/reactos-shell.json ]]; then
        [[ ! -e $prefix ]] || { printf '%s exists but is incomplete; move it away and run again\n' "$prefix" >&2; exit 1; }
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" reactos create "$assets" "$prefix" \
            --home "$HOME" --wine "$wine" --lang "$lang" --theme "$theme" > "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Prefix creation failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        printf 'Created %s\n' "$prefix"
    elif [[ $theme_given == yes ]]; then
        xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" reactos theme "$prefix" "$theme" --wine "$wine" \
            >> "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Setting the theme failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        printf 'Theme: %s\n' "$theme"
    else
        printf 'Created already: %s\n' "$prefix"
    fi
    if [[ -n $dpi ]]; then
        WINEPREFIX=$prefix WINE=$wine "$w4w" display --dpi "$dpi" >> "$local/prefix-reactos.log" 2>&1 ||
            { tail -20 "$local/prefix-reactos.log" >&2; printf 'Setting the DPI failed; see .local/prefix-reactos.log\n' >&2; exit 1; }
        WINEPREFIX=$prefix "$(dirname "$wine")/wineserver" -w 2>/dev/null || true
        printf 'DPI: %s\n' "$dpi"
    fi
fi

# The XP prefix's additions for the Wine to come, whichever shell this run is
# for: the login applies them where this file is (session/supervisor.c).
additions_wait=no
if [[ -f $local/prefix/xp-shell.json ]]; then
    new=$wine
    [[ $wine_waits == no ]] || new=$wine_next/bin/wine
    if "$w4w" extras "$local/prefix" --check "$new"; then
        rm -f "$local/prefix/.additions-pending"
    else
        touch "$local/prefix/.additions-pending"
        additions_wait=yes
    fi
fi

step 'Session'
config_name=$shell-session.json
[[ $shell != xp ]] || config_name=session.json
config=${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/$config_name
# Kept, with the Wine and the language of the prefix brought up to date (a
# new prefix may be made with another Wine, or in another language); else new.
"$w4w" session-config "$config" "$wine" "$prefix" "$shell" "$locale" $glass
if [[ $wayland == yes && $shell == reactos ]]; then
    "$root/session/install.sh" --reactos --wayland "$labwc"
elif [[ $wayland == yes && $aero == yes ]]; then
    "$root/session/install.sh" "--$shell" --wayland "$labwc"
elif [[ $wayland == yes && $classic == yes ]]; then
    "$root/session/install.sh" --win2k --wayland "$labwc"
elif [[ $wayland == yes ]]; then
    "$root/session/install.sh" --wayland "$labwc"
elif [[ $shell == reactos ]]; then
    "$root/session/install.sh" --reactos
elif [[ $aero == yes ]]; then
    "$root/session/install.sh" "--$shell"
elif [[ $classic == yes ]]; then
    "$root/session/install.sh" "--$shell"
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
if [[ ${#drivers[@]} -eq 0 ]]; then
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
"$root/greeter/install.sh" --update
if [[ $aero == yes ]]; then
    # The Aero cursors of Windows 7, Vista or 8 for the session (and the logon screen).
    theme=$(mktemp -d)
    "$local/bridge/cursor-theme" --win7 "$assets/cursors/user32.dll" "$assets/cursors" "$theme/win4wine-$shell"
    sudo rm -rf /usr/share/icons/win4wine-$shell
    sudo cp -r "$theme/win4wine-$shell" /usr/share/icons/
    sudo chmod -R a+rX /usr/share/icons/win4wine-$shell
    rm -rf "$theme"
    printf 'Installed %s cursors\n' "$product"
    if [[ $greeter == yes ]]; then
        "$root/greeter/install.sh" "--$shell" "$assets" \
            "$([[ $wayland == yes ]] && echo "$aero_session-wayland" || echo "$aero_session")"
    fi
elif [[ $classic == yes ]]; then
    # Windows 2000's or an older one's cursors for the session: no shadow, as in Windows itself.
    theme=$(mktemp -d)
    case $shell in
        nt351) cursors=resources/winsrv.dll ;;
        winme|win98|win95) cursors=drive_c/win2k/res/user32-win2k.dll ;;
        wfw311|win211|win101) cursors=resources/user32-win2k.dll ;;
        *) cursors=resources/user32.dll ;;
    esac
    "$local/bridge/cursor-theme" "$assets/$cursors" "$theme/win4wine-$shell" --reactos
    sudo rm -rf /usr/share/icons/win4wine-$shell
    sudo cp -r "$theme/win4wine-$shell" /usr/share/icons/
    sudo chmod -R a+rX /usr/share/icons/win4wine-$shell
    rm -rf "$theme"
    if [[ $greeter == yes ]]; then
        printf 'Installed %s cursors\n' "$product"
        "$root/greeter/install.sh" --win2k "$assets" \
            "$([[ $wayland == yes ]] && echo win2k-shell-wayland || echo win2k-shell)"
    else
        printf 'Installed %s cursors; the display manager keeps its login screen\n' "$product"
    fi
elif [[ $shell == reactos ]]; then
    if [[ $greeter == yes ]]; then
        "$root/greeter/install.sh" --reactos "$assets" "$lang" \
            "$([[ $wayland == yes ]] && echo reactos-shell-wayland || echo reactos-shell)"
    fi
    # ReactOS's cursors for the session (and the logon screen).
    theme=$(mktemp -d)
    "$local/bridge/cursor-theme" "$assets/resources/user32.dll" "$theme/win4wine-reactos" --reactos
    sudo rm -rf /usr/share/icons/win4wine-reactos
    sudo cp -r "$theme/win4wine-reactos" /usr/share/icons/
    sudo chmod -R a+rX /usr/share/icons/win4wine-reactos
    rm -rf "$theme"
    printf 'Installed ReactOS cursors\n'
elif [[ $greeter == yes ]]; then
    "$root/greeter/install.sh" "$assets" "$([[ $wayland == yes ]] && echo xp-shell-wayland || echo xp-shell)"
    if [[ -n $dpi ]]; then
        # XP's Welcome screen takes the machine's DPI.
        sudo "$w4w" greeter-dpi /etc/win4wine/greeter.json "$dpi"
    fi
else
    # XP's cursors for the session only; LightDM, if any, keeps its own greeter.
    theme=$(mktemp -d)
    "$local/bridge/cursor-theme" "$assets/resources/user32.dll" "$theme/win4wine-xp"
    sudo rm -rf /usr/share/icons/win4wine-xp
    sudo cp -r "$theme/win4wine-xp" /usr/share/icons/
    sudo chmod -R a+rX /usr/share/icons/win4wine-xp
    rm -rf "$theme"
    printf 'Installed XP cursors; the display manager keeps its login screen\n'
fi

step 'Desktops'
# A prefix is updated at the first logon after Wine or win4wine changed, which
# takes minutes. Do it now, for every shell that is set up; not for one that is
# in use, which its next logon updates.
in_use() {
    local pid
    for pid in $(pgrep -u "$EUID" -x wineserver); do
        ! tr '\0' '\n' 2>/dev/null < "/proc/$pid/environ" | grep -qxF "WINEPREFIX=$1" || return 0
    done
    return 1
}
for key in $shells; do
    other=$local/prefix-$key stage=("$key" stage)
    [[ $key != xp ]] || { other=$local/prefix stage=(stage); }
    [[ -f $other/$key-shell.json ]] || continue
    if in_use "$other"; then
        printf '%s: in use; its next logon updates it\n' "$key"
    elif xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" "${stage[@]}" "$other" --wine "$wine" \
        >> "$local/$(basename "$other").log" 2>&1; then
        printf '%s: ready\n' "$key"
    else
        printf '%s: could not be updated; see .local/%s.log (its next logon tries again)\n' "$key" "$(basename "$other")" >&2
    fi
done

step 'Done'
if [[ $shell == reactos && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the ReactOS logon screen logs in to the ReactOS shell.\n'
elif [[ $shell == reactos ]]; then
    printf 'Restart the display manager (or reboot) and choose "ReactOS Shell (Wine, X11)" at the login screen.\n'
elif [[ $aero == yes && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the %s logon screen logs in to the %s shell.\n' "$product" "$product"
elif [[ $aero == yes ]]; then
    printf 'Restart the display manager (or reboot) and choose "%s Shell (Wine, X11)" at the login screen.\n' "$product"
elif [[ $classic == yes && $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the Windows 2000 logon screen logs in to the Windows 2000 shell.\n'
elif [[ $classic == yes ]]; then
    printf 'Restart the display manager (or reboot) and choose "%s Shell (Wine, X11)" at the login screen.\n' "$product"
elif [[ $greeter == yes ]]; then
    printf 'Restart the display manager (or reboot): the XP Welcome screen logs in to the XP shell.\n'
else
    printf 'Restart the display manager (or reboot) and choose "XP Shell (Wine, X11)" at the login screen.\n'
fi
if [[ $wayland == yes && $shell == reactos ]]; then
    printf 'The Wayland session is "ReactOS Shell (Wine, Wayland)"; outputs and scales: reactos-session.json "outputs".\n'
elif [[ $wayland == yes && $aero == yes ]]; then
    printf 'The Wayland session is "%s Shell (Wine, Wayland)"; outputs and scales: %s-session.json "outputs".\n' "$product" "$shell"
elif [[ $wayland == yes && $classic == yes ]]; then
    printf 'The Wayland session is "Windows 2000 Shell (Wine, Wayland)"; outputs and scales: win2k-session.json "outputs".\n'
elif [[ $wayland == yes ]]; then
    printf 'The Wayland session is "XP Shell (Wine, Wayland)"; outputs and scales: session.json "outputs".\n'
fi
printf 'Logs of the session: ~/.local/state/win4wine/\n'
# Last, so that it is not missed
if [[ $wine_waits == yes || $additions_wait == yes ]]; then
    printf '\n*** The next login%s takes longer than usual ***\n' "$([[ $wine_waits == yes ]] || echo ' to the XP shell')"
    [[ $wine_waits == no ]] || printf 'The running session keeps its present Wine until you log out; the update finishes at the next login.\n'
    printf 'That login shows its welcome screen for a minute or more, several minutes on a slow machine.\n'
    printf 'Please wait, and do not turn the computer off. Later logins are as fast as before.\n'
fi
