#!/bin/bash
# session.sh LABWC [SUPERVISOR OPTIONS] : the Wayland session. win4wine's
# labwc runs the session supervisor and ends with it. install.sh writes
# /usr/local/bin/xp-shell-wayland-session, which runs this with the
# compositor's path.
set -euo pipefail
labwc=${1:?Usage: session.sh LABWC [SUPERVISOR OPTIONS]}
shift
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
ipc=$(mktemp -d "${XDG_RUNTIME_DIR:-/tmp}/win4wine-$(id -u)-XXXXXX")
export WIN4WINE_IPC=$ipc XDG_CURRENT_DESKTOP=XP-Shell XDG_SESSION_DESKTOP=xp-shell
command=$(printf ' %q' "$root/.local/bridge/supervisor" "$@")
# Opt-in window snapping (session.json "window_snap"): labwc moves Wine's
# windows and snaps them itself when they are dragged to an edge.
config=${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/session.json
previous=
for argument in "$@"; do
    [[ $previous == --config ]] && config=$argument
    [[ $argument == --config=* ]] && config=${argument#--config=}
    previous=$argument
done
# A copy of rc.xml, which the mouse and keyboard settings change (session/settings.c).
rc=$ipc/rc.xml
cp "$root/wayland/labwc/rc.xml" "$rc"
supervisor=$root/.local/bridge/supervisor
sed -i "s|@BRIDGE@|${root//|/\\|}/.local/bridge|g" "$rc"
if "$supervisor" --config "$config" --value window_snap >/dev/null 2>&1; then
    sed -i -e 's|<range>0</range>|<range>1</range>|' -e 's|<topMaximize>no</topMaximize>|<topMaximize>yes</topMaximize>|' "$rc"
fi
export WIN4WINE_LABWC_RC=$rc
# labwc's configuration directory, with the keyboard layout of XP's input
# languages in its environment file; the supervisor rewrites it when they
# change and labwc rereads it on SIGHUP (session/keyboard.c).
labwc_config=$ipc/labwc
mkdir -p "$labwc_config"
for file in "$root"/wayland/labwc/*; do
    ln -s "$file" "$labwc_config/$(basename "$file")"
done
prefix=$("$supervisor" --config "$config" --value prefix 2>/dev/null || true)
shell=$("$supervisor" --config "$config" --value shell 2>/dev/null || true)
if [[ -n $prefix && ${shell:-xp} == xp && -f $prefix/xp-shell.json ]]; then
    "$root/.local/bridge/keyboard" env "$prefix" > "$labwc_config/environment" || true
fi
export WIN4WINE_LABWC_ENV=$labwc_config/environment
# GTK applications with a header bar have no XP frame, so they need all three
# window buttons, as on X11: on Wayland GTK takes them from GSettings, whose
# default is GNOME's (only close). Another default for this session alone; a
# layout that the user has chosen still wins.
schemas=${WIN4WINE_SCHEMAS:-/usr/share/glib-2.0/schemas}  # (NixOS has them elsewhere: nix/)
if command -v glib-compile-schemas >/dev/null && mkdir "$ipc/schemas" &&
    cp "$schemas"/org.gnome.desktop.{enums.xml,wm.preferences.gschema.xml} "$ipc/schemas/" 2>/dev/null &&
    printf "[org.gnome.desktop.wm.preferences]\nbutton-layout='appmenu:minimize,maximize,close'\n" \
        > "$ipc/schemas/win4wine.gschema.override" &&
    glib-compile-schemas "$ipc/schemas" 2>/dev/null; then
    export GSETTINGS_SCHEMA_DIR=$ipc/schemas${GSETTINGS_SCHEMA_DIR:+:$GSETTINGS_SCHEMA_DIR}
fi
status=0
"$labwc" -C "$labwc_config" -c "$rc" -S "$command" || status=$?
rm -rf -- "$ipc"
exit $status
