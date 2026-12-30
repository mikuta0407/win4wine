package extract

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/testkit"
)

// SP2 media is refused before anything is written, for a new extraction and for
// files added to one.
func TestRunRefusesServicePack2(t *testing.T) {
	source := t.TempDir()
	for _, name := range []string{"EXPLORER.EXE", "system32/shell32.dll"} {
		p := filepath.Join(source, name)
		if err := os.MkdirAll(filepath.Dir(p), 0o777); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(p, testkit.FilePE(0x407, [4]uint16{6, 0, 2900, 2180}), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	for _, only := range [][]string{nil, {"cpl"}} {
		parent := t.TempDir()
		func() {
			defer func() {
				e, ok := recover().(*exit.Error)
				if !ok || e.Code != 1 || !strings.Contains(e.Msg, "Windows XP with Service Pack 2") {
					t.Errorf("only %q: %v", only, e)
				}
			}()
			run(source, filepath.Join(parent, "assets"), only)
		}()
		if entries, _ := os.ReadDir(parent); len(entries) != 0 {
			t.Errorf("only %q: left %v", only, entries)
		}
	}
}
