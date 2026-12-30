package extract9x

import (
	"regexp"
	"strings"

	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// Windows 9x's setup files, read as its Setup reads them: the sections of
// [BaseWinOptions] are installed always, the optional components' when the
// user picks them.

type inf struct {
	name     string
	sections map[string][]string // by the lower case name; without comments
	strings  map[string]string
	dirs     map[string]string // [DestinationDirs]
}

// uncommented is LINE without its comment: ";" outside of quotes.
func uncommented(line string) string {
	quoted := false
	for i := 0; i < len(line); i++ {
		switch line[i] {
		case '"':
			quoted = !quoted
		case ';':
			if !quoted {
				return strings.TrimSpace(line[:i])
			}
		}
	}
	return strings.TrimSpace(line)
}

func parseINF(name string, data []byte) *inf {
	f := &inf{name: name, sections: map[string][]string{}, strings: map[string]string{}, dirs: map[string]string{}}
	section, begun := "", ""
	for _, line := range strings.Split(strings.ReplaceAll(textenc.CP1252(data), "\r", ""), "\n") {
		line = strings.TrimSpace(line)
		// (a list's line goes on after a backslash; a folder's name may end in one)
		if part, ok := strings.CutSuffix(line, `,\`); ok && !strings.HasPrefix(line, ";") {
			begun += part + ","
			continue
		}
		line, begun = begun+line, ""
		if strings.HasPrefix(line, "[") {
			if end := strings.IndexByte(line, ']'); end > 0 {
				section = pystr.Lower(strings.TrimSpace(line[1:end]))
				if _, ok := f.sections[section]; !ok {
					f.sections[section] = nil
				}
				continue
			}
		}
		if line = uncommented(line); line != "" && section != "" {
			f.sections[section] = append(f.sections[section], line)
		}
	}
	for _, line := range f.sections["strings"] {
		if key, value, ok := strings.Cut(line, "="); ok {
			value = strings.TrimSpace(value)
			if len(value) > 1 && value[0] == '"' && value[len(value)-1] == '"' {
				value = strings.ReplaceAll(value[1:len(value)-1], `""`, `"`)
			}
			f.strings[pystr.Lower(strings.Trim(strings.TrimSpace(key), "%"))] = value
		}
	}
	for _, line := range f.sections["destinationdirs"] {
		if key, value, ok := strings.Cut(line, "="); ok {
			f.dirs[pystr.Lower(strings.TrimSpace(key))] = strings.TrimSpace(value)
		}
	}
	return f
}

// folders are the numbered folders of Windows Me's setup files, with the
// places that they have in the prefix.
var folders = map[string]string{
	"10": `C:\windows`, "25": `C:\windows`, "26": `C:\windows`, "11": `C:\windows\system32`, "12": `C:\windows\system32\iosubsys`,
	"13": `C:\windows\command`, "17": `C:\windows\inf`, "18": `C:\windows\help`, "20": `C:\windows\fonts`, "22": `C:\windows\system32\vmm32`,
	"23": `C:\windows\system32\color`, "24": `C:`, "30": `C:`, "31": `C:`,
	"28700": `C:\Program Files`, "28710": `C:\Program Files\Accessories`, "28720": `C:\Program Files\Accessories\HyperTerminal`,
	"28730": `C:\Program Files\Common Files`, "28740": `C:\Program Files\Common Files\Microsoft Shared`,
	"28742": `C:\Program Files\Common Files\Microsoft Shared`, "29000": `C:\Program Files\Internet Explorer`,
	"30000": `C:\Program Files\Outlook Express`, "30001": `C:\Program Files\Outlook Express`,
	"30800": `C:\Program Files\Windows Media Player`, "30801": `C:\Program Files\Windows Media Player`,
	"30810": `C:\Program Files\Movie Maker`, "30811": `C:\Program Files\Movie Maker`,
	"30910": `C:\windows\Application Data\Microsoft`,
}

var variable = regexp.MustCompile(`%([^%\s\\]*)%`)

// expand replaces the variables of TEXT; "%%" is a percent sign. A name
// that nothing defines stays.
func (f *inf) expand(text string) string {
	for range 4 {
		next := variable.ReplaceAllStringFunc(text, func(v string) string {
			name := pystr.Lower(v[1 : len(v)-1])
			if name == "" {
				return "\x01"
			}
			if s, ok := f.strings[name]; ok {
				return s
			}
			if s, ok := folders[name]; ok {
				return s
			}
			return v
		})
		if next == text {
			break
		}
		text = next
	}
	return strings.ReplaceAll(text, "\x01", "%")
}

// fields splits a line at its commas outside of quotes, and expands them.
func (f *inf) fields(line string) []string {
	var out []string
	var b strings.Builder
	quoted := false
	flush := func() {
		text := strings.TrimSpace(b.String())
		b.Reset()
		if len(text) > 1 && text[0] == '"' && text[len(text)-1] == '"' {
			text = strings.ReplaceAll(text[1:len(text)-1], `""`, `"`)
		}
		out = append(out, f.expand(text))
	}
	for i := 0; i < len(line); i++ {
		c := line[i]
		if c == '"' {
			quoted = !quoted
		}
		if c == ',' && !quoted {
			flush()
			continue
		}
		b.WriteByte(c)
	}
	flush()
	return out
}

