package extract

import (
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"win4wine/w4w/internal/files"
)

// sorted() of Paths compares their parts: "a/b" before "a-b", which a
// string comparison would order the other way.
func TestSortPaths(t *testing.T) {
	paths := []string{"/m/a-b", "/m/a/b", "/m/A", "/m/a/a/z", "/m/a"}
	files.Sort(paths)
	want := []string{"/m/A", "/m/a", "/m/a/a/z", "/m/a/b", "/m/a-b"}
	if !reflect.DeepEqual(paths, want) {
		t.Errorf("got %q, want %q", paths, want)
	}
}

// A mounted CD's names, in lower case, come in the order of those that 7z extracts.
func TestFilesOrderOfMountedCD(t *testing.T) {
	for _, names := range [][]string{{"I386/A.EXE", "I386/A.EX_", "I386/A_B/C.DLL"}, {"i386/a.exe", "i386/a.ex_", "i386/a_b/c.dll"}} {
		top := t.TempDir()
		for _, name := range names {
			MkdirAll(filepath.Dir(filepath.Join(top, name)))
			WriteText(filepath.Join(top, name), "")
		}
		for i, p := range Files(top) {
			if Rel(p, top) != names[i] {
				t.Errorf("%d: %s, want %s", i, p, names[i])
			}
		}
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

// fake7z puts a stand-in 7z first in PATH. Its ISO 9660 view of a disc has
// ISO9660 (a slash-separated path, or nothing), its UDF view UDF (nothing:
// not a UDF disc, 7z fails). It returns the file its arguments are logged to.
func fake7z(t *testing.T, iso9660, udf string) string {
	t.Helper()
	bin := t.TempDir()
	log := filepath.Join(bin, "calls")
	script := `#!/bin/sh
echo "$*" >> "` + log + `"
want="` + iso9660 + `"
for a in "$@"; do
	case $a in
	-tudf) want="` + udf + `"; [ -n "$want" ] || exit 2 ;;
	-o*) dest=${a#-o} ;;
	esac
done
mkdir -p "$dest" && echo stub > "$dest/README.TXT"
[ -z "$want" ] || { mkdir -p "$dest/$(dirname "$want")" && echo data > "$dest/$want"; }
`
	if err := os.WriteFile(filepath.Join(bin, "7z"), []byte(script), 0o755); err != nil {
		t.Fatal(err)
	}
	t.Setenv("PATH", bin+string(os.PathListSeparator)+os.Getenv("PATH"))
	return log
}

func calls(t *testing.T, log string) []string {
	t.Helper()
	data, err := os.ReadFile(log)
	if err != nil {
		t.Fatal(err)
	}
	return strings.Split(strings.TrimSpace(string(data)), "\n")
}

// Windows 7's discs: a README.TXT stub in ISO 9660, the files in UDF.
func TestExtractISOFromUDF(t *testing.T) {
	log := fake7z(t, "", "sources/install.wim")
	dest := filepath.Join(t.TempDir(), "media")
	ExtractISO(dest, "disc.iso", "sources/install.wim", "sources/install.wim")
	if !files.IsFile(filepath.Join(dest, "sources/install.wim")) {
		t.Error("install.wim not extracted from UDF")
	}
	if got := calls(t, log); len(got) != 2 || !strings.HasPrefix(got[1], "x -tudf -y -ssc- -o") ||
		!strings.HasSuffix(got[1], " disc.iso sources/install.wim") {
		t.Errorf("7z calls %q", got)
	}
	if entries, _ := os.ReadDir(filepath.Dir(dest)); len(entries) != 1 {
		t.Errorf("left beside the destination: %v", entries)
	}
}

// XP's discs: the files in ISO 9660, read once as before; I386 and i386 match.
func TestExtractISOFromISO9660(t *testing.T) {
	log := fake7z(t, "I386/SHELL32.DL_", "I386/SHELL32.DL_")
	dest := filepath.Join(t.TempDir(), "media")
	ExtractISO(dest, "xp.iso", "i386")
	if got := calls(t, log); len(got) != 1 || strings.Contains(got[0], "-tudf") {
		t.Errorf("7z calls %q", got)
	}
	if !HasPath(dest, "i386/shell32.dl_") {
		t.Error("I386 not found without case")
	}
}

// Neither view has the files: the first extraction stays for the caller to report.
func TestExtractISOWithoutWanted(t *testing.T) {
	for _, udf := range []string{"", "OTHER/FILE"} {
		fake7z(t, "", udf)
		dest := filepath.Join(t.TempDir(), "media")
		ExtractISO(dest, "other.iso", "i386")
		if !files.IsFile(filepath.Join(dest, "README.TXT")) || HasPath(dest, "i386") || HasPath(dest, "other") {
			t.Errorf("udf %q: not the first extraction", udf)
		}
		if entries, _ := os.ReadDir(filepath.Dir(dest)); len(entries) != 1 {
			t.Errorf("udf %q: left beside the destination: %v", udf, entries)
		}
	}
}

// UDF media may name the path in upper case: FindPath gives the name on disk.
func TestExtractISOFromUDFUpperCase(t *testing.T) {
	fake7z(t, "", "SOURCES/INSTALL.WIM")
	dest := filepath.Join(t.TempDir(), "media")
	ExtractISO(dest, "disc.iso", "sources/install.wim", "sources/install.wim")
	got := FindPath(dest, "sources/install.wim")
	if got != filepath.Join(dest, "SOURCES/INSTALL.WIM") || !files.IsFile(got) {
		t.Errorf("FindPath %q", got)
	}
	if FindPath(dest, "sources/boot.wim") != "" {
		t.Error("missing path found")
	}
}
