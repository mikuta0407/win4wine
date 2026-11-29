#!/bin/bash
# Optional system service for the Win2k shutdown sound on logind/ALSA.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
if [[ $EUID != 0 ]]; then
    exec sudo "$here/install-shutdown-audio.sh"
fi
for tool in pactl getfacl setfacl loginctl; do
    command -v "$tool" >/dev/null || { printf 'Missing %s\n' "$tool" >&2; exit 1; }
done
/usr/bin/python3 -I -c 'from gi.repository import Gio, GLib'
install -Dm644 "$here/shutdown-audio-access.py" /usr/local/lib/win4wine/shutdown-audio-access.py
install -Dm644 "$here/win4wine-shutdown-audio.service" /etc/systemd/system/win4wine-shutdown-audio.service
systemctl daemon-reload
systemctl enable win4wine-shutdown-audio.service
systemctl restart win4wine-shutdown-audio.service
