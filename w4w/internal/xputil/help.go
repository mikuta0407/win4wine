package xputil

import (
	"os"
	"path/filepath"

	"win4wine/w4w/internal/files"
)

// StageHelp puts the help files of FOLDER (`w4w extract`'s help group), if it
// is there, into windows\help of the drive ROOT, where Wine's winhlp32 looks
// for them. The folder, and a file that is there already (the accessories
// bring some), keep their names when they differ only in case.
func StageHelp(folder, root string) error {
	help, err := os.ReadDir(folder)
	if os.IsNotExist(err) {
		return nil
	} else if err != nil {
		return err
	}
	target := files.Find(root, "windows/help")
	if err := os.MkdirAll(target, 0o777); err != nil {
		return err
	}
	for _, file := range help {
		files.Copy(filepath.Join(folder, file.Name()), files.Find(target, file.Name()))
	}
	return nil
}
