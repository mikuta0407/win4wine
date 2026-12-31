#!/bin/bash
# install.sh [--reactos | --win7 | --win2k] [--wayland LABWC] : the XP shell's X11 session, and
# with a labwc built by wayland/build.sh also its Wayland session. With --reactos,
# instead the "ReactOS Shell" session, which reads ~/.config/win4wine/reactos-session.json
# (with --wayland also its Wayland session). With --win7, instead the "Windows 7 Shell"
# session, which reads ~/.config/win4wine/win7-session.json (with --wayland
# also its Wayland session). With --win2k, instead the "Windows 2000 Shell" session,
# which reads ~/.config/win4wine/win2k-session.json (with --wayland also its
# Wayland session). The sessions of shells set up earlier stay; those
# that ran the Python supervisor of this checkout (before 0.18) run the C one.
# Also, per user, ~/.local/bin/win4wine-wine (session/wine.c).
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
[[ $root != *$'\n'* ]] || exit 1
labwc=
reactos=no
win7=no
win2k=no
if [[ ${1:-} == --reactos ]]; then
    reactos=yes
    shift
elif [[ ${1:-} == --win7 ]]; then
    win7=yes
    shift
elif [[ ${1:-} == --win2k ]]; then
    win2k=yes
    shift
fi
other=no
[[ $reactos == no && $win7 == no && $win2k == no ]] || other=yes
if [[ ${1:-} == --wayland ]]; then
    labwc=$(realpath -e -- "${2:?--wayland needs the labwc binary}")
    [[ $labwc != *$'\n'* ]] || exit 1
fi
# As root (a fresh system without sudo) or through sudo
as_root() { if [[ $EUID -eq 0 ]]; then "$@"; else sudo "$@"; fi; }
wrapper=$(mktemp)
trap 'rm -f "$wrapper"' EXIT
# /usr/local/bin/NAME-session: the X11 session of a shell, with CONFIG, if not session.json
x11_session() {
    local name=$1 config=${2:-} root=$root
    # The XP shell of all users (scripts/system-install.sh); the others run from the checkout.
    [[ $name != xp-shell || -z ${WIN4WINE_SYSTEM_ROOT:-} ]] || root=$WIN4WINE_SYSTEM_ROOT
    if [[ -n $config ]]; then
        printf '#!/bin/bash\nexec %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/%s" "$@"\n' \
            "$root/.local/bridge/supervisor" "$config" > "$wrapper"
    else
        printf '#!/bin/bash\nexec %q "$@"\n' "$root/.local/bridge/supervisor" > "$wrapper"
    fi
    as_root install -Dm755 "$wrapper" "/usr/local/bin/$name-session"
}
# The XP shell's session only when that is the shell being set up: with
# --reactos, --win7 or --win2k alone there is no session.json, and the login
# screen would list an "XP Shell" session that ends at once.
if [[ $other == no ]]; then
    x11_session xp-shell
    as_root install -Dm644 "$root/session/xp-shell.desktop" /usr/share/xsessions/xp-shell.desktop
    printf 'Installed Xsession. Configuration: ~/.config/win4wine/session.json\n'
fi
# win4wine-wine: "wine" as the session runs it, for terminals outside the
# session. Per user, as it runs this user's checkout and session.json.
printf '#!/bin/bash\nexec %q "$@"\n' "$root/.local/bridge/win4wine-wine" > "$wrapper"
install -Dm755 "$wrapper" "$HOME/.local/bin/win4wine-wine"
printf 'Installed ~/.local/bin/win4wine-wine\n'
if [[ $reactos == yes ]]; then
    x11_session reactos-shell reactos-session.json
    as_root install -Dm644 "$root/session/reactos-shell.desktop" /usr/share/xsessions/reactos-shell.desktop
    printf 'Installed the ReactOS shell Xsession. Configuration: ~/.config/win4wine/reactos-session.json\n'
fi
if [[ $win7 == yes ]]; then
    x11_session windows7-shell win7-session.json
    as_root install -Dm644 "$root/session/windows7-shell.desktop" /usr/share/xsessions/windows7-shell.desktop
    printf 'Installed the Windows 7 shell Xsession. Configuration: ~/.config/win4wine/win7-session.json\n'
fi
if [[ $win2k == yes ]]; then
    x11_session win2k-shell win2k-session.json
    as_root install -Dm644 "$root/session/win2k-shell.desktop" /usr/share/xsessions/win2k-shell.desktop
    printf 'Installed the Windows 2000 shell Xsession. Configuration: ~/.config/win4wine/win2k-session.json\n'
fi
if [[ -n $labwc ]]; then
    if [[ $other == no ]]; then
        printf '#!/bin/bash\nexec %q %q\n' "$root/wayland/session.sh" "$labwc" > "$wrapper"
        as_root install -Dm755 "$wrapper" /usr/local/bin/xp-shell-wayland-session
        as_root install -Dm644 "$root/session/xp-shell-wayland.desktop" \
            /usr/share/wayland-sessions/xp-shell-wayland.desktop
        printf 'Installed the Wayland session (%s)\n' "$labwc"
    fi
    if [[ $reactos == yes ]]; then
        printf '#!/bin/bash\nexec %q %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/reactos-session.json" "$@"\n' \
            "$root/wayland/session.sh" "$labwc" > "$wrapper"
        as_root install -Dm755 "$wrapper" /usr/local/bin/reactos-shell-wayland-session
        as_root install -Dm644 "$root/session/reactos-shell-wayland.desktop" \
            /usr/share/wayland-sessions/reactos-shell-wayland.desktop
        printf 'Installed the ReactOS shell Wayland session\n'
    fi
    if [[ $win7 == yes ]]; then
        printf '#!/bin/bash\nexec %q %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/win7-session.json" "$@"\n' \
            "$root/wayland/session.sh" "$labwc" > "$wrapper"
        as_root install -Dm755 "$wrapper" /usr/local/bin/windows7-shell-wayland-session
        as_root install -Dm644 "$root/session/windows7-shell-wayland.desktop" \
            /usr/share/wayland-sessions/windows7-shell-wayland.desktop
        printf 'Installed the Windows 7 shell Wayland session\n'
    fi
    if [[ $win2k == yes ]]; then
        printf '#!/bin/bash\nexec %q %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/win2k-session.json" "$@"\n' \
            "$root/wayland/session.sh" "$labwc" > "$wrapper"
        as_root install -Dm755 "$wrapper" /usr/local/bin/win2k-shell-wayland-session
        as_root install -Dm644 "$root/session/win2k-shell-wayland.desktop" \
            /usr/share/wayland-sessions/win2k-shell-wayland.desktop
        printf 'Installed the Windows 2000 shell Wayland session\n'
    fi
fi
# Sessions of the other shells, set up earlier from this checkout with the
# Python supervisor (session/supervisor.py, gone in 0.18): the login screen
# lists them still, and they would end at once. (The Wayland sessions run
# wayland/session.sh, which runs the C supervisor already.)
old=$(printf %q "$root/session/supervisor.py")
for shell in xp-shell:: reactos-shell:reactos-session.json windows7-shell:win7-session.json; do
    name=${shell%%:*} config=${shell#*:}
    config=${config#:}
    grep -qF -- "$old" "/usr/local/bin/$name-session" 2>/dev/null || continue
    x11_session "$name" "$config"
    printf 'Updated /usr/local/bin/%s-session to the C supervisor\n' "$name"
done
