package win7

import (
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
)

// Windows 7's desktop gadgets, which the user turns on in win4wine's
// settings: sidebar.exe and the parts of Internet Explorer 8 that show a
// gadget, which is a page with scripts. Those DLLs go to system32, where the
// classes that Wine registers name them, and only sidebar.exe gets them
// (AppDefaults): every other program keeps Wine's (DllOverrides). Nothing
// that is in the prefix's registry already is changed, so that the same is
// true for classes and file types. gadgetsRecord lists what was added, and
// turning the gadgets off takes it away again. The user's own gadgets,
// their settings (AppData) and the program's entry for the logon (Run, which
// does nothing without the program) stay for the next time.
const (
	gadgetsRecord = ".w7-gadgets"
	gadgetsGroup  = "gadgets"
	engineGroup   = "gadgets-engine"
	sidebarKey    = `HKEY_CURRENT_USER\Software\Wine\AppDefaults\sidebar.exe`
	overridesKey  = `HKEY_CURRENT_USER\Software\Wine\DllOverrides`
	regHeader     = "Windows Registry Editor Version 5.00\r\n\r\n"
	// gadgetsVersion: bump when what additions takes from the components changes.
	gadgetsVersion = 1
)

// optional: a group of apps that is not installed with the others.
func optional(group string) bool { return group == gadgetsGroup || group == engineGroup }

// regSection is a key of a .reg file with its lines.
type regSection struct {
	key    string
	values []string // in one piece each, as written (a long hex value has several lines)
}

