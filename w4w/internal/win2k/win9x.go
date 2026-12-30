package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/winerun"
)

// The prefixes for the shells of Windows 9x: `w4w winme`, `w4w win98` and
// `w4w win95`. As NT 4.0's, their
// files have Windows 2000's places, and WIN4WINE_SHELL_VERSION tells them
// apart. Two things are their own: their programs are partly 16-bit ones,
// which Wine runs as they are, and the shell's 32-bit DLLs call 16-bit halves
// (commctrl.dll, shell.dll), which must come from the same Windows. The
// assets hold a drive C: with the files in their places, and the registry as
// Setup's INFs make it (w4w extract-winme, extract-win98, extract-win95).

// edition9x is what the Windows 9x shells differ in.
type edition9x struct {
	command, title string
	marker, record string // files in the prefix
	extract        string // the w4w command for the assets
	version        string // WIN4WINE_SHELL_VERSION
	wine           string // Wine's name of the version, for the shell's own programs
	revision       int    // bump when the registrations change; stage applies them

	shell    []string // DLLs that only the shell's own programs load
	engine   []string // the HTML engine, beside Explorer (as webview())
	hosts    []string // the shell's own programs, beside Explorer and its rundll32
	modules  []string // DLLs for every program
	applets  []string
	register []string // DLLs that register themselves
	player   string   // the Media Player that takes the media files, in its own folder
	setup16  bool     // whether the applets need this Windows' own 16-bit setup library
	links    []link9x
	colors   [][2]string // that differ from Windows 2000's
	build    [2]string   // the version that System Properties shows, in the registry
}

// link9x is a shortcut that Setup makes, under the user's profile.
type link9x struct {
	folder, name, target, icon, arg string
	index                           int32
}

