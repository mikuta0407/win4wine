// Package files has the file tests, copies and listings that the commands
// share. Copies and listings panic when they fail.
package files

import (
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/xattr"
)

func must(err error) {
	if err != nil {
		panic(err)
	}
}

// IsFile is whether PATH is a regular file, or a link to one.
func IsFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// IsDir is whether PATH is a folder, or a link to one.
func IsDir(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.IsDir()
}

// Exists is whether there is something at PATH; not for a broken link.
func Exists(path string) bool {
	_, err := os.Stat(path)
	return err == nil
}

// IsSymlink is whether PATH is a symbolic link.
func IsSymlink(path string) bool {
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&fs.ModeSymlink != 0
}

// Remove removes the file at PATH if there is one.
func Remove(path string) {
	if err := os.Remove(path); !os.IsNotExist(err) {
		must(err)
	}
}

// Copy copies the contents of SOURCE; a TARGET that exists keeps its mode.
func Copy(source, target string) {
	data, err := os.ReadFile(source)
	must(err)
	must(os.WriteFile(target, data, 0o666))
}

// CopyAttributes copies the mode, the times and the extended attributes that
// TARGET's file system takes.
func CopyAttributes(source, target string) {
	info, err := os.Stat(source)
	must(err)
	names, _ := xattr.List(source, true)
	for _, name := range names {
		if value, err := xattr.Get(source, name, true); err == nil {
			_ = xattr.Set(target, name, value, true)
		}
	}
	atime := info.Sys().(*syscall.Stat_t).Atim
	must(os.Chtimes(target, time.Unix(int64(atime.Sec), int64(atime.Nsec)), info.ModTime()))
	must(os.Chmod(target, info.Mode()))
}

// Clone is Copy and CopyAttributes.
func Clone(source, target string) {
	Copy(source, target)
	CopyAttributes(source, target)
}

// CopyTree clones the files of SOURCE, links followed, into TARGET, which may
// exist.
func CopyTree(source, target string) {
	entries, err := os.ReadDir(source)
	must(err)
	must(os.MkdirAll(target, 0o777))
	for _, entry := range entries {
		from, to := filepath.Join(source, entry.Name()), filepath.Join(target, entry.Name())
		if IsDir(from) {
			CopyTree(from, to)
		} else {
			Clone(from, to)
		}
	}
	CopyAttributes(source, target)
}

// List is the paths of the entries of DIR, sorted.
func List(dir string) []string {
	entries, err := os.ReadDir(dir)
	must(err)
	paths := make([]string, len(entries))
	for i, e := range entries {
		paths[i] = filepath.Join(dir, e.Name())
	}
	return paths
}

// Sort sorts PATHS part by part: a folder's files are together.
func Sort(paths []string) {
	slices.SortStableFunc(paths, func(a, b string) int {
		return slices.Compare(strings.Split(a, "/"), strings.Split(b, "/"))
	})
}

// Glob is the paths below DIR that match PATTERN, names separated by slashes
// ("*.dll", "*/*.mui"), sorted; none when DIR cannot be read. Unlike
// filepath.Glob, it takes DIR as it is written.
func Glob(dir, pattern string) []string {
	matches := []string{dir}
	for _, part := range strings.Split(pattern, "/") {
		var next []string
		for _, m := range matches {
			entries, _ := os.ReadDir(m)
			for _, e := range entries {
				if ok, _ := filepath.Match(part, e.Name()); ok {
					next = append(next, filepath.Join(m, e.Name()))
				}
			}
		}
		matches = next
	}
	Sort(matches)
	return matches
}

// Find is ROOT joined with the slash-separated PATH, each part in the case
// that it has on disk; what is not there keeps its own.
func Find(root, path string) string {
	for _, part := range strings.Split(path, "/") {
		if found := filepath.Join(root, part); !Exists(found) && !IsSymlink(found) {
			entries, _ := os.ReadDir(root)
			for _, e := range entries {
				if strings.EqualFold(e.Name(), part) {
					part = e.Name()
					break
				}
			}
		}
		root = filepath.Join(root, part)
	}
	return root
}

// Resolve is the absolute path of PATH with its symbolic links followed, as
// far as it exists.
func Resolve(path string) string {
	path, err := filepath.Abs(path)
	must(err)
	real, err := filepath.EvalSymlinks(path)
	if err != nil {
		return filepath.Join(Resolve(filepath.Dir(path)), filepath.Base(path))
	}
	return real
}

// ResolveExisting is Resolve for a PATH that must exist.
func ResolveExisting(path string) string {
	_, err := os.Stat(path)
	must(err)
	return Resolve(path)
}
