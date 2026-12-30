// Package xpcomponents is `w4w xp-components`: XP's accessories and games,
// installed from XP's own INFs.
//
// XP's setup installs them as optional components: ACCESSOR.INF
// (Calculator, Character Map, Paint, the New menu's templates, wallpapers,
// pointer schemes), GAMES.INF, PINBALL.INF, MULTIMED.INF, WORDPAD.INF and
// COMMUNIC.INF. Each component names the files it copies (CopyFiles, to the
// folders of [DestinationDirs]), its registry (AddReg) and its Start menu
// items (ProfileItems). SYSSETUP.INF lists Notepad, Command Prompt and the
// accessibility programs in a format of its own.
//
// `w4w extract` takes the INFs and the files they name from the user's
// CD into assets/accessories (SourceFiles); `w4w extras` installs them
// (Install). The names of files, folders and items are the INF's
// [Strings], so the media's language gives them.
package xpcomponents

import (
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"

	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/xpreg"
)

const usage = `
  w4w xp-components ASSETS      list what install() would do, without a prefix
`

// Component is an INF and the components installed from it.
type Component struct {
	INF   string
	Names []string
}

// Components are the INFs and the components installed from each, in order.
var Components = []Component{
	// MousePoint: the Mouse dialog's pointer schemes and their cursors (C:\windows\Cursors)
	{"accessor.inf", []string{"Calc", "CharMap", "Paint", "Templates", "Deskpaper", "MousePoint"}},
	{"games.inf", []string{"Games", "Freecell", "Hearts", "Minesweeper", "Solitaire", "Spider"}},
	{"pinball.inf", []string{"Pinball"}},
	{"multimed.inf", []string{"MPlay", "Rec", "Vol"}},
	{"wordpad.inf", []string{"MSWordPad"}},
	{"communic.inf", []string{"Hypertrm"}},
}

// Syssetup is SYSSETUP.INF.
const Syssetup = "syssetup.inf"

// SyssetupSection is one of SYSSETUP.INF's Start menu sections and the
// programs taken from it.
type SyssetupSection struct {
	Section string
	Files   []string
}

// SyssetupItems: eudcedit.exe (Private Character Editor) is in Accessories
// on Japanese XP; English XP's SYSSETUP.INF takes it out of the Start menu
// again.
var SyssetupItems = []SyssetupSection{
	{"Accessories", []string{"cmd.exe", "notepad.exe", "eudcedit.exe"}},
	{"Accessibility", []string{"magnify.exe", "osk.exe"}},
}

// SystemFile is a file that XP's setup copies as part of the system, which
// these programs need, and its directory IDs.
type SystemFile struct {
	Name        string
	Directories []string
}

// SystemFiles: Notepad is in both the Windows folder and system32.
var SystemFiles = []SystemFile{
	{"notepad.exe", []string{"10", "11"}}, {"magnify.exe", []string{"11"}}, {"osk.exe", []string{"11"}},
	// Command Prompt
	{"cmd.exe", []string{"11"}},
	// Task Manager and its help
	{"taskmgr.exe", []string{"11"}}, {"taskmgr.hlp", []string{"18"}}, {"taskmgrw.chm", []string{"18"}},
	// Private Character Editor (every XP has it)
	{"eudcedit.exe", []string{"11"}},
	// On-Screen Keyboard's switch input library and its helper
	{"msswch.dll", []string{"11"}}, {"msswchx.exe", []string{"11"}},
	// Magnifier's hook
	{"mag_hook.dll", []string{"11"}},
	// Paint's MFC; Solitaire's, FreeCell's and Hearts' cards
	{"mfc42u.dll", []string{"11"}}, {"cards.dll", []string{"11"}},
	// New: Compressed (zipped) Folder and Briefcase
	{"zipfldr.dll", []string{"11"}}, {"syncui.dll", []string{"11"}}, {"syncapp.exe", []string{"11"}},
	// New: Shortcut, XP's Create Shortcut wizard (NewLinkHere), which
	// Wine's appwiz.cpl lacks; under its own name, beside Wine's.
	{"appwiz.cpl", []string{"xp"}},
}

// TargetNames are files installed under another name than their own.
var TargetNames = map[string]string{"appwiz.cpl": "xpappwiz.cpl", "taskmgrw.chm": "taskmgr.chm"}

// ShortcutCommand is HIVECLS.INF's command for New, Shortcut, with XP's wizard by its path.
const ShortcutCommand = `RunDLL32 C:\xp\native\xpappwiz.cpl,NewLinkHere %1`

