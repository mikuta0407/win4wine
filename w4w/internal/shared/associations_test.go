package shared

import (
	"os"
	"path/filepath"
	"testing"
)

func TestForgetAssociations(t *testing.T) {
	data := t.TempDir()
	write := func(path, text string) {
		path = filepath.Join(data, path)
		if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	ours := `Exec=env "WINEPREFIX=/w4w/.local/shells/xp" wine start /ProgIDOpen "x" %f`
	other := `Exec=env "WINEPREFIX=/home/u/.wine" wine start /ProgIDOpen "x" %f`
	write("applications/wine-extension-bfc.desktop", ours)
	write("applications/wine-protocol-search.desktop", ours)
	write("mime/packages/x-wine-extension-bfc.xml", "")
	write("applications/wine-extension-chm.desktop", other)
	write("mime/packages/x-wine-extension-chm.xml", "")
	write("applications/mine.desktop", ours)
	forgetAssociations(data, "/w4w/.local")
	for path, want := range map[string]bool{
		"applications/wine-extension-bfc.desktop":   false,
		"applications/wine-protocol-search.desktop": false,
		"mime/packages/x-wine-extension-bfc.xml":    false,
		"applications/wine-extension-chm.desktop":   true,
		"mime/packages/x-wine-extension-chm.xml":    true,
		"applications/mine.desktop":                 true,
	} {
		if _, err := os.Stat(filepath.Join(data, path)); (err == nil) != want {
			t.Errorf("%s: there %v, want %v", path, err == nil, want)
		}
	}
}
