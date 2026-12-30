#!/bin/bash
# install.sh [--KEY] [--wayland LABWC] : the X11 session of a shell, and with a
# labwc built by wayland/build.sh also its Wayland session (where it has one).
#
# Without --KEY, the XP shell's session, which reads ~/.config/win4wine/session.json.
# KEY is reactos, win7, vista, win8, win81, win10, win1507, win2k, nt4, winme, win98, win95,
# nt351, wfw311, win211 or win101 (session/shells.c): instead that shell's session,
# which reads KEY-session.json. The sessions of shells set up earlier stay; those
# that ran the Python supervisor of this checkout (before 0.18) run the C one.
# Also, per user, ~/.local/bin/win4wine-wine (session/wine.c).
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
[[ $root != *$'\n'* ]] || exit 1
labwc=
# NAME: the session's file in session/ and in /usr/share/xsessions; PRODUCT: its shell
key=xp
case ${1:-} in
    --reactos) name=reactos-shell product=ReactOS ;;
    --win7) name=windows7-shell product='Windows 7' ;;
    --vista) name=windowsvista-shell product='Windows Vista' ;;
    --win8) name=windows8-shell product='Windows 8' ;;
    --win81) name=windows81-shell product='Windows 8.1' ;;
    --win10) name=windows10-shell product='Windows 10' ;;
    --win1507) name=windows1507-shell product='Windows 10 1507' ;;
    --win2k) name=win2k-shell product='Windows 2000' ;;
    --nt4) name=windowsnt4-shell product='Windows NT 4.0' ;;
    --winme) name=windowsme-shell product='Windows Me' ;;
    --win98) name=windows98-shell product='Windows 98' ;;
    --win95) name=windows95-shell product='Windows 95' ;;
    --nt351) name=windowsnt351-shell product='Windows NT 3.51' ;;
    --wfw311) name=windows311-shell product='Windows for Workgroups 3.11' ;;
    --win211) name=windows211-shell product='Windows 2.11' ;;
    --win101) name=windows101-shell product='Windows 1.01' ;;
    ''|--wayland) name=xp-shell product=XP ;;
    *) printf 'Unknown option %s\n' "$1" >&2; exit 2 ;;
esac
if [[ $name != xp-shell ]]; then
    key=${1#--}
    shift
fi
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
    local name=$1 config=${2:-}
    if [[ -n $config ]]; then
        printf '#!/bin/bash\nexec %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/%s" "$@"\n' \
            "$root/.local/bridge/supervisor" "$config" > "$wrapper"
    else
        printf '#!/bin/bash\nexec %q "$@"\n' "$root/.local/bridge/supervisor" > "$wrapper"
    fi
    as_root install -Dm755 "$wrapper" "/usr/local/bin/$name-session"
}
# win4wine-wine: "wine" as the session runs it, for terminals outside the
# session. Per user, as it runs this user's checkout and session.json.
printf '#!/bin/bash\nexec %q "$@"\n' "$root/.local/bridge/win4wine-wine" > "$wrapper"
install -Dm755 "$wrapper" "$HOME/.local/bin/win4wine-wine"
printf 'Installed ~/.local/bin/win4wine-wine\n'
# Only the session of the shell being set up: another one has no session.json
# yet, and the login screen would list a session that ends at once.
config=
[[ $key == xp ]] || config=$key-session.json
x11_session "$name" "$config"
as_root install -Dm644 "$root/session/$name.desktop" "/usr/share/xsessions/$name.desktop"
printf 'Installed the %s shell Xsession. Configuration: ~/.config/win4wine/%s\n' "$product" "${config:-session.json}"
if [[ -n $labwc && ! -f $root/session/$name-wayland.desktop ]]; then
    printf 'The %s shell has no Wayland session\n' "$product" >&2
elif [[ -n $labwc ]]; then
    if [[ -n $config ]]; then
        printf '#!/bin/bash\nexec %q %q --config "${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/%s" "$@"\n' \
            "$root/wayland/session.sh" "$labwc" "$config" > "$wrapper"
    else
        printf '#!/bin/bash\nexec %q %q\n' "$root/wayland/session.sh" "$labwc" > "$wrapper"
    fi
    as_root install -Dm755 "$wrapper" "/usr/local/bin/$name-wayland-session"
    as_root install -Dm644 "$root/session/$name-wayland.desktop" "/usr/share/wayland-sessions/$name-wayland.desktop"
    printf 'Installed the %s shell Wayland session (%s)\n' "$product" "$labwc"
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
