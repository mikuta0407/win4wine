package shared

import (
	"bytes"
	"encoding/binary"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
	"time"
	"unicode/utf16"
)

var le = binary.LittleEndian

const description = 0x04

// lnk is a shortcut of these parts; info and the strings are left out when nil
// or empty, and the item list when there is no item.
type lnk struct {
	items                 [][]byte
	info                  []byte
	description, relative string
	blocks                [][]byte
}

func (l lnk) bytes() []byte {
	out := make([]byte, linkHeader)
	le.PutUint32(out, linkHeader)
	flags := uint32(isUnicode)
	if l.items != nil {
		flags |= hasIDList
		list := append(bytes.Join(l.items, nil), 0, 0)
		out = append(le.AppendUint16(out, uint16(len(list))), list...)
	}
	if l.info != nil {
		flags |= hasLinkInfo
		out = append(out, l.info...)
	}
	for _, s := range []struct {
		flag uint32
		text string
	}{{description, l.description}, {hasRelative, l.relative}} {
		if s.text != "" {
			flags |= s.flag
			out = le.AppendUint16(out, uint16(len(s.text)))
			out = append(out, utf16le(s.text)...)
		}
	}
	le.PutUint32(out[20:], flags)
	out = append(out, bytes.Join(l.blocks, nil)...)
	return append(out, 0, 0, 0, 0)
}

func utf16le(s string) []byte {
	var out []byte
	for _, c := range utf16.Encode([]rune(s)) {
		out = le.AppendUint16(out, c)
	}
	return out
}

func block(signature uint32, body string) []byte {
	out := le.AppendUint32(nil, uint32(8+len(body)))
	return append(le.AppendUint32(out, signature), body...)
}

// item is a file's item with the long name NAME at offset START of its part.
func item(version, start int, name string) []byte {
	head := append([]byte{0, 0}, "2\x00size+time+SHORT~1\x00"...)
	part := make([]byte, start)
	le.PutUint16(part[2:], uint16(version))
	le.PutUint32(part[4:], longName)
	copy(part[8:16], "ctimeati") // the times
	le.PutUint16(part[16:], uint16(start))
	part = append(append(part, utf16le(name)...), 0, 0)
	part = le.AppendUint16(part, uint16(len(head)))
	le.PutUint16(part, uint16(len(part)))
	out := append(head, part...)
	le.PutUint16(out, uint16(len(out)))
	return out
}

var linkInfo = []byte("\x10\x00\x00\x00link info 12")

// foldered is a link as a shell writes it, and plain is what common makes of it.
func foldered() (foldered, plain lnk) {
	other := block(0xa0000009, "properties")
	plain = lnk{items: [][]byte{item(3, longNameSize, "a.exe")}, info: linkInfo, description: "A program",
		blocks: [][]byte{other}}
	foldered = plain
	foldered.relative = `..\a.exe`
	foldered.blocks = [][]byte{block(folderBlock, "csidlat."), other, block(knownBlock, "a known folder id...")}
	return
}

func TestLinkFolder(t *testing.T) {
	had, want := foldered()
	got := common(had.bytes())
	if !bytes.Equal(got, want.bytes()) {
		t.Fatalf("\n%x, not\n%x", got, want.bytes())
	}
	if f := le.Uint32(got[20:]); f&hasRelative != 0 {
		t.Errorf("flags %#x", f)
	}
}

func TestLinkLongName(t *testing.T) {
	root := []byte("\x06\x00root")
	had := lnk{items: [][]byte{root, item(8, 42, "Long name.exe")}, relative: `..\a.exe`}
	want := had
	want.items = [][]byte{root, item(3, longNameSize, "Long name.exe")}
	if got := common(had.bytes()); !bytes.Equal(got, want.bytes()) {
		t.Errorf("\n%x, not\n%x", got, want.bytes())
	}
}

func TestLinkUnchanged(t *testing.T) {
	_, plain := foldered()
	plain.relative = `..\a.exe`
	if got := common(plain.bytes()); got != nil {
		t.Errorf("XP's own: %x", got)
	}
	had, _ := foldered()
	had.items = [][]byte{item(8, 42, "a.exe")}
	once := common(had.bytes())
	if once == nil {
		t.Fatal("not changed")
	}
	if got := common(once); got != nil {
		t.Errorf("twice: %x", got)
	}
}

