#!/bin/bash
# Install Win4Wine on Fedora using setup.sh's DNF and LightDM paths.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
source /etc/os-release
if [[ ${ID:-} != fedora ]]; then
    printf 'Run scripts/setup.sh on this distribution.\n' >&2
    exit 2
fi
exec "$root/scripts/setup.sh" "$@"
