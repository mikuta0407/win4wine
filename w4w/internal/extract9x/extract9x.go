// Package extract9x takes the shell of Windows 95, 98 or Millennium Edition
// from the user's own CD image (w4w extract-win95, extract-win98,
// extract-winme).
package extract9x

import (
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/extract"
	"win4wine/w4w/internal/media"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
)

// ExtractVersion: bump when the extracted files change; setup extracts again.
const ExtractVersion = 1

// component is a setup file and which of its optional components a prefix
// gets, beside what it always installs. Files limits it to these names.
type component struct{ inf, options string }

// edition is one of the three Windows.
type edition struct {
	command, title string
	folder         string         // Setup's, on the disc
	cabinets       *regexp.Regexp // which of the cabinets there hold this Windows
	components     []component
	placed         []group // beside those that all have
	required       string  // beside what the shell can not do without
}

var winme = edition{
	command: "extract-winme", title: "Windows Millennium Edition", folder: "win9x",
	cabinets: regexp.MustCompile(`^(?:[^m]|m[^i])`), // (MINI.CAB is Setup's own small Windows)
	components: []component{
		{"shell.inf", "templates"}, {"shell2.inf", ""}, {"shell3.inf", "cursors"}, {"ieshell.inf", ""}, {"iefiles.inf", ""}, {"ie.inf", ""}, {"webfdr16.inf", ""},
		{"iedat16.inf", ""},
		{"applets.inf", "screensavers mspaint Calc flywinss bitmaps SSOpenGL scrnsave"}, {"applets1.inf", ""},
		{"appletpp.inf", "CharMap Dialer ZipFldr"}, {"motown.inf", "Rec Vol MPlay"}, {"mmopt.inf", "sound_schemes media_clips"},
		{"msbase.inf", ""}, {"subase.inf", ""}, {"setupc.inf", ""}, {"powercfg.inf", ""}, {"wordpad.inf", ""}, {"games.inf", "GamesL GamesP"},
		{"enable.inf", "Install_Enable Install_Enable_Plus"}, {"clip.inf", "ClipBrd"}, {"mstask.inf", ""}, {"msscrnax.inf", ""},
		{"mymusic.inf", ""}, {"photoctr.inf", ""}, {"msmouse.inf", ""}, {"fonts.inf", ""},
		{"themes.inf", "ThemesEngine Theme_MoreWin Theme_Computer Theme_Science Theme_Space"},
		{"themes1.inf", "Theme_Mystery Theme_Baseball Theme_Sports Theme_60s Theme_Leonardo Theme_Golden"},
		{"themes2.inf", "Theme_Creatures Theme_Jungle Theme_Nature Theme_Travel Theme_UWater"},
	},
	required: "windows/syswow64/shlwapi.dll windows/syswow64/browseui.dll windows/syswow64/shdocvw.dll",
}

var win98 = edition{
	command: "extract-win98", title: "Windows 98", folder: "win98",
	cabinets: regexp.MustCompile(`^(?:precopy|win98_|base|net)`),
	components: []component{
		{"shell.inf", "templates"}, {"shell2.inf", ""}, {"shell3.inf", "cursors"}, {"ieshell.inf", ""}, {"iefiles.inf", ""}, {"ie.inf", ""},
		{"webfdr16.inf", ""}, {"iedat16.inf", ""},
		{"applets.inf", "screensavers mspaint Calc flywinss bitmaps SSOpenGL scrnsave"}, {"applets1.inf", ""},
		{"appletpp.inf", "CharMap Dialer games"}, {"motown.inf", "Rec Vol"}, {"mmopt.inf", "sound_schemes media_clips CDPlayer"},
		{"mplay98.inf", ""}, {"msbase.inf", ""}, {"subase.inf", ""}, {"setupc.inf", ""}, {"powercfg.inf", ""}, {"wordpad.inf", ""},
		{"enable.inf", "Install_Enable Install_Enable_Plus"}, {"clip.inf", "ClipBrd"}, {"mstask.inf", ""}, {"msmouse.inf", ""}, {"fonts.inf", ""},
		{"themes.inf", "ThemesEngine Theme_Windows Theme_MoreWin Theme_Computer Theme_Science Theme_Space"},
		{"themes1.inf", "Theme_Mystery Theme_Baseball Theme_Sports Theme_60s Theme_Leonardo Theme_Golden"},
		{"themes2.inf", "Theme_Creatures Theme_Jungle Theme_Nature Theme_Travel Theme_UWater"},
	},
	placed: []group{
		{`C:\windows`, "welcome.exe"},
		{`C:\windows\system32`, "shdoc401.dll shd401lc.dll shfolder.dll msdxm.ocx"}, // (the desktop is Internet Explorer 4's, beside 5)
	},
	required: "windows/syswow64/shlwapi.dll windows/syswow64/browseui.dll windows/syswow64/shdocvw.dll windows/syswow64/shdoc401.dll",
}