const (
	accessories9x = `Start Menu\Programs\Accessories`
	quickLaunch9x = `Application Data\Microsoft\Internet Explorer\Quick Launch`
	theInternet   = "{FBF23B42-E3F0-101B-8488-00AA003E56F8}"
	iexplore      = `C:\Program Files\Internet Explorer\iexplore.exe`
	mediaPlayer9x = `C:\Program Files\Windows Media Player\`
)

// mediaTypes9x are the files that Me's Media Player takes over at its first
// start: the type, its name, its extensions and their MIME type.
var mediaTypes9x = [][4]string{
	{"AIFFFile", "AIFF Format Sound", ".aif .aifc .aiff", "audio/aiff"},
	{"ASFFile", "Windows Media Audio/Video file", ".asf .wm", "video/x-ms-asf"},
	{"ASXFile", "Windows Media Audio/Video shortcut", ".asx .wmx", "video/x-ms-asf"},
	{"AUFile", "AU Format Sound", ".au .snd", "audio/basic"},
	{"avifile", "Video Clip", ".avi", "video/avi"},
	{"CDAFile", "CD Audio Track", ".cda", ""},
	{"IVFFile", "Indeo Video File", ".ivf", "video/x-ivf"},
	{"m3ufile", "M3U file", ".m3u", "audio/x-mpegurl"},
	{"midfile", "MIDI Sequence", ".mid .midi .rmi", "audio/mid"},
	{"mp3file", "MP3 Format Sound", ".mp3", "audio/mpeg"},
	{"mpegfile", "Movie File (MPEG)", ".mp2 .mpa .mpe .mpeg .mpg .mpv2 .mp2v .m1v", "video/mpeg"},
	{"soundrec", "Wave Sound", ".wav", "audio/wav"},
	{"WAXFile", "Windows Media Audio shortcut", ".wax", "audio/x-ms-wax"},
	{"WVXFile", "Windows Media Audio/Video shortcut", ".wvx", "video/x-ms-wvx"},
	{"WMAFile", "Windows Media Audio file", ".wma", "audio/x-ms-wma"},
	{"WMPFile", "Windows Media Player File", ".wmp", "video/x-ms-wmp"},
	{"WMVFile", "Windows Media Audio/Video file", ".wmv", "video/x-ms-wmv"},
	{"WMSFile", "Windows Media Player Skin File", ".wms", "application/x-ms-wms"},
	{"WMDFile", "Windows Media Player Download Package", ".wmd", "application/x-ms-wmd"},
	{"WMZFile", "Windows Media Player Skin Package", ".wmz", "application/x-ms-wmz"},
}

// What the shells with Internet Explorer 5's parts share.
var (
	shell9x   = []string{"shell32", "comctl32", "shlwapi", "browseui", "shdocvw", "shdoclc", "browselc"}
	engine9x  = []string{"mshtml", "mshtmler", "urlmon", "wininet", "mshtmled", "jscript", "vbscript", "msls31", "mlang"}
	hosts9x   = []string{"systray.exe", "taskman.exe", "cleanmgr.exe", "themes.exe", "accwiz.exe", "fontview.exe"}
	modules9x = []string{"webvw", "mydocs", "linkinfo", "docprop", "docprop2", "plustab", "syncui", "synceng", "shscrap", "fontext", "sendmail",
		"msieftp", "icmui", "cdfview", "occache", "webcheck", "mstask", "diskcopy", "cabview", "hticons", "moricons", "batmeter",
		"mfc30", "mfc42", "mfc42loc", "inetcplc", "sage", "rsrc32", "cards"}
	applets9x  = []string{"access", "appwiz", "desk", "inetcpl", "intl", "main", "mmsys", "password", "powercfg", "themes", "timedate", "sysdm", "netcpl"}
	register9x = []string{"shell32", "browseui", "shdocvw", "mydocs", "webvw", "docprop2", "msieftp", "cdfview", "occache", "webcheck", "sendmail",
		"cabview", "iepeers"}
)

// grey9x is the look before Windows 2000's: read from the memory of running
// Windows 98 and 95 systems.
var grey9x = [][2]string{{"Scrollbar", "192 192 192"}, {"Background", "0 128 128"}, {"ActiveTitle", "0 0 128"}, {"Menu", "192 192 192"},
	{"ActiveBorder", "192 192 192"}, {"InactiveBorder", "192 192 192"}, {"Hilight", "0 0 128"}, {"ButtonFace", "192 192 192"},
	{"InactiveTitleText", "192 192 192"}, {"ButtonDkShadow", "0 0 0"}, {"ButtonLight", "223 223 223"}, {"MenuBar", "192 192 192"},
	{"MenuHilight", "0 0 128"}, {"ButtonAlternateFace", "180 180 180"}}

var winme = edition9x{
	command: "winme", title: "Windows Millennium Edition", marker: "winme-shell.json", record: ".winme-registry-version",
	extract: "extract-winme", version: "me", wine: "winme", revision: 2,
	shell: shell9x, engine: engine9x, hosts: hosts9x,
	modules: append([]string{"thumbvw", "zipfldr", "dunzip32", "dzip32", "indicdll", "mag_hook", "msswch", "shimgvw",
		"wmpui", "wmploc", "wmpcore", "wmpcd", "wmvcore", "wmasf", "wmadmod", "wmvdmod", "wmsdmod", "wmnetmgr"}, modules9x...),
	// (Game Controllers is Wine's: this one asks a driver's library. Modems and
	// Telephony set up what does not exist here.)
	applets: applets9x,
	setup16: true,
	register: append(append([]string{}, register9x...), "thumbvw", "zipfldr", "itircl", "shimgvw", "wmvcore", "wmadmod", "wmvdmod", "wmsdmod",
		"wmpui", "wmp.ocx", "wmpcore", "wmpcd", "pdbrowse"),
	player: "wmplayer.exe",
	links: []link9x{
		{`Start Menu`, "Windows Update", `C:\windows\wupdmgr.exe`, "", "", 0},
		{`Start Menu\Programs`, "Internet Explorer", iexplore, "", "", 0},
		{`Start Menu\Programs`, "Windows Media Player", mediaPlayer9x + "wmplayer.exe", "", "", 0},
		{accessories9x, "Calculator", `C:\windows\calc.exe`, "", "", 0},
		{accessories9x, "MS-DOS Prompt", `C:\windows\system32\cmd.exe`, `C:\windows\system32\pifmgr.dll`, "", 0},
		{accessories9x, "Notepad", `C:\windows\notepad.exe`, "", "", 0},
		{accessories9x, "Paint", `C:\Program Files\Accessories\mspaint.exe`, "", "", 0},
		{accessories9x, "Windows Explorer", `C:\win2k\w2k-explorer.exe`, `C:\win2k\w2k-explorer.exe`, "/e", 1},
		{accessories9x, "WordPad", `C:\Program Files\Accessories\wordpad.exe`, "", "", 0},
		{accessories9x + `\Accessibility`, "Accessibility Wizard", `C:\windows\system32\accwiz.exe`, "", "", 0},
		{accessories9x + `\Accessibility`, "Magnifier", `C:\windows\system32\magnify.exe`, "", "", 0},
		{accessories9x + `\Accessibility`, "On-Screen Keyboard", `C:\windows\system32\osk.exe`, "", "", 0},
		{accessories9x + `\Communications`, "Phone Dialer", `C:\windows\dialer.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "Windows Media Player", mediaPlayer9x + "wmplayer.exe", "", "", 0},
		{accessories9x + `\Entertainment`, "Sound Recorder", `C:\windows\sndrec32.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "Volume Control", `C:\windows\sndvol32.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Character Map", `C:\windows\charmap.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Clipboard Viewer", `C:\windows\clipbrd.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Disk Cleanup", `C:\windows\cleanmgr.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Resource Meter", `C:\windows\rsrcmtr.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "Classic Hearts", `C:\windows\mshearts.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "Classic Solitaire", `C:\windows\sol.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "FreeCell", `C:\windows\freecell.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "Minesweeper", `C:\windows\winmine.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "Pinball", `C:\Program Files\Plus!\Pinball\pinball.exe`, "", "", 0},
		{`Start Menu\Programs\Games`, "Spider Solitaire", `C:\Program Files\Plus!\Spider\spider.exe`, "", "", 0},
		{quickLaunch9x, "Launch Internet Explorer Browser", iexplore, "", "", 0},
		{quickLaunch9x, "Windows Media Player", mediaPlayer9x + "wmplayer.exe", "", "", 0},
	},
}

