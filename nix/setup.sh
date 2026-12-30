# win4wine-setup OPTIONS: scripts/setup.sh for NixOS (docs/nixos.md)
if [[ $EUID -eq 0 ]]; then
    echo 'Run this as the user who will log in, not as root' >&2
    exit 2
fi
sync_tree
exec "$tree/scripts/setup.sh" "$@"