// Native are files of these components that Wine has as well: XP's run in their place.
var Native = []string{"notepad.exe", "cmd.exe", "taskmgr.exe", "wordpad.exe", "write.exe", "cards"}

// Classes are those that HIVECLS.INF registers whole for these: the
// Briefcase (its folder is syncui.dll's), Sound Recorder's Wave Sound and
// Media Player 5.1's media clips. Media Player checks its own (their
// protocol keys) at every start, and without them asks whether to repair
// "settings changed by another program". Unknown is a file of a type without
// a program: opening it asks for one, and Notepad is in the list.
var Classes = []string{"Unknown", `Applications\notepad.exe`, `*\OpenWithList\Notepad.exe`, "Briefcase", `CLSID\{85BBD920-42A0-1069-A2E4-08002B30309D}`, "SoundRec",
	"MPlayer", "AVIFile", "MIDFile", `CLSID\{00022601-0000-0000-C000-000000000046}`,
	`CLSID\{00022602-0000-0000-C000-000000000046}`, `CLSID\{00022603-0000-0000-C000-000000000046}`}

// Register is what XP's setup registers (SYSSETUP.INF's RegisterDlls) for the New menu.
var Register = []string{"zipfldr.dll"}

// MIDI: XP's General MIDI sound set, DirectMusic's default collection, and
// our synth driver on DirectMusic, which winmm loads from Drivers32 (Wine
// patch winmm-drivers32-midi) and the MIDI Mapper uses by its name.
const (
	GM          = "midi/gm.dls"
	GMPath      = `C:\windows\system32\drivers\gm.dls`
	SynthDriver = `C:\xp\bin\swsynth.dll`
	SynthName   = "GS Wavetable SW Synth"
	Programs    = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`
	flagDelete  = 0x2
	flagGroup   = 0x4
)

// Strip is LINE without its comment (a ; outside quotes).
func Strip(line string) string {
	quoted := false
	for i, c := range line {
		if c == '"' {
			quoted = !quoted
		} else if c == ';' && !quoted {
			return line[:i]
		}
	}
	return line
}

// Fields are the comma-separated fields of an INF value, unquoted ("" is a quote).
func Fields(value string) []string {
	var out []string
	var current strings.Builder
	quoted := false
	r := []rune(value)
	for i := 0; i < len(r); i++ {
		c := r[i]
		switch {
		case c == '"':
			if quoted && i+1 < len(r) && r[i+1] == '"' {
				current.WriteRune('"')
				i++
			} else {
				quoted = !quoted
			}
		case c == ',' && !quoted:
			out = append(out, pystr.Strip(current.String()))
			current.Reset()
		default:
			current.WriteRune(c)
		}
	}
	return append(out, pystr.Strip(current.String()))
}

// Inf is an INF's sections ({name in lower case: [lines]}) and [Strings].
type Inf struct {
	Text     string
	Sections map[string][]string
	Strings  map[string]string
}

// NewInf parses an INF's text.
func NewInf(text string) *Inf {
	inf := &Inf{Text: text, Sections: map[string][]string{}, Strings: map[string]string{}}
	section, inSection, pending := "", false, ""
	for _, raw := range pystr.SplitLines(text) {
		line := pystr.Strip(Strip(raw))
		if strings.HasSuffix(line, `\`) {
			pending += line[:len(line)-1]
			continue
		}
		line, pending = pending+line, ""
		if strings.HasPrefix(line, "[") {
			end := strings.Index(line, "]")
			if end < 0 {
				panic(fmt.Errorf("substring not found"))
			}
			section, inSection = pystr.Lower(pystr.Strip(line[1:end])), true
			if _, ok := inf.Sections[section]; !ok {
				inf.Sections[section] = []string{}
			}
		} else if line != "" && inSection {
			inf.Sections[section] = append(inf.Sections[section], line)
		}
	}
	for _, line := range inf.Sections["strings"] {
		if strings.Contains(line, "=") {
			key, value, _ := strings.Cut(line, "=")
			inf.Strings[pystr.Lower(pystr.Strip(key))] = Fields(value)[0]
		}
	}
	return inf
}

var percent = regexp.MustCompile(`%([^%]+)%`)

// Expand replaces %STRING% with the INF's strings.
func (inf *Inf) Expand(value string) string {
	return percent.ReplaceAllStringFunc(value, func(m string) string {
		if v, ok := inf.Strings[pystr.Lower(m[1:len(m)-1])]; ok {
			return v
		}
		return m
	})
}

// Entry is a KEY = VALUE line.
type Entry struct{ Key, Value string }

// Entries are SECTION's KEY = VALUE lines.
func (inf *Inf) Entries(section string) []Entry {
	var out []Entry
	for _, line := range inf.Sections[pystr.Lower(section)] {
		if strings.Contains(line, "=") {
			key, value, _ := strings.Cut(line, "=")
			out = append(out, Entry{pystr.Strip(key), pystr.Strip(value)})
		}
	}
	return out
}

// Directive is the section names that SECTION's NAME = a, b lines list.
func (inf *Inf) Directive(section, name string) []string {
	var out []string
	for _, e := range inf.Entries(section) {
		if pystr.Lower(e.Key) != pystr.Lower(name) {
			continue
		}
		for _, part := range strings.Split(e.Value, ",") {
			if p := pystr.Strip(part); p != "" {
				out = append(out, p)
			}
		}
	}
	return out
}

// Copy is one file of a component's CopyFiles.
type Copy struct {
	Directory, Subfolder, Target, Source string
}

// Copies are COMPONENT's CopyFiles: directory ID, subfolder, target name,
// source name (lower case).
func (inf *Inf) Copies(component string) []Copy {
	dirs := map[string][]string{}
	for _, e := range inf.Entries("DestinationDirs") {
		dirs[pystr.Lower(e.Key)] = Fields(e.Value)
	}
	var out []Copy
	for _, name := range inf.Directive(component, "CopyFiles") {
		destination := dirs[pystr.Lower(name)]
		if len(destination) == 0 {
			destination = dirs["defaultdestdir"]
		}
		if len(destination) == 0 {
			destination = []string{"11"}
		}
		directory, subfolder := destination[0], ""
		if len(destination) > 1 {
			subfolder = inf.Expand(destination[1])
		}
		for _, line := range inf.Sections[pystr.Lower(name)] {
			parts := Fields(line)
			target := inf.Expand(parts[0])
			source := target
			if len(parts) > 1 && parts[1] != "" {
				source = inf.Expand(parts[1])
			}
			out = append(out, Copy{directory, subfolder, target, pystr.Lower(source)})
		}
	}
	return out
}

// Item is a Start menu item.
type Item struct {
	Name, Folder         string
	Directory, Subfolder string
	File                 string // "" for a folder alone
	Working              [2]string
	Tip                  string
	// Set by Plan:
	Link, Target, WorkingPath string
}

// ProfileItems are the Start menu items COMPONENT adds; a folder alone has
// no file. Items that XP's setup deletes are left out.
func (inf *Inf) ProfileItems(component string) []*Item {
	var out []*Item
	for _, section := range inf.Directive(component, "ProfileItems") {
		values := map[string][]string{}
		for _, e := range inf.Entries(section) {
			values[pystr.Lower(e.Key)] = Fields(inf.Expand(e.Value))
		}
		name, ok := values["name"]
		if !ok {
			name = []string{""}
		}
		var flags int64
		if len(name) > 1 && name[1] != "" {
			flags = pyint.Must(name[1], 0)
		}
		if flags&flagDelete != 0 || name[0] == "" {
			continue
		}
		if flags&flagGroup != 0 {
			out = append(out, &Item{Name: name[0], Folder: name[0]})
			continue
		}
		command, ok := values["cmdline"]
		if !ok {
			command = []string{"", "", ""}
		}
		for len(command) < 3 {
			command = append(command, "")
		}
		working, ok := values["workingdir"]
		if !ok {
			working = []string{""}
		}
		w := [2]string{working[0], ""}
		if len(working) > 1 {
			w[1] = working[1]
		}
		folder := ""
		if v, ok := values["subdir"]; ok {
			folder = v[0]
		}
		tip := ""
		if v, ok := values["infotip"]; ok {
			tip = v[0]
		}
		out = append(out, &Item{Name: name[0], Folder: folder, Directory: command[0], Subfolder: command[1],
			File: command[2], Working: w, Tip: tip})
	}
	return out
}

// Read reads an INF: UTF-16 with its byte order mark, or Latin-1.
func Read(path string) (*Inf, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return NewInf(xpreg.DecodeINF(data)), nil
}

// SyssetupItemsOf are SyssetupItems as profile items: its lines are NAME =
// FILE, COMMAND, ICON, INDEX, TIP, ..., and [StartMenuGroups] names the
// folder of each section.
func SyssetupItemsOf(inf *Inf) []*Item {
	groups := map[string]string{}
	for _, e := range inf.Entries("StartMenuGroups") {
		groups[pystr.Lower(e.Key)] = inf.Expand(Fields(e.Value)[0])
	}
	var out []*Item
	for _, s := range SyssetupItems {
		for _, e := range inf.Entries(s.Section) {
			parts := append(Fields(e.Value), "", "", "", "", "")
			found := false
			for _, f := range s.Files {
				if f == pystr.Lower(parts[0]) {
					found = true
				}
			}
			if !found {
				continue
			}
			folder, ok := groups[pystr.Lower(s.Section)]
			if !ok {
				folder = s.Section
			}
			out = append(out, &Item{Name: inf.Expand(e.Key), Folder: folder, Directory: "11", File: parts[1],
				Tip: inf.Expand(parts[4])})
		}
	}
	return out
}

// SourceFiles are the files to take from the CD for INFS ({INF name: Inf}):
// the components' CopyFiles and SystemFiles, by their names on the CD,
// sorted.
func SourceFiles(infs map[string]*Inf) []string {
	names := map[string]bool{}
	for _, f := range SystemFiles {
		names[f.Name] = true
	}
	for _, c := range Components {
		inf, ok := infs[c.INF]
		if !ok {
			continue
		}
		for _, component := range c.Names {
			for _, copy := range inf.Copies(component) {
				names[copy.Source] = true
			}
		}
	}
	out := make([]string, 0, len(names))
	for n := range names {
		out = append(out, n)
	}
	sort.Strings(out)
	return out
}

// Folder is a directory ID's folders in the prefix and its Windows path.
type Folder struct {
	Paths   []string
	Windows string
}

// Folders are {directory ID: folders}; 'xp' is ours. System files go to
// syswow64, where XP's 32-bit programs look for them; programs also to
// system32, so that 64-bit Wine programs start them too. Program Files is
// both of Wine's, as for Windows Media Player.
func Folders(prefix, user string) map[string]Folder {
	c := pypath.Join(prefix, "drive_c")
	return map[string]Folder{
		"xp":    {[]string{pypath.Join(c, "xp/native")}, `C:\xp\native`},
		"10":    {[]string{pypath.Join(c, "windows")}, `C:\windows`},
		"11":    {[]string{pypath.Join(c, "windows/syswow64")}, `C:\windows\system32`},
		"18":    {[]string{pypath.Join(c, "windows/help")}, `C:\windows\help`},
		"53":    {[]string{pypath.Join(c, "users", user)}, `C:\users\` + user},
		"16422": {[]string{pypath.Join(c, "Program Files"), pypath.Join(c, "Program Files (x86)")}, `C:\Program Files`},
	}
}

var templatesValue = regexp.MustCompile(`(?m)^"Templates"="([A-Za-z]):((?:[^"\\]|\\.)*)"$`)