func regSections(text string) []regSection {
	var out []regSection
	continued := false
	for _, line := range strings.Split(strings.ReplaceAll(text, "\r\n", "\n"), "\n") {
		switch {
		case continued:
			values := out[len(out)-1].values
			values[len(values)-1] += "\r\n" + line
		case strings.HasPrefix(line, "[") && strings.HasSuffix(line, "]"):
			out = append(out, regSection{key: strings.TrimRight(line[1:len(line)-1], `\`)})
			continue
		case len(out) == 0 || !strings.HasPrefix(line, `"`) && !strings.HasPrefix(line, "@"):
			continue
		default:
			out[len(out)-1].values = append(out[len(out)-1].values, line)
		}
		continued = strings.HasSuffix(line, `\`)
	}
	return out
}

// valueName is the name of a value as its line writes it: "NAME" or @.
func valueName(line string) string {
	if !strings.HasPrefix(line, `"`) {
		return "@"
	}
	for i := 1; i < len(line); i++ {
		if line[i] == '\\' {
			i++
		} else if line[i] == '"' {
			return line[:i+1]
		}
	}
	return line
}

// knownKeys are the keys of a prefix (in lower case, as a .reg file names
// them) with the names of their values, and the keys above them.
type knownKeys map[string]map[string]bool

func (k knownKeys) add(key string) map[string]bool {
	key = strings.ToLower(key)
	if k[key] == nil {
		k[key] = map[string]bool{}
		if i := strings.LastIndex(key, `\`); i > 0 {
			k.add(key[:i])
		}
	}
	return k[key]
}

// read adds the keys of TEXT, a registry file of Wine, whose root is ROOT.
func (k knownKeys) read(text, root string) {
	var values map[string]bool
	for _, line := range strings.Split(text, "\n") {
		if strings.HasPrefix(line, "[") {
			end := strings.LastIndex(line, "]")
			if end < 0 {
				continue
			}
			key := strings.ToLower(root + `\` + strings.ReplaceAll(line[1:end], `\\`, `\`))
			if classes, ok := strings.CutPrefix(key, `hkey_local_machine\software\classes\`); ok {
				key = `hkey_classes_root\` + classes
			}
			values = k.add(key)
		} else if values != nil && (strings.HasPrefix(line, `"`) || strings.HasPrefix(line, "@")) {
			values[strings.ToLower(valueName(line))] = true
		}
	}
}

// engineClass is the class, or what else of HKEY_CLASSES_ROOT, that KEY of
// Internet Explorer's components belongs to; "" for what stays out: file
// types, and its settings outside HKEY_CLASSES_ROOT (but lockdownZone).
func engineClass(key string) string {
	parts := strings.Split(key, `\`)
	if len(parts) < 2 || !strings.EqualFold(parts[0], "HKEY_CLASSES_ROOT") {
		return ""
	}
	length := 2
	switch name := strings.ToLower(parts[1]); {
	case name == "clsid" || name == "interface" || name == "appid" || name == "component categories":
		length = 3
	case name == "typelib" || name == "protocols":
		length = 4
	case name == "mime" || name == "explorerclsidflags" || name == "internetshortcut" || name == "x-internet-signup" ||
		strings.HasPrefix(name, ".") || strings.HasSuffix(name, "file") || strings.HasPrefix(name, "htmlfile"):
		return ""
	}
	if len(parts) < length {
		return ""
	}
	return strings.Join(parts[:length], `\`)
}

// pictureType: KEY is the type of a picture, where the engine finds its decoder.
func pictureType(key string) bool {
	return strings.HasPrefix(strings.ToLower(key), `hkey_classes_root\mime\database\content type\image/`)
}

// lockdownZone: KEY is of the zones as they are for a page of this computer in
// a program that restricts it, which only Internet Explorer's urlmon reads.
// Without them its HTML engine does not start in sidebar.exe.
func lockdownZone(key string) bool {
	return strings.HasPrefix(strings.ToLower(key),
		`hkey_local_machine\software\microsoft\windows\currentversion\internet settings\lockdown_zones\`)
}

// additions are the .reg text that adds to KNOWN what the gadgets' components
// (SIDEBAR) and the engine's (ENGINE) register and it lacks, and the text
// that takes it away again.
func additions(known knownKeys, sidebar, engine []regSection) (add, remove string) {
	var added, removed strings.Builder
	gone := map[string]bool{}
	put := func(s regSection) {
		values, ok := known[strings.ToLower(s.key)]
		var lines []string
		for _, line := range s.values {
			if !values[strings.ToLower(valueName(line))] {
				lines = append(lines, line)
			}
		}
		if ok && len(lines) == 0 {
			return
		}
		added.WriteString("[" + s.key + "]\r\n" + strings.Join(append(lines, ""), "\r\n") + "\r\n")
		if ok {
			removed.WriteString("[" + s.key + "]\r\n")
			for _, line := range lines {
				removed.WriteString(valueName(line) + "=-\r\n")
			}
			removed.WriteString("\r\n")
			return
		}
		top := s.key
		for i := strings.LastIndex(top, `\`); i > 0; i = strings.LastIndex(top, `\`) {
			if _, ok := known[strings.ToLower(top[:i])]; ok {
				break
			}
			top = top[:i]
		}
		if strings.Contains(top, `\`) && !gone[strings.ToLower(top)] {
			gone[strings.ToLower(top)] = true
			removed.WriteString("[-" + top + "]\r\n\r\n")
		}
	}
	for _, s := range sidebar {
		if !strings.HasPrefix(strings.ToUpper(s.key), `HKEY_LOCAL_MACHINE\SYSTEM\`) {
			put(s)
		}
	}
	for _, s := range engine {
		class := engineClass(s.key)
		if _, ok := known[strings.ToLower(class)]; class != "" && !ok || pictureType(s.key) || lockdownZone(s.key) {
			put(s)
		}
	}
	return added.String(), removed.String()
}

// placed is a file of the gadgets: where it is in the assets and in the prefix.
type placed struct{ source, target string }

func gadgetFiles(p *prefix, assets, group string) []placed {
	var out []placed
	for _, f := range jsonfile.Read(filepath.Join(assets, "apps", group+".json"))["files"].([]any) {
		it := f.(jsonfile.Object)
		out = append(out, placed{filepath.Join(assets, jsonfile.String(it, "source")), cPath(p, jsonfile.String(it, "target"))})
	}
	return out
}

// importText runs regedit with TEXT, the sections of a .reg file.
func (p *prefix) importText(text string) {
	if text == "" {
		return
	}
	file, err := os.CreateTemp("", "tmp*.reg")
	shellprefix.Must(err)
	defer os.Remove(file.Name())
	_, err = file.Write(textenc.UTF16Bytes(regHeader + text))
	shellprefix.Must(err)
	shellprefix.Must(file.Close())
	p.timed(600, "regedit", "/s", windowsPath(file.Name()))
	p.wait()
}

// gadgets installs the desktop gadgets (WANTED) or takes them away.
func gadgets(p *prefix, assets string, wanted bool) {
	record := filepath.Join(p.Path, gadgetsRecord)
	wanted = wanted && files.IsFile(filepath.Join(assets, "apps", gadgetsGroup+".json")) &&
		files.IsFile(filepath.Join(assets, "apps", engineGroup+".json"))
	if !wanted {
		if files.IsFile(record) {
			fmt.Println("Removing Windows 7's desktop gadgets")
			removeGadgets(p, record)
		}
		return
	}
	var sections [2][]regSection
	all := []byte(fmt.Sprintf("%d\n", gadgetsVersion))
	for i, group := range []string{gadgetsGroup, engineGroup} {
		data := readFile(filepath.Join(assets, "registry-apps-"+group+".reg"))
		all = append(all, data...)
		sections[i] = regSections(decodeReg(data))
	}
	engine := gadgetFiles(p, assets, engineGroup)
	settings := gadgetSettings(engineModules(engine))
	all = fmt.Append(all, settings)
	digest := sha256Hex(all)
	current := files.IsFile(record) && jsonfile.String(jsonfile.Read(record), "digest") == digest
	if !current && files.IsFile(record) {
		removeGadgets(p, record)
	}
	everything := append(gadgetFiles(p, assets, gadgetsGroup), engine...)
	if !current {
		fmt.Println("Installing Windows 7's desktop gadgets")
		// First, so that a run that is cut off is taken away as a whole.
		var targets []any
		for _, f := range everything {
			targets = append(targets, shellprefix.Relative(f.target, p.Path))
		}
		known := knownKeys{}
		known.read(shellprefix.ReadTextReplace(filepath.Join(p.Path, "system.reg")), "HKEY_LOCAL_MACHINE")
		known.read(shellprefix.ReadTextReplace(filepath.Join(p.Path, "user.reg")), "HKEY_CURRENT_USER")
		add, remove := additions(known, append(sections[0], settings...), sections[1])
		shortcuts := shortcutsOf(filepath.Join(assets, "apps", gadgetsGroup+".json"))
		for _, it := range shortcuts {
			if link, ok := linkPath(p, it.(jsonfile.Object)); ok {
				targets = append(targets, shellprefix.Relative(cPath(p, link), p.Path))
			}
		}
		shellprefix.WriteText(record, jsonfile.Text(jsonfile.Object{"digest": "", "files": targets, "remove": remove}))
		func() {
			defer p.stop()
			p.importText(add)
			links(p, shortcuts)
			p.wait()
		}()
		shellprefix.WriteText(record, jsonfile.Text(jsonfile.Object{"digest": digest, "files": targets, "remove": remove}))
	}
	// At each start: a Wine update puts Wine's in system32.
	for _, f := range everything {
		p.place(f.source, f.target)
	}
}

// engineModules are the names of the engine's DLLs as DllOverrides has them.
func engineModules(engine []placed) []string {
	var out []string
	for _, f := range engine {
		if name, ok := strings.CutSuffix(strings.ToLower(filepath.Base(f.target)), ".dll"); ok {
			out = append(out, name)
		}
	}
	slices.Sort(out)
	return out
}

// gadgetSettings: who gets the DLLs (mshtml is disabled for the others,
// overrides), and what the engine needs to draw the gadgets' pictures and
// texts with its filters: in the security zone of gadgets (this computer)
// pages may use its own behaviors (2000, URLACTION_BEHAVIOR_RUN), which Wine's
// zones do not say; and the list of the controls that it must not create,
// without which it creates none.
func gadgetSettings(modules []string) []regSection {
	others, sidebar := regSection{key: overridesKey}, regSection{key: sidebarKey + `\DllOverrides`}
	for _, name := range modules {
		if name != "mshtml" {
			others.values = append(others.values, `"`+name+`"="builtin"`)
		}
		sidebar.values = append(sidebar.values, `"`+name+`"="native"`)
	}
	return []regSection{others, sidebar, {key: `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones\0`,
		values: []string{`"2000"=dword:00000000`}},
		{key: `HKEY_LOCAL_MACHINE\Software\Microsoft\Internet Explorer\ActiveX Compatibility`}}
}

// removeGadgets takes away what RECORD lists; Wine's DLLs are put back.
func removeGadgets(p *prefix, record string) {
	data := jsonfile.Read(record)
	func() {
		defer p.stop()
		p.importText(jsonfile.String(data, "remove"))
	}()
	list, _ := data["files"].([]any)
	for _, f := range list {
		name, _ := f.(string)
		if !filepath.IsLocal(name) {
			continue
		}
		target := filepath.Join(p.Path, name)
		wine := filepath.Join(p.WineRoot(), "lib/wine/x86_64-windows", strings.ToLower(filepath.Base(target)))
		if files.IsFile(wine) {
			p.place(wine, target)
			continue
		}
		if err := os.Remove(target); err != nil && !os.IsNotExist(err) {
			panic(err)
		}
		if strings.Contains(name, "/Windows Sidebar/") {
			// Only empty ones go.
			for dir := filepath.Dir(target); strings.Contains(dir, "/Windows Sidebar") && os.Remove(dir) == nil; dir = filepath.Dir(dir) {
			}
		}
	}
	shellprefix.Must(os.Remove(record))
}
