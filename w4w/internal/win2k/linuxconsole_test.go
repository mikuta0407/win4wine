package win2k

import (
	"bytes"
	"encoding/binary"
	"testing"

	"win4wine/w4w/internal/textenc"
)

func TestLinuxServices(t *testing.T) {
	data := make([]byte, 2048)
	copy(data, []byte{0xd0, 0xcf, 0x11, 0xe0})
	settings := []byte{0x10, 0x27, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0}
	copy(data[1024:], settings)
	copy(data[1500:], textenc.UTF16LEBytes("Services (Local)"))
	copy(data[640:], textenc.UTF16LEBytes("stream"))
	binary.LittleEndian.PutUint16(data[640+64:], 14)
	data[640+66] = 2
	binary.LittleEndian.PutUint32(data[640+120:], 18)
	got, ok := linuxServices(data)
	if !ok {
		t.Fatal("refused")
	}
	if size := binary.LittleEndian.Uint32(got[640+120:]); size != 28 {
		t.Errorf("size %d", size)
	}
	if !bytes.Equal(got[1024+12:1024+28], append([]byte{12, 0, 0, 0}, textenc.UTF16LEBytes("Linux\x00")...)) {
		t.Errorf("%x", got[1024:1024+32])
	}
	if !bytes.Contains(got, textenc.UTF16LEBytes("Services (Linux)")) || len(got) != len(data) {
		t.Error("label or length")
	}
	if _, ok := linuxServices(got); ok {
		t.Error("changed twice")
	}
}
