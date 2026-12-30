// Package hive is a reader of Windows registry
// hive files (regf), enough to export keys of the offline SYSTEM hive of the
// user's Windows 7 media as .reg text, and to read values as hivex did for
// `w4w hive-to-reg`.
package hive

import (
	"encoding/binary"
	"fmt"
	"os"
	"strings"

	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// Page is the size of the header before the hive bins.
const Page = 4096

// BigData is the most a cell of a big value's segments holds.
const BigData = 16344

// Hive is a hive file's data.
type Hive struct {
	Data []byte
	Root uint32
	// children are the subkeys by name of the long lists that Open searched
	children map[uint32]map[string]*Key
}

// Key is a key cell's fields.
type Key struct {
	Name      string
	Subkeys   uint32
	Sublist   uint32
	Values    uint32
	Valuelist uint32
}

// Value is a value's name, type and data.
type Value struct {
	Name string
	Kind uint32
	Data []byte
}

// Subkey is a subkey's name and key.
type Subkey struct {
	Name string
	Key  *Key
}

func u16(b []byte, at int) uint16 { return binary.LittleEndian.Uint16(b[at : at+2]) }
func u32(b []byte, at int) uint32 { return binary.LittleEndian.Uint32(b[at : at+4]) }

// Open reads the hive at PATH.
func Open(path string) (*Hive, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if len(data) < 4 || string(data[:4]) != "regf" {
		return nil, fmt.Errorf("%s: not a registry hive", path)
	}
	return &Hive{Data: data, Root: u32(data, 36)}, nil
}

// Cell is the data of the cell at OFFSET (after its size).
func (h *Hive) Cell(offset uint32) []byte {
	pos := Page + int(offset)
	size := int(int32(u32(h.Data, pos)))
	if size < 0 {
		size = -size
	}
	return pe.Slice(h.Data, pos+4, pos+size)
}

// Key reads the key cell at OFFSET.
func (h *Hive) Key(offset uint32) *Key {
	c := h.Cell(offset)
	if len(c) < 2 || string(c[:2]) != "nk" {
		panic(fmt.Errorf("not a key cell"))
	}
	flags := u16(c, 2)
	length := int(u16(c, 72))
	raw := pe.Slice(c, 76, 76+length)
	name := ""
	if flags&0x20 != 0 {
		name = textenc.Latin1(raw)
	} else {
		name = textenc.UTF16LE(raw)
	}
	return &Key{Name: name, Subkeys: u32(c, 20), Sublist: u32(c, 28), Values: u32(c, 36), Valuelist: u32(c, 40)}
}

// Subkeys are KEY's subkeys, in the order of its lists.
func (h *Hive) Subkeys(key *Key) []Subkey {
	var offsets []uint32
	var walk func(uint32)
	walk = func(offset uint32) {
		c := h.Cell(offset)
		count := int(u16(c, 2))
		switch string(c[:2]) {
		case "lf", "lh":
			for i := 0; i < count; i++ {
				offsets = append(offsets, u32(c, 4+i*8))
			}
		case "li":
			for i := 0; i < count; i++ {
				offsets = append(offsets, u32(c, 4+i*4))
			}
		case "ri":
			for i := 0; i < count; i++ {
				walk(u32(c, 4+i*4))
			}
		}
	}
	if key.Subkeys != 0 {
		walk(key.Sublist)
	}
	out := make([]Subkey, 0, len(offsets))
	for _, o := range offsets {
		k := h.Key(o)
		out = append(out, Subkey{k.Name, k})
	}
	return out
}

// Values are KEY's values.
func (h *Hive) Values(key *Key) []Value {
	var out []Value
	if key.Values == 0 {
		return out
	}
	table := h.Cell(key.Valuelist)
	// int64: the count is a uint32, more than an int holds on 386.
	for i := int64(0); i < int64(key.Values); i++ {
		c := h.Cell(u32(table, int(i*4)))
		if len(c) < 2 || string(c[:2]) != "vk" {
			continue
		}
		length := int(u16(c, 2))
		size := u32(c, 4)
		offset := u32(c, 8)
		kind := u32(c, 12)
		flags := u16(c, 16)
		raw := pe.Slice(c, 20, 20+length)
		name := ""
		if flags&1 != 0 {
			name = textenc.Latin1(raw)
		} else {
			name = textenc.UTF16LE(raw)
		}
		var data []byte
		if size&0x80000000 != 0 {
			var b [4]byte
			binary.LittleEndian.PutUint32(b[:], offset)
			n := int(size & 0x7fffffff)
			if n > 4 {
				n = 4
			}
			data = append([]byte(nil), b[:n]...)
		} else {
			d := h.Cell(offset)
			if len(d) >= 2 && string(d[:2]) == "db" && size > BigData {
				count := int(u16(d, 2))
				segments := u32(d, 4)
				table2 := h.Cell(segments)
				var joined []byte
				for j := 0; j < count; j++ {
					seg := h.Cell(u32(table2, j*4))
					joined = append(joined, pe.Slice(seg, 0, BigData)...)
				}
				data = pe.Slice(joined, 0, int(size))
			} else {
				data = pe.Slice(d, 0, int(size))
			}
		}
		out = append(out, Value{name, kind, data})
	}
	return out
}

// byName are KEY's subkeys by their lower case names, read once: an Interface
// key has tens of thousands, and its callers open them one by one.
func (h *Hive) byName(key *Key) map[string]*Key {
	if names, ok := h.children[key.Sublist]; ok {
		return names
	}
	names := map[string]*Key{}
	for _, s := range h.Subkeys(key) {
		lower := pystr.Lower(s.Name)
		if _, ok := names[lower]; !ok {
			names[lower] = s.Key
		}
	}
	if h.children == nil {
		h.children = map[uint32]map[string]*Key{}
	}
	h.children[key.Sublist] = names
	return names
}

// Open is the key at PATH (backslashes, case ignored), or nil.
func (h *Hive) Open(path string) *Key {
	key := h.Key(h.Root)
	for _, part := range strings.Split(path, `\`) {
		if part == "" {
			continue
		}
		var found *Key
		lower := pystr.Lower(part)
		if key.Subkeys > 64 {
			found = h.byName(key)[lower]
		} else {
			for _, s := range h.Subkeys(key) {
				if pystr.Lower(s.Name) == lower {
					found = s.Key
					break
				}
			}
		}
		if found == nil {
			return nil
		}
		key = found
	}
	return key
}

func escape(text string) string {
	return strings.ReplaceAll(strings.ReplaceAll(text, `\`, `\\`), `"`, `\"`)
}

// ValueLine is a .reg line of a value.
func ValueLine(name string, kind uint32, data []byte) string {
	left := "@"
	if name != "" {
		left = `"` + escape(name) + `"`
	}
	if kind == 1 {
		text := textenc.UTF16LEReplace(data)
		if i := strings.IndexByte(text, 0); i >= 0 {
			text = text[:i]
		}
		return left + `="` + escape(text) + `"`
	}
	if kind == 4 && len(data) >= 4 {
		return fmt.Sprintf("%s=dword:%08x", left, u32(data, 0))
	}
	parts := make([]string, len(data))
	for i, b := range data {
		parts[i] = fmt.Sprintf("%02x", b)
	}
	hexdata := strings.Join(parts, ",")
	if kind == 3 {
		return left + "=hex:" + hexdata
	}
	return fmt.Sprintf("%s=hex(%x):%s", left, kind, hexdata)
}

// ValueFunc maps (key, name, kind, data) to the kind and data to write.
type ValueFunc func(key, name string, kind uint32, data []byte) (uint32, []byte)

// Export appends the .reg lines of SOURCE (and its subkeys unless RECURSE is
// false, those named in SKIPKEYS left out) as TARGET to LINES; VALUE, if not
// nil, maps each value. SKIPKEYS and SKIPVALUES are lower-case names and
// apply to SOURCE itself only, as in the Python version.
func Export(h *Hive, source, target string, lines *[]string, skipKeys, skipValues map[string]bool, recurse bool, value ValueFunc) {
	key := h.Open(source)
	if key == nil {
		return
	}
	*lines = append(*lines, "["+target+"]")
	for _, v := range h.Values(key) {
		if skipValues[pystr.Lower(v.Name)] {
			continue
		}
		kind, data := v.Kind, v.Data
		if value != nil {
			kind, data = value(target, v.Name, kind, data)
		}
		*lines = append(*lines, ValueLine(v.Name, kind, data))
	}
	*lines = append(*lines, "")
	if recurse {
		for _, s := range h.Subkeys(key) {
			if !skipKeys[pystr.Lower(s.Name)] {
				Export(h, source+`\`+s.Name, target+`\`+s.Name, lines, nil, nil, true, value)
			}
		}
	}
}
