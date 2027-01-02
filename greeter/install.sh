#!/bin/bash
# Make LightDM show XP's Welcome screen (greeter/xp-greeter.c, built by bridge-wm/build.sh).
#   greeter/install.sh ASSETS [SESSION]
#                                copy the greeter and the XP files it reads from ASSETS
#                                (w4w extract's output), then make it LightDM's greeter;
#                                SESSION is the default session (xp-shell, or xp-shell-wayland)
#   greeter/install.sh --reactos ASSETS LANG [SESSION]
#                                the same with ReactOS's logon screen (greeter/reactos-greeter.c)
#                                from w4w extract-reactos's output, in LANG (ja or en); SESSION
#                                defaults to reactos-shell
#   greeter/install.sh --win7 ASSETS [SESSION]
#                                Windows 7's logon screen (greeter/win7-greeter.c) from
#                                w4w extract-win7's output; SESSION defaults to windows7-shell
#   greeter/install.sh --win2k ASSETS [SESSION]
#                                Windows 2000's logon screen (greeter/win2k-greeter.c) from
#                                w4w extract-win2k's output, in its media's language; SESSION
#                                defaults to win2k-shell
#   greeter/install.sh --classic-logon on [ASSETS] | off
#                                XP's logon with the Welcome screen turned off (the "Log On
#                                to Windows" dialog), for the logon screen and the session's
#                                startup, log off and lock screens; after XP's was installed.
#                                The greeter changes after LightDM's restart, the session's
#                                screens with the next logon
#   greeter/install.sh --keep ...
#                                before any of the above: copy the files, and leave the
#                                screen LightDM shows and its default session as they are
#                                (the settings tool's updates and new shells; the screen is
#                                chosen in its window). Without win4wine's LightDM
#                                configuration, only the files
#   greeter/install.sh --remove  go back to the greeter LightDM used before
#   greeter/install.sh --update  replace the Python greeter an earlier version (before 0.18)
#                                installed with the C one, with the files it has already
# With any of them the session can also lock the screen (/etc/pam.d/win4wine-lock).
# Restart LightDM afterwards. Without the XP files the greeter starts lightdm-gtk-greeter.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
share=/usr/local/share/win4wine/greeter
seat=/etc/lightdm/lightdm.conf.d/95-xp-greeter.conf
last_picture=/usr/local/libexec/win4wine-last-picture
stopping=/etc/systemd/system/lightdm.service.d/win4wine.conf
kept=
sudo() { if [[ $EUID -eq 0 ]]; then "$@"; else command sudo "$@"; fi; }
# The lock screens' PAM service: Debian's common-auth, or the system-auth of
# Arch Linux and Fedora.
install_lock_pam() {
    if [[ -e /etc/pam.d/common-auth ]]; then
        sudo install -Dm644 "$root/greeter/win4wine-lock.pam" /etc/pam.d/win4wine-lock
    else
        sed -e 's/^@include common-auth$/auth include system-auth/' \
            -e 's/^@include common-account$/account include system-auth/' "$root/greeter/win4wine-lock.pam" |
            sudo install -Dm644 /dev/stdin /etc/pam.d/win4wine-lock
    fi
}
keep=no
if [[ ${1:-} == --keep ]]; then
    keep=yes
    shift
