#!/bin/bash
# Build .local/bridge: the session's native programs, the logon screens and the
# Win32 helpers. A release has them built (scripts/bridge-package.sh).
#
#   bridge-wm/build.sh           build them all
#   bridge-wm/build.sh --state   print the digest of the committed sources; status 1
#                                when the checkout has changed them
#
# JOBS compilers run at once (default: one per processor).
#
# .local/bridge/win4wine-sources has the digest that it was built from.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
sources=(bridge-wm session greeter boot prefix xp-explorer/helpers wayland/protocols resources/iso-disc.ico
         tests/welcome-render.c tests/ros-render.c tests/w2k-render.c tests/w7-render.c)
state() {
    [[ -z $(git -C "$root" status --porcelain -- "${sources[@]}" 2>&1) ]] || return 1
    git -C "$root" ls-tree -r HEAD -- "${sources[@]}" | sha256sum | cut -d' ' -f1
}
if [[ ${1:-} == --state ]]; then
    state
    exit
fi
mkdir -p "$root/.local/bridge"
rm -f "$root/.local/bridge/win4wine-sources"
# Objects, resources and unfinished programs. In .local/bridge, so that a finished
# program is moved into place as a new inode.
work=$(mktemp -d "$root/.local/bridge/build.XXXXXX")
trap 'wait; rm -rf -- "$work"' EXIT
jobs=${JOBS:-$(nproc)}
running=0
finish() {
    wait
    running=0
    [ ! -e "$work/failed" ] || exit 1
}
# Run a command in the background, at most $jobs at once. After a failure,
# nothing new starts and the build ends with status 1.
job() {
    if ((running >= jobs)); then
        wait -n || true
        running=$((running - 1))
    fi
    [ ! -e "$work/failed" ] || finish
    { "$@" || : > "$work/failed"; } &
    running=$((running + 1))
}
publish() {
    chmod 755 "$work/$1" && mv -f -- "$work/$1" "$root/.local/bridge/$1"
}
# A Win32 program or DLL: compile NAME ARGUMENTS...
# Solus's mingw-w64 13.0.0 has a snprintf that writes a NUL after %x: msvcrt's there.
printf_option=()
[[ $(. /etc/os-release 2>/dev/null; echo "${ID:-}") != solus ]] || printf_option=(-D__USE_MINGW_ANSI_STDIO=0)
compile() {
    local name=$1
    shift
    "${MINGW_CC:-i686-w64-mingw32-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -municode \
        "${printf_option[@]}" "$@" -o "$work/$name" && publish "$name"
}
# A native program: native NAME SOURCE ARGUMENTS... (SOURCE is for the message)
native() {
    local name=$1 source=$2
    shift 2
    if ! gcc -std=gnu11 -O2 -Wall -Wextra -o "$work/$name" "$@" || ! publish "$name"; then
        printf '%s did not build\n' "$source" >&2
        return 1
    fi
}
# The X11 WM (wm.c), a native program: gcc and libxcb's headers. Not
# -Werror: a compiler newer than the one it was written with may warn, and
# the session has no other WM. A new inode: the running WM keeps its own.
if ! command -v gcc >/dev/null || ! pkg-config --exists xcb xcb-randr; then
    printf 'The WM (bridge-wm/wm.c) needs gcc and libxcb'"'"'s headers (libxcb1-dev and libxcb-randr0-dev, or libxcb)\n' >&2
    exit 1
fi
job native wm bridge-wm/wm.c "$root/bridge-wm/wm.c" -lxcb -lxcb-randr -lm
# The tray bridge (tray.c): Linux tray icons in the notification area. Also
# needed by the session; not -Werror, as the WM.
tray_libs="gio-2.0 gio-unix-2.0 gdk-pixbuf-2.0 xcb xcb-composite xcb-damage xcb-shape xcb-xtest"
if ! pkg-config --exists $tray_libs; then
    printf 'The tray bridge (bridge-wm/tray.c) needs the headers of: %s\n' "$tray_libs" >&2
    exit 1
