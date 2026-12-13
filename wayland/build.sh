#!/bin/bash
# Build the Wayland session's compositor: labwc with win4wine's patches, and
# wlroots with its own patch built into it (a static subproject), so that the
# system's wlroots and labwc stay as they are.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
source "$root/wayland/upstream.env"
src=${LABWC_SOURCE:-$root/.local/labwc-upstream}
build=${LABWC_BUILD:-$root/.local/labwc-build}
install=${LABWC_INSTALL:-$root/.local/labwc-install}
fetch() {  # fetch DIR URL TAG COMMIT
    if [[ ! -d $1/.git ]]; then
        echo ">>> Fetching $(basename "$2" .git)"
        git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "$1"
    fi
    [[ $(git -C "$1" rev-parse HEAD) == "$4" ]] || { echo "Unexpected upstream commit in $1" >&2; exit 1; }
}
fetch "$src" "$LABWC_URL" "$LABWC_TAG" "$LABWC_COMMIT"
fetch "$src/subprojects/wlroots" "$WLROOTS_URL" "$WLROOTS_TAG" "$WLROOTS_COMMIT"
fetch "$src/subprojects/libsfdo" "$LIBSFDO_URL" "$LIBSFDO_TAG" "$LIBSFDO_COMMIT"
echo '>>> Patching'
w4w=$("$root/w4w/build.sh" --path)
# Like wine/build.sh: this checkout's own sources go back to upstream when
# they were patched with another series; LABWC_SOURCE keeps its edits.
patch() {  # patch SOURCE PATCHES
    local patches
    patches=$("$w4w" patch-state --digest "$2")
    if [[ -z ${LABWC_SOURCE:-} && $(cat "$1/.git/win4wine-patches" 2>/dev/null) != "$patches" ]]; then
        git -C "$1" reset -q --hard
        git -C "$1" clean -q -f -d  # not the subprojects' own repositories
    fi
    "$w4w" patch-state "$1" "$2" --apply
    [[ -n ${LABWC_SOURCE:-} ]] || echo "$patches" > "$1/.git/win4wine-patches"
}
patch "$src" "$root/wayland/patches/labwc"
patch "$src/subprojects/wlroots" "$root/wayland/patches/wlroots"
# wlroots's own -Werror would fail this pinned release on every newer
# compiler or libc warning (glibc 2.43's const-preserving strchr, ...).
options=(-Dxwayland=enabled -Dman-pages=disabled -Dwlroots:werror=false
    -Dwlroots:xwayland=enabled -Dwlroots:backends=drm,libinput,x11 -Dwlroots:renderers=gles2)
# Older systems: Meson before 1.4 does not know wlroots's C23 (Ubuntu 24.04's
# 1.3 fails on it), and wlroots needs wayland-server 1.23, libdrm 2.4.122 and
# wayland-protocols 1.35; older ones are built in from their releases
# (static, so the system's library stays the one other programs use).
meson_at_least() { [[ $(printf '%s\n' "$1" "$(meson --version)" | sort -V | head -1) == "$1" ]]; }
meson_at_least 1.4 || options+=(-Dwlroots:c_std=c11)
# Built in: labwc and wlroots must both take these from the subproject, not
# the system's library beside it.
fallback=wlroots-0.18,libsfdo-basedir,libsfdo-desktop,libsfdo-icon
wrap() {  # wrap NAME URL TAG PROVIDES
    printf '[wrap-git]\nurl = %s\nrevision = %s\ndepth = 1\n\n[provide]\ndependency_names = %s\n' "$2" "$3" "$4" \
        > "$src/subprojects/$1.wrap"
}
if ! pkg-config --atleast-version=1.23 wayland-server; then
    wrap wayland "$WAYLAND_URL" "$WAYLAND_TAG" \
        'wayland-server, wayland-client, wayland-cursor, wayland-egl, wayland-scanner'
    fallback+=,wayland-server,wayland-client,wayland-cursor,wayland-egl,wayland-scanner
    options+=(-Dwayland:default_library=static -Dwayland:documentation=false -Dwayland:tests=false)
fi
if ! pkg-config --atleast-version=2.4.122 libdrm; then
    wrap libdrm "$LIBDRM_URL" "$LIBDRM_TAG" libdrm
    fallback+=,libdrm
    options+=(-Dlibdrm:default_library=static -Dlibdrm:intel=disabled -Dlibdrm:radeon=disabled
        -Dlibdrm:amdgpu=disabled -Dlibdrm:nouveau=disabled -Dlibdrm:vmwgfx=disabled -Dlibdrm:tests=false
        -Dlibdrm:man-pages=disabled -Dlibdrm:valgrind=disabled -Dlibdrm:cairo-tests=disabled)
fi
# libseat 0.7 (Debian 12) opens the logind session but never sees it become
# active, and the compositor gives up.
if ! pkg-config --atleast-version=0.8 libseat; then
    wrap seatd "$SEATD_URL" "$SEATD_TAG" libseat
    fallback+=,libseat
    options+=(-Dseatd:default_library=static -Dseatd:libseat-logind=systemd -Dseatd:libseat-builtin=disabled
        -Dseatd:server=disabled -Dseatd:examples=disabled -Dseatd:man-pages=disabled -Dseatd:werror=false)
fi
if ! pkg-config --atleast-version=1.35 wayland-protocols; then
    wrap wayland-protocols "$WAYLAND_PROTOCOLS_URL" "$WAYLAND_PROTOCOLS_TAG" wayland-protocols
    fallback+=,wayland-protocols
    options+=(-Dwayland-protocols:tests=false)
fi
if [[ ! -f $build/build.ninja ]]; then
    echo '>>> Configuring'
    meson setup "$build" "$src" --prefix="$install" --buildtype=release \
        --force-fallback-for="$fallback" "${options[@]}"
else
    meson configure "$build" "${options[@]}" >/dev/null  # a build configured before an option changed
fi
echo '>>> Compiling'
ninja -C "$build" -j"${JOBS:-6}"
echo '>>> Installing'
ninja -C "$build" install
# The patches this install was built with, for scripts/setup.sh
"$w4w" patch-state --digest "$root/wayland/patches/labwc" "$root/wayland/patches/wlroots" \
    > "$install/win4wine-patches"
"$install/bin/labwc" --version
