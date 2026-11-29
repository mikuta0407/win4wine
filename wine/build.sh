#!/bin/bash
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
source "$root/wine/upstream.env"
profile_args=()
suffix=
case ${WINE_PROFILE:-default} in
    default) ;;
    win2k) profile_args=(--profile win2k); suffix=-win2k ;;
    *) printf 'Unknown Wine profile: %s\n' "$WINE_PROFILE" >&2; exit 2 ;;
esac
src=${WINE_SOURCE:-$root/.local/wine-upstream$suffix}
build=${WINE_BUILD:-$root/.local/wine-build$suffix}
install=${WINE_INSTALL:-$root/.local/wine-install$suffix}
if [[ ! -d $src/.git ]]; then
    echo '>>> Fetching Wine'
    git clone --progress --depth 1 --branch "$WINE_TAG" "$WINE_URL" "$src"
fi
[[ $(git -C "$src" rev-parse HEAD) == "$WINE_COMMIT" ]] || { echo 'Unexpected upstream commit' >&2; exit 1; }
echo '>>> Patching'
patches=$(python3 "$root/wine/patch-state.py" --digest "$root/wine/patches" "${profile_args[@]}")
# This checkout's own source has the series it was last patched with; when
# that differs (an update or another branch), it goes back to upstream first.
# A source given with WINE_SOURCE keeps its edits.
if [[ -z ${WINE_SOURCE:-} && $(cat "$src/.git/win4wine-patches" 2>/dev/null) != "$patches" ]]; then
    git -C "$src" reset -q --hard
    git -C "$src" clean -q -f -d
fi
python3 "$root/wine/patch-state.py" "$src" "$root/wine/patches" --apply "${profile_args[@]}"
[[ -n ${WINE_SOURCE:-} ]] || echo "$patches" > "$src/.git/win4wine-patches"
mkdir -p "$build" "$install"
cd "$build"
# The Win2k profile supports applications using the final Direct3D 9 helper.
extra=()
last_disabled=43
if [[ ${WINE_PROFILE:-default} == win2k ]]; then last_disabled=42; fi
for (( version=24; version<=last_disabled; version++ )); do extra+=("--disable-d3dx9_$version"); done
for version in {33..43}; do extra+=("--disable-d3dx10_$version"); done
for version in {33..42} 46 47; do extra+=("--disable-d3dcompiler_$version"); done
# New WoW64: 64-bit Unix libraries only, with i386 and x86_64 PE modules, so
# the host needs no i386 libraries and runs 32-bit and 64-bit applications.
echo '>>> Configuring'
"$src/configure" --prefix="$install" --enable-archs=i386,x86_64 --without-wayland --disable-tests "${extra[@]}"
if [[ -n ${WIN4WINE_PROGRESS:-} ]]; then
    # For scripts/progress.py: the compiler runs that make has left to do
    echo '>>> Counting the files to compile'
    echo ">>> Compiling $(make -n 2>/dev/null | grep -c -- ' -c -o ') files"
else
    echo '>>> Compiling'
fi
make -j"${JOBS:-6}"
echo '>>> Installing'
make install
# Isolate Wine's themed controls from the XP common-control module. Since
# Wine 11 they are in comctl32_v6; comctl32 is the version 5 module.
# Both architectures: 64-bit applications in the session load it too.
for arch in i386 x86_64; do
    controls_tmp=$(mktemp "$install/lib/wine/$arch-windows/win4wine-controls.dll.XXXXXX")
    cp -p -- "$install/lib/wine/$arch-windows/comctl32_v6.dll" "$controls_tmp"
    mv -f -- "$controls_tmp" "$install/lib/wine/$arch-windows/win4wine-controls.dll"
done
# The patches this install was built with, for scripts/setup.sh
echo "$patches" > "$install/win4wine-patches"
"$install/bin/wine" --version
