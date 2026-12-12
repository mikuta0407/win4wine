package samefile

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
	"time"
)

// A pair is compared once and then remembered; a changed, replaced,
// missing or same-sized file, one whose mtime was put back, and a broken
// store are all noticed. No Wine, no X.
func TestSame(t *testing.T) {
	reads := 0
	compare = func(source, target string) (bool, error) {
		reads++
		return Equal(source, target)
	}
	store, changed = "", false
	t.Cleanup(func() { compare, store, changed = Equal, "", false })
	check := func(what string, good bool) {
		t.Helper()
		if !good {
			t.Fatalf("FAIL %s (%d reads)", what, reads)
		}
	}
	prefix := t.TempDir()
	// again is the next login: what is remembered comes from the file only.
	again := func() {
		Save()
		Use(prefix)
		reads = 0
	}
	write := func(path string, data []byte) {
		t.Helper()
		if err := os.WriteFile(path, data, 0o666); err != nil {
			t.Fatal(err)
		}
	}
	a, b := filepath.Join(prefix, "a.dll"), filepath.Join(prefix, "b.dll")
	write(a, bytes.Repeat([]byte("one"), 1000))
	write(b, bytes.Repeat([]byte("one"), 1000))
	check("without Use(): compared every time", Same(a, b) && Same(a, b) && reads == 2)
	again()
	check("first time: compared", Same(a, b) && reads == 1)
	again()
	check("next login: not read", Same(a, b) && reads == 0)

	info, err := os.Stat(b)
	if err != nil {
		t.Fatal(err)
	}
	time.Sleep(20 * time.Millisecond)
	write(b, bytes.Repeat([]byte("two"), 1000)) // the same size
	if err := os.Chtimes(b, info.ModTime(), info.ModTime()); err != nil {
		t.Fatal(err)
	}
	again()
	check("same size and mtime, other contents: noticed", !Same(a, b) && reads == 1)
	again()
	check("and still at the next login", !Same(a, b) && reads == 1)

	source, err := os.ReadFile(a)
	if err != nil {
		t.Fatal(err)
	}
	replacement := filepath.Join(prefix, "new")
	write(replacement, source)
	if err := os.Rename(replacement, b); err != nil {
		t.Fatal(err)
	}
	check("replaced with the right one: the same again", Same(a, b))
	again()
	check("and remembered", Same(a, b) && reads == 0)

	time.Sleep(20 * time.Millisecond)
	write(a, bytes.Repeat([]byte("new"), 1000))
	again()
	check("a new source: noticed", !Same(a, b) && reads == 1)
	if err := os.Remove(b); err != nil {
		t.Fatal(err)
	}
	check("a missing target: not the same", !Same(a, b))

	source, _ = os.ReadFile(a)
	write(b, source)
	for _, text := range []string{"not json", "[1, 2]", `{"x": 5}`} {
		write(filepath.Join(prefix, Name), []byte(text))
		Use(prefix)
		reads = 0
		check("store "+text+": compared", Same(a, b) && reads == 1)
	}
	again()
	data, err := os.ReadFile(filepath.Join(prefix, Name))
	if err != nil {
		t.Fatal(err)
	}
	var stored map[string]any
	check("the store is valid JSON again", json.Unmarshal(data, &stored) == nil)
}
