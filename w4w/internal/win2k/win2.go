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

// `w4w win211` and `w4w win101`: the prefixes for the shells of Windows 2.11 and
// 1.01. They are Windows for Workgroups 3.11's design (wfw311.go;
// WIN4WINE_SHELL_VERSION=win211 or win101): the shell is the MS-DOS Executive,
// and nt351-shell.exe the desktop behind it. All programs are 16-bit ones and
// lie in C:\WINDOWS.

const win2Description = `Create or stage a dedicated 64-bit (WoW64) prefix for %s's shell.

  w4w %s create ASSETS PREFIX [--home DIR] [--wine WINE]
  w4w %s stage PREFIX [--wine WINE]

ASSETS comes from w4w extract-%s. As w4w wfw311, with the MS-DOS Executive and
the applications of %s.`

// win2Registry: bump when registrations below changes; stage applies it.
const win2Registry = 1

type win2 struct {
	key, name string
	metrics   [][2]string
	// the height of the font for everything
	height int32
	colors [][2]string
}

var win2Versions = map[string]win2{
	"win211": {
		key: "win211", name: "Windows 2.11", height: 15,
		metrics: [][2]string{{"BorderWidth", "-45"}, {"CaptionWidth", "-375"}, {"CaptionHeight", "-285"}, {"SmCaptionWidth", "-375"},
			{"SmCaptionHeight", "-285"}, {"MenuWidth", "-285"}, {"MenuHeight", "-285"}, {"ScrollWidth", "-210"}, {"ScrollHeight", "-210"}},
		// (the display driver has them, for a VGA)
		colors: [][2]string{{"Scrollbar", "63 63 63"}, {"Background", "0 255 255"}, {"ActiveTitle", "0 0 255"}, {"InactiveTitle", "255 255 255"},
			{"Menu", "0 255 255"}, {"ActiveBorder", "127 127 127"}, {"InactiveBorder", "127 127 127"}, {"AppWorkspace", "0 128 255"}},
	},
	"win101": {
		key: "win101", name: "Windows 1.01", height: 12,
		metrics: [][2]string{{"BorderWidth", "-15"}, {"CaptionWidth", "-195"}, {"CaptionHeight", "-210"}, {"SmCaptionWidth", "-195"},
			{"SmCaptionHeight", "-210"}, {"MenuWidth", "-210"}, {"MenuHeight", "-210"}, {"ScrollWidth", "-210"}, {"ScrollHeight", "-210"}},
		// (those of its WIN.INI)
		colors: [][2]string{{"Scrollbar", "255 0 0"}, {"Background", "0 255 64"}, {"ActiveTitle", "0 0 255"}, {"InactiveTitle", "64 64 200"},
			{"Menu", "255 255 0"}, {"ActiveBorder", "0 0 0"}, {"InactiveBorder", "0 0 0"}, {"AppWorkspace", "255 255 255"}},
	},
}

func (v win2) marker() string { return v.key + "-shell.json" }
func (v win2) record() string { return "." + v.key + "-registry-version" }

// win2Mapping: what the settings of Control Panel are for Wine, too. The rest of
// WIN.INI stays in the file.
const win2Mapping = `
[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\win.ini]
"Extensions"=-
"Desktop"=-
"Sounds"=-
"PrinterPorts"=-
"Intl"="#USR:Control Panel\\International"
"Colors"="#USR:Control Panel\\Colors"
"Ports"="SYS:Microsoft\\Windows NT\\CurrentVersion\\Ports"
"Devices"="USR:Software\\Microsoft\\Windows NT\\CurrentVersion\\Devices"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\win.ini\Windows]
@=-
"Device"="USR:Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows"
"CursorBlinkRate"="#USR:Control Panel\\Desktop"
"SwapMouseButtons"="#USR:Control Panel\\Mouse"
"DoubleClickSpeed"="#USR:Control Panel\\Mouse"
`

func (p *prefix) win2Place(v win2, assets string) {
	drive := filepath.Join(p.path, "drive_c")
	folder := filepath.Join(drive, "win2k")
	windows := filepath.Join(drive, "windows")
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	put := func(source, target string) {
		if isFile(source) && !(isFile(target) && sameFile(source, target)) {
			mkdirs(filepath.Dir(target))
			place(source, target)
		}
	}
	put(filepath.Join(bridge, "nt351-shell.exe"), folder+"/nt351-shell.exe")
	put(assets+"/resources/user32-win2k.dll", folder+"/res/user32-win2k.dll")
	for _, h := range binHelpers {
		put(filepath.Join(bridge, h[0]), filepath.Join(folder, "bin", h[1]))
	}
	for _, name := range []string{"account", "smb-connect", "smb-share"} {
		if path := filepath.Join(folder, "bin", name); isFile(path) {
			must(os.Chmod(path, 0o755))
		}
	}
	for _, source := range globAll(pypath.Join(assets, "windows")) {
		name := filepath.Base(source)
		target := filepath.Join(windows, name)
		if filepath.Ext(name) != ".exe" && isFile(target) {
			continue // a document, which the user may have changed
		}
		put(source, target)
		for _, system := range []string{"syswow64", "system32"} {
			if own := filepath.Join(windows, system, name); filepath.Ext(name) == ".exe" && isFile(own) {
				put(source, own)
			}
		}
	}
}

