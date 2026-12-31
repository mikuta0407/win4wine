package wineinstall

import (
	"os"
	"path/filepath"
	"testing"
)

func write(t *testing.T, name, text string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(name), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(name, []byte(text), 0o755); err != nil {
		t.Fatal(err)
	}
}

func read(name string) string {
	text, _ := os.ReadFile(name)
	return string(text)
}

func TestTake(t *testing.T) {
	root := t.TempDir()
	proc = filepath.Join(root, "proc")
	patience = 0
	defer func() { proc = "/proc" }()
	dir := filepath.Join(root, "wine-install")
	wine := filepath.Join(dir, "bin", "wine")
	write(t, wine, "old")

	// Nothing waits.
	if done, err := Take(dir); !done || err != nil || read(wine) != "old" {
		t.Fatalf("nothing waiting: %v %v %q", done, err, read(wine))
	}
	// A wineserver of the new one runs, and a program whose wineserver ended;
	// then a wineserver of the old one.
	write(t, filepath.Join(dir+".next", "bin", "wine"), "new")
	maps := filepath.Join(proc, "12", "maps")
	write(t, maps, "7f00-7f01 r-xp 00000000 08:02 99 "+dir+".next/bin/wineserver\n7f02-7f03 r-xp 00000000 08:02 99 "+wine+"\n")
	if InUse(dir) {
		t.Error("in use without its wineserver")
	}
	// setup.sh works with the new one: it stays where it is.
	if done, err := Take(dir); done || err != nil || read(wine) != "old" {
		t.Fatalf("the new one in use: %v %v %q", done, err, read(wine))
	}
	write(t, maps, "7f00-7f01 rw-p 00000000 00:00 0 [heap]\n7f02-7f03 r-xp 00000000 08:02 99 "+wine+"server\n")
	if done, err := Take(dir); done || err != nil || read(wine) != "old" {
		t.Fatalf("in use: %v %v %q", done, err, read(wine))
	}
	// It ended.
	os.RemoveAll(proc)
	if done, err := Take(dir); !done || err != nil || read(wine) != "new" {
		t.Fatalf("free: %v %v %q", done, err, read(wine))
	}
	for _, left := range []string{".next", ".old"} {
		if _, err := os.Stat(dir + left); err == nil {
			t.Errorf("%s is left", left)
		}
	}
}

func TestPrefixNotInUse(t *testing.T) {
	serverRoot = t.TempDir()
	if PrefixInUse(t.TempDir()) || PrefixInUse("/nonexistent") {
		t.Error("in use without a wineserver")
	}
}