fi
# use_greeter SHELL SESSION: LightDM shows SHELL's screen, whose users without a
# last session of that shell get SESSION. LightDM reads its configuration only
# when it starts, but the greeter's desktop file and login-session each time: so
# the settings tool (session/setup-root.c login-screen) changes them for the next login.
# With --keep the screen and the session stay the present ones; SHELL's own
# desktop file, which says that its screen is installed, is there already.
use_greeter() {
    # The program of LightDM's settings below is every shell's: a new version, where they name it.
    if [[ $keep != no && -x $root/.local/bridge/last-picture ]] && grep -qsF "$last_picture" "$seat"; then
        sudo install -Dm755 "$root/.local/bridge/last-picture" "$last_picture"
    fi
    if [[ $keep == yes ]]; then
        [[ -e $seat ]] || { kept='no LightDM configuration of win4wine'; return 0; }
        local shown=/usr/share/xgreeters/win4wine-greeter.desktop
        if [[ -e $shown ]] && grep -qx 'greeter-session=win4wine-greeter' "$seat"; then
            # A LightDM started before v0.21 may read SHELL's own file: the same as the others.
            sudo install -Dm644 "$shown" "/usr/share/xgreeters/$1-greeter.desktop"
            kept='LightDM shows the same screen as before'
            return 0
        fi
        # From before v0.21: the same screen and session under the fixed name.
        local old session
        old=$(sed -n 's/^greeter-session=\(xp\|win7\|win2k\|reactos\)-greeter$/\1/p' "$seat" | head -n 1)
        session=$(sed -n 's/^user-session=//p' "$seat" | head -n 1)
        if [[ -n $old && -x /usr/local/libexec/win4wine-$old-greeter ]]; then
            set -- "$old" "${session:-$2}"
            kept='LightDM shows the same screen as before'
        fi
    fi
    sudo install -Dm644 "$root/greeter/$1-greeter.desktop" /usr/share/xgreeters/win4wine-greeter.desktop
    # A LightDM started before v0.21 reads the file of one of the shells' own
    # names until it is restarted: those present say the same meanwhile.
    local name
    for name in xp win7 win2k reactos; do
        [[ ! -e /usr/share/xgreeters/$name-greeter.desktop ]] ||
            sudo install -Dm644 "$root/greeter/$1-greeter.desktop" "/usr/share/xgreeters/$name-greeter.desktop"
    done
    printf '%s\n' "$2" | sudo install -Dm644 /dev/stdin /etc/win4wine/login-session
    printf '[Seat:*]\ngreeter-session=win4wine-greeter\nuser-session=%s\n' "$2" | sudo install -Dm644 /dev/stdin "$seat"
    # The boot and shutdown screens, if they are there, are that shell's too (boot/install.sh).
    [[ ! -x $root/.local/bridge/win4wine-setup-root ]] || sudo "$root/.local/bridge/win4wine-setup-root" boot-screen >/dev/null || true
    install_last_picture
}
# The session's last picture stays until the next screen draws, in place of the text
# console (greeter/last-picture.c): LightDM's settings for it, and at shutdown systemd's.
install_last_picture() {
    [[ -x $root/.local/bridge/last-picture ]] || return 0   # built by an earlier version
    sudo install -Dm755 "$root/.local/bridge/last-picture" "$last_picture"
    # The X server starts with what is on the screen, unless the user has a command of their own.
    grep -qsE '^[[:space:]]*xserver-command=' /etc/lightdm/lightdm.conf $(find /etc/lightdm/lightdm.conf.d /usr/share/lightdm/lightdm.conf.d -name '*.conf' ! -path "$seat" 2>/dev/null) ||
        printf 'xserver-command=%s --x-server -background none\n' "$last_picture" | sudo tee -a "$seat" >/dev/null
    printf '%s\n' "display-setup-script=$last_picture --display" "session-setup-script=$last_picture --session" \
        "session-cleanup-script=$last_picture" "display-stopped-script=$last_picture --stopped" |
        sudo tee -a "$seat" >/dev/null
    [[ -d /run/systemd/system ]] || return 0
    printf '[Service]\nExecStartPre=-%s --starting\nExecStop=-%s\n' "$last_picture" "$last_picture" | sudo install -Dm644 /dev/stdin "$stopping"
    sudo systemctl daemon-reload || true
}
# XP's "Windows is starting up..." between the boot screen and the logon screen (greeter/starting-up.h).
install_starting_up() {
    local bin=$root/.local/bridge size work
    size=$(tr , x </sys/class/graphics/fb0/virtual_size 2>/dev/null) || size=
    work=$(mktemp -d)
    if [[ -x $bin/w2k-splash ]] && "$bin/w2k-splash" starting-up "$assets" "$work/classic"; then
        sudo install -Dm644 "$work/classic" "$share/starting-up-classic"
    fi
    if [[ -n $size ]] && "$bin/xp-splash" starting-up "$assets" "$size" "$work/welcome"; then
        sudo install -Dm644 "$work/welcome" "$share/starting-up-welcome"
    fi
    rm -rf "$work"
}
# Windows 2000's. LANG: of its media.
install_starting_up_win2k() {
    local work
    work=$(mktemp -d)
    if [[ -x $root/.local/bridge/w2k-splash ]] && "$root/.local/bridge/w2k-splash" starting-up "$assets" "$work/win2k" "$1"; then
        sudo install -Dm644 "$work/win2k" "$share/starting-up-win2k"
    fi
    rm -rf "$work"
}
# Windows 7's "Please wait...", for the screen's present size.
install_starting_up_win7() {
    local size work
    size=$(tr , x </sys/class/graphics/fb0/virtual_size 2>/dev/null) || return 0
    [[ -n $size && -x $root/.local/bridge/w7-splash ]] || return 0
    work=$(mktemp -d)
    if "$root/.local/bridge/w7-splash" starting-up "$assets" "$size" "$work/win7"; then
        sudo install -Dm644 "$work/win7" "$share/starting-up-win7"
    fi
    rm -rf "$work"
}
# installed WHAT SETTINGS: the last line.
installed() {
    if [[ -n $kept ]]; then
        printf 'Installed the files of %s (%s). Settings: %s\n' "$1" "$kept" "$2"
    else
        printf 'Installed %s as %s. Settings: %s\n' "$1" "$seat" "$2"
    fi
}
# set_flag KEY true|false: a flag of XP's greeter configuration.
set_flag() {
    local config=${3:-/etc/win4wine/greeter.json} text
    text=$(cat "$config")
    if grep -q "\"$1\"" <<<"$text"; then
        text=$(sed -E "s/\"$1\"[[:space:]]*:[[:space:]]*(true|false)/\"$1\": $2/" <<<"$text")
    else
        text=$(sed "0,/{/s//{\"$1\": $2, /" <<<"$text")
    fi
    printf '%s\n' "$text" | sudo install -Dm644 /dev/stdin "$config"
}
# The classic logon screen is Windows 2000's program (greeter/win2k-greeter.c),
# which xp-greeter runs beside itself.
install_classic_greeter() {
    [[ -x $root/.local/bridge/win2k-greeter ]] ||
        { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/win2k-greeter" >&2; exit 1; }
    sudo install -Dm755 "$root/.local/bridge/win2k-greeter" /usr/local/libexec/win4wine-xp-classic-greeter
}
# XP's exclamation, asterisk and critical stop, from the user's files, for the classic logon's message boxes.
copy_sounds() {
    local from=${1:-$assets} name
    for name in 'Windows XP Exclamation.wav' 'Windows XP Error.wav' 'Windows XP Critical Stop.wav'; do
        [[ ! -f $from/media/$name ]] || sudo install -Dm644 "$from/media/$name" "$share/assets/media/$name"
    done
}
# What the classic logon draws with and an install by an earlier version may not
# have (a Japanese one had no Tahoma); all from the user's files.
copy_classic_files() {
    local f
    for f in fonts/{tahoma,tahomabd,trebucbd}.ttf themes/Luna/luna.msstyles resources/user32.dll; do
        [[ -f $share/assets/$f || ! -f $1/$f ]] || sudo install -Dm644 "$1/$f" "$share/assets/$f"
    done
    copy_sounds "$1"
}
if [[ ${1:-} == --classic-logon ]]; then
    case ${2:-} in
        on)
            [[ ! -f /etc/win4wine/greeter.json || -z ${3:-} ]] || copy_classic_files "$3"
            [[ -f /etc/win4wine/greeter.json && -f $share/assets/fonts/tahoma.ttf &&
                -f $share/assets/fonts/tahomabd.ttf ]] ||
                { printf 'Install XP'\''s logon screen first: greeter/install.sh ASSETS\n' >&2; exit 1; }
            # An install by an earlier version has neither program.
            [[ -x $root/.local/bridge/xp-greeter ]] ||
                { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/xp-greeter" >&2; exit 1; }
            sudo install -Dm755 "$root/.local/bridge/xp-greeter" /usr/local/libexec/win4wine-xp-greeter
            install_classic_greeter
            set_flag classic_logon true
            printf 'Classic logon is on. Restart LightDM and log in again.\n' ;;
        off)
            [[ ! -f /etc/win4wine/greeter.json ]] || set_flag classic_logon false
            printf 'Classic logon is off. Restart LightDM and log in again.\n' ;;
        *) printf 'Usage: greeter/install.sh --classic-logon on [ASSETS] | off\n' >&2; exit 2 ;;
    esac
    exit 0
