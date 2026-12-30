#!/bin/bash
# Build the GTK style (docs/gtk.md) into .local/bridge/gtk2 and gtk3, for each
# GTK whose headers are installed.
#   gtk/build.sh [--gallery]   (--gallery: tests/gtk-style-gallery.c too)
# GTK 3 has no theme engines of its own, so its library is built too, once, with
# gtk3-engine.patch; the system's stays as it is, and only win4wine's sessions
# use this one. That needs meson and ninja, and GTK's source from gnome.org.
# gtk3-file-dialog.patch gives it the shell's file dialogs (session/file-dialog.c),
# and gtk2-file-dialog.patch does so for a GTK 2 library, which needs autoconf,
# automake, libtool and gtk-doc. Both are gtk-qt-file-dialog's, unchanged.
#   GTK3_SOURCE=DIR   an unpacked source instead of the download
#   GTK2_SOURCE=DIR
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
gallery=${1:-}
work=$root/.local/gtk-build bridge=$root/.local/bridge
patches=("$root/gtk/gtk3-engine.patch" "$root/gtk/gtk3-file-dialog.patch")
# The source the patch was made for
made_for=3.24.52
made_for_sum=80931fa472a77b9a164f6740e3c0b444fac6770054632d35a7ff9d679e5e7b9f
sources=$root/gtk
common=("$sources/draw.c" "$sources/look.c" "$sources/theme.c" "$sources/module.c" "$sources/text.c")
flags=(-std=gnu11 -O2 -fPIC -shared -fvisibility=hidden -Wall -Wextra -Wno-deprecated-declarations
    # Steam and others bring a GLib of their own, older than the system's: without these the
    # headers use functions of the newest. And with "now", a GTK that still lacks something
    # goes on without the style instead of ending when the function is called.
    -DGLIB_VERSION_MIN_REQUIRED=GLIB_VERSION_2_56 -DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_56 -Wl,-z,now)
say() { printf '%s\n' "$*" >&2; }

# install_file FROM TO: a new inode, as running applications keep the one they have loaded
install_file() {
    mkdir -p "$(dirname "$2")"
    cp -- "$1" "$2.new"
    mv -f -- "$2.new" "$2"
}

# engine PACKAGE SOURCE OUTPUT [FLAG...]
engine() {
    local packages=("$1" fontconfig libpng gio-2.0 gmodule-2.0)
    mkdir -p "$work" "$(dirname "$3")"
    # shellcheck disable=SC2046
    gcc "${flags[@]}" "${@:4}" -o "$3.new" "$2" "${common[@]}" $(pkg-config --cflags --libs "${packages[@]}") -lm
    strip --strip-unneeded "$3.new"
    mv -f -- "$3.new" "$3"
}

make_gallery() { # PACKAGE OUTPUT
    [[ $gallery == --gallery ]] || return 0
    mkdir -p "$work"
    # shellcheck disable=SC2046
    gcc -std=gnu11 -O1 -Wall -Wno-deprecated-declarations -o "$work/$2" "$root/tests/gtk-style-gallery.c" $(pkg-config --cflags --libs "$1")
    say "Gallery: $work/$2"
}

# ---- GTK 3's library ----

# exports FILE: what programs may link to
exports() { nm -D --defined-only -- "$1" | awk '{ print $3 }' | sort -u; }