fi
# shellcheck disable=SC2046
job native tray bridge-wm/tray.c "$root/bridge-wm/tray.c" "$root/bridge-wm/ipc-file.c" "$root/bridge-wm/ipc-host.c" $(pkg-config --cflags --libs $tray_libs) -lm
# The session's resident helpers in C (session/*.c, greeter/xp-lock.c), each a
# small program that the supervisor runs; not -Werror, as the WM.
# Several share sources (greeter/res.c is in 19 of them), so each source is compiled
# once, with the options of the first program that has it, and the programs are
# linked at the end (link_helpers). Only -D makes another object of a source.
declare -A objects=()
links=()
object() {
    local source=$1 out=$2
    shift 2
    if ! gcc -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter "$@" -c -o "$out" "$source"; then
        printf '%s did not build\n' "${source#"$root/"}" >&2
        return 1
    fi
}
helper() {
    local name=$1 source=$2 libs=$3 argument key
    shift 3
    local sources=("$root/$source") options=() defines=() rest=() linked=()
    for argument in "$@"; do
        case $argument in
            *.c) sources+=("$argument") ;;
            -l*) rest+=("$argument") ;;
            -D*) options+=("$argument"); defines+=("$argument") ;;
            *) options+=("$argument") ;;
        esac
    done
    # shellcheck disable=SC2207
    options=($(pkg-config --cflags $libs) "${options[@]}")
    for argument in "${sources[@]}"; do
        key="$argument ${defines[*]}"
        if [[ -z ${objects[$key]:-} ]]; then
            objects[$key]=$work/${#objects[@]}.o
            job object "$argument" "${objects[$key]}" "${options[@]}"
        fi
        linked+=("${objects[$key]}")
    done
    # The libraries after all the objects, which may be the ones that use them.
    # shellcheck disable=SC2046
    links+=("$(printf '%q ' "$name" "$source" "${linked[@]}" "${options[@]}" "${rest[@]}" $(pkg-config --libs $libs))")
}
link_helpers() {
    local link
    finish
    for link in "${links[@]}"; do
        eval "job native $link"
    done
}
# Whole pictures on the monitor, no tearing (the supervisor runs it where a graphics card draws).
helper frames bridge-wm/frames.c "xcb xcb-composite xcb-damage xcb-present xcb-render xcb-shape xcb-xfixes"
# logind's Lock signal and sleep, for the lock screen.
helper logind-watch session/logind-watch.c gio-unix-2.0
# The keyboard's brightness keys.
helper brightness session/brightness.c gio-2.0
# Linux applications' notifications (libnotify), shown by the proxy in the
# shell's notification area; GIO and GdkPixbuf, as the tray bridge.
helper notify session/notify.c "gio-2.0 gdk-pixbuf-2.0" -I"$root/bridge-wm" "$root/bridge-wm/ipc-file.c" "$root/bridge-wm/ipc-host.c" -lm
# XP's network drives taken off line while their server is away.
helper netdrive-watch session/netdrive-watch.c glib-2.0
# The Start menu's Linux applications (session/linux-apps.c), and the watch
# that runs it again after a change.
helper linux-apps session/linux-apps.c "gio-2.0 gdk-pixbuf-2.0" -I"$root/session" "$root/session/w4w.c" -lm
helper linux-apps-watch session/linux-apps-watch.c glib-2.0
# "Mount" on .iso files: linux-launch.exe runs it from the prefix.
helper iso-mount session/iso-mount.c gio-2.0
# The ReactOS and Windows 7 shells' "Open in Linux Terminal" and "Mount".
helper shell-verbs session/shell-verbs.c glib-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# The polkit agent, which runs the permission prompt (greeter/permission.c).
helper polkit-agent session/polkit-agent.c gio-unix-2.0
# USB sticks and memory cards, mounted with UDisks2.
helper removable session/removable.c gio-unix-2.0
# My Network Places: mDNS and SSDP, and network-shortcuts on a change.
helper network-places session/network-places.c gio-unix-2.0
# The helpers of the network provider and the share provider (linuxnp.dll,
# linuxshare.dll), which w4w extras puts beside them in C:\xp\bin: SMB
# shares mounted with gvfs, and folders shared with Samba's usershares.
helper smb-connect session/smb-connect.c gio-2.0 -I"$root/session" "$root/session/request.c" \
    "$root/session/w4w.c" -lm
