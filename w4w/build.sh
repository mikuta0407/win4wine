#!/bin/sh
# Builds .local/bin/w4w in the checkout from w4w/ (Go standard library only).
#
#   w4w/build.sh          build, and say so
#   w4w/build.sh --path   build quietly and print the binary's path, for the
#                         scripts that run it (w4w="$(w4w/build.sh --path)");
#                         without Go, or with a Go too old to build it, an
#                         earlier build (or the release's) is used as it is
#   w4w/build.sh --go     print the Go that would build it, or fail without one
#                         (scripts/setup.sh: whether Go is still to be installed)
#
# The Go is the one in PATH when it is as new as go.mod asks, or else the
# newest of the distribution's versioned ones (/usr/lib/go-1.N/bin/go: Ubuntu
# 24.04's golang-go is 1.22, its golang-1.24-go is not in PATH).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
binary="$root/.local/bin/w4w"
need=$(sed -n 's/^go 1\.\([0-9][0-9]*\).*/\1/p' "$here/go.mod")
# go_minor GO: the N of its version 1.N, or nothing
go_minor() {
    GOTOOLCHAIN=local "$1" env GOVERSION 2>/dev/null | sed -n 's/^go1\.\([0-9][0-9]*\).*/\1/p'
}
go=
found=
if command -v go >/dev/null 2>&1; then
    found=$(go_minor go)
    [ "${found:-0}" -lt "$need" ] || go=go
fi
if [ -z "$go" ]; then
    best=$((need - 1))
    for candidate in /usr/lib/go-1.*/bin/go; do
        [ -x "$candidate" ] || continue
        minor=$(go_minor "$candidate")
        [ "${minor:-0}" -le "$best" ] || { best=$minor; go=$candidate; }
    done
fi
if [ "${1:-}" = --go ]; then
    [ -n "$go" ] || exit 1
    echo "$go"
    exit 0
fi
if [ -z "$go" ]; then
    if [ "${1:-}" = --path ] && [ -x "$binary" ]; then
        echo "$binary"
        exit 0
    fi
    if [ -n "$found" ]; then
        echo "w4w/build.sh: Go 1.$found is too old; Go 1.$need or later is needed" >&2
    else
        echo "w4w/build.sh: Go is not installed; install golang-go (Go 1.$need or later)" >&2
    fi
    exit 1
fi
mkdir -p "$root/.local/bin"
temp="$root/.local/bin/.w4w.$$"
trap 'rm -f "$temp"' EXIT
cd "$here"
if ! GOTOOLCHAIN=local CGO_ENABLED=0 "$go" build -trimpath -o "$temp" .; then
    if [ "${1:-}" = --path ] && [ -x "$binary" ]; then
        echo "w4w/build.sh: using the earlier $binary" >&2
        echo "$binary"
        exit 0
    fi
    exit 1
fi
mv -f "$temp" "$binary"
trap - EXIT
if [ "${1:-}" = --path ]; then
    echo "$binary"
else
    echo "Built $binary"
fi
