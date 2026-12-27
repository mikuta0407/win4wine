package shared

import (
	"crypto/sha256"
	"encoding/hex"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"syscall"

	"win4wine/w4w/internal/xattr"
)

// Entry is a file, link or folder of a template. ID tells what is in it: the
// SHA-256 of a file, "link:" and the target of a link, "dir" for a folder.
type Entry struct {
	Path  string `json:"path"`           // below the prefix, as the shared prefix names it
	From  string `json:"from,omitempty"` // below the template, where that differs
	ID    string `json:"id"`
	Size  int64  `json:"size,omitempty"`
	Mtime int64  `json:"mtime,omitempty"`
	Mode  uint32 `json:"mode,omitempty"`
	Attr  string `json:"attr,omitempty"` // a folder's DOS attributes, as Wine keeps them
}

const dosAttributes = "user.DOSATTRIB"

func attributes(path string) string {
	value, err := xattr.Get(path, dosAttributes, false)
	if err != nil {
		return ""
	}
	return string(value)
}

func (e Entry) source() string {
	if e.From != "" {
		return e.From
	}
	return e.Path
}

// Manifest is a template's files by path in lower case.
type Manifest map[string]Entry

// skipped are the parts of a prefix that are not a shell's: the drives, the
// recovery prefix, the state of this package, Wine's record of its update
// (Prefix.record) and temporary files.
func skipped(rel string) bool {
	switch rel {
	case systemFile, "dosdevices", "recovery", stateDir, "system.reg", "user.reg", "userdef.reg", updateRecord:
		return true
	}
	// The Temp folders themselves are the template's, not what is in them.
	return filepath.Base(filepath.Dir(rel)) == "temp" &&
		(strings.HasPrefix(rel, "drive_c/users/") || strings.HasPrefix(rel, "drive_c/documents and settings/") ||
			strings.HasPrefix(rel, "drive_c/windows/")) || strings.HasPrefix(rel, "reg") && strings.HasSuffix(rel, ".tmp")
}

// identify is the ID of the file PATH, "" when there is none.
func identify(path string) (string, error) {
	info, err := os.Lstat(path)
	if os.IsNotExist(err) || isNotDir(err) {
		return "", nil
	}
	if err != nil {
		return "", err
	}
	switch {
	case info.Mode()&fs.ModeSymlink != 0:
		target, err := os.Readlink(path)
		return "link:" + target, err
	case info.IsDir():
		return "dir", nil
	}
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

func isNotDir(err error) bool {
	e, ok := err.(*fs.PathError)
	return ok && e.Err == syscall.ENOTDIR
}

// Scan is the manifest of the template DIR. KNOWN is its last one, whose IDs
// stay for files of the same size and time. MOVED are its folders that the
// shared prefix has elsewhere (Windows 2000's profiles).
//
// The Linux applications' shortcuts, which each session makes anew
// (session/linux-apps.c), are not a shell's: SKIP has them.
func Scan(dir string, known Manifest, moved []Move, skip map[string]bool) (Manifest, error) {
	return scan(dir, known, moved, skip, nil)
}

// scan is Scan; the template of all users (SYS) has links for its larger files.
func scan(dir string, known Manifest, moved []Move, skip map[string]bool, sys *system) (Manifest, error) {
	byFrom := make(map[string]Entry, len(known))
	for _, e := range known {
		byFrom[e.source()] = e
	}
	m := Manifest{}
	// A template can have a folder twice, as windows/Resources (w4w's) and
	// windows/resources (Wine's): one for Windows, by the first name here.
	spelled := map[string]string{}
	err := filepath.WalkDir(dir, func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, _ := filepath.Rel(dir, path)
		if rel == "." {
			return nil
		}
		if low := strings.ToLower(rel); skipped(low) || skip[low] {
			if d.IsDir() {
				return filepath.SkipDir
			}
			return nil
		}
		info, err := d.Info()
		if err != nil {
			return err
		}
		e := Entry{Path: rename(rel, moved)}
		if parent, ok := spelled[strings.ToLower(filepath.Dir(e.Path))]; ok {
			e.Path = parent + "/" + filepath.Base(e.Path)
		}
		if low := strings.ToLower(e.Path); d.IsDir() && spelled[low] == "" {
			spelled[low] = e.Path
		}
		if e.Path != rel {
			e.From = rel
		}
		if info.Mode().IsRegular() {
			e.Size, e.Mtime, e.Mode = info.Size(), info.ModTime().UnixNano(), uint32(info.Mode().Perm())
		}
		if sys != nil && info.Mode().IsRegular() && sys.links(rel, info.Size()) {
			e.ID, e.Size, e.Mtime, e.Mode = "link:"+filepath.Join(sys.Dir, rel), 0, 0, 0
		} else if old, ok := byFrom[rel]; ok && info.Mode().IsRegular() && len(old.ID) == 64 && old.Size == e.Size && old.Mtime == e.Mtime {
			e.ID = old.ID
		} else if e.ID, err = identify(path); err != nil {
			return err
		}
		if e.ID == "dir" {
			e.Attr = attributes(path)
		}
		key := strings.ToLower(e.Path)
		if had, ok := m[key]; ok && (had.outside() || had.ID == "dir" && e.ID != "dir" && !e.outside() ||
			strings.EqualFold(had.source(), rel)) {
			// A folder of the common layout wins over a link in its place, and
			// Wine's link to the user's own folder over both.
			return nil
		}
		m[key] = e
		return nil
	})
	if err == nil && sys != nil {
		err = sys.personal(dir, known, m)
	}
	m.spare()
	return m, err
}

