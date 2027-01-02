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
#   greeter/install.sh --keep ...
#                                before any of the above: copy the files, and leave the
#                                screen LightDM shows and its default session as they are
#                                (the settings tool's updates and new shells; the screen is
#                                chosen in its window). Without win4wine's LightDM
#                                configuration, only the files
#   greeter/install.sh --remove  go back to the greeter LightDM used before
#   greeter/install.sh --update  replace the Python greeter an earlier version (before 0.18)
#                                installed with the C one, with the files it has already
#   greeter/install.sh --renew [SHELL]
#                                the programs, files, cursors and settings of all installed
#                                logon screens but SHELL's (xp, win7, win2k or reactos), from
#                                the files in .local. LightDM's configuration and the screen it
#                                shows stay. A screen whose files are not there stays as it is,
#                                and is named
# With any of them the session can also lock the screen (/etc/pam.d/win4wine-lock).
# Restart LightDM afterwards. Without the XP files the greeter starts lightdm-gtk-greeter.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
share=/usr/local/share/win4wine/greeter
seat=/etc/lightdm/lightdm.conf.d/95-xp-greeter.conf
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
case ${1:-} in
    --keep) keep=yes; shift ;;
    --files) keep=files; shift ;;   # only for --renew
esac
# missing FILE COMMAND: $assets lacks FILE, which COMMAND extracts. --renew knows this by the status.
missing() {
    printf 'Missing %s: extract again with w4w %s\n' "$assets/$1" "$2" >&2
    exit 3
}
# use_greeter SHELL SESSION: LightDM shows SHELL's screen, whose users without a
# last session of that shell get SESSION. LightDM reads its configuration only
# when it starts, but the greeter's desktop file and login-session each time: so
# the settings tool (session/setup-root.c login-screen) changes them for the next login.
# With --keep the screen and the session stay the present ones; SHELL's own
# desktop file, which says that its screen is installed, is there already.
# With --files LightDM's configuration stays too, whatever it is.
use_greeter() {
    if [[ $keep == files ]]; then
        local shown=/usr/share/xgreeters/win4wine-greeter.desktop
        kept='LightDM shows the same screen as before'
        # As below, for a LightDM started before v0.21.
        [[ ! -e $shown ]] || sudo install -Dm644 "$shown" "/usr/share/xgreeters/$1-greeter.desktop"
        return 0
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
}
# installed WHAT SETTINGS: the last line.
installed() {
    if [[ -n $kept ]]; then
        printf 'Installed the files of %s (%s). Settings: %s\n' "$1" "$kept" "$2"
    else
        printf 'Installed %s as %s. Settings: %s\n' "$1" "$seat" "$2"
    fi
}
# install_cursors NAME ARGUMENTS...: the cursor theme win4wine-NAME that
# cursor-theme makes from ARGUMENTS ("THEME" is its folder)
install_cursors() {
    local name=win4wine-$1 theme
    shift
    theme=$(mktemp -d)
    "$root/.local/bridge/cursor-theme" "${@/#THEME/$theme/$name}"
    sudo rm -rf "/usr/share/icons/$name"
    sudo cp -r "$theme/$name" /usr/share/icons/
    sudo chmod -R a+rX "/usr/share/icons/$name"
    rm -rf "$theme"
}
if [[ ${1:-} == --remove ]]; then
    sudo rm -f "$seat" /etc/pam.d/win4wine-lock /etc/win4wine/login-session /usr/share/xgreeters/win4wine-greeter.desktop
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
if [[ ${1:-} == --renew ]]; then
    # After --remove only files are left, which nothing shows.
    [[ -e $seat || -e /etc/pam.d/win4wine-lock ]] || exit 0
    for name in xp win7 win2k reactos; do
        [[ $name != "${2:-}" && -x /usr/local/libexec/win4wine-$name-greeter ]] || continue
        assets=$root/.local/assets-$name config=/etc/win4wine/$name-greeter.json media=' --media PATH'
        case $name in
            xp) title='Windows XP' assets=$root/.local/assets config=/etc/win4wine/greeter.json arguments=("$assets") ;;
            win7) title='Windows 7' arguments=(--win7 "$assets") ;;
            win2k) title='Windows 2000' arguments=(--win2k "$assets") ;;
            reactos) title=ReactOS media= arguments=(--reactos "$assets") ;;
        esac
        [[ -f $config ]] || continue
        # ReactOS's language is not in its files.
        [[ $name != reactos ]] || arguments+=("$("$("$root/w4w/build.sh" --path)" json-get "$config" lang en)")
        status=3
        if [[ -f $assets/manifest.json ]]; then
            status=0
            "$root/greeter/install.sh" --files "${arguments[@]}" || status=$?
        fi
        if [[ $status == 3 ]]; then
            printf '*** The logon screen of %s stays as it was: its files must be extracted again. To renew it:\n' "$title"
            printf '    scripts/setup.sh --shell %s%s --greeter-keep\n' "$name" "$media"
            continue
        fi
        [[ $status == 0 ]] || exit "$status"
        # The cursors, which the logon screen has too; XP's came with the files.
        case $name in
            win7) [[ ! -f $assets/cursors/user32.dll ]] ||
                install_cursors win7 --win7 "$assets/cursors/user32.dll" "$assets/cursors" THEME ;;
            win2k | reactos) [[ ! -f $assets/resources/user32.dll ]] ||
                install_cursors "$name" "$assets/resources/user32.dll" THEME --reactos ;;
        esac
    done
    exit 0
