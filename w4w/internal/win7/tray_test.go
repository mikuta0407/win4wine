package win7

import (
	"bytes"
	"testing"
)

// The shell's icons get Windows' path, another program's stay, and so does the rest of each record.
func TestRenameTrayIcons(t *testing.T) {
	const icon = 1640
	streams := bytes.Repeat([]byte{7}, 20+2*icon)
	copy(streams[20:], append(rot13Path(`C:\w7\w7-explorer.exe`), 0, 0))
	copy(streams[20+icon:], append(rot13Path(`C:\w7\w7-explorer.exe.bak`), 0, 0))
	out := renameTrayIcons(streams)
	want := append(rot13Path(`{F38BF404-1D43-42F2-9305-67DE0B28FC23}\explorer.exe`), 0, 0)
	if !bytes.HasPrefix(out[20:], want) {
		t.Errorf("starts %q", out[20:140])
	}
	if !bytes.Equal(out[:20], streams[:20]) || !bytes.Equal(out[20+528:], streams[20+528:]) {
		t.Error("something else changed")
	}
	if renameTrayIcons(out) != nil {
		t.Error("changed again")
	}
	if got := rot13Path(`C:\w`); !bytes.Equal(got, []byte("P\x00:\x00\\\x00j\x00")) {
		t.Errorf("%q", got)
	}
}
