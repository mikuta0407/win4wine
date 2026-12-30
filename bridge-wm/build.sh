#!/bin/bash
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
mkdir -p "$root/.local/bridge"
compile() {
    local target=$1
    shift
    local temporary
    temporary=$(mktemp "$target.XXXXXX")
    if "${MINGW_CC:-i686-w64-mingw32-gcc}" -std=c11 -Wall -Wextra -Werror -O2 -municode \
        "$@" -o "$temporary"; then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$target"
    else
        rm -f -- "$temporary"
        return 1
    fi
}
# The X11 WM (wm.c), a native program: gcc and libxcb's headers. Not
# -Werror: a compiler newer than the one it was written with may warn, and
# the session has no other WM. A new inode: the running WM keeps its own.
if ! command -v gcc >/dev/null || [ ! -f /usr/include/xcb/xcb.h ] || [ ! -f /usr/include/xcb/randr.h ]; then
    printf 'The WM (bridge-wm/wm.c) needs gcc and libxcb'"'"'s headers (libxcb1-dev and libxcb-randr0-dev, or libxcb)\n' >&2
    exit 1
fi
xres=()
if [ -f /usr/include/xcb/res.h ]; then xres=(-DHAVE_XRES -lxcb-res)
else printf 'No libxcb-res headers (libxcb-res0-dev): Linux programs that hang can not be ended from their windows\n' >&2; fi
xinput=()
if [ -f /usr/include/xcb/xinput.h ]; then xinput=(-DHAVE_XINPUT -lxcb-xinput)
else printf 'No libxcb-xinput headers (libxcb-xinput-dev): Print Screen does nothing while a menu of a Linux program is open\n' >&2; fi
temporary=$(mktemp "$root/.local/bridge/wm.XXXXXX")
if gcc -std=gnu11 -O2 -Wall -Wextra -o "$temporary" "$root/bridge-wm/wm.c" "${xres[@]}" "${xinput[@]}" -lxcb -lxcb-randr -lm; then
    chmod 755 "$temporary"
    mv -f -- "$temporary" "$root/.local/bridge/wm"
else
    rm -f -- "$temporary"
    printf 'The WM (bridge-wm/wm.c) did not build\n' >&2
    exit 1
fi
# The tray bridge (tray.c): Linux tray icons in the notification area. Also
# needed by the session; not -Werror, as the WM.
tray_libs="gio-2.0 gio-unix-2.0 gdk-pixbuf-2.0 xcb xcb-composite xcb-damage xcb-shape xcb-xtest"
if ! pkg-config --exists $tray_libs; then
    printf 'The tray bridge (bridge-wm/tray.c) needs the headers of: %s\n' "$tray_libs" >&2
    exit 1
fi
temporary=$(mktemp "$root/.local/bridge/tray.XXXXXX")
# shellcheck disable=SC2046
if gcc -std=gnu11 -O2 -Wall -Wextra -o "$temporary" "$root/bridge-wm/tray.c" $(pkg-config --cflags --libs $tray_libs) -lm; then
    chmod 755 "$temporary"
    mv -f -- "$temporary" "$root/.local/bridge/tray"
else
    rm -f -- "$temporary"
    printf 'The tray bridge (bridge-wm/tray.c) did not build\n' >&2
    exit 1
fi
# The session's resident helpers in C (session/*.c, greeter/xp-lock.c), each a
# small program that the supervisor runs; not -Werror, as the WM.
helper() {
    local name=$1 source=$2 libs=$3
    shift 3
    temporary=$(mktemp "$root/.local/bridge/$name.XXXXXX")
    # shellcheck disable=SC2046
    # The libraries after the other sources too, which may be the ones that use them.
    if gcc -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -o "$temporary" "$root/$source" \
        $(pkg-config --cflags $libs) "$@" $(pkg-config --libs $libs); then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$root/.local/bridge/$name"
    else
        rm -f -- "$temporary"
        printf '%s did not build\n' "$source" >&2
        exit 1
    fi
}
# The compositor of the Aero look (--theme aero); the other looks do without it.
if pkg-config --exists x11 xcomposite xdamage xfixes xrender xext gdk-pixbuf-2.0; then
    # With libXpresent its pictures follow the monitor; without, they come about 60 times a second.
    if pkg-config --exists xpresent; then
        helper glass bridge-wm/glass.c "x11 xcomposite xdamage xfixes xrender xext xpresent gdk-pixbuf-2.0" -DHAVE_XPRESENT -lm
    else
        printf 'No libXpresent headers (libxpresent-dev): moving windows will be less smooth with the Aero look\n' >&2
        helper glass bridge-wm/glass.c "x11 xcomposite xdamage xfixes xrender xext gdk-pixbuf-2.0" -lm
    fi
