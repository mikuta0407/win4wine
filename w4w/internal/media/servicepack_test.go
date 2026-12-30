package media

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/testkit"
)

func write(t *testing.T, path string, data []byte) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, data, 0o666); err != nil {
		t.Fatal(err)
	}
}

func controls(version string) []byte {
	return []byte(`<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
<assemblyIdentity type="win32" name="Microsoft.Windows.Common-Controls" version="` + version +
		`" processorArchitecture="x86" publicKeyToken="6595b64144ccf1df"/></assembly>`)
}

func TestCheck(t *testing.T) {
	sp3 := [4]uint16{6, 0, 2900, 5512}
	for _, c := range []struct {
		explorer, shell32 [4]uint16
		controls, want    string // want: part of the message, or "" for no error
	}{
		{sp3, sp3, Controls, ""},
		{sp3, [4]uint16{6, 0, 2900, 6242}, Controls, ""}, // SP3 with updates
		{[4]uint16{6, 0, 2900, 2180}, [4]uint16{6, 0, 2900, 2180}, "6.0.2600.2180", "Service Pack 2 (explorer.exe has version 6.0.2900.2180)"},
		{sp3, [4]uint16{6, 0, 2900, 3402}, Controls, "Service Pack 2 (shell32.dll"}, // SP2 with updates
		{[4]uint16{6, 0, 2800, 1106}, sp3, Controls, "Service Pack 1"},
		{[4]uint16{6, 0, 2600, 0}, sp3, Controls, "without a service pack"},
		{[4]uint16{6, 0, 3790, 3959}, sp3, Controls, "Server 2003"},
		{[4]uint16{5, 0, 3700, 6690}, sp3, Controls, "not Windows XP"},
		{sp3, sp3, "6.0.2600.2180", "Common Controls"},
	} {
		dir := t.TempDir()
		write(t, filepath.Join(dir, "windows/explorer.exe"), testkit.FilePE(0x407, c.explorer))
		write(t, filepath.Join(dir, "system32/shell32.dll"), testkit.FilePE(0x407, c.shell32))
		write(t, filepath.Join(dir, "sxs/i386/asms/controls.man"), controls(c.controls))
		write(t, filepath.Join(dir, "sxs/i386/asms/comctl32.dll"), nil)
		err := Check(dir)
		if (err == nil) != (c.want == "") || err != nil && !strings.Contains(err.Error(), c.want) {
			t.Errorf("%v %v %s: %v, want %q", c.explorer, c.shell32, c.controls, err, c.want)
		}
	}
}

// A prefix keeps the shell's files under other names.
func TestCheckPrefix(t *testing.T) {
	for build, ok := range map[uint16]bool{5512: true, 2180: false} {
		dir := t.TempDir()
		pe := testkit.FilePE(0x409, [4]uint16{6, 0, 2900, build})
		write(t, filepath.Join(dir, "drive_c/xp/xp-explorer.exe"), pe)
		write(t, filepath.Join(dir, "drive_c/xp/native/shell32.dll"), pe)
		if err := Check(dir); (err == nil) != ok {
			t.Errorf("%d: %v", build, err)
		}
	}
}

func TestCheckOtherFiles(t *testing.T) {
	dir := t.TempDir()
	if err := Check(dir); err == nil || !strings.Contains(err.Error(), "explorer.exe is missing") {
		t.Errorf("empty: %v", err)
	}
	write(t, filepath.Join(dir, "windows/explorer.exe"), []byte("MZ"))
	write(t, filepath.Join(dir, "system32/shell32.dll"), []byte("MZ"))
	if err := Check(dir); err == nil || !strings.Contains(err.Error(), "PE file") {
		t.Errorf("not a PE file: %v", err)
	}
}
