package xpcomponents

import (
	"os"
	"path/filepath"
	"testing"
)

// Windows 7's shell writes C:\Users into the registry, while Wine's folder is
// "users": the templates must not go to a second folder.
func TestTemplatesInTheFolderOnDisk(t *testing.T) {
	prefix := t.TempDir()
	profile := filepath.Join(prefix, "drive_c/users/me/AppData/Roaming")
	if err := os.MkdirAll(profile, 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(filepath.Join(prefix, "dosdevices"), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("../drive_c", filepath.Join(prefix, "dosdevices/c:")); err != nil {
		t.Fatal(err)
	}
	value := `"Templates"="C:\\Users\\Me\\AppData\\Roaming\\Microsoft\\Windows\\Templates"` + "\n"
	if err := os.WriteFile(filepath.Join(prefix, "user.reg"), []byte(value), 0o644); err != nil {
		t.Fatal(err)
	}
	want := filepath.Join(prefix, "dosdevices/c:/users/me/AppData/Roaming/Microsoft/Windows/Templates")
	if got := Templates(prefix, "me"); got != want {
		t.Errorf("Templates = %s, want %s", got, want)
	}
}
