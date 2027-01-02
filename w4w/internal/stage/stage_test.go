package stage

import (
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"win4wine/w4w/internal/winerun"
)

// Quick Launch gets Show Desktop under the name of the prefix's language.
func TestQuickLaunchLanguage(t *testing.T) {
	for _, c := range []struct{ config, want string }{
		{`{"language": "de"}`, "Desktop anzeigen.scf"},
		{`{"language": "en"}`, "Show Desktop.scf"},
		{`{}`, "デスクトップの表示.scf"},
		{`{"language": "fr"}`, "Show Desktop.scf"},
	} {
		prefix := t.TempDir()
		if err := os.WriteFile(filepath.Join(prefix, "xp-shell.json"), []byte(c.config), 0o666); err != nil {
			t.Fatal(err)
		}
		StageQuickLaunch(prefix)
		files, err := filepath.Glob(filepath.Join(prefix, "drive_c/users/*/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/*.scf"))
		if err != nil {
			t.Fatal(err)
		}
		var names []string
		for _, f := range files {
			names = append(names, filepath.Base(f))
		}
		if !reflect.DeepEqual(names, []string{c.want}) {
			t.Errorf("%s: %q, want %q", c.config, names, c.want)
		}
	}
}

// A Quick Launch folder that is there already is the user's: nothing is added.
func TestQuickLaunchKept(t *testing.T) {
	prefix := t.TempDir()
	StageQuickLaunch(prefix)
	files, _ := filepath.Glob(filepath.Join(prefix, "drive_c/users/*/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch/*"))
	if len(files) != 1 {
		t.Fatalf("%q", files)
	}
	if err := os.Remove(files[0]); err != nil {
		t.Fatal(err)
	}
	StageQuickLaunch(prefix)
	if again, _ := filepath.Glob(filepath.Join(filepath.Dir(files[0]), "*")); len(again) != 0 {
		t.Errorf("added to the user's folder: %q", again)
	}
}

// Only our own disabled mscoree goes; what the user set stays.
func TestDisablesMscoree(t *testing.T) {
	for value, want := range map[string]bool{`"mscoree"=""`: true, `"mscoree"="native"`: false, `"mshtml"=""`: false} {
		prefix := t.TempDir()
		text := "WINE REGISTRY Version 2\n\n[Software\\\\Wine\\\\DllOverrides] 1700000000\n#time=1da\n" + value + "\n"
		if err := os.WriteFile(filepath.Join(prefix, "user.reg"), []byte(text), 0o666); err != nil {
			t.Fatal(err)
		}
		if got := disablesMscoree(prefix); got != want {
			t.Errorf("%s: %v, want %v", value, got, want)
		}
	}
}

// A folder that is a link to the user's own gets its looks beside it: nothing
// is written into the Linux folder.
func TestLinkedFolder(t *testing.T) {
	prefix, pictures := t.TempDir(), t.TempDir()
	user := filepath.Join(prefix, "drive_c/users", winerun.LoginName())
	for _, dir := range []string{user, filepath.Join(user, "Music"), ShellSystem(prefix)} {
		if err := os.MkdirAll(dir, 0o777); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.WriteFile(filepath.Join(ShellSystem(prefix), "mydocs.dll"), nil, 0o666); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(pictures, filepath.Join(user, "Pictures")); err != nil {
		t.Fatal(err)
	}
	wine := filepath.Join(t.TempDir(), "wine")
	for _, program := range []string{wine, filepath.Join(filepath.Dir(wine), "wineserver")} {
		if err := os.WriteFile(program, []byte("#!/bin/sh\n"), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	StageFolders(prefix, wine)
	text, err := os.ReadFile(filepath.Join(prefix, FolderLooks, "Pictures/desktop.ini"))
	if err != nil || !strings.Contains(string(text), "Personalized=39") {
		t.Errorf("%q, %v", text, err)
	}
	if _, err := os.Stat(filepath.Join(user, "Music/desktop.ini")); err != nil {
		t.Error(err)
	}
	if entries, _ := os.ReadDir(pictures); len(entries) > 0 {
		t.Errorf("the Linux folder has %v", entries)
	}
}
