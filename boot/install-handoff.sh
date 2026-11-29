#!/bin/bash
# Install the runtime hooks without rebuilding the Plymouth initramfs.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
if [[ $EUID != 0 ]]; then
    exec sudo "$here/install-handoff.sh"
fi
install -Dm755 "$here/plymouth-handoff.sh" /usr/local/lib/win4wine/plymouth-handoff
if [[ -x /usr/libexec/Xorg ]] && lightdm_config=$(lightdm --show-config 2>&1); then
    mapfile -t commands < <(sed -n 's/^[[:space:]]*[[:alnum:]]*[[:space:]]*xserver-command=//p' <<<"$lightdm_config")
    stock=yes
    for command in "${commands[@]}"; do
        case "$command" in
            'X -core -noreset'|'X -core -noreset -background none'|'/usr/local/lib/win4wine/xorg-handoff -core -noreset -background none') ;;
            *) stock=no ;;
        esac
    done
    if [[ $stock == yes && ${#commands[@]} -gt 0 ]]; then
        if command -v cc >/dev/null; then
            library=$(mktemp)
            trap 'rm -f -- "$library"' EXIT
            if cc -O2 -fPIC -shared -Wall -Wextra -Werror "$here/xorg-scanout.c" -o "$library" -ldl; then
                install -Dm755 "$library" /usr/local/lib/win4wine/xorg-scanout.so
            fi
        fi
        install -Dm755 "$here/xorg-handoff.sh" /usr/local/lib/win4wine/xorg-handoff
        install -Dm644 "$here/lightdm-xorg-handoff.conf" /etc/lightdm/lightdm.conf.d/93-win4wine-xorg-handoff.conf
    fi
fi
install -Dm644 "$here/lightdm-plymouth.conf" /etc/systemd/system/lightdm.service.d/70-win4wine-plymouth.conf
for action in poweroff reboot; do
    install -Dm644 "$here/power-plymouth.conf" "/etc/systemd/system/plymouth-$action.service.d/70-win4wine-plymouth.conf"
    install -Dm644 "$here/retain-plymouth.conf" "/etc/systemd/system/systemd-$action.service.d/70-win4wine-plymouth.conf"
done
if systemctl cat systemd-vconsole-setup.service >/dev/null 2>&1; then
    install -Dm644 "$here/vconsole-plymouth.conf" /etc/systemd/system/systemd-vconsole-setup.service.d/70-win4wine-plymouth.conf
fi
install -Dm644 "$here/win4wine-plymouth-watch.service" /etc/systemd/system/win4wine-plymouth-watch.service
install -Dm644 "$here/win4wine-plymouth-retain.service" /etc/systemd/system/win4wine-plymouth-retain.service
systemctl daemon-reload
systemctl enable win4wine-plymouth-watch.service
systemctl restart win4wine-plymouth-watch.service
