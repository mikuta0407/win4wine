#!/bin/bash
# The Dockerfile's entry point: a win4wine session on an X server that VNC shows.
#
#   desktop.sh [reactos | xp | win7 | win2k]
#
# It does what scripts/setup.sh does for the shell after the builds: extracts
# the files, creates the shell's prefix and writes the session's settings, all
# in the home folder (a volume), where a later start finds them. The sessions
# run in the prefix that all shells share, which the supervisor makes from the
# shell's own (w4w shared). A log off or Turn Off Computer ends the container.
#
# Environment:
#   MEDIA         the ISO of the xp, win7 and win2k shells, or the folder where
#                 the host has it mounted (default: /media.iso)
#   GEOMETRY      the screen's size (default: 1280x800); noVNC's settings can
#                 also resize it to the browser's window
#   VNC_PASSWORD  asked for by noVNC and VNC viewers (default: none). VNC uses
#                 its first 8 characters
#   SHELL_LANG    ja or en: the ReactOS shell's language (default: en), for a new prefix
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
w4w=$root/.local/bin/w4w
wine=$root/.local/wine-install/bin/wine
shell=${1:-reactos}
media=${MEDIA:-/media.iso}
data=$HOME/win4wine
assets=$data/assets-$shell
prefix=$data/shells/$shell  # the template of its part in the shared one
shared=$data/shared
log=$data/prefix-$shell.log
say() { printf '>>> %s\n' "$*"; }
fail() { printf '%s\n' "$*" >&2; exit 1; }
case $shell in
    reactos) made=reactos-shell.json ;;
    xp) made=xp-shell.json ;;
    win7) made=win7-shell.json ;;
    win2k) made=win2k-shell.json ;;
    *) fail "The shell is reactos, xp, win7 or win2k, not $shell" ;;
esac
[[ -w $HOME ]] || fail "$HOME is not writable for user $(id -u)"
mkdir -p "$data/tmp"
export TMPDIR=$data/tmp

need_media() {
    [[ -r $media ]] || fail "The $shell files need the ISO: add -v /path/to/your.iso:$media:ro to docker run"
}
# Whether the volume has all the files that this version wants (as scripts/setup.sh
# checks). XP's additions go into the extraction that is there. XP's other
# wallpapers and the help files of XP's and 2000's dialogs are only added when
# the ISO is there.
extracted() {
    [[ -f $assets/manifest.json ]] || return 1
    local have wanted added
    case $shell in
        reactos) "$w4w" extract-reactos "$assets" --missing ;;
        xp)
            read -r -a added <<< "$("$w4w" extract --missing "$assets")"
            ((${#added[@]})) || return 0
            [[ -r $media || ! ${added[*]} =~ ^(web/wallpaper|help|web/wallpaper help)$ ]] || return 0
            need_media
            say "Adding ${added[*]} to the xp files"
            "$w4w" extract "${added[@]/#/--only=}" "$media" "$assets" || fail 'Adding the files failed'
            ;;
        *)
            have=$("$w4w" json-get "$assets/media.json" extract_version 1 2>/dev/null) || have=0
            wanted=$("$w4w" extract-version "$shell")
            [[ $have == "$wanted" || ( $shell/$have/$wanted == win2k/49/50 && ! -r $media ) ]]
            ;;
    esac
}
# Extracted beside its place and moved there when it is all there
extract() {
    ! extracted || return 0
    say "Extracting the $shell files"
    rm -rf "$assets.new"
    if [[ $shell == reactos ]]; then
        "$w4w" extract-reactos "$assets.new" --cache "$data/dl"
    else
        need_media
        local command=extract
        [[ $shell == xp ]] || command=extract-$shell
        "$w4w" "$command" "$media" "$assets.new"
    fi
    rm -rf "$assets"
    mv "$assets.new" "$assets"
}
hidden() { xvfb-run -a -s '-screen 0 1280x800x24' "$@"; }
logged() { "$@" >> "$log" 2>&1 || { tail -20 "$log" >&2; fail "Creating the prefix failed: see $log"; }; }
create() {
    # The marker that all of the steps below were done
    [[ ! -f $prefix/.docker-ready ]] || return 0
    say "Creating the $shell prefix (a few minutes)"
    rm -rf "$prefix"
    mkdir -p "${prefix%/*}"
    : > "$log"
    local options=(--home "$HOME" --wine "$wine")
    case $shell in
        reactos) logged hidden "$w4w" reactos create "$assets" "$prefix" "${options[@]}" --lang "$lang" --theme classic ;;
        win7) logged hidden "$w4w" win7 create "$assets" "$prefix" "${options[@]}" --theme basic ;;
        win2k) logged hidden "$w4w" win2k create "$assets" "$prefix" "${options[@]}" --lang "$lang" ;;
        xp)
            logged hidden "$w4w" create "$assets" "$prefix" "${options[@]}"
            WINEPREFIX=$prefix WINE=$wine logged hidden "$w4w" display --theme luna --menu xp
            WINEPREFIX=$prefix "${wine%/*}/wineserver" -w 2>/dev/null || true
            logged "$root/scripts/xp-additions.sh" "$prefix" "$wine"
            ;;
    esac
    WINEPREFIX=$prefix "${wine%/*}/wineserver" -w 2>/dev/null || true
    [[ -f $prefix/$made ]] || fail "Creating the prefix failed: see $log"
    touch "$prefix/.docker-ready"
}
cursors() {
    local theme=$HOME/.local/share/icons/win4wine-$shell
    [[ ! -d $theme ]] || return 0
    mkdir -p "${theme%/*}"
    case $shell in
        win7) "$root/.local/bridge/cursor-theme" --win7 "$assets/cursors/user32.dll" "$assets/cursors" "$theme" ;;
        xp) "$root/.local/bridge/cursor-theme" "$assets/resources/user32.dll" "$theme" ;;
        *) "$root/.local/bridge/cursor-theme" "$assets/resources/user32.dll" "$theme" --reactos ;;
    esac
}

