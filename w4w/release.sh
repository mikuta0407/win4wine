#!/bin/sh
# Builds w4w for the machines scripts/setup.sh downloads it for, before a
# release is tagged:
#
#   w4w/release.sh   .local/w4w-release/w4w-linux-{amd64,386,arm64} and
#                    w4w/SHA256SUMS (commit it, tag, then attach the three
#                    files to the GitHub release of that tag)
#
# setup.sh takes a release's binary only when its checkout is that tag with
# w4w/ unchanged and the download matches w4w/SHA256SUMS; else it builds w4w.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
out="$root/.local/w4w-release"
if ! git -C "$root" diff --quiet HEAD -- w4w ':!w4w/SHA256SUMS'; then
    echo "w4w/release.sh: w4w/ has uncommitted changes; the binaries must be the tagged source's" >&2
    exit 1
fi
rm -rf "$out"
mkdir -p "$out"
cd "$here"
for arch in amd64 386 arm64; do
    GOTOOLCHAIN=local CGO_ENABLED=0 GOOS=linux GOARCH=$arch go build -trimpath -o "$out/w4w-linux-$arch" .
done
(cd "$out" && sha256sum w4w-linux-amd64 w4w-linux-386 w4w-linux-arm64) > "$here/SHA256SUMS"
cat "$here/SHA256SUMS"
echo "Built $out; commit w4w/SHA256SUMS before tagging"
