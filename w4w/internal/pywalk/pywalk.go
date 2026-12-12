// Package pywalk is Python's os.walk(top) top-down without following
// symbolic links: names in the directory's own order (not sorted), a
// symbolic link to a folder among the folders but not walked into,
// unreadable folders skipped, and the caller may prune the folders.
package pywalk

import (
	"os"
	"strings"
)

// Join is os.path.join(a, b) for a relative B.
func Join(a, b string) string {
	if a == "" || strings.HasSuffix(a, "/") {
		return a + b
	}
	return a + "/" + b
}

// Walk calls FN for TOP and each folder below it, as os.walk yields them.
// FN may change *DIRS to choose the folders walked into.
func Walk(top string, fn func(dir string, dirs *[]string, files []string)) {
	stack := []string{top}
	for len(stack) > 0 {
		dir := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		f, err := os.Open(dir)
		if err != nil {
			continue
		}
		entries, err := f.ReadDir(-1)
		f.Close()
		if err != nil {
			continue
		}
		var dirs, files []string
		for _, e := range entries {
			isDir := false
			switch t := e.Type(); {
			case t.IsDir():
				isDir = true
			case t&os.ModeSymlink != 0:
				if info, err := os.Stat(Join(dir, e.Name())); err == nil {
					isDir = info.IsDir()
				}
			}
			if isDir {
				dirs = append(dirs, e.Name())
			} else {
				files = append(files, e.Name())
			}
		}
		fn(dir, &dirs, files)
		for i := len(dirs) - 1; i >= 0; i-- {
			path := Join(dir, dirs[i])
			if info, err := os.Lstat(path); err == nil && info.Mode()&os.ModeSymlink != 0 {
				continue
			}
			stack = append(stack, path)
		}
	}
}
