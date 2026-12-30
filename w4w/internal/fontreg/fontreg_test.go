package fontreg

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"reflect"
	"testing"
	"unicode/utf16"
)

// face is a font at offset BASE with only a name table: a Japanese full name and the English one.
func face(base int, name string) []byte {
	be := binary.BigEndian
	text := func(s string) (b []byte) {
		for _, u := range utf16.Encode([]rune(s)) {
			b = be.AppendUint16(b, u)
		}
		return
	}
	other, english := text("日本"), text(name)
	b := append([]byte{0, 1, 0, 0}, 0, 1, 0, 0, 0, 0, 0, 0)
	b = append(b, "name\x00\x00\x00\x00"...)
	b = be.AppendUint32(b, uint32(base+28))
	b = be.AppendUint32(b, 0)
	for _, v := range []int{0, 2, 6 + 24, 3, 1, 0x411, 4, len(other), 0, 3, 1, 0x409, 4, len(english), len(other)} {
		b = be.AppendUint16(b, uint16(v))
	}
	return append(append(b, other...), english...)
}

func TestMissing(t *testing.T) {
	prefix := t.TempDir()
	folder := filepath.Join(prefix, "drive_c/windows/Fonts")
	if err := os.MkdirAll(folder, 0o777); err != nil {
		t.Fatal(err)
	}
	first := face(20, "MS Gothic")
	collection := append([]byte("ttcf\x00\x01\x00\x00\x00\x00\x00\x02\x00\x00\x00\x14"), 0, 0, 0, byte(20+len(first)))
	collection = append(append(collection, first...), face(20+len(first), "MS PGothic")...)
	for name, data := range map[string][]byte{"arial.ttf": face(0, "Arial"), "tahoma.ttf": face(0, "Tahoma"),
		"msgothic.ttc": collection, "marlett.ttf": face(0, "Marlett"), "bad.ttf": []byte("ttcf"), "a.fon": nil} {
		if err := os.WriteFile(filepath.Join(folder, name), data, 0o666); err != nil {
			t.Fatal(err)
		}
	}
	registry := "WINE REGISTRY Version 2\n\n[" + fontsKey + "] 1\n\"Tahoma (TrueType)\"=\"TAHOMA.TTF\"\n"
	if err := os.WriteFile(filepath.Join(prefix, "system.reg"), []byte(registry), 0o666); err != nil {
		t.Fatal(err)
	}
	want := []Font{{"Arial (TrueType)", "arial.ttf"}, {"MS Gothic & MS PGothic (TrueType)", "msgothic.ttc"}}
	if got := Missing(prefix); !reflect.DeepEqual(got, want) {
		t.Errorf("%q, want %q", got, want)
	}
}