// outside is whether E is a link to a folder outside of the prefix, as Wine
// makes them for the desktop, pictures and so on in the user's home.
func (e Entry) outside() bool { return strings.HasPrefix(e.ID, "link:/") }

// spare keeps a template's own files out of the user's home: Windows 2000 has
// its folder of the desktop where the common layout has the link. What is in
// there goes to the desktop of all users.
func (m Manifest) spare() {
	for low, link := range m {
		if !link.outside() {
			continue
		}
		for k, e := range m {
			rest, ok := strings.CutPrefix(k, low+"/")
			if !ok {
				continue
			}
			delete(m, k)
			const public = "drive_c/users/Public/Desktop/"
			to := strings.ToLower(public) + rest
			if _, had := m[to]; !had && filepath.Base(low) == "desktop" && rest != "desktop.ini" {
				e.From, e.Path = e.source(), public+e.Path[len(low)+1:]
				m[to] = e
			}
		}
	}
}

// find is REL below ROOT with the case that the folders on the disk have.
func find(root, rel string) string {
	path := filepath.Join(root, rel)
	if _, err := os.Lstat(path); err == nil {
		return path
	}
	path = root
	for _, part := range strings.Split(rel, "/") {
		next := filepath.Join(path, part)
		if _, err := os.Lstat(next); err != nil {
			entries, _ := os.ReadDir(path)
			for _, e := range entries {
				if strings.EqualFold(e.Name(), part) {
					next = filepath.Join(path, e.Name())
					break
				}
			}
		}
		path = next
	}
	return path
}

// install copies the template's file or link SOURCE to TARGET, which is
// replaced at once.
func install(source, target string, e Entry) error {
	return place(source, target, e, false)
}

// large is the size from which an import does not copy a file where the file
// system cannot share its blocks: both prefixes have the same file then.
const large = 1 << 20

// place is install; with LINK, a large file may become a hard link.
func place(source, target string, e Entry, link bool) error {
	if err := os.MkdirAll(filepath.Dir(target), 0o755); err != nil {
		return err
	}
	if e.ID == "dir" {
		if err := os.MkdirAll(target, 0o755); err != nil {
			return err
		}
		copyAttributes(source, target) // hidden, or with a name in desktop.ini
		return nil
	}
	temp := filepath.Join(filepath.Dir(target), ".win4wine-new")
	if err := os.Remove(temp); err != nil && !os.IsNotExist(err) {
		return err
	}
	if link, ok := strings.CutPrefix(e.ID, "link:"); ok {
		if err := os.Symlink(link, temp); err != nil {
			return err
		}
		return os.Rename(temp, target)
	}
	in, err := os.Open(source)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.OpenFile(temp, os.O_WRONLY|os.O_CREATE|os.O_EXCL, fs.FileMode(e.Mode)|0o200)
	if err != nil {
		return err
	}
	// Btrfs and XFS share the blocks of the two files until one is written to.
	if !clone(out, in) {
		if link && e.Size >= large && os.Remove(temp) == nil && os.Link(source, temp) == nil {
			out.Close()
			return os.Rename(temp, target)
		}
		if link && e.Size >= large { // no links here: the file again
			out.Close()
			return place(source, target, e, false)
		}
		_, err = io.Copy(out, in)
	}
	if e := out.Close(); err == nil {
		err = e
	}
	if err != nil {
		os.Remove(temp)
		return err
	}
	copyAttributes(source, temp)
	when := e.time()
	if err := os.Chtimes(temp, when, when); err != nil {
		return err
	}
	return os.Rename(temp, target)
}

func clone(out, in *os.File) bool {
	const ficlone = 0x40049409
	_, _, no := syscall.Syscall(syscall.SYS_IOCTL, out.Fd(), ficlone, in.Fd())
	return no == 0
}

// shares says whether place can put the large file SOURCE into DIR without a
// copy of its contents.
func shares(source, dir string) bool {
	temp := filepath.Join(dir, ".win4wine-new")
	os.Remove(temp)
	defer os.Remove(temp)
	if os.Link(source, temp) == nil {
		return true
	}
	in, err := os.Open(source)
	if err != nil {
		return false
	}
	defer in.Close()
	out, err := os.Create(temp)
	if err != nil {
		return false
	}
	defer out.Close()
	return clone(out, in)
}
