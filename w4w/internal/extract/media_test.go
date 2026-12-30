package extract

import (
	"os"
	"path/filepath"
	"testing"
)

// layoutMedium writes a medium of a made-up LAYOUT.INF, whose sounds are named
// NAME and, through [Strings], TEXT, and of a TXTSETUP.SIF with the line PAGE
// in [nls] (none when PAGE is empty), and returns its paths.
func layoutMedium(t *testing.T, page string, name, text []byte) []string {
	t.Helper()
	dir := t.TempDir()
	layout := []byte("[Version]\r\nsignature=\"$Windows NT$\"\r\n\r\n[SourceDisksFiles]\r\n" +
		"plain.wav = 100,,1,,,,,26,0,0\r\n" +
		"other.wav = 100,,1,,,,,2,0,0\r\n" +
		"named.wav = 100,,1,,,,,26,0,0,")
	layout = append(layout, name...)
	layout = append(layout, []byte("\r\nkeyed.wav = 100,,1,,,,,26,0,0,%sound%\r\n\r\n[Strings]\r\nsound = \"")...)
	layout = append(layout, text...)
	layout = append(layout, []byte("\" ; a comment\r\n")...)
	paths := []string{filepath.Join(dir, "LAYOUT.INF")}
	if err := os.WriteFile(paths[0], layout, 0o666); err != nil {
		t.Fatal(err)
	}
	if page != "" {
		sif := "[SourceDisksFiles]\r\na.dll = 1,,,,,,,2,0,0\r\n\r\n[nls]\r\n" + page + "\r\nOemCodepage = c_437.nls,437\r\n"
		paths = append(paths, filepath.Join(dir, "TXTSETUP.SIF"))
		if err := os.WriteFile(paths[1], []byte(sif), 0o666); err != nil {
			t.Fatal(err)
		}
	}
	return paths
}

func TestMediaFilesCodePage(t *testing.T) {
	for _, c := range []struct {
		what, page       string
		name, text       []byte
		wantName, wantIt string
	}{
		// 音.wav and 終了.wav in code page 932; 表 ends in a backslash byte.
		{"Japanese", "AnsiCodepage     = c_932.nls,932", []byte("\x89\xb9.wav"), []byte("\x8f\x49\x97\xb9 \x95\\.wav"),
			"音.wav", "終了 表.wav"},
		// 电话.wav and 关机.wav in code page 936 (GBK).
		{"Chinese", "AnsiCodepage = c_936.nls,936", []byte("\xb5\xe7\xbb\xb0.wav"), []byte("\xb9\xd8\xbb\xfa.wav"),
			"电话.wav", "关机.wav"},
		// Töne.wav and Schließen “x”.wav in code page 1252.
		{"Western", "ansicodepage=C_1252.NLS, 1252", []byte("T\xf6ne.wav"), []byte("Schlie\xdfen \x93x\x94.wav"),
			"Töne.wav", "Schließen “x”.wav"},
		{"English", "AnsiCodepage     = c_1252.nls,1252", []byte("Windows XP Ding.wav"), []byte("Windows XP Start.wav"),
			"Windows XP Ding.wav", "Windows XP Start.wav"},
		// Another page, or none named: byte for byte, as before.
		{"other", "AnsiCodepage = c_1251.nls,1251", []byte("\xc7\xe2.wav"), []byte("a.wav"), "\u00c7\u00e2.wav", "a.wav"},
		{"unnamed", "MacCodepage = c_10000.nls,10000", []byte("T\xf6ne.wav"), []byte("a.wav"), "Töne.wav", "a.wav"},
		{"no TXTSETUP.SIF", "", []byte("\xb5\xe7.wav"), []byte("a.wav"), "\u00b5\u00e7.wav", "a.wav"},
	} {
		got := mediaFiles(layoutMedium(t, c.page, c.name, c.text))
		want := [][2]string{{"plain.wav", "plain.wav"}, {"named.wav", c.wantName}, {"keyed.wav", c.wantIt}}
		if got.Len() != len(want) {
			t.Errorf("%s: %d sounds, want %d", c.what, got.Len(), len(want))
		}
		i := 0
		for name, renamed := range got.All() {
			if i < len(want) && (name != want[i][0] || renamed != want[i][1]) {
				t.Errorf("%s: sound %d is %q as %q, want %q as %q", c.what, i, name, renamed, want[i][0], want[i][1])
			}
			i++
		}
	}
}

func TestANSICodePage(t *testing.T) {
	if got := ANSICodePage(layoutMedium(t, "AnsiCodepage = c_936.nls,936", nil, nil)); got != 936 {
		t.Errorf("ANSICodePage = %d, want 936", got)
	}
	if got := ANSICodePage(layoutMedium(t, "", nil, nil)); got != 0 {
		t.Errorf("ANSICodePage without TXTSETUP.SIF = %d, want 0", got)
	}
}

func TestHelpFiles(t *testing.T) {
	layout := filepath.Join(t.TempDir(), "LAYOUT.INF")
	text := "[SourceDisksFiles]\r\n" +
		"display.hlp = 1,,25515,,,,,21,0,0\r\n" +
		"sysrestr.hlp = 1,,1000,,,,,21,0,0,sysrestore.hlp\r\n" +
		"access.hlp = 1,,34032,,,,,,3,3\r\n" +
		"display.chm = 1,,46969,,,,,21,0,0\r\n"
	if err := os.WriteFile(layout, []byte(text), 0o666); err != nil {
		t.Fatal(err)
	}
	got := map[string]string{}
	for name, target := range HelpFiles([]string{layout}).All() {
		got[name] = target
	}
	if len(got) != 2 || got["display.hlp"] != "display.hlp" || got["sysrestr.hlp"] != "sysrestore.hlp" {
		t.Errorf("HelpFiles: %v", got)
	}
}
