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
# Sessions may still map these PE files. Publish new inodes without truncating
# an executable that another Wine process is using.
compile "$root/.local/bridge/proxy.exe" "$root/bridge-wm/proxy.c" -luser32 -lgdi32 -lshell32 -luxtheme
compile "$root/.local/bridge/inspect.exe" "$root/bridge-wm/inspect.c" -luser32 -lgdi32 -lole32 -lshell32 -luuid
compile "$root/.local/bridge/menu-settings.exe" "$root/prefix/menu-settings.c" -lshell32
compile "$root/.local/bridge/theme-settings.exe" "$root/prefix/theme-settings.c" -luxtheme
compile "$root/.local/bridge/wallpaper-convert.exe" -municode "$root/prefix/wallpaper-convert.c" -lole32 -luuid -lwindowscodecs
# Windows 7's shell prefix (prefix/win7.py).
compile "$root/.local/bridge/theme-fonts.exe" "$root/prefix/theme-fonts.c" -luxtheme
compile "$root/.local/bridge/user-profile.exe" -municode "$root/prefix/user-profile.c" -lole32 -lshell32 -luuid
# Linux applications in the XP Start menu (session/linux_apps.py).
compile "$root/.local/bridge/linux-launch.exe" "$root/session/linux-launch.c" -mwindows -luser32
compile "$root/.local/bridge/linux-links.exe" "$root/session/linux-links.c" -lole32 -lshell32 -luuid
# Session logon and logoff sounds (session/supervisor.py).
compile "$root/.local/bridge/playsound.exe" "$root/session/playsound.c" -mwindows -lwinmm -lshell32 -ladvapi32
# The session's keyboard layout follows XP's input languages (session/keyboard.py).
compile "$root/.local/bridge/keyboard-watch.exe" "$root/session/keyboard-watch.c" -mwindows -lshell32 -ladvapi32
compile "$root/.local/bridge/snip.exe" "$root/session/snip.c" -mwindows -lshell32 -luser32
compile "$root/.local/bridge/win2k-system.exe" "$root/prefix/win2k-system.c" -mwindows -luser32
logo_source=()
if [[ -n ${1:-} ]]; then
    runtime=$(cd -- "$(dirname -- "$1")/.." && pwd)
    logo_source=("$runtime/lib/wine/i386-windows/winecfg.exe")
else
    for runtime in "$root/.local/wine-install" "$root/.local/wine-install-win2k"; do
        winecfg=$runtime/lib/wine/i386-windows/winecfg.exe
        if [[ -f $winecfg ]]; then
            logo_source=("$winecfg")
            break
        fi
    done
fi
python3 "$root/session/control-icons.py" "$root/.local/bridge" "${logo_source[@]}"
i686-w64-mingw32-windres -I "$root/session" -I "$root/.local/bridge" "$root/session/win4wine-cpl.rc" -O coff -o "$root/.local/bridge/win4wine-cpl.res"
compile "$root/.local/bridge/win4wine.cpl" "$root/session/win4wine-cpl.c" "$root/session/win4wine-properties.c" \
    "$root/.local/bridge/win4wine-cpl.res" -shared -Wl,--kill-at -luser32 -lcomctl32 -ladvapi32 -lshell32
rm -f "$root/.local/bridge/win4wine-cpl.res"
compile "$root/.local/bridge/session-end.exe" "$root/session/session-end.c" -mwindows -luser32
compile "$root/.local/bridge/win2k-defaults.exe" "$root/prefix/win2k-defaults.c" -lsetupapi -lshell32
# XP Explorer's helpers (xp-explorer/helpers), for the session too: the
# notification area's network, battery and volume icons, the Start menu's
# most used programs, and the stand-in iexplore.exe that opens the Linux browser.
helpers=$root/xp-explorer/helpers
compile "$root/.local/bridge/win4wine-taskbar-lock.dll" "$helpers/taskbar-lock.c" \
    -shared -Wl,--kill-at -luser32 -lgdi32 -ladvapi32
i686-w64-mingw32-windres -I "$helpers" "$helpers/xptray.rc" -O coff -o "$root/.local/bridge/xptray.res"
compile "$root/.local/bridge/xptray.exe" -std=gnu11 "$helpers/xptray.c" "$helpers/network-navigation.c" \
    "$root/.local/bridge/xptray.res" -mwindows -lcomctl32 -lgdi32 -luser32 -lkernel32 -lole32 -luuid
rm -f "$root/.local/bridge/xptray.res"
compile "$root/.local/bridge/startmenu.exe" -std=gnu11 "$helpers/startmenu.c" -lshell32 -lole32 -luuid -ladvapi32 -luser32
compile "$root/.local/bridge/iexplore.exe" -std=gnu11 "$helpers/iexplore.c" -mwindows -lshell32