fi
if [[ ${1:-} == --win7 ]]; then
    assets=${2:?Usage: greeter/install.sh --win7 ASSETS [SESSION]}
    ui=$("$("$root/w4w/build.sh" --path)" json-get "$assets/media.json" ui_language) || missing media.json extract-win7
    for f in system32/authui.dll "system32/$ui/authui.dll.mui" system32/imageres.dll branding/basebrd.dll pictures/user.bmp; do
        [[ -f $assets/$f ]] || missing "$f" extract-win7
    done
    compgen -G "$assets/fonts/*" >/dev/null || missing fonts extract-win7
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
    installed 'the Windows 7 logon screen' /etc/win4wine/win7-greeter.json
    exit 0
fi
if [[ ${1:-} == --win2k ]]; then
    assets=${2:?Usage: greeter/install.sh --win2k ASSETS [SESSION]}
    lang=$("$("$root/w4w/build.sh" --path)" json-get "$assets/media.json" lang en) || missing media.json extract-win2k
    fonts=(fonts/tahoma.ttf fonts/tahomabd.ttf)
    [[ $lang != ja ]] || fonts+=(fonts/msgothic.ttc)
    for f in system32/msgina.dll system32/winlogon.exe "${fonts[@]}"; do
        [[ -f $assets/$f ]] || missing "$f" extract-win2k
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
    # "ctrl_alt_del": true shows "Press Ctrl-Alt-Delete to begin" first. What was chosen stays.
    cad=false
    ! grep -Eqs '"ctrl_alt_del"[[:space:]]*:[[:space:]]*true' /etc/win4wine/win2k-greeter.json || cad=true
    printf '{"assets": "%s/win2k", "lang": "%s", "ctrl_alt_del": %s, "fallback": "lightdm-gtk-greeter"}\n' \
        "$share" "$lang" "$cad" | sudo install -Dm644 /dev/stdin /etc/win4wine/win2k-greeter.json
    sudo install -Dm644 "$root/greeter/win2k-greeter.desktop" /usr/share/xgreeters/win2k-greeter.desktop
    use_greeter win2k "${3:-win2k-shell}"
    installed 'the Windows 2000 logon screen' /etc/win4wine/win2k-greeter.json
    exit 0
fi
if [[ ${1:-} == --reactos ]]; then
    assets=${2:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    lang=${3:?Usage: greeter/install.sh --reactos ASSETS LANG [SESSION]}
    for f in system32/msgina.dll wallpaper/Nebula.bmp fonts/tahoma.ttf fonts/tahomabd.ttf fonts/DroidSansFallback.ttf; do
        [[ -f $assets/$f ]] || missing "$f" extract-reactos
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
    [[ -f $assets/$f ]] || missing "$f" extract
done
# LightDM runs the greeter as its own user, which cannot read a private home or checkout.
[[ -x $root/.local/bridge/xp-greeter ]] ||
    { printf '%s is not built: run bridge-wm/build.sh first\n' "$root/.local/bridge/xp-greeter" >&2; exit 1; }
sudo install -d -m755 "$share/assets/system32" "$share/assets/fonts" "$share/assets/pictures" \
    "$share/assets/themes/Luna"
# The greeter itself, where LightDM's user can run it; an earlier version's scripts go.
sudo install -Dm755 "$root/.local/bridge/xp-greeter" /usr/local/libexec/win4wine-xp-greeter
sudo rm -rf "$share/code"
# The session's lock screen (greeter/xp-lock.c) checks the password with this.
install_lock_pam
sudo install -m644 "$assets"/system32/{logonui.exe,msgina.dll,winlogon.exe} "$share/assets/system32/"
fonts=(fonts/msgothic.ttc fonts/arial.ttf)
if [[ $("$("$root/w4w/build.sh" --path)" media "$assets") != ja ]]; then
    # Western XP draws the screen in Arial, Tahoma and Franklin Gothic Medium with
    # their own bold and italic faces, its dialog in Microsoft Sans Serif.
    fonts+=(fonts/{arialbd,arialbi,ariali,tahoma,tahomabd,framd,framdit,micross}.ttf)
fi
# Only this media's fonts (another language's may be left from an earlier install).
sudo find "$share/assets/fonts" -maxdepth 1 -type f -delete
for f in "${fonts[@]}" themes/Luna/luna.msstyles; do
    [[ ! -f $assets/$f ]] || sudo install -m644 "$assets/$f" "$share/assets/$f"
done
shopt -s nullglob
pictures=("$assets"/pictures/*.bmp)
[[ ${#pictures[@]} -eq 0 ]] || sudo install -m644 "${pictures[@]}" "$share/assets/pictures/"
if [[ ! -f /etc/win4wine/greeter.json ]]; then
    printf '{"assets": "%s/assets", "fallback": "lightdm-gtk-greeter"}\n' "$share" |
        sudo install -Dm644 /dev/stdin /etc/win4wine/greeter.json
fi
# XP's cursors as an X cursor theme, for the greeter, Wine and Linux applications in the session.
if [[ -f $assets/resources/user32.dll ]]; then
    install_cursors xp "$assets/resources/user32.dll" THEME
else
    printf 'No resources/user32.dll in %s: XP cursors are not installed (extract again)\n' "$assets" >&2
fi
sudo install -Dm644 "$root/greeter/xp-greeter.desktop" /usr/share/xgreeters/xp-greeter.desktop
# The Welcome screen has no session menu: users without a last session get the XP shell.
use_greeter xp "${2:-xp-shell}"
installed 'the XP Welcome screen' /etc/win4wine/greeter.json