helper smb-share session/smb-share.c gio-2.0 -I"$root/session" "$root/session/request.c" \
    "$root/session/w4w.c" -lm
# The helper of the account provider (linuxaccounts.dll), beside it in C:\xp\bin
# too: it has the root helper change the accounts, through pkexec.
helper account session/account.c gio-2.0 -I"$root/session" -I"$root/greeter" "$root/session/request.c" \
    "$root/session/w4w.c" "$root/greeter/lockpam.c" -ldl -lm
# The programs that run as root, through pkexec, for XP's User Accounts and for
# the Repair of Network Connections: only the C library, and hardened. They are
# built here and installed by account-setup (scripts/setup.sh runs it as root).
root_helper() {
    job native "$1" "$2" -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE -pie \
        -Wl,-z,relro,-z,now "$root/$2"
}
root_helper win4wine-account session/account-root.c
root_helper win4wine-network session/network-root.c
# And the settings tool's (w4w setup-tool): the update, and the login screen.
root_helper win4wine-setup-root session/setup-root.c
helper account-setup session/account-setup.c glib-2.0
# Samba set up for XP's folder sharing (scripts/setup.sh runs it as root).
helper samba-setup session/samba-setup.c glib-2.0
# Its shortcuts in My Network Places, written after each change.
helper network-shortcuts session/network-shortcuts.c gio-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# XP's lock screen, its Welcome screen (greeter/welcome.c).
helper xp-lock greeter/xp-lock.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/textedit.c" "$root/greeter/lockpam.c" "$root/greeter/res.c" -ldl -lpthread -lm
# XP's Welcome screen while the shell starts and its log-off screen while the
# session ends (the supervisor runs it).
helper xp-splash greeter/xp-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/splash.c" -ldl -lm
# XP's, Windows 2000's and Windows 7's boot screens out of their files (boot/install.sh runs it).
helper boot-art boot/boot-art.c "pangocairo cairo-ft gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" -ldl -lm
# LightDM's greeter that looks like XP's Welcome screen (greeter/install.sh installs it).
helper xp-greeter greeter/xp-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/textedit.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/greeter.c" \
    "$root/greeter/ldm.c" -ldl -lm
# Windows 7's Welcome, log-off and shut-down screens (the supervisor runs it).
helper w7-splash greeter/w7-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/splash.c" -ldl -lm
# LightDM's greeter that looks like Windows 7's logon screen (greeter/install.sh --win7 installs it).
helper win7-greeter greeter/win7-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/greeter.c" "$root/greeter/ldm.c" -ldl -lm
# X cursor themes from the user's XP, ReactOS or Windows 7 cursors (scripts/setup.sh, greeter/install.sh).
helper cursor-theme greeter/cursors.c "glib-2.0 cairo" -I"$root/greeter" "$root/greeter/res.c" -lm
# Windows 7's, ReactOS's and Windows 2000's lock screens (the supervisor runs it when the screen locks).
helper shell-lock greeter/shell-lock.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/rosdialog.c" "$root/greeter/classic.c" \
    "$root/greeter/w2kdialog.c" "$root/greeter/textedit.c" "$root/greeter/rleavi.c" "$root/greeter/luna.c" "$root/session/w4w.c" \
    "$root/greeter/lockpam.c" "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" \
    "$root/greeter/wallpaper.c" -ldl -lm
# LightDM's ReactOS logon screen (greeter/install.sh --reactos installs it).
helper reactos-greeter greeter/reactos-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/rosdialog.c" "$root/greeter/classic.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/greeter.c" "$root/greeter/ldm.c" -ldl -lm
# ReactOS's status dialog while its shell starts and while the session ends (the supervisor runs it).
helper ros-splash greeter/ros-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/rosdialog.c" "$root/greeter/classic.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/splash.c" -ldl -lm
# LightDM's Windows 2000 logon screen (greeter/install.sh --win2k installs it).
helper win2k-greeter greeter/win2k-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    -I"$root/session" "$root/greeter/w2kdialog.c" "$root/greeter/textedit.c" "$root/greeter/rleavi.c" "$root/greeter/luna.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/greeter.c" \
    "$root/greeter/ldm.c" "$root/session/w4w.c" -ldl -lm