// Templates is the user's Templates folder in the prefix: Wine's profile
// keeps it under AppData, where XP's shell looks for the New menu's
// template files (Shell Folders), not in the profile as XP's ACCESSOR.INF
// has it.
func Templates(prefix, user string) string {
	text, err := textenc.ReadUTF8Replace(pypath.Join(prefix, "user.reg"))
	if err != nil {
		text = ""
	}
	m := templatesValue.FindStringSubmatch(text)
	if m == nil {
		return pypath.Join(prefix, "drive_c/users", user, "Templates")
	}
	return onDisk(pypath.Join(prefix, "dosdevices/"+pystr.Lower(m[1])+":"),
		strings.TrimLeft(strings.ReplaceAll(m[2], `\\`, "/"), "/"))
}

// onDisk is the slash-separated PATH below ROOT with the case that its folders
// have on disk; what is not there yet keeps its own. Windows 7's shell writes
// C:\Users into the registry: taken as it is, that made a second, empty folder
// beside Wine's "users", and Windows 7 then opened its profile there.
func onDisk(root, path string) string {
	for _, part := range strings.Split(path, "/") {
		name := part
		if _, err := os.Lstat(pypath.Join(root, part)); err != nil {
			entries, _ := os.ReadDir(root)
			for _, e := range entries {
				if strings.EqualFold(e.Name(), part) {
					name = e.Name()
					break
				}
			}
		}
		root = pypath.Join(root, name)
	}
	return root
}

