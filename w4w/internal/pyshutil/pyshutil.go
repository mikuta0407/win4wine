// Package pyshutil has Python's shutil copies and the pathlib tests and
// listings the prefix scripts use, with Python's semantics:
//
//   - CopyFile is shutil.copyfile: the contents only (a new file gets mode
//     0666 less the umask; an existing one keeps its mode).
//   - Copy is shutil.copy: CopyFile, then the mode (copymode).
//   - Copy2 is shutil.copy2: CopyFile, then CopyStat (extended attributes,
//     access and modification times to the nanosecond, mode).
//   - CopyTree is shutil.copytree(src, dst, dirs_exist_ok=...) with copy2,
//     links followed (symlinks=False), errors collected as shutil does.
//   - ScanDir and Glob list a folder in the file system's order, as
//     os.scandir and Path.glob do (os.ReadDir would sort).
package pyshutil

import (
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"syscall"
	"time"

	"win4wine/w4w/internal/xattr"
)

// CopyFile is shutil.copyfile(SOURCE, TARGET).
func CopyFile(source, target string) error {
	if same, _ := sameFile(source, target); same {
		return fmt.Errorf("%s and %s are the same file", pyRepr(source), pyRepr(target))
	}
	in, err := os.Open(source)
	if err != nil {
		return err
	}
	defer in.Close()
	if info, err := in.Stat(); err == nil && info.IsDir() {
		return &os.PathError{Op: "open", Path: source, Err: syscall.EISDIR}
	}
	out, err := os.OpenFile(target, os.O_WRONLY|os.O_CREATE|os.O_TRUNC, 0o666)
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

func pyRepr(s string) string { return "'" + strings.ReplaceAll(s, "'", `\'`) + "'" }

func sameFile(a, b string) (bool, error) {
	ia, err := os.Stat(a)
	if err != nil {
		return false, err
	}
	ib, err := os.Stat(b)
	if err != nil {
		return false, err
	}
	return os.SameFile(ia, ib), nil
}

// Copy is shutil.copy(SOURCE, TARGET): TARGET may be a folder.
func Copy(source, target string) error {
	if IsDir(target) {
		target = filepath.Join(target, filepath.Base(source))
	}
	if err := CopyFile(source, target); err != nil {
		return err
	}
	info, err := os.Stat(source)
	if err != nil {
		return err
	}
	return os.Chmod(target, info.Mode()&os.ModePerm|info.Mode()&(os.ModeSetuid|os.ModeSetgid|os.ModeSticky))
}

// Copy2 is shutil.copy2(SOURCE, TARGET).
func Copy2(source, target string) error {
	if IsDir(target) {
		target = filepath.Join(target, filepath.Base(source))
	}
	if err := CopyFile(source, target); err != nil {
		return err
	}
	return CopyStat(source, target)
}

// CopyStat is shutil.copystat(SOURCE, TARGET) following links: the
// extended attributes, the times, then the mode.
func CopyStat(source, target string) error {
	info, err := os.Stat(source)
	if err != nil {
		return err
	}
	if err := copyXattr(source, target); err != nil {
		return err
	}
	st := info.Sys().(*syscall.Stat_t)
	atime := time.Unix(int64(st.Atim.Sec), int64(st.Atim.Nsec))
	if err := os.Chtimes(target, atime, info.ModTime()); err != nil {
		return err
	}
	mode := info.Mode()&os.ModePerm | info.Mode()&(os.ModeSetuid|os.ModeSetgid|os.ModeSticky)
	return os.Chmod(target, mode)
}

// copyXattr is shutil._copyxattr: errors that mean "not supported" or "not
// allowed" are ignored.
func copyXattr(source, target string) error {
	names, err := xattr.List(source, true)
	if err != nil {
		if ignorable(err) {
			return nil
		}
		return err
	}
	for _, name := range names {
		value, err := xattr.Get(source, name, true)
		if err == nil {
			err = xattr.Set(target, name, value, true)
		}
		if err != nil && !ignorable(err) {
			return err
		}
	}
	return nil
}

func ignorable(err error) bool {
	for _, e := range []syscall.Errno{syscall.EPERM, syscall.ENOTSUP, syscall.ENODATA, syscall.EINVAL, syscall.EACCES} {
		if errors.Is(err, e) {
			return true
		}
	}
	return false
}

// CopyTreeError is shutil.Error: what failed in a copytree.
type CopyTreeError struct{ Errors []string }

func (e *CopyTreeError) Error() string {
	return "[" + strings.Join(e.Errors, ", ") + "]"
}

// CopyTree is shutil.copytree(SOURCE, TARGET, dirs_exist_ok=EXISTOK).
func CopyTree(source, target string, existOK bool) error {
	entries, err := ScanDir(source)
	if err != nil {
		return err
	}
	if !existOK && IsSymlink(target) || !existOK && Exists(target) {
		return &os.PathError{Op: "mkdir", Path: target, Err: syscall.EEXIST}
	}
	if err := os.MkdirAll(target, 0o777); err != nil {
		return err
	}
	var errs []string
	for _, e := range entries {
		src, dst := filepath.Join(source, e.Name()), filepath.Join(target, e.Name())
		var err error
		if IsDir(src) { // a link to a folder is walked into (symlinks=False)
			err = CopyTree(src, dst, existOK)
		} else {
			err = Copy2(src, dst)
		}
		if err != nil {
			var tree *CopyTreeError
			if errors.As(err, &tree) {
				errs = append(errs, tree.Errors...)
			} else {
				errs = append(errs, fmt.Sprintf("(%s, %s, %s)", pyRepr(src), pyRepr(dst), pyRepr(err.Error())))
			}
		}
	}
	if err := CopyStat(source, target); err != nil {
		errs = append(errs, fmt.Sprintf("(%s, %s, %s)", pyRepr(source), pyRepr(target), pyRepr(err.Error())))
	}
	if errs != nil {
		return &CopyTreeError{errs}
	}
	return nil
}

// ScanDir is os.scandir(DIR): its entries in the file system's order.
func ScanDir(dir string) ([]os.DirEntry, error) {
	f, err := os.Open(dir)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	return f.ReadDir(-1)
}

// Glob is Path(DIR).glob(PATTERN) for a pattern without a folder: the
// paths of the matching names in the file system's order; nothing when DIR
// cannot be listed. pathlib's '*' matches names starting with a dot too.
func Glob(dir, pattern string) []string {
	entries, err := ScanDir(dir)
	if err != nil {
		return nil
	}
	var out []string
	for _, e := range entries {
		if ok, _ := filepath.Match(pattern, e.Name()); ok {
			out = append(out, filepath.Join(dir, e.Name()))
		}
	}
	return out
}

// IsFile is Path.is_file(): a regular file, links followed.
func IsFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// IsDir is Path.is_dir(), links followed.
func IsDir(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.IsDir()
}

// Exists is Path.exists(), links followed.
func Exists(path string) bool {
	_, err := os.Stat(path)
	return err == nil
}

// IsSymlink is Path.is_symlink().
func IsSymlink(path string) bool {
	info, err := os.Lstat(path)
	return err == nil && info.Mode()&os.ModeSymlink != 0
}

// Unlink is Path.unlink(missing_ok=True).
func Unlink(path string) error {
	if err := syscall.Unlink(path); err != nil && err != syscall.ENOENT {
		return &os.PathError{Op: "unlink", Path: path, Err: err}
	}
	return nil
}

// Rglob is Path(DIR).rglob(NAME) for a plain NAME, in Python 3.14's order:
// a stack of folders (the last one found is listed next), each listed in
// the file system's order, links to folders not followed.
func Rglob(dir, name string) []string {
	var out []string
	stack := []string{dir}
	for len(stack) > 0 {
		path := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		entries, err := ScanDir(path)
		if err != nil {
			continue
		}
		for _, e := range entries {
			entry := filepath.Join(path, e.Name())
			if ok, _ := filepath.Match(name, e.Name()); ok {
				out = append(out, entry)
			}
			if e.IsDir() {
				stack = append(stack, entry)
			}
		}
	}
	return out
}

// Sorted is sorted() of paths in one folder: by name, in code point order.
func Sorted(paths []string) []string {
	out := append([]string(nil), paths...)
	sort.Slice(out, func(i, j int) bool { return out[i] < out[j] })
	return out
}
