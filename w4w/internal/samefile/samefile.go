// Package samefile tells whether a staged file is still the same as its
// source, without reading both.
//
// `w4w stage` checks some 80 files before each session. Reading them all
// was 134 MB at every login: 6 s on the EeePC's hard disk. `w4w win7 stage`
// read 569 MB, `w4w win2k stage` 176 MB. A pair found equal
// is remembered in PREFIX/.staged.json with both files' size, times and
// inode; while those stay the same, the pair is equal. Anything that writes
// or replaces a file (Wine's prefix update, bridge-wm/build.sh) changes its
// ctime, which programs cannot set, and then the contents are compared again.
// Without Use(), or with the file gone or broken, contents are always
// compared.
//
// Callers of Use must call Save before they end (defer samefile.Save()).
package samefile

import (
	"bytes"
	"crypto/md5"
	"encoding/hex"
	"encoding/json"
	"io"
	"os"
	"path/filepath"
	"syscall"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
)

// Name is the file that keeps the pairs, in the prefix.
const Name = ".staged.json"

// stamp is a file's size, times and inode.
type stamp [4]int64

// entry is what is remembered: a pair's stamps, or a file's own and its MD5.
type entry struct {
	Stamps [2]stamp
	MD5    string `json:",omitempty"`
}

var (
	compare = Equal // reads both files; the tests count its calls
	store   string  // the file that keeps the pairs; "" without Use
	pairs   = map[string]entry{}
	changed bool
)

func stampOf(path string) (stamp, error) {
	info, err := os.Stat(path)
	if err != nil {
		return stamp{}, err
	}
	s := info.Sys().(*syscall.Stat_t)
	return stamp{info.Size(), s.Mtim.Nano(), s.Ctim.Nano(), int64(s.Ino)}, nil
}

// Equal compares the contents.
func Equal(source, target string) (bool, error) {
	a, err := os.Stat(source)
	if err != nil {
		return false, err
	}
	b, err := os.Stat(target)
	if err != nil {
		return false, err
	}
	if a.Size() != b.Size() {
		return false, nil
	}
	one, err := os.Open(source)
	if err != nil {
		return false, err
	}
	defer one.Close()
	other, err := os.Open(target)
	if err != nil {
		return false, err
	}
	defer other.Close()
	p, q := make([]byte, 1<<16), make([]byte, 1<<16)
	for {
		n, err1 := io.ReadFull(one, p)
		m, err2 := io.ReadFull(other, q)
		if err1 != nil && err1 != io.EOF && err1 != io.ErrUnexpectedEOF {
			return false, err1
		}
		if err2 != nil && err2 != io.EOF && err2 != io.ErrUnexpectedEOF {
			return false, err2
		}
		if !bytes.Equal(p[:n], q[:m]) {
			return false, nil
		}
		if n == 0 {
			return true, nil
		}
	}
}

// Use remembers the equal pairs in PREFIX from now on. A store that cannot be
// read, such as one of an earlier version, counts as empty.
func Use(prefix string) {
	store, changed = filepath.Join(prefix, Name), false
	found, err := jsonfile.Load[map[string]entry](store)
	if err != nil || found == nil {
		found = map[string]entry{}
	}
	pairs = found
}

// Save writes the pairs when they changed; a failure only makes the next
// check slower.
func Save() {
	if store == "" || !changed {
		return
	}
	temporary := store + ".tmp"
	text, err := json.Marshal(pairs)
	if err != nil || os.WriteFile(temporary, text, 0o666) != nil || os.Rename(temporary, store) != nil {
		return
	}
	changed = false
}

func remember(key string, e entry) {
	if store != "" {
		pairs[key], changed = e, true
	}
}

// MD5 is the MD5 of a file's contents in hexadecimal, remembered like the
// pairs.
func MD5(path string) (string, error) {
	now, err := stampOf(path)
	if err != nil {
		return "", err
	}
	key := "md5\n" + path
	if old := pairs[key]; store != "" && old.MD5 != "" && old.Stamps[0] == now {
		return old.MD5, nil
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	digest := md5.Sum(data)
	sum := hex.EncodeToString(digest[:])
	remember(key, entry{[2]stamp{now}, sum})
	return sum, nil
}

// Same is whether both are files with the same contents. It panics when they
// cannot be read.
func Same(source, target string) bool {
	same, err := Check(source, target)
	if err != nil {
		panic(err)
	}
	return same
}

// Check is Same with the error of a file that cannot be read.
func Check(source, target string) (bool, error) {
	one, err1 := stampOf(source)
	other, err2 := stampOf(target)
	if err1 != nil || err2 != nil {
		return false, nil
	}
	key, now := source+"\n"+target, entry{Stamps: [2]stamp{one, other}}
	old, known := pairs[key]
	if store != "" && known && old == now {
		return true, nil
	}
	if files.IsFile(source) && files.IsFile(target) {
		if equal, err := compare(source, target); err != nil {
			return false, err
		} else if equal {
			remember(key, now)
			return true, nil
		}
	}
	if known {
		delete(pairs, key)
		changed = true
	}
	return false, nil
}
