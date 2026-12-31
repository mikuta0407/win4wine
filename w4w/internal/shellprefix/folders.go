package shellprefix

import (
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/xattr"
)

const dosAttributes = "user.DOSATTRIB"

// MarkFolders marks the folders to which Windows 7's and ReactOS's shell32 gave
// a desktop.ini as system folders. The shells read a desktop.ini (the folder's
// name and icon) only in read-only or system folders. shell32 makes its folders
// read-only, which Wine does not keep on a folder outside of Windows 7's
// session: it records no attributes, "0x0". Folders without that record are
// not shell32's, and links (to the user's home) are not followed.
func MarkFolders(prefix string) {
	drive := filepath.Join(prefix, "drive_c")
	markBelow(filepath.Join(drive, "users"), 3)
	for _, user := range subfolders(filepath.Join(drive, "users")) {
		markBelow(filepath.Join(user, "AppData/Roaming/Microsoft/Windows"), 1)
	}
	markBelow(filepath.Join(drive, "ProgramData/Microsoft/Windows"), 1)
}

// markBelow marks the folders up to DEPTH levels below DIR.
func markBelow(dir string, depth int) {
	for _, folder := range subfolders(dir) {
		value, err := xattr.Get(folder, dosAttributes, false)
		if err == nil && strings.TrimRight(string(value), "\x00") == "0x0" && files.IsFile(filepath.Join(folder, "desktop.ini")) {
			_ = xattr.Set(folder, dosAttributes, []byte("0x4"), false)
		}
		if depth > 1 {
			markBelow(folder, depth-1)
		}
	}
}

// subfolders are the folders in DIR, without links; none when it cannot be read.
func subfolders(dir string) []string {
	entries, _ := os.ReadDir(dir)
	var out []string
	for _, e := range entries {
		if e.IsDir() {
			out = append(out, filepath.Join(dir, e.Name()))
		}
	}
	return out
}
