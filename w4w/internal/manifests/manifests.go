// Package manifests is `w4w manifests`:
// registry entries of Windows 7 component manifests, as a .reg file.
//
// Windows 7 installs each component from a manifest in WinSxS\Manifests
// that lists its files and its registry keys and values: COM classes, shell
// folders, file types, and the default values of its settings (the
// configuration schema). `w4w extract-win7` writes the entries of the
// components whose files the Windows 7 shell prefix uses, so the prefix gets
// what those components register, not the whole registry of an installed
// Windows.
package manifests

import (
	"encoding/binary"
	"encoding/hex"
	"fmt"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/number"
	"win4wine/w4w/internal/omap"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/xmltree"
)

const usage = `Registry entries of Windows 7 component manifests, as a .reg file.

Windows 7 installs each component from a manifest in WinSxS\Manifests that
lists its files and its registry keys and values: COM classes, shell folders,
file types, and the default values of its settings (the configuration
schema). w4w extract-win7 writes the entries of the components whose files the
Windows 7 shell prefix uses, so the prefix gets what those components
register, not the whole registry of an installed Windows.

  w4w manifests OUT.reg MANIFEST...`

// Namespaces of the manifests' elements and attributes.
const (
	NS  = "{urn:schemas-microsoft-com:asm.v3}"
	XSD = "{http://www.w3.org/2001/XMLSchema}"
	WCM = "{http://schemas.microsoft.com/WMIConfig/2002/State}"
)

// Runtime are the folders of a new Windows 7 installation, as the prefix
// lays them out.
var Runtime = map[string]string{
	"runtime.windows":           `C:\windows`,
	"runtime.system32":          `C:\windows\system32`,
	"runtime.system":            `C:\windows\system`,
	"runtime.inf":               `C:\windows\inf`,
	"runtime.fonts":             `C:\windows\Fonts`,
	"runtime.help":              `C:\windows\Help`,
	"runtime.programFiles":      `C:\Program Files`,
	"runtime.programFilesX86":   `C:\Program Files (x86)`,
	"runtime.commonFiles":       `C:\Program Files\Common Files`,
	"runtime.programData":       `C:\ProgramData`,
	"runtime.public":            `C:\users\Public`,
	"runtime.startMenu":         `C:\ProgramData\Microsoft\Windows\Start Menu`,
	"runtime.documentsSettings": `C:\users`,
	"runtime.userProfile":       "%USERPROFILE%",
	"runtime.bootDrive":         "C:",
	"runtime.systemDrive":       "C:",
}

// Hives are the hives written; HKEY_USERS\.DEFAULT is the profile a new
// user starts from (HKEY_CURRENT_USER).
var Hives = []string{"HKEY_CLASSES_ROOT", "HKEY_LOCAL_MACHINE", "HKEY_CURRENT_USER"}

// Number reads numbers as manifests write them: 0x..., decimal, true/false,
// or plain hex digits of the value's width.
func Number(raw string) (int64, error) {
	raw = strings.TrimSpace(raw)
	lower := strings.ToLower(raw)
	switch {
	case raw == "" || lower == "false":
		return 0, nil
	case lower == "true":
		return 1, nil
	case strings.HasPrefix(lower, "0x"):
		return number.Parse(raw, 16)
	case strings.HasPrefix(raw, "-"):
		return number.Parse(raw, 10)
	case len([]rune(raw)) >= 8:
		return number.Parse(raw, 16)
	}
	return number.Parse(raw, 10)
}

