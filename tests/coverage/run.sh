#!/bin/bash
# How much of the code the tests of tests/run.sh and w4w's Go tests run:
#
#   tests/coverage/run.sh
#
# .local/coverage gets coverage.json and summary.md, which shows the change too when
# base.json (another run's coverage.json) is there. Use a clone of its own: .local/bridge
# gets slow programs that count. Needs gcovr and what tests/run.sh needs.
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
export COVERAGE=$PWD/.local/coverage/counts
if [[ -e .local/bridge && ! -e $COVERAGE ]]; then
    echo "This would replace the programs in .local/bridge: run it in another clone" >&2
    exit 1
fi
rm -rf -- "$COVERAGE"
mkdir -p "$COVERAGE"
w4w/build.sh
[[ -d .local/assets-reactos ]] || .local/bin/w4w extract-reactos .local/assets-reactos
# After it: some of these tests read ReactOS's files
(cd w4w && go test -count=1 -coverpkg=./... -coverprofile="$COVERAGE/go.out" ./... > /dev/null)
gcc -O2 -Wall -Wextra -c -o "$COVERAGE/flush.o" tests/coverage/flush.c
(
    PATH=$PWD/tests/coverage:$PATH
    bridge-wm/build.sh
    tests/run.sh || echo "Some tests failed: the coverage is lower than it should be" >&2
)
# all: some tests build a source that they delete, which gcov then misses
gcovr --root . --filter bridge-wm/ --filter greeter/ --filter session/ --gcov-ignore-errors=all \
    --merge-mode-functions=separate --json-summary "$COVERAGE/c.json" "$COVERAGE"
python3 tests/coverage/report.py .local/coverage
