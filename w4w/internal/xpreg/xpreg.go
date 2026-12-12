// Package xpreg is `w4w xpreg`, the port of xp-explorer/scripts/xpreg.py:
// registry entries of XP's own self-registration, for chosen classes.
//
// XP's shell DLLs (shell32, shdocvw, browseui, ...) carry their registration
// as an INF in a REGINST resource, which DllRegisterServer installs.
// Installing it whole would replace Wine's own registrations, so this reads
// the user's local XP files and keeps only the HKCR\CLSID\{...} keys of the
// classes asked for (and their Shell Extensions Approved values), as a .reg
// file. The package also has the INF helpers other modules use: ReadINF,
// Reginst, Fields and HiveEntries.
package xpreg

import (
	"fmt"
	"math/big"
	"os"
	"regexp"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/pe"
	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

const usage = `Registry entries of XP's own self-registration, for chosen classes.

XP's shell DLLs (shell32, shdocvw, browseui, ...) carry their registration as
an INF in a REGINST resource, which DllRegisterServer installs. Installing
it whole would replace Wine's own registrations, so this reads the user's
local XP files and keeps only the HKCR\CLSID\{...} keys of the classes asked
for (and their Shell Extensions Approved values), as a .reg file.

Usage: w4w xpreg OUTPUT.reg DLL:{CLSID}[,{CLSID}...] ...
`

// DecodeINF is the text of an INF's bytes: Unicode (UTF-16 with its byte
// order mark, as Japanese XP's are) or ANSI (English XP's; Latin-1 keeps
// every byte).
func DecodeINF(data []byte) string {
	if len(data) >= 2 && ((data[0] == 0xff && data[1] == 0xfe) || (data[0] == 0xfe && data[1] == 0xff)) {
		return textenc.UTF16(data)
	}
	return textenc.Latin1(data)
}

// ReadINF is read_inf(path): DecodeINF of the file.
func ReadINF(path string) (string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return DecodeINF(data), nil
}

// Reginst is the REGINST resource of a PE file, as text. An ANSI one is in
// the code page of the file's language (ENCODING: latin-1, the default when
// "", cp932 or cp1252).
func Reginst(path, encoding string) (string, error) {
	if encoding == "" {
		encoding = "latin-1"
	}
	data, err := os.ReadFile(path)
	if err != nil {
		return "", err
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
	name := func(value uint32) (string, bool) {
		if value&0x80000000 == 0 {
			return "", false
		}
		at := base + int(value&0x7fffffff)
		length := int(pe.U16(data, at))
		return textenc.UTF16LE(pe.Slice(data, at+2, at+2+2*length)), true
	}
	for _, kind := range f.Entries(base) {
		if n, ok := name(kind.Name); !ok || n != "REGINST" {
			continue
		}
		for _, named := range f.Entries(base + int(kind.Target&0x7fffffff)) {
			for _, leaf := range f.Entries(base + int(named.Target&0x7fffffff)) {
				rva := pe.U32(data, base+int(leaf.Target))
				size := int(pe.U32(data, base+int(leaf.Target)+4))
				start := offset(rva)
				raw := pe.Slice(data, start, offset(rva)+size)
				if len(raw) > 1 && raw[1] == 0 {
					return textenc.UTF16LE(raw), nil
				}
				return textenc.Decode(raw, encoding)
			}
		}
	}
	return "", exit.Fail("%s: no REGINST resource", path)
}

// Fields are the comma-separated fields of an INF line, with quotes and a
// trailing comment removed; two quotes in a quoted field are one (batfile's
// command is "%1" %*).
func Fields(line string) []string {
	var out []string
	var current strings.Builder
	quoted, skip := false, false
	runes := []rune(line)
	for i, c := range runes {
		switch {
		case skip:
			skip = false
		case c == '"' && quoted && i+1 < len(runes) && runes[i+1] == '"':
			current.WriteRune('"')
			skip = true
		case c == '"':
			quoted = !quoted
		case c == ';' && !quoted:
			out = append(out, pystr.Strip(current.String()))
			return out
		case c == ',' && !quoted:
			out = append(out, pystr.Strip(current.String()))
			current.Reset()
		default:
			current.WriteRune(c)
		}
	}
	return append(out, pystr.Strip(current.String()))
}

// Rename is one of HiveEntries' renames: OLD (any case) becomes NEW.
type Rename struct{ Old, New string }

func applyRenames(value string, renames []Rename) string {
	for _, r := range renames {
		re := regexp.MustCompile("(?i)" + regexp.QuoteMeta(r.Old))
		value = re.ReplaceAllLiteralString(value, r.New)
	}
	return value
}

var percent = regexp.MustCompile(`%([^%]+)%`)

func quote(value string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(value, `\`, `\\`), `"`, `\"`) + `"`
}

// Keys is the .reg keys of a conversion in order, each with its value lines.
type Keys = omap.Map[string, *[]string]

func addKey(keys *Keys, key string) *[]string {
	if v, ok := keys.Get(key); ok {
		return v
	}
	v := &[]string{}
	keys.Set(key, v)
	return v
}

func formatInt(n *big.Int, width int) string {
	return fmt.Sprintf("%0*x", width, n)
}

func hexUTF16(s string) string {
	data := textenc.UTF16LEBytes(s)
	parts := make([]string, len(data))
	for i, b := range data {
		parts[i] = fmt.Sprintf("%02x", b)
	}
	return strings.Join(parts, ",")
}

func mustInt(text string, base int) *big.Int {
	n, err := pyint.ParseBig(text, base)
	if err != nil {
		panic(err)
	}
	return n
}

// Convert is convert(text, module, classes, renames): the keys of CLASSES
// in a REGINST's TEXT, MODULE being the DLL's file name.
func Convert(text, module string, classes []string, renames []Rename) *Keys {
	strs := map[string]string{}
	section := ""
	for _, raw := range pystr.SplitLines(text) {
		var line string
		if !strings.HasPrefix(pystr.LStrip(raw), `"`) {
			line = pystr.Strip(strings.SplitN(raw, ";", 2)[0])
		} else {
			line = pystr.Strip(raw)
		}
		if line == "" {
			continue
		}
		if strings.HasPrefix(line, "[") {
			section = pystr.Lower(pystr.StripChars(line, "[]"))
			continue
		}
		if section == "strings" && strings.Contains(line, "=") {
			key, value, _ := strings.Cut(line, "=")
			strs[pystr.Lower(pystr.Strip(key))] = strings.Join(Fields(value), ",")
		}
	}
	builtin := map[string]string{"11": `C:\windows\system32`, "25": `C:\windows`, "10": `C:\windows`,
		"_sys_mod_path": `C:\windows\system32\` + module, "_mod_path": `C:\windows\system32\` + module}
	expand := func(value string) string {
		return percent.ReplaceAllStringFunc(value, func(m string) string {
			name := pystr.Lower(m[1 : len(m)-1])
			if v, ok := builtin[name]; ok {
				return v
			}
			if v, ok := strs[name]; ok {
				return v
			}
			return m
		})
	}
	wanted := map[string]bool{}
	for _, c := range classes {
		wanted[pystr.Lower(c)] = true
	}
	clsidKey := regexp.MustCompile(`^CLSID\\(\{[0-9a-fA-F-]+\})`)
	keys := omap.New[string, *[]string]()
	for _, raw := range pystr.SplitLines(text) {
		upper := strings.ToUpper(raw)
		if !strings.HasPrefix(upper, "HKCR,") && !strings.HasPrefix(upper, "HKLM,") {
			continue
		}
		f := append(Fields(raw), "", "", "", "", "")
		root, key, name, flags, value := f[0], f[1], f[2], f[3], f[4]
		key = expand(key)
		approved := strings.ToUpper(root) == "HKLM" && strings.Contains(pystr.Lower(key), `shell extensions\approved`)
		clsid, has := "", false
		if m := clsidKey.FindStringSubmatch(key); m != nil {
			clsid, has = pystr.Lower(m[1]), true
		} else if approved {
			clsid, has = pystr.Lower(expand(name)), true
		}
		if !has || !wanted[clsid] {
			continue
		}
		name, value, flags = expand(name), expand(value), expand(flags)
		value = applyRenames(value, renames)
		var flag int64
		if flags != "" {
			flag = mustInt(flags, 0).Int64()
		}
		hive := "HKEY_LOCAL_MACHINE"
		if strings.ToUpper(root) == "HKCR" {
			hive = "HKEY_CLASSES_ROOT"
		}
		values := addKey(keys, hive+`\`+key)
		if name == "" && value == "" && flags == "" {
			continue // the key alone
		}
		left := "@"
		if name != "" {
			left = quote(name)
		}
		switch {
		case flag&0x00010001 == 0x00010001:
			*values = append(*values, left+"=dword:"+formatInt(mustInt(value, 0), 8))
		case flag&0x00020000 != 0:
			*values = append(*values, left+"=hex(2):"+hexUTF16(value+"\x00"))
		default:
			*values = append(*values, left+"="+quote(value))
		}
	}
	return keys
}

// Hives are the INF roots' registry names.
var Hives = map[string]string{"HKCU": "HKEY_CURRENT_USER", "HKLM": "HKEY_LOCAL_MACHINE", "HKCR": "HKEY_CLASSES_ROOT"}

// Options are hive_entries' keyword arguments.
type Options struct {
	Exclude []string          // keys left out (with their subkeys)
	Extra   map[string]string // strings added (a REGINST's %_SYS_MOD_PATH%, an INF's directory IDs)
	Renames []Rename          // replacements in the values
	Install []string          // the install sections of an INF (nil: none given)
}

func underPrefix(lower string, prefixes []string, emptyMatches bool) bool {
	for _, p := range prefixes {
		pl := pystr.Lower(p)
		if (emptyMatches && p == "") || lower == pl || strings.HasPrefix(lower, pl+`\`) {
			return true
		}
	}
	return false
}

// HiveEntries is hive_entries(text, root, prefixes, ...): the ROOT lines of
// an XP setup hive INF (HIVEDEF.INF, HIVESFT.INF) under one of PREFIXES (and
// none of Exclude), as .reg text. INF AddReg flags: 0x1 binary (its type in
// the high word), 0x10 the key alone, 0x10000 REG_MULTI_SZ, 0x20000
// REG_EXPAND_SZ, 0x10001 REG_DWORD; [Strings] are expanded, %SystemRoot%
// and the like are left for REG_EXPAND_SZ. An empty prefix takes every key.
func HiveEntries(text, root string, prefixes []string, o Options) string {
	strs := map[string]string{}
	section := ""
	for _, raw := range pystr.SplitLines(text) {
		line := pystr.Strip(raw)
		if strings.HasPrefix(line, "[") {
			section = pystr.Lower(pystr.StripChars(line, "[]"))
		} else if section == "strings" && strings.Contains(line, "=") && !strings.HasPrefix(line, ";") {
			key, value, _ := strings.Cut(line, "=")
			strs[pystr.Lower(pystr.Strip(key))] = strings.Join(Fields(value), ",")
		}
	}
	for k, v := range o.Extra {
		strs[pystr.Lower(k)] = v
	}
	expand := func(value string) string {
		// Renames first: they may name an INF string (%MSIEXPLORE%).
		value = applyRenames(value, o.Renames)
		value = percent.ReplaceAllStringFunc(value, func(m string) string {
			if v, ok := strs[pystr.Lower(m[1:len(m)-1])]; ok {
				return v
			}
			return m
		})
		value = strings.ReplaceAll(value, "%%", "%")
		return applyRenames(value, o.Renames)
	}
	// Join continuation lines (ending in a backslash).
	var logical []string
	current := ""
	for _, raw := range pystr.SplitLines(text) {
		line := pystr.RStrip(raw)
		if strings.HasSuffix(line, `\`) {
			current += line[:len(line)-1]
			continue
		}
		logical = append(logical, current+line)
		current = ""
	}
	sectionName := func(line string) string {
		s := pystr.Strip(line)
		r := []rune(s)
		return pystr.Lower(strings.SplitN(string(r[1:]), "]", 2)[0])
	}
	// As XP's setup: [AddReg] adds and [DelReg...] deletes in a hive INF; in
	// a REGINST, the sections its install section names (AddReg=, DelReg=).
	sections := map[string]bool{}
	for _, l := range logical {
		if strings.HasPrefix(pystr.Strip(l), "[") {
			sections[sectionName(l)] = true
		}
	}
	add := map[string]bool{"addreg": true}
	del := map[string]bool{}
	for s := range sections {
		if strings.HasPrefix(s, "delreg") {
			del[s] = true
		}
	}
	if len(o.Install) > 0 || !sections["addreg"] {
		add, del = map[string]bool{}, map[string]bool{}
		installName, hasName := "", false
		wanted := []string{"regdll", "defaultinstall"}
		if len(o.Install) > 0 {
			wanted = nil
			for _, w := range o.Install {
				wanted = append(wanted, pystr.Lower(w))
			}
		}
		sectionOK := func() bool {
			if !hasName {
				return false
			}
			for _, w := range wanted {
				if w == installName {
					return true
				}
			}
			return false
		}
		for _, raw := range logical {
			line := pystr.Strip(raw)
			if strings.HasPrefix(line, "[") {
				installName, hasName = sectionName(line), true
			} else if sectionOK() && strings.Contains(line, "=") {
				d, names, _ := strings.Cut(line, "=")
				directive := pystr.Lower(pystr.Strip(d))
				names = pystr.Strip(names)
				var target map[string]bool
				if directive == "addreg" {
					target = add
				} else if directive == "delreg" {
					target = del
				}
				if target != nil {
					for _, n := range strings.Split(names, ",") {
						target[pystr.Lower(pystr.Strip(n))] = true
					}
				}
			}
		}
	}
	keys := omap.New[string, *[]string]()
	var deleted []string
	section, inSection := "", false
	rootUpper := strings.ToUpper(root)
	hive := Hives[rootUpper]
	named := map[string]int64{"REG_SZ": 0, "REG_EXPAND_SZ": 0x20000, "REG_MULTI_SZ": 0x10000, "REG_DWORD": 0x10001,
		"REG_BINARY": 0x1, "REG_NONE": 0x20001,
		// A REGINST may use advpack's names for them without defining them.
		"%REGSZ%": 0, "%REGEXSZ%": 0x20000, "%REGDW%": 0x10001, "%REGMULTISZ%": 0x10000, "%REGBIN%": 0x1}
	for _, line := range logical {
		if strings.HasPrefix(pystr.Strip(line), "[") {
			section, inSection = sectionName(line), true
			continue
		}
		if !strings.HasPrefix(strings.ToUpper(line), rootUpper+",") || !inSection || !(add[section] || del[section]) {
			continue
		}
		if del[section] {
			parts := append(Fields(line), "", "")
			key := strings.TrimRight(strings.ReplaceAll(expand(parts[1]), `\\`, `\`), `\`)
			lower := pystr.Lower(key)
			if underPrefix(lower, prefixes, true) && !underPrefix(lower, o.Exclude, false) {
				full := hive + `\` + key
				name := expand(parts[2])
				if name != "" {
					deleted = append(deleted, "["+full+"]\r\n"+quote(name)+"=-")
				} else {
					deleted = append(deleted, "[-"+full+"]")
				}
			}
			continue
		}
		parts := Fields(line)
		for len(parts) < 4 {
			parts = append(parts, "")
		}
		key, name, flags, data := parts[1], parts[2], parts[3], parts[4:]
		key = strings.TrimRight(strings.ReplaceAll(expand(key), `\\`, `\`), `\`)
		lower := pystr.Lower(key)
		if !underPrefix(lower, prefixes, true) || underPrefix(lower, o.Exclude, false) {
			continue
		}
		values := addKey(keys, hive+`\`+key)
		var flag int64
		for _, token := range strings.Split(strings.ReplaceAll(expand(flags), " ", ""), "|") {
			if token == "" {
				continue
			}
			if v, ok := named[strings.ToUpper(token)]; ok {
				flag |= v
			} else {
				flag |= mustInt(token, 0).Int64()
			}
		}
		name = expand(name)
		if flag&0x10 != 0 || (name == "" && len(data) == 0 && flags == "") {
			continue // the key alone
		}
		left := "@"
		if name != "" {
			left = quote(name)
		}
		if flag&0x1 != 0 {
			var kept []string
			for _, d := range data {
				if d != "" {
					kept = append(kept, d)
				}
			}
			data = kept
		}
		first := ""
		if len(data) > 0 {
			first = data[0]
		}
		switch {
		case flag&0x00010001 == 0x00010001 && (flag>>16)&^1 == 0:
			number := "0"
			if len(data) > 0 {
				number = data[0]
			}
			*values = append(*values, fmt.Sprintf("%s=dword:%08x", left, pyint.Mask(mustInt(number, 0), 32)))
		case flag&0x1 != 0:
			kind := flag >> 16
			hexes := make([]string, len(data))
			for i, b := range data {
				hexes[i] = formatInt(mustInt(b, 16), 2)
			}
			kindText := ""
			if kind != 0 && kind != 3 {
				kindText = fmt.Sprintf("(%x)", kind)
				if kind < 0 {
					kindText = fmt.Sprintf("(-%x)", -kind)
				}
			}
			*values = append(*values, left+"=hex"+kindText+":"+strings.Join(hexes, ","))
		case flag&0x00010000 != 0:
			var raw strings.Builder
			for _, d := range data {
				raw.WriteString(expand(d) + "\x00")
			}
			raw.WriteString("\x00")
			*values = append(*values, left+"=hex(7):"+hexUTF16(raw.String()))
		case flag&0x00020000 != 0:
			*values = append(*values, left+"=hex(2):"+hexUTF16(expand(first)+"\x00"))
		default:
			*values = append(*values, left+"="+quote(expand(first)))
		}
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for _, entry := range deleted {
		lines = append(lines, entry, "")
	}
	for k, v := range keys.All() {
		lines = append(lines, "["+k+"]")
		lines = append(lines, *v...)
		lines = append(lines, "")
	}
	return strings.Join(lines, "\r\n") + "\r\n"
}

// Main runs `w4w xpreg OUTPUT.reg DLL:{CLSID}[,{CLSID}...] ...`.
func Main(args []string) int {
	if len(args) < 2 {
		fmt.Fprint(os.Stderr, usage)
		return 1
	}
	keys := omap.New[string, *[]string]()
	for _, argument := range args[1:] {
		i := strings.LastIndex(argument, ":")
		if i < 0 {
			panic(fmt.Errorf("not enough values to unpack (expected 2, got 1)"))
		}
		path, classes := argument[:i], argument[i+1:]
		text, err := Reginst(path, "")
		if err != nil {
			return exit.Report("w4w xpreg", err)
		}
		converted := Convert(text, pypath.Name(path), strings.Split(classes, ","), nil)
		for k, v := range converted.All() {
			values := addKey(keys, k)
			*values = append(*values, *v...)
		}
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for k, v := range keys.All() {
		lines = append(lines, "["+k+"]")
		lines = append(lines, *v...)
		lines = append(lines, "")
	}
	if err := textenc.WriteUTF16(args[0], strings.Join(lines, "\r\n")+"\r\n"); err != nil {
		return exit.Report("w4w xpreg", err)
	}
	fmt.Printf("%d keys\n", keys.Len())
	return 0
}
