package extractwin7

import (
	"bytes"
	"encoding/binary"
	"os"
	"os/exec"
	"path/filepath"
	"testing"
)

// rcdata is a PE file whose only resource is DATA: RCDATA 1, English.
func rcdata(data []byte) []byte {
	const headers, rva = 0x200, 0x1000
	le := binary.LittleEndian
	var rsrc []byte
	directory := func(id, target uint32) {
		rsrc = append(rsrc, make([]byte, 14)...)
		rsrc = le.AppendUint16(rsrc, 1)
		rsrc = le.AppendUint32(le.AppendUint32(rsrc, id), target)
	}
	directory(10, 1<<31|24)
	directory(1, 1<<31|48)
	directory(0x409, 72)
	rsrc = le.AppendUint32(le.AppendUint32(rsrc, rva+88), uint32(len(data)))
	rsrc = append(append(rsrc, make([]byte, 8)...), data...)

	h := make([]byte, headers)
	copy(h, "MZ")
	le.PutUint32(h[0x3c:], 0x40)
	copy(h[0x40:], "PE\x00\x00")
	le.PutUint16(h[0x44:], 0x14c)
	le.PutUint16(h[0x46:], 1)
	le.PutUint16(h[0x54:], 224)
	optional := h[0x58:]
	le.PutUint16(optional, 0x10b)
	le.PutUint32(optional[60:], headers)
	le.PutUint32(optional[92:], 16)
	le.PutUint32(optional[96+2*8:], rva)
	le.PutUint32(optional[96+2*8+4:], uint32(len(rsrc)))
	section := optional[224:]
	copy(section, ".rsrc")
	for i, v := range []int{len(rsrc), rva, len(rsrc), headers} {
		le.PutUint32(section[8+4*i:], uint32(v))
	}
	return append(h, rsrc...)
}

// The bitmap comes out of the WIM file in bootres.dll's resource.
func TestBootAnimation(t *testing.T) {
	if _, err := exec.LookPath("7z"); err != nil {
		t.Skip("no 7z")
	}
	dir := t.TempDir()
	want := bytes.Repeat([]byte("BM flag "), 1000)
	write := func(name string, data []byte) string {
		path := filepath.Join(dir, name)
		if err := os.WriteFile(path, data, 0o666); err != nil {
			t.Fatal(err)
		}
		return path
	}
	wimFile := filepath.Join(dir, "made.wim")
	if out, err := exec.Command("7z", "a", "-twim", wimFile, write("activity.bmp", want)).CombinedOutput(); err != nil {
		t.Skipf("this 7z makes no WIM files: %s", out)
	}
	packed, err := os.ReadFile(wimFile)
	if err != nil {
		t.Fatal(err)
	}
	if got := bootAnimation(write("bootres.dll", rcdata(packed)), t.TempDir()); !bytes.Equal(got, want) {
		t.Errorf("got %d bytes, want %d", len(got), len(want))
	}
	if got := bootAnimation(write("empty.dll", rcdata(nil)), t.TempDir()); len(got) != 0 {
		t.Errorf("got %d bytes from an empty resource", len(got))
	}
}

func TestKeysUnder(t *testing.T) {
	text := "Windows Registry Editor Version 5.00\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{1}]\r\n@=\"one\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp3]\r\n\"InfoTip\"=\"prop:System.Size\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp4]\r\n\r\n"
	want := "[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp3]\r\n\"InfoTip\"=\"prop:System.Size\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\SystemFileAssociations\\.mp4]\r\n\r\n"
	if got := keysUnder(text, fileAssociations); got != want {
		t.Errorf("got %q, want %q", got, want)
	}
}
