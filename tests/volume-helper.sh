#!/bin/bash
# The volume helper of xptray must end by itself when xptray is gone, with
# `pactl subscribe` and with pw-mon: it once went on for ever, and started
# pw-mon again every 7 seconds after each logout. Takes about 45 s.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 - "$root/xp-explorer/helpers/xptray.c" > "$work/helper.sh" <<'PY'
import ast, re, sys
source = open(sys.argv[1]).read()
body = re.search(r'volume_script\[\] =\n(.*?);\n\nstatic', source, re.S)[1]
token = r'/\*.*?\*/|"(?:[^"\\]|\\.)*"'  # comments and strings: a string may have /* in it
print(''.join(ast.literal_eval(t) for t in re.findall(token, body, re.S) if t[0] == '"'), end='')
PY
bash -n "$work/helper.sh"

# Stand-ins, so that the test does not depend on a sound server.
fake() { printf '#!/bin/bash\n%s\n' "$2" > "$1"; chmod +x "$1"; }
for kind in pulse pipewire; do
    mkdir -p "$work/$kind"
    if [[ $kind == pulse ]]; then
        fake "$work/$kind/pactl" 'case $1 in info) ;; subscribe) echo start >> "$0.starts"; exec sleep 1000;; get-sink-volume) echo "Volume: front-left: 40000 / 61% / -12 dB";; get-sink-mute) echo "Mute: no";; esac'
    else
        fake "$work/$kind/pactl" 'exit 1'
        fake "$work/$kind/pw-mon" 'echo start >> "$0.starts"; exec sleep 1000'
        fake "$work/$kind/wpctl" 'echo "Volume: 0.61"'
    fi
    cp "$work/helper.sh" "$work/$kind/xpvtest.sh"
    : > "$work/$kind/alive"
    PATH="$work/$kind:$PATH" bash "$work/$kind/xpvtest.sh" "$work/$kind/state" "$work/$kind/alive" &
    eval "$kind=$!"
done
sleep 3
failures=0
for kind in pulse pipewire; do
    [[ $(cat "$work/$kind/state") == "Volume: 0.61" ]] || { echo "$kind: wrong volume: $(cat "$work/$kind/state")"; failures=$((failures + 1)); }
done
# Nobody writes "alive" any more. It is looked at every 5 s, and may be missed 6 times.
for ((i = 0; i < 45; i++)); do
    kill -0 "$pulse" 2>/dev/null || kill -0 "$pipewire" 2>/dev/null || break
    sleep 1
done
for kind in pulse pipewire; do
    if kill -0 "${!kind}" 2>/dev/null; then
        echo "$kind: still runs"; failures=$((failures + 1)); rm -f "$work/$kind/alive"
    elif compgen -G "$work/$kind/state*" >/dev/null || [[ -e $work/$kind/alive ]]; then
        echo "$kind: left its files"; failures=$((failures + 1))
    else echo "$kind: ended after $((i + 3)) s or less"
    fi
    (( $(cat "$work/$kind"/*.starts | wc -l) == 1 )) || { echo "$kind: watcher started more than once"; failures=$((failures + 1)); }
done
wait
echo "$failures failures"
(( failures == 0 ))
