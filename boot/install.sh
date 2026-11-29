#!/bin/bash
# Register the Win4Wine Plymouth theme and optionally activate locally sourced artwork.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd)
root=$(dirname "$here")
usage() {
    printf 'Usage: %s [--style standard|blackwingcat] [--native-kms DRIVER] [--media ISO_KERNEL_OR_PACKAGE | --artwork LOCAL_ARTWORK_DIRECTORY]\n' "$0" >&2
    exit 2
}
style=standard
if [[ ${1:-} == --style ]]; then
    [[ $# -ge 2 ]] || usage
    style=$2
    shift 2
fi
case $style in
    standard) theme_name=win4wine ;;
    blackwingcat) theme_name=win4wine-blackwingcat; (($#)) || usage ;;
    *) usage ;;
esac
theme_options=(--style "$style")
native_kms=
if [[ ${1:-} == --native-kms ]]; then
    [[ $# -ge 4 && $2 =~ ^[a-zA-Z0-9_]+$ ]] || usage
    native_kms=$2
    theme_options+=(--native-kms "$native_kms")
    shift 2
fi
if [[ $# == 2 && $1 == --media ]]; then
    # Prepare the resource data before the installer needs privileges.
    mkdir -p "$root/.local"
    artwork=$(mktemp -d "$root/.local/boot-artwork.XXXXXXXX")
    trap 'rm -rf -- "$artwork"' EXIT
    owner=${SUDO_USER:-${PKEXEC_UID:-0}}
    if [[ $EUID == 0 && $owner != root && $owner != 0 ]]; then
        owner=$(id -un "$owner")
        chown -- "$owner" "$artwork"
        runuser -u "$owner" -- python3 "$here/prepare-media.py" "$(realpath -e -- "$2")" "$artwork"
    else
        python3 "$here/prepare-media.py" "$2" "$artwork"
    fi
    if [[ $EUID == 0 ]]; then
        "$here/install.sh" "${theme_options[@]}" --artwork "$artwork"
    else
        sudo "$here/install.sh" "${theme_options[@]}" --artwork "$artwork"
    fi
    exit 0
fi
if [[ $# != 0 && ( $# != 2 || $1 != --artwork ) ]]; then usage; fi
if [[ $EUID != 0 ]]; then
    exec sudo "$here/install.sh" "${theme_options[@]}" "$@"
fi
plugins=$(plymouth --get-splash-plugin-path)
plugins=${plugins%/}
if [[ ! -r $plugins/script.so || ! -r $plugins/label-freetype.so && ! -r $plugins/label.so ]]; then
    printf 'Install the Plymouth script and label plugins first.\n' >&2
    exit 1
fi
theme=/usr/share/plymouth/themes/$theme_name
images=$theme/.local
install -d -m755 "$images"
descriptor=$theme/$theme_name.plymouth
script=$theme/win4wine.script
install_theme() {
    if [[ $style == standard ]]; then
        install -m644 "$here/win4wine.plymouth" "$descriptor"
    else
        sed -e 's/^Name=Win4Wine$/Name=Win4Wine (BlackWingCat)/' \
            -e "s|/themes/win4wine/|/themes/$theme_name/|g" "$here/win4wine.plymouth" > "$descriptor"
        chmod 644 "$descriptor"
    fi
    install -m644 "$here/win4wine.script" "$script"
}
python3 "$here/artwork.py" "$images"
if [[ $# == 0 ]]; then install_theme; exit 0; fi

kernel=$(grubby --default-kernel)
# Fedora Cloud's BLS paths already start with /boot. Grubby can prefix it again.
if [[ $kernel == /boot/boot/vmlinuz-* && ! -f $kernel ]]; then kernel=${kernel#/boot}; fi
if [[ $kernel != /boot/vmlinuz-* || $kernel == *rescue* || ! -f $kernel ]]; then
    printf 'Could not identify a regular Fedora kernel.\n' >&2
    exit 1
fi
version=${kernel#/boot/vmlinuz-}
driver_options=()
if [[ -n $native_kms ]]; then
    module=$(modinfo -k "$version" -F filename "$native_kms")
    driver_options=(--force-drivers "$native_kms")
fi
current=/boot/initramfs-$version.img
test -f "$current"
backup_base=/var/backups/win4wine/.local
install -d -m700 "$backup_base"
backup=$(mktemp -d "$backup_base/win4wine-boot.XXXXXXXX")
conf=/etc/plymouth/plymouthd.conf
cp -a -- "$conf" "$current" "$backup/"
python3 "$here/stage-artwork.py" "$2" "$backup/artwork"
if [[ -r /etc/win4wine/win2k-greeter.json ]]; then
    dialog=$backup/artwork/shutdown-dialog.png
    if ! python3 "$here/render-shutdown-dialog.py" "$dialog" "$backup/font-cache"; then
        rm -f -- "$dialog" "$backup/artwork/shutdown-wave.png"
        printf 'Could not prepare the Windows 2000 shutdown dialog.\n' >&2
    fi
fi
cp -a -- "$images" "$backup/previous-artwork"
for file in "$descriptor" "$script"; do
    if [[ -f $file ]]; then cp -a -- "$file" "$backup/"; fi
done
new=$(mktemp -p /boot .win4wine-initramfs.XXXXXXXX)
check=$(mktemp -d "$backup/check.XXXXXXXX")
published=no
cleanup() {
    rm -f -- "$new"
    rm -rf -- "$check"
    if [[ $published == no ]]; then
        cp -a -- "$backup/plymouthd.conf" "$conf"
        for file in "$descriptor" "$script"; do
            if [[ -f $backup/${file##*/} ]]; then
                cp -a -- "$backup/${file##*/}" "$file"
            else
                rm -f -- "$file"
            fi
        done
        for name in "${artwork_names[@]}"; do
            if [[ -f $backup/previous-artwork/$name ]]; then
                cp -a -- "$backup/previous-artwork/$name" "$images/"
            else
                rm -f -- "$images/$name"
            fi
        done
    fi
}
artwork_names=(shutdown-dialog.png shutdown-wave.png shutdown-label.png)
for file in "$backup/artwork/"*; do artwork_names+=("${file##*/}"); done
trap cleanup EXIT
install_theme
rm -f -- "$images/"{shutdown-dialog,shutdown-wave,shutdown-label}.png
install -m644 "$backup/artwork/"* "$images/"
if [[ -n $native_kms ]]; then
    # Keep the boot artwork out of the firmware framebuffer which DRM can
    # later restore when X gives up scanout. Start the native driver early.
    sed -i -e '/^[[:space:]]*UseSimpledrm\(NoLuks\)\?[[:space:]]*=/d' \
        -e '/^\[Daemon\][[:space:]]*$/a UseSimpledrm=0\nUseSimpledrmNoLuks=0' "$conf"
fi
plymouth-set-default-theme "$theme_name"
# Keep script coordinates in physical pixels, including on HiDPI outputs.
sed -i -e '/^[[:space:]]*DeviceScale[[:space:]]*=/d' \
    -e '/^Theme=/a DeviceScale=1' "$conf"
dracut --force "${driver_options[@]}" --include "$images" "$images" "$new" "$version"
# Unpack the theme together so cpio restores files dracut hard-linked.
if ! (cd "$check" && lsinitrd --unpack "$new" "${theme#/}/*" "${plugins#/}/label*.so" "${conf#/}"); then
    printf 'Could not extract the Plymouth theme from the rebuilt initramfs.\n' >&2
    exit 1
fi
cmp -- "$check$conf" "$conf"
if [[ -n $native_kms ]]; then
    if ! lsinitrd "$new" | grep -F "/${module##*/}" >/dev/null; then
        printf 'The rebuilt initramfs is missing the early graphics driver %s.\n' "$native_kms" >&2
        exit 1
    fi
fi
for file in "$descriptor" "$theme/win4wine.script" "$images/"*.png; do
    if ! cmp -s -- "$check$file" "$file"; then
        printf 'The rebuilt initramfs is missing or changed %s.\n' "$file" >&2
        exit 1
    fi
done
if [[ ! -s $check$plugins/label-freetype.so && ! -s $check$plugins/label.so ]]; then
    printf 'The rebuilt initramfs is missing the Plymouth label plugin.\n' >&2
    exit 1
fi
chmod --reference="$current" "$new"
if command -v selinuxenabled >/dev/null && selinuxenabled; then
    chcon --reference="$current" "$new"
fi
mv -fT -- "$new" "$current"
published=yes
python3 "$here/remove-legacy-payload.py" "$kernel" "$backup"
install -Dm755 "$here/plymouth-handoff.sh" /usr/local/lib/win4wine/plymouth-handoff
install -Dm644 "$here/lightdm-plymouth.conf" /etc/systemd/system/lightdm.service.d/70-win4wine-plymouth.conf
if lightdm_config=$(lightdm --show-config 2>&1); then
    if command -v xsetroot >/dev/null && [[ $lightdm_config != *display-setup-script=* ]]; then
        install -Dm644 "$here/lightdm-root-colour.conf" /etc/lightdm/lightdm.conf.d/94-win4wine-root-colour.conf
    fi
    # Xorg's modesetting driver can copy the existing KMS framebuffer when
    # the root window is created. Only amend Fedora's stock server command.
    xserver=$(sed -n 's/^[[:space:]]*[[:alnum:]]*[[:space:]]*xserver-command=//p' <<<"$lightdm_config")
    if [[ $xserver == 'X -core -noreset' ]]; then
        install -Dm644 "$here/lightdm-xorg-handoff.conf" /etc/lightdm/lightdm.conf.d/93-win4wine-xorg-handoff.conf
    fi
fi
for action in poweroff reboot; do
    install -Dm644 "$here/power-plymouth.conf" "/etc/systemd/system/plymouth-$action.service.d/70-win4wine-plymouth.conf"
done
systemctl daemon-reload
printf 'Activated %s for %s. Boot backup: %s\n' "$theme_name" "$version" "$backup"
