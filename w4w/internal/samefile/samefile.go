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
	"math/big"
	"os"
	"path/filepath"
	"strings"
	"syscall"

	"win4wine/w4w/internal/pyjson"
)

// Name is the file that keeps the pairs, in the prefix.
const Name = ".staged.json"

var (
	compare = Equal // reads both files; the tests count its calls
	store   string  // the file that keeps the pairs; "" without Use
	pairs   = pyjson.NewObject()
	changed bool
)

func stamp(path string) ([]any, error) {
	info, err := os.Stat(path)
	if err != nil {
		return nil, err
	}
	s := info.Sys().(*syscall.Stat_t)
	return []any{info.Size(), s.Mtim.Nano(), s.Ctim.Nano(), int64(s.Ino)}, nil
}

// Equal compares the contents. Not filecmp.cmp: it remembers a result by
// size and mtime within a process, also with shallow=False.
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

// Use remembers the equal pairs in PREFIX from now on.
func Use(prefix string) {
	store, pairs, changed = filepath.Join(prefix, Name), pyjson.NewObject(), false
	if found, err := pyjson.Load(store); err == nil {
		if o, ok := found.(*pyjson.Object); ok {
			pairs = o
		}
	}
}

// Save writes the pairs when they changed; a failure only makes the next
// check slower.
func Save() {
	if store == "" || !changed {
		return
	}
	temporary := store + ".tmp"
	text := pyjson.DumpsOpts(pairs, pyjson.Options{Indent: 0, SortKeys: true})
	if err := os.WriteFile(temporary, []byte(text), 0o666); err != nil {
		return
	}
	if err := os.Rename(temporary, store); err != nil {
		return
	}
	changed = false
}

// MD5 is the MD5 of a file's contents in hexadecimal, remembered like the
// pairs.
func MD5(path string) (string, error) {
	now, err := stamp(path)
	if err != nil {
		return "", err
	}
	key := "md5\n" + path
	if store != "" {
		if old, ok := pairs.Get(key); ok {
			if list, ok := old.([]any); ok && len(list) == 2 {
				if sum, ok := list[1].(string); ok && sameStamp(list[0], now) {
					return sum, nil
				}
			}
		}
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	digest := md5.Sum(data)
	sum := hex.EncodeToString(digest[:])
	if store != "" {
		pairs.Set(key, []any{numbers(now), sum})
		changed = true
	}
	return sum, nil
}

// sameStamps is whether a remembered value equals the stamps: two lists of
// four integers, compared as Python compares them (1.0 == 1).
func sameStamps(value any, stamps [2][]any) bool {
	outer, ok := value.([]any)
	if !ok || len(outer) != 2 {
		return false
	}
	for k, item := range outer {
		if !sameStamp(item, stamps[k]) {
			return false
		}
	}
	return true
}

func sameStamp(value any, stamp []any) bool {
	list, ok := value.([]any)
	if !ok || len(list) != len(stamp) {
		return false
	}
	for i, v := range list {
		if !pyEqualInt(v, stamp[i].(int64)) {
			return false
		}
	}
	return true
}

// numbers is a stamp as the store has it.
func numbers(stamp []any) []any {
	list := make([]any, len(stamp))
	for i, n := range stamp {
		list[i] = json.Number(itoa(n.(int64)))
	}
	return list
}

// pyEqualInt is Python's v == want for a value json.loads gave: exact for
// ints and floats (True and False count as 1 and 0).
func pyEqualInt(v any, want int64) bool {
	switch n := v.(type) {
	case bool:
		return (want == 1 && n) || (want == 0 && !n)
	case json.Number:
		s := string(n)
		if !strings.ContainsAny(s, ".eEIN") {
			got, ok := new(big.Int).SetString(s, 10)
			return ok && got.IsInt64() && got.Int64() == want
		}
		f, _, err := big.ParseFloat(s, 10, 53, big.ToNearestEven)
		if err != nil || f.IsInf() {
			return false
		}
		return f.Cmp(new(big.Float).SetInt64(want)) == 0
	}
	return false
}

func isFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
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
	one, err := stamp(source)
	if err != nil {
		return false, nil
	}
	other, err := stamp(target)
	if err != nil {
		return false, nil
	}
	stamps := [2][]any{one, other}
	key := source + "\n" + target
	if store != "" {
		if old, ok := pairs.Get(key); ok && sameStamps(old, stamps) {
			return true, nil
		}
	}
	equal := false
	if isFile(source) && isFile(target) {
		var err error
		equal, err = compare(source, target)
		if err != nil {
			return false, err
		}
	}
	if !equal {
		if old, ok := pairs.Get(key); ok {
			pairs.Delete(key)
			if old != nil {
				changed = true
			}
		}
		return false, nil
	}
	if store != "" {
		var list []any
		for _, st := range stamps {
			list = append(list, numbers(st))
		}
		pairs.Set(key, list)
		changed = true
	}
	return true, nil
}

func itoa(n int64) string {
	b, _ := json.Marshal(n)
	return string(b)
}
