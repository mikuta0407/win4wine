# Sourced by win4wine-setup and win4wine-session (nix/package.nix): $tree, the
# user's own copy of the checkout with everything built, brought to this
# version of the package.
#
# A copy, and not links to the store: the programs find each other from where
# they are, and Wine tells from the time of wine.inf that it is a newer one
# (every file in the store has the same). The prefixes and the media's files
# are in $tree/.local too.
#
# From nix/package.nix: package, sources, version, w4w, bridge, labwc, wine, nix
tree=${XDG_DATA_HOME:-$HOME/.local/share}/win4wine/checkout
# put NEW DEST: DEST becomes the folder NEW, at once
put() {
    rm -rf "$2.old"
    [[ ! -e $2 ]] || mv "$2" "$2.old"
    mv "$1" "$2"
    rm -rf "$2.old"
}
# copied FROM TO: a copy that its owner may write to
copied() { rm -rf "$2"; cp -r --reflink=auto "$1" "$2"; chmod -R u+w "$2"; }
sync_tree() {
    local local=$tree/.local name file
    mkdir -p "$local/bin" "$local/bridge"
    exec 9> "$local/nix.lock"
    flock 9
    if [[ $(sed -n 2p "$tree/.win4wine-nix" 2>/dev/null) != "$package" ]]; then
        # What the copies need stays when the system is cleaned up
        # (nix-collect-garbage), and what a running session still uses until the
        # next update.
        [[ ! -L $local/nix-root ]] || mv -f "$local/nix-root" "$local/nix-root-before"
        "$nix/bin/nix-store" --realise "$package" --add-root "$local/nix-root" >/dev/null 2>&1 || true
        for name in "$sources"/*; do
            copied "$name" "$local/new"
            put "$local/new" "$tree/${name##*/}"
        done
        # New files, not new contents: a running session keeps its own
        for file in "$w4w"/bin/w4w "$bridge"/*; do
            name=$local/bridge/${file##*/}
            [[ $file != */bin/w4w ]] || name=$local/bin/w4w
            cp "$file" "$name.new"
            chmod u+w "$name.new"
            mv -f "$name.new" "$name"
        done
        copied "$labwc" "$local/new"
        "$w4w/bin/w4w" patch-state --digest "$tree/wayland/patches/labwc" "$tree/wayland/patches/wlroots" \
            > "$local/new/win4wine-patches"
        put "$local/new" "$local/labwc-install"
    fi
    # Wine beside the one in use; the login or win4wine-setup puts it in its place.
    file=$local/wine-install
    [[ ! -e $file.next ]] || file=$file.next
    if [[ $(cat "$file/win4wine-store" 2>/dev/null) != "$wine" ]]; then
        printf 'Copying Wine to %s\n' "$local"
        copied "$wine" "$local/wine-install.unpack"
        "$w4w/bin/w4w" patch-state --digest "$tree/wine/patches" > "$local/wine-install.unpack/win4wine-patches"
        printf '%s\n' "$wine" > "$local/wine-install.unpack/win4wine-store"
        put "$local/wine-install.unpack" "$local/wine-install.next"
        "$w4w/bin/w4w" wine-install --take "$local/wine-install" || true
    fi
    printf '%s\n%s\n' "$version" "$package" > "$tree/.win4wine-nix"  # last: all of it is there
    exec 9>&-
}
