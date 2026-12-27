package shellprefix

import (
	"os"
	"path/filepath"
	"reflect"
	"strconv"
	"strings"
	"testing"
	"time"

	"win4wine/w4w/internal/testkit"
	"win4wine/w4w/internal/winerun"
)

// updateRig is a stand-in Wine with a wine.inf, a prefix path and the run
// function of UpdateWine; seen has .update-timestamp as each run found it.
type updateRig struct {
	wine   *testkit.Wine
	prefix string
	time   string
	seen   []string
}

func newUpdateRig(t *testing.T, exists bool) *updateRig {
	t.Helper()
	root := t.TempDir()
	r := &updateRig{wine: testkit.Install(t, filepath.Join(root, "wine")), prefix: filepath.Join(root, "prefix")}
	inf := filepath.Join(root, "wine/share/wine/wine.inf")
	if err := os.MkdirAll(filepath.Dir(inf), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(inf, nil, 0o666); err != nil {
		t.Fatal(err)
	}
	when := time.Unix(1700000000, 0)
	if err := os.Chtimes(inf, when, when); err != nil {
		t.Fatal(err)
	}
	r.time = strconv.FormatInt(when.Unix(), 10)
	if exists {
		if err := os.MkdirAll(r.prefix, 0o777); err != nil {
			t.Fatal(err)
		}
		r.write(t, "system.reg", "")
		r.write(t, ".update-timestamp", "1600000000\n")
	}
	return r
}

func (r *updateRig) write(t *testing.T, name, text string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(r.prefix, name), []byte(text), 0o666); err != nil {
		t.Fatal(err)
	}
}

func (r *updateRig) stamp() string {
	data, _ := os.ReadFile(filepath.Join(r.prefix, ".update-timestamp"))
	return strings.TrimSpace(string(data))
}

func (r *updateRig) run(args ...string) error {
	r.seen = append(r.seen, r.stamp())
	_, err := winerun.Run(winerun.Opts{Env: winerun.Env(nil, "WINEPREFIX="+r.prefix), Check: true, Timeout: time.Minute},
		append([]string{r.wine.Path}, args...)...)
	return err
}

func (r *updateRig) calls(t *testing.T) [][]string {
	t.Helper()
	var calls [][]string
	for _, c := range r.wine.Calls(t) {
		calls = append(calls, c.Args)
	}
	return calls
}

// An outdated prefix is updated by one `wineboot -u`, during which Wine is
// told not to update by itself; the time is written afterwards.
func TestUpdateWineOnce(t *testing.T) {
	r := newUpdateRig(t, true)
	if !WineOutdated(r.prefix, r.wine.Path) {
		t.Fatal("not outdated before")
	}
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err != nil {
		t.Fatal(err)
	}
	if got := r.calls(t); !reflect.DeepEqual(got, [][]string{{"wineboot", "-u"}}) {
		t.Errorf("ran %q", got)
	}
	if !reflect.DeepEqual(r.seen, []string{Updating}) {
		t.Errorf("during the update: %q", r.seen)
	}
	if got := r.stamp(); got != r.time {
		t.Errorf("after the update: %q, want %q", got, r.time)
	}
	if WineOutdated(r.prefix, r.wine.Path) {
		t.Error("outdated after")
	}
}

// An update that is cut off is not done: the next one does it again.
func TestUpdateWineInterrupted(t *testing.T) {
	r := newUpdateRig(t, true)
	t.Setenv("FAKE_WINE_FAIL", "137")
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err == nil {
		t.Fatal("no error from a wineboot that failed")
	}
	if got := r.stamp(); got != Updating {
		t.Errorf("after the failure: %q", got)
	}
	if !WineOutdated(r.prefix, r.wine.Path) {
		t.Error("not outdated after the failure")
	}
	// The same when the caller's run does not return (a timeout that panics).
	func() {
		defer func() { recover() }()
		UpdateWine(r.prefix, r.wine.Path, func(...string) error { panic("timeout") })
	}()
	if got := r.stamp(); got != Updating {
		t.Errorf("after the panic: %q", got)
	}
	t.Setenv("FAKE_WINE_FAIL", "")
	r.wine.Reset(t)
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err != nil {
		t.Fatal(err)
	}
	if got := r.calls(t); !reflect.DeepEqual(got, [][]string{{"wineboot", "-u"}}) {
		t.Errorf("ran %q", got)
	}
	if got := r.stamp(); got != r.time || WineOutdated(r.prefix, r.wine.Path) {
		t.Errorf("after the second update: %q", got)
	}
}

