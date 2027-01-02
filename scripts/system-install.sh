#!/bin/bash
# system-install.sh SHELL=LOCALE...: copy these shells, which scripts/setup.sh built
# in .local/, to /opt/win4wine, owned by root, for all users of the computer.
#
# Each install is a folder of its own, /opt/win4wine-DATE, and /opt/win4wine is
# a link to the newest: a session that runs keeps the files it started with. The
# older ones go when nothing runs from them. The folders in it are those of a
# checkout, so that the programs find each other in the same way.
#
# At a user's login, session/supervisor.c makes their configuration of the
# shell (session.json, win7-session.json, ...) from the one in .local, and their
# prefix, which the shells share, from .local/shells/SHELL
# (w4w/internal/shared/system.go), with links to the files here. As Wine writes
# through links, no user may write here.
#
# For tests: WIN4WINE_SYSTEM_BASE stands for /opt/win4wine, without root.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
local=$root/.local
[[ $# -gt 0 ]] || { printf 'usage: scripts/system-install.sh SHELL=LOCALE...\n' >&2; exit 2; }
base=${WIN4WINE_SYSTEM_BASE:-/opt/win4wine}
documents=/srv/shared-documents
as_root() { if [[ -n ${WIN4WINE_SYSTEM_BASE:-} || $EUID -eq 0 ]]; then "$@"; else sudo "$@"; fi; }
[[ -x $local/wine-install/bin/wine && -x $local/bridge/supervisor ]] ||
    { printf 'Run scripts/setup.sh first\n' >&2; exit 1; }
[[ ! -e $base || -L $base ]] || { printf '%s is no install of win4wine; move it away\n' "$base" >&2; exit 1; }

parts=(bin bridge wine-install)
[[ ! -d $local/wine-box64 ]] || parts+=(wine-box64)
for shell in "$@"; do
    name=${shell%%=*}
    [[ -f $local/shells/$name/$name-shell.json ]] ||
        { printf 'Run scripts/setup.sh --shell %s first\n' "$name" >&2; exit 1; }
    parts+=("shells/$name")
    assets=assets-$name
    [[ $name != xp ]] || assets=assets
    [[ ! -d $local/$assets ]] || parts+=("$assets")
done
need=$(cd "$local" && du -scm "${parts[@]}" | tail -1 | cut -f1)
free=$(df -Pm "$(dirname "$base")" | awk 'NR == 2 { print $4 }')
((free > need + 200)) || { printf 'Not enough disk space: %s MB are needed, %s MB are free\n' "$need" "$free" >&2; exit 1; }

new=$base-$(date +%Y%m%d%H%M%S)
trap '[[ ! -d $new ]] || as_root rm -rf -- "$new"' EXIT
printf 'Copying %s MB to %s (%s)\n' "$need" "$new" "$*"
as_root mkdir -p "$new/.local/shells"
for part in "${parts[@]}"; do
    as_root cp -a --reflink=auto "$local/$part" "$new/.local/$part"
done
# The last three are for the settings tool (w4w/internal/setuptool).
version=$(git -C "$root" describe --tags --match 'v[0-9]*' 2>/dev/null || git -C "$root" rev-parse --short HEAD 2>/dev/null || true)
for shell in "$@"; do
    name=${shell%%=*} config=session.json
    [[ $name == xp ]] || config=$name-session.json
    template=$new/.local/shells/$name
    # What only the checkout's own logins need
    as_root rm -rf -- "$template/.staged.json" "$template/.additions-pending" "$template/.win4wine"
    as_root sed -i -e "s|\"$local/|\"$base/.local/|g" -e '/^ *"home":/d' "$template/$name-shell.json"
    printf '{"user": "%s", "home": "%s", "dir": "%s"}\n' "$(id -un)" "$HOME" "$base/.local/shells/$name" |
        as_root tee "$template/.win4wine-system.json" >/dev/null
    printf '{\n  "shell": "%s",\n  "wine": "%s",\n  "locale": "%s",\n  "template": "%s",\n  "checkout": "%s",\n  "user": "%s",\n  "version": "%s"\n}\n' \
        "$name" "$base/.local/wine-install/bin/wine" "${shell#*=}" "$base/.local/shells/$name" "$root" "$(id -un)" "$version" |
        as_root tee "$new/.local/$config" >/dev/null
done
[[ -n ${WIN4WINE_SYSTEM_BASE:-} ]] || as_root chown -R root:root "$new"
as_root chmod -R u+rwX,go+rX,go-w "$new"

as_root ln -s "$(basename "$new")" "$base.new"
as_root mv -T "$base.new" "$base"
trap - EXIT
printf 'Installed %s\n' "$base"

for old in "$base"-[0-9]*; do
    [[ $old != "$new" && -d $old ]] || continue
    if as_root grep -qsF "$old/" /proc/[0-9]*/maps; then
        printf 'A session runs from %s: the next run of setup.sh removes it\n' "$old"
    else
        as_root rm -rf -- "$old"
    fi
done

[[ -z ${WIN4WINE_SYSTEM_BASE:-} ]] || exit 0
# Shared Documents: everyone adds files, and only their owner deletes them.
if [[ ! -d $documents ]]; then
    as_root mkdir -p "$(dirname "$documents")"
    if [[ -d $base/.local/shells/xp/drive_c/users/Public/Documents ]]; then
        # With the desktop.ini that gives it its name in XP.
        as_root cp -a -T "$base/.local/shells/xp/drive_c/users/Public/Documents" "$documents"
    else
        as_root mkdir "$documents"
    fi
    as_root chown -R root:root "$documents"
    as_root chmod 1777 "$documents"
fi
printf '#!/bin/bash\nexec %q "$@"\n' "$base/.local/bridge/win4wine-wine" |
    as_root install -Dm755 /dev/stdin /usr/local/bin/win4wine-wine