else
    printf 'No libXdamage headers (libxdamage-dev): the session will have no Aero look\n' >&2
fi
# Whole pictures on the monitor, no tearing (the supervisor runs it where a graphics card draws).
helper frames bridge-wm/frames.c "xcb xcb-composite xcb-damage xcb-present xcb-render xcb-shape xcb-xfixes"
# logind's Lock signal and sleep, for the lock screen.
helper logind-watch session/logind-watch.c gio-unix-2.0
# The keyboard's brightness keys.
helper brightness session/brightness.c gio-2.0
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
    local name=$1 source=$2
    temporary=$(mktemp "$root/.local/bridge/$name.XXXXXX")
    if gcc -std=gnu11 -O2 -Wall -Wextra -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE -pie \
        -Wl,-z,relro,-z,now -o "$temporary" "$root/$source"; then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$root/.local/bridge/$name"
    else
        rm -f -- "$temporary"
        printf '%s did not build\n' "$source" >&2
        exit 1
    fi
}
root_helper win4wine-account session/account-root.c
root_helper win4wine-network session/network-root.c
helper account-setup session/account-setup.c glib-2.0
# Samba set up for XP's folder sharing (scripts/setup.sh runs it as root).
helper samba-setup session/samba-setup.c glib-2.0
# Its shortcuts in My Network Places, written after each change.
helper network-shortcuts session/network-shortcuts.c gio-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# XP's lock screen, its Welcome screen (greeter/welcome.c).
helper xp-lock greeter/xp-lock.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/lockpam.c" "$root/greeter/res.c" -ldl -lpthread -lm
# XP's Welcome screen while the shell starts and its log-off screen while the
# session ends (the supervisor runs it).
helper xp-splash greeter/xp-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" -ldl -lm
# The shell's file dialogs for Linux applications; file-dialog.exe, below, shows them.
helper file-dialog session/file-dialog.c gio-2.0
# Print Screen and Alt+Print Screen (the WM runs it).
# The "Preparing your desktop" screen of an earlier version.
rm -f "$root/.local/bridge/prepare"
# LightDM's greeter that looks like XP's Welcome screen (greeter/install.sh installs it).
helper xp-greeter greeter/xp-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/ldm.c" -ldl -lm
# Windows 7's Welcome, log-off and shut-down screens (the supervisor runs it).
helper w7-splash greeter/w7-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" -ldl -lm
# LightDM's greeter that looks like Windows 7's logon screen (greeter/install.sh --win7 installs it).
helper win7-greeter greeter/win7-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/ldm.c" -ldl -lm
# X cursor themes from the user's XP, ReactOS or Windows 7 cursors (scripts/setup.sh, greeter/install.sh).
helper cursor-theme greeter/cursors.c "glib-2.0 cairo" -I"$root/greeter" "$root/greeter/res.c" -lm
# The lock screens of Windows 7 to 10, ReactOS and Windows 2000 (the supervisor runs it when the screen locks).
helper shell-lock greeter/shell-lock.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/w8logon.c" "$root/greeter/w8screen.c" "$root/greeter/pixbuf.c" "$root/greeter/rosdialog.c" "$root/greeter/classic.c" \
    "$root/greeter/w2kdialog.c" "$root/session/w4w.c" \
    "$root/greeter/lockpam.c" "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" -ldl -lm
# LightDM's ReactOS logon screen (greeter/install.sh --reactos installs it).
helper reactos-greeter greeter/reactos-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    "$root/greeter/rosdialog.c" "$root/greeter/classic.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/greeter/ldm.c" -ldl -lm
# LightDM's Windows 2000 logon screen (greeter/install.sh --win2k installs it).
helper win2k-greeter greeter/win2k-greeter.c "pangocairo gdk-pixbuf-2.0 gobject-2.0 x11 xcursor" -I"$root/greeter" \
    -I"$root/session" "$root/greeter/w2kdialog.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/greeter/ldm.c" \
    "$root/session/w4w.c" -ldl -lm