var win98 = edition9x{
	command: "win98", title: "Windows 98", marker: "win98-shell.json", record: ".win98-registry-version",
	extract: "extract-win98", version: "98", wine: "win98", revision: 2, build: [2]string{"4.10.2222", " A "},
	shell: append([]string{"shdoc401", "shd401lc"}, shell9x...), engine: engine9x, hosts: append([]string{"welcome.exe"}, hosts9x...),
	modules: append([]string{"mag_hook", "shfolder", "thumbvw"}, modules9x...), applets: applets9x, setup16: true,
	register: append(append([]string{}, register9x...), "shdoc401", "thumbvw", "itircl", "msdxm.ocx"),
	links: []link9x{
		{`Start Menu`, "Windows Update", `C:\windows\wupdmgr.exe`, "", "", 0},
		{`Start Menu\Programs`, "Internet Explorer", iexplore, "", "", 0},
		{`Start Menu\Programs`, "MS-DOS Prompt", `C:\windows\system32\cmd.exe`, `C:\windows\system32\pifmgr.dll`, "", 0},
		{`Start Menu\Programs`, "Windows Explorer", `C:\win2k\w2k-explorer.exe`, `C:\win2k\w2k-explorer.exe`, "/e", 1},
		{accessories9x, "Calculator", `C:\windows\calc.exe`, "", "", 0},
		{accessories9x, "Notepad", `C:\windows\notepad.exe`, "", "", 0},
		{accessories9x, "Paint", `C:\Program Files\Accessories\mspaint.exe`, "", "", 0},
		{accessories9x, "WordPad", `C:\Program Files\Accessories\wordpad.exe`, "", "", 0},
		{accessories9x + `\Accessibility`, "Accessibility Wizard", `C:\windows\system32\accwiz.exe`, "", "", 0},
		{accessories9x + `\Accessibility`, "Magnifier", `C:\windows\system32\magnify.exe`, "", "", 0},
		{accessories9x + `\Communications`, "Phone Dialer", `C:\windows\dialer.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "CD Player", `C:\windows\cdplayer.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "Sound Recorder", `C:\windows\sndrec32.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "Volume Control", `C:\windows\sndvol32.exe`, "", "", 0},
		{accessories9x + `\Entertainment`, "Windows Media Player", mediaPlayer9x + "mplayer2.exe", "", "", 0},
		{accessories9x + `\Games`, "FreeCell", `C:\windows\freecell.exe`, "", "", 0},
		{accessories9x + `\Games`, "Hearts", `C:\windows\mshearts.exe`, "", "", 0},
		{accessories9x + `\Games`, "Minesweeper", `C:\windows\winmine.exe`, "", "", 0},
		{accessories9x + `\Games`, "Solitaire", `C:\windows\sol.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Character Map", `C:\windows\charmap.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Clipboard Viewer", `C:\windows\clipbrd.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Disk Cleanup", `C:\windows\cleanmgr.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Resource Meter", `C:\windows\rsrcmtr.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Welcome To Windows", `C:\windows\welcome.exe`, "", "", 0},
		{quickLaunch9x, "Launch Internet Explorer Browser", iexplore, "", "", 0},
	},
	colors: append([][2]string{{"GradientActiveTitle", "16 132 208"}, {"GradientInactiveTitle", "181 181 181"}}, grey9x...),
}

var win95 = edition9x{
	command: "win95", title: "Windows 95", marker: "win95-shell.json", record: ".win95-registry-version",
	extract: "extract-win95", version: "95", wine: "win95", revision: 2, build: [2]string{"4.00.1111", " C"},
	shell: []string{"shell32", "comctl32"}, hosts: []string{"systray.exe", "taskman.exe", "fontview.exe", "welcome.exe"},
	modules: []string{"linkinfo", "docprop", "syncui", "synceng", "shscrap", "fontext", "icmui", "diskcopy", "hticons", "moricons", "sage",
		"mfc30", "rsrc32", "cards"},
	applets: []string{"access", "appwiz", "desk", "intl", "main", "mmsys", "password", "timedate", "sysdm", "netcpl"}, setup16: true,
	register: []string{"shell32"},
	links: []link9x{
		{`Start Menu\Programs`, "Internet Explorer", iexplore, "", "", 0},
		{`Start Menu\Programs`, "MS-DOS Prompt", `C:\windows\system32\cmd.exe`, `C:\windows\system32\pifmgr.dll`, "", 0},
		{`Start Menu\Programs`, "Windows Explorer", `C:\win2k\w2k-explorer.exe`, `C:\win2k\w2k-explorer.exe`, "/e", 1},
		{accessories9x, "Calculator", `C:\windows\calc.exe`, "", "", 0},
		{accessories9x, "Character Map", `C:\windows\charmap.exe`, "", "", 0},
		{accessories9x, "Clipboard Viewer", `C:\windows\clipbrd.exe`, "", "", 0},
		{accessories9x, "Notepad", `C:\windows\notepad.exe`, "", "", 0},
		{accessories9x, "Paint", `C:\Program Files\Accessories\mspaint.exe`, "", "", 0},
		{accessories9x, "Phone Dialer", `C:\windows\dialer.exe`, "", "", 0},
		{accessories9x, "WordPad", `C:\Program Files\Accessories\wordpad.exe`, "", "", 0},
		{accessories9x + `\Games`, "FreeCell", `C:\windows\freecell.exe`, "", "", 0},
		{accessories9x + `\Games`, "Hearts", `C:\windows\mshearts.exe`, "", "", 0},
		{accessories9x + `\Games`, "Minesweeper", `C:\windows\winmine.exe`, "", "", 0},
		{accessories9x + `\Games`, "Solitaire", `C:\windows\sol.exe`, "", "", 0},
		{accessories9x + `\Internet Tools`, "Internet Explorer", iexplore, "", "", 0},
		{accessories9x + `\Multimedia`, "CD Player", `C:\windows\cdplayer.exe`, "", "", 0},
		{accessories9x + `\Multimedia`, "Media Player", `C:\windows\mplayer.exe`, "", "", 0},
		{accessories9x + `\Multimedia`, "Sound Recorder", `C:\windows\sndrec32.exe`, "", "", 0},
		{accessories9x + `\Multimedia`, "Volume Control", `C:\windows\sndvol32.exe`, "", "", 0},
		{accessories9x + `\System Tools`, "Resource Meter", `C:\windows\rsrcmtr.exe`, "", "", 0},
	},
	// (one colour from end to end)
	colors: append([][2]string{{"GradientActiveTitle", "0 0 128"}, {"GradientInactiveTitle", "128 128 128"}}, grey9x...),
}

func description9x(e *edition9x) string {
	return fmt.Sprintf(`Create or stage a dedicated 64-bit (WoW64) prefix for %s's shell.

  w4w %[2]s create ASSETS PREFIX [--home DIR] [--wine WINE]
  w4w %[2]s stage PREFIX [--wine WINE]

ASSETS comes from w4w %[3]s. As w4w win2k, with this Windows' Explorer,
shell DLLs, 16-bit libraries, applets and accessories.`, e.title, e.command, e.extract)
}