var win95 = edition{
	command: "extract-win95", title: "Windows 95", folder: "win95",
	cabinets: regexp.MustCompile(`^(?:precopy|win95_)`), // (later releases have Internet Explorer 4 beside it)
	components: []component{
		{"shell.inf", "templates"}, {"shell2.inf", ""}, {"shell3.inf", "cursors"}, {"ohare.inf", ""},
		{"applets.inf", "screensavers mspaint Calc flywinss bitmaps SSOpenGL scrnsave games Dialer sysmeter"},
		{"appletpp.inf", "CharMap"}, {"motown.inf", "Rec Vol MPlay"}, {"mmopt.inf", "sound_schemes media_clips CDPlayer"},
		{"msbase.inf", ""}, {"setupc.inf", ""}, {"wordpad.inf", ""}, {"enable.inf", "Install_Enable"}, {"clip.inf", "ClipBrd"},
		{"msmouse.inf", ""}, {"fonts.inf", ""},
	},
	placed: []group{
		{`C:\windows`, "clipbrd.exe welcome.exe"},
		{`C:\windows\system32`, "desk.cpl mfco30.dll mfcans32.dll mfcuia32.dll"},
	},
}

// group are files that a prefix gets into one folder, blank separated;
// NAME=SOURCE has another name on the disc.
type group struct{ folder, names string }

// placed are the files that a prefix gets into a folder of its own choice of
// names; the others that the components install there are left on the disc.
// Data is taken by its folder (wanted).
var placed = []group{
	{`C:\windows\system32`, `systray.exe internat.exe indicdll.dll
		comctl32.dll comdlg32.dll shell32.dll shlwapi.dll shdocvw.dll shdoclc.dll browseui.dll browselc.dll
		mshtml.dll mshtml.tlb mshtmled.dll mshtmler.dll urlmon.dll wininet.dll jscript.dll vbscript.dll msls31.dll mlang.dll
		webvw.dll mydocs.dll linkinfo.dll docprop.dll docprop2.dll plustab.dll syncui.dll synceng.dll shscrap.dll fontext.dll
		sendmail.dll thumbvw.dll zipfldr.dll dunzip32.dll dzip32.dll msieftp.dll icmui.dll cdfview.dll occache.dll webcheck.dll url.dll
		mstask.dll mstask.exe mstinit.exe diskcopy.dll cabview.dll hticons.dll cool.dll pifmgr.dll batmeter.dll iepeers.dll
		mfc30.dll mfc42.dll mfc42loc.dll msvcirt.dll inetcplc.dll sage.dll rsrc32.dll rsrc16.dll cards.dll
		access.cpl appwiz.cpl inetcpl.cpl intl.cpl main.cpl mmsys.cpl password.cpl powercfg.cpl themes.cpl
		timedate.cpl sysdm.cpl netcpl.cpl deskcp16.dll dibeng.dll maincp16.dll devmgr32.dll choosusr.dll wl32dll.dll setupx.dll setup4.dll umdm16.dll netdi.dll netos.dll tapi.dll sucatreg.exe accwiz.exe magnify.exe mag_hook.dll osk.exe msswch.dll
		hhctrl.ocx itircl.dll ftsrch.dll shimgvw.dll printimg.exe wmpui.dll wmp.ocx wmploc.dll wmpcore.dll wmpcd.dll pdbrowse.dll pdbrowse.bmp asferror.dll
		wmvcore.dll wmasf.dll wmadmod.dll wmvdmod.dll wmsdmod.dll wmnetmgr.dll`},
	{`C:\windows`, `explorer.exe accstat.exe calc.exe cdplayer.exe charmap.exe cleanmgr.exe clipbrd.exe control.exe dialer.exe fontview.exe
		freecell.exe hh.exe moricons.dll mplayer.exe mshearts.exe notepad.exe packager.exe pbrush.exe progman.exe rsrcmtr.exe rundll.exe
		sigverif.exe sndrec32.exe sndvol32.exe sol.exe taskman.exe winfile.exe winhlp32.exe winmine.exe winver.exe write.exe wupdmgr.exe`},
	{`C:\Program Files\Accessories`, `mspaint.exe wordpad.exe`},
	{`C:\Program Files\Windows Media Player`, `wmplayer.exe setup_wm.exe dlimport.exe mplayer2.exe wmpvis.dll`},
	{`C:\Program Files\Windows Media Player\Skins`, `canvas.wmz classic.wmz headspace.wmz=headsp~1.wmz heart.wmz miniplayer.wmz=minipl~1.wmz optik.wmz pyrite.wmz
		roundlet.wmz rusty.wmz splat.wmz toothy.wmz winme.wmz`},
	{`C:\windows\help`, `access.chm accessib.chm apps.chm calc.chm clipbrd.chm common.chm compfldr.chm cpanel.chm dialer.chm find.chm folderop.chm
		imgview.chm license.chm network.chm notepad.chm osk.chm packager.chm plyr_err.chm regedit.chm shared.chm shvl.chm sndvol32.chm
		soundrec.chm tshoot00.chm users.chm webfoldr.chm whatnew.chm windows.chm wmplayer.chm wordpad.chm
		cdplayer.chm clipbrd.hlp common.hlp display.hlp freecell.chm freecell.cnt freecell.hlp getstart.chm magnify.hlp mds.chm mds.cnt mds.hlp
		mouse.chm mshearts.chm mshearts.hlp mspaint.chm osk.hlp packager.hlp plus.chm plus!.hlp progman.chm pwrmn.chm pwrmn.cnt pwrmn.hlp
		shell.hlp sigverif.hlp sol.chm sol.hlp spider.hlp tshoot98.chm users.hlp w98basic.chm w98more.chm w98new.chm welc98.chm
		winfile.chm winmine.chm wordpad.cnt wordpad.hlp`},
}

