#!/bin/bash
# The tests that need neither Wine nor a Windows medium, each on an X server and
# a session bus of its own, one after another:
#
#   tests/run.sh [NAME...]     e.g. tests/run.sh wm_steps tray_host (default: all)
#
# Build first: bridge-wm/build.sh and w4w/build.sh. Run as an ordinary user.
# The tests that read ReactOS's files need `w4w extract-reactos .local/assets-reactos`.
# The packages are in .github/workflows/tests.yml. Exit status 1: a test failed.
set -uo pipefail
cd -- "$(dirname -- "$0")/.." || exit 1
bridge=$PWD/.local/bridge
reactos=$PWD/.local/assets-reactos
tests=(
    account account_root account_setup all_users box64_wine brightness dacl_backup
    dpi_settings greeter_session idle_watch input_method_wake iso_mount keyboard
    linux_apps linuxcols logind_watch logoff netdrive_watch network_places
    notifications polkit_agent posix_acl release_tag removable samba_setup
    screen_guard session_wine settings_helper setup_tool shell_verbs smb_connect
    smb_share tray_host tray_takeover update_media wifi_connect wine_dacl
    wm_integration wm_monitors wm_random wm_steps xsettings
    cursor_theme permission_drive permission_prompt reactos_greeter
)
(($# == 0)) || tests=("$@")
logs=$(mktemp -d)
trap 'rm -rf -- "$logs"' EXIT
failed=()
for name in "${tests[@]}"; do
    arguments=() size=1280x800
    command=(python3 "tests/$name.py")
    case $name in
        cursor_theme | permission_drive | permission_prompt | reactos_greeter) arguments=("$reactos") ;;
        idle_watch) arguments=("$bridge/idle-watch") ;;
        wm_random) arguments=("$bridge/wm" "$bridge/wm") ;;  # the same WM twice: it is deterministic
        wm_steps) size=1024x600 ;;
        # It wants the WM running
        wm_integration) command=(bash -c '"$1" --ipc "$XP_BRIDGE_DIR" & sleep 1; python3 tests/wm_integration.py' - "$bridge/wm") ;;
    esac
    start=$SECONDS
    mkdir -m 700 "$logs/ipc-$name"
    if XP_BRIDGE_DIR=$logs/ipc-$name timeout -k 5 300 xvfb-run -a -s "-screen 0 ${size}x24" \
        dbus-run-session -- "${command[@]}" "${arguments[@]}" > "$logs/$name" 2>&1; then
        echo "ok      $name ($((SECONDS - start)) s)"
    else
        echo "FAILED  $name ($((SECONDS - start)) s)"
        sed 's/^/        /' "$logs/$name"
        failed+=("$name")
    fi
done
echo "$((${#tests[@]} - ${#failed[@]})) of ${#tests[@]} passed${failed:+, failed: ${failed[*]}}"
((${#failed[@]} == 0))