func (e *edition9x) newPrefix(path, wine string) *prefix {
	p := newPrefix(path, wine, "en")
	p.env = winerun.Env(p.env, "WIN4WINE_SHELL_VERSION="+e.version)
	return p
}

func (e *edition9x) check(assets string) {
	for _, name := range []string{"drive_c/windows/explorer.exe", "drive_c/windows/syswow64/shell32.dll", "drive_c/windows/syswow64/shell.dll",
		"drive_c/windows/syswow64/comctl32.dll", "drive_c/windows/syswow64/commctrl.dll", "machine.reg", "user.reg"} {
		if !isFile(pypath.Join(assets, name)) {
			panic(exit.Fail("Missing %s in %s: extract again with w4w %s", name, assets, e.extract))
		}
	}
}

func in(list []string, name string) bool {
	for _, item := range list {
		if item == name {
			return true
		}
	}
	return false
}

// walk calls EACH with the relative path of every file under ROOT.
func walk(root string, each func(relative string)) {
	must(filepath.WalkDir(root, func(path string, entry os.DirEntry, err error) error {
		if err == nil && !entry.IsDir() {
			var relative string
			if relative, err = filepath.Rel(root, path); err == nil {
				each(filepath.ToSlash(relative))
			}
		}
		return err
	}))
}

// place9x puts the assets' drive C: into the prefix. What the user may
// change (wallpapers, fonts, new documents) only once; the rest again where
// a Wine update has put its own.
func (p *prefix) place9x(e *edition9x, assets string) {
	drive := filepath.Join(p.path, "drive_c")
	win2k := filepath.Join(drive, "win2k")
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	put := func(source, target string) {
		if isFile(source) && !(isFile(target) && sameFile(source, target)) {
			mkdirs(filepath.Dir(target))
			place(source, target)
		}
	}
	record := filepath.Join(p.path, "."+e.command+"-seeded-files")
	seeded := map[string]bool{}
	if isFile(record) {
		for _, line := range pystr.SplitLines(readText(record)) {
			seeded[line] = true
		}
	}
	var once []string
	root := filepath.Join(assets, "drive_c")
	walk(root, func(relative string) {
		source := filepath.Join(root, relative)
		target := filepath.Join(drive, relative)
		dir, name := filepath.Split(pystr.Lower(relative))
		stem := strings.TrimSuffix(name, filepath.Ext(name))
		switch {
		case name == "marlett.ttf":
			target = filepath.Join(drive, "windows/Fonts/w2k-marlett.ttf") // Wine has a Marlett of its own
			fallthrough
		case dir == "windows/fonts/", dir == "windows/shellnew/", dir == "windows/" && filepath.Ext(name) == ".bmp":
			once = append(once, relative)
			if !seeded[relative] && !isFile(target) {
				mkdirs(filepath.Dir(target))
				copyFile(source, target)
			}
			return
		case relative == "windows/explorer.exe":
			target = filepath.Join(win2k, "w2k-explorer.exe")
		case relative == "windows/hh.exe":
			target = filepath.Join(win2k, name) // it shows its pages with the engine; Wine's starts it
		case relative == "windows/winhlp32.exe":
			target = filepath.Join(win2k, "help32.exe") // Wine's stays for the dialogs' small help windows
		case dir == "windows/syswow64/" && (in(e.engine, stem) || name == "mshtml.tlb"):
			target = filepath.Join(win2k, name) // for Explorer alone: webview()
		case dir == "windows/" && filepath.Ext(name) == ".exe":
			// (what starts it by name finds Wine's in the system folders first)
			for _, system := range []string{"windows/syswow64", "windows/system32"} {
				if own := filepath.Join(drive, system, name); isFile(own) {
					put(source, own)
				}
			}
		}
		put(source, target)
	})
	writeFile(record, []byte(strings.Join(once, "\n")+"\n"))
	put(filepath.Join(bridge, "xptray.exe"), win2k+"/xptray.exe")
	for _, h := range binHelpers {
		put(filepath.Join(bridge, h[0]), filepath.Join(win2k, "bin", h[1]))
	}
	for _, name := range []string{"account", "smb-connect", "smb-share"} {
		if path := filepath.Join(win2k, "bin", name); isFile(path) {
			must(os.Chmod(path, 0o755))
		}
	}
	put(filepath.Join(p.system(), "rundll32.exe"), win2k+"/win2k-rundll32.exe")
}

