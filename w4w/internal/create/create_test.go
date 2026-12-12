package create

import (
	"os"
	"path/filepath"
	"reflect"
	"testing"

	"win4wine/w4w/internal/testkit"
)

// A new prefix seeds Wine's synthetic bold/italic policy only where the
// prefix has no preference yet. A stand-in wine; Japanese XP's files as
// empty stand-ins (shell32.dll a PE file with a Japanese version resource).
func TestFreshSeedKeepsExistingPreference(t *testing.T) {
	for _, existing := range []bool{false, true} {
		base := t.TempDir()
		assets, dest := filepath.Join(base, "assets"), filepath.Join(base, "prefix")
		wine := testkit.Install(t, filepath.Join(base, "runtime"))
		files := map[string][]byte{
			"assets/windows/explorer.exe":                           nil,
			"assets/fonts/msgothic.ttc":                             nil,
			"assets/themes/Luna/luna.msstyles":                      nil,
			"assets/manifest.json":                                  []byte(`[{"fixture": true}]`),
			"assets/system32/shell32.dll":                           testkit.VersionPE(0x411),
			"runtime/lib/wine/i386-windows/win4wine-controls.dll":   nil,
			"runtime/lib/wine/x86_64-windows/win4wine-controls.dll": nil,
			"checkout/.local/bridge/theme-settings.exe":             nil,
		}
		for _, name := range []string{"shdocvw", "browseui", "shlwapi", "comctl32", "linkinfo", "browselc", "shdoclc"} {
			files["assets/system32/"+name+".dll"] = nil
		}
		for name, data := range files {
			path := filepath.Join(base, name)
			if err := os.MkdirAll(filepath.Dir(path), 0o777); err != nil {
				t.Fatal(err)
			}
			if err := os.WriteFile(path, data, 0o666); err != nil {
				t.Fatal(err)
			}
		}
		t.Setenv("W4W_ROOT", filepath.Join(base, "checkout"))
		query := "1"
		if existing {
			query = "0"
		}
		t.Setenv("FAKE_WINE_QUERY", query)
		if err := Create(assets, dest, base, wine.Path); err != nil {
			t.Fatalf("existing=%v: %v", existing, err)
		}
		var writes []string
		for _, call := range wine.Calls(t) {
			if len(call.Args) > 1 && call.Args[0] == "reg" && call.Args[1] == "add" &&
				testkit.Value(call.Args, "/v") == "AntialiasFakeBoldOrItalic" {
				writes = append(writes, testkit.Value(call.Args, "/d"))
			}
		}
		var want []string
		if !existing {
			want = []string{"N"}
		}
		if !reflect.DeepEqual(writes, want) {
			t.Errorf("existing=%v: %q", existing, writes)
		}
	}
}
