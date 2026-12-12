package media

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"win4wine/w4w/internal/testkit"
)

// assets is an extraction whose shell32.dll has its version resource in LANGID.
func assets(t *testing.T, langid uint32) string {
	t.Helper()
	dir := t.TempDir()
	if err := os.MkdirAll(filepath.Join(dir, "system32"), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, "system32/shell32.dll"), testkit.VersionPE(langid), 0o666); err != nil {
		t.Fatal(err)
	}
	return dir
}

func TestLanguage(t *testing.T) {
	for langid, want := range map[uint32]string{0x411: "ja", 0x409: "en", 0x407: "de"} {
		dir := assets(t, langid)
		if got, err := Language(dir); err != nil || got != want {
			t.Errorf("%#x: Language = %q, %v", langid, got, err)
		}
		if got, err := Warning(dir); err != nil || got != "" {
			t.Errorf("%#x: Warning = %q, %v", langid, got, err)
		}
		if !strings.HasPrefix(Locales[want], want+"_") {
			t.Errorf("Locales[%s] = %q", want, Locales[want])
		}
	}
}

// French XP's shell32: set up as English XP, with a warning.
func TestUntestedLanguage(t *testing.T) {
	dir := assets(t, 0x40c)
	if got, err := Language(dir); err != nil || got != "en" {
		t.Errorf("Language = %q, %v", got, err)
	}
	if got, err := Warning(dir); err != nil || !strings.Contains(got, "0x040c") {
		t.Errorf("Warning = %q, %v", got, err)
	}
}
