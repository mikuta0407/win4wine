// Package testkit holds what the tests share: a stand-in wine, a shell
// script that notes its arguments (and a copy of each file given as
// Z:\...) and does nothing else, so that what a prefix's code runs can be
// checked without Wine; and a minimal PE file with a version resource in a
// given language. Only tests import it.
package testkit

import (
	"bytes"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"testing"
)

// script is wine and wineserver. FAKE_WINE_LOG is the folder of the notes;
// `wineboot -u` and `wineboot` make what an updated prefix has, and as Wine
// leave an .update-timestamp alone that says "disable" (FAKE_WINE_FAIL: they
// end with that status instead, as an update that is cut off);
// `reg query` ends with FAKE_WINE_QUERY (1, not found, by default).
const script = `#!/bin/sh
log=${FAKE_WINE_LOG:?}
n=$(cat "$log/count" 2>/dev/null || echo 0)
echo $((n + 1)) > "$log/count"
: > "$log/$n.args"
printf '%s\0' "$(basename "$0")" >> "$log/$n.args"
for a; do printf '%s\0' "$a" >> "$log/$n.args"; done
for a; do
    case $a in
    Z:*) f=$(printf '%s' "${a#Z:}" | tr '\\' /); [ -f "$f" ] && cp "$f" "$log/$n.file" ;;
    esac
done
case "$(basename "$0") $1 $2" in
"wine wineboot -u"|"wine wineboot ")
    [ -z "$FAKE_WINE_FAIL" ] || exit "$FAKE_WINE_FAIL"
    for d in drive_c/windows/system32 drive_c/windows/syswow64 drive_c/windows/Fonts dosdevices; do
        mkdir -p "$WINEPREFIX/$d"
    done
    : >> "$WINEPREFIX/system.reg"
    case $(cat "$WINEPREFIX/.update-timestamp" 2>/dev/null) in
    disable*) ;;
    *) echo 0 > "$WINEPREFIX/.update-timestamp" ;;
    esac ;;
"wine reg query") exit "${FAKE_WINE_QUERY:-1}" ;;
esac
exit 0
`

// Call is one run: the program (wine or wineserver), its arguments, and
// the file given as Z:\... as it was then (nil without one).
type Call struct {
	Program string
	Args    []string
	File    []byte
}

// Wine is a stand-in Wine installation.
type Wine struct {
	Path string // ROOT/bin/wine; ROOT/bin/wineserver beside it
	Log  string // FAKE_WINE_LOG
}

// Install writes ROOT/bin/wine and ROOT/bin/wineserver and sets
// FAKE_WINE_LOG for the test (t.Setenv: not with t.Parallel).
func Install(t testing.TB, root string) *Wine {
	t.Helper()
	bin := filepath.Join(root, "bin")
	log := filepath.Join(root, "log")
	for _, dir := range []string{bin, log} {
		if err := os.MkdirAll(dir, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	for _, name := range []string{"wine", "wineserver"} {
		if err := os.WriteFile(filepath.Join(bin, name), []byte(script), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	t.Setenv("FAKE_WINE_LOG", log)
	return &Wine{Path: filepath.Join(bin, "wine"), Log: log}
}

// Env is ENV with FAKE_WINE_LOG, for code that runs wine with an
// environment of its own.
func (w *Wine) Env(env ...string) []string {
	return append(append([]string(nil), env...), "FAKE_WINE_LOG="+w.Log)
}

// Calls are the runs so far, in order.
func (w *Wine) Calls(t testing.TB) []Call {
	t.Helper()
	names, err := filepath.Glob(filepath.Join(w.Log, "*.args"))
	if err != nil {
		t.Fatal(err)
	}
	number := func(path string) int {
		n, _ := strconv.Atoi(strings.TrimSuffix(filepath.Base(path), ".args"))
		return n
	}
	sort.Slice(names, func(i, j int) bool { return number(names[i]) < number(names[j]) })
	var calls []Call
	for _, name := range names {
		data, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		fields := strings.Split(string(bytes.TrimSuffix(data, []byte{0})), "\x00")
		call := Call{Program: fields[0], Args: fields[1:]}
		if file, err := os.ReadFile(strings.TrimSuffix(name, ".args") + ".file"); err == nil {
			call.File = file
		}
		calls = append(calls, call)
	}
	return calls
}

// Reset forgets the runs so far.
func (w *Wine) Reset(t testing.TB) {
	t.Helper()
	if err := os.RemoveAll(w.Log); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(w.Log, 0o777); err != nil {
		t.Fatal(err)
	}
}

// Value is the argument after FLAG in ARGS ("" without one).
func Value(args []string, flag string) string {
	for i, a := range args {
		if a == flag && i+1 < len(args) {
			return args[i+1]
		}
	}
	return ""
}
