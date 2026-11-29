#!/bin/bash
# Make LightDM show XP's Welcome screen (greeter/xp-greeter.py).
#   greeter/install.sh ASSETS [SESSION]
#                                copy the greeter and the XP files it reads from ASSETS
#                                (extract/extract.py's output), then make it LightDM's greeter;
#                                SESSION is the default session (xp-shell, or xp-shell-wayland)
#   greeter/install.sh --reactos ASSETS LANG [SESSION]
#                                the same with ReactOS's logon screen (greeter/reactos-greeter.py)
#                                from extract/reactos.py's output, in LANG (ja or en); SESSION
#                                defaults to reactos-shell
#   greeter/install.sh --win7 ASSETS [SESSION]
#                                Windows 7's logon screen (greeter/win7-greeter.py) from
#                                extract/win7.py's output; SESSION defaults to windows7-shell
#   greeter/install.sh --win2k ASSETS LANG [SESSION]
#                                the same with Windows 2000's logon screen
#                                (greeter/win2k-greeter.py) from extract/win2k.py's
#                                output, in LANG (ja or en); SESSION defaults to win2k-shell
#   greeter/install.sh --remove  go back to the greeter LightDM used before
# Restart LightDM afterwards. Without the XP files the greeter starts lightdm-gtk-greeter.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
share=/usr/local/share/win4wine/greeter
asset_root=$share/.local
seat=/etc/lightdm/lightdm.conf.d/95-xp-greeter.conf
sudo() { if [[ $EUID -eq 0 ]]; then "$@"; else command sudo "$@"; fi; }
archive_assets() {
    local previous=$share/$1 backup
    if sudo test -d "$previous" && ! sudo test -L "$previous"; then
        backup=$(sudo mktemp -d "$asset_root/previous-$1.XXXXXXXX")
        sudo mv -- "$previous" "$backup/assets"
    fi
}
if [[ ${1:-} == --remove ]]; then
    sudo rm -f "$seat"
    # The settings helper and the managed autologin go too: a
    # leftover snippet would keep granting password-free logon
    # after win4wine itself is gone.
    sudo systemctl disable win4wine-autologin-reconcile.service 2>/dev/null || true
    autologin=/etc/lightdm/lightdm.conf.d/96-win4wine-autologin.conf
    # The administrator may have used the same path. Follow the ownership
    # contract of win4wine_autologin.py before removing a snippet.
    if sudo test -f "$autologin" && sudo test ! -L "$autologin" &&
        first_line=$(sudo head -n 1 -- "$autologin") &&
        [[ $first_line == '# win4wine managed autologin: '* ]]; then
        sudo rm -f -- "$autologin"
    fi
    sudo rm -f /etc/systemd/system/win4wine-autologin-reconcile.service \
        /etc/win4wine/autologin.json \
        /usr/share/polkit-1/actions/org.win4wine.settings.policy \
        /usr/local/lib/win4wine/win4wine-settings-helper \
        /usr/local/lib/win4wine/win4wine-autologin-reconcile \
        /usr/local/lib/win4wine/win4wine_autologin.py \
        /usr/local/lib/win4wine/w2kconfig.py
    sudo systemctl daemon-reload 2>/dev/null || true
    printf 'Removed %s; LightDM uses its previous greeter after a restart.\n' "$seat"
    exit 0
