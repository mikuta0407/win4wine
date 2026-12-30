package media

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"
	"testing"
)

// A 16-bit module with one named bitmap and two icons, turned into a DLL and
// read back by the PE reader.
func TestResourceDLL(t *testing.T) {
	const ne, table = 64, 64 + 0x40
	file := make([]byte, 0x400)
	le := binary.LittleEndian
	copy(file, "MZ")
	le.PutUint32(file[60:], ne)
	copy(file[ne:], "NE")
	le.PutUint16(file[ne+0x24:], table-ne)
	le.PutUint16(file[table:], 4) // units of 16 bytes
	at := table + 2
	word := func(values ...int) {
		for _, v := range values {
			le.PutUint16(file[at:], uint16(v))
			at += 2
		}
	}
	word(0x8000|3, 2, 0, 0, 0x20, 1, 0, 0x8001, 0, 0, 0x21, 1, 0, 0x8002, 0, 0)
	word(0x8000|2, 1, 0, 0, 0x22, 2, 0, 0x100, 0, 0, 0)
	copy(file[table+0x100:], "\x03obm")
	for i := range 0x40 {
		file[0x200+i] = byte(i + 1)
	}
	path := filepath.Join(t.TempDir(), "user.exe")
	if err := os.WriteFile(path, file, 0o666); err != nil {
		t.Fatal(err)
	}
	list, err := NEResources(path)
	if err != nil || len(list) != 3 || list[2].IDName != "obm" || len(list[2].Data) != 32 {
		t.Fatalf("%v %+v", err, list)
	}
	dll := path + ".dll"
	if err := os.WriteFile(dll, ResourceDLL(list), 0o666); err != nil {
		t.Fatal(err)
	}
	ids, err := ResourceIDs(dll, 3)
	if err != nil || len(ids) != 2 || ids[0] != 1 || ids[1] != 2 {
		t.Fatalf("icons %v, %v", ids, err)
	}
	icons, err := ResourcePayloads(dll, 3, 0)
	if err != nil || len(icons) != 2 || !bytes.Equal(icons[1].Data, file[0x210:0x220]) {
		t.Fatalf("payloads %+v, %v", icons, err)
	}
}