# The last picture between two X servers, or before Plymouth's (greeter/install.sh installs it).
helper last-picture greeter/last-picture.c x11
# Windows 2000's status dialog while its shell starts and while the session ends (the supervisor runs it).
helper w2k-splash greeter/w2k-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w2kdialog.c" "$root/greeter/textedit.c" "$root/greeter/rleavi.c" "$root/greeter/luna.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" \
    "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/splash.c" "$root/session/w4w.c" \
    "$root/greeter/wallpaper.c" -ldl -lm
# Print Screen and Alt+Print Screen: the picture on the clipboard (the WM, or
# labwc, runs it). With wayland-client, it takes the Wayland session's picture
# from the compositor (wlr-screencopy, wayland/protocols).
if pkg-config --exists wayland-client xrandr && command -v wayland-scanner >/dev/null; then
    protocol=$work/screencopy
    mkdir "$protocol"
    xml=$root/wayland/protocols/wlr-screencopy-unstable-v1.xml
    wayland-scanner client-header "$xml" "$protocol/wlr-screencopy-unstable-v1-client-protocol.h"
    wayland-scanner private-code "$xml" "$protocol/wlr-screencopy-unstable-v1-protocol.c"
    helper screenshot session/screenshot.c "x11 xrandr gdk-pixbuf-2.0 wayland-client" -DSCREENCOPY \
        -I"$protocol" "$protocol/wlr-screencopy-unstable-v1-protocol.c"
else
    helper screenshot session/screenshot.c "x11 gdk-pixbuf-2.0"
fi
# Windows 2000's Ctrl+Alt+Delete dialog (the WM runs it in the Windows 2000 session).
helper win2k-security greeter/win2k-security.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    -I"$root/session" "$root/greeter/w2kdialog.c" "$root/greeter/textedit.c" "$root/greeter/rleavi.c" "$root/greeter/luna.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/session/w4w.c" \
    "$root/greeter/wallpaper.c" "$root/greeter/passwd.c" -ldl -lm
# The permission prompt, which the session's polkit agent runs for each request.
helper xp-permission greeter/permission.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/permission-xp.c" "$root/greeter/permission-classic.c" "$root/greeter/classic.c" \
    "$root/greeter/permission-w7.c" "$root/greeter/permission-w2k.c" "$root/greeter/aero.c" "$root/greeter/pixbuf.c" \
    "$root/greeter/luna.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/session/w4w.c" -ldl -lpthread -lm
# The Welcome screen's drawing (greeter/welcome.c) alone, for tests/greeter_layout.py and xp_greeter.py.
helper welcome-render tests/welcome-render.c "pangocairo gdk-pixbuf-2.0" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/session/w4w.c" -lm
# ReactOS's logon screen's drawing (greeter/rosdialog.c) alone, for tests/reactos_greeter.py.
helper ros-render tests/ros-render.c "pangocairo gdk-pixbuf-2.0" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/rosdialog.c" "$root/greeter/classic.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/session/w4w.c" -lm
# Windows 2000's logon screens' drawing (greeter/w2kdialog.c) alone, for tests/win2k_greeter.py.
helper w2k-render tests/w2k-render.c "pangocairo gdk-pixbuf-2.0" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w2kdialog.c" "$root/greeter/textedit.c" "$root/greeter/rleavi.c" "$root/greeter/luna.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" \
    "$root/greeter/res.c" "$root/session/w4w.c" -lm
# Windows 7's logon screen's drawing (greeter/w7logon.c) alone, for tests/win7_greeter.py.
helper w7-render tests/w7-render.c "pangocairo gdk-pixbuf-2.0" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/session/w4w.c" -lm
# The session's supervisor, with its screen savers, lock screen and permission
# prompt (session/screen.c), the shell's DPI for Linux applications
# (session/dpi.c), its log off (session/logoff.c), its XSETTINGS manager
# (session/xsettings.c), whether the prefix needs Wine's update
# (session/prefix-update.c) and what the session's programs in C share (session/w4w.c).
helper supervisor session/supervisor.c "xcb xcb-randr glib-2.0" -I"$root/session" "$root/session/screen.c" \
    "$root/session/dpi.c" "$root/session/logoff.c" "$root/session/xsettings.c" "$root/session/shells.c" \
    "$root/session/prefix-update.c" "$root/session/w4w.c" -lm
