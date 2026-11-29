#!/bin/bash
# Publish a selected region to the clipboard owner for this X11 session.
set -euo pipefail
ipc=${WIN4WINE_SNIP_DIR:?}
exec 9>"$ipc/snip.lock"
flock -n 9 || exit 0
image=$(mktemp "$ipc/.snip.XXXXXX")
trap 'rm -f -- "$image"' EXIT
if maim -s -u > "$image" && [[ -s $image ]]; then
    mv -f -- "$image" "$ipc/snip.png"
fi
