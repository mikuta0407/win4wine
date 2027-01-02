package win7

import (
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"win4wine/w4w/internal/jsonfile"
)

// The expected values are what the Python version's functions returned.
func TestMoveToC(t *testing.T) {
	in := `"x"="@D:\\Windows\\y \"D:\\Windows\\z" D:\\Windows\\`
	want := `"x"="@C:\\Windows\\y \"C:\\Windows\\z" D:\\Windows\\`
	if got := moveToC(in); got != want {
		t.Errorf("moveToC = %q, want %q", got, want)
	}
}

func TestSplitSections(t *testing.T) {
	got := splitSections("a\r\n[b]\nc\n[d]\r\n", true)
	want := []string{"a", "[b]\nc", "[d]\r\n"}
	if !reflect.DeepEqual(got, want) {
		t.Errorf("splitSections = %q, want %q", got, want)
	}
	if got := splitSections("a\r\n[b]", false); !reflect.DeepEqual(got, []string{"a\r", "[b]"}) {
		t.Errorf("splitSections without CR = %q", got)
	}
}

func TestRegString(t *testing.T) {
	cases := map[string]string{
		` "C:\\x\\y.dll" `:                  `C:\x\y.dll`,
		`"`:                                 "",
		`hex(2):25,00,41,00,00,00,42,00`:    "%A",
		`HEX(2):41,00,\` + "\n" + `  42,00`: "AB",
		`dword:00000001`:                    "",
	}
	for in, want := range cases {
		if got := regString(in); got != want {
			t.Errorf("regString(%q) = %q, want %q", in, got, want)
		}
	}
}

func TestClassServers(t *testing.T) {
	text := "Windows Registry Editor Version 5.00\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{1}\\InprocServer32]\r\n@=\"%SystemRoot%\\\\system32\\\\shell32.dll\"\r\n\"ThreadingModel\"=\"Both\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{2}\\InProcServer32]\r\n@=\"other.dll\"\r\n\r\n" +
		"[HKEY_CLASSES_ROOT\\CLSID\\{c90250f3-4d7d-4991-9b69-a5c5bc1c2ae6}\\InProcServer32]\r\n@=\"shell32.dll\"\r\n"
	got := classServers(text, map[string]bool{"shell32.dll": true}, []string{proxyClsid})
	want := []string{`[HKEY_CLASSES_ROOT\CLSID\{1}\InProcServer32]`, `@="%SystemRoot%\\system32\\shell32.dll"`,
		`"ThreadingModel"="Both"`, ""}
	if !reflect.DeepEqual(got, want) {
		t.Errorf("classServers = %q, want %q", got, want)
	}
}

// In a session of another locale Wine clears the font links at each start:
// the stage does not update the prefix for them at every login.
func TestFontsSettled(t *testing.T) {
	cleared, linked := t.TempDir(), t.TempDir()
	var b strings.Builder
	b.WriteString("WINE REGISTRY Version 2\n\n[Software\\\\Microsoft\\\\Windows NT\\\\CurrentVersion\\\\FontLink\\\\SystemLink] 1\n")
	for _, face := range oldFontLinks {
		b.WriteString(`"` + face + `"=str(7):"MEIRYO.TTC,Meiryo UI\0MEIRYO.TTC,Meiryo\0"` + "\n")
	}
	if err := os.WriteFile(filepath.Join(linked, "system.reg"), []byte(b.String()), 0o666); err != nil {
		t.Fatal(err)
	}
	for _, c := range []struct {
		session, dest, lang string
		want                bool
	}{
		{"", linked, "ja", true},
		{"ja_JP.UTF-8", linked, "ja", true},
		{"", cleared, "ja", false},
		{"ja_JP.utf8", cleared, "ja", false},
		{"en_US.UTF-8", cleared, "ja", true},
		{"ja_JP.UTF-8", cleared, "en", true},
		{"en_US.UTF-8", cleared, "en", true},
	} {
		t.Setenv("WIN4WINE_LOCALE", c.session)
		if got := fontsSettled(c.dest, c.lang); got != c.want {
			t.Errorf("fontsSettled in %q, %s prefix (links: %v) = %v, want %v", c.session, c.lang, c.dest == linked, got, c.want)
		}
	}
}

// "Resources" and "resources" are one folder on a file system that ignores case, as with a link here: it stays.
func TestThemeFilesOneFolder(t *testing.T) {
	dest := t.TempDir()
	windows := filepath.Join(dest, "drive_c/windows")
	theme := filepath.Join(windows, "resources/Themes/mine.theme")
	if err := os.MkdirAll(filepath.Dir(theme), 0o777); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(theme, nil, 0o666); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("resources", filepath.Join(windows, "Resources")); err != nil {
		t.Fatal(err)
	}
	themeFiles(dest, t.TempDir())
	for _, path := range []string{theme, filepath.Join(windows, "Resources")} {
		if _, err := os.Stat(path); err != nil {
			t.Error(err)
		}
	}
}

// Windows Media Player's item is in Programs itself.
func TestLinkPath(t *testing.T) {
	const programs = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`
	for folder, want := range map[string]string{
		programs:            programs + `\x.lnk`,
		programs + `\Games`: programs + `\Games\x.lnk`,
		`C:\users\Default\AppData\Roaming\Microsoft\Windows\Start Menu\Programs\Accessories`: programs + `\Accessories\x.lnk`,
		`C:\elsewhere`: "",
	} {
		got, ok := linkPath(nil, jsonfile.Object{"destinationPath": folder, "destinationName": "x.lnk"})
		if got != want || ok != (want != "") {
			t.Errorf("linkPath(%q) = %q, %v, want %q", folder, got, ok, want)
		}
	}
	if got := programFilesX86(`%PROGRAMFILES(x86)%\a.exe,0`); got != `C:\Program Files (x86)\a.exe,0` {
		t.Errorf("programFilesX86 = %q", got)
	}
}