# The keyboard layout of XP's input languages (session/keyboard.c), for the
# supervisor, proxy.exe, the Wayland session and w4w extras.
helper keyboard session/keyboard.c glib-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# What Windows' settings dialogs change on the Linux system (session/settings.c),
# which Wine runs (WIN4WINE_SETTINGS) and the supervisor at logon.
helper settings session/settings.c glib-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# win4wine-wine (session/wine.c): "wine" as the session runs it, from outside
# the session; session/install.sh puts it into ~/.local/bin.
helper win4wine-wine session/wine.c glib-2.0 -I"$root/session" "$root/session/shells.c" \
    "$root/session/prefix-update.c" "$root/session/w4w.c" -lm
# The screen savers' idle time (session/idle-watch.c), a native program too;
# not -Werror, as the WM (GCC 15 with glibc 2.43's fortified read() warns).
if command -v gcc >/dev/null && pkg-config --exists xext x11; then
    job native idle-watch session/idle-watch.c "$root/session/idle-watch.c" -lXext -lX11
else
    printf 'No gcc or libXext headers (libxext-dev): the session will have no screen saver\n' >&2
fi
# Sessions may still map these PE files. Publish new inodes without truncating
# an executable that another Wine process is using.
job compile proxy.exe "$root/bridge-wm/proxy.c" "$root/bridge-wm/hung.c" -luser32 -lgdi32 -lshell32 -luxtheme -ladvapi32
job compile inspect.exe "$root/bridge-wm/inspect.c" -luser32 -lgdi32 -lole32 -lshell32 -luuid
job compile menu-settings.exe "$root/prefix/menu-settings.c" -lshell32
job compile theme-settings.exe "$root/prefix/theme-settings.c" -luxtheme
# The time zones' names in the prefix's language and XP's map regions (w4w extras).
job compile tz-names.exe "$root/prefix/tz-names.c" -ladvapi32
job compile wallpaper-convert.exe -municode "$root/prefix/wallpaper-convert.c" -lole32 -luuid -lwindowscodecs
# Windows 7's shell prefix (w4w win7).
job compile theme-fonts.exe "$root/prefix/theme-fonts.c" -luxtheme
job compile user-profile.exe -municode "$root/prefix/user-profile.c" -lole32 -lshell32 -luuid
# Windows 2000's shell prefix (w4w win2k): the setup INFs' defaults.
job compile win2k-defaults.exe "$root/prefix/win2k-defaults.c" -lsetupapi -lshell32
# Linux applications in the XP Start menu (session/linux-apps.c).
# Its manifest asks for common controls 6: themed buttons in its message boxes.
i686-w64-mingw32-windres -I "$root/session" "$root/session/linux-launch.rc" -O coff -o "$work/linux-launch.res"
job compile linux-launch.exe "$root/session/linux-launch.c" "$work/linux-launch.res" \
    -mwindows -luser32 -lshell32
# Its helper for "Mount" on disc images (--mount-iso) is iso-mount above.
# The icon of .iso files (w4w extras).
install -m 644 "$root/resources/iso-disc.ico" "$root/.local/bridge/iso-disc.ico"
# win4wine's settings window (the update and the shells); session/linux-apps.c
# puts it into the Start menu.
i686-w64-mingw32-windres -I "$root/session" "$root/session/setup-window.rc" -O coff -o "$work/setup-window.res"
job compile win4wine-settings.exe -std=gnu11 -I"$root/xp-explorer/helpers" "$root/session/setup-window.c" \
    "$work/setup-window.res" -mwindows -lcomctl32 -lcomdlg32 -lgdi32 -lshell32 -luxtheme -ladvapi32