func quote(text string) string {
	return strings.ReplaceAll(strings.ReplaceAll(text, `\`, `\\`), `"`, `\"`)
}

func hexdata(kind int, raw string) string {
	var parts []string
	r := []rune(raw)
	for i := 0; i < len(r); i += 2 {
		end := i + 2
		if end > len(r) {
			end = len(r)
		}
		parts = append(parts, string(r[i:end]))
	}
	data := strings.Join(parts, ",")
	if kind >= 0 {
		return fmt.Sprintf("hex(%x):%s", kind, data)
	}
	return "hex:" + data
}

func utf16hex(text string) string { return hex.EncodeToString(textenc.UTF16LEBytes(text)) }

var (
	nonHex = regexp.MustCompile(`[^0-9a-fA-F]`)
	multi  = regexp.MustCompile(`"((?:[^"\\]|\\.)*)"`)
)

// ValueLine is the .reg line of a manifest value; an error for an unknown type or a number that does not parse.
func ValueLine(name, kind, raw string) (string, error) {
	label := "@"
	if name != "" {
		label = `"` + quote(name) + `"`
	}
	switch kind {
	case "REG_SZ":
		return label + `="` + quote(raw) + `"`, nil
	case "REG_EXPAND_SZ":
		return label + "=" + hexdata(2, utf16hex(raw)+"0000"), nil
	case "REG_DWORD":
		n, err := Number(raw)
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("%s=dword:%08x", label, uint32(n)), nil
	case "REG_QWORD":
		n, err := Number(raw)
		if err != nil {
			return "", err
		}
		b := binary.LittleEndian.AppendUint64(nil, uint64(n))
		return label + "=" + hexdata(11, hex.EncodeToString(b)), nil
	case "REG_BINARY":
		return label + "=" + hexdata(-1, strings.ToLower(nonHex.ReplaceAllString(raw, ""))), nil
	case "REG_MULTI_SZ":
		var items []string
		for _, m := range multi.FindAllStringSubmatch(raw, -1) {
			items = append(items, m[1])
		}
		if len(items) == 0 && raw != "" {
			items = []string{raw}
		}
		var b strings.Builder
		for _, i := range items {
			b.WriteString(utf16hex(i) + "0000")
		}
		return label + "=" + hexdata(7, b.String()+"0000"), nil
	case "REG_NONE":
		return label + "=hex(0):", nil
	}
	return "", fmt.Errorf("unknown type %q", kind)
}

var iconRef = regexp.MustCompile(`(?i)^(.*?)([^\\]+\.dll),(\d+)\n?$`)

// IconReference is RAW with an icon given by index ("shell32.dll,3") given
// by resource ID instead ("shell32.dll,-4").
//
// ICONS maps a DLL's name to its icon groups' IDs in order (media.Named
// for a named group). Windows and Wine read an index as the position among
// the DLL's icon groups; Wine's own shell32, which 32-bit programs load, has
// named icon groups before its numbered ones, so Windows 7's indexes would
// pick other icons there. The IDs are the same in both.
func IconReference(raw string, icons map[string][]int) string {
	m := iconRef.FindStringSubmatch(raw)
	if m == nil {
		return raw
	}
	ids := icons[strings.ToLower(m[2])]
	index, err := strconv.Atoi(m[3])
	if len(ids) == 0 || err != nil || index >= len(ids) || ids[index] == media.Named {
		return raw
	}
	return fmt.Sprintf("%s%s,-%d", m[1], m[2], ids[index])
}

// RegValue is a manifest value: its name, type and data.
type RegValue struct {
	Name, Kind, Value string
}

// KeyValues is a key and its values.
type KeyValues struct {
	Key    string
	Values []RegValue
}

var handler = regexp.MustCompile(`^regkey\('(.+)'\)\n?$`)

// Entries are the (key, values) of a manifest: its registry keys, then its
// settings' defaults; and its strings ("string.ID": value).
func Entries(path string) ([]KeyValues, map[string]string, error) {
	root, err := xmltree.Read(path)
	if err != nil {
		return nil, nil, err
	}
	strs := map[string]string{}
	for _, s := range root.All(NS + "string") {
		strs["string."+s.Get("id")] = s.Get("value")
	}
	var keys []KeyValues
	for _, key := range root.All(NS + "registryKey") {
		kv := KeyValues{Key: key.Get("keyName")}
		for _, v := range key.All(NS + "registryValue") {
			kv.Values = append(kv.Values, RegValue{v.Get("name"), v.Get("valueType"), v.Get("value")})
		}
		keys = append(keys, kv)
	}
	// A setting names its key in wcm:handler="regkey('KEY')", its value in
	// wcm:legacyName and its type in wcm:legacyType, and holds the default: in
	// its default attribute or, as the Start menu's options of the explorer
	// component (StartPanel\...\DefaultValue), in wcm:default.
	settings := omap.New[string, *[]RegValue]()
	for _, element := range root.All(XSD + "element") {
		m := handler.FindStringSubmatch(element.Get(WCM + "handler"))
		def, ok := element.Lookup("default")
		if !ok {
			def, ok = element.Lookup(WCM + "default")
		}
		legacyType := element.Get(WCM + "legacyType")
		if m != nil && ok && legacyType != "" {
			list, found := settings.Get(m[1])
			if !found {
				list = &[]RegValue{}
				settings.Set(m[1], list)
			}
			*list = append(*list, RegValue{element.Get(WCM + "legacyName"), legacyType, def})
		}
	}
	for k, v := range settings.All() {
		keys = append(keys, KeyValues{k, *v})
	}
	return keys, strs, nil
}

var variable = regexp.MustCompile(`\$\(([^)]+)\)`)

type missingVariable struct{ name string }

// Convert is the .reg text of the manifests PATHS, and what was left out.
//
// ICONS (a DLL's name -> its icon groups' IDs) turns icon indexes into IDs.
// RUNTIME, where given (not empty), are the folders of the components'
// architecture (a 32-bit component's system32 is syswow64), whose names are
// matched without regard to case.
func Convert(paths []string, icons map[string][]int, runtime map[string]string) (string, []string, error) {
	var folders map[string]string
	if len(runtime) > 0 {
		folders = map[string]string{}
		for k, v := range runtime {
			folders[strings.ToLower(k)] = v
		}
	}
	out := []string{"Windows Registry Editor Version 5.00", ""}
	missing := map[string]bool{}
	for _, path := range paths {
		keys, strs, err := Entries(path)
		if err != nil {
			return "", nil, err
		}
		resolve := func(text string) (string, *missingVariable) {
			var miss *missingVariable
			result := variable.ReplaceAllStringFunc(text, func(m string) string {
				name := m[2 : len(m)-1]
				if folders != nil {
					if v, ok := folders[strings.ToLower(name)]; ok {
						return v
					}
				} else if v, ok := Runtime[name]; ok {
					return v
				}
				if v, ok := strs[name]; ok {
					return v
				}
				if miss == nil {
					miss = &missingVariable{name}
				}
				return m
			})
			return result, miss
		}
		for _, kv := range keys {
			hive, rest, _ := strings.Cut(kv.Key, `\`)
			if hive == "HKEY_USERS" && strings.HasPrefix(strings.ToUpper(rest), ".DEFAULT") {
				hive, rest = "HKEY_CURRENT_USER", strings.TrimLeft(rest[len(".DEFAULT"):], `\`)
			}
			known := false
			for _, h := range Hives {
				if h == hive {
					known = true
				}
			}
			if !known {
				missing["key in "+hive] = true
				continue
			}
			key := hive
			if rest != "" {
				resolved, miss := resolve(rest)
				if miss != nil {
					missing["variable "+strconv.Quote(miss.name)] = true
					continue
				}
				key += `\` + resolved
			}
			var lines []string
			for _, v := range kv.Values {
				value, miss := resolve(v.Value)
				if miss != nil {
					missing["variable "+strconv.Quote(miss.name)] = true
					continue
				}
				if icons != nil && len(icons) > 0 && (v.Kind == "REG_SZ" || v.Kind == "REG_EXPAND_SZ") {
					value = IconReference(value, icons)
				}
				line, err := ValueLine(v.Name, v.Kind, value)
				if err != nil {
					missing["type "+v.Kind] = true
					continue
				}
				lines = append(lines, line)
			}
			out = append(out, "["+key+"]")
			out = append(out, lines...)
			out = append(out, "")
		}
	}
	var left []string
	for m := range missing {
		left = append(left, m)
	}
	sort.Strings(left)
	return strings.Join(out, "\r\n") + "\r\n", left, nil
}

// Main runs `w4w manifests OUT.reg MANIFEST...`.
func Main(args []string) int {
	if len(args) < 2 {
		fmt.Fprintln(os.Stderr, usage)
		return 1
	}
	text, missing, err := Convert(args[1:], nil, nil)
	if err != nil {
		return exit.Report("w4w manifests", err)
	}
	if err := textenc.WriteUTF16(args[0], text); err != nil {
		return exit.Report("w4w manifests", err)
	}
	for _, item := range missing {
		fmt.Fprintln(os.Stderr, "left out:", item)
	}
	return 0
}