// win2Settings makes WIN.INI, once: the disk's, with the shortcuts that
// nt351-shell.exe puts into C:\PROGRAMS.
func (p *prefix) win2Settings(assets string) {
	data, err := os.ReadFile(pypath.Join(assets, "settings/win.ini"))
	must(err)
	text := strings.Replace(string(data), "programs=com exe bat\r\n", "programs=com exe bat lnk\r\n", 1)
	text = strings.Replace(text, "[extensions]\r\n", "[extensions]\r\nlnk=start.exe ^.lnk\r\n", 1)
	writeFile(filepath.Join(p.path, "drive_c/windows/win.ini"), []byte(text))
}

// win2Hide hides what is Wine's own from the MS-DOS Executive, which lists
// every name of a folder at once.
func (p *prefix) win2Hide(assets string) {
	drive := filepath.Join(p.path, "drive_c")
	own := map[string]bool{"win.ini": true, "temp": true}
	for _, source := range globAll(pypath.Join(assets, "windows")) {
		own[strings.ToLower(filepath.Base(source))] = true
	}
	for _, path := range globAll(filepath.Join(drive, "windows")) {
		if !own[strings.ToLower(filepath.Base(path))] {
			setDOSAttrib(path, hidden)
		}
	}
	for _, name := range []string{"win2k", "xp", "ProgramData", "users"} {
		if path := filepath.Join(drive, name); exists(path) {
			setDOSAttrib(path, hidden)
		}
	}
}

// win2Registrations is what a Wine update of the prefix rewrites.
func (p *prefix) win2Registrations(assets string) {
	r := &regFile{}
	p.nt4Layout(r)
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`)
	r.sz("Shell", "msdos.exe")
	r.key(`HKEY_LOCAL_MACHINE\Software\win4wine`)
	r.sz("AccountProvider", accountProvider)
	// (Wine takes no others of its own: load_directory_fonts in win32u)
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Fonts`)
	for _, font := range globAll(pypath.Join(assets, "fonts")) {
		name := filepath.Base(font)
		r.sz(strings.ToUpper(strings.TrimSuffix(name, ".fon"))+" (All res)", name)
	}
	r.b.WriteString(strings.ReplaceAll(win2Mapping, "\n", "\r\n"))
	p.importText(r.b.String(), true)
}

// win2Appearance is a new user's settings.
func (p *prefix) win2Appearance(v win2) {
	r := &regFile{}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop\WindowMetrics`)
	for _, m := range append(v.metrics, [][2]string{{"IconSpacing", "-585"}, {"IconVerticalSpacing", "-585"}, {"MinArrange", "0"},
		{"MinHorzGap", "0"}, {"MinVertGap", "0"}}...) {
		r.sz(m[0], m[1])
	}
	for _, name := range []string{"CaptionFont", "SmCaptionFont", "MenuFont", "StatusFont", "MessageFont", "IconFont"} {
		r.binary(name, "hex", fromhex(logfont(v.height, 400, "System")))
	}
	r.key(`HKEY_CURRENT_USER\Environment`)
	r.sz("TEMP", `C:\WINDOWS\TEMP`)
	r.sz("TMP", `C:\WINDOWS\TEMP`)
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop`)
	r.dword("LogPixels", 96)
	r.sz("Wallpaper", "")
	r.sz("FontSmoothing", "0")
	r.sz("DragFullWindows", "0")
	r.binary("UserPreferencesMask", "hex", []byte{0x20, 0, 0, 0})
	r.key(`HKEY_CURRENT_USER\Control Panel\Colors`)
	for _, c := range append([][2]string{{"Window", "255 255 255"}, {"WindowFrame", "0 0 0"}, {"MenuText", "0 0 0"}, {"WindowText", "0 0 0"},
		{"TitleText", "255 255 255"},
		// that these versions have no names for, but Wine reads: black on white
		{"Hilight", "0 0 0"}, {"HilightText", "255 255 255"}, {"ButtonFace", "255 255 255"}, {"ButtonShadow", "0 0 0"},
		{"GrayText", "127 127 127"}, {"ButtonText", "0 0 0"}, {"InactiveTitleText", "255 255 255"}, {"ButtonHilight", "255 255 255"},
		{"GradientActiveTitle", "0 0 255"}, {"GradientInactiveTitle", "255 255 255"}, {"ButtonAlternateFace", "255 255 255"},
		{"ButtonDkShadow", "0 0 0"}, {"ButtonLight", "255 255 255"}, {"InfoText", "0 0 0"}, {"InfoWindow", "255 255 255"},
		{"HotTrackingColor", "0 0 255"}, {"MenuHilight", "0 0 0"}, {"MenuBar", "255 255 255"}}, v.colors...) {
		r.sz(c[0], c[1])
	}
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer)
	r.sz("Logon User Name", winerun.LoginName())
	for _, suffix := range []string{"User Shell Folders", "Shell Folders"} {
		r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\` + suffix)
		r.sz("Personal", `H:\`)
	}
	r.key(`HKEY_CURRENT_USER\Software\Wine`)
	r.sz("Version", "win2000")
	r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\winevdm.exe`)
	r.sz("Version", "win31")
	r.key(`HKEY_CURRENT_USER\Software\Wine\X11 Driver`)
	r.sz("Managed", "Y")
	r.sz("Decorated", "N")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion`)
	r.sz("RegisteredOwner", winerun.LoginName())
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\FontSubstitutes`)
	for _, name := range []string{"MS Shell Dlg", "MS Shell Dlg 2", "MS Sans Serif", "Helvetica", "Tahoma"} {
		r.sz(name, "Helv")
	}
	r.sz("MS Serif", "Tms Rmn")
	r.sz("Times", "Tms Rmn")
	p.importText(r.b.String(), true)
}

