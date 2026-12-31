package registry

import (
	"encoding/binary"
	"encoding/hex"
	"reflect"
	"strings"
	"testing"
	"unicode/utf16"
)

// logfontFields are a LOGFONTW's height, weight, the eight byte fields and
// the face.
type logfontFields struct {
	height, weight int32
	bytes          [8]byte
	face           string
}

func parseLogfont(t *testing.T, data string) logfontFields {
	t.Helper()
	b, err := hex.DecodeString(data)
	if err != nil || len(b) != 92 {
		t.Fatalf("not a LOGFONTW: %q", data)
	}
	var f logfontFields
	f.height = int32(binary.LittleEndian.Uint32(b[0:]))
	f.weight = int32(binary.LittleEndian.Uint32(b[16:]))
	copy(f.bytes[:], b[20:28])
	units := make([]uint16, 32)
	for i := range units {
		units[i] = binary.LittleEndian.Uint16(b[28+2*i:])
	}
	f.face = strings.TrimRight(string(utf16.Decode(units)), "\x00")
	return f
}

// commands are the reg commands of a profile install in LANGUAGE into an
// empty prefix, or with EXISTING into one that has every value.
func commands(t *testing.T, language string, existing bool) [][]string {
	t.Helper()
	var issued [][]string
	err := Install(func(args ...string) error {
		issued = append(issued, args)
		return nil
	}, func(key, name string) bool { return existing }, language)
	if err != nil {
		t.Fatal(err)
	}
	return issued
}

func index(args []string, s string) int {
	for i, a := range args {
		if a == s {
			return i
		}
	}
	return -1
}

func has(args []string, s string) bool { return index(args, s) >= 0 }

// values are the data of `reg add KEY /v NAME` in ISSUED.
func values(issued [][]string, key, name string) []string {
	var out []string
	for _, args := range issued {
		if len(args) >= 3 && args[0] == "reg" && args[1] == "add" && args[2] == key {
			if v := index(args, "/v"); v >= 0 && v+1 < len(args) && args[v+1] == name {
				out = append(out, args[index(args, "/d")+1])
			}
		}
	}
	return out
}

func fontDefault(t *testing.T, name string) Value {
	t.Helper()
	for _, v := range FontProfileDefaults() {
		if v.Name == name {
			return v
		}
	}
	t.Fatalf("no %s in FontProfileDefaults", name)
	return Value{}
}

// The measured part fonts of Japanese XP's taskbar.
func TestPartFontDefaults(t *testing.T) {
	for _, name := range []string{"ClockFont", "TaskFont"} {
		v := fontDefault(t, name)
		if v.Kind != "REG_BINARY" {
			t.Errorf("%s: kind %s", name, v.Kind)
		}
		f := parseLogfont(t, v.Data)
		if f.height != -12 || f.weight != 400 || f.bytes != [8]byte{0, 0, 0, 1, 0, 0, 0, 0} || f.face != "MS UI Gothic" {
			t.Errorf("%s: %+v", name, f)
		}
	}
}

// Migrations seed a part font only where the user's profile has none.
func TestPartFontsSeedOnlyMissing(t *testing.T) {
	for _, name := range []string{"ClockFont", "TaskFont"} {
		for _, existing := range []bool{false, true} {
			var issued [][]string
			err := Install(func(args ...string) error {
				issued = append(issued, args)
				return nil
			}, func(key, value string) bool {
				if key == FontProfile && value == name {
					return existing
				}
				return true
			}, "")
			if err != nil {
				t.Fatal(err)
			}
			var found [][]string
			for _, args := range issued {
				if has(args, name) {
					found = append(found, args)
				}
			}
			want := 1
			if existing {
				want = 0
			}
			if len(found) != want {
				t.Fatalf("%s existing=%v: %d commands", name, existing, len(found))
			}
			if len(found) == 1 && found[0][index(found[0], "/d")+1] != fontDefault(t, name).Data {
				t.Errorf("%s: %q", name, found[0])
			}
		}
	}
	if Version < 7 {
		t.Errorf("Version %d", Version)
	}
}