# Windows 2000's status dialog while its shell starts and while the session ends (the supervisor runs it).
helper w2k-splash greeter/w2k-splash.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w2kdialog.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" \
    "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/session/w4w.c" -ldl -lm
# Print Screen and Alt+Print Screen: the picture on the clipboard (the WM, or
# labwc, runs it). With wayland-client, it takes the Wayland session's picture
# from the compositor (wlr-screencopy, wayland/protocols).
if pkg-config --exists wayland-client xrandr && command -v wayland-scanner >/dev/null; then
    protocol=$(mktemp -d "$root/.local/bridge/screencopy.XXXXXX")
    xml=$root/wayland/protocols/wlr-screencopy-unstable-v1.xml
    wayland-scanner client-header "$xml" "$protocol/wlr-screencopy-unstable-v1-client-protocol.h"
    wayland-scanner private-code "$xml" "$protocol/wlr-screencopy-unstable-v1-protocol.c"
    helper screenshot session/screenshot.c "x11 xrandr gdk-pixbuf-2.0 wayland-client" -DSCREENCOPY \
        -I"$protocol" "$protocol/wlr-screencopy-unstable-v1-protocol.c"
    rm -rf -- "$protocol"
else
    helper screenshot session/screenshot.c "x11 gdk-pixbuf-2.0"
fi
# Windows 2000's Ctrl+Alt+Delete dialog (the WM runs it in the Windows 2000 session).
helper win2k-security greeter/win2k-security.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" \
    -I"$root/session" "$root/greeter/w2kdialog.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" \
    "$root/greeter/welcome.c" "$root/greeter/res.c" "$root/greeter/xwin.c" "$root/session/w4w.c" -ldl -lm
# Ctrl+Alt+Del in the sessions of Windows Vista and later (the WM runs it).
helper w7-security greeter/w7-security.c "pangocairo gdk-pixbuf-2.0 x11 xcursor" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/w8screen.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/greeter/xwin.c" "$root/session/w4w.c" -ldl -lm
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
    "$root/greeter/w2kdialog.c" "$root/greeter/classic.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" \
    "$root/greeter/res.c" "$root/session/w4w.c" -lm
# Windows 7's logon screen's drawing (greeter/w7logon.c) alone, for tests/win7_greeter.py.
helper w7-render tests/w7-render.c "pangocairo gdk-pixbuf-2.0" -I"$root/greeter" -I"$root/session" \
    "$root/greeter/w7logon.c" "$root/greeter/pixbuf.c" "$root/greeter/welcome.c" "$root/greeter/res.c" \
    "$root/session/w4w.c" -lm
# The session's supervisor, with its screen savers, lock screen and permission
# prompt (session/screen.c), the shell's DPI and bitmap fonts for Linux applications
# (session/dpi.c, session/bitmap-fonts.c), its log off (session/logoff.c), its XSETTINGS manager
# (session/xsettings.c) and what the session's programs in C share (session/w4w.c).
helper supervisor session/supervisor.c "xcb xcb-randr glib-2.0" -I"$root/session" "$root/session/screen.c" "$root/session/bitmap-fonts.c" \
    "$root/session/dpi.c" "$root/session/logoff.c" "$root/session/xsettings.c" "$root/session/shells.c" \
    "$root/session/w4w.c" -lm
# The keyboard layout of XP's input languages (session/keyboard.c), for the
# supervisor, proxy.exe, the Wayland session and w4w extras.
helper keyboard session/keyboard.c glib-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# What Windows' settings dialogs change on the Linux system (session/settings.c),
# which Wine runs (WIN4WINE_SETTINGS) and the supervisor at logon.
helper settings session/settings.c glib-2.0 -I"$root/session" "$root/session/w4w.c" -lm
# win4wine-wine (session/wine.c): "wine" as the session runs it, from outside
# the session; session/install.sh puts it into ~/.local/bin.
helper win4wine-wine session/wine.c glib-2.0 -I"$root/session" "$root/session/shells.c" "$root/session/w4w.c" -lm
# The screen savers' idle time (session/idle-watch.c), a native program too;
# not -Werror, as the WM (GCC 15 with glibc 2.43's fortified read() warns).
if command -v gcc >/dev/null && [ -f /usr/include/X11/extensions/sync.h ]; then
    temporary=$(mktemp "$root/.local/bridge/idle-watch.XXXXXX")
    if gcc -std=gnu11 -O2 -Wall -Wextra -o "$temporary" "$root/session/idle-watch.c" -lXext -lX11; then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$root/.local/bridge/idle-watch"
    else
        rm -f -- "$temporary"
        exit 1
    fi