extract
case $shell in
    reactos)
        lang=${SHELL_LANG:-en}
        # A prefix keeps the language that it was made in
        [[ ! -f $prefix/.docker-ready ]] || lang=$("$w4w" json-get "$prefix/$made" lang "$lang")
        ;;
    xp) lang=$("$w4w" media --warn "$assets") ;;
    *) lang=$("$w4w" json-get "$assets/media.json" lang) ;;
esac
case $lang in
    ja) locale=ja_JP.UTF-8 ;;
    de) locale=de_DE.UTF-8 ;;
    *) locale=en_US.UTF-8 ;;
esac
export LANG=$locale
create
cursors
config=$HOME/.config/win4wine/$shell-session.json
if [[ ! -f $config ]]; then
    mkdir -p "${config%/*}"
    # Turn Off Computer has no machine to turn off, only the session to end
    printf '{"prefix": "%s", "template": "%s", "shell": "%s", "cursor_theme": "win4wine-%s", %s}\n' \
        "$shared" "$prefix" "$shell" "$shell" \
        '"shutdown_command": ["true"], "reboot_command": ["true"]' > "$config"
fi
"$w4w" session-config "$config" "$wine" "$shared" "$shell" "$locale"

export DISPLAY=:0 XDG_RUNTIME_DIR=/tmp/runtime-$(id -u)
install -d -m 700 "$XDG_RUNTIME_DIR"
rm -f /tmp/.X0-lock /tmp/.X11-unix/X0  # of a container that was killed
security=(-SecurityTypes None)
if [[ -n ${VNC_PASSWORD:-} ]]; then
    (umask 077; tigervncpasswd -f <<< "$VNC_PASSWORD" > "$XDG_RUNTIME_DIR/vnc-password")
    security=(-SecurityTypes VncAuth -PasswordFile "$XDG_RUNTIME_DIR/vnc-password")
    unset VNC_PASSWORD  # not for the session's programs
fi
# (setsid: Ctrl+C in the terminal is for the session, which needs X to end)
setsid Xtigervnc :0 -geometry "${GEOMETRY:-1280x800}" -depth 24 -rfbport 5900 -AlwaysShared "${security[@]}" \
    > "$data/vnc.log" 2>&1 &
vnc=$!
for _ in {1..50}; do
    [[ ! -S /tmp/.X11-unix/X0 ]] || break
    kill -0 "$vnc" 2>/dev/null || break
    sleep .1
done
[[ -S /tmp/.X11-unix/X0 ]] || { tail -20 "$data/vnc.log" >&2; fail 'The X server did not start'; }
setsid websockify --web /usr/share/novnc 6080 127.0.0.1:5900 > "$data/novnc.log" 2>&1 &
say 'Ready: http://localhost:6080/vnc.html?autoconnect=1&resize=scale (the port that docker run published)'
DBUS_SESSION_BUS_ADDRESS=$(dbus-daemon --session --fork --print-address)
export DBUS_SESSION_BUS_ADDRESS
# docker stop ends the session as a log off does, so that Wine writes its registry
"$root/.local/bridge/supervisor" --config "$config" &
supervisor=$!
trap 'kill -TERM "$supervisor" 2>/dev/null || true' TERM INT
status=0
while kill -0 "$supervisor" 2>/dev/null; do
    status=0
    wait "$supervisor" || status=$?
done
WINEPREFIX=$shared timeout 8 "${wine%/*}/wineserver" -w || true
say 'The session ended'
exit "$status"
