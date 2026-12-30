package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/winerun"
)

// `w4w nt351`: the prefix for Windows NT 3.51's shell, made as NT 4.0's
// (nt4.go; WIN4WINE_SHELL_VERSION=nt351). NT 3.51 has no Explorer and no
// taskbar: its shell is Program Manager, and what its window manager drew on
// the desktop is nt351-shell.exe's (xp-explorer/helpers/nt351shell.c), which
// also makes setup's program groups from C:\win2k\groups.tsv.

const nt351Description = `Create or stage a dedicated 64-bit (WoW64) prefix for Windows NT 3.51's shell.

  w4w nt351 create ASSETS PREFIX [--home DIR] [--wine WINE]
  w4w nt351 stage PREFIX [--wine WINE]

ASSETS comes from w4w extract-nt351. As w4w nt4, with Windows NT 3.51's
Program Manager, File Manager, Control Panel and accessories.`

const (
	nt351Marker = "nt351-shell.json"
	// nt351Version: bump when nt351Registrations below changes; stage applies it.
	nt351Version = 1
	nt351System  = `C:\windows\system32\`
)

// The CD's programs. All of them use the CD's shell32, comctl32 and
// comdlg32 and are told that this is Windows NT 3.51.
var nt351Programs = []string{"calc.exe", "cardfile.exe", "cdplayer.exe", "charmap.exe", "clock.exe", "cmd.exe", "control.exe",
	"freecell.exe", "mplay32.exe", "notepad.exe", "packgr32.exe", "pbrush.exe", "printman.exe", "progman.exe", "regedt32.exe", "sndrec32.exe",
	"sndvol32.exe", "sol.exe", "taskman.exe", "terminal.exe", "winfile.exe", "winmine.exe", "winmsd.exe", "winver.exe"}

var nt351Modules = []string{"moricons", "cards", "clb", "ntctl3d", "netui0", "netui1", "netui2", "netrap", "ulib", "ureg",
	"acledit", "ntlanman", "nddeapi", "winmsd", "msgina", "setupdll", "t1instal"}

var nt351Applets = []string{"console", "cursors", "display", "main", "multimed"}

// programItem is an icon of a Program Manager's group: the command, and the
// file with its icon, are relative to the Windows' folder for its programs.
type programItem struct {
	Group, Name, Command, Icon string
	Index                      int
}

// nt351Groups are setup's program groups (partial.inf), without the
// programs that need Windows' own services, a DOS or a network.
var nt351Groups = []programItem{
	{"Main", "File Manager", "winfile.exe", "", 0},
	{"Main", "Print Manager", "printman.exe", "", 0},
	{"Main", "Control Panel", "control.exe", "", 0},
	{"Main", "Command Prompt", "cmd.exe", "progman.exe", 10},
	{"Main", "Windows NT Help", `winhlp32.exe C:\windows\help\winnt.hlp`, `C:\win2k\res\help-icon.exe`, 0},
	{"Main", "Read Me", "readme.wri", `C:\win2k\res\write-icon.exe`, 0},
	{"Accessories", "Paintbrush", "pbrush.exe", "", 0},
	{"Accessories", "Terminal", "terminal.exe", "", 0},
	{"Accessories", "Notepad", "notepad.exe", "", 0},
	{"Accessories", "Cardfile", "cardfile.exe", "", 0},
	{"Accessories", "Calculator", "calc.exe", "", 0},
	{"Accessories", "Clock", "clock.exe", "", 0},
	{"Accessories", "Character Map", "charmap.exe", "", 0},
	{"Accessories", "Media Player", "mplay32.exe", "", 0},
	{"Accessories", "Sound Recorder", "sndrec32.exe", "", 0},
	{"Accessories", "Volume Control", "sndvol32.exe", "", 0},
	{"Accessories", "CD Player", "cdplayer.exe", "", 0},
	{"Accessories", "Write", "write.exe", `C:\win2k\res\write-icon.exe`, 0},
	{"Accessories", "Object Packager", "packgr32.exe", "", 0},
	{"Administrative Tools", "Windows NT Diagnostics", "winmsd.exe", "", 0},
	{"Games", "Solitaire", "sol.exe", "", 0},
	{"Games", "Minesweeper", "winmine.exe", "", 0},
	{"Games", "Freecell", "freecell.exe", "", 0},
	{"Startup", "", "", "", 0},
}

// groupsText lists the items for nt351-shell.exe. With PLACES each has its
// position in the group's window, as Setup's groups of Windows 3.1 have.
func groupsText(groups []programItem, folder string, places bool) string {
	var b strings.Builder
	// (Program Manager puts a new item first; the groups keep their order)
	var order []int
	column := make([]int, len(groups))
	for i := 0; i < len(groups); {
		end := i
		for end < len(groups) && groups[end].Group == groups[i].Group {
			end++
		}
		for k := end - 1; k >= i; k-- {
			order = append(order, k)
			column[k] = k - i
		}
		i = end
	}
	for _, i := range order {
		g := groups[i]
		command, icon := g.Command, g.Icon
		if command != "" {
			command = folder + command
		}
		if icon != "" && !strings.Contains(icon, `\`) {
			icon = folder + icon
		}
		x, y := -1, -1
		if places {
			x, y = 21+75*(column[i]%5), 72*(column[i]/5)
		}
		fmt.Fprintf(&b, "%s\t%s\t%s\t%s\t%d\t%d\t%d\n", g.Group, g.Name, command, icon, g.Index, x, y)
	}
	return b.String()
}

func (p *prefix) nt351Place(assets string) {
	drive := filepath.Join(p.path, "drive_c")
	win2k := filepath.Join(drive, "win2k")
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	put := func(source, target string) {
		if isFile(source) && !(isFile(target) && sameFile(source, target)) {
			mkdirs(filepath.Dir(target))
			place(source, target)
		}
	}
	put(filepath.Join(bridge, "nt351-shell.exe"), win2k+"/nt351-shell.exe")
	put(assets+"/resources/winsrv.dll", win2k+"/res/user32-win2k.dll")
	// (under other names: Wine gives its own winhlp32.exe for that name)
	put(assets+"/icons/write.exe", win2k+"/res/write-icon.exe")
	put(assets+"/icons/winhlp32.exe", win2k+"/res/help-icon.exe")
	for _, h := range binHelpers {
		put(filepath.Join(bridge, h[0]), filepath.Join(win2k, "bin", h[1]))
	}
	for _, name := range []string{"account", "smb-connect", "smb-share"} {
		if path := filepath.Join(win2k, "bin", name); isFile(path) {
			must(os.Chmod(path, 0o755))
		}
	}
	for _, name := range append(append([]string{}, nt4Shell...), nt351Modules...) {
		put(assets+"/system32/"+name+".dll", p.system()+"/"+name+".dll")
	}
	// Control Panel lists every applet in its folder: only the CD's stay
	// there (a Wine update of the prefix puts Wine's back)
	for _, file := range globAll(p.system()) {
		if name := pystr.Lower(filepath.Base(file)); strings.HasSuffix(name, ".cpl") && !slices.Contains(nt351Applets, strings.TrimSuffix(name, ".cpl")) {
			must(os.Remove(file))
		}
	}
	for _, name := range nt351Applets {
		put(assets+"/cpl/"+name+".cpl", p.system()+"/"+name+".cpl")
	}
	for _, name := range append([]string{"readme.wri"}, nt351Programs...) {
		put(assets+"/system32/"+name, p.system()+"/"+name)
		// a 64-bit program starts that of the other folder
		put(assets+"/system32/"+name, drive+"/windows/system32/"+name)
	}
	// (Control Panel's lists: devices, languages, keyboards, screens)
	for _, name := range []string{"mmdriver.inf", "language.inf", "layout.inf", "keyboard.inf", "video.inf"} {
		put(assets+"/system32/"+name, p.system()+"/"+name)
	}
	for _, g := range [][2]string{{"screensavers", "windows/syswow64"}, {"help", "windows/help"}, {"cursors", "windows/syswow64"},
		{"media", "windows"}, {"bitmaps", "windows"}} {
		for _, source := range globAll(pypath.Join(assets, g[0])) {
			target := filepath.Join(drive, g[1], filepath.Base(source))
			if g[0] == "bitmaps" && isFile(target) {
				continue // the user may have drawn on it
			}
			put(source, target)
		}
	}
	replaceText(win2k+"/groups.tsv", groupsText(nt351Groups, nt351System, false))
}

// nt351Registrations is what a Wine update of the prefix rewrites.
func (p *prefix) nt351Registrations(assets string) {
	r := &regFile{}
	p.nt4Layout(r)
	r.key(`HKEY_CURRENT_USER\Software\Wine\DllOverrides`)
	for _, name := range nt4Shell {
		r.sz(name, "builtin")
	}
	for _, name := range nt351Modules {
		r.sz(name, "native,builtin")
	}
	for _, name := range nt351Applets {
		r.sz(name+".cpl", "native")
	}
	for _, name := range nt351Programs {
		r.sz(name, "native,builtin")
	}
	for _, host := range nt351Programs {
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host)
		r.sz("Version", "nt351")
		if host != "cmd.exe" {
			r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host + `\DllOverrides`)
			for _, name := range nt4Shell {
				r.sz(name, "native")
			}
		}
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`)
	r.sz("Shell", "progman.exe")
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Keyboard Layout`)
	r.sz(ve, "00000409")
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
	p.run(`C:\windows\regedit.exe`, "/s", "Z:"+strings.ReplaceAll(pypath.Join(assets, "mapping.reg"), "/", `\`))

	r = &regFile{}
	for _, v := range []string{"open", "explore"} {
		r.key(`HKEY_CLASSES_ROOT\Folder\shell\` + v + `\command`)
		r.sz(ve, `C:\win2k\nt351-shell.exe "%1"`) // File Manager at the folder
	}
	// NT 3.51 has no classes for programs: its shell32 starts what "Programs"
	// (win.ini's, below) names by itself, and takes Wine's "%1" %* for an argument "*".
	for _, extension := range []string{".exe", ".com", ".bat", ".cmd", ".pif"} {
		r.drop(`HKEY_CLASSES_ROOT\` + extension)
	}
	r.key(`HKEY_CURRENT_USER\Software\Microsoft\Windows NT\CurrentVersion\Windows`)
	r.sz("Programs", "com exe bat pif cmd")
	p.importText(r.b.String(), false)
}

// nt351Appearance is a new user's settings.
func (p *prefix) nt351Appearance(assets string) {
	p.importAsset(assets, "user.reg")
	r := &regFile{}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop\WindowMetrics`)
	for _, m := range [][2]string{{"BorderWidth", "-15"}, {"CaptionWidth", "-270"}, {"CaptionHeight", "-270"}, {"SmCaptionWidth", "-270"},
		{"SmCaptionHeight", "-270"}, {"MenuWidth", "-270"}, {"MenuHeight", "-270"}, {"ScrollWidth", "-240"}, {"ScrollHeight", "-240"},
		{"IconSpacing", "-1125"}, {"IconVerticalSpacing", "-1125"}, {"MinArrange", "0"}, {"MinHorzGap", "0"}, {"MinVertGap", "0"}} {
		r.sz(m[0], m[1])
	}
	for _, f := range []struct {
		name   string
		height int32
		weight int32
		face   string
	}{{"CaptionFont", 16, 700, "System"}, {"SmCaptionFont", 16, 700, "System"}, {"MenuFont", 16, 700, "System"}, {"StatusFont", 16, 700, "System"},
		{"MessageFont", -11, 400, "MS Sans Serif"}, {"IconFont", -11, 400, "MS Sans Serif"}} {
		r.binary(f.name, "hex", fromhex(logfont(f.height, f.weight, f.face)))
	}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop`)
	r.dword("LogPixels", 96)
	r.sz("Wallpaper", "")
	r.sz("FontSmoothing", "0")
	r.binary("UserPreferencesMask", "hex", []byte{0x20, 0, 0, 0})
	r.key(`HKEY_CURRENT_USER\Control Panel\Colors`)
	// Colours that NT 3.51 has no names for, but Wine reads
	r.sz("GradientActiveTitle", "0 0 128")
	r.sz("GradientInactiveTitle", "192 192 192")
	r.sz("ButtonAlternateFace", "192 192 192")
	r.sz("ButtonDkShadow", "0 0 0")
	r.sz("ButtonLight", "192 192 192")
	r.sz("HotTrackingColor", "0 0 128")
	r.sz("MenuHilight", "0 0 128")
	r.sz("MenuBar", "255 255 255")
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer)
	r.sz("Logon User Name", winerun.LoginName())
	for _, suffix := range []string{"User Shell Folders", "Shell Folders"} {
		r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\` + suffix)
		r.sz("Personal", `H:\`)
	}
	r.key(`HKEY_CURRENT_USER\Software\Wine`)
	r.sz("Version", "win2000")
	r.key(`HKEY_CURRENT_USER\Software\Wine\X11 Driver`)
	r.sz("Managed", "Y")
	r.sz("Decorated", "N")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion`)
	r.sz("RegisteredOwner", winerun.LoginName())
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`)
	r.sz("MS Shell Dlg", "MS Sans Serif")
	r.sz("MS Shell Dlg 2", "MS Sans Serif")
	r.sz("Helv", "MS Sans Serif")
	r.sz("Tms Rmn", "MS Serif")
	p.importText(r.b.String(), true)
}

func (p *prefix) nt351Record(current string) {
	replaceText(filepath.Join(p.path, ".nt351-registry-version"), fmt.Sprintf("%d %s\n", nt351Version, current))
}

func newNT351Prefix(path, wine string) *prefix {
	p := newPrefix(path, wine, "en")
	p.env = winerun.Env(p.env, "WIN4WINE_SHELL_VERSION=nt351")
	return p
}

func checkNT351Assets(assets string) {
	for _, name := range []string{"system32/progman.exe", "system32/shell32.dll", "resources/winsrv.dll", "machine.reg", "mapping.reg", "user.reg"} {
		if !isFile(pypath.Join(assets, name)) {
			panic(exit.Fail("Missing %s in %s: extract again with w4w extract-nt351", name, assets))
		}
	}
}

func createNT351(assets, dest, home, wine string) {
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
	checkNT351Assets(assets)
	p := newNT351Prefix(dest, wine)
	mkdirs(filepath.Dir(dest))
	p.runWith(runOpts{timeout: 900 * time.Second, env: winerun.Env(p.env, "WINEARCH=win64")}, "wineboot", "-u")
	p.wait(900 * time.Second)
	if !isDir(p.system()) {
		panic(exit.Fail("Expected a 64-bit prefix: use the WoW64 build of the patched Wine"))
	}
	must(os.Symlink(home, filepath.Join(dest, "dosdevices/h:")))
	func() {
		defer p.stop()
		p.nt4Fonts(assets)
		p.nt351Place(assets)
		p.nt351Registrations(assets)
		p.deactivateTheme(true)
		p.nt351Appearance(assets)
	}()
	p.nt351Record(p.nt4Timestamp())
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", "en")
	writeFile(filepath.Join(dest, nt351Marker), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func stageNT351(dest, wine string) {
	config := object(loadJSON(filepath.Join(dest, nt351Marker)), "config")
	value := func(key string) string {
		v, ok := config.Get(key)
		if !ok {
			panic(fmt.Errorf("no %q in %s", key, nt351Marker))
		}
		return pyStr(v)
	}
	if wine == "" {
		wine = value("wine")
	}
	assets := value("assets")
	checkNT351Assets(assets)
	p := newNT351Prefix(dest, wine)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	info, err := os.Stat(inf)
	current := err == nil && p.nt4Timestamp() == strconv.FormatInt(info.ModTime().Unix(), 10)
	var applied []string
	if file := filepath.Join(dest, ".nt351-registry-version"); isFile(file) {
		applied = pystr.Fields(readText(file))
	}
	if current && len(applied) == 2 && applied[0] == strconv.Itoa(nt351Version) && applied[1] == p.nt4Timestamp() {
		p.nt351Place(assets)
		return
	}
	fmt.Println("Updating the Windows NT 3.51 shell prefix")
	defer p.stop()
	if !current {
		p.runWith(runOpts{timeout: 900 * time.Second}, "wineboot", "-u")
		p.wait(120 * time.Second)
	}
	p.nt4Fonts(assets)
	p.nt351Place(assets)
	p.nt351Registrations(assets)
	p.deactivateTheme(false)
	p.nt351Record(p.nt4Timestamp())
}

// MainNT351 runs `w4w nt351 create|stage ...`.
func MainNT351(args []string) int {
	return mainNT("w4w nt351", nt351Description, nt351Marker, "Windows NT 3.51", createNT351, stageNT351, args)
}
