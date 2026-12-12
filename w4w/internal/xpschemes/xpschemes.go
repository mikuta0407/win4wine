// Package xpschemes is `w4w xp-schemes`, the port of prefix/xp_schemes.py:
// XP's color schemes for Display Properties, made from the user's own files.
//
// At a user's first logon XP's themeui.dll turns the classic appearance
// schemes of HIVEDEF.INF (HKCU\Control Panel\Appearance\Schemes, one binary
// value per scheme and size) into the form its Appearance page reads: New
// Schemes, one key per scheme with a key per size. Under Wine it does not do
// so, so this makes the same values from the same files (the user's
// HIVEDEF.INF and themeui.dll):
//
//   - a scheme's name is the first of themeui's strings 850-899 that the
//     legacy name starts with ("High Contrast #1" for "High Contrast #1
//     (large)"); the schemes come in the order of their first size in the INF;
//   - a size is normal, large or extra large by the INF's string name
//     (_LARGE, _EXTRA_LARGE), named by themeui's strings 2019-2021, ordered
//     as in the INF;
//   - its values are the legacy scheme's: the metrics (Size #0-#8), its six
//     fonts (Font #0-#5) and 29 colors (Color #0-#28), and the menu highlight
//     and menu bar colors (Color #29, #30) of the highlight and menu colors;
//   - Contrast is 0, or for the High Contrast schemes (themeui's names
//     853-864) 1 on a dark window color and 2 on a light one; Flat Menus is 0.
//
// The Themes key's DefaultVisualStyleOn and DefaultVisualStyleOff are the
// visual style the Windows XP and Windows Classic themes turn on (Luna) and
// the classic scheme they turn to (the INF's current one, normal size).
package xpschemes

import (
	"encoding/binary"
	"fmt"
	"os"
	"sort"
	"strings"

	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/xpreg"
)

// Schemes is the legacy schemes' key.
const Schemes = `Control Panel\Appearance\Schemes`

// sizes are the size names' string IDs.
var sizes = map[string]int{"normal": 2019, "large": 2020, "extra large": 2021}

// The legacy SCHEMEDATA: version, NONCLIENTMETRICSW (without its own size),
// the icon title font and the colors. New Schemes put the icon title font
// (Font #3) before the status and message fonts.
const (
	logfont = 92
	colors  = 596
)

var (
	metrics = [][2]int{{8, 0}, {12, 1}, {16, 2}, {20, 3}, {24, 4}, {120, 5}, {124, 6}, {220, 7}, {224, 8}}
	fonts   = []int{28, 128, 228, 504, 320, 412}
)

// Strings is the string table of a PE file: {ID: text}, in the file's own
// language where it has English beside it (XP's service pack files do).
func Strings(dll string) (map[int]string, error) {
	data, err := os.ReadFile(dll)
	if err != nil {
		return nil, err
	}
	f := pe.Parse(data)
	offset := func(rva uint32) int {
		at, ok := f.Offset(rva)
		if !ok {
			panic(fmt.Errorf("RVA outside the image"))
		}
		return at
	}
	base := offset(f.ResRVA)
	result := map[int]string{}
	for _, kind := range f.Entries(base) {
		if kind.Name != 6 || kind.Target&0x80000000 == 0 {
			continue
		}
		for _, block := range f.Entries(base + int(kind.Target&0x7fffffff)) {
			// dict(entries): the last of a repeated language wins, in the
			// place of its first; then English last.
			languages := omap.New[uint32, uint32]()
			for _, e := range f.Entries(base + int(block.Target&0x7fffffff)) {
				languages.Set(e.Name, e.Target)
			}
			keys := append([]uint32(nil), languages.Keys()...)
			sort.SliceStable(keys, func(i, j int) bool { return keys[i] != 0x409 && keys[j] == 0x409 })
			if len(keys) > 1 {
				keys = keys[:1]
			}
			for _, language := range keys {
				leaf, _ := languages.Get(language)
				rva := pe.U32(data, base+int(leaf))
				at := offset(rva)
				for k := 0; k < 16; k++ {
					length := int(pe.U16(data, at))
					if length > 0 {
						result[(int(block.Name)-1)*16+k] = textenc.UTF16LE(pe.Slice(data, at+2, at+2+2*length))
					}
					at += 2 + 2*length
				}
			}
		}
	}
	return result, nil
}

