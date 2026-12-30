package win7

import (
	"bytes"
	"compress/zlib"
	"encoding/binary"
	"hash/crc32"
	"io"
	"strings"
	"testing"

	"win4wine/w4w/internal/textenc"
)

// The header is what Windows 8.1's shell checks before it takes the tiles.
func TestStartLayout(t *testing.T) {
	data := startLayout(startGroup{Tiles: []startTile{{App: "Microsoft.Windows.Desktop", Size: tileWide}}})
	if string(data[:4]) != "LMXL" {
		t.Fatalf("magic %q", data[:4])
	}
	packed := data[16:]
	if n := binary.LittleEndian.Uint32(data[4:]); int(n) != len(packed) {
		t.Errorf("compressed size %d, have %d", n, len(packed))
	}
	if sum := binary.LittleEndian.Uint32(data[12:]); sum != crc32.ChecksumIEEE(packed) {
		t.Errorf("checksum %#x", sum)
	}
	r, err := zlib.NewReader(bytes.NewReader(packed))
	if err != nil {
		t.Fatal(err)
	}
	plain, err := io.ReadAll(r)
	if err != nil {
		t.Fatal(err)
	}
	if n := binary.LittleEndian.Uint32(data[8:]); int(n) != len(plain) {
		t.Errorf("size %d, have %d", n, len(plain))
	}
	text := textenc.UTF16LEReplace(plain)
	want := `<tile AppID="Microsoft.Windows.Desktop" size="wide310x150" FencePost="0">`
	if !strings.HasSuffix(text, "\x00") || !strings.Contains(text, want) {
		t.Errorf("layout %q", text)
	}
}
