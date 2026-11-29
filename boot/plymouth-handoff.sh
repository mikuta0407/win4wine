#!/bin/bash
# Use the boot-time clock shared by the X11 splash and the shutdown theme.
set -eu
theme=$(sed -n 's/^[[:space:]]*Theme[[:space:]]*=[[:space:]]*//p' /etc/plymouth/plymouthd.conf 2>/dev/null || :)
handoff=/run/win4wine-plymouth-seat0
if [[ ${1:-} == start-power ]]; then
    case ${2:-} in
        plymouth-poweroff.service) mode=shutdown ;;
        plymouth-reboot.service) mode=reboot ;;
        *) exit 2 ;;
    esac
    options=()
    case "$theme" in
        win4wine|win4wine-blackwingcat)
            # Keep the Xorg seat's VT. The shutdown default can switch to
            # tty63 and show its console before the graphical theme starts.
            if read -r active </sys/class/tty/tty0/active &&
                    [[ $active == tty1 || ( $active == tty63 && -f $handoff ) ]]; then
                options=(--tty=/dev/tty1 --graphical-boot)
            fi
            ;;
    esac
    rm -f -- "$handoff"
    exec /usr/bin/plymouthd --mode="$mode" --attach-to-session "${options[@]}"
fi
case "$theme" in
    win4wine|win4wine-blackwingcat) ;;
    *) exit 0 ;;
esac

clear_graphical_console() {
    local active
    read -r active </sys/class/tty/tty0/active || return 0
    # Leave other virtual terminals alone, including a recovery login.
    if [[ $active == tty1 && -c /dev/tty1 ]]; then
        { printf '%b' "${1:-\033[2J\033[3J\033[H\033[?25l}" >/dev/tty1; } 2>/dev/null || true
    fi
}

case ${1:-} in
    display)
        rm -f -- "$handoff"
        clear_graphical_console
        status=win4wine-display-ready
        ;;
    display-stop)
        rm -f -- "$handoff"
        if read -r active </sys/class/tty/tty0/active && [[ $active == tty1 ]]; then
            : >"$handoff"
            if pending=$(systemctl list-jobs --no-legend --plain poweroff.target reboot.target) &&
                    [[ -n $pending ]]; then
                # Prime the fallback VT while Xorg still owns the scanout.
                # Matching ink triggers deferred fbcon without visible text.
                clear_graphical_console '\033]P43a6ea5\033[34;44m\033[2J\033[3J\033[Hx\033[H\033[?25l\033[39m'
                exit 0
            fi
        fi
        clear_graphical_console
        exit 0
        ;;
    x11)
        if grep -qs '^greeter-session=win2k-greeter$' /etc/lightdm/lightdm.conf.d/95-xp-greeter.conf; then
            /usr/bin/xsetroot -solid rgb:3a/6e/a5 || true
        fi
        exit 0
        ;;
    *)
        read -r uptime _ </proc/uptime
        seconds=${uptime%.*}
        fraction=${uptime#*.}
        status=win4wine-phase:$(( (10#$seconds * 100 + 10#$fraction) / 3 ))
        ;;
esac
exec /usr/bin/timeout 0.25s /usr/bin/plymouth update "--status=$status"
