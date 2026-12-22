// Package fontreg lists the fonts in a prefix's Fonts folder in the
// registry's Fonts key, as Windows' setup does. GDI reads the folder, but
// DirectWrite only the key: without it WPF finds none of the shell's fonts.
package fontreg

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"unicode/utf16"

	"win4wine/w4w/internal/shellprefix"
)

const fontsKey = `Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts`

// Key is the Fonts key for `reg add`.
const Key = `HKLM\Software\Microsoft\Windows NT\CurrentVersion\Fonts`

// Font is a value of the Fonts key.
type Font struct{ Name, File string }

// Missing are the TrueType fonts of PREFIX's Fonts folder that its registry
// does not list. Marlett, the caption buttons' symbols, is left out.
func Missing(prefix string) []Font {
	folder := filepath.Join(prefix, "drive_c/windows/Fonts")
	entries, err := os.ReadDir(folder)
	if err != nil {
		return nil
	}
	listed := map[string]bool{}
	for _, value := range shellprefix.RegistryValues(filepath.Join(prefix, "system.reg"), fontsKey) {
		listed[strings.ToLower(strings.Trim(value, `"`))] = true
	}
	var missing []Font
	for _, entry := range entries {
		file := entry.Name()
		lower := strings.ToLower(file)
		if ext := filepath.Ext(lower); ext != ".ttf" && ext != ".ttc" || strings.Contains(lower, "marlett") || listed[lower] {
			continue
		}
		data, err := os.ReadFile(filepath.Join(folder, file))
		if err != nil {
			continue
		}
		if name := Name(data); name != "" {
			missing = append(missing, Font{name, file})
		}
	}
	sort.Slice(missing, func(i, j int) bool { return missing[i].Name < missing[j].Name })
	return missing
}

// Name is the value name of a font file: the English full names of its faces
// and "(TrueType)", "" for a file that has none.
func Name(data []byte) string {
	offsets := []uint32{0}
	if len(data) >= 12 && string(data[:4]) == "ttcf" {
		count := binary.BigEndian.Uint32(data[8:])
		if count > 64 || uint64(len(data)) < 12+4*uint64(count) {
			return ""
		}
		offsets = nil
		for i := uint32(0); i < count; i++ {
			offsets = append(offsets, binary.BigEndian.Uint32(data[12+4*i:]))
		}
	}
	var names []string
	for _, offset := range offsets {
		if name := fullName(data, uint64(offset)); name != "" {
			names = append(names, name)
		}
	}
	if len(names) == 0 {
		return ""
	}
	return strings.Join(names, " & ") + " (TrueType)"
}

// fullName is the English full name (name 4, Windows platform) of the face at OFFSET.
func fullName(data []byte, offset uint64) string {
	size := uint64(len(data))
	u16 := func(at uint64) uint64 {
		if at+2 > size {
			return 0
		}
		return uint64(binary.BigEndian.Uint16(data[at:]))
	}
	for i := uint64(0); i < u16(offset+4); i++ {
		record := offset + 12 + 16*i
		if record+16 > size {
			return ""
		}
		if string(data[record:record+4]) != "name" {
			continue
		}
		table := uint64(binary.BigEndian.Uint32(data[record+8:]))
		texts := table + u16(table+4)
		for j := uint64(0); j < u16(table+2); j++ {
			n := table + 6 + 12*j
			if u16(n) != 3 || u16(n+4) != 0x409 || u16(n+6) != 4 {
				continue
			}
			length, start := u16(n+8), texts+u16(n+10)
			if start+length > size {
				return ""
			}
			text := make([]uint16, length/2)
			for k := range text {
				text[k] = uint16(u16(start + 2*uint64(k)))
			}
			return string(utf16.Decode(text))
		}
	}
	return ""
}