func TestLinkDamaged(t *testing.T) {
	had, _ := foldered()
	had.items = [][]byte{item(8, 42, "a.exe")}
	good := had.bytes()
	for n := range good {
		common(good[:n])
	}
	// Every word and double word in turn says something absurd.
	for at := 20; at+4 <= len(good); at++ {
		for _, n := range []uint32{0, 1, 3, 8, 0x7fff, 0xffff, 0x7fffffff, 0xffffffff} {
			bad := bytes.Clone(good)
			le.PutUint32(bad[at:], n)
			common(bad)
			bad = bytes.Clone(good)
			le.PutUint16(bad[at:], uint16(n))
			common(bad)
		}
	}
	other := bytes.Clone(good)
	other[0] = 'M'
	for _, link := range [][]byte{nil, []byte("not a shortcut"), other} {
		if got := common(link); got != nil {
			t.Errorf("%q: %x", link, got)
		}
	}
}

// With neither an item list nor link info the folder block says where the target is.
func TestLinkOnlyFolder(t *testing.T) {
	had := lnk{relative: `..\a.exe`, blocks: [][]byte{block(folderBlock, "csidlat."), block(knownBlock, "id")}}
	if got := common(had.bytes()); got != nil {
		t.Errorf("%x", got)
	}
}

func TestShortcuts(t *testing.T) {
	defer syscall.Umask(syscall.Umask(0o022))
	dir, outside := t.TempDir(), t.TempDir()
	p := Prefix{filepath.Join(dir, "prefix")}
	had, want := foldered()
	old, new := string(had.bytes()), string(want.bytes())
	const (
		programs = "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs/"
		menu     = "drive_c/users/me/AppData/Roaming/Microsoft/Windows/Start Menu/"
	)
	put(t, p.Dir, map[string]string{programs + "a/a.lnk": old, programs + "own.lnk": old,
		programs + "a.txt": old, menu + "b.LNK": old})
	put(t, outside, map[string]string{"Desktop/c.lnk": old, "Desktop/folder/deep.lnk": old,
		"profile/Desktop/d.lnk": old, "profile/AppData/Roaming/Microsoft/Windows/Start Menu/e.lnk": old})
	for link, target := range map[string]string{"me/Desktop": "Desktop", "other": "profile"} {
		if err := os.Symlink(filepath.Join(outside, target), filepath.Join(p.Dir, "drive_c/users", link)); err != nil {
			t.Fatal(err)
		}
	}
	changed := filepath.Join(p.Dir, programs, "a/a.lnk")
	then := time.Date(2001, 10, 25, 12, 0, 0, 0, time.UTC)
	if err := os.Chmod(changed, 0o664); err != nil {
		t.Fatal(err)
	}
	if err := os.Chtimes(changed, then, then); err != nil {
		t.Fatal(err)
	}
	p.shortcuts(Manifest{strings.ToLower(programs + "own.lnk"): Entry{}})
	check(t, p.Dir, programs+"a/a.lnk", new)
	check(t, p.Dir, menu+"b.LNK", new)
	check(t, outside, "Desktop/c.lnk", new)
	check(t, p.Dir, programs+"own.lnk", old)
	check(t, p.Dir, programs+"a.txt", old)
	check(t, outside, "Desktop/folder/deep.lnk", old)
	check(t, outside, "profile/Desktop/d.lnk", old)
	check(t, outside, "profile/AppData/Roaming/Microsoft/Windows/Start Menu/e.lnk", old)
	info, err := os.Stat(changed)
	if err != nil {
		t.Fatal(err)
	}
	if info.Mode().Perm() != 0o664 {
		t.Errorf("mode %o, not 664", info.Mode().Perm())
	}
	if !info.ModTime().Equal(then) {
		t.Errorf("time %v, not %v", info.ModTime(), then)
	}
	for _, root := range []string{p.Dir, outside} {
		_ = filepath.WalkDir(root, func(path string, _ fs.DirEntry, _ error) error {
			if strings.HasSuffix(path, ".win4wine") {
				t.Errorf("left %s", path)
			}
			return nil
		})
	}
}
