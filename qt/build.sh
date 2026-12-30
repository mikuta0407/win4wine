#!/bin/bash
# Build the Qt style (docs/qt.md) into .local/bridge/qt5 and qt6, for each Qt
# whose headers are installed. Needs cmake; a Qt without headers is skipped.
#   qt/build.sh [--gallery]   (--gallery: tests/qt-style-gallery.cpp too)
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
gallery=OFF
[[ ${1:-} != --gallery ]] || gallery=ON
command -v cmake >/dev/null || { printf 'The Qt style needs cmake; Qt applications keep their own look\n' >&2; exit 0; }
for qt in 5 6; do
    build=$root/.local/qt-build/qt$qt
    mkdir -p "$build"
    if ! cmake -S "$root/qt" -B "$build" -DQT_MAJOR=$qt -DGALLERY=$gallery > "$build/build.log" 2>&1; then
        printf 'Qt %s: no headers to build the style with; skipped (%s)\n' $qt "$build/build.log" >&2
        continue
    fi
    cmake --build "$build" --parallel >> "$build/build.log" 2>&1 ||
        { tail -40 "$build/build.log" >&2; printf 'The Qt %s style did not build\n' $qt >&2; exit 1; }
    # A new inode: running applications keep the one they have loaded.
    styles=$root/.local/bridge/qt$qt/styles
    mkdir -p "$styles"
    cp -- "$build/libwin4wine-style.so" "$styles/.new"
    mv -f -- "$styles/.new" "$styles/libwin4wine-style.so"
    printf 'Qt %s style: %s\n' $qt "$styles/libwin4wine-style.so"
    # The shell's file dialogs (platform.cpp), where Qt's private headers are
    themes=$root/.local/bridge/qt$qt/platformthemes
    if [[ -f $build/libwin4wine-platform.so ]]; then
        mkdir -p "$themes"
        cp -- "$build/libwin4wine-platform.so" "$themes/.new"
        mv -f -- "$themes/.new" "$themes/libwin4wine-platform.so"
        printf 'Qt %s file dialogs: %s\n' $qt "$themes/libwin4wine-platform.so"
    else
        rm -f -- "$themes/libwin4wine-platform.so"
        printf 'Qt %s: no private headers (qt6-base-private-dev, qtbase5-private-dev): its own file dialogs stay\n' $qt >&2
    fi
done