job compile linux-links.exe "$root/session/linux-links.c" -lole32 -lshell32 -luuid
# Windows 7's default taskbar pin (w4w win7, once from RunOnce).
job compile taskbar-pin.exe "$root/session/taskbar-pin.c" -lole32 -lshell32
# XP's logon and log off sounds (session/supervisor.c).
# Tells the programs that the system is going down (logind-watch --shutdown).
job compile end-programs.exe "$root/session/end-programs.c" -mwindows -luser32
job compile playsound.exe "$root/session/playsound.c" -mwindows -lwinmm -lshell32
# XP Explorer's helpers (xp-explorer/helpers), for the session too: the
# notification area's network, battery and volume icons, the Start menu's
# most used programs, and the stand-in iexplore.exe that opens the Linux browser.
helpers=$root/xp-explorer/helpers
i686-w64-mingw32-windres -I "$helpers" "$helpers/xptray.rc" -O coff -o "$work/xptray.res"
job compile xptray.exe -std=gnu11 "$helpers/xptray.c" "$work/xptray.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lkernel32 -ladvapi32 -lwinmm -lshell32 -lshlwapi -lole32 -loleaut32 -luuid
# AutoPlay and AutoRun for sticks and disc images, which xptray.exe starts.
i686-w64-mingw32-windres -I "$helpers" "$helpers/autoplay.rc" -O coff -o "$work/autoplay.res"
job compile autoplay.exe -std=gnu11 "$helpers/autoplay.c" "$work/autoplay.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lshell32 -lshlwapi -ladvapi32
job compile startmenu.exe -std=gnu11 "$helpers/startmenu.c" -lshell32 -lole32 -luuid -ladvapi32 -luser32
job compile iexplore.exe -std=gnu11 "$helpers/iexplore.c" -mwindows -lshell32
# XP Explorer's Linux columns and "Open in Linux Terminal", in-process shell extensions.
job compile linuxcols.dll -std=gnu11 -shared "$helpers/linuxcols.c" "$helpers/linuxcols.def" \
    -Wl,--kill-at -static-libgcc -lole32 -loleaut32 -ladvapi32 -lshell32 -luser32 -luuid
# Linux commands in the Run dialog (a shell execute hook), and the same for
# Windows 7's 64-bit explorer: its exports are undecorated.
job compile linuxrun.dll -std=gnu11 -shared "$helpers/linuxrun.c" "$helpers/linuxrun.def" \
    -Wl,--kill-at -static-libgcc -lole32 -luser32 -ladvapi32 -luuid
def64=$work/linuxrun64.def
sed 's/@[0-9]*\( PRIVATE\)*$/\1/' "$helpers/linuxrun.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc job compile linuxrun64.dll -std=gnu11 -shared "$helpers/linuxrun.c" "$def64" \
    -static-libgcc -lole32 -luser32 -ladvapi32 -luuid
# The Scrolling page of Mouse Properties, for the 32-bit main.cpl of XP, Windows
# 2000 and ReactOS and the 64-bit one of Windows 7.
i686-w64-mingw32-windres -I "$helpers" "$helpers/linuxscroll.rc" -O coff -o "$work/linuxscroll.res"
job compile linuxscroll.dll -std=gnu11 -shared "$helpers/linuxscroll.c" "$work/linuxscroll.res" \
    "$helpers/linuxscroll.def" -Wl,--kill-at -static-libgcc -lcomctl32 -lole32 -luser32 -ladvapi32 -luuid
x86_64-w64-mingw32-windres -I "$helpers" "$helpers/linuxscroll.rc" -O coff -o "$work/linuxscroll64.res"
def64=$work/linuxscroll64.def
sed 's/@[0-9]*\( PRIVATE\)*$/\1/' "$helpers/linuxscroll.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc job compile linuxscroll64.dll -std=gnu11 -shared "$helpers/linuxscroll.c" \
    "$work/linuxscroll64.res" "$def64" -static-libgcc -lcomctl32 -lole32 -luser32 -ladvapi32 -luuid
# ReactOS's list of file names while typing, one call at a time (w4w reactos puts it in C:\ros).
job compile roscomplete.dll -std=gnu11 -shared "$helpers/roscomplete.c" "$helpers/roscomplete.def" \
    -Wl,--kill-at -static-libgcc -lole32 -luuid