// Legacy is a legacy scheme: its INF string name, legacy name and data.
type Legacy struct {
	Token, Name string
	Data        []byte
}

// LegacySchemes are the legacy schemes in the INF's order.
func LegacySchemes(infText string) []Legacy {
	names := map[string]string{}
	section := ""
	for _, raw := range pystr.SplitLines(infText) {
		line := pystr.Strip(raw)
		if strings.HasPrefix(line, "[") {
			section = pystr.Lower(pystr.StripChars(line, "[]"))
		} else if section == "strings" && strings.Contains(line, "=") && !strings.HasPrefix(line, ";") {
			key, value, _ := strings.Cut(line, "=")
			names[pystr.Lower(pystr.Strip(key))] = pystr.StripChars(pystr.Strip(value), `"`)
		}
	}
	var logical []string
	current := ""
	for _, raw := range pystr.SplitLines(infText) {
		line := pystr.RStrip(raw)
		if strings.HasSuffix(line, `\`) {
			current += line[:len(line)-1]
			continue
		}
		logical = append(logical, current+line)
		current = ""
	}
	var result []Legacy
	for _, line := range logical {
		fields := xpreg.Fields(line)
		if len(fields) < 5 || strings.ToUpper(fields[0]) != "HKCU" || strings.ReplaceAll(fields[1], `\\`, `\`) != Schemes {
			continue
		}
		token := pystr.StripChars(fields[2], "%")
		var data []byte
		for _, value := range fields[4:] {
			if value == "" {
				continue
			}
			n, err := pyint.Parse(value, 16)
			if err != nil {
				panic(err)
			}
			if n < 0 || n > 255 {
				panic(fmt.Errorf("bytes must be in range(0, 256)"))
			}
			data = append(data, byte(n))
		}
		name, ok := names[pystr.Lower(token)]
		if !ok {
			name = token
		}
		result = append(result, Legacy{token, name, data})
	}
	return result
}

func sizeOf(token string) string {
	token = strings.ToUpper(token)
	if strings.HasSuffix(token, "_EXTRA_LARGE") {
		return "extra large"
	}
	if strings.HasSuffix(token, "_LARGE") {
		return "large"
	}
	return "normal"
}

func quote(text string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(text, `\`, `\\`), `"`, `\"`) + `"`
}

func hexes(data []byte) string {
	parts := make([]string, len(data))
	for i, b := range data {
		parts[i] = fmt.Sprintf("%02x", b)
	}
	return strings.Join(parts, ",")
}

func contrast(display int, window uint32) int {
	if display < 853 || display >= 865 {
		return 0
	}
	red, green, blue := window&0xff, window>>8&0xff, window>>16&0xff
	if red+green+blue > 3*0x80 {
		return 2
	}
	return 1
}

type schemeSize struct {
	size, legacy string
	data         []byte
}

// Registry is the .reg text of the schemes of the INF's text and themeui.dll.
func Registry(infText, themeui string) (string, error) {
	texts, err := Strings(themeui)
	if err != nil {
		return "", err
	}
	type name struct {
		id   int
		text string
	}
	var names []name
	for i := 850; i < 900; i++ {
		if t := texts[i]; t != "" {
			names = append(names, name{i, t})
		}
	}
	schemes := omap.New[int, *[]schemeSize]()
	for _, l := range LegacySchemes(infText) {
		var matches []name
		for _, n := range names {
			if strings.HasPrefix(l.Name, n.text) {
				matches = append(matches, n)
			}
		}
		if len(matches) == 0 {
			continue
		}
		longest := 0
		for _, m := range matches {
			if n := len([]rune(m.text)); n > longest {
				longest = n
			}
		}
		display := -1
		for _, m := range matches {
			if len([]rune(m.text)) == longest && (display < 0 || m.id < display) {
				display = m.id
			}
		}
		list := schemes.SetDefault(display, &[]schemeSize{})
		*list = append(*list, schemeSize{sizeOf(l.Token), l.Name, l.Data})
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	root := `HKEY_CURRENT_USER\Control Panel\Appearance\New Schemes`
	number := 0
	for display, list := range schemes.All() {
		lines = append(lines, fmt.Sprintf(`[%s\%d]`, root, number), fmt.Sprintf(`"DisplayName"="@themeui.dll,-%d"`, display), "")
		for index, s := range *list {
			values := map[string]string{}
			cs := make([]uint32, 29)
			for i := range cs {
				cs[i] = binary.LittleEndian.Uint32(s.data[colors+4*i : colors+4*i+4])
			}
			all := append(append([]uint32(nil), cs...), cs[13], cs[4])
			for i, color := range all {
				values[fmt.Sprintf("Color #%d", i)] = fmt.Sprintf("dword:%08x", color)
			}
			values["Contrast"] = fmt.Sprintf("dword:%08x", contrast(display, cs[5]))
			values["DisplayName"] = fmt.Sprintf(`"@themeui.dll,-%d"`, sizes[s.size])
			values["Flat Menus"] = "dword:00000000"
			for i, at := range fonts {
				values[fmt.Sprintf("Font #%d", i)] = "hex:" + hexes(pe.Slice(s.data, at, at+logfont))
			}
			values["LegacyName"] = quote(s.legacy)
			for _, m := range metrics {
				v := int64(int32(binary.LittleEndian.Uint32(s.data[m[0] : m[0]+4])))
				b := make([]byte, 8)
				binary.LittleEndian.PutUint64(b, uint64(v))
				values[fmt.Sprintf("Size #%d", m[1])] = "hex(b):" + hexes(b)
			}
			lines = append(lines, fmt.Sprintf(`[%s\%d\Sizes\%d]`, root, number, index))
			keys := make([]string, 0, len(values))
			for k := range values {
				keys = append(keys, k)
			}
			sort.Strings(keys)
			for _, k := range keys {
				lines = append(lines, quote(k)+"="+values[k])
			}
			lines = append(lines, "")
		}
		number++
	}
	// The themes' visual style settings: Luna, or the INF's current classic scheme.
	current := ""
	if found := xpregValues(infText, `Control Panel\Appearance`, "Current"); len(found) > 0 {
		current = found[0][1]
	}
	themes := `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes`
	style := `%ResourceDir%\themes\Luna\Luna.msstyles`
	normal, ok := texts[2019]
	if !ok {
		normal = "Normal"
	}
	lines = append(lines, `[`+themes+`\DefaultVisualStyleOff]`, `"InstallVisualStyle"=hex(2):00,00`,
		`"InstallVisualStyleColor"=`+quote(current), `"InstallVisualStyleSize"=`+quote(normal),
		"", `[`+themes+`\DefaultVisualStyleOn]`,
		`"InstallVisualStyle"=hex(2):`+hexes(textenc.UTF16LEBytes(style+"\x00")),
		`"InstallVisualStyleColor"="NormalColor"`, `"InstallVisualStyleSize"="NormalSize"`, "")
	return strings.Join(lines, "\r\n") + "\r\n", nil
}

// xpregValues are (key, value) of the INF's HKCU lines that set NAME under KEY (the first).
func xpregValues(infText, key, name string) [][2]string {
	text := xpreg.HiveEntries(infText, "HKCU", []string{key}, xpreg.Options{})
	var found [][2]string
	for _, line := range pystr.SplitLines(text) {
		if strings.HasPrefix(line, quote(name)+"=") {
			_, value, _ := strings.Cut(line, "=")
			found = append(found, [2]string{key, pystr.StripChars(value, `"`)})
		}
	}
	if len(found) > 1 {
		found = found[:1]
	}
	return found
}

// Main runs `w4w xp-schemes HIVEDEF.INF THEMEUI.DLL`: the .reg text, on stdout.
func Main(args []string) int {
	if len(args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: w4w xp-schemes HIVEDEF.INF THEMEUI.DLL")
		return 1
	}
	text, err := xpreg.ReadINF(args[0])
	if err != nil {
		panic(err)
	}
	out, err := Registry(text, args[1])
	if err != nil {
		panic(err)
	}
	fmt.Print(out)
	return 0
}
