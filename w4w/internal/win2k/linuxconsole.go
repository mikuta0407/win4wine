package win2k

import (
	"bytes"
	"encoding/binary"
	"os"
	"path/filepath"

	"win4wine/w4w/internal/textenc"
)

// linuxServices turns Windows 2000's Services console (services.msc) into one
// for the computer "Linux", whose services are systemd's (Wine patch 0643).
// The file is a compound document. The snap-in's settings are a stream of 18
// bytes that ends with the computer's name, empty for the local one; the name
// fits into the 64 bytes that the stream has, so only its size changes.
func linuxServices(original []byte) ([]byte, bool) {
	const oldSize = 18
	settings := []byte{0x10, 0x27, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0}
	name := textenc.UTF16LEBytes("Linux\x00")
	if len(original) < 512 || !bytes.HasPrefix(original, []byte{0xd0, 0xcf, 0x11, 0xe0}) || bytes.Count(original, settings) != 1 {
		return nil, false
	}
	data := bytes.Clone(original)
	at := bytes.Index(data, settings)
	size := 16 + len(name)
	if at%64 != 0 || at+64 > len(data) || !bytes.Equal(data[at+oldSize:at+64], make([]byte, 64-oldSize)) {
		return nil, false
	}
	// the directory's entry of the stream: the only one of this size
	entry := -1
	for offset := 512; offset+128 <= len(data); offset += 128 {
		length := binary.LittleEndian.Uint16(data[offset+64:])
		if data[offset+66] != 2 || length < 4 || length > 64 || binary.LittleEndian.Uint32(data[offset+120:]) != oldSize {
			continue
		}
		if entry >= 0 {
			return nil, false
		}
		entry = offset
	}
	if entry < 0 {
		return nil, false
	}
	binary.LittleEndian.PutUint32(data[at+12:], uint32(len(name)))
	copy(data[at+16:], name)
	binary.LittleEndian.PutUint32(data[entry+120:], uint32(size))
	// what the tree says, in English consoles; "Linux" is as long as "Local"
	return bytes.Replace(data, textenc.UTF16LEBytes("Services (Local)"), textenc.UTF16LEBytes("Services (Linux)"), 1), true
}

// linuxConsole places the console of the Linux computer's services beside
// Windows' own, which stays as it is.
func (p *prefix) linuxConsole(assets string) {
	data, err := os.ReadFile(filepath.Join(assets, "system32/services.msc"))
	if err != nil {
		return
	}
	if console, ok := linuxServices(data); ok {
		must(os.WriteFile(filepath.Join(p.path, "drive_c/windows/syswow64/services-linux.msc"), console, 0o644))
	}
}
