package xputil

import (
	"os"
	"path/filepath"
	"testing"
)

func TestStageHelp(t *testing.T) {
	folder, root := t.TempDir(), t.TempDir()
	write := func(path, text string) {
		t.Helper()
		if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(text), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	write(filepath.Join(folder, "windows.hlp"), "new")
	write(filepath.Join(folder, "taskmgr.hlp"), "new")
	write(filepath.Join(root, "windows/help/TASKMGR.HLP"), "old")
	if err := StageHelp(folder, root); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"windows.hlp", "TASKMGR.HLP"} {
		if data, err := os.ReadFile(filepath.Join(root, "windows/help", name)); err != nil || string(data) != "new" {
			t.Errorf("%s: %q, %v", name, data, err)
		}
	}
	entries, err := os.ReadDir(filepath.Join(root, "windows/help"))
	if err != nil || len(entries) != 2 {
		t.Errorf("%d files, %v", len(entries), err)
	}
	if err := StageHelp(filepath.Join(folder, "none"), root); err != nil {
		t.Errorf("without help files: %v", err)
	}
}