// layout9x is what the shells before Me have otherwise in NT 4.0's profiles:
// theirs show the menus of all users below the user's own, and Windows 95's
// reads no path with a variable.
func (p *prefix) layout9x(e *edition9x, r *regFile) {
	// Wine's folder for DOS programs: "command" in Run is the prompt, not this
	os.Remove(filepath.Join(p.path, "drive_c/windows/command/start.exe"))
	os.Remove(filepath.Join(p.path, "drive_c/windows/command"))
	if e.version == "me" {
		return
	}
	menu := filepath.Join(p.path, "drive_c/windows/Profiles/All Users/Start Menu/Programs")
	if tools := filepath.Join(menu, "Administrative Tools (Common)"); isDir(tools) {
		os.Remove(tools) // when empty
	}
	setDOSAttrib(filepath.Join(menu, "Startup"), hidden)
	r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\User Shell Folders`)
	r.remove("Common Administrative Tools")
	r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Shell Folders`)
	r.remove("Common Administrative Tools")
	if e.version == "95" {
		r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\User Shell Folders`)
		for _, f := range nt4UserFolders {
			r.sz(f[0], nt4Profiles+`\`+winerun.LoginName()+`\`+f[1])
		}
	}
}

// registrations9x is what a Wine update of the prefix rewrites.
func (p *prefix) registrations9x(e *edition9x, assets string) {
	r := &regFile{}
	p.nt4Layout(r)
	p.layout9x(e, r)
	overrides := `HKEY_CURRENT_USER\Software\Wine\DllOverrides`
	r.key(overrides)
	for _, name := range e.shell {
		r.sz(name, "builtin")
	}
	for _, name := range e.engine {
		r.sz(name, "builtin")
	}
	r.sz("mshtml", "")
	for _, name := range e.modules {
		r.sz(name, "native,builtin")
	}
	for _, name := range e.applets {
		r.sz(name+".cpl", "native")
	}
	if e.setup16 {
		r.sz("setupx.dll16", "") // without Wine's, a 16-bit program finds the file
	}
	var programs []string
	var paths [][2]string
	walk(filepath.Join(assets, "drive_c"), func(relative string) {
		if name := pystr.Lower(filepath.Base(relative)); filepath.Ext(name) == ".exe" && name != "explorer.exe" && name != "winhlp32.exe" && !in(programs, name) {
			programs = append(programs, name)
			r.sz(name, "native,builtin")
			if strings.HasPrefix(pystr.Lower(relative), "program files/") {
				paths = append(paths, [2]string{name, `C:\` + strings.ReplaceAll(relative, "/", `\`)})
			}
		}
	})
	for _, path := range paths {
		r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\App Paths\` + path[0])
		r.sz(ve, path[1])
	}
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\IDConfigDB`)
	r.sz("CurrentConfig", "0001")
	r.sz("FriendlyName0001", "Original Configuration")
	// (motown.inf: the pages of the Multimedia control panel besides Devices)
	for _, page := range [][2]string{{"Audio", "Audio"}, {"Video", "Video"}, {"MIDI", "MIDI"}, {"CDAUDIO", "CD Music"}} {
		r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\MediaResources\MediaExtensions\shellx\SimpleProperties\` + page[0])
		r.sz("ShellName", page[1])
	}
	hosts := append([]string{"w2k-explorer.exe", "win2k-rundll32.exe", "hh.exe"}, e.hosts...)
	for _, host := range hosts {
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host)
		r.sz("Version", e.wine)
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host + `\DllOverrides`)
		for _, name := range e.shell {
			r.sz(name, "native")
		}
	}
	for _, host := range []string{"w2k-explorer.exe", "hh.exe"} {
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host + `\DllOverrides`)
		for _, name := range e.engine {
			r.sz(name, "native,builtin")
		}
		if host == "hh.exe" {
			for _, name := range []string{"hhctrl.ocx", "itircl"} {
				r.sz(name, "native,builtin")
			}
		}
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`)
	r.sz("Shell", "w2k-explorer.exe")
	// (as in registrations(): the applet launcher reads it)
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Setup`)
	r.remove("SharedDir")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`)
	r.sz("SystemTray", "SysTray.Exe")
	// Wine's own desktop items
	for _, id := range []string{"{9D20AAE8-0625-44B0-9CA7-71889C2254D9}", "{871C5380-42A0-1069-A2EA-08002B30309D}"} {
		r.drop(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Desktop\NameSpace\` + id)
	}
	r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\BitBucket`)
	r.dword("UseGlobalSettings", 1)
	r.dword("Percent", 10)
	r.dword("NukeOnDelete", 0)
	r.key(`HKEY_LOCAL_MACHINE\Software\win4wine`)
	r.sz("AccountProvider", accountProvider)
	r.sz("ShareProvider", `C:\win2k\bin\linuxshare.dll`)
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\` + networkProvider + `\NetworkProvider`)
	r.sz("Name", "Microsoft Windows Network")
	r.sz("ProviderPath", `C:\win2k\bin\linuxnp.dll`)
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\NetworkProvider\Order`)
	r.sz("ProviderOrder", networkProvider)
	p.importText(r.b.String(), true)
	p.importAsset(assets, "machine.reg")

	// The DLLs' own part, with the shell's DLLs for the program that asks them
	// (/i: Internet Explorer's have theirs in DllInstall).
	host := `HKEY_CURRENT_USER\Software\Wine\AppDefaults\regsvr32.exe`
	r = &regFile{}
	r.key(host)
	r.sz("Version", e.wine)
	r.key(host + `\DllOverrides`)
	for _, name := range append(append([]string{}, e.shell...), e.engine...) {
		r.sz(name, "native,builtin")
	}
	p.importText(r.b.String(), false)
	func() {
		defer p.runUnchecked("reg", "delete", `HKCU\Software\Wine\AppDefaults\regsvr32.exe`, "/f")
		// (setup's own overrides switch mshtml off, for Wine's asks for Gecko)
		env := winerun.Env(p.env, "WINEDLLOVERRIDES=mscoree=;mshtml=n")
		register := func(args ...string) {
			p.runWith(runOpts{env: env, noCheck: true}, append([]string{regsvr32, "/s"}, args...)...)
		}
		for _, name := range e.register {
			if filepath.Ext(name) == "" {
				name += ".dll"
			}
			if isFile(filepath.Join(p.system(), name)) {
				register("/i", `C:\windows\system32\`+name)
			}
		}
		for _, name := range []string{"urlmon", "mshtml", "mshtmled", "jscript", "vbscript"} {
			if isFile(filepath.Join(p.path, "drive_c/win2k", name+".dll")) {
				register("/i", `C:\win2k\`+name+".dll")
			}
		}
		for _, user := range [][2]string{{`C:\windows\system32\browseui.dll`, "U"}, {`C:\windows\system32\webcheck.dll`, "U"},
			{`C:\win2k\mshtml.dll`, "U"}, {`C:\win2k\urlmon.dll`, "HKCU"}} {
			register("/n", "/i:"+user[1], user[0]) // the user's part, as at the first logon
		}
	}()

	r = &regFile{}
	for _, v := range [][2]string{{"open", ""}, {"explore", "/e,"}} {
		r.key(`HKEY_CLASSES_ROOT\Folder\shell\` + v[0] + `\command`)
		r.sz(ve, `C:\win2k\w2k-explorer.exe `+v[1]+`/idlist,%I,%L`)
	}
	// The registrations name C:\windows\explorer.exe, which is Wine's here.
	r.key(`HKEY_CLASSES_ROOT\CLSID\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\DefaultIcon`)
	r.sz(ve, `C:\win2k\w2k-explorer.exe,0`)
	r.key(`HKEY_CLASSES_ROOT\CLSID\{9E56BE61-C50F-11CF-9A2C-00A0C90A90CE}\DefaultIcon`)
	r.sz(ve, `C:\win2k\w2k-explorer.exe,-103`)
	for _, id := range []string{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", "{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "{450D8FBA-AD25-11D0-98A8-0800361B1103}"} {
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + id + `\shell\find\command`)
		r.sz(ve, `C:\win2k\w2k-explorer.exe`)
	}
	for _, v := range [][2]string{{"open", ""}, {"explore", "/e,"}} {
		r.key(`HKEY_CLASSES_ROOT\CLSID\{0CD7A5C0-9F37-11CE-AE65-08002B2E1262}\shell\` + v[0] + `\command`)
		r.sz(ve, `C:\win2k\w2k-explorer.exe `+v[1]+`/idlist,%I,%L`)
	}
	for _, name := range []string{"command.exe", "command.com"} { // (what Run finds for "command")
		r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\App Paths\` + name)
		r.sz(ve, `C:\windows\system32\cmd.exe`)
	}
	if isFile(filepath.Join(p.path, "drive_c/win2k/hh.exe")) {
		r.key(`HKEY_CLASSES_ROOT\chm.file\shell\open\command`)
		r.sz(ve, `"C:\win2k\hh.exe" %1`)
		r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\App Paths\hh.exe`)
		r.sz(ve, `C:\win2k\hh.exe`)
	}
	if isFile(filepath.Join(p.path, "drive_c/win2k/help32.exe")) {
		r.key(`HKEY_CLASSES_ROOT\hlpfile\shell\open\command`)
		r.sz(ve, `C:\win2k\help32.exe %1`)
	}
	r.key(`HKEY_CLASSES_ROOT\SHCmdFile\shell\open\command`)
	r.sz(ve, `C:\win2k\w2k-explorer.exe`)
	for _, root := range []string{"HKEY_LOCAL_MACHINE", "HKEY_CURRENT_USER"} {
		r.key(root + `\Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones\0`)
		r.sz("Icon", `C:\win2k\w2k-explorer.exe#0100`)
	}
	if e.version == "me" {
		// (the desktop's Internet Explorer has its name from shdoclc.dll)
		r.key(`HKEY_CLASSES_ROOT\CLSID\{871C5380-42A0-1069-A2EA-08002B30309D}`)
		r.remove(ve)
	} else {
		// (Network Neighborhood has its name from shell32.dll, not from Wine)
		r.key(`HKEY_CLASSES_ROOT\CLSID\{208D2C60-3AEA-1069-A2D7-08002B30309D}`)
		r.remove(ve)
	}
	r.drop(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\MyComputer\NameSpace\{BDEADF00-C265-11d0-BCED-00A0C90AB50F}`) // (Web Folders need Office's data access)
	if !in(e.modules, "mydocs") {
		r.drop(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Desktop\NameSpace\{450D8FBA-AD25-11D0-98A8-0800361B1103}`)
	}
	if e.build[0] != "" {
		r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion`)
		r.sz("VersionNumber", e.build[0])
		r.sz("SubVersionNumber", e.build[1])
	}
	if e.version == "95" {
		r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Desktop\NameSpace\` + theInternet)
		r.sz(ve, "The Internet")
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + theInternet)
		r.sz(ve, "The Internet")
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + theInternet + `\DefaultIcon`)
		r.sz(ve, iexplore+",0")
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + theInternet + `\InProcServer32`)
		r.sz(ve, "url.dll")
		r.sz("ThreadingModel", "Apartment")
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + theInternet + `\Shell\Open\Command`)
		r.sz(ve, `"`+iexplore+`"`)
		r.key(`HKEY_CLASSES_ROOT\CLSID\` + theInternet + `\ShellFolder`)
		r.binary("Attributes", "hex", []byte{0x72, 0, 0, 0})
	}
	// (the registrations copy what they found as the user's own names)
	for _, id := range []string{"{208D2C60-3AEA-1069-A2D7-08002B30309D}", "{20D04FE0-3AEA-1069-A2D8-08002B30309D}", "{871C5380-42A0-1069-A2EA-08002B30309D}"} {
		r.drop(`HKEY_CURRENT_USER\Software\Classes\CLSID\` + id)
	}
	r.key(`HKEY_CLASSES_ROOT\CLSID\{85BBD920-42A0-1069-A2E4-08002B30309D}\DefaultIcon`)
	r.sz(ve, `C:\windows\system32\syncui.dll,0`)
	for _, extension := range []string{".exe", ".com"} {
		r.key(`HKEY_CLASSES_ROOT\` + extension)
		r.sz(ve, "exefile")
	}
	if e.player != "" {
		p.mediaPlayer9x(r, e.player)
	}
	p.importText(r.b.String(), false)
	p.shortcuts9x(e)
}

// mediaPlayer9x is what the Media Player's own setup writes, and the media
// files' types that it takes at its first start (which asks for them then).
func (p *prefix) mediaPlayer9x(r *regFile, name string) {
	player := mediaPlayer9x + name
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\App Paths\` + name)
	r.sz(ve, player)
	r.sz("Path", strings.TrimSuffix(mediaPlayer9x, `\`))
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\MediaPlayer`)
	r.sz("IEInstall", "no")
	r.sz("Installation Directory", strings.TrimSuffix(mediaPlayer9x, `\`))
	r.sz("SkinsDir", mediaPlayer9x+"Skins")
	r.sz("VisualizationsDir", mediaPlayer9x+"Visualizations")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\MediaPlayer\PlayerUpgrade`)
	r.sz("EnableAutoUpgrade", "no")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Multimedia\WMPlayer`)
	for _, v := range [][2]string{{"Text.OpenVerb", "&Open"}, {"Text.PlayVerb", "&Play"}, {"Player.Path", player}, {"Player.Name", name},
		{"Shell.Open", ` /Open "%L"`}, {"Shell.Play", ` /Play "%L"`}, {"StandardVerb", "play"}, {"CLSID", "{CD3AFA70-B84F-48f0-9393-7EDC34128127}"}} {
		r.sz(v[0], v[1])
	}
	for _, t := range mediaTypes9x {
		for _, extension := range strings.Fields(t[2]) {
			r.key(`HKEY_CLASSES_ROOT\` + extension)
			r.sz(ve, t[0])
			if t[3] != "" {
				r.sz("Content Type", t[3])
			}
			r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Multimedia\WMPlayer\Extensions\` + extension)
			for _, v := range [][2]string{{"Extension.Handler", t[0]}, {"MediaType.Description", t[1]}, {"MediaType.Icon", player + ",-120"},
				{"ReplaceApps", "wmplayer.exe|mplayer2.exe|amovie.ocx"}, {"AlreadyRegistered", "yes"}} {
				r.sz(v[0], v[1])
			}
			if t[3] != "" {
				r.sz("Extension.MIME", t[3])
			}
		}
		r.key(`HKEY_CLASSES_ROOT\` + t[0])
		r.sz(ve, t[1])
		r.key(`HKEY_CLASSES_ROOT\` + t[0] + `\DefaultIcon`)
		r.sz(ve, player+",-120")
		r.key(`HKEY_CLASSES_ROOT\` + t[0] + `\shell`)
		r.sz(ve, "play")
		for _, v := range [][2]string{{"Open", "&Open"}, {"Play", "&Play"}} {
			r.key(`HKEY_CLASSES_ROOT\` + t[0] + `\shell\` + pystr.Lower(v[0]))
			r.sz(ve, v[1])
			r.key(`HKEY_CLASSES_ROOT\` + t[0] + `\shell\` + pystr.Lower(v[0]) + `\command`)
			r.sz(ve, `"`+player+`" /`+v[0]+` "%L"`)
		}
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\App Paths\helpctr.exe`)
	r.sz(ve, `C:\windows\help\windows.chm`) // Me's Help Center asks a database engine
}