# XP's network drives: a network provider that mounts SMB shares with gvfs, and
# its helper beside it (smb-connect, below).
job compile linuxnp.dll -std=gnu11 -shared "$helpers/linuxnp.c" "$helpers/linuxnp.def" \
    -Wl,--kill-at -static-libgcc
# XP's folder sharing: the provider Wine's netapi32 passes shares to (patch
# netapi32-local-shares), and its helper beside it (smb-share, below).
job compile linuxshare.dll -std=gnu11 -shared "$helpers/linuxshare.c" "$helpers/linuxshare.def" \
    -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32 \
    -loleaut32 -luuid
# XP's User Accounts: the provider Wine's netapi32 passes accounts to (patch netapi32-local-accounts), and
# its helper beside it (account, below), which runs the root helper through pkexec.
job compile linuxaccounts.dll -std=gnu11 -shared "$helpers/linuxaccounts.c" \
    "$helpers/linuxaccounts.def" -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32
# The objects that the pages of XP's own User Accounts work on (Shell.Users and
# the others of XP's shgina.dll), over the same accounts.
job compile useraccounts.dll -std=gnu11 -shared "$helpers/useraccounts.c" \
    "$helpers/useraccounts.def" -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32 -lshell32 -lshlwapi \
    -lole32 -loleaut32 -lgdi32 -luser32 -luuid
# The account provider for Windows 7's 64-bit User Accounts (w4w win7 puts it in
# C:\w7\bin as linuxaccounts.dll): its exports are undecorated.
def64=$work/linuxaccounts64.def
sed 's/@[0-9]*$//' "$helpers/linuxaccounts.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc job compile linuxaccounts64.dll -std=gnu11 -shared \
    "$helpers/linuxaccounts.c" "$def64" -static-libgcc -lnetapi32 -ladvapi32
# A MIDI output device on DirectMusic's synth with XP's gm.dls, which winmm
# loads from Drivers32 (Wine patch winmm-drivers32-midi).
job compile swsynth.dll -std=gnu11 -shared -D_WIN32_WINNT=0x0602 "$helpers/swsynth.c" \
    "$helpers/swsynth.def" -Wl,--kill-at -static-libgcc -lwinmm -lole32 -luuid
# The same for Windows 7's 64-bit programs (w4w win7 puts it in C:\w7\bin
# as swsynth.dll): its exports are undecorated.
def64=$work/swsynth64.def
sed 's/@[0-9]*$//' "$helpers/swsynth.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc job compile swsynth64.dll -std=gnu11 -shared \
    -D_WIN32_WINNT=0x0602 "$helpers/swsynth.c" "$def64" -static-libgcc -lwinmm -lole32 -luuid
# Stand-ins for XP programs that the prefix lacks: one source under two names;
# w4w extras installs each only where XP has none.
for name in hnetwiz.dll wzcdlg.dll; do
    job compile "$name" -std=gnu11 -shared "$helpers/notimpl.c" "$helpers/notimpl.def" \
        -Wl,--kill-at -static-libgcc -luser32 -lshell32 -lole32 -luuid
done
# Control Panel's User Accounts where XP's nusrmgr.cpl was not extracted, with the logon
# options and the dialog above (w4w extras puts it in the system directory).
i686-w64-mingw32-windres -I "$helpers" "$helpers/linuxusers.rc" -O coff -o "$work/linuxusers.res"
job compile nusrmgr.cpl -std=gnu11 -shared "$helpers/linuxusers.c" "$helpers/linuxusers.def" \
    "$work/linuxusers.res" -Wl,--kill-at -static-libgcc -luser32 -ladvapi32 -lcomctl32
# XP's systray.exe, which Sounds and Audio Devices runs to show the volume icon
# (xptray.exe's); in the system directory too.
job compile systray.exe -std=gnu11 "$helpers/systray.c" -mwindows -luser32 -ladvapi32
# mshta.exe of the system directory, which starts XP's own beside Internet
# Explorer 6, for XP's User Accounts.
job compile mshta.exe -std=gnu11 "$helpers/mshta.c" -mwindows
link_helpers
finish
# For scripts/setup.sh, which builds again only after a change
if built=$(state); then echo "$built" > "$root/.local/bridge/win4wine-sources"; fi
