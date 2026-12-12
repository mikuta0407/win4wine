// Package win2kdefaults is the port of prefix/win2k_defaults.py: the
// selected registry defaults of the user's Windows 2000 setup media
// (hivedef.inf, hivesft.inf, hivesys.inf, optional.inf), installed into a
// prefix from a temporary INF that Wine's AddReg processing reads.
package win2kdefaults

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// NTRoot is NT_ROOT.
const NTRoot = `SOFTWARE\Microsoft\Windows NT\CurrentVersion`

// UserRoots are Display Properties' colour schemes and the current one:
// Control Panel\Appearance.
var UserRoots = []string{"AppEvents", `Control Panel\PowerCfg`, `Control Panel\Cursors`, `Control Panel\Appearance`}

// CursorSchemes are the Mouse dialog's pointer schemes (OPTIONAL.INF, the
// Accessibility component).
var CursorSchemes = []string{`Software\Microsoft\Windows\CurrentVersion\Control Panel\Cursors\Schemes`}

// MachineRoots are MACHINE_ROOTS. Display Properties' screen saver
// (system.ini [boot] SCRNSAVE.EXE) is the user's Control Panel\Desktop
// value, which the session reads.
var MachineRoots = []string{
	NTRoot + `\Time Zones`, NTRoot + `\Fonts`, NTRoot + `\FontSubstitutes`,
	NTRoot + `\FontLink`, NTRoot + `\IniFileMapping\control.ini`,
	NTRoot + `\IniFileMapping\system.ini\boot`, `SOFTWARE\Microsoft\Windows\CurrentVersion\Controls Folder\PowerCfg`,
}

// SystemRoots are SYSTEM_ROOTS.
var SystemRoots = []string{`SYSTEM\CurrentControlSet\Control\Keyboard Layouts`}

// space is Python's \s for str patterns (str.isspace).
const space = `[\t\n\v\f\r\x1c-\x1f \x{85}\x{a0}\x{1680}\x{2000}-\x{200a}\x{2028}\x{2029}\x{202f}\x{205f}\x{3000}]`

// row is ROW: an empty flags field is REG_SZ (0), as OPTIONAL.INF's
// pointer schemes have it. (\d is Unicode's decimal digits, as in Python.)
var row = regexp.MustCompile(`(?i)^(HKCU|HKLM)` + space + `*,` + space + `*"([^"]+)"` + space + `*,` + space +
	`*("(?:[^"]|"")*"|[^,;]*)` + space + `*,` + space + `*(0x[\p{Nd}a-f]+|0|)(.*)$`)

// keyRow is KEY_ROW.
var keyRow = regexp.MustCompile(`(?i)^(HKCU|HKLM)` + space + `*,` + space + `*"([^"]+)"` + space + `*$`)

// continuation is a backslash line continuation.
var continuation = regexp.MustCompile(`\\[ \t]*\r?\n[ \t]*`)

// fold is str.casefold() for the characters whose full case folding is not
// their lower case.
var fold = strings.NewReplacer("ß", "ss", "ẞ", "ss", "ſ", "s", "ς", "σ", "µ", "μ",
	"ﬀ", "ff", "ﬁ", "fi", "ﬂ", "fl", "ﬃ", "ffi", "ﬄ", "ffl", "ﬅ", "st", "ﬆ", "st")

// Casefold is str.casefold().
func Casefold(s string) string { return fold.Replace(pystr.Lower(s)) }

