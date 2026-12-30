package shellprefix

import (
	"os"
	"path/filepath"
	"testing"

	"win4wine/w4w/internal/xattr"
)

func TestMarkFolders(t *testing.T) {
	prefix, home := t.TempDir(), t.TempDir()
	folder := func(path, attributes string, ini bool) {
		t.Helper()
		if err := os.MkdirAll(path, 0o755); err != nil {
			t.Fatal(err)
		}
		if ini {
			if err := os.WriteFile(filepath.Join(path, "desktop.ini"), nil, 0o644); err != nil {
				t.Fatal(err)
			}
		}
		if attributes != "" && xattr.Set(path, dosAttributes, []byte(attributes), false) != nil {
			t.Skip("no extended attributes here")
		}
	}
	const windows = "/AppData/Roaming/Microsoft/Windows/"
	tests := []struct {
		path, before string
		ini          bool
		after        string
	}{
		{"users/Public", "0x0", true, "0x4"},
		{"users/Public/Music", "0x0\x00", true, "0x4"},
		{"users/me/マイ ドキュメント/マイ ビデオ", "0x0", true, "0x4"},
		{"users/me" + windows + "Start Menu", "0x0", true, "0x4"},
		{"ProgramData/Microsoft/Windows/Start Menu", "0x0", true, "0x4"},
		{"users/me/Links", "0x1", true, "0x1"},     // read-only as in Windows 7
		{"users/me/Hidden", "0x2", true, "0x2"},    // set by someone
		{"users/me/Mine", "", true, ""},            // not shell32's
		{"users/me/Contacts", "0x0", false, "0x0"}, // no desktop.ini
		{"windows/Fonts", "0x0", true, "0x0"},      // not a user's
	}
	for _, c := range tests {
		folder(filepath.Join(prefix, "drive_c", c.path), c.before, c.ini)
	}
	folder(home, "0x0", true)
	if err := os.Symlink(home, filepath.Join(prefix, "drive_c/users/me/Documents")); err != nil {
		t.Fatal(err)
	}
	MarkFolders(prefix)
	get := func(path string) string {
		value, _ := xattr.Get(path, dosAttributes, false)
		return string(value)
	}
	for _, c := range tests {
		if got := get(filepath.Join(prefix, "drive_c", c.path)); got != c.after {
			t.Errorf("%s: %q, not %q", c.path, got, c.after)
		}
	}
	if got := get(home); got != "0x0" {
		t.Errorf("the user's home behind a link: %q", got)
	}
	MarkFolders(filepath.Join(prefix, "none"))
}
