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
# The X11 WM (wm.c), a native program. Without gcc and libxcb's headers the
# session runs wm.py instead. A new inode: the running WM keeps its own.
if command -v gcc >/dev/null && [ -f /usr/include/xcb/xcb.h ]; then
    temporary=$(mktemp "$root/.local/bridge/wm.XXXXXX")
    if gcc -std=gnu11 -O2 -Wall -Wextra -Werror -o "$temporary" "$root/bridge-wm/wm.c" -lxcb -lm; then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$root/.local/bridge/wm"
    else
        # A compiler newer than the one it was written with may warn: run
        # wm.py rather than stop the setup, and not an older wm.c.
        rm -f -- "$temporary" "$root/.local/bridge/wm"
        printf 'wm.c did not build: the session will run wm.py\n' >&2
    fi
else
    printf 'No gcc or libxcb headers (libxcb1-dev): the session will run wm.py\n' >&2
fi
# The screen savers' idle time (session/idle-watch.c), a native program too.
if command -v gcc >/dev/null && [ -f /usr/include/X11/extensions/sync.h ]; then
    temporary=$(mktemp "$root/.local/bridge/idle-watch.XXXXXX")
    if gcc -std=gnu11 -O2 -Wall -Wextra -Werror -o "$temporary" "$root/session/idle-watch.c" -lXext -lX11; then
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
compile "$root/.local/bridge/menu-settings.exe" "$root/prefix/menu-settings.c" -lshell32
compile "$root/.local/bridge/theme-settings.exe" "$root/prefix/theme-settings.c" -luxtheme
compile "$root/.local/bridge/wallpaper-convert.exe" -municode "$root/prefix/wallpaper-convert.c" -lole32 -luuid -lwindowscodecs
# Windows 7's shell prefix (prefix/win7.py).
compile "$root/.local/bridge/theme-fonts.exe" "$root/prefix/theme-fonts.c" -luxtheme
compile "$root/.local/bridge/user-profile.exe" -municode "$root/prefix/user-profile.c" -lole32 -lshell32 -luuid
# Linux applications in the XP Start menu (session/linux_apps.py).
# Its manifest asks for common controls 6: themed buttons in its message boxes.
i686-w64-mingw32-windres -I "$root/session" "$root/session/linux-launch.rc" -O coff -o "$root/.local/bridge/linux-launch.res"
compile "$root/.local/bridge/linux-launch.exe" "$root/session/linux-launch.c" "$root/.local/bridge/linux-launch.res" \
    -mwindows -luser32 -lshell32
rm -f "$root/.local/bridge/linux-launch.res"
# Its helper for "Mount" on disc images (--mount-iso), installed beside it.
install -m 644 "$root/session/iso_mount.py" "$root/.local/bridge/iso_mount.py"
# The icon of .iso files (prefix/extras.py).
install -m 644 "$root/resources/iso-disc.ico" "$root/.local/bridge/iso-disc.ico"
compile "$root/.local/bridge/linux-links.exe" "$root/session/linux-links.c" -lole32 -lshell32 -luuid
# XP's logon and log off sounds (session/supervisor.py).
compile "$root/.local/bridge/playsound.exe" "$root/session/playsound.c" -mwindows -lwinmm -lshell32
# The session's keyboard layout follows XP's input languages (session/keyboard.py).
compile "$root/.local/bridge/keyboard-watch.exe" "$root/session/keyboard-watch.c" -mwindows -lshell32 -ladvapi32
# XP Explorer's helpers (xp-explorer/helpers), for the session too: the
# notification area's network, battery and volume icons, the Start menu's
# most used programs, and the stand-in iexplore.exe that opens the Linux browser.
helpers=$root/xp-explorer/helpers
i686-w64-mingw32-windres -I "$helpers" "$helpers/xptray.rc" -O coff -o "$root/.local/bridge/xptray.res"
compile "$root/.local/bridge/xptray.exe" -std=gnu11 "$helpers/xptray.c" "$root/.local/bridge/xptray.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lkernel32 -ladvapi32 -lwinmm -lshell32 -lshlwapi
rm -f "$root/.local/bridge/xptray.res"
# AutoPlay and AutoRun for sticks and disc images, which xptray.exe starts.
i686-w64-mingw32-windres -I "$helpers" "$helpers/autoplay.rc" -O coff -o "$root/.local/bridge/autoplay.res"
compile "$root/.local/bridge/autoplay.exe" -std=gnu11 "$helpers/autoplay.c" "$root/.local/bridge/autoplay.res" \
    -mwindows -lcomctl32 -lgdi32 -luser32 -lshell32 -lshlwapi -ladvapi32
rm -f "$root/.local/bridge/autoplay.res"
compile "$root/.local/bridge/startmenu.exe" -std=gnu11 "$helpers/startmenu.c" -lshell32 -lole32 -luuid -ladvapi32 -luser32
compile "$root/.local/bridge/iexplore.exe" -std=gnu11 "$helpers/iexplore.c" -mwindows -lshell32
# XP Explorer's Linux columns and "Open in Linux Terminal", in-process shell extensions.
compile "$root/.local/bridge/linuxcols.dll" -std=gnu11 -shared "$helpers/linuxcols.c" "$helpers/linuxcols.def" \
    -Wl,--kill-at -static-libgcc -lole32 -loleaut32 -ladvapi32 -lshell32 -luser32 -luuid
# XP's network drives: a network provider that mounts SMB shares with gvfs, and
# its helper beside it (session/smb_connect.py).
compile "$root/.local/bridge/lunaticnp.dll" -std=gnu11 -shared "$helpers/lunaticnp.c" "$helpers/lunaticnp.def" \
    -Wl,--kill-at -static-libgcc
install -m 644 "$root/session/smb_connect.py" "$root/.local/bridge/smb_connect.py"
# XP's folder sharing: the provider Wine's netapi32 passes shares to (patch
# 0180), and its helper beside it (session/smb_share.py).
compile "$root/.local/bridge/lunaticshare.dll" -std=gnu11 -shared "$helpers/lunaticshare.c" "$helpers/lunaticshare.def" \
    -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32 \
    -loleaut32 -luuid
install -m 644 "$root/session/smb_share.py" "$root/.local/bridge/smb_share.py"
# smb_share.py imports these two (plans/acl-overhaul.md, task 9): without them the share helper fails.
install -m 644 "$root/session/posix_acl.py" "$root/session/wine_dacl.py" "$root/.local/bridge/"
# XP's User Accounts: the provider Wine's netapi32 passes accounts to (patch 0183), and
# its helper beside it (session/account.py), which runs the root helper through pkexec.
compile "$root/.local/bridge/lunaticaccounts.dll" -std=gnu11 -shared "$helpers/lunaticaccounts.c" \
    "$helpers/lunaticaccounts.def" -Wl,--kill-at -static-libgcc -lnetapi32 -ladvapi32
install -m 644 "$root/session/account.py" "$root/.local/bridge/account.py"
# Control Panel's User Accounts: a stand-in for XP's nusrmgr.cpl that opens the dialog
# above (prefix/extras.py puts it in the system directory).
compile "$root/.local/bridge/nusrmgr.cpl" -std=gnu11 -shared "$helpers/lunaticusers.c" "$helpers/lunaticusers.def" \
    -Wl,--kill-at -static-libgcc -luser32
