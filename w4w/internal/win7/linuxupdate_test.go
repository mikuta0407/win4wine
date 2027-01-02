package win7

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/testkit"
)

// "Linux Update" is in the Control Panel while there is a PackageKit: added
// once, left alone, and taken out when PackageKit is gone.
func TestLinuxUpdate(t *testing.T) {
	root, dest := t.TempDir(), t.TempDir()
	t.Setenv("W4W_ROOT", root)
	wine := testkit.Install(t, filepath.Join(root, "wine"))
	write := func(path, text string) {
		t.Helper()
		if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(text), 0o777); err != nil {
			t.Fatal(err)
		}
	}
	packagekit := func(status string) {
		write(filepath.Join(root, ".local/bridge/linux-update"), "#!/bin/sh\n[ \"$1\" = --installed ] && exit "+status+"\nexit 9\n")
	}
	// The "reg" runs of one stage: the operation and the key (and the value's name).
	stage := func() (runs []string) {
		t.Helper()
		wine.Reset(t)
		p := &prefix{Prefix: shellprefix.Prefix{Path: dest, Wine: wine.Path, Lang: "en", Env: os.Environ()}}
		linuxUpdate(p)
		for _, call := range wine.Calls(t) {
			if call.Program == "wine" {
				runs = append(runs, strings.TrimSpace(call.Args[1]+" "+call.Args[2]+" "+testkit.Value(call.Args, "/v")))
			}
		}
		return runs
	}
	const class = `HKCR\CLSID\` + linuxUpdateClsid
	item := controlPanelKey + linuxUpdateClsid
	added := filepath.Join(dest, "drive_c/w7/bin/linux-update.dll")

	packagekit("0")
	if runs := stage(); len(runs) != 0 {
		t.Errorf("without the DLL: %q", runs)
	}
	write(filepath.Join(root, ".local/bridge/linux-update.dll"), "MZ")
	packagekit("1")
	if runs := stage(); len(runs) != 0 {
		t.Errorf("without PackageKit: %q", runs)
	}
	if _, err := os.Stat(added); err == nil {
		t.Error("without PackageKit the DLL is in the prefix")
	}
	packagekit("0")
	runs := stage()
	if !slices.Contains(runs, "add "+item) || !slices.Contains(runs, "add "+class+" System.ControlPanel.Category") ||
		!slices.Contains(runs, "add "+class+`\InProcServer32 ThreadingModel`) || !slices.Contains(runs, "add "+class+`\ShellFolder Attributes`) ||
		runs[len(runs)-1] != "add "+class+" System.ApplicationName" {
		t.Errorf("with PackageKit: %q", runs)
	}
	if _, err := os.Stat(added); err != nil {
		t.Error(err)
	}
	write(filepath.Join(dest, "system.reg"), "WINE REGISTRY Version 2\n\n[Software\\\\Classes\\\\CLSID\\\\"+linuxUpdateClsid+
		"] 1\n\"System.ApplicationName\"=\""+linuxUpdateName+"\"\n")
	if runs := stage(); len(runs) != 0 {
		t.Errorf("already there: %q", runs)
	}
	packagekit("1")
	if runs, want := stage(), []string{"delete " + item, "delete " + class}; !slices.Equal(runs, want) {
		t.Errorf("PackageKit is gone: %q, want %q", runs, want)
	}
}