// Matches is matches(KEY, ROOTS): KEY is one of ROOTS or below one.
func Matches(key string, roots []string) bool {
	key = Casefold(key)
	for _, root := range roots {
		r := Casefold(root)
		if key == r || strings.HasPrefix(key, r+`\`) {
			return true
		}
	}
	return false
}

func hasRoot(key string, root string) bool { return Matches(key, []string{root}) }

// BuildINF is build_inf(SOURCE, USER, LANGUAGE, MACHINE_ROOTS): the exact
// strings and data of the setup INF in a local INF. Wine parses AddReg.
func BuildINF(source string, user bool, language string, machineRoots []string) (string, error) {
	raw, err := os.ReadFile(source)
	if err != nil {
		return "", err
	}
	var contents string
	switch {
	case strings.HasPrefix(string(raw), "\xff\xfe") || strings.HasPrefix(string(raw), "\xfe\xff"):
		contents = textenc.UTF16(raw)
	case language == "ja":
		contents = textenc.CP932Strict(raw)
	default:
		contents = textenc.CP1252Strict(raw)
	}
	contents = continuation.ReplaceAllString(contents, "")
	var entries, strs []string
	inStrings := false
	for _, line := range pystr.SplitLines(contents) {
		line = pystr.Strip(line)
		if strings.HasPrefix(line, "[") {
			folded := Casefold(line)
			inStrings = strings.HasPrefix(folded, "[strings]") || strings.HasPrefix(folded, "[strings.")
			if inStrings {
				strs = append(strs, line)
			}
			continue
		}
		if inStrings {
			strs = append(strs, line)
			continue
		}
		if m := keyRow.FindStringSubmatch(line); m != nil && user && strings.ToUpper(m[1]) == "HKCU" && Matches(m[2], UserRoots) {
			// A key without values (hivedef.inf's Control Panel\Cursors,
			// which a genuine install has and the Mouse dialog writes into).
			entries = append(entries, fmt.Sprintf(`HKCU,"%s"`, m[2]))
			continue
		}
		m := row.FindStringSubmatch(line)
		if m == nil {
			continue
		}
		hive, key, name, flag, data := strings.ToUpper(m[1]), m[2], m[3], m[4], m[5]
		if user && hive == "HKCU" && Matches(key, UserRoots) {
			flags := parseFlags(flag)
			if flags&4 != 0 { // The port only installs defaults.
				continue
			}
			entries = append(entries, fmt.Sprintf(`HKCU,"%s",%s,%s%s`, key, name, hex10(flags|2), data))
			if hasRoot(key, "AppEvents") {
				entries = append(entries, fmt.Sprintf(`HKU,".Default\%s",%s,%s%s`, key, name, hex10(flags|2), data))
			}
		} else if !user && hive == "HKLM" && Matches(key, machineRoots) {
			flags := parseFlags(flag)
			if flags&4 != 0 {
				continue
			}
			if hasRoot(key, NTRoot+`\Time Zones`) {
				flags &^= 2 // Replace Wine's default display records for the Win2k applet.
			} else {
				flags |= 2 // Preserve existing user or Wine values.
			}
			for _, view := range []int64{0x1000, 0x4000} {
				entries = append(entries, fmt.Sprintf(`HKLM,"%s",%s,%s%s`, key, name, hex10(flags&^0x5000|view), data))
			}
		}
	}
	if len(entries) == 0 {
		return "", fmt.Errorf("No setup defaults in %s", pypath.Name(source))
	}
	lines := []string{"[Version]", `Signature="$Windows NT$"`, "", "[Win4WineDefaults]", "AddReg=Defaults", "", "[Defaults]"}
	lines = append(lines, entries...)
	lines = append(lines, "")
	lines = append(lines, strs...)
	lines = append(lines, "")
	return strings.Join(lines, "\r\n"), nil
}

func parseFlags(flag string) int64 {
	if flag == "" {
		flag = "0"
	}
	return pyint.Must(flag, 0)
}

// hex10 is f'{n:#010x}'.
func hex10(n int64) string {
	if n < 0 {
		return fmt.Sprintf("-0x%07x", -n)
	}
	return fmt.Sprintf("0x%08x", n)
}

// Install is install(prefix, assets): the defaults installed into PREFIX
// (language LANG) with RUN (the prefix's `wine ARGS...`, check=True), from
// the locally extracted INFs only.
func Install(prefix, lang, assets string, run func(args ...string)) {
	player := pypath.Join(winerun.Root(), ".local/bridge/win2k-defaults.exe")
	directory := pypath.Join(assets, "setup")
	for _, job := range []struct {
		file  string
		user  bool
		roots []string
	}{
		{"hivedef.inf", true, nil}, {"hivesft.inf", false, MachineRoots},
		{"hivesys.inf", false, SystemRoots}, {"optional.inf", false, CursorSchemes},
	} {
		source := pypath.Join(directory, job.file)
		if info, err := os.Stat(source); err != nil || !info.Mode().IsRegular() {
			continue
		}
		installOne(prefix, lang, source, job.user, job.roots, player, run)
	}
}

func installOne(prefix, lang, source string, user bool, roots []string, player string, run func(args ...string)) {
	staged, err := os.CreateTemp(prefix, "tmp*.inf")
	if err != nil {
		panic(err)
	}
	defer os.Remove(staged.Name())
	defer staged.Close()
	text, err := BuildINF(source, user, lang, roots)
	if err != nil {
		panic(err)
	}
	if _, err := staged.Write(textenc.UTF16Bytes(text)); err != nil {
		panic(err)
	}
	if err := staged.Sync(); err != nil {
		panic(err)
	}
	name, _ := filepath.Abs(staged.Name())
	run(player, "Z:"+strings.ReplaceAll(name, "/", `\`))
}
