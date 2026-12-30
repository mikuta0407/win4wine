#!/bin/bash
# Fetch, patch, build and install Wine.
#
#   [WINE_SOURCE=DIR] [WINE_BUILD=DIR] [WINE_INSTALL=DIR] [JOBS=N] [WIN4WINE_RELEASE=1] wine/build.sh
#
# The default is a development build, with debug symbols (about 1.4 GB
# installed). WIN4WINE_RELEASE=1, which scripts/setup.sh sets, builds a release:
# the same optimisation without debug symbols, installed stripped (about
# 420 MB), in its own build directory, .local/wine-build-release, because make
# does not compile again when only the flags change. The file win4wine-build in
# the install says which one it is.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
source "$root/wine/upstream.env"
src=${WINE_SOURCE:-$root/.local/wine-upstream}
kind=debug flags=() install_flags=()
if [[ ${WIN4WINE_RELEASE:-} == 1 ]]; then
    kind=release
    flags=(CFLAGS=-O2 CROSSCFLAGS=-O2)  # configure's own default is "-g -O2"
    # Wine's own way to strip: its PE modules keep the "Wine builtin DLL" signature.
    install_flags=(INSTALL_PROGRAM_FLAGS=-s)
fi
build=${WINE_BUILD:-$root/.local/wine-build$([[ $kind == debug ]] || echo -release)}
install=${WINE_INSTALL:-$root/.local/wine-install}
if [[ ! -d $src/.git ]]; then
    echo '>>> Fetching Wine'
    git clone --progress --depth 1 --branch "$WINE_TAG" "$WINE_URL" "$src"
fi
[[ $(git -C "$src" rev-parse HEAD) == "$WINE_COMMIT" ]] || { echo 'Unexpected upstream commit' >&2; exit 1; }
echo '>>> Patching'
w4w=$("$root/w4w/build.sh" --path)
patches=$("$w4w" patch-state --digest "$root/wine/patches")
# This checkout's own source has the series it was last patched with; when
# that differs (an update or another branch), it goes back to upstream first.
# A source given with WINE_SOURCE keeps its edits.
if [[ -z ${WINE_SOURCE:-} && $(cat "$src/.git/win4wine-patches" 2>/dev/null) != "$patches" ]]; then
    git -C "$src" reset -q --hard
    git -C "$src" clean -q -f -d
fi
"$w4w" patch-state "$src" "$root/wine/patches" --apply
[[ -n ${WINE_SOURCE:-} ]] || echo "$patches" > "$src/.git/win4wine-patches"
mkdir -p "$build" "$install"
cd "$build"
# DirectX helper version copies are outside the XP desktop milestones.
extra=()
for version in {24..43}; do extra+=("--disable-d3dx9_$version"); done
for version in {33..43}; do extra+=("--disable-d3dx10_$version"); done
# (Not 47: Direct2D needs it, and Windows 8's own apps need that.)
for version in {33..42} 46; do extra+=("--disable-d3dcompiler_$version"); done
# On x86_64, new WoW64: 64-bit Unix libraries only, with i386 and x86_64 PE
# modules, so the host needs no i386 libraries and runs 32-bit and 64-bit
# applications. On i386 (untested), a 32-bit Wine. ARM64 machines run the
# x86_64 build under Box64 (scripts/box64-wine.sh).
case $(uname -m) in
    x86_64) archs=(i386 x86_64) ;;
    i?86) archs=(i386) ;;
    *) echo "Wine is built on x86_64 or i386, not $(uname -m) (ARM64: see INSTALL.md)" >&2; exit 1 ;;
esac
echo '>>> Configuring'
"$src/configure" --prefix="$install" --enable-archs="$(IFS=,; echo "${archs[*]}")" --without-wayland --disable-tests "${extra[@]}" \
    "${flags[@]}"
