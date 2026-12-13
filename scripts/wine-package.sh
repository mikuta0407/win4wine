#!/bin/bash
# Package a Wine that wine/build.sh built, for a GitHub release (.github/workflows/wine.yml)
# or to copy to another machine (scripts/setup.sh --wine-install).
#
#   [WINE_PACKAGE_SOURCE=no] scripts/wine-package.sh LABEL [OUT]
#
#   LABEL  the name's version part, e.g. the tag (v0.19.0) or a commit
#   OUT    the directory for the files (default: .local/wine-dist)
#   WINE_PACKAGE_SOURCE=no  leave out the source (the release's other build
#                           has the same)
#
# It writes:
#   win4wine-wine-LABEL-linux-ARCH.tar.xz    .local/wine-install as win4wine-wine-LABEL/,
#                                            with Wine's licenses and those of the
#                                            libraries in its libs/ (LICENSES/); ARCH is
#                                            amd64 or 386, the machine it was built on
#   win4wine-wine-LABEL-source.tar.xz        the patched Wine source it was built from,
#                                            with wine/ of this checkout (build.sh,
#                                            upstream.env, patches): the corresponding
#                                            source that the LGPL asks for
#   SHA256SUMS
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
label=${1:?usage: scripts/wine-package.sh LABEL [OUT]}
out=$(realpath -m -- "${2:-$root/.local/wine-dist}")
install=${WINE_INSTALL:-$root/.local/wine-install}
src=${WINE_SOURCE:-$root/.local/wine-upstream}
source "$root/wine/upstream.env"

case $(uname -m) in
    x86_64) arch=amd64 pe=x86_64 ;;
    i?86) arch=386 pe=i386 ;;
    *) echo "Wine is packaged on x86_64 or i386, not $(uname -m)" >&2; exit 1 ;;
esac
[[ -f $install/lib/wine/$pe-windows/win4wine-controls.dll && -x $install/bin/wine ]] ||
    { echo "$install is not a Wine install built by wine/build.sh" >&2; exit 1; }
[[ $(git -C "$src" rev-parse HEAD) == "$WINE_COMMIT" ]] ||
    { echo "$src is not the Wine source of wine/upstream.env" >&2; exit 1; }
[[ $(cat "$src/.git/win4wine-patches" 2>/dev/null) == "$(cat "$install/win4wine-patches")" ]] ||
    { echo "$src is not patched as $install was built: run wine/build.sh again" >&2; exit 1; }

name=win4wine-wine-$label
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$out"

# The binaries, with the licenses
cp -a "$install" "$stage/$name"
licenses=$stage/$name/LICENSES
mkdir -p "$licenses/libs"
cp "$src"/{LICENSE,COPYING.LIB,AUTHORS} "$licenses/"
cp "$root/LICENSE" "$licenses/win4wine-LICENSE"
# Libraries that Wine builds into its PE modules (libs/zlib, libs/png, ...)
for lib in "$src"/libs/*/; do
    lib=${lib%/}
    mapfile -t notices < <(find "$lib" -maxdepth 1 -type f \
        \( -iname 'LICENSE*' -o -iname 'COPYING*' -o -iname 'COPYRIGHT*' -o -iname 'NOTICE*' \) | sort)
    # zlib and a few others state theirs in the README
    ((${#notices[@]})) || mapfile -t notices < <(find "$lib" -maxdepth 1 -type f -iname 'README*' | sort)
    ((${#notices[@]})) || continue
    mkdir -p "$licenses/libs/${lib##*/}"
    cp "${notices[@]}" "$licenses/libs/${lib##*/}/"
done
cat > "$stage/$name/README.win4wine" <<EOF
This is Wine $WINE_TAG ($WINE_COMMIT) with the patches of win4wine
(https://github.com/mikuta0407/win4wine, wine/patches), built by its
wine/build.sh with WIN4WINE_RELEASE=1 on Debian 13 (trixie), $arch.

It is an unofficial build, not made or supported by the Wine project
(WineHQ). It contains no Microsoft files.

Use it with: scripts/setup.sh --wine-install /path/to/$name ...
The checkout should have the same wine/patches as this build
(win4wine-patches here is their digest; setup.sh warns when it differs).

Wine is free software under the GNU Lesser General Public License,
version 2.1 or later (LICENSES/COPYING.LIB, LICENSES/LICENSE). The libraries
that Wine includes keep their own licenses (LICENSES/libs). The source
this was built from is $name-source.tar.xz beside this
file in the same release, and the upstream Wine source is at
https://gitlab.winehq.org/wine/wine (tag $WINE_TAG).
EOF
tar -C "$stage" -cf - "$name" | xz -T0 -6 > "$out/$name-linux-$arch.tar.xz"
files=("$name-linux-$arch.tar.xz")

# The corresponding source: the patched tree as it was compiled, and the
# patches and scripts that made it
if [[ ${WINE_PACKAGE_SOURCE:-} != no ]]; then
    mkdir -p "$stage/$name-source"
    tar -C "$src" --exclude=.git -cf - . | tar -C "$stage/$name-source" -xf -
    mkdir -p "$stage/$name-source/win4wine"
    cp -a "$root/wine/build.sh" "$root/wine/upstream.env" "$root/wine/patches" "$stage/$name-source/win4wine/"
    cp "$root/LICENSE" "$stage/$name-source/win4wine/LICENSE"
    cat > "$stage/$name-source/README.win4wine" <<EOF
The source of $name-linux-*.tar.xz: Wine $WINE_TAG
($WINE_COMMIT) with win4wine's patches applied. win4wine/ has the
patches and the script that applied them and built it (build.sh, run with
WIN4WINE_RELEASE=1 from a win4wine checkout).
EOF
    tar -C "$stage" -cf - "$name-source" | xz -T0 -6 > "$out/$name-source.tar.xz"
    files+=("$name-source.tar.xz")
fi

(cd "$out" && sha256sum "${files[@]}") > "$out/SHA256SUMS"
cat "$out/SHA256SUMS"
echo "Packaged in $out"