fi
if [[ ${1:-} == --win7 ]]; then
    assets=${2:?Usage: greeter/install.sh --win7 ASSETS [SESSION]}
    ui=$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["ui_language"])' "$assets/media.json")
    for f in system32/authui.dll "system32/$ui/authui.dll.mui" system32/imageres.dll branding/basebrd.dll pictures/user.bmp; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with extract/win7.py\n' "$assets/$f" >&2; exit 1; }
    done
    sudo install -d -m755 "$share/code" "$asset_root/win7/$ui" "$asset_root/win7/fonts"
    sudo install -m644 "$root"/greeter/{welcome,xpres,xdraw,w7logon}.py "$share/code/"
    sudo install -m755 "$root/greeter/win7-greeter.py" "$share/code/"
    sudo install -m644 "$assets"/system32/{authui,imageres}.dll "$assets/branding/basebrd.dll" "$assets/pictures/user.bmp" \
        "$asset_root/win7/"
    sudo install -m644 "$assets/system32/$ui/authui.dll.mui" "$asset_root/win7/$ui/"
    # The session's Welcome and log-off screens (greeter/w7-splash.py); extracted since EXTRACT_VERSION 5
    for f in winlogon.exe.mui wininit.exe.mui; do
        [[ ! -f $assets/system32/$ui/$f ]] || sudo install -m644 "$assets/system32/$ui/$f" "$asset_root/win7/$ui/"
    done
    sudo install -m644 "$assets"/fonts/* "$asset_root/win7/fonts/"
    printf '{"assets": "%s/win7", "fallback": "lightdm-gtk-greeter"}\n' "$asset_root" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/win7-greeter.json
    archive_assets win7
    sudo install -Dm644 "$root/greeter/win7-greeter.desktop" /usr/share/xgreeters/win7-greeter.desktop
    printf '[Seat:*]\ngreeter-session=win7-greeter\nuser-session=%s\n' "${3:-windows7-shell}" | sudo install -Dm644 /dev/stdin "$seat"
    printf 'Installed the Windows 7 logon screen as %s. Settings: /etc/win4wine/win7-greeter.json\n' "$seat"
    exit 0
fi
if [[ ${1:-} == --win2k ]]; then
    assets=${2:?Usage: greeter/install.sh --win2k ASSETS LANG [SESSION]}
    lang=${3:?Usage: greeter/install.sh --win2k ASSETS LANG [SESSION]}
    resources=$asset_root/win2k
    fonts=(tahoma.ttf tahomabd.ttf)
    case $lang in
        ja) fonts+=(msgothic.ttc) ;;
        en) ;;
        *) printf 'Unsupported Windows 2000 greeter language: %s\n' "$lang" >&2; exit 2 ;;
    esac
    for f in system32/msgina.dll system32/winlogon.exe "${fonts[@]/#/fonts/}"; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with extract/win2k.py\n' "$assets/$f" >&2; exit 1; }
    done
    sudo install -d -m755 "$share/code" "$resources/system32" "$resources/fonts"
    sudo install -m644 "$root"/greeter/{welcome,xpres,xdraw,w2kdialog,w2kconfig}.py "$share/code/"
    sudo install -m644 "$root/session/display_layout.py" "$share/code/"
    # The greeter runs as lightdm. Share only the monitor layout, without
    # opening the user's home directory or granting LightDM write access.
    if [[ ${SUDO_UID:-$(id -u)} != 0 ]]; then
        sudo install -d -m755 /var/lib/win4wine/display-layout
        sudo install -d -m755 -o "${SUDO_UID:-$(id -u)}" -g "${SUDO_GID:-$(id -g)}" \
            "/var/lib/win4wine/display-layout/${SUDO_UID:-$(id -u)}"
    fi
    sudo install -m755 "$root/greeter/win2k-greeter.py" "$root/greeter/w2k-splash.py" "$share/code/"
    sudo install -m644 "$assets/system32/msgina.dll" "$assets/system32/winlogon.exe" "$resources/system32/"
    sudo install -m644 "${fonts[@]/#/"$assets/fonts/"}" "$resources/fonts/"
    if [[ -f $assets/wallpaper/Winnt.bmp ]]; then
        sudo install -Dm644 "$assets/wallpaper/Winnt.bmp" "$resources/wallpaper/Winnt.bmp"
    fi
    # The settings helper: session surfaces change system settings
    # (the greeter's first) through it under polkit, never by writing
    # root-owned stores themselves (session/greeter_sync.py calls it).
    sudo install -d -m755 /usr/local/lib/win4wine
    sudo install -m755 "$root/greeter/win4wine-settings-helper.py" /usr/local/lib/win4wine/win4wine-settings-helper
    sudo install -m644 "$root/greeter/w2kconfig.py" /usr/local/lib/win4wine/w2kconfig.py
    if sudo test -f /etc/win4wine/win2k-greeter.json; then
        sudo /usr/bin/python3 -I - "$resources" "$lang" <<'PY'
import sys
sys.path.insert(0, '/usr/local/lib/win4wine')
import w2kconfig
w2kconfig.update(w2kconfig.PATH, {'assets': sys.argv[1], 'lang': sys.argv[2]})
PY
    else
        printf '{"assets": "%s", "lang": "%s", "ctrl_alt_del": false, "fallback": "lightdm-gtk-greeter"}\n' "$resources" "$lang" |
            sudo install -Dm644 /dev/stdin /etc/win4wine/win2k-greeter.json
    fi
    archive_assets win2k
    sudo install -Dm644 "$root/greeter/org.win4wine.settings.policy" /usr/share/polkit-1/actions/org.win4wine.settings.policy
    # Revalidate the LightDM grant before starting the display manager.
    sudo install -m644 "$root/greeter/win4wine_autologin.py" /usr/local/lib/win4wine/win4wine_autologin.py
    sudo install -m755 "$root/greeter/win4wine-autologin-reconcile.py" /usr/local/lib/win4wine/win4wine-autologin-reconcile
    sudo rm -f /etc/win4wine/autologin.json
    sudo install -Dm644 "$root/greeter/win4wine-autologin-reconcile.service" /etc/systemd/system/win4wine-autologin-reconcile.service
    sudo systemctl daemon-reload
    sudo systemctl enable win4wine-autologin-reconcile.service
    sudo install -Dm644 "$root/greeter/win2k-greeter.desktop" /usr/share/xgreeters/win2k-greeter.desktop
    printf '[Seat:*]\ngreeter-session=win2k-greeter\nuser-session=%s\n' "${4:-win2k-shell}" | sudo install -Dm644 /dev/stdin "$seat"
    printf 'Installed the Windows 2000 logon screen as %s. Settings: /etc/win4wine/win2k-greeter.json\n' "$seat"
    exit 0
fi
if [[ ${1:-} == --reactos ]]; then
    assets=${2:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    lang=${3:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    for f in system32/msgina.dll wallpaper/Nebula.bmp fonts/tahoma.ttf fonts/tahomabd.ttf fonts/DroidSansFallback.ttf; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with extract/reactos.py\n' "$assets/$f" >&2; exit 1; }
    done
    sudo install -d -m755 "$share/code" "$share/reactos/system32" "$share/reactos/wallpaper" "$share/reactos/fonts"
    sudo install -m644 "$root"/greeter/{welcome,xpres,xdraw,rosdialog}.py "$share/code/"
    sudo install -m755 "$root/greeter/reactos-greeter.py" "$share/code/"
    sudo install -m644 "$assets/system32/msgina.dll" "$share/reactos/system32/"
    sudo install -m644 "$assets/wallpaper/Nebula.bmp" "$share/reactos/wallpaper/"
    sudo install -m644 "$assets"/fonts/{tahoma.ttf,tahomabd.ttf,DroidSansFallback.ttf} "$share/reactos/fonts/"
    printf '{"assets": "%s/reactos", "lang": "%s", "fallback": "lightdm-gtk-greeter"}\n' "$share" "$lang" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/reactos-greeter.json
    sudo install -Dm644 "$root/greeter/reactos-greeter.desktop" /usr/share/xgreeters/reactos-greeter.desktop
    printf '[Seat:*]\ngreeter-session=reactos-greeter\nuser-session=%s\n' "${4:-reactos-shell}" | sudo install -Dm644 /dev/stdin "$seat"
    printf 'Installed the ReactOS logon screen as %s. Settings: /etc/win4wine/reactos-greeter.json\n' "$seat"
    exit 0
fi
assets=${1:?Usage: greeter/install.sh ASSETS | --reactos ASSETS LANG | --remove}
for f in system32/logonui.exe system32/msgina.dll system32/winlogon.exe fonts/msgothic.ttc; do
    [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with extract/extract.py\n' "$assets/$f" >&2; exit 1; }
done
# LightDM runs the greeter as its own user, which cannot read a private home or checkout.
sudo install -d -m755 "$share/code" "$asset_root/assets/system32" "$asset_root/assets/fonts" "$asset_root/assets/pictures" \
    "$asset_root/assets/themes/Luna"
sudo install -m644 "$root"/greeter/{welcome,xpres,xdraw}.py "$share/code/"
sudo install -m755 "$root/greeter/xp-greeter.py" "$share/code/"
sudo install -m644 "$assets"/system32/{logonui.exe,msgina.dll,winlogon.exe} "$asset_root/assets/system32/"
fonts=(fonts/msgothic.ttc fonts/arial.ttf)
if [[ $(python3 "$root/extract/media.py" "$assets") == en ]]; then
    # English XP's screen is drawn in Arial, Tahoma and Franklin Gothic Medium with
    # their own bold and italic faces, its dialog in Microsoft Sans Serif.
    fonts+=(fonts/{arialbd,arialbi,ariali,tahoma,tahomabd,framd,framdit,micross}.ttf)
fi
# Only this media's fonts (another language's may be left from an earlier install).
sudo find "$asset_root/assets/fonts" -maxdepth 1 -type f -delete
for f in "${fonts[@]}" themes/Luna/luna.msstyles; do
    [[ ! -f $assets/$f ]] || sudo install -m644 "$assets/$f" "$asset_root/assets/$f"
done
shopt -s nullglob
pictures=("$assets"/pictures/*.bmp)
[[ ${#pictures[@]} -eq 0 ]] || sudo install -m644 "${pictures[@]}" "$asset_root/assets/pictures/"
sudo install -d -m755 /etc/win4wine
sudo /usr/bin/python3 -I - "$root/greeter" "$asset_root/assets" <<'PYSETTINGS'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import w2kconfig
path = Path('/etc/win4wine/greeter.json')
existed = path.exists()
values = {} if existed else {'fallback': 'lightdm-gtk-greeter'}
w2kconfig.update(path, {**values, 'assets': sys.argv[2]})
if not existed:
    path.chmod(0o644)
PYSETTINGS
# XP's cursors as an X cursor theme, for the greeter, Wine and Linux applications in the session.
if [[ -f $assets/resources/user32.dll ]]; then
    "$root/greeter/install-cursors.sh" xp "$assets"
else
    printf 'No resources/user32.dll in %s: XP cursors are not installed (extract again)\n' "$assets" >&2
fi
archive_assets assets
sudo install -Dm644 "$root/greeter/xp-greeter.desktop" /usr/share/xgreeters/xp-greeter.desktop
# The Welcome screen has no session menu: users without a last session get the XP shell.
printf '[Seat:*]\ngreeter-session=xp-greeter\nuser-session=%s\n' "${2:-xp-shell}" | sudo install -Dm644 /dev/stdin "$seat"
printf 'Installed the XP Welcome screen as %s. Settings: /etc/win4wine/greeter.json\n' "$seat"