// renamed are the 16-bit halves of the shell's DLLs, which Setup installs
// under another name than the disc's: those of its own small Windows keep
// theirs there.
var renamed = []copied{
	{"kommctrl.dll", `C:\windows\system32\commctrl.dll`}, {"shell.new", `C:\windows\system32\shell.dll`},
	{"deskw95.cpl", `C:\windows\system32\desk.cpl`},
	{"iexplore.exe", `C:\Program Files\Internet Explorer\iexplore.exe`}, {"plus!.dll", `C:\win2k\res\plus!.dll`},
}

// fontNames: the bitmap fonts at 96 and 120 dots per inch, and the outline
// fonts that Setup installs always.
var fontNames = strings.Fields(`8514fix.fon 8514oem.fon 8514sys.fon app850.fon coure.fon courf.fon dosapp.fon modern.fon script.fon roman.fon
	serife.fon seriff.fon smalle.fon smallf.fon sserife.fon sseriff.fon symbole.fon symbolf.fon vgafix.fon vgaoem.fon vgasys.fon
	arial.ttf arialbd.ttf arialbi.ttf ariali.ttf ariblk.ttf comic.ttf comicbd.ttf cour.ttf courbd.ttf courbi.ttf couri.ttf framd.ttf framdit.ttf
	georgia.ttf georgiab.ttf georgiai.ttf georgiaz.ttf impact.ttf lucon.ttf marlett.ttf micross.ttf symbol.ttf tahoma.ttf tahomabd.ttf
	times.ttf timesbd.ttf timesbi.ttf timesi.ttf trebuc.ttf trebucbd.ttf trebucbi.ttf trebucit.ttf verdana.ttf verdanab.ttf
	verdanai.ttf verdanaz.ttf webdings.ttf wingding.ttf`)

// required: what the shell can not do without.
var required = strings.Fields(`windows/explorer.exe windows/syswow64/shell32.dll windows/syswow64/comctl32.dll windows/syswow64/commctrl.dll
	windows/syswow64/shell.dll windows/syswow64/desk.cpl windows/Fonts/sserife.fon`)