// CopyPlan is a source file and its targets.
type CopyPlan struct {
	Source  string
	Targets []string
}

func isFile(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular()
}

// Plan is what Install does: the copies, the INFs read ({INF name: Inf}),
// and the profile items with their Windows paths.
func Plan(assets, prefix, user string) ([]CopyPlan, map[string]*Inf, []*Item, error) {
	source := pypath.Join(assets, "accessories")
	dirs := Folders(prefix, user)
	userTemplates := Templates(prefix, user)
	infs := map[string]*Inf{}
	names := []string{}
	for _, c := range Components {
		names = append(names, c.INF)
	}
	names = append(names, Syssetup)
	for _, name := range names {
		if path := pypath.Join(source, name); isFile(path) {
			inf, err := Read(path)
			if err != nil {
				return nil, nil, nil, err
			}
			infs[name] = inf
		}
	}
	var copies []CopyPlan
	add := func(name, directory, subfolder, target string) {
		path := pypath.Join(source, name)
		folder, ok := dirs[directory]
		if !isFile(path) || !ok {
			return
		}
		var targets []string
		for _, f := range folder.Paths {
			targets = append(targets, pypath.Join(f, strings.ReplaceAll(subfolder, `\`, "/"), target))
		}
		if directory == "53" { // only the templates (ACCESSOR.INF's Templates)
			targets = []string{pypath.Join(userTemplates, target)}
		}
		if directory == "11" && strings.HasSuffix(pystr.Lower(target), ".exe") {
			targets = append(targets, pypath.Join(prefix, "drive_c/windows/system32", target))
		}
		copies = append(copies, CopyPlan{path, targets})
	}
	for _, c := range Components {
		inf, ok := infs[c.INF]
		if !ok {
			continue
		}
		for _, component := range c.Names {
			for _, cp := range inf.Copies(component) {
				add(cp.Source, cp.Directory, cp.Subfolder, cp.Target)
			}
		}
	}
	for _, f := range SystemFiles {
		for _, directory := range f.Directories {
			target := f.Name
			if t, ok := TargetNames[f.Name]; ok {
				target = t
			}
			add(f.Name, directory, "", target)
		}
	}
	if gm := pypath.Join(assets, GM); isFile(gm) {
		var targets []string
		for _, system := range []string{"syswow64", "system32"} {
			targets = append(targets, pypath.Join(prefix, "drive_c/windows", system, "drivers/gm.dls"))
		}
		copies = append(copies, CopyPlan{gm, targets})
	}
	var items []*Item
	for _, c := range Components {
		inf, ok := infs[c.INF]
		if !ok {
			continue
		}
		for _, component := range c.Names {
			items = append(items, inf.ProfileItems(component)...)
		}
	}
	if inf, ok := infs[Syssetup]; ok {
		items = append(items, SyssetupItemsOf(inf)...)
	}
	windows := func(directory, subfolder string) string {
		base := `C:\windows\system32`
		if f, ok := dirs[directory]; ok {
			base = f.Windows
		}
		if s := strings.Trim(subfolder, `\`); s != "" {
			return base + `\` + s
		}
		return base
	}
	for _, item := range items {
		folder := ""
		if item.Folder != "" {
			folder = item.Folder + `\`
		}
		item.Link = Programs + `\` + folder + item.Name + ".lnk"
		if item.File != "" {
			f := windows(item.Directory, item.Subfolder)
			item.Target = f + `\` + item.File
			if item.Working[0] != "" {
				item.WorkingPath = windows(item.Working[0], item.Working[1])
			} else {
				item.WorkingPath = f
			}
		}
	}
	return copies, infs, items, nil
}

// LinksInput is session/linux-links.c's input for the ITEMS with a program.
func LinksInput(items []*Item) string {
	var b strings.Builder
	for _, item := range items {
		if item.File != "" {
			b.WriteString(strings.Join([]string{item.Link, item.Target, "", item.WorkingPath, "", item.Tip}, "\t") + "\n")
		}
	}
	return b.String()
}

// Registry are the .reg texts of the components' AddReg, by INF and root.
func Registry(infs map[string]*Inf, user string) []string {
	extra := map[string]string{"10": `C:\windows`, "11": `C:\windows\system32`, "16422": `C:\Program Files`,
		"53": `C:\users\` + user, "18": `C:\windows\help`}
	var texts []string
	for _, c := range Components {
		inf, ok := infs[c.INF]
		if !ok {
			continue
		}
		for _, root := range []string{"HKCR", "HKLM", "HKCU"} {
			text := xpreg.HiveEntries(inf.Text, root, []string{""}, xpreg.Options{Extra: extra, Install: c.Names})
			if strings.Count(text, "\n") > 2 {
				texts = append(texts, text)
			}
		}
	}
	return texts
}

// Overrides is the .reg text: XP's programs and cards.dll over Wine's of the same name.
func Overrides() string {
	lines := []string{"Windows Registry Editor Version 5.00", "", `[HKEY_CURRENT_USER\Software\Wine\DllOverrides]`}
	for _, name := range Native {
		order := "native"
		if name == "taskmgr.exe" {
			// An extract from before it was a part of these leaves Wine's in place.
			order = "native,builtin"
		}
		lines = append(lines, `"`+name+`"="`+order+`"`)
	}
	command := strings.ReplaceAll(ShortcutCommand, `\`, `\\`)
	lines = append(lines, "", `[HKEY_CLASSES_ROOT\.lnk\ShellNew]`, `"Command"="`+command+`"`)
	return strings.Join(lines, "\r\n") + "\r\n\r\n"
}

// MidiRegistry is the .reg text: DirectMusic's GM collection is XP's gm.dls
// (Wine reads the value unexpanded, so a plain path), the synth driver in
// Drivers32, and the MIDI Mapper plays through it.
func MidiRegistry() string {
	quoted := func(value string) string { return `"` + strings.ReplaceAll(value, `\`, `\\`) + `"` }
	return strings.Join([]string{
		"Windows Registry Editor Version 5.00", "",
		`[HKEY_LOCAL_MACHINE\Software\Microsoft\DirectMusic]`, `"GMFilePath"=` + quoted(GMPath), "",
		`[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Drivers32]`,
		`"midi1"=` + quoted(SynthDriver), "",
		`[HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Multimedia\MIDIMap]`,
		`"CurrentInstrument"=` + quoted(SynthName), `"UseScheme"=dword:00000000`, "", ""}, "\r\n")
}

func copyFile(source, target string) error {
	in, err := os.Open(source)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.Create(target)
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

// Install copies the files, writes the registry, makes the Start menu
// items. REGEDIT(text) imports a .reg text, RUNLINKS(text) runs
// linux-links.exe, REGISTER(windows path) runs regsvr32.
func Install(assets, prefix, user string, regedit, runLinks, register func(string) error) ([]CopyPlan, []*Item, error) {
	copies, infs, items, err := Plan(assets, prefix, user)
	if err != nil {
		return nil, nil, err
	}
	for _, c := range copies {
		for _, target := range c.Targets {
			if err := os.MkdirAll(filepath.Dir(target), 0o777); err != nil {
				return nil, nil, err
			}
			if err := copyFile(c.Source, target); err != nil {
				return nil, nil, err
			}
		}
	}
	for _, text := range Registry(infs, user) {
		if err := regedit(text); err != nil {
			return nil, nil, err
		}
	}
	if err := regedit(Overrides()); err != nil {
		return nil, nil, err
	}
	if isFile(pypath.Join(assets, GM)) {
		if err := regedit(MidiRegistry()); err != nil {
			return nil, nil, err
		}
	}
	for _, name := range Register {
		if isFile(pypath.Join(assets, "accessories", name)) {
			if err := register(`C:\windows\system32\` + name); err != nil {
				return nil, nil, err
			}
		}
	}
	for _, item := range items {
		if item.File == "" {
			programs := pypath.Join(prefix, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
			folder := pypath.Join(programs, strings.ReplaceAll(item.Folder, `\`, "/"))
			if err := os.MkdirAll(folder, 0o777); err != nil {
				return nil, nil, err
			}
		}
	}
	if err := runLinks(LinksInput(items)); err != nil {
		return nil, nil, err
	}
	return copies, items, nil
}

// Main runs `w4w xp-components ASSETS`.
func Main(args []string) int {
	if len(args) != 1 {
		fmt.Fprint(os.Stderr, usage)
		return 1
	}
	user := os.Getenv("USER")
	if _, ok := os.LookupEnv("USER"); !ok {
		user = "user"
	}
	copies, infs, items, err := Plan(args[0], "/PREFIX", user)
	if err != nil {
		panic(err)
	}
	for _, c := range copies {
		fmt.Println(pypath.Name(c.Source), "->", strings.Join(c.Targets, ", "))
	}
	fmt.Println()
	fmt.Print(LinksInput(items))
	for _, text := range Registry(infs, "user") {
		fmt.Println(text)
	}
	return 0
}
