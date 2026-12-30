#!/bin/bash
# XP Explorer's additions (w4w extras) in the XP prefix, with the Linux
# applications and the Start menu's left column, on a hidden display.
#
#   scripts/xp-additions.sh PREFIX WINE
#
# It stops every program that runs in PREFIX. scripts/setup.sh runs it when no
# session is using the prefix; otherwise the next login does
# (session/supervisor.c), before the shell starts.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
prefix=${1:?usage: scripts/xp-additions.sh PREFIX WINE}
wine=${2:?usage: scripts/xp-additions.sh PREFIX WINE}
w4w=$root/.local/bin/w4w
server=$(dirname "$wine")/wineserver
WINEPREFIX=$prefix "$server" -k 2>/dev/null || true
xvfb-run -a -s '-screen 0 1280x800x24' bash -c '
    "$1/.local/bin/w4w" extras "$2" --wine "$3" &&
    "$1/.local/bridge/linux-apps" "$2" --wine "$3" &&
    "$1/.local/bin/w4w" pins "$2" --wine "$3"' _ "$root" "$prefix" "$wine"
WINEPREFIX=$prefix "$server" -k 2>/dev/null || true
WINEPREFIX=$prefix "$server" -w 2>/dev/null || true
# The additions update the prefix after a Wine build, so XP's registry
# profile is outdated now. Write it here, as the login would (it takes
# minutes on a slow machine); their Wine has ended.
xvfb-run -a -s '-screen 0 1280x800x24' "$w4w" stage "$prefix" --wine "$wine"
