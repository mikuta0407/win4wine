// Package extractnt4 is `w4w extract-nt4`: the files of Windows NT 4.0's
// shell, its applets and accessories from a user supplied Windows NT
// Workstation 4.0 CD image (or a copy of its I386 folder), and its default
// registry as .reg files.
package extractnt4

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/hive"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

const description = `Extract Windows NT 4.0's shell from your own CD image.

  w4w extract-nt4 SOURCE OUTPUT

SOURCE is a Windows NT Workstation 4.0 ISO (x86), or a folder with its I386
folder. Needs 7z and cabextract.`

// ExtractVersion: bump when the extracted files change; setup extracts again.
const ExtractVersion = 2

// group is a folder of OUTPUT and its files, as the CD names them.
type group struct {
	folder string
	names  string
}

var groups = []group{
	{"windows", "explorer.exe welcome.exe"},
	// data only: Wine's user32 reads the system icons from it
	{"resources", "user32.dll"},
	{"system32", `shell32.dll comctl32.dll comdlg32.dll linkinfo.dll docprop.dll plustab.dll syncui.dll synceng.dll
		shscrap.dll fontext.dll t1instal.dll moricons.dll hticons.dll pifmgr.dll cards.dll clb.dll acledit.dll ntctl3d.dll
		mfc40.dll mfc40u.dll mfc42.dll mfc42u.dll msvcirt.dll msvcrt40.dll netui0.dll netui1.dll netui2.dll netrap.dll ulib.dll ureg.dll ntlanman.dll
		syssetup.dll printui.dll compstui.dll ntprint.dll indicdll.dll msgina.dll winlogon.exe skdll.dll modemui.dll serialui.dll mmdriver.inf
		calc.exe cdplayer.exe charmap.exe clipbrd.exe clock.exe cmd.exe drwtsn32.exe eventvwr.exe fontview.exe freecell.exe
		internat.exe mplay32.exe mspaint.exe notepad.exe packager.exe pbrush.exe perfmon.exe progman.exe regedt32.exe
		sndrec32.exe sndvol32.exe sol.exe systray.exe taskman.exe taskmgr.exe winchat.exe winfile.exe winmine.exe winmsd.exe winver.exe
		write.exe musrmgr.exe`},
	{"cpl", `access.cpl appwiz.cpl console.cpl desk.cpl devapps.cpl inetcpl.cpl intl.cpl joy.cpl main.cpl mmsys.cpl modem.cpl ports.cpl
		srvmgr.cpl sysdm.cpl telephon.cpl timedate.cpl ups.cpl`},
	{"screensavers", `logon.scr black16.scr scrnsave.scr ss3dfo.scr ssbezier.scr ssflwbox.scr ssmarque.scr ssmaze.scr ssmyst.scr
		sspipes.scr ssstars.scr sstext3d.scr`},
	{"fonts", `roman.fon script.fon modern.fon smalle.fon arial.ttf arialbd.ttf arialbi.ttf ariali.ttf cour.ttf courbd.ttf
		courbi.ttf couri.ttf lucon.ttf l_10646.ttf times.ttf timesbd.ttf timesbi.ttf timesi.ttf wingding.ttf symbol.ttf
		symbole.fon marlett.ttf sserife.fon serife.fon coure.fon vgasyse.fon vgafixe.fon vgaoem.fon dosapp.fon
		sseriff.fon seriff.fon courf.fon smallf.fon symbolf.fon 8514sys.fon 8514fix.fon 8514oem.fon`},
	{"program-files/Windows NT/Accessories", "wordpad.exe"},
	{"program-files/Windows NT", "dialer.exe hypertrm.exe hypertrm.dll"},
	{"program-files/Windows NT/Pinball", "pinball.exe pinball.dat pinball.mid pinball2.mid table.bmp font.dat wavemix.inf"},
	{"inf", "accessor.inf games.inf multimed.inf wordpad.inf mmopt.inf communic.inf syssetup.inf msmouse.inf keyboard.inf layout.inf font.inf intl.inf"},
}

// The files that a shell can not do without.
var required = []string{"windows/explorer.exe", "system32/shell32.dll", "system32/comctl32.dll", "system32/comdlg32.dll",
	"resources/user32.dll", "cpl/desk.cpl", "user.reg", "machine.reg"}