else
    printf 'No gcc or libXext headers (libxext-dev): the session will have no screen saver\n' >&2
fi
# Sessions may still map these PE files. Publish new inodes without truncating
# an executable that another Wine process is using.
compile "$root/.local/bridge/proxy.exe" "$root/bridge-wm/proxy.c" "$root/bridge-wm/hung.c" -luser32 -lgdi32 -lshell32 -luxtheme -ladvapi32
compile "$root/.local/bridge/inspect.exe" "$root/bridge-wm/inspect.c" -luser32 -lgdi32 -lole32 -lshell32 -luuid
# 64-bit, as Windows Vista's and later shells, whose own dialog it shows; 32-bit, as the files of the older ones.
compile "$root/.local/bridge/file-dialog32.exe" "$root/bridge-wm/file-dialog.c" -mwindows -lole32 -lshell32 -lcomdlg32 -luser32 -luuid
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/file-dialog.exe" "$root/bridge-wm/file-dialog.c" -mwindows \
    -lole32 -lshell32 -lcomdlg32 -luser32 -luuid
compile "$root/.local/bridge/menu-settings.exe" "$root/prefix/menu-settings.c" -lshell32
compile "$root/.local/bridge/theme-settings.exe" "$root/prefix/theme-settings.c" -luxtheme
# The time zones' names in the prefix's language and XP's map regions (w4w extras).
compile "$root/.local/bridge/tz-names.exe" "$root/prefix/tz-names.c" -ladvapi32
compile "$root/.local/bridge/wallpaper-convert.exe" -municode "$root/prefix/wallpaper-convert.c" -lole32 -luuid -lwindowscodecs
# Windows 8.1's component manifests, which its media has compressed (w4w extract-win81).
compile "$root/.local/bridge/expand-manifests.exe" "$root/prefix/expand-manifests.c"
# Windows 7's shell prefix (w4w win7).
compile "$root/.local/bridge/theme-fonts.exe" "$root/prefix/theme-fonts.c" -luxtheme
compile "$root/.local/bridge/user-profile.exe" -municode "$root/prefix/user-profile.c" -lole32 -lshell32 -luuid
# Windows 2000's shell prefix (w4w win2k): the setup INFs' defaults.
compile "$root/.local/bridge/win2k-defaults.exe" "$root/prefix/win2k-defaults.c" -lsetupapi -lshell32
# Linux applications in the XP Start menu (session/linux-apps.c).
# Its manifest asks for common controls 6: themed buttons in its message boxes.
i686-w64-mingw32-windres -I "$root/session" "$root/session/linux-launch.rc" -O coff -o "$root/.local/bridge/linux-launch.res"
compile "$root/.local/bridge/linux-launch.exe" "$root/session/linux-launch.c" "$root/.local/bridge/linux-launch.res" \
    -mwindows -luser32 -lshell32
