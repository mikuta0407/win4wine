#!/bin/sh
# Builds .local/bin/w4w in the checkout from w4w/ (Go standard library only).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
if ! command -v go >/dev/null 2>&1; then
    echo "w4w/build.sh: Go is not installed; install golang-go (Go 1.24 or later)" >&2
    exit 1
fi
mkdir -p "$root/.local/bin"
temp="$root/.local/bin/.w4w.$$"
trap 'rm -f "$temp"' EXIT
cd "$here"
GOTOOLCHAIN=local CGO_ENABLED=0 go build -trimpath -o "$temp" .
mv -f "$temp" "$root/.local/bin/w4w"
trap - EXIT
echo "Built $root/.local/bin/w4w"
