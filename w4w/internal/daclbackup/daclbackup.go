// Package daclbackup is `w4w dacl-backup`, the port of tools/dacl-backup.py:
// save and restore Wine's stored access lists (the extended attribute
// user.wine.dacl) under a folder.
package daclbackup

import (
	"bufio"
	"encoding/hex"
	"fmt"
	"os"
	"strings"
	"syscall"
	"unicode/utf8"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/pywalk"
	"win4wine/w4w/internal/xattr"
)

const usage = `Saves and restores Wine's stored access lists (the extended attribute user.wine.dacl) under a folder.

  w4w dacl-backup save FILE [FOLDER]     every list under FOLDER (default: the home folder) into FILE
  w4w dacl-backup restore FILE           puts the lists of FILE back where their paths still exist

getfacl does not save these lists. FILE is one JSON line per path: {"path": ..., "value": hex}. Only the file
system of FOLDER is walked; symbolic links are not followed. Run it as the user whose files they are.
`

// Attribute is the extended attribute saved.
const Attribute = "user.wine.dacl"

func device(path string) (uint64, error) {
	info, err := os.Lstat(path)
	if err != nil {
		return 0, err
	}
	return uint64(info.Sys().(*syscall.Stat_t).Dev), nil
}

func save(target, folder string) error {
	out, err := os.Create(target)
	if err != nil {
		return err
	}
	defer out.Close()
	w := bufio.NewWriter(out)
	dev, err := device(folder)
	if err != nil {
		return err
	}
	count := 0
	pywalk.Walk(folder, func(dir string, dirs *[]string, files []string) {
		var kept []string
		for _, d := range *dirs {
			dv, err := device(pywalk.Join(dir, d))
			if err != nil {
				panic(err)
			}
			if dv == dev {
				kept = append(kept, d)
			}
		}
		*dirs = kept
		for _, name := range append(append([]string(nil), kept...), files...) {
			path := pywalk.Join(dir, name)
			value, err := xattr.Get(path, Attribute, false)
			if err != nil {
				continue
			}
			obj := pyjson.NewObject("path", path, "value", hex.EncodeToString(value))
			w.WriteString(pyjson.Dumps(obj) + "\n")
			count++
		}
	})
	if err := w.Flush(); err != nil {
		return err
	}
	fmt.Printf("%d lists saved in %s\n", count, target)
	return nil
}

func restore(source string) int {
	data, err := os.ReadFile(source)
	if err != nil {
		panic(err)
	}
	if !utf8.Valid(data) {
		panic(fmt.Errorf("%s: 'utf-8' codec can't decode the file", source))
	}
	count, missing := 0, 0
	for _, line := range pystr.SplitLines(string(data)) {
		parsed, err := pyjson.Loads([]byte(line))
		if err != nil {
			panic(err)
		}
		entry, ok := parsed.(*pyjson.Object)
		if !ok {
			panic(fmt.Errorf("TypeError: an entry is not an object: %s", line))
		}
		path, ok1 := get(entry, "path").(string)
		value, ok2 := get(entry, "value").(string)
		if !ok1 || !ok2 {
			panic(fmt.Errorf("TypeError: path and value must be strings: %s", line))
		}
		raw, err := fromhex(value)
		if err != nil {
			panic(err)
		}
		if err := xattr.Set(path, Attribute, raw, false); err != nil {
			missing++
			errno, _ := err.(syscall.Errno)
			fmt.Fprintf(os.Stderr, "%s: %s\n", path, exit.Strerror(errno))
			continue
		}
		count++
	}
	fmt.Printf("%d lists restored, %d not\n", count, missing)
	if missing > 0 {
		return 1
	}
	return 0
}

// get is entry[key]: a missing key stops the script (KeyError).
func get(entry *pyjson.Object, key string) any {
	v, ok := entry.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	return v
}

// fromhex is bytes.fromhex: pairs of hex digits, with ASCII whitespace
// allowed between pairs (not inside one).
func fromhex(s string) ([]byte, error) {
	var out []byte
	digit := func(c byte) (byte, bool) {
		switch {
		case c >= '0' && c <= '9':
			return c - '0', true
		case c >= 'a' && c <= 'f':
			return c - 'a' + 10, true
		case c >= 'A' && c <= 'F':
			return c - 'A' + 10, true
		}
		return 0, false
	}
	for i := 0; i < len(s); {
		if strings.IndexByte(" \t\n\r\v\f", s[i]) >= 0 {
			i++
			continue
		}
		hi, ok := digit(s[i])
		if !ok || i+1 >= len(s) {
			return nil, fmt.Errorf("ValueError: non-hexadecimal number found in fromhex() arg at position %d", i)
		}
		lo, ok := digit(s[i+1])
		if !ok {
			return nil, fmt.Errorf("ValueError: non-hexadecimal number found in fromhex() arg at position %d", i+1)
		}
		out = append(out, hi<<4|lo)
		i += 2
	}
	return out, nil
}

// Main runs `w4w dacl-backup save FILE [FOLDER]` or `w4w dacl-backup restore FILE`.
func Main(args []string) int {
	if (len(args) == 2 || len(args) == 3) && args[0] == "save" {
		folder := ""
		if len(args) == 3 {
			folder = args[2]
		} else {
			home, err := os.UserHomeDir()
			if err != nil {
				home = "~"
			}
			folder = home
		}
		if err := save(args[1], folder); err != nil {
			panic(err)
		}
		return 0
	}
	if len(args) == 2 && args[0] == "restore" {
		return restore(args[1])
	}
	fmt.Fprint(os.Stderr, usage+"\n")
	return 2
}