var (
	stringLine  = regexp.MustCompile(`^\s*([\w-]+)\s*=\s*"?(.*?)"?\s*$`)
	renameLine  = regexp.MustCompile(`(?i)^\s*"?([^",=;]+\.(?:wav|mid|rmi|bmp|ani|cur))"?\s*,\s*([^\s,;]+\.\w+)`)
	pictureLine = regexp.MustCompile(`(?i)^\s*(%[\w-]+%)\s*,\s*([^\s,;]+\.bmp)`)
	schemeLine  = regexp.MustCompile(`(?i)^\s*HKCU\s*,\s*("[^"]*"|[^,"]*)\s*,\s*("(?:[^"]|"")*"|[^,"]*)\s*,\s*(?:0x0+|0|2|0x0*2)?\s*,\s*("(?:[^"]|"")*"|[^,;]*?)\s*(?:;.*)?$`)
	variable    = regexp.MustCompile(`%([\w-]+)%`)
)

// infStrings are the [Strings] of an INF (names in lower case).
func infStrings(text string) map[string]string {
	out := map[string]string{}
	in := false
	for _, line := range strings.Split(text, "\n") {
		line = strings.TrimRight(line, "\r")
		if strings.HasPrefix(line, "[") {
			in = strings.HasPrefix(pystr.Lower(line), "[strings]")
		} else if m := stringLine.FindStringSubmatch(line); in && m != nil {
			out[pystr.Lower(m[1])] = m[2]
		}
	}
	return out
}