# Without it Wine still builds, and XP has no printers.
grep -q '^#define SONAME_LIBCUPS' include/config.h ||
    { echo 'Wine would have no printers: install libcups2-dev' >&2; exit 1; }
# Without it Wine plays through ALSA alone, past PipeWire, and the volume
# settings do not reach the system.
grep -q '^PULSE_LIBS = .*-lpulse' Makefile ||
    { echo 'Wine would have no PulseAudio/PipeWire sound: install libpulse-dev (Arch: libpulse)' >&2; exit 1; }
# Without it Windows Media files are not decoded, and Windows 7's games,
# which load their sounds through it, close at start.
grep -q '^GSTREAMER_LIBS = .*-lgstreamer' Makefile ||
    { echo 'Wine would not decode Windows Media: install libgstreamer1.0-dev and libgstreamer-plugins-base1.0-dev (Arch: gstreamer, gst-plugins-base)' >&2; exit 1; }
# Without it Direct3D and OpenGL drawn into a child window (Windows 7's card
# games) never reach the screen.
grep -q '^#define SONAME_LIBXCOMPOSITE' include/config.h ||
    { echo 'Wine would not show 3D drawn into child windows: install libxcomposite-dev (Arch: libxcomposite)' >&2; exit 1; }
if [[ -n ${WIN4WINE_PROGRESS:-} ]]; then
    # For w4w progress: the compiler runs that make has left to do
    echo '>>> Counting the files to compile'
    echo ">>> Compiling $(make -n 2>/dev/null | grep -c -- ' -c -o ') files"
else
    echo '>>> Compiling'
fi
make -j"${JOBS:-6}"
echo '>>> Installing'
if "$w4w" wine-install --in-use "$install"; then
    # A session runs from it: the new one goes beside it, and the next login
    # or scripts/setup.sh puts it in its place (w4w wine-install --take).
    rm -rf "$install.next" "$install.next.tmp"
    make install DESTDIR="$install.next.tmp" "${install_flags[@]}"
    mv "$install.next.tmp$install" "$install.next.new"
    rm -rf "$install.next.tmp"
    waiting=$install.next
    install=$install.next.new
else
    make install "${install_flags[@]}"
    waiting=
fi
# Isolate Wine's themed controls from the XP common-control module. Since
# Wine 11 they are in comctl32_v6; comctl32 is the version 5 module.
# Every architecture: 64-bit applications in the session load it too.
for arch in "${archs[@]}"; do
    controls_tmp=$(mktemp "$install/lib/wine/$arch-windows/win4wine-controls.dll.XXXXXX")
    cp -p -- "$install/lib/wine/$arch-windows/comctl32_v6.dll" "$controls_tmp"
    mv -f -- "$controls_tmp" "$install/lib/wine/$arch-windows/win4wine-controls.dll"
done
# Every PE module needs the file alignment of a page (4096): Wine cannot map
# another, and each program would read its own copy into memory. Stripping has
# changed it before (patch 0447).
echo '>>> Checking the alignment of the modules'
unaligned=0
for module in "$install"/lib/wine/*-windows/*; do
    read -ra words < <(od -An -v -tu4 -w1024 -N1024 "$module")
    (((words[0] & 0xffff) == 0x5a4d)) || continue  # MZ; not an import library
    alignment=${words[(words[15] + 60) / 4]}
    ((alignment >= 4096)) || { unaligned=$((unaligned + 1)); echo "$module: $alignment" >&2; }
done
((unaligned == 0)) || { echo "$unaligned modules would not be shared between programs" >&2; exit 1; }
# The patches this install was built with, for scripts/setup.sh
echo "$patches" > "$install/win4wine-patches"
echo "$kind" > "$install/win4wine-build"  # no such file: made before releases, "debug"
if [[ -n $waiting ]]; then
    mv "$install" "$waiting"
    install=$waiting
    echo "Programs run from the present Wine; the new one is $waiting"
fi
"$install/bin/wine" --version