// longPath has the long names of the folders that the setup files name as
// DOS does.
func longPath(path string) string {
	parts := strings.Split(path, `\`)
	for i, part := range parts {
		switch pystr.Lower(part) {
		case "progra~1":
			parts[i] = "Program Files"
		case "wallpa~1":
			parts[i] = "Wallpaper"
		case "access~1":
			parts[i] = "Accessories"
		}
	}
	return strings.Join(parts, `\`)
}

// lists are the section names of the KEY= lines of an install section.
func (f *inf) lists(section, key string) []string {
	var out []string
	for _, line := range f.sections[pystr.Lower(section)] {
		name, value, ok := strings.Cut(line, "=")
		if ok && pystr.Lower(strings.TrimSpace(name)) == key {
			for _, s := range strings.Split(value, ",") {
				if s = strings.TrimSpace(s); s != "" {
					out = append(out, s)
				}
			}
		}
	}
	return out
}

// settings are the lines that a section's UpdateInis add to FILE, a private
// settings file, by their section there.
func (f *inf) settings(section, file string) (order []string, lines map[string][]string) {
	lines = map[string][]string{}
	for _, name := range f.lists(section, "updateinis") {
		for _, line := range f.sections[pystr.Lower(name)] {
			v := f.fields(line)
			if len(v) < 4 || pystr.Lower(v[0]) != file || !strings.Contains(v[3], "=") {
				continue
			}
			if _, ok := lines[v[1]]; !ok {
				order = append(order, v[1])
			}
			lines[v[1]] = append(lines[v[1]], v[3])
		}
	}
	return order, lines
}

// base are the sections that Setup installs without asking.
func (f *inf) base() []string {
	var out []string
	for _, line := range f.sections["basewinoptions"] {
		out = append(out, strings.Fields(line)[0])
	}
	return out
}

// copied is a file that an install section copies: the disc's name, and its
// place in the prefix.
type copied struct{ source, target string }

func (f *inf) copies(section string) []copied {
	var out []copied
	for _, list := range f.lists(section, "copyfiles") {
		lines := f.sections[pystr.Lower(list)]
		dir, ok := f.dirs[pystr.Lower(list)]
		if strings.HasPrefix(list, "@") {
			lines, ok = []string{list[1:]}, false
		}
		if !ok {
			if dir, ok = f.dirs["defaultdestdir"]; !ok {
				continue
			}
		}
		parts := f.fields(dir)
		base, ok := folders[parts[0]]
		if !ok {
			continue
		}
		if len(parts) > 1 && parts[1] != "" {
			base = longPath(base + `\` + strings.Trim(parts[1], `\`))
		}
		for _, line := range lines {
			n := f.fields(line)
			if len(n) > 1 && n[1] != "" {
				out = append(out, copied{pystr.Lower(n[1]), base + `\` + n[0]})
			} else {
				out = append(out, copied{pystr.Lower(n[0]), base + `\` + pystr.Lower(n[0])})
			}
		}
	}
	return out
}

// value is one that an AddReg section writes.
type value struct {
	key, name string
	bare      bool // the key alone
	binary    bool
	keep      bool // unless it is there
	text      string
	data      []byte
}

var roots = map[string]string{"hkcr": "HKEY_CLASSES_ROOT", "hkcu": "HKEY_CURRENT_USER", "hklm": "HKEY_LOCAL_MACHINE", "hku": "HKEY_USERS"}

func (f *inf) values(section string) []value {
	var out []value
	for _, list := range f.lists(section, "addreg") {
		for _, line := range f.sections[pystr.Lower(list)] {
			p := f.fields(line)
			root, ok := roots[pystr.Lower(p[0])]
			if !ok || len(p) < 2 {
				continue
			}
			// (some quote a part of the key alone)
			p[1] = strings.ReplaceAll(p[1], `"`, "")
			v := value{key: root + `\` + strings.Trim(p[1], `\`)}
			if rest, ok := strings.CutPrefix(pystr.Lower(v.key), `hkey_local_machine\software\classes\`); ok {
				v.key = `HKEY_CLASSES_ROOT\` + v.key[len(v.key)-len(rest):]
			}
			if root == "HKEY_USERS" {
				rest, isDefault := strings.CutPrefix(pystr.Lower(p[1]), `.default\`)
				if !isDefault {
					continue
				}
				v.key = `HKEY_CURRENT_USER\` + p[1][len(p[1])-len(rest):]
			}
			if len(p) > 2 {
				v.name = p[2]
			}
			flags := ""
			if len(p) > 3 {
				flags = p[3]
			}
			switch flags {
			case "", "0":
			case "1", "3":
				v.binary, v.keep = true, flags == "3"
			case "2":
				v.keep = true
			default:
				continue
			}
			switch {
			case v.binary:
				for _, s := range p[4:] {
					if c, ok := hexByte(s); ok {
						v.data = append(v.data, c)
					}
				}
			case len(p) > 4:
				v.text = p[4]
			default:
				v.bare = len(p) < 5 && v.name == "" && flags == ""
			}
			out = append(out, v)
		}
	}
	return out
}

func hexByte(s string) (byte, bool) {
	n, digits := 0, 0
	for _, c := range strings.TrimPrefix(pystr.Lower(strings.TrimSpace(s)), "0x") {
		i := strings.IndexRune("0123456789abcdef", c)
		if i < 0 {
			return 0, false
		}
		n, digits = n*16+i, digits+1
	}
	return byte(n), digits > 0 && n < 256
}