func newWin2Prefix(v win2, path, wine string) *prefix {
	p := newPrefix(path, wine, "en")
	p.env = winerun.Env(p.env, "WIN4WINE_SHELL_VERSION="+v.key)
	return p
}

func (v win2) check(assets string) {
	for _, name := range []string{"windows/msdos.exe", "windows/control.exe", "resources/user32-win2k.dll", "settings/win.ini"} {
		if !isFile(pypath.Join(assets, name)) {
			panic(exit.Fail("Missing %s in %s: extract again with w4w extract-%s", name, assets, v.key))
		}
	}
}

func (v win2) create(assets, dest, home, wine string) {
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
	v.check(assets)
	p := newWin2Prefix(v, dest, wine)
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
		p.win2Place(v, assets)
		p.win2Settings(assets)
		p.win2Registrations(assets)
		p.deactivateTheme(true)
		p.win2Appearance(v)
		p.win2Hide(assets)
	}()
	p.win2Record(v)
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", "en")
	writeFile(filepath.Join(dest, v.marker()), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func (p *prefix) win2Record(v win2) {
	replaceText(filepath.Join(p.path, v.record()), fmt.Sprintf("%d %s\n", win2Registry, p.nt4Timestamp()))
}

func (v win2) stage(dest, wine string) {
	config := object(loadJSON(filepath.Join(dest, v.marker())), "config")
	value := func(key string) string {
		found, ok := config.Get(key)
		if !ok {
			panic(fmt.Errorf("no %q in %s", key, v.marker()))
		}
		return pyStr(found)
	}
	if wine == "" {
		wine = value("wine")
	}
	assets := value("assets")
	v.check(assets)
	p := newWin2Prefix(v, dest, wine)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	info, err := os.Stat(inf)
	current := err == nil && p.nt4Timestamp() == strconv.FormatInt(info.ModTime().Unix(), 10)
	var applied []string
	if file := filepath.Join(dest, v.record()); isFile(file) {
		applied = pystr.Fields(readText(file))
	}
	if current && len(applied) == 2 && applied[0] == strconv.Itoa(win2Registry) && applied[1] == p.nt4Timestamp() {
		p.win2Place(v, assets)
		return
	}
	fmt.Printf("Updating the %s shell prefix\n", v.name)
	defer p.stop()
	if !current {
		p.runWith(runOpts{timeout: 900 * time.Second}, "wineboot", "-u")
		p.wait(120 * time.Second)
	}
	p.nt4Fonts(assets)
	p.win2Place(v, assets)
	p.win2Registrations(assets)
	p.win2Hide(assets)
	p.deactivateTheme(false)
	p.win2Record(v)
}

func (v win2) main(args []string) int {
	return mainNT("w4w "+v.key, fmt.Sprintf(win2Description, v.name, v.key, v.key, v.key, v.name), v.marker(), v.name, v.create, v.stage, args)
}

// MainWin211 runs `w4w win211 create|stage ...`.
func MainWin211(args []string) int { return win2Versions["win211"].main(args) }

// MainWin101 runs `w4w win101 create|stage ...`.
func MainWin101(args []string) int { return win2Versions["win101"].main(args) }