// renames are the names that the optional components' INFs install their
// sounds, pictures and pointers under, by the CD's 8.3 name.
func renames(text string, names map[string]string) {
	table := infStrings(text)
	for _, line := range strings.Split(text, "\n") {
		m := renameLine.FindStringSubmatch(line)
		if m == nil {
			m = pictureLine.FindStringSubmatch(line)
		}
		if m == nil {
			continue
		}
		name := strings.TrimSpace(expand(m[1], table))
		if !strings.ContainsAny(name, `%/\`) {
			names[pystr.Lower(m[2])] = name
		}
	}
}

func expand(text string, table map[string]string) string {
	return variable.ReplaceAllStringFunc(text, func(v string) string {
		if s, ok := table[pystr.Lower(strings.Trim(v, "%"))]; ok {
			return s
		}
		return v
	})
}

// schemes appends the .reg lines of the pointer and sound schemes that the
// INF TEXT adds for the user.
func schemes(text string, lines *[]string) {
	table := infStrings(text)
	table["10"], table["11"] = `C:\windows`, `C:\windows\system32`
	field := func(s string) string {
		s = strings.TrimSpace(s)
		if len(s) >= 2 && s[0] == '"' && s[len(s)-1] == '"' {
			s = strings.ReplaceAll(s[1:len(s)-1], `""`, `"`)
		}
		return expand(expand(s, table), table)
	}
	quote := func(s string) string {
		return `"` + strings.ReplaceAll(strings.ReplaceAll(s, `\`, `\\`), `"`, `\"`) + `"`
	}
	for _, line := range strings.Split(strings.ReplaceAll(text, "\r", ""), "\n") {
		m := schemeLine.FindStringSubmatch(line)
		if m == nil {
			continue
		}
		key, name, value := field(m[1]), field(m[2]), field(m[3])
		if !strings.HasPrefix(pystr.Lower(key), "appevents") && !strings.Contains(pystr.Lower(key), "cursors") {
			continue
		}
		left := "@"
		if name != "" {
			left = quote(name)
		}
		*lines = append(*lines, `[HKEY_CURRENT_USER\`+key+"]", left+"="+quote(value), "")
	}
}

// edition is what `w4w extract-nt4` and `w4w extract-nt351` differ in.
type edition struct {
	name, command         string
	version               int
	groups                []group
	required              []string
	infs                  []string // of the sounds, pictures and pointers
	program               string   // whose machine is checked
	names                 map[string]string
	userKeys, machineKeys []string
	classes, classIDs     []string
}

var nt4 = edition{"Windows NT 4.0", "extract-nt4", ExtractVersion, groups, required, []string{"accessor.inf", "multimed.inf", "mmopt.inf"},
	"windows/explorer.exe", map[string]string{"logon.wav": "Windows NT Logon Sound.wav", "logoff.wav": "Windows NT Logoff Sound.wav"},
	userKeys, machineKeys, classes, classIDs}

type extractor struct {
	edition
	root, media, staging string
	paths                map[string]string // by the lower case name
	manifest             []*pyjson.Object
}

// source is the CD's NAME, expanded, or "".
func (x *extractor) source(name string) (path, original string) {
	if p, ok := x.paths[name]; ok {
		return p, p
	}
	compressed := name + "._"
	if strings.Contains(name, ".") {
		compressed = pystr.Lower(extract.Compressed(name))
	}
	original, ok := x.paths[compressed]
	if !ok {
		return "", ""
	}
	stage := filepath.Join(x.root, "expanded")
	extract.Must(os.RemoveAll(stage))
	extract.Must(os.Mkdir(stage, 0o777))
	extract.Run("cabextract", "-q", "-d", stage, original)
	expanded := extract.IterDir(stage)
	if len(expanded) != 1 {
		panic(exit.Fail("Expected one file in %s", original))
	}
	return expanded[0], original
}

// copy puts the CD's NAME into FOLDER as TARGET.
func (x *extractor) copy(name, folder, target string) bool {
	path, original := x.source(name)
	if path == "" {
		return false
	}
	file := pypath.Join(x.staging, folder, target)
	extract.MkdirAll(filepath.Dir(file))
	extract.CopyFile(path, file)
	x.manifest = append(x.manifest, extract.Entry(extract.Rel(file, x.staging), extract.Rel(original, x.media), extract.FileSHA256(file)))
	return true
}

// userKeys are the parts of the default user's registry that a prefix gets.
// Its environment, locale and keyboard layout are the prefix's own.
var userKeys = []string{"AppEvents", "Console", `Control Panel\Accessibility`, `Control Panel\Appearance`, `Control Panel\Colors`,
	`Control Panel\Current`, `Control Panel\Custom Colors`, `Control Panel\Desktop`, `Control Panel\IOProcs`, `Control Panel\Keyboard`,
	`Control Panel\Mouse`, `Control Panel\Patterns`, `Control Panel\Screen Saver.3DFlyingObj`, `Control Panel\Screen Saver.3DPipes`,
	`Control Panel\Screen Saver.Bezier`, `Control Panel\Screen Saver.Marquee`, `Control Panel\Screen Saver.Mystify`,
	`Control Panel\Screen Saver.Stars`, `Control Panel\Sound`, `Software\Microsoft\Clock`, `Software\Microsoft\File Manager`,
	`Software\Microsoft\RegEdt32`, `Software\Microsoft\Windows Help`, `Software\Microsoft\Windows\CurrentVersion\Policies`,
	`Software\Microsoft\Windows NT\CurrentVersion\Program Manager`}

// classes are the class keys of the shell's own objects and file types.
var classes = []string{"*", "AudioCD", "AVIFile", "batfile", "Briefcase", "CDAFile", "cmdfile", "comfile", "cplfile", "Directory", "dllfile", "DocShortcut",
	"Drive", "drvfile", "exefile", "fndfile", "Folder", "fonfile", "helpfile", "icofile", "inffile", "inifile", "lnkfile", "MIDFile",
	"MPlayer", "Network", "Paint.Picture", "pfmfile", "piffile", "Printers", "regfile", "scrfile", "ShellScrap", "SHCmdFile", "SoundRec", "ttffile",
	"txtfile", "Unknown", "vxdfile", "wrifile", "WordPad.Document.1"}

// classIDs are the CLSID keys that shell32.dll and the DLLs beside it serve.
var classIDs = []string{"{00021400-0000-0000-C000-000000000046}", "{00021401-0000-0000-C000-000000000046}",
	"{00022613-0000-0000-C000-000000000046}", "{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "{208D2C60-3AEA-1069-A2D7-08002B30309D}",
	"{217FC9C0-3AEA-1069-A2DB-08002B30309D}", "{21EC2020-3AEA-1069-A2DD-08002B30309D}", "{2227A280-3AEA-1069-A2DE-08002B30309D}",
	"{3EA48300-8CF6-101B-84FB-666CCB9BCD32}", "{41E300E0-78B6-11ce-849B-444553540000}", "{56117100-C0CD-101B-81E2-00AA004AE837}",
	"{59099400-57FF-11CE-BD94-0020AF85B590}", "{61E218E0-65D3-101B-9F08-061CEAC3D50D}", "{645FF040-5081-101B-9F08-00AA002F954E}",
	"{85BBD920-42A0-1069-A2E4-08002B30309D}", "{BD84B380-8CA2-1069-AB1D-08000948F534}"}

// machineKeys are the shell's settings under Software\Microsoft.
var machineKeys = []string{`Windows\CurrentVersion\Controls Folder`, `Windows\CurrentVersion\Explorer\Desktop`,
	`Windows\CurrentVersion\Explorer\FindExtensions`, `Windows\CurrentVersion\Explorer\MyComputer`,
	`Windows\CurrentVersion\Explorer\RemoteComputer`, `Windows\CurrentVersion\Explorer\Tips`,
	`Windows\CurrentVersion\Shell Extensions`, `Windows\CurrentVersion\Nls\LocaleMapIDs`, `Windows\CurrentVersion\ShellScrap`,
	`Windows NT\CurrentVersion\IniFileMapping\control.ini`, `Windows NT\CurrentVersion\IniFileMapping\Clock.ini`,
	`Windows NT\CurrentVersion\IniFileMapping\winfile.ini`, `Windows NT\CurrentVersion\IniFileMapping\regedt32.ini`}

const regHeader = "Windows Registry Editor Version 5.00"

func (x *extractor) writeReg(name string, lines []string) {
	// (Wine's regedit takes the bytes of an expandable string as UTF-16
	// only from a file in UTF-16)
	data := textenc.UTF16Bytes(strings.Join(lines, "\r\n") + "\r\n")
	extract.Must(os.WriteFile(filepath.Join(x.staging, name), data, 0o666))
	x.manifest = append(x.manifest, extract.Entry(name, "registry", extract.SHA256(data)))
}

func (x *extractor) registry() {
	open := func(name string) (*hive.Hive, bool) {
		path, _ := x.source(name)
		if path == "" {
			return nil, false
		}
		h, err := hive.Open(path)
		extract.Must(err)
		return h, true
	}
	if h, ok := open("default"); ok {
		lines := []string{regHeader, ""}
		for _, key := range x.userKeys {
			hive.Export(h, key, `HKEY_CURRENT_USER\`+key, &lines, nil, nil, true, nil)
		}
		x.writeReg("user.reg", lines)
	}
	if h, ok := open("software"); ok {
		lines := []string{regHeader, ""}
		mapping := []string{regHeader, ""}
		// My Computer's icon is Explorer's first; the prefix's explorer.exe is Wine's.
		icon := func(_, _ string, kind uint32, data []byte) (uint32, []byte) {
			if kind == 1 || kind == 2 {
				text := strings.TrimRight(textenc.UTF16LEReplace(data), "\x00")
				if strings.HasPrefix(pystr.Lower(text), `%systemroot%\explorer.exe,`) {
					text = `C:\win2k\w2k-explorer.exe` + text[strings.IndexByte(text, ','):]
					return kind, append(textenc.UTF16LEBytes(text), 0, 0)
				}
			}
			return kind, data
		}
		const root = `HKEY_LOCAL_MACHINE\Software\`
		for _, name := range x.classes {
			hive.Export(h, `Classes\`+name, root+`Classes\`+name, &lines, nil, nil, true, icon)
		}
		// the extensions of these file types
		served := map[string]bool{}
		for _, name := range x.classes {
			served[pystr.Lower(name)] = true
		}
		if key := h.Open("Classes"); key != nil {
			for _, s := range h.Subkeys(key) {
				if !strings.HasPrefix(s.Name, ".") {
					continue
				}
				for _, v := range h.Values(s.Key) {
					if v.Name == "" && served[pystr.Lower(strings.TrimRight(textenc.UTF16LEReplace(v.Data), "\x00"))] {
						hive.Export(h, `Classes\`+s.Name, root+`Classes\`+s.Name, &lines, nil, nil, true, nil)
					}
				}
			}
		}
		for _, id := range x.classIDs {
			hive.Export(h, `Classes\CLSID\`+id, root+`Classes\CLSID\`+id, &lines, nil, nil, true, icon)
		}
		for _, key := range x.machineKeys {
			hive.Export(h, `Microsoft\`+key, root+`Microsoft\`+key, &lines, nil, nil, true, nil)
			if strings.Contains(key, "IniFileMapping") {
				hive.Export(h, `Microsoft\`+key, root+`Microsoft\`+key, &mapping, nil, nil, true, nil)
			}
		}
		// (Wine reads it in the 64-bit view)
		x.writeReg("mapping.reg", mapping)
		x.writeReg("machine.reg", lines)
	}
}

func run(e edition, source, output string) {
	source, err := pypath.ResolveStrict(source)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	extract.MkdirAll(filepath.Dir(output))
	root, err := os.MkdirTemp(filepath.Dir(output), e.command[len("extract-"):]+"-extract-")
	extract.Must(err)
	defer os.RemoveAll(root)
	x := &extractor{edition: e, root: root, media: source, paths: map[string]string{}, staging: output + ".part"}
	if extract.IsFile(source) {
		x.media = filepath.Join(root, "media")
		extract.ExtractISO(x.media, source, "i386", "I386")
	}
	folder := extract.FindPath(x.media, "i386")
	if folder == "" {
		panic(exit.Fail("No I386 folder in %s: only x86 %s media is supported", source, e.name))
	}
	for _, p := range extract.IterDir(folder) {
		if extract.IsFile(p) {
			x.paths[pystr.Lower(extract.Name(p))] = p
		}
	}
	extract.Must(os.RemoveAll(x.staging))
	for _, g := range e.groups {
		for _, name := range strings.Fields(g.names) {
			x.copy(name, g.folder, name)
		}
	}
	names := map[string]string{}
	for short, long := range e.names {
		names[short] = long
	}
	lines := []string{regHeader, ""}
	for _, inf := range e.infs {
		if data, err := os.ReadFile(filepath.Join(x.staging, "inf", inf)); err == nil {
			renames(textenc.CP1252(data), names)
			schemes(textenc.CP1252(data), &lines)
		}
	}
	x.writeReg("schemes.reg", lines)
	// The CD's other files by their kind: sounds, pointers, pictures, help.
	var all []string
	for name, path := range x.paths {
		if strings.HasSuffix(name, "_") {
			name = expandedName(path)
		}
		all = append(all, name)
	}
	for _, name := range pystr.Sorted(all) {
		target := name
		if long, ok := names[name]; ok {
			target = long
		}
		folder := ""
		switch filepath.Ext(name) {
		case ".wav", ".mid", ".rmi":
			folder = "media"
			if strings.HasPrefix(name, "sound") || strings.HasPrefix(name, "pinball") {
				folder, target = "program-files/Windows NT/Pinball", name // Pinball's
			}
		case ".cur", ".ani":
			folder = "cursors"
		case ".bmp":
			folder = "bitmaps"
			if name == "table.bmp" {
				folder = ""
			}
		case ".hlp", ".cnt":
			folder = "help"
		}
		if folder != "" {
			x.copy(name, folder, target)
		}
	}
	x.registry()
	var missing []string
	for _, n := range e.required {
		if !extract.IsFile(filepath.Join(x.staging, n)) {
			missing = append(missing, n)
		}
	}
	if len(missing) > 0 {
		extract.Must(os.RemoveAll(x.staging))
		panic(exit.Fail("Incomplete %s assets: %s", e.name, strings.Join(missing, ", ")))
	}
	data, err := os.ReadFile(filepath.Join(x.staging, e.program))
	extract.Must(err)
	if !extract.IsX86(data) {
		panic(exit.Fail("Only x86 %s media is supported", e.name))
	}
	extract.WriteText(filepath.Join(x.staging, "manifest.json"), extract.Manifest(x.manifest))
	extract.WriteText(filepath.Join(x.staging, "media.json"),
		pyjson.DumpsIndent(pyjson.NewObject("lang", "en", "extract_version", e.version), 2)+"\n")
	extract.Must(os.Rename(x.staging, output))
	fmt.Printf("Extracted %d files to %s\n", len(x.manifest), output)
}

// expandedName is the name of the file within the compressed PATH, whose
// last letter the CD's name lacks: the cabinet's one CFFILE entry has it.
func expandedName(path string) string {
	fallback := pystr.Lower(extract.Name(path))
	f, err := os.Open(path)
	if err != nil {
		return fallback
	}
	defer f.Close()
	head := make([]byte, 512)
	n, _ := f.Read(head)
	head = head[:n]
	if n < 0x40 || string(head[:4]) != "MSCF" {
		return fallback
	}
	at := int(uint32(head[16]) | uint32(head[17])<<8 | uint32(head[18])<<16 | uint32(head[19])<<24)
	if at < 0 || at+16 >= n {
		return fallback
	}
	end := at + 16
	for end < n && head[end] != 0 {
		end++
	}
	return pystr.Lower(string(head[at+16 : end]))
}

// Main runs `w4w extract-nt4 SOURCE OUTPUT`.
func Main(args []string) int {
	p := argparse.New("w4w extract-nt4", description)
	p.Positional("source", argparse.Arg{Help: "the Windows NT 4.0 ISO, or a folder with its I386 folder"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report("w4w extract-nt4", failure)
	}
	run(nt4, ns.String("source"), ns.String("output"))
	return 0
}