// A prefix that does not exist yet gets Wine's own first update and no
// second one: `wineboot` without -u, and Wine's record of it.
func TestUpdateWineNewPrefix(t *testing.T) {
	r := newUpdateRig(t, false)
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err != nil {
		t.Fatal(err)
	}
	if got := r.calls(t); !reflect.DeepEqual(got, [][]string{{"wineboot"}}) {
		t.Errorf("ran %q", got)
	}
	if !reflect.DeepEqual(r.seen, []string{""}) {
		t.Errorf("before the first update: %q", r.seen)
	}
	if got := r.stamp(); got != "0" { // the stand-in's
		t.Errorf("after: %q", got)
	}
}

// The user's own "disable" stays, and is no reason to update.
func TestUpdateWineDisabled(t *testing.T) {
	r := newUpdateRig(t, true)
	r.write(t, ".update-timestamp", "disable\n")
	if WineOutdated(r.prefix, r.wine.Path) {
		t.Error("outdated with updates disabled")
	}
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err != nil {
		t.Fatal(err)
	}
	if got := r.stamp(); got != "disable" {
		t.Errorf("after: %q", got)
	}
}

// What tells an outdated prefix.
func TestWineOutdated(t *testing.T) {
	r := newUpdateRig(t, true)
	for text, want := range map[string]bool{r.time + "\n": false, "1600000000\n": true, Updating + "\n": true,
		"disable\n": false, "": true} {
		r.write(t, ".update-timestamp", text)
		if got := WineOutdated(r.prefix, r.wine.Path); got != want {
			t.Errorf("%q: %v", text, got)
		}
	}
	if err := os.Remove(filepath.Join(r.prefix, ".update-timestamp")); err != nil {
		t.Fatal(err)
	}
	if !WineOutdated(r.prefix, r.wine.Path) {
		t.Error("no record: not outdated")
	}
	// A Wine without an installed wine.inf keeps its own record.
	if err := os.Remove(WineInf(r.wine.Path)); err != nil {
		t.Fatal(err)
	}
	if WineOutdated(r.prefix, r.wine.Path) {
		t.Error("outdated without a wine.inf")
	}
	r.write(t, ".update-timestamp", "1600000000\n")
	if err := UpdateWine(r.prefix, r.wine.Path, r.run); err != nil {
		t.Fatal(err)
	}
	if got := r.stamp(); got != "0" { // the stand-in's, as Wine writes its own
		t.Errorf("without a wine.inf: %q", got)
	}
}

func TestHoldWineUpdate(t *testing.T) {
	dir := t.TempDir()
	wine := filepath.Join(dir, "wine/bin/wine")
	inf := filepath.Join(dir, "wine/share/wine/wine.inf")
	prefix := filepath.Join(dir, "prefix")
	for _, d := range []string{filepath.Dir(wine), filepath.Dir(inf), prefix} {
		if err := os.MkdirAll(d, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	os.WriteFile(wine, []byte("#!/bin/sh\n"), 0o777)
	os.WriteFile(inf, nil, 0o666)
	stamp := filepath.Join(prefix, ".update-timestamp")
	read := func() string { data, _ := os.ReadFile(stamp); return strings.TrimSpace(string(data)) }
	// Outdated: held, and still counted as outdated.
	os.WriteFile(stamp, []byte("1\n"), 0o666)
	if err := HoldWineUpdate(prefix, wine); err != nil || read() != Updating || !WineOutdated(prefix, wine) {
		t.Fatalf("outdated prefix: %v %q", err, read())
	}
	// The user's own "disable" stays.
	os.WriteFile(stamp, []byte("disable\n"), 0o666)
	if err := HoldWineUpdate(prefix, wine); err != nil || read() != "disable" {
		t.Fatalf("disabled prefix: %v %q", err, read())
	}
	// Up to date: nothing changes.
	info, _ := os.Stat(inf)
	now := strconv.FormatInt(info.ModTime().Unix(), 10)
	os.WriteFile(stamp, []byte(now+"\n"), 0o666)
	if err := HoldWineUpdate(prefix, wine); err != nil || read() != now {
		t.Fatalf("current prefix: %v %q", err, read())
	}
}
