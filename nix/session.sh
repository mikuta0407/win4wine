# win4wine-session CONFIG [--wayland]: the session of the shell whose settings
# are ~/.config/win4wine/CONFIG
config=${XDG_CONFIG_HOME:-$HOME/.config}/win4wine/$1
if [[ ! -f $config ]]; then
    text="This shell is not set up for $USER yet.
Log in to another desktop or a console (Ctrl+Alt+F2) and run win4wine-setup (see docs/nixos.md)."
    echo "$text" >&2
    [[ ${2:-} == --wayland ]] || xterm -fa Monospace -fs 12 -title win4wine -e sh -c 'echo "$1"; echo; echo "[Enter]"; read -r _' sh "$text"
    exit 1
fi
sync_tree
if [[ ${2:-} == --wayland ]]; then
    # NixOS sets it for all sessions; on Wayland GTK asks the compositor
    # (session/supervisor.c), and fcitx5 warns about it.
    [[ ${GTK_IM_MODULE:-} != fcitx ]] || unset GTK_IM_MODULE
    exec "$tree/wayland/session.sh" "$tree/.local/labwc-install/bin/labwc" --config "$config"
fi
exec "$tree/.local/bridge/supervisor" --config "$config"
