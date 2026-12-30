package xputil

import (
	"os"
	"path/filepath"
	"strings"

	"win4wine/w4w/internal/pyshutil"
)

// StageHelp puts the help files of FOLDER (`w4w extract`'s help group), if it
// is there, into windows\help of the drive ROOT, where Wine's winhlp32 looks
// for them. The folder, and a file that is there already (the accessories
// bring some), keep their names when they differ only in case.
func StageHelp(folder, root string) error {
	files, err := os.ReadDir(folder)
	if os.IsNotExist(err) {
		return nil
	} else if err != nil {
		return err
	}
	windows := filepath.Join(root, "windows")
	target := filepath.Join(windows, sameName(windows, "help"))
	if err := os.MkdirAll(target, 0o777); err != nil {
		return err
	}
	for _, file := range files {
		if err := pyshutil.CopyFile(filepath.Join(folder, file.Name()), filepath.Join(target, sameName(target, file.Name()))); err != nil {
			return err
		}
	}
	return nil
}

// sameName is the entry of FOLDER that has NAME in any case, or NAME.
func sameName(folder, name string) string {
	entries, _ := os.ReadDir(folder)
	for _, entry := range entries {
		if strings.EqualFold(entry.Name(), name) {
			return entry.Name()
		}
	}
	return name
}