gtk3_library() {
    local version source libdir broadway=false key system name file missing log=$work/gtk3.log tool
    libdir=$(pkg-config --variable=libdir gtk+-3.0)
    system=$(readlink -f "$libdir/libgtk-3.so.0") || return 1
    version=$(pkg-config --modversion gtk+-3.0)
    # A program made for the system's GTK must find all of it here.
    [[ $(printf '%s\n' "$version" "$made_for" | sort -V | tail -1) != "$made_for" ]] || version=$made_for
    [[ $(exports "$(readlink -f "$libdir/libgdk-3.so.0")") != *gdk_broadway_display_get_type* ]] || broadway=true
    key="$version $broadway $libdir $(cat "${patches[@]}" | sha256sum)"
    if [[ -e $bridge/gtk3/libgtk-3.so.0 && -e $bridge/gtk3/gtkthemeengine.h && $(cat "$bridge/gtk3/built" 2>/dev/null) == "$key" ]]; then
        return 0
    fi
    for tool in meson ninja patch nm; do
        command -v $tool >/dev/null || { say "GTK 3's style needs $tool"; return 1; }
    done
    mkdir -p "$work"
    : > "$log"
    source=$work/gtk-$version
    rm -rf -- "${source:?}" "${work:?}/gtk3"
    if [[ -n ${GTK3_SOURCE:-} ]]; then
        version=$(sed -n "s/^ *version: '\(3\.[0-9.]*\)',.*/\1/p" "$GTK3_SOURCE/meson.build" | head -1)
        mkdir "$source"
        cp -R -- "$GTK3_SOURCE/." "$source"
    else
        local tarball=gtk-$version.tar.xz site=https://download.gnome.org/sources/gtk/3.24 sum=$made_for_sum
        [[ $version == "$made_for" ]] ||
            sum=$(curl -fsSL --retry 3 "$site/gtk-$version.sha256sum" | awk -v f="$tarball" '$2 == f { print $1 }') || return 1
        [[ $sum =~ ^[0-9a-f]{64}$ ]] || { say "No checksum for $tarball"; return 1; }
        if ! sha256sum -c --status <<< "$sum  $work/$tarball" 2>/dev/null; then
            say "Downloading $tarball"
            curl -fL --retry 3 --progress-bar -o "$work/$tarball" "$site/$tarball" || return 1
            sha256sum -c --status <<< "$sum  $work/$tarball" || { say "$tarball is not the one that was expected"; return 1; }
        fi
        tar -C "$work" -xJf "$work/$tarball"
    fi
    for file in "${patches[@]}"; do
        patch -s -d "$source" -p1 < "$file" >> "$log" 2>&1 || { say "${file##*/} does not fit GTK $version ($log)"; return 1; }
    done
    say "Building GTK $version for win4wine's sessions (some minutes, once)"
    # The folders are the system's: its input methods, printers and settings are used.
    (
        unset LD_LIBRARY_PATH GTK_PATH
        meson setup "$work/gtk3" "$source" --prefix=/usr --libdir="$libdir" --sysconfdir=/etc --localstatedir=/var \
            --buildtype=release --wrap-mode=nodownload -Dx11_backend=true -Dwayland_backend=true -Dbroadway_backend=$broadway \
            -Dintrospection=false -Ddemos=false -Dexamples=false -Dtests=false -Dgtk_doc=false -Dman=false -Dcolord=no \
            -Dprint_backends=file
        mapfile -t names < <(ninja -C "$work/gtk3" -t targets all | sed -n 's|^\(g[td]k/libg[td]k-3\.so\.0\.[0-9.]*\):.*|\1|p')
        [[ ${#names[@]} == 2 ]]
        nice ninja -C "$work/gtk3" "${names[@]}"
    ) >> "$log" 2>&1 || { tail -20 "$log" >&2; say "GTK 3 did not build ($log)"; return 1; }
    for name in gdk gtk; do
        file=$(find "$work/gtk3/$name" -maxdepth 1 -type f -name "lib$name-3.so.0.*")
        missing=$(comm -23 <(exports "$(readlink -f "$libdir/lib$name-3.so.0")") <(exports "$file"))
        [[ -z $missing ]] || { say "The system's GTK 3 has more than this one: ${missing//$'\n'/ }"; return 1; }
    done
    rm -rf -- "${bridge:?}/gtk3"
    mkdir -p "$bridge/gtk3"
    for name in gdk gtk; do
        file=$(find "$work/gtk3/$name" -maxdepth 1 -type f -name "lib$name-3.so.0.*")
        strip --strip-unneeded -o "$bridge/gtk3/$(basename "$file")" "$file"
        ln -s "$(basename "$file")" "$bridge/gtk3/lib$name-3.so.0"
    done
    cp -- "$source/gtk/gtkthemeengine.h" "$bridge/gtk3/"
    # The session compares the system's version with this one: an update may bring a newer one.
    printf '%s\n' "$libdir/libgtk-3.so.0" > "$bridge/gtk3/system"
    printf '%s\n' "$key" > "$bridge/gtk3/built"
    rm -rf -- "${source:?}" "${work:?}/gtk3"
}

# ---- GTK 2's library ----

gtk2_library() {
    local version=2.24.33 sum=ac2ac757f5942d318a311a54b0c80b5ef295f299c2a73c632f6bfb1ff49cc6da
    local dialogs=$root/gtk/gtk2-file-dialog.patch log=$work/gtk2.log source=$work/gtk2 libdir key tool tarball name missing
    libdir=$(pkg-config --variable=libdir gtk+-2.0)
    [[ $(pkg-config --modversion gtk+-2.0) == "$version" ]] || { say "GTK 2 is not $version"; return 1; }
    key="$version $libdir $(sha256sum < "$dialogs")"
    [[ ! -e $bridge/gtk2/libgtk-x11-2.0.so.0 || $(cat "$bridge/gtk2/built" 2>/dev/null) != "$key" ]] || return 0
    for tool in autoreconf libtoolize gtkdocize patch make nm; do
        command -v $tool >/dev/null || { say "GTK 2's file dialogs need $tool"; return 1; }
    done
    mkdir -p "$work" "$bridge/gtk2"
    rm -rf -- "${source:?}"
    mkdir "$source"
    if [[ -n ${GTK2_SOURCE:-} ]]; then
        cp -R -- "$GTK2_SOURCE/." "$source"
    else
        tarball=gtk+-$version.tar.xz
        if ! sha256sum -c --status <<< "$sum  $work/$tarball" 2>/dev/null; then
            say "Downloading $tarball"
            curl -fL --retry 3 --progress-bar -o "$work/$tarball" "https://download.gnome.org/sources/gtk+/2.24/$tarball" || return 1
            sha256sum -c --status <<< "$sum  $work/$tarball" || { say "$tarball is not the one that was expected"; return 1; }
        fi
        tar -C "$source" --strip-components=1 -xJf "$work/$tarball"
    fi
    patch -s -d "$source" -p1 < "$dialogs" > "$log" 2>&1 || { say "${dialogs##*/} does not fit GTK $version ($log)"; return 1; }
    say "Building GTK $version for win4wine's sessions (some minutes, once)"
    (
        unset LD_LIBRARY_PATH GTK_PATH
        cd "$source"
        sed -i '/AM_INIT_AUTOMAKE/s/]/ foreign]/' configure.ac
        autoreconf -fi
        # Programs with an older GLib of their own (Steam), as for the style
        CFLAGS="-O2 -Wno-error=implicit-int -Wno-error=incompatible-pointer-types -DGLIB_VERSION_MAX_ALLOWED=GLIB_VERSION_2_56" \
            ./configure --prefix=/usr --libdir="$libdir" --sysconfdir=/etc --localstatedir=/var --with-xinput=yes \
            --disable-gtk-doc --disable-introspection
        nice make -j"$(nproc)" -C gdk
        nice make -j"$(nproc)" -C gtk
    ) >> "$log" 2>&1 || { tail -20 "$log" >&2; say "GTK 2 did not build ($log)"; return 1; }
    for name in gdk gtk; do
        missing=$(comm -23 <(exports "$(readlink -f "$libdir/lib$name-x11-2.0.so.0")") <(exports "$source/$name/.libs/lib$name-x11-2.0.so.0"))
        [[ -z $missing ]] || { say "The system's GTK 2 has more than this one: ${missing//$'\n'/ }"; return 1; }
    done
    for name in gdk gtk; do
        strip --strip-unneeded -o "$work/$name.so" "$source/$name/.libs/lib$name-x11-2.0.so.0"
        install_file "$work/$name.so" "$bridge/gtk2/lib$name-x11-2.0.so.0"
        rm -f -- "$work/$name.so"
    done
    printf '%s\n' "$key" > "$bridge/gtk2/built"
    rm -rf -- "${source:?}"
}

command -v pkg-config >/dev/null || { say 'The GTK style needs pkg-config; GTK applications keep their own look'; exit 0; }
if pkg-config --exists gtk+-2.0 fontconfig libpng; then
    engine gtk+-2.0 "$sources/gtk2.c" "$bridge/gtk2/2.10.0/engines/libwin4wine.so"
    install_file "$sources/gtkrc" "$bridge/gtk2/gtkrc"
    make_gallery gtk+-2.0 gallery2
    gtk2_library || say 'GTK 2 applications keep their own file dialogs'
    say "GTK 2 style: $bridge/gtk2"
else
    say 'GTK 2: no headers to build the style with; skipped'
fi
if ! pkg-config --exists gtk+-3.0 fontconfig libpng; then
    say 'GTK 3: no headers to build the style with; skipped'
elif gtk3_library; then
    engine gtk+-3.0 "$sources/gtk3.c" "$bridge/gtk3/libwin4wine-gtk3.so" -I"$bridge/gtk3"
    make_gallery gtk+-3.0 gallery3
    say "GTK 3 style: $bridge/gtk3"
else
    say 'GTK 3 applications keep their own look'
fi
