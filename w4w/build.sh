#!/bin/sh
# Builds .local/bin/w4w in the checkout from w4w/ (Go standard library only).
#
#   w4w/build.sh          build, and say so
#   w4w/build.sh --path   build quietly and print the binary's path, for the
#                         scripts that run it (w4w="$(w4w/build.sh --path)");
#                         without Go, an earlier build is used as it is
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
binary="$root/.local/bin/w4w"
if ! command -v go >/dev/null 2>&1; then
    if [ "${1:-}" = --path ] && [ -x "$binary" ]; then
        echo "$binary"
        exit 0
    fi
    echo "w4w/build.sh: Go is not installed; install golang-go (Go 1.24 or later)" >&2
    exit 1
fi
mkdir -p "$root/.local/bin"
temp="$root/.local/bin/.w4w.$$"
trap 'rm -f "$temp"' EXIT
cd "$here"
GOTOOLCHAIN=local CGO_ENABLED=0 go build -trimpath -o "$temp" .
mv -f "$temp" "$binary"
trap - EXIT
if [ "${1:-}" = --path ]; then
    echo "$binary"
else
    echo "Built $binary"
fi
