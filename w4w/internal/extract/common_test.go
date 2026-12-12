package extract

import (
	"reflect"
	"testing"
)

// sorted() of Paths compares their parts: "a/b" before "a-b", which a
// string comparison would order the other way.
func TestSortPaths(t *testing.T) {
	paths := []string{"/m/a-b", "/m/a/b", "/m/A", "/m/a/a/z", "/m/a"}
	SortPaths(paths)
	want := []string{"/m/A", "/m/a", "/m/a/a/z", "/m/a/b", "/m/a-b"}
	if !reflect.DeepEqual(paths, want) {
		t.Errorf("got %q, want %q", paths, want)
	}
}

func TestCompressed(t *testing.T) {
	for name, want := range map[string]string{"shell32.dll": "shell32.dl_", "a.b.inf": "a.b.in_", "x.c": "x.c_"} {
		if got := Compressed(name); got != want {
			t.Errorf("Compressed(%q) = %q, want %q", name, got, want)
		}
	}
}

func TestIsX86(t *testing.T) {
	data := make([]byte, 0x90)
	data[60] = 0x80
	copy(data[0x80:], "PE\x00\x00\x4c\x01")
	if !IsX86(data) {
		t.Error("x86 header not recognized")
	}
	data[0x84] = 0x64
	if IsX86(data) {
		t.Error("x64 header taken for x86")
	}
	if IsX86(data[:10]) {
		t.Error("short file taken for x86")
	}
}