// wanted tells whether a prefix gets the file, by its place there.
func wanted(target string) bool {
	low := pystr.Lower(target)
	base, name := low[:strings.LastIndex(low, `\`)], low[strings.LastIndex(low, `\`)+1:]
	extension := filepath.Ext(name)
	switch {
	case base == `c:\windows\media`, base == `c:\windows\cursors`, base == `c:\windows\shellnew`, base == `c:\windows\web`,
		strings.HasPrefix(base, `c:\windows\web\`), strings.HasPrefix(base, `c:\program files\plus!`):
		return true
	case base == `c:\windows` && extension == ".bmp", extension == ".scr", extension == ".theme":
		return true
	case base == `c:\windows\help`:
		return extension == ".hlp" || extension == ".cnt" || extension == ".chm"
	}
	return false
}

// spelling is how the prefix writes these folders.
var spelling = map[string]string{"system32": "syswow64", "fonts": "Fonts", "media": "Media", "cursors": "Cursors", "help": "help",
	"shellnew": "ShellNew", "web": "Web", "win2k": "win2k", "windows": "windows"}

// local is the place of a file under the output's folder of drive C:. The
// 32-bit system folder is syswow64 there.
func local(target string) string {
	parts := strings.Split(target, `\`)[1:]
	for i, part := range parts[:len(parts)-1] {
		if s, ok := spelling[pystr.Lower(part)]; ok {
			parts[i] = s
		}
	}
	return strings.Join(parts, "/")
}

func (e *edition) run(source, output string) {
	source, err := pypath.ResolveStrict(source)
	extract.Must(err)
	output, err = pypath.Resolve(output)
	extract.Must(err)
	if extract.Exists(output) {
		panic(exit.Fail("Refusing existing destination: %s", output))
	}
	extract.MkdirAll(filepath.Dir(output))
	root, err := os.MkdirTemp(filepath.Dir(output), "win9x-extract-")
	extract.Must(err)
	defer os.RemoveAll(root)
	cd := source
	if extract.IsFile(source) {
		cd = filepath.Join(root, "media")
		extract.ExtractISO(cd, source, e.folder, e.folder, strings.ToUpper(e.folder))
	}
	folder := extract.FindPath(cd, e.folder)
	if folder == "" {
		panic(exit.Fail("No %s folder in %s: only %s media is supported", strings.ToUpper(e.folder), source, e.title))
	}
	disc := filepath.Join(root, "disc")
	extract.MkdirAll(disc)
	var cabinets []string
	for _, p := range extract.IterDir(folder) {
		name := pystr.Lower(extract.Name(p))
		if strings.HasSuffix(name, ".cab") && e.cabinets.MatchString(name) && isCabinet(p) {
			cabinets = append(cabinets, p)
		}
	}
	if len(cabinets) == 0 {
		panic(exit.Fail("No cabinets in %s", folder))
	}
	// (each names its neighbours in the set: one is enough for all of them, a
	// first one: some in the middle of Windows 98's name a wrong neighbour)
	slices.SortFunc(cabinets, func(a, b string) int {
		return strings.Compare(pystr.Lower(extract.Name(a)), pystr.Lower(extract.Name(b)))
	})
	covered := map[string]bool{}
	for _, cabinet := range cabinets {
		if name := pystr.Lower(extract.Name(cabinet)); !covered[name] {
			extract.Run("cabextract", "-q", "-L", "-d", disc, cabinet)
			for _, next := range setMembers(cabinet) {
				covered[next] = true
			}
		}
	}

	staging := output + ".part"
	extract.Must(os.RemoveAll(staging))
	drive := filepath.Join(staging, "drive_c")
	var manifest []*pyjson.Object
	put := func(c copied) {
		path := filepath.Join(disc, c.source)
		target := pypath.Join(drive, local(c.target))
		if !extract.IsFile(path) || extract.IsFile(target) {
			return
		}
		extract.MkdirAll(filepath.Dir(target))
		data, err := os.ReadFile(path)
		extract.Must(err)
		extract.Must(os.WriteFile(target, wholeImage(data), 0o666))
		manifest = append(manifest, extract.Entry(extract.Rel(target, staging), c.source, extract.FileSHA256(target)))
	}
	for _, c := range renamed {
		put(c)
	}
	for _, p := range append(append([]group{}, placed...), e.placed...) {
		for _, name := range strings.Fields(p.names) {
			name, source, renamed := strings.Cut(name, "=")
			if !renamed {
				source = name
			}
			put(copied{source, p.folder + `\` + name})
		}
	}

	var files []copied
	var values []value
	// control.ini has the desktop's patterns and the panels that stay hidden
	var controlOrder []string
	control := map[string][]string{}
	for _, component := range e.components {
		data, err := os.ReadFile(filepath.Join(disc, component.inf))
		if err != nil {
			continue
		}
		f := parseINF(component.inf, data)
		for _, section := range append(f.base(), strings.Fields(component.options)...) {
			files = append(files, f.copies(section)...)
			values = append(values, f.values(section)...)
			order, lines := f.settings(section, "control.ini")
			for _, name := range order {
				if _, ok := control[name]; !ok {
					controlOrder = append(controlOrder, name)
				}
				control[name] = append(control[name], lines[name]...)
			}
		}
	}
	rename := longNames(values)
	for _, c := range files {
		if long, ok := rename[pystr.Lower(c.target)]; ok {
			c.target = long
		}
		if wanted(c.target) {
			put(c)
		}
	}
	for _, name := range fontNames {
		put(copied{name, `C:\windows\fonts\` + name})
	}
	if len(controlOrder) > 0 {
		var b strings.Builder
		for _, name := range controlOrder {
			b.WriteString("[" + name + "]\r\n" + strings.Join(control[name], "\r\n") + "\r\n\r\n")
		}
		target := filepath.Join(drive, "windows/control.ini")
		extract.Must(os.WriteFile(target, []byte(b.String()), 0o666))
		manifest = append(manifest, extract.Entry(extract.Rel(target, staging), "settings", extract.FileSHA256(target)))
	}
	// The system icons are in the 16-bit user.exe: as a DLL that Wine can load.
	if system, err := media.NEResources(filepath.Join(disc, "user.exe")); err == nil {
		target := filepath.Join(drive, "win2k/res/user32-win2k.dll")
		extract.MkdirAll(filepath.Dir(target))
		extract.Must(os.WriteFile(target, media.ResourceDLL(system), 0o666))
		manifest = append(manifest, extract.Entry(extract.Rel(target, staging), "user.exe", extract.FileSHA256(target)))
	}
	have := map[string]bool{}
	for _, p := range extract.Files(drive) {
		have[pystr.Lower(extract.Name(p))] = true
	}
	machine, user := registry(values, have)
	for name, text := range map[string]string{"machine.reg": machine, "user.reg": user} {
		data := textenc.UTF16Bytes(text)
		extract.Must(os.WriteFile(filepath.Join(staging, name), data, 0o666))
		manifest = append(manifest, extract.Entry(name, "registry", extract.SHA256(data)))
	}

	var missing []string
	for _, n := range append(append([]string{}, required...), strings.Fields(e.required)...) {
		if !extract.IsFile(filepath.Join(drive, n)) {
			missing = append(missing, n)
		}
	}
	if len(missing) > 0 {
		extract.Must(os.RemoveAll(staging))
		panic(exit.Fail("Incomplete %s assets: %s", e.title, strings.Join(missing, ", ")))
	}
	extract.WriteText(filepath.Join(staging, "manifest.json"), extract.Manifest(manifest))
	extract.WriteText(filepath.Join(staging, "media.json"),
		pyjson.DumpsIndent(pyjson.NewObject("lang", "en", "extract_version", ExtractVersion), 2)+"\n")
	extract.Must(os.Rename(staging, output))
	fmt.Printf("Extracted %d files to %s\n", len(manifest), output)
}

// wholeImage fills a program's file up to the end of its last section, which a
// few of the disc's stop short of: Windows 9x takes the rest for zeros, NT
// (and Wine) refuses the file.
func wholeImage(data []byte) []byte {
	u32 := func(at int) int { return int(binary.LittleEndian.Uint32(data[at:])) }
	if len(data) < 64 || string(data[:2]) != "MZ" {
		return data
	}
	header := u32(60)
	if header+24 > len(data) || string(data[header:header+4]) != "PE\x00\x00" {
		return data
	}
	count := int(binary.LittleEndian.Uint16(data[header+6:]))
	table := header + 24 + int(binary.LittleEndian.Uint16(data[header+20:]))
	end := len(data)
	for i := 0; i < count && table+40*(i+1) <= len(data); i++ {
		end = max(end, u32(table+40*i+16)+u32(table+40*i+20))
	}
	if end-len(data) > 0x10000 {
		return data
	}
	return append(data, make([]byte, end-len(data))...)
}

// setMembers are the lower case names of the cabinets in CABINET's set, by
// the names of the neighbours in each header.
func setMembers(cabinet string) []string {
	var out []string
	seen := map[string]bool{}
	dir := filepath.Dir(cabinet)
	for todo := []string{cabinet}; len(todo) > 0; todo = todo[1:] {
		if name := pystr.Lower(extract.Name(todo[0])); !seen[name] {
			seen[name] = true
			out = append(out, name)
			for _, neighbour := range neighbours(todo[0]) {
				if path := extract.FindPath(dir, neighbour); path != "" {
					todo = append(todo, path)
				}
			}
		}
	}
	return out
}

// isCabinet: CATALOG.CAB, for one, is none.
func isCabinet(path string) bool {
	file, err := os.Open(path)
	if err != nil {
		return false
	}
	defer file.Close()
	head := make([]byte, 4)
	n, _ := file.Read(head)
	return n == 4 && string(head) == "MSCF"
}

// neighbours are the names of the cabinets before and after the one at PATH.
func neighbours(path string) []string {
	file, err := os.Open(path)
	if err != nil {
		return nil
	}
	defer file.Close()
	head := make([]byte, 1024)
	n, _ := file.Read(head)
	head = head[:n]
	if n < 0x28 || string(head[:4]) != "MSCF" {
		return nil
	}
	flags, at := head[30], 36
	if flags&4 != 0 { // sizes of the reserved fields, and the header's
		at += 4 + int(head[36]) | int(head[37])<<8
	}
	word := func() string {
		start := at
		for at < n && head[at] != 0 {
			at++
		}
		at++
		if at > n {
			return ""
		}
		return string(head[start : at-1])
	}
	var out []string
	for _, flag := range []byte{1, 2} {
		if flags&flag != 0 {
			if name := word(); name != "" {
				out = append(out, name)
			}
			word() // the disk's label
		}
	}
	return out
}

// longNames are the names that Setup gives its files at the end, by their
// lower case place: HKLM\...\RenameFiles\SET has the folder and the pairs.
func longNames(values []value) map[string]string {
	const key = `hkey_local_machine\software\microsoft\windows\currentversion\renamefiles\`
	dirs, out := map[string]string{}, map[string]string{}
	for _, v := range values {
		if set, ok := strings.CutPrefix(pystr.Lower(v.key), key); ok && v.name == "" && v.text != "" {
			dirs[set] = longPath(strings.TrimRight(v.text, `\`))
		}
	}
	for _, v := range values {
		set, ok := strings.CutPrefix(pystr.Lower(v.key), key)
		if !ok || v.name == "" {
			continue
		}
		name, _, _ := strings.Cut(v.text, ",")
		if dir := dirs[set]; dir != "" && name != "" && !strings.ContainsAny(name, `\/%`) {
			out[pystr.Lower(dir+`\`+v.name)] = dir + `\` + name
		}
	}
	return out
}

func (e *edition) main(args []string) int {
	name := "w4w " + e.command
	p := argparse.New(name, fmt.Sprintf(`Extract %s's shell from your own CD image.

  %s SOURCE OUTPUT

SOURCE is a %[1]s ISO (English), or a folder with its %[3]s folder.
Needs 7z and cabextract.`, e.title, name, strings.ToUpper(e.folder)))
	p.Positional("source", argparse.Arg{Help: "the ISO, or a folder with its " + strings.ToUpper(e.folder) + " folder"})
	p.Positional("output", argparse.Arg{})
	ns, failure := p.Parse(args)
	if failure != nil {
		return exit.Report(name, failure)
	}
	e.run(ns.String("source"), ns.String("output"))
	return 0
}

// MainMe runs `w4w extract-winme SOURCE OUTPUT`.
func MainMe(args []string) int { return winme.main(args) }

// Main98 runs `w4w extract-win98 SOURCE OUTPUT`.
func Main98(args []string) int { return win98.main(args) }

// Main95 runs `w4w extract-win95 SOURCE OUTPUT`.
func Main95(args []string) int { return win95.main(args) }
