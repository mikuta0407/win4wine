package media

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
	"testing"
)

// A version 1 font with the letters A (3 dots wide) and B (10), 2 dots high.
func TestFont2(t *testing.T) {
	font := make([]byte, 0x80)
	le := binary.LittleEndian
	le.PutUint16(font, 0x100)
	le.PutUint16(font[0x58:], 2)
	font[0x5f], font[0x60] = 'A', 'B'
	le.PutUint16(font[0x63:], 2)
	le.PutUint32(font[0x69:], 0x84)
	le.PutUint32(font[0x71:], 0x80)
	le.PutUint16(font[0x75:], 0)
	le.PutUint16(font[0x77:], 3)
	le.PutUint16(font[0x79:], 13)
	// A: #.# / .#.   B: ########## / #........#
	font = append(font, 0b10111111, 0b11111000, 0b01010000, 0b00001000)
	font = append(font, "Tiny\x00"...)
	f := Font2(font)
	u16 := func(at int) int { return int(le.Uint16(f[at:])) }
	if u16(0) != 0x200 || u16(0x76) != 3 || u16(0x7a) != 10 {
		t.Fatalf("version %x, widths %d %d", u16(0), u16(0x76), u16(0x7a))
	}
	if a := f[u16(0x78):][:2]; !bytes.Equal(a, []byte{0b10100000, 0b01000000}) {
		t.Errorf("A is %b", a)
	}
	if b := f[u16(0x7c):][:4]; !bytes.Equal(b, []byte{0xff, 0x80, 0b11000000, 0b01000000}) {
		t.Errorf("B is %b", b)
	}
	if name := f[le.Uint32(f[0x69:]):]; string(name) != "Tiny\x00" {
		t.Errorf("the name is %q", name)
	}
	path := filepath.Join(t.TempDir(), "tiny.fon")
	if err := os.WriteFile(path, FontFile("TINY", [][]byte{f}), 0o666); err != nil {
		t.Fatal(err)
	}
	list, err := NEResources(path)
	if err != nil || len(list) != 2 || list[1].Type != 8 || !bytes.HasPrefix(list[1].Data, f) {
		t.Errorf("the file has %v, %v", list, err)
	}
}

// An icon of 4x4 dots for a screen of 2x2 ones.
func TestOldPicture(t *testing.T) {
	le := binary.LittleEndian
	icon := []byte{1, 1}
	for _, v := range []uint16{0, 0, 4, 4, 2, 0} {
		icon = le.AppendUint16(icon, v)
	}
	and := []byte{0xf0, 0, 0xf0, 0, 0xf0, 0, 0x70, 0}
	icon = append(append(icon, and...), make([]byte, 8)...)
	list := OldPicture(NEResource{Type: 3, ID: 7, Data: icon}, 2)
	if len(list) != 2 || list[0].Type != 3 || list[1].Type != 14 || list[1].ID != 7 {
		t.Fatalf("%+v", list)
	}
	image := list[0].Data
	if len(image) != 48+4*4 || le.Uint32(image[4:]) != 2 || le.Uint32(image[8:]) != 4 {
		t.Fatalf("%x", image)
	}
	// the last line first: its left dot has a black one of the four
	if image[48+8] != 0b01000000 || image[48+12] != 0b11000000 {
		t.Errorf("mask %b %b", image[56], image[60])
	}
	if OldPicture(NEResource{Type: 1, ID: 7, Data: icon}, 2) != nil {
		t.Error("an icon as a pointer")
	}
}

func TestUnpackNothing(t *testing.T) {
	if _, err := Unpack(make([]byte, 0x400), nil); err == nil {
		t.Error("no error")
	}
}
