#!/bin/bash
# The tests (tests/*.py) that need neither Wine nor a Windows medium, each on an X server and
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
# Every tests/*.py runs, so that a new one is not forgotten, except:
not_here=(
    c_build c_screen  # parts of other tests
    # These need Wine, or a session that runs
    bridge_integration file_acl font_parser native_frames nc-activate-flash reactos_probes reactos_session
    recovery_integration wine_restore wm_latency workarea xterm_redraw
    wayland_compositor  # needs the patched labwc
    # These need files of Windows
    extraction_integration greeter_layout shell_lock win2k_greeter win2k_looks win7_cursors
    win7_greeter win7_sounds xp_greeter xp_language xp_splash
)
tests=()
for file in tests/*.py; do
    name=$(basename "$file" .py)
    [[ " ${not_here[*]} " == *" $name "* ]] || tests+=("$name")
done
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
