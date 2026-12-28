#!/bin/bash
# Package the .local/bridge that bridge-wm/build.sh built, for a GitHub release
# (.github/workflows/wine.yml). scripts/setup.sh of the release's tag downloads it.
#
#   scripts/bridge-package.sh LABEL [OUT]
#
#   LABEL  the name's version part, e.g. the tag (v0.21.0) or a commit
#   OUT    the directory for the file (default: .local/wine-dist)
#
# It writes win4wine-bridge-LABEL-linux-amd64.tar.xz (or -arm64) and adds it to OUT's
# SHA256SUMS. Its source is the checkout's own (LICENSE).
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
label=${1:?usage: scripts/bridge-package.sh LABEL [OUT]}
out=$(realpath -m -- "${2:-$root/.local/wine-dist}")
case $(uname -m) in
    x86_64) arch=amd64 ;;
    aarch64|arm64) arch=arm64 ;;
    *) echo "The bridge is packaged on x86_64 and ARM64, not $(uname -m)" >&2; exit 1 ;;
esac
state=$("$root/bridge-wm/build.sh" --state) ||
    { echo 'The checkout has changes in the sources of .local/bridge' >&2; exit 1; }
[[ $(cat "$root/.local/bridge/win4wine-sources" 2>/dev/null) == "$state" ]] ||
    { echo '.local/bridge is not built from this checkout: run bridge-wm/build.sh' >&2; exit 1; }
name=win4wine-bridge-$label
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$out"
cp -a "$root/.local/bridge" "$stage/$name"
cp "$root/LICENSE" "$stage/$name/LICENSE"
tar -C "$stage" --owner=0 --group=0 -cf - "$name" | xz -T0 -6 > "$out/$name-linux-$arch.tar.xz"
(cd "$out" && sha256sum "$name-linux-$arch.tar.xz") >> "$out/SHA256SUMS"
echo "Packaged $out/$name-linux-$arch.tar.xz"