rm -f "$root/.local/bridge/linux-launch.res"
# Its helper for "Mount" on disc images (--mount-iso) is iso-mount above.
# The icon of .iso files (w4w extras).
install -m 644 "$root/resources/iso-disc.ico" "$root/.local/bridge/iso-disc.ico"
compile "$root/.local/bridge/linux-links.exe" "$root/session/linux-links.c" -lole32 -lshell32 -luuid
# Windows 7's default taskbar pin (w4w win7, once from RunOnce).
compile "$root/.local/bridge/taskbar-pin.exe" "$root/session/taskbar-pin.c" -lole32 -lshell32
# XP's logon and log off sounds (session/supervisor.c).
compile "$root/.local/bridge/playsound.exe" "$root/session/playsound.c" -mwindows -lwinmm -lshell32
# XP Explorer's helpers (xp-explorer/helpers), for the session too: the
# notification area's network, battery and volume icons, the Start menu's
# most used programs, and the stand-in iexplore.exe that opens the Linux browser.
helpers=$root/xp-explorer/helpers
i686-w64-mingw32-windres -I "$helpers" "$helpers/xptray.rc" -O coff -o "$root/.local/bridge/xptray.res"
compile "$root/.local/bridge/xptray.exe" -std=gnu11 "$helpers/xptray.c" "$root/.local/bridge/xptray.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lkernel32 -ladvapi32 -lwinmm -lshell32 -lshlwapi -lole32 -loleaut32 -luuid
rm -f "$root/.local/bridge/xptray.res"
# AutoPlay and AutoRun for sticks and disc images, which xptray.exe starts.
i686-w64-mingw32-windres -I "$helpers" "$helpers/autoplay.rc" -O coff -o "$root/.local/bridge/autoplay.res"
compile "$root/.local/bridge/autoplay.exe" -std=gnu11 "$helpers/autoplay.c" "$root/.local/bridge/autoplay.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lshell32 -lshlwapi -ladvapi32
rm -f "$root/.local/bridge/autoplay.res"
compile "$root/.local/bridge/startmenu.exe" -std=gnu11 "$helpers/startmenu.c" -lshell32 -lole32 -luuid -ladvapi32 -luser32
# The Windows 8 session's Start screen and Windows 10's Start menu; 64-bit, as that shell and its icons' handlers.
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/startscreen.exe" -std=gnu11 "$helpers/startscreen.c" "$helpers/startmenu10.c" \
    "$helpers/flyouts10.c" "$helpers/canvas10.c" -mwindows -lcomctl32 -lgdi32 -luser32 -lshell32 -lshlwapi -lole32 -loleaut32 -luuid -ladvapi32 \
    -lwinmm -lwlanapi
# Starts the apps that come with Windows 8 itself (PC settings), for its shell (w8apps.dll) and by name (w8-app.exe).
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/w8apps.dll" -std=gnu11 -shared "$helpers/w8apps.c" \
    -static-libgcc -lole32 -luser32 -ladvapi32 -lruntimeobject -luuid
# The settings in Windows 8.1's search.
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/w8settings.dll" -std=gnu11 -Wno-unused-parameter -shared "$helpers/w8settings.c" \
    -static-libgcc -lole32 -lshell32 -lshlwapi -luser32 -luuid
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/w8-app.exe" -std=gnu11 "$helpers/w8-app.c" -mwindows -static-libgcc -lole32
# The navigation server that Windows 10's immersive shell needs.
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/w10-host.exe" -std=gnu11 "$helpers/w10-host.c" -mwindows -static-libgcc -lole32 -ladvapi32
# The Windows NT 3.51 session's desktop, which starts Program Manager.
compile "$root/.local/bridge/nt351-shell.exe" -std=gnu11 "$helpers/nt351shell.c" -mwindows -lole32 -luuid -lshell32 -luser32 -lgdi32 -ladvapi32
compile "$root/.local/bridge/iexplore.exe" -std=gnu11 "$helpers/iexplore.c" -mwindows -lshell32
# XP Explorer's Linux columns and "Open in Linux Terminal", in-process shell extensions.
compile "$root/.local/bridge/linuxcols.dll" -std=gnu11 -shared "$helpers/linuxcols.c" "$helpers/linuxcols.def" \
    -Wl,--kill-at -static-libgcc -lole32 -loleaut32 -ladvapi32 -lshell32 -luser32 -luuid
# Linux commands in the Run dialog (a shell execute hook), and the same for
# Windows 7's 64-bit explorer: its exports are undecorated.
compile "$root/.local/bridge/linuxrun.dll" -std=gnu11 -shared "$helpers/linuxrun.c" "$helpers/linuxrun.def" \
    -Wl,--kill-at -static-libgcc -lole32 -luser32 -ladvapi32 -luuid
def64=$root/.local/bridge/linuxrun64.def
sed 's/@[0-9]*\( PRIVATE\)*$/\1/' "$helpers/linuxrun.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/linuxrun64.dll" -std=gnu11 -shared "$helpers/linuxrun.c" "$def64" \
    -static-libgcc -lole32 -luser32 -ladvapi32 -luuid
rm -f "$def64"
# ReactOS's list of file names while typing, one call at a time (w4w reactos puts it in C:\ros).
compile "$root/.local/bridge/roscomplete.dll" -std=gnu11 -shared "$helpers/roscomplete.c" "$helpers/roscomplete.def" \
    -Wl,--kill-at -static-libgcc -lole32 -luuid