fi
# Whether the classic logon and lock of XP and the logon screen of Windows 2000 want Ctrl+Alt+Delete
# first: one setting, in the configuration of each that is installed.
if [[ ${1:-} == --ctrl-alt-del ]]; then
    case ${2:-} in
        on) flag=true ;;
        off) flag=false ;;
        *) printf 'Usage: greeter/install.sh --ctrl-alt-del on|off\n' >&2; exit 2 ;;
    esac
    [[ -f /etc/win4wine/greeter.json || -f /etc/win4wine/win2k-greeter.json ]] ||
        { printf 'Install the logon screen of XP or Windows 2000 first: greeter/install.sh ASSETS\n' >&2; exit 1; }
    for config in /etc/win4wine/{greeter,win2k-greeter}.json; do
        [[ ! -f $config ]] || set_flag ctrl_alt_del "$flag" "$config"
    done
    printf 'Ctrl+Alt+Delete before the classic logon and unlock is %s.\n' "$2"
    exit 0
fi
if [[ ${1:-} == --remove ]]; then
    sudo rm -f "$seat" /etc/pam.d/win4wine-lock /etc/win4wine/login-session /usr/share/xgreeters/win4wine-greeter.desktop
    sudo rm -f "$stopping" "$share"/starting-up-{classic,welcome,win2k,win7}
    if [[ -x $last_picture ]] && pgrep -x lightdm >/dev/null; then
        # The running LightDM has read its settings: its next X server starts with this command still.
        printf '#!/bin/sh\n# Left by greeter/install.sh --remove for the LightDM that ran then; not needed after a restart.\n[ "$1" = --x-server ] || exit 0\nshift\nexec X "$@"\n' |
            sudo install -Dm755 /dev/stdin "$last_picture"
    else
        sudo rm -f "$last_picture"
    fi
    sudo rmdir "${stopping%/*}" 2>/dev/null || true
    [[ ! -d /run/systemd/system ]] || sudo systemctl daemon-reload || true
    printf 'Removed %s; LightDM uses its previous greeter after a restart.\n' "$seat"
    exit 0
