package wineupdate

import (
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/testkit"
)

const infTime = "1700000000"

// rig is a stand-in Wine with a wine.inf and a prefix whose
// .update-timestamp says STAMP.
func rig(t *testing.T, stamp string) (*testkit.Wine, string) {
	t.Helper()
	root := t.TempDir()
	wine := testkit.Install(t, filepath.Join(root, "wine"))
	inf := filepath.Join(root, "wine/share/wine/wine.inf")
	prefix := filepath.Join(root, "prefix")
	for _, dir := range []string{filepath.Dir(inf), prefix} {
		if err := os.MkdirAll(dir, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	for path, text := range map[string]string{inf: "", filepath.Join(prefix, "system.reg"): "",
		filepath.Join(prefix, ".update-timestamp"): stamp} {
		if err := os.WriteFile(path, []byte(text), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	when := time.Unix(1700000000, 0)
	if err := os.Chtimes(inf, when, when); err != nil {
		t.Fatal(err)
	}
	return wine, prefix
}

func stamp(t *testing.T, prefix string) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(prefix, ".update-timestamp"))
	if err != nil {
		t.Fatal(err)
	}
	return strings.TrimSpace(string(data))
}

func TestUpdatesOutdated(t *testing.T) {
	wine, prefix := rig(t, "12345\n")
	env := wine.Env("PATH="+os.Getenv("PATH"), "WINEDLLOVERRIDES=explorer=b;xp-explorer=n", "WINEARCH=win32")
	updated, err := Update(prefix, wine.Path, env, time.Minute)
	if err != nil || !updated {
		t.Fatalf("Update: %v, %v", updated, err)
	}
	if got := stamp(t, prefix); got != infTime {
		t.Errorf(".update-timestamp is %q, want %s", got, infTime)
	}
	var runs [][]string
	for _, c := range wine.Calls(t) {
		runs = append(runs, append([]string{c.Program}, c.Args...))
	}
	want := [][]string{{"wine", "wineboot", "-u"}, {"wineserver", "-k"}, {"wineserver", "-w"}}
	if !reflect.DeepEqual(runs, want) {
		t.Errorf("ran %v, want %v", runs, want)
	}
}

// The update runs without mscoree and mshtml, whatever the session's
// overrides say, and in the prefix it was given.
func TestEnvironment(t *testing.T) {
	wine, prefix := rig(t, "12345\n")
	// A wine that notes its environment and then is the stand-in.
	real := wine.Path + ".real"
	if err := os.Rename(wine.Path, real); err != nil {
		t.Fatal(err)
	}
	note := filepath.Join(t.TempDir(), "env")
	script := "#!/bin/sh\nprintf '%s\\n%s\\n%s\\n' \"$WINEDLLOVERRIDES\" \"$WINEPREFIX\" \"${WINEARCH-unset}\" > " + note +
		"\nexec \"$0.real\" \"$@\"\n"
	if err := os.WriteFile(wine.Path, []byte(script), 0o777); err != nil {
		t.Fatal(err)
	}
	env := wine.Env("PATH="+os.Getenv("PATH"), "WINEDLLOVERRIDES=mscoree=b;explorer=b", "WINEPREFIX=/elsewhere", "WINEARCH=win32")
	if _, err := Update(prefix, wine.Path, env, time.Minute); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(note)
	if err != nil {
		t.Fatal(err)
	}
	want := "mscoree=b;explorer=b;mscoree,mshtml=\n" + prefix + "\nunset\n"
	if string(data) != want {
		t.Errorf("the update ran with %q, want %q", data, want)
	}
}

func TestLeavesAlone(t *testing.T) {
	for _, text := range []string{infTime + "\n", "disable\n"} {
		wine, prefix := rig(t, text)
		updated, err := Update(prefix, wine.Path, wine.Env("PATH="+os.Getenv("PATH")), time.Minute)
		if err != nil || updated {
			t.Errorf("%q: Update: %v, %v", text, updated, err)
		}
		if calls := wine.Calls(t); len(calls) != 0 {
			t.Errorf("%q: ran %v", text, calls)
		}
		if got := stamp(t, prefix); got != strings.TrimSpace(text) {
			t.Errorf("%q became %q", text, got)
		}
	}
}

// An update that is cut off stays one to do, and Wine does not do it by itself.
func TestCutOff(t *testing.T) {
	wine, prefix := rig(t, "12345\n")
	env := wine.Env("PATH="+os.Getenv("PATH"), "FAKE_WINE_FAIL=3")
	if updated, err := Update(prefix, wine.Path, env, time.Minute); err == nil || updated {
		t.Fatalf("Update: %v, %v", updated, err)
	}
	if got := stamp(t, prefix); got != shellprefix.Updating {
		t.Errorf(".update-timestamp is %q, want %q", got, shellprefix.Updating)
	}
	if updated, err := Update(prefix, wine.Path, wine.Env("PATH="+os.Getenv("PATH")), time.Minute); err != nil || !updated {
		t.Fatalf("the next Update: %v, %v", updated, err)
	}
	if got := stamp(t, prefix); got != infTime {
		t.Errorf(".update-timestamp is %q, want %s", got, infTime)
	}
}

func TestNoPrefix(t *testing.T) {
	wine, _ := rig(t, "")
	if _, err := Update(t.TempDir(), wine.Path, wine.Env(), time.Minute); err == nil {
		t.Error("a folder without system.reg was taken for a prefix")
	}
}
