#!/bin/bash
# The x86-64 libraries that Wine needs under Box64 on an ARM64 machine and that
# Box64 does not replace with native ones: libunwind.so.8 (Wine's ntdll.so) and
# libgcc_s.so.1, from Debian 13's packages (130 KB). scripts/setup.sh runs this;
# the directory is for scripts/box64-wine.sh --libs.
#
#   scripts/box64-libs.sh DIRECTORY
#
# Needs curl, 7z and tar, on any distribution. A directory that is complete
# already is left alone.
set -euo pipefail
directory=${1:?Usage: scripts/box64-libs.sh DIRECTORY}
# SHA-256, SHA-1 (the name at snapshot.debian.org, which keeps every version), path in Debian's archive
packages=(
    'db21a86dd05c93413f0ef36282a9c64d32410d240f332273a53be1408bec1f62 c645bddb3311a2231f40e9cb18a6be25c87821c6 pool/main/libu/libunwind/libunwind8_1.8.1-0.1_amd64.deb'
    '3c71917b490d1a17aed43196a2787a256ecf060526cdb20216a74bedc061b150 bdc0b54ff7f971ecd56ae54aea604d2ab0e47aaf pool/main/g/gcc-14/libgcc-s1_14.2.0-19_amd64.deb'
)
state=$(printf '%s\n' "${packages[@]}" | sha256sum | cut -d' ' -f1)
[[ $(cat "$directory/win4wine-libs" 2>/dev/null) != "$state" ]] || exit 0
mkdir -p -- "$directory"
work=$(mktemp -d -- "$directory/unpack.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
for package in "${packages[@]}"; do
    read -r sha256 sha1 path <<< "$package"
    file=$work/${path##*/}
    for url in "https://deb.debian.org/debian/$path" "https://snapshot.debian.org/file/$sha1" ''; do
        [[ -n $url ]] || { printf 'Could not download %s\n' "${path##*/}" >&2; exit 1; }
        curl -fsSL --retry 3 -o "$file" "$url" || continue
        [[ $(sha256sum < "$file" | cut -d' ' -f1) != "$sha256" ]] || break
        printf '%s is not the expected file\n' "$url" >&2
    done
    # (A file, not a pipe: 7z may leave the data.tar compressed, and tar sees how only in a file)
    7z x -so "$file" > "$work/data"
    tar -C "$work" -xf "$work/data" --wildcards './usr/lib/x86_64-linux-gnu/*.so*'
done
mv -f -- "$work"/usr/lib/x86_64-linux-gnu/*.so* "$directory/"
printf '%s\n' "$state" > "$directory/win4wine-libs"
