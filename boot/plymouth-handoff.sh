#!/bin/bash
# Use the boot-time clock shared by the X11 splash and the shutdown theme.
set -eu
power_console=/run/win4wine-plymouth-power-console
scanout_hold=/run/win4wine-plymouth-drm-hold

hold_render_nodes() {
    local pid connector enabled card render fd
    local -A opened=()
    # The new Xorg must have loaded the shim. Holding a DRM file open with
    # ordinary framebuffer removal would leave nothing to scan out.
    for pid in $(pgrep -x Xorg); do
        if grep -qsF /usr/local/lib/win4wine/xorg-scanout.so "/proc/$pid/maps"; then
            break
        fi
        pid=
    done
    [[ -n ${pid:-} ]] || return 0
    for connector in /sys/class/drm/card[0-9]*-*/enabled; do
        [[ -r $connector ]] && read -r enabled <"$connector" && [[ $enabled == enabled ]] || continue
        card=${connector%/enabled}
        card=${card##*/}
        card=${card%%-*}
        [[ ! ${opened[$card]+set} ]] || continue
        for render in "/sys/class/drm/$card/device/drm"/renderD[0-9]*; do
            render=/dev/dri/${render##*/}
            if [[ -c $render ]] && { exec {fd}<>"$render"; } 2>/dev/null; then
                opened[$card]=1
                render_fds+=("$fd")
                break
            fi
        done
        if [[ ! ${opened[$card]+set} ]]; then
            for fd in "${render_fds[@]}"; do
                exec {fd}>&-
            done
            render_fds=()
            return 0
        fi
    done
    if ((${#render_fds[@]})); then
        : >"$scanout_hold"
        printf 'Keeping DRM render nodes open during the Plymouth handoff\n'
    fi
}

if [[ ${1:-} == watch-power ]]; then
    # logind broadcasts this before systemd starts stopping LightDM.
    signal='/org/freedesktop/login1: org.freedesktop.login1.Manager.PrepareForShutdown'
    render_fds=()
    rm -f -- "$scanout_hold"
    /usr/bin/stdbuf -oL /usr/bin/gdbus monitor --system --dest org.freedesktop.login1 \
        --object-path /org/freedesktop/login1 |
        while IFS= read -r notice; do
            case "$notice" in
                "$signal (true,)")
                    "$0" prepare-power
                    if [[ -f $power_console ]] && ((${#render_fds[@]} == 0)); then
                        # Avoid DRM's last-close console restore between Xorg
                        # and Plymouth. Render nodes do not claim DRM master.
                        hold_render_nodes
                    fi
                    ;;
                "$signal (false,)")
                    rm -f -- "$scanout_hold"
                    for fd in "${render_fds[@]}"; do
                        exec {fd}>&-
                    done
                    render_fds=()
                    "$0" cancel-power
                    ;;
            esac
        done
    exit 0
fi
theme=$(sed -n 's/^[[:space:]]*Theme[[:space:]]*=[[:space:]]*//p' /etc/plymouth/plymouthd.conf 2>/dev/null || :)
handoff=/run/win4wine-plymouth-seat0
power_pid=/run/plymouth/win4wine-power.pid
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
                options=(--tty=/dev/tty1 --graphical-boot "--pid-file=$power_pid")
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

write_graphical_console() {
    local active
    read -r active </sys/class/tty/tty0/active || return 1
    # Leave other virtual terminals alone, including a recovery login.
    [[ $active == tty1 && -c /dev/tty1 ]] || return 1
    { printf '%b' "$1" >/dev/tty1; } 2>/dev/null
}

paint_power_console() {
    # Save matching ink as the VT's default so later console output is
    # invisible. A matching glyph triggers deferred fbcon; erase it again.
    write_graphical_console '\033[0m\033]P43a6ea5\033[34;44m\033[8]\033[?25l\033[2J\033[3J\033[Hx\033[H\033[K'
}

prepare_power_console() {
    if paint_power_console; then
        : >"$handoff"
        if [[ ! -f $power_console ]]; then
            : >"$power_console"
            printf 'Prepared the blue shutdown console on tty1\n'
        fi
    fi
}

restore_power_console() {
    if [[ -f $power_console ]]; then
        write_graphical_console '\033]R\033[0;37;40m\033[8]\033[2J\033[3J\033[H\033[?25h' || :
        rm -f -- "$power_console"
    fi
}

case ${1:-} in
    retain-power)
        # Ask Plymouth to hand off the displayed frame while systemd is
        # still dispatching the final power action. Plymouth's fd-escrow
        # keeps the DRM handles open when the daemon exits on SIGTERM.
        if [[ -f $power_console && -x /usr/libexec/plymouth/plymouthd-fd-escrow && -r $power_pid ]] &&
                read -r pid <"$power_pid" && [[ $pid =~ ^[1-9][0-9]+$ ]] &&
                [[ $(readlink -f -- "/proc/$pid/exe") == "$(readlink -f -- /usr/bin/plymouthd)" ]] &&
                kill -TERM "$pid"; then
            printf 'Requested retention of the final Plymouth shutdown frame\n'
        fi
        exit 0
        ;;
    display)
        rm -f -- "$handoff" "$scanout_hold"
        restore_power_console
        write_graphical_console '\033[2J\033[3J\033[H\033[?25l' || :
        status=win4wine-display-ready
        ;;
    prepare-power)
        prepare_power_console
        exit 0
        ;;
    refresh-power)
        # Font or geometry setup can refill the text buffer during shutdown.
        if [[ -f $power_console ]]; then
            paint_power_console || :
        fi
        exit 0
        ;;
    cancel-power)
        restore_power_console
        rm -f -- "$handoff"
        exit 0
        ;;
    display-stop)
        rm -f -- "$handoff"
        if read -r active </sys/class/tty/tty0/active && [[ $active == tty1 ]]; then
            : >"$handoff"
            if [[ -f $power_console ]] ||
                    { pending=$(systemctl list-jobs --no-legend --plain poweroff.target reboot.target) &&
                      [[ -n $pending ]]; }; then
                prepare_power_console
                exit 0
            fi
        fi
        write_graphical_console '\033[2J\033[3J\033[H\033[?25l' || :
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