# XP's network drives: a network provider that mounts SMB shares with gvfs, and
# its helper beside it (smb-connect, below).
compile "$root/.local/bridge/linuxnp.dll" -std=gnu11 -shared "$helpers/linuxnp.c" "$helpers/linuxnp.def" \
    -Wl,--kill-at -static-libgcc
# XP's folder sharing: the provider Wine's netapi32 passes shares to (patch
# 0269), and its helper beside it (smb-share, below).
compile "$root/.local/bridge/linuxshare.dll" -std=gnu11 -shared "$helpers/linuxshare.c" "$helpers/linuxshare.def" \
    -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32 \
    -loleaut32 -luuid
# XP's User Accounts: the provider Wine's netapi32 passes accounts to (patch 0272), and
# its helper beside it (account, below), which runs the root helper through pkexec.
compile "$root/.local/bridge/linuxaccounts.dll" -std=gnu11 -shared "$helpers/linuxaccounts.c" \
    "$helpers/linuxaccounts.def" -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32
# The same for Windows 7's 64-bit User Accounts (w4w win7 puts it in
# C:\w7\bin as linuxaccounts.dll): its exports are undecorated.
def64=$(mktemp --suffix=.def "$root/.local/bridge/linuxaccounts64.XXXXXX")
sed 's/@[0-9]*$//' "$helpers/linuxaccounts.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/linuxaccounts64.dll" -std=gnu11 -shared \
    "$helpers/linuxaccounts.c" "$def64" -static-libgcc -lnetapi32 -ladvapi32 || { rm -f -- "$def64"; exit 1; }
rm -f -- "$def64"
# A MIDI output device on DirectMusic's synth with XP's gm.dls, which winmm
# loads from Drivers32 (Wine patch 0309).
compile "$root/.local/bridge/swsynth.dll" -std=gnu11 -shared -D_WIN32_WINNT=0x0602 "$helpers/swsynth.c" \
    "$helpers/swsynth.def" -Wl,--kill-at -static-libgcc -lwinmm -lole32 -luuid
# The same for Windows 7's 64-bit programs (w4w win7 puts it in C:\w7\bin
# as swsynth.dll): its exports are undecorated.
def64=$(mktemp --suffix=.def "$root/.local/bridge/swsynth64.XXXXXX")
sed 's/@[0-9]*$//' "$helpers/swsynth.def" > "$def64"
MINGW_CC=x86_64-w64-mingw32-gcc compile "$root/.local/bridge/swsynth64.dll" -std=gnu11 -shared \
    -D_WIN32_WINNT=0x0602 "$helpers/swsynth.c" "$def64" -static-libgcc -lwinmm -lole32 -luuid ||
    { rm -f -- "$def64"; exit 1; }
rm -f -- "$def64"
# Stand-ins for XP programs that the prefix lacks: one source under two names;
# w4w extras installs each only where XP has none.
for name in hnetwiz.dll wzcdlg.dll; do
    compile "$root/.local/bridge/$name" -std=gnu11 -shared "$helpers/notimpl.c" "$helpers/notimpl.def" \
        -Wl,--kill-at -static-libgcc -luser32 -lshell32 -lole32 -luuid
done
# XP's devmgr.dll, which XP x64's medium does not have in 32 bits (w4w extras).
compile "$root/.local/bridge/devmgr.dll" -std=gnu11 -shared "$helpers/devmgr.c" "$helpers/devmgr.def" \
    -Wl,--kill-at -static-libgcc
# Control Panel's User Accounts: a stand-in for XP's nusrmgr.cpl that opens the dialog
# above (w4w extras puts it in the system directory).
compile "$root/.local/bridge/nusrmgr.cpl" -std=gnu11 -shared "$helpers/linuxusers.c" "$helpers/linuxusers.def" \
    -Wl,--kill-at -static-libgcc -luser32
# XP's systray.exe, which Sounds and Audio Devices runs to show the volume icon
# (xptray.exe's); in the system directory too.
compile "$root/.local/bridge/systray.exe" -std=gnu11 "$helpers/systray.c" -mwindows -luser32 -ladvapi32
# Qt applications in the classic look, for each Qt whose headers are installed;
# the session works without it.
"$root/qt/build.sh" || printf 'The Qt style (qt/) did not build: Qt applications keep their own look\n' >&2
# GTK 2 and 3 applications too
"$root/gtk/build.sh" || printf 'The GTK style (gtk/) did not build: GTK applications keep their own look\n' >&2