// shortcuts9x makes each of the edition's links once.
func (p *prefix) shortcuts9x(e *edition9x) {
	profile := filepath.Join(p.path, "drive_c/windows/Profiles", winerun.LoginName())
	record := filepath.Join(p.path, "."+e.command+"-seeded-shortcuts")
	seeded := map[string]bool{}
	if isFile(record) {
		for _, line := range pystr.SplitLines(readText(record)) {
			seeded[line] = true
		}
	}
	var lines []string
	plant := func(key string, data []byte) {
		lines = append(lines, key)
		file := pypath.Join(profile, strings.ReplaceAll(key, `\`, "/"))
		if !seeded[key] && !isFile(file) {
			mkdirs(filepath.Dir(file))
			writeFile(file, data)
		}
	}
	for _, l := range e.links {
		key := l.folder + `\` + l.name + ".lnk"
		local := filepath.Join(p.path, "drive_c", strings.ReplaceAll(strings.Replace(l.target[3:], "system32", "syswow64", 1), `\`, "/"))
		if !isFile(local) {
			continue
		}
		workdir := ""
		if i := strings.LastIndex(l.target, `\`); l.arg == "" {
			workdir = l.target[:i]
		}
		plant(key, shortcutBytes(shortcutDef{Target: l.target, Args: l.arg, Workdir: workdir, Icon: l.icon, IconIndex: l.index}, "", false))
	}
	if in(e.shell, "browseui") {
		plant(quickLaunch9x+`\Show Desktop.scf`, showDesktopSCF)
		plant(`SendTo\Desktop (create shortcut).DeskLink`, nil)
		plant(`SendTo\Mail Recipient.MAPIMail`, nil)
		plant(`SendTo\My Documents.mydocs`, nil)
	}
	if in(e.modules, "zipfldr") {
		plant(`SendTo\Compressed Folder.ZFSendToTarget`, nil)
	}
	writeFile(record, []byte(strings.Join(lines, "\n")+"\n"))
}

// appearance9x is a new user's settings.
func (p *prefix) appearance9x(e *edition9x, assets string) {
	p.importAsset(assets, "user.reg")
	r := &regFile{}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop\WindowMetrics`)
	for _, m := range [][2]string{{"BorderWidth", "-15"}, {"CaptionWidth", "-270"}, {"CaptionHeight", "-270"}, {"SmCaptionWidth", "-195"},
		{"SmCaptionHeight", "-225"}, {"MenuWidth", "-270"}, {"MenuHeight", "-270"}, {"ScrollWidth", "-240"}, {"ScrollHeight", "-240"},
		{"IconSpacing", "-1125"}, {"IconVerticalSpacing", "-1125"}, {"Shell Icon BPP", "16"}, {"Shell Icon Size", "32"}} {
		r.sz(m[0], m[1])
	}
	for _, f := range []struct {
		name   string
		weight int32
	}{{"CaptionFont", 700}, {"SmCaptionFont", 400}, {"MenuFont", 400}, {"StatusFont", 400}, {"MessageFont", 400}, {"IconFont", 400}} {
		r.binary(f.name, "hex", fromhex(logfont(-11, f.weight, "MS Sans Serif")))
	}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop`)
	r.dword("LogPixels", 96)
	r.sz("Wallpaper", "")
	r.sz("TileWallpaper", "0")
	r.sz("FontSmoothing", "0")
	r.sz("DragFullWindows", "1")
	r.binary("UserPreferencesMask", "hex", []byte{0xbe, 0, 0, 0})
	r.key(`HKEY_CURRENT_USER\Control Panel\Appearance`)
	r.sz("Current", "Windows Standard")
	if in(e.applets, "powercfg") {
		r.key(`HKEY_CURRENT_USER\Control Panel\PowerCfg`)
		r.sz("CurrentPowerPolicy", "3") // Always On
	}
	r.key(`HKEY_CURRENT_USER\Control Panel\Colors`)
	for _, c := range colors {
		r.sz(c.Name, fmt.Sprintf("%d %d %d", c.R, c.G, c.B))
	}
	for _, c := range e.colors {
		r.sz(c[0], c[1])
	}
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer)
	r.sz("Logon User Name", winerun.LoginName())
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\User Shell Folders`)
	r.sz("Personal", `H:\`)
	if e.version == "me" {
		r.expand("My Pictures", `%USERPROFILE%\Pictures`)
	}
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\Shell Folders`)
	r.sz("Personal", `H:\`)
	r.sz("My Pictures", nt4Profiles+`\`+winerun.LoginName()+`\Pictures`)
	r.key(`HKEY_CURRENT_USER\Software\Wine`)
	r.sz("Version", "win2000")
	r.key(`HKEY_CURRENT_USER\Software\Wine\X11 Driver`)
	r.sz("Managed", "Y")
	r.sz("Decorated", "N")
	for _, key := range []string{`Windows NT`, `Windows`} {
		r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\` + key + `\CurrentVersion`)
		r.sz("RegisteredOwner", winerun.LoginName())
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`)
	r.sz("MS Shell Dlg", "MS Sans Serif")
	r.sz("MS Shell Dlg 2", "MS Sans Serif")
	r.sz("Helv", "MS Sans Serif")
	r.sz("Tms Rmn", "MS Serif")
	p.importText(r.b.String(), true)
}

// settle starts Wine once more: the files that were in use while wineboot
// updated the prefix are replaced at the next start, over what was placed
// in the meantime.
func (p *prefix) settle() {
	p.runWith(runOpts{timeout: 300 * time.Second}, "wineboot", "-i")
	p.wait(120 * time.Second)
}

func (p *prefix) record9x(e *edition9x) {
	replaceText(filepath.Join(p.path, e.record), fmt.Sprintf("%d %s\n", e.revision, p.nt4Timestamp()))
}

func (e *edition9x) create(assets, dest, home, wine string) {
	var err error
	assets, err = pypath.ResolveStrict(assets)
	must(err)
	dest, err = pypath.Resolve(dest)
	must(err)
	home, err = pypath.ResolveStrict(home)
	must(err)
	if exists(dest) {
		panic(exit.Fail("Refusing existing prefix: %s", dest))
	}
	e.check(assets)
	p := e.newPrefix(dest, wine)
	mkdirs(filepath.Dir(dest))
	p.runWith(runOpts{timeout: 900 * time.Second, env: winerun.Env(p.env, "WINEARCH=win64")}, "wineboot", "-u")
	p.wait(900 * time.Second)
	p.settle()
	if !isDir(p.system()) {
		panic(exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine"))
	}
	must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
	func() {
		defer p.stop()
		p.place9x(e, assets)
		p.registrations9x(e, assets)
		p.deactivateTheme(true)
		p.appearance9x(e, assets)
	}()
	if in(e.shell, "browseui") {
		p.seedQuickLaunch()
	}
	p.record9x(e)
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", "en")
	writeFile(filepath.Join(dest, e.marker), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func (e *edition9x) stage(dest, wine string) {
	config := object(loadJSON(filepath.Join(dest, e.marker)), "config")
	value := func(key string) string {
		v, ok := config.Get(key)
		if !ok {
			panic(fmt.Errorf("no %q in %s", key, e.marker))
		}
		return pyStr(v)
	}
	if wine == "" {
		wine = value("wine")
	}
	assets := value("assets")
	e.check(assets)
	p := e.newPrefix(dest, wine)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	info, err := os.Stat(inf)
	current := err == nil && p.nt4Timestamp() == strconv.FormatInt(info.ModTime().Unix(), 10)
	var applied []string
	if file := filepath.Join(dest, e.record); isFile(file) {
		applied = pystr.Fields(readText(file))
	}
	if current && len(applied) == 2 && applied[0] == strconv.Itoa(e.revision) && applied[1] == p.nt4Timestamp() {
		p.place9x(e, assets)
		return
	}
	fmt.Printf("Updating the %s shell prefix\n", e.title)
	defer p.stop()
	if !current {
		p.runWith(runOpts{timeout: 900 * time.Second}, "wineboot", "-u")
		p.wait(120 * time.Second)
		p.settle()
	}
	p.place9x(e, assets)
	p.registrations9x(e, assets)
	p.deactivateTheme(false)
	p.record9x(e)
}

func (e *edition9x) main(args []string) int {
	return mainNT("w4w "+e.command, description9x(e), e.marker, e.title, e.create, e.stage, args)
}

// MainWinMe runs `w4w winme create|stage ...`.
func MainWinMe(args []string) int { return winme.main(args) }

// MainWin98 runs `w4w win98 create|stage ...`.
func MainWin98(args []string) int { return win98.main(args) }

// MainWin95 runs `w4w win95 create|stage ...`.
func MainWin95(args []string) int { return win95.main(args) }