func TestJapaneseProfile(t *testing.T) {
	issued := commands(t, "ja", false)
	if len(values(issued, FontProfile, "CaptionFont")) == 0 {
		t.Error("no CaptionFont")
	}
	if got := values(issued, `HKCU\Control Panel\Desktop\WindowMetrics`, "IconSpacing"); !reflect.DeepEqual(got, []string{"-1170"}) {
		t.Errorf("IconSpacing %q", got)
	}
	if got := values(issued, `HKCU\Control Panel\Desktop\WindowMetrics`, "AppliedDPI"); !reflect.DeepEqual(got, []string{"96"}) {
		t.Errorf("AppliedDPI %q", got)
	}
	if got := values(issued, `HKCU\Console`, "FaceName"); !reflect.DeepEqual(got, []string{"MS Gothic"}) {
		t.Errorf("Console FaceName %q", got)
	}
	for _, args := range issued {
		if has(args, "MS Shell Dlg") {
			t.Errorf("Japanese XP substitutes MS Shell Dlg: %q", args)
		}
	}
}

func TestEnglishProfile(t *testing.T) {
	issued := commands(t, "en", false)
	// English Luna: Wine reads the theme's own fonts; the 75px icon spacing is Wine's default.
	for _, args := range issued {
		if has(args, FontProfile) {
			t.Errorf("English XP has a font profile: %q", args)
		}
	}
	if got := values(issued, `HKCU\Control Panel\Desktop\WindowMetrics`, "IconSpacing"); len(got) != 0 {
		t.Errorf("IconSpacing %q", got)
	}
	if got := values(issued, `HKCU\Console`, "FaceName"); !reflect.DeepEqual(got, []string{"Terminal"}) {
		t.Errorf("Console FaceName %q", got)
	}
	if got := values(issued, `HKCU\Console`, "FontSize"); !reflect.DeepEqual(got, []string{"0x000c0008"}) {
		t.Errorf("Console FontSize %q", got)
	}
	var shellDlg [][]string
	for _, args := range issued {
		if has(args, "MS Shell Dlg") {
			shellDlg = append(shellDlg, args)
		}
	}
	if len(shellDlg) != 1 {
		t.Fatalf("MS Shell Dlg: %q", shellDlg)
	}
	if !has(shellDlg[0], "Microsoft Sans Serif") {
		t.Errorf("MS Shell Dlg: %q", shellDlg[0])
	}
	// Wine reads font substitutes in the 64-bit view; the explicit view is kept.
	if got := ShellView(shellDlg[0]); !reflect.DeepEqual(got, shellDlg[0]) || got[len(got)-1] != "/reg:64" {
		t.Errorf("ShellView(%q) = %q", shellDlg[0], got)
	}
}

func TestExistingValuesKept(t *testing.T) {
	for _, language := range []string{"ja", "en", "de"} {
		if got := values(commands(t, language, true), `HKCU\Console`, "FaceName"); len(got) != 0 {
			t.Errorf("%s: Console FaceName written over: %q", language, got)
		}
	}
}

func TestShellView(t *testing.T) {
	if got := ShellView([]string{"reg", "add", "K", "/f"}); !reflect.DeepEqual(got, []string{"reg", "add", "K", "/f", "/reg:32"}) {
		t.Errorf("reg: %q", got)
	}
	if got := ShellView([]string{"wineboot", "-u"}); !reflect.DeepEqual(got, []string{"wineboot", "-u"}) {
		t.Errorf("wineboot: %q", got)
	}
}

func TestClassicFonts(t *testing.T) {
	for _, c := range []struct {
		language, face string
		height         int32
	}{{"ja", "MS UI Gothic", -12}, {"en", "Tahoma", -11}, {"de", "Tahoma", -11}} {
		var issued [][]string
		err := InstallClassicFonts(func(args ...string) error {
			issued = append(issued, args)
			return nil
		}, func(key, name string) bool { return false }, c.language)
		if err != nil {
			t.Fatal(err)
		}
		if len(issued) != 6 {
			t.Fatalf("%s: %d commands", c.language, len(issued))
		}
		for _, args := range issued {
			f := parseLogfont(t, args[index(args, "/d")+1])
			weight := int32(400)
			if args[4] == "CaptionFont" || args[4] == "SmallCaptionFont" {
				weight = 700
			}
			if f.height != c.height || f.face != c.face || f.weight != weight {
				t.Errorf("%s %s: %+v", c.language, args[4], f)
			}
		}
	}
}