fi
if [[ ${1:-} == --update ]]; then
    # scripts/setup.sh runs this every time: LightDM may show a greeter of another
    # shell than the one set up now. The C greeters read the same copied files.
    [[ -d $share/code ]] || exit 0
    for name in xp reactos win7 win2k; do
        desktop=/usr/share/xgreeters/$name-greeter.desktop
        grep -q "^Exec=$share/code/" "$desktop" 2>/dev/null || continue
        [[ -x $root/.local/bridge/$name-greeter ]] ||
            { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/$name-greeter" >&2; exit 1; }
        sudo install -Dm755 "$root/.local/bridge/$name-greeter" "/usr/local/libexec/win4wine-$name-greeter"
        sudo install -Dm644 "$root/greeter/$name-greeter.desktop" "$desktop"
        printf 'Updated %s to the C greeter\n' "$desktop"
    done
    # The lock screens of all the shells check the password with it now.
    install_lock_pam
    sudo rm -rf "$share/code"
    exit 0
fi
if [[ ${1:-} == --win7 ]]; then
    assets=${2:?Usage: greeter/install.sh --win7 ASSETS [SESSION]}
    ui=$("$("$root/w4w/build.sh" --path)" json-get "$assets/media.json" ui_language)
    for f in system32/authui.dll "system32/$ui/authui.dll.mui" system32/imageres.dll branding/basebrd.dll pictures/user.bmp; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with w4w extract-win7\n' "$assets/$f" >&2; exit 1; }
    done
    [[ -x $root/.local/bridge/win7-greeter ]] ||
        { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/win7-greeter" >&2; exit 1; }
    sudo rm -rf "$share/win7"
    sudo install -d -m755 "$share/win7/$ui" "$share/win7/fonts"
    # The greeter itself, where LightDM's user can run it; an earlier version's scripts go.
    sudo install -Dm755 "$root/.local/bridge/win7-greeter" /usr/local/libexec/win4wine-win7-greeter
    sudo rm -rf "$share/code"
    # The session's lock screen checks the password with this.
    install_lock_pam
    sudo install -m644 "$assets"/system32/{authui,imageres}.dll "$assets/branding/basebrd.dll" "$assets/pictures/user.bmp" \
        "$share/win7/"
    sudo install -m644 "$assets/system32/$ui/authui.dll.mui" "$share/win7/$ui/"
    # The session's Welcome and log-off screens (greeter/w7-splash.c); extracted since EXTRACT_VERSION 5
    for f in winlogon.exe.mui wininit.exe.mui; do
        [[ ! -f $assets/system32/$ui/$f ]] || sudo install -m644 "$assets/system32/$ui/$f" "$share/win7/$ui/"
    done
    sudo install -m644 "$assets"/fonts/* "$share/win7/fonts/"
    printf '{"assets": "%s/win7", "fallback": "lightdm-gtk-greeter"}\n' "$share" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/win7-greeter.json
    sudo install -Dm644 "$root/greeter/win7-greeter.desktop" /usr/share/xgreeters/win7-greeter.desktop
    use_greeter win7 "${3:-windows7-shell}"
    install_starting_up_win7
    installed 'the Windows 7 logon screen' /etc/win4wine/win7-greeter.json
    exit 0
fi
if [[ ${1:-} == --win2k ]]; then
    assets=${2:?Usage: greeter/install.sh --win2k ASSETS [SESSION]}
    lang=$("$("$root/w4w/build.sh" --path)" json-get "$assets/media.json" lang en)
    fonts=(fonts/tahoma.ttf fonts/tahomabd.ttf)
    [[ $lang != ja ]] || fonts+=(fonts/msgothic.ttc)
    for f in system32/msgina.dll system32/winlogon.exe "${fonts[@]}"; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with w4w extract-win2k\n' "$assets/$f" >&2; exit 1; }
    done
    [[ -x $root/.local/bridge/win2k-greeter ]] ||
        { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/win2k-greeter" >&2; exit 1; }
    sudo rm -rf "$share/win2k"
    sudo install -d -m755 "$share/win2k/system32" "$share/win2k/fonts"
    # The greeter itself, where LightDM's user can run it.
    sudo install -Dm755 "$root/.local/bridge/win2k-greeter" /usr/local/libexec/win4wine-win2k-greeter
    sudo rm -rf "$share/code"
    install_lock_pam
    # msgina's dialogs and winlogon's status lines.
    sudo install -m644 "$assets"/system32/{msgina.dll,winlogon.exe} "$share/win2k/system32/"
    for f in "${fonts[@]}"; do sudo install -m644 "$assets/$f" "$share/win2k/fonts/"; done
    # The warning icon of the message boxes.
    [[ ! -f $assets/resources/user32.dll ]] ||
        sudo install -Dm644 "$assets/resources/user32.dll" "$share/win2k/resources/user32.dll"
    # "ctrl_alt_del": true shows "Press Ctrl-Alt-Delete to begin" first: as chosen for XP, or before.
    cad=false
    for config in /etc/win4wine/{greeter,win2k-greeter}.json; do
        [[ -f $config ]] || continue
        ! grep -Eq '"ctrl_alt_del"[[:space:]]*:[[:space:]]*true' "$config" || cad=true
        break
    done
    printf '{"assets": "%s/win2k", "lang": "%s", "ctrl_alt_del": %s, "fallback": "lightdm-gtk-greeter"}\n' \
        "$share" "$lang" "$cad" | sudo install -Dm644 /dev/stdin /etc/win4wine/win2k-greeter.json
    sudo install -Dm644 "$root/greeter/win2k-greeter.desktop" /usr/share/xgreeters/win2k-greeter.desktop
    install_starting_up_win2k "$lang"
    use_greeter win2k "${3:-win2k-shell}"
    installed 'the Windows 2000 logon screen' /etc/win4wine/win2k-greeter.json
    exit 0
fi
if [[ ${1:-} == --reactos ]]; then
    assets=${2:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    lang=${3:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    for f in system32/msgina.dll wallpaper/Nebula.bmp fonts/tahoma.ttf fonts/tahomabd.ttf fonts/DroidSansFallback.ttf; do
        [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with w4w extract-reactos\n' "$assets/$f" >&2; exit 1; }
    done
    [[ -x $root/.local/bridge/reactos-greeter ]] ||
        { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/reactos-greeter" >&2; exit 1; }
    sudo install -d -m755 "$share/reactos/system32" "$share/reactos/wallpaper" "$share/reactos/fonts"
    # The greeter itself, where LightDM's user can run it; an earlier version's scripts go.
    sudo install -Dm755 "$root/.local/bridge/reactos-greeter" /usr/local/libexec/win4wine-reactos-greeter
    sudo rm -rf "$share/code"
    install_lock_pam
    sudo install -m644 "$assets/system32/msgina.dll" "$share/reactos/system32/"
    sudo install -m644 "$assets/wallpaper/Nebula.bmp" "$share/reactos/wallpaper/"
    sudo install -m644 "$assets"/fonts/{tahoma.ttf,tahomabd.ttf,DroidSansFallback.ttf} "$share/reactos/fonts/"
    printf '{"assets": "%s/reactos", "lang": "%s", "fallback": "lightdm-gtk-greeter"}\n' "$share" "$lang" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/reactos-greeter.json
    sudo install -Dm644 "$root/greeter/reactos-greeter.desktop" /usr/share/xgreeters/reactos-greeter.desktop
    use_greeter reactos "${4:-reactos-shell}"
    installed 'the ReactOS logon screen' /etc/win4wine/reactos-greeter.json
    exit 0
fi
assets=${1:?Usage: greeter/install.sh ASSETS | --reactos ASSETS LANG | --remove}
for f in system32/logonui.exe system32/msgina.dll system32/winlogon.exe fonts/msgothic.ttc; do
    [[ -f $assets/$f ]] || { printf 'Missing %s: extract again with w4w extract\n' "$assets/$f" >&2; exit 1; }
done
# LightDM runs the greeter as its own user, which cannot read a private home or checkout.
[[ -x $root/.local/bridge/xp-greeter ]] ||
    { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/xp-greeter" >&2; exit 1; }
sudo install -d -m755 "$share/assets/system32" "$share/assets/fonts" "$share/assets/pictures" \
    "$share/assets/themes/Luna"
# The greeter itself, where LightDM's user can run it; an earlier version's scripts go.
sudo install -Dm755 "$root/.local/bridge/xp-greeter" /usr/local/libexec/win4wine-xp-greeter
install_classic_greeter
sudo rm -rf "$share/code"
# The classic logon's message boxes sound as XP's do.
copy_sounds
# The session's lock screen (greeter/xp-lock.c) checks the password with this.
install_lock_pam
sudo install -m644 "$assets"/system32/{logonui.exe,msgina.dll,winlogon.exe} "$share/assets/system32/"
fonts=(fonts/msgothic.ttc fonts/arial.ttf)
if [[ $("$("$root/w4w/build.sh" --path)" media "$assets") != ja ]]; then
    # Western XP draws the screen in Arial, Tahoma and Franklin Gothic Medium with
    # their own bold and italic faces, its dialog in Microsoft Sans Serif.
    fonts+=(fonts/{arialbd,arialbi,ariali,tahoma,tahomabd,framd,framdit,micross}.ttf)
else
    # The classic logon's dialogs are drawn in Tahoma.
    fonts+=(fonts/{tahoma,tahomabd}.ttf)
fi
# Luna's caption font, for the classic logon's window frames, and the warning icon of its messages.
fonts+=(fonts/trebucbd.ttf)
[[ ! -f $assets/resources/user32.dll ]] || sudo install -Dm644 "$assets/resources/user32.dll" "$share/assets/resources/user32.dll"
# Only this media's fonts (another language's may be left from an earlier install).
sudo find "$share/assets/fonts" -maxdepth 1 -type f -delete
for f in "${fonts[@]}" themes/Luna/luna.msstyles; do
    [[ ! -f $assets/$f ]] || sudo install -m644 "$assets/$f" "$share/assets/$f"
done
shopt -s nullglob
pictures=("$assets"/pictures/*.bmp)
[[ ${#pictures[@]} -eq 0 ]] || sudo install -m644 "${pictures[@]}" "$share/assets/pictures/"
# Where XP's User Accounts puts the pictures the Welcome screen shows: each user writes their own.
sudo install -d -m1777 /var/lib/win4wine/pictures
if [[ ! -f /etc/win4wine/greeter.json ]]; then
    printf '{"assets": "%s/assets", "fallback": "lightdm-gtk-greeter"}\n' "$share" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/greeter.json
fi
# XP's cursors as an X cursor theme, for the greeter, Wine and Linux applications in the session.
if [[ -f $assets/resources/user32.dll ]]; then
    theme=$(mktemp -d)
    "$root/.local/bridge/cursor-theme" "$assets/resources/user32.dll" "$theme/win4wine-xp"
    sudo rm -rf /usr/share/icons/win4wine-xp
    sudo cp -r "$theme/win4wine-xp" /usr/share/icons/
    sudo chmod -R a+rX /usr/share/icons/win4wine-xp
    rm -rf "$theme"
else
    printf 'No resources/user32.dll in %s: XP cursors are not installed (extract again)\n' "$assets" >&2
fi
sudo install -Dm644 "$root/greeter/xp-greeter.desktop" /usr/share/xgreeters/xp-greeter.desktop
# The Welcome screen has no session menu: users without a last session get the XP shell.
use_greeter xp "${2:-xp-shell}"
install_starting_up
installed 'the XP Welcome screen' /etc/win4wine/greeter.json
