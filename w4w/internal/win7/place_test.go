package win7

import (
	"os"
	"path/filepath"
	"testing"

	"win4wine/w4w/internal/shellprefix"
)

// A file takes the place of Wine's, whose name is in small letters.
func TestPlaceIgnoresCase(t *testing.T) {
	source := filepath.Join(t.TempDir(), "Wpc.dll")
	os.WriteFile(source, []byte("new"), 0o600)
	p := &prefix{Prefix: shellprefix.Prefix{Path: t.TempDir()}}
	system := filepath.Join(p.Path, "drive_c/windows/system32")
	os.MkdirAll(filepath.Join(system, "driverstore"), 0o700)
	os.WriteFile(filepath.Join(system, "wpc.dll"), []byte("old"), 0o600)
	p.place(source, filepath.Join(system, "Wpc.dll"))
	p.place(source, filepath.Join(system, "DriverStore/en-US/Wpc.dll"))
	names, _ := os.ReadDir(system)
	if data, _ := os.ReadFile(filepath.Join(system, "wpc.dll")); string(data) != "new" || len(names) != 2 {
		t.Fatal(string(data), names)
	}
	if !shellprefix.IsFile(filepath.Join(system, "driverstore/en-US/Wpc.dll")) {
		t.Fatal("DriverStore beside driverstore")
	}
	// Both were there: an older win4wine
	os.WriteFile(filepath.Join(system, "WPC.dll"), []byte("old"), 0o600)
	p.place(source, filepath.Join(system, "wpc.dll"))
	if names, _ := os.ReadDir(system); len(names) != 2 {
		t.Fatal(names)
	}
}
