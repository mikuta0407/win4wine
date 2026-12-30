package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/winerun"
)

// `w4w wfw311`: the prefix for Windows for Workgroups 3.11's shell. It is NT
// 3.51's design (nt351.go; WIN4WINE_SHELL_VERSION=wfw311): Program Manager, and
// nt351-shell.exe for the desktop behind it. But every program and DLL is a
// 16-bit one, which Wine runs on the processor as it is, and they are where
// they were: in C:\WINDOWS and C:\WINDOWS\SYSTEM. What they keep in WIN.INI and
// CONTROL.INI is in the registry, by the file mapping that Windows NT had for
// them: so Wine, too, sees the colours that Control Panel sets.

const wfw311Description = `Create or stage a dedicated 64-bit (WoW64) prefix for Windows for Workgroups
3.11's shell.

  w4w wfw311 create ASSETS PREFIX [--home DIR] [--wine WINE]
  w4w wfw311 stage PREFIX [--wine WINE]

ASSETS comes from w4w extract-wfw311. As w4w nt351, with the Program Manager,
File Manager, Control Panel and accessories of Windows 3.11.`

const (
	wfw311Marker = "wfw311-shell.json"
	// wfw311Version: bump when wfw311Registrations below changes; stage applies it.
	wfw311Version = 1
	wfw311Windows = `C:\WINDOWS\`
)

// wfw311Libraries are its DLLs that Wine has 16-bit ones of, too.
// (Not SHELL.DLL: Wine's knows the programs and file types of this prefix.
// It shows its own About box from about.dll, the disc's SHELL.DLL under another name.)
var wfw311Libraries = []string{"commdlg.dll", "olecli.dll", "olesvr.dll"}

// wfw311Groups are Setup's program groups (setup.inf), without what is not here.
var wfw311Groups = []programItem{
	{"Main", "File Manager", "WINFILE.EXE", "", 0},
	{"Main", "Control Panel", "CONTROL.EXE", "", 0},
	{"Main", "Print Manager", "PRINTMAN.EXE", "", 0},
	{"Main", "ClipBook Viewer", "CLIPBRD.EXE", "", 0},
	{"Main", "MS-DOS Prompt", `system32\cmd.exe`, "PROGMAN.EXE", 9},
	{"Main", "PIF Editor", "PIFEDIT.EXE", "", 0},
	{"Main", "Read Me", "WRITE.EXE README.WRI", "WRITE.EXE", 0},
	{"Accessories", "Write", "WRITE.EXE", "", 0},
	{"Accessories", "Paintbrush", "PBRUSH.EXE", "", 0},
	{"Accessories", "Terminal", "TERMINAL.EXE", "", 0},
	{"Accessories", "Notepad", "NOTEPAD.EXE", "", 0},
	{"Accessories", "Recorder", "RECORDER.EXE", "", 0},
	{"Accessories", "Cardfile", "CARDFILE.EXE", "", 0},
	{"Accessories", "Calculator", "CALC.EXE", "", 0},
	{"Accessories", "Clock", "CLOCK.EXE", "", 0},
	{"Accessories", "Object Packager", "PACKAGER.EXE", "", 0},
	{"Accessories", "Character Map", "CHARMAP.EXE", "", 0},
	{"Accessories", "Media Player", "MPLAYER.EXE", "", 0},
	{"Accessories", "Sound Recorder", "SOUNDREC.EXE", "", 0},
	{"Network", "Net Watcher", "NETWATCH.EXE", "", 0},
	{"Network", "WinPopup", "WINPOPUP.EXE", "", 0},
	{"Network", "WinMeter", "WINMETER.EXE", "", 0},
	{"Network", "Chat", "WINCHAT.EXE", "", 0},
	{"Games", "Solitaire", "SOL.EXE", "", 0},
	{"Games", "Minesweeper", "WINMINE.EXE", "", 0},
	{"Games", "Hearts", "MSHEARTS.EXE", "", 0},
	{"StartUp", "", "", "", 0},
}

// wfw311Mapping: WIN.INI's and SYSTEM.INI's sections in the registry, as in
// Windows NT 3.51's for its 16-bit programs.
const wfw311Mapping = `
[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\win.ini]
"Extensions"=-
"Desktop"="#USR:Control Panel\\Desktop"
"Intl"="#USR:Control Panel\\International"
"Colors"="#USR:Control Panel\\Colors"
"Sounds"="#USR:Control Panel\\Sounds"
"Ports"="SYS:Microsoft\\Windows NT\\CurrentVersion\\Ports"
"Devices"="USR:Software\\Microsoft\\Windows NT\\CurrentVersion\\Devices"
"PrinterPorts"="USR:Software\\Microsoft\\Windows NT\\CurrentVersion\\PrinterPorts"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\win.ini\Windows]
@="USR:Software\\Microsoft\\Windows NT\\CurrentVersion\\Windows"
"CursorBlinkRate"="#USR:Control Panel\\Desktop"
"BorderWidth"="#USR:Control Panel\\Desktop"
"ScreenSaveTimeOut"="#USR:Control Panel\\Desktop"
"ScreenSaveActive"="#USR:Control Panel\\Desktop"
"CoolSwitch"="USR:Control Panel\\Desktop"
"KeyboardSpeed"="#USR:Control Panel\\Keyboard"
"KeyboardDelay"="#USR:Control Panel\\Keyboard"
"Beep"="#USR:Control Panel\\Sound"
"SwapMouseButtons"="#USR:Control Panel\\Mouse"
"DoubleClickSpeed"="#USR:Control Panel\\Mouse"
"MouseThreshold1"="#USR:Control Panel\\Mouse"
"MouseThreshold2"="#USR:Control Panel\\Mouse"
"MouseSpeed"="#USR:Control Panel\\Mouse"
"MouseTrails"="#USR:Control Panel\\Mouse"

[HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\IniFileMapping\system.ini\boot]
"SCRNSAVE.EXE"="USR:Control Panel\\Desktop"
`

func (p *prefix) wfw311Place(assets string) {
	drive := filepath.Join(p.path, "drive_c")
	win2k := filepath.Join(drive, "win2k")
	windows := filepath.Join(drive, "windows")
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	put := func(source, target string) {
		if isFile(source) && !(isFile(target) && sameFile(source, target)) {
			mkdirs(filepath.Dir(target))
			place(source, target)
		}
	}
	put(filepath.Join(bridge, "nt351-shell.exe"), win2k+"/nt351-shell.exe")
	put(assets+"/resources/user32-win2k.dll", win2k+"/res/user32-win2k.dll")
	put(assets+"/resources/about.dll", win2k+"/res/about.dll")
	for _, h := range binHelpers {
		put(filepath.Join(bridge, h[0]), filepath.Join(win2k, "bin", h[1]))
	}
	for _, name := range []string{"account", "smb-connect", "smb-share"} {
		if path := filepath.Join(win2k, "bin", name); isFile(path) {
			must(os.Chmod(path, 0o755))
		}
	}
	for _, source := range globAll(pypath.Join(assets, "windows")) {
		name := filepath.Base(source)
		target := filepath.Join(windows, name)
		if filepath.Ext(name) == ".bmp" && isFile(target) {
			continue // the user may have drawn on it
		}
		put(source, target)
		// what starts it by name finds Wine's in the system folders first
		for _, system := range []string{"syswow64", "system32"} {
			if own := filepath.Join(windows, system, name); filepath.Ext(name) == ".exe" && isFile(own) {
				put(source, own)
			}
		}
	}
	for _, source := range globAll(pypath.Join(assets, "system")) {
		put(source, filepath.Join(windows, "system", filepath.Base(source)))
	}
	replaceText(win2k+"/groups.tsv", groupsText(wfw311Groups, wfw311Windows, true))
}

// wfw311Settings makes the .INI files, once: those of the disc, as Setup fills
// them in.
func (p *prefix) wfw311Settings(assets string) {
	windows := filepath.Join(p.path, "drive_c/windows")
	read := func(name string) string {
		data, err := os.ReadFile(pypath.Join(assets, "settings", name))
		must(err)
		return strings.ReplaceAll(string(data), "\r\n", "\n")
	}
	write := func(name, text string) {
		writeFile(filepath.Join(windows, name), []byte(strings.ReplaceAll(text, "\n", "\r\n")))
	}
	win := strings.Replace(read("win.src"), "SetupWin=1\n", "", 1)
	write("win.ini", win)
	system := read("system.src")
	for key, value := range map[string]string{"shell": "progman.exe", "system.drv": "system.drv", "comm.drv": "comm.drv",
		"network.drv": "wfwnet.drv", "mouse.drv": "mouse.drv", "keyboard.drv": "keyboard.drv", "sound.drv": "mmsound.drv",
		"language.dll": "langeng.dll", "display.drv": "display.drv"} {
		line := regexp.MustCompile(`(?m)^` + regexp.QuoteMeta(key) + `[ \t]*=[ \t]*$`)
		system = line.ReplaceAllString(system, key+"="+value)
	}
	// the sound drivers are Wine's
	for _, name := range []string{"mciwave", "mciseq", "mcicda"} {
		system = strings.Replace(system, "="+name+".drv", "="+name+".dll", 1)
	}
	write("system.ini", system)
	write("control.ini", read("control.src"))
	write("progman.ini", "[Settings]\nWindow=11 15 523 351 1\n")
}

// wfw311Registrations is what a Wine update of the prefix rewrites.
func (p *prefix) wfw311Registrations(assets string) {
	r := &regFile{}
	p.nt4Layout(r)
	r.key(`HKEY_CURRENT_USER\Software\Wine\DllOverrides`)
	for _, name := range wfw311Libraries {
		r.sz(name+"16", "") // without Wine's, a program finds the file
	}
	r.sz("winhelp.exe16", "") // Wine's starts its winhlp32.exe
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`)
	r.sz("Shell", "progman.exe")
	r.key(`HKEY_LOCAL_MACHINE\Software\win4wine`)
	r.sz("AccountProvider", accountProvider)
	r.sz("ShareProvider", `C:\win2k\bin\linuxshare.dll`)
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\` + networkProvider + `\NetworkProvider`)
	r.sz("Name", "Microsoft Windows Network")
	r.sz("ProviderPath", `C:\win2k\bin\linuxnp.dll`)
	r.key(`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\NetworkProvider\Order`)
	r.sz("ProviderOrder", networkProvider)
	r.b.WriteString(strings.ReplaceAll(wfw311Mapping, "\n", "\r\n"))
	p.importText(r.b.String(), true)

	r = &regFile{}
	for _, v := range []string{"open", "explore"} {
		r.key(`HKEY_CLASSES_ROOT\Folder\shell\` + v + `\command`)
		r.sz(ve, `C:\win2k\nt351-shell.exe "%1"`) // File Manager at the folder
	}
	for _, line := range wfw311Classes(assets) {
		r.key(line[0])
		r.sz(ve, line[1])
	}
	p.importText(r.b.String(), false)
}

// wfw311Classes reads the disc's registry (setup.reg), key and value: the file
// types and the programs whose pictures and sounds go into documents. Classes of
// programs that are not here (Mail, fax) are left out, and .reg stays Wine's.
func wfw311Classes(assets string) [][2]string {
	data, err := os.ReadFile(pypath.Join(assets, "windows", "setup.reg"))
	must(err)
	programs := map[string]bool{}
	for _, path := range globAll(pypath.Join(assets, "windows")) {
		programs[strings.ToLower(filepath.Base(path))] = true
	}
	var lines [][2]string
	missing := map[string]bool{"regedit": true}
	for _, line := range strings.Split(strings.ReplaceAll(string(data), "\r\n", "\n"), "\n") {
		key, value, ok := strings.Cut(line, " = ")
		if !ok || !strings.HasPrefix(key, `HKEY_CLASSES_ROOT\`) {
			continue
		}
		if strings.HasSuffix(key, `\command`) || strings.HasSuffix(key, `\server`) {
			program, _, _ := strings.Cut(value, " ")
			if programs[strings.ToLower(program)] {
				value = wfw311Windows + value
			} else {
				missing[strings.ToLower(strings.Split(key, `\`)[1])] = true
			}
		}
		lines = append(lines, [2]string{key, value})
	}
	kept := lines[:0]
	for _, line := range lines {
		class := strings.Split(line[0], `\`)[1]
		if strings.HasPrefix(class, ".") {
			class = line[1]
		}
		if !missing[strings.ToLower(class)] {
			kept = append(kept, line)
		}
	}
	return append(kept, [2]string{`HKEY_CLASSES_ROOT\.hlp`, "hlpfile"}, [2]string{`HKEY_CLASSES_ROOT\hlpfile`, "Help File"},
		[2]string{`HKEY_CLASSES_ROOT\hlpfile\shell\open\command`, wfw311Windows + "WINHELP.EXE %1"})
}

// wfw311Appearance is a new user's settings: the colours and sizes that USER
// has built in.
func (p *prefix) wfw311Appearance() {
	r := &regFile{}
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop\WindowMetrics`)
	for _, m := range [][2]string{{"BorderWidth", "-15"}, {"CaptionWidth", "-270"}, {"CaptionHeight", "-270"}, {"SmCaptionWidth", "-270"},
		{"SmCaptionHeight", "-270"}, {"MenuWidth", "-270"}, {"MenuHeight", "-270"}, {"ScrollWidth", "-240"}, {"ScrollHeight", "-240"},
		{"IconSpacing", "-1125"}, {"IconVerticalSpacing", "-1125"}, {"MinArrange", "0"}, {"MinHorzGap", "0"}, {"MinVertGap", "0"}} {
		r.sz(m[0], m[1])
	}
	for _, f := range []struct {
		name           string
		height, weight int32
		face           string
	}{{"CaptionFont", 16, 700, "System"}, {"SmCaptionFont", 16, 700, "System"}, {"MenuFont", 16, 700, "System"}, {"StatusFont", 16, 700, "System"},
		{"MessageFont", 16, 700, "System"}, {"IconFont", -11, 400, "MS Sans Serif"}} {
		r.binary(f.name, "hex", fromhex(logfont(f.height, f.weight, f.face)))
	}
	r.key(`HKEY_CURRENT_USER\Environment`)
	r.sz("TEMP", `C:\WINDOWS\TEMP`) // no long names: that is where Setup puts it
	r.sz("TMP", `C:\WINDOWS\TEMP`)
	r.key(`HKEY_CURRENT_USER\Control Panel\Desktop`)
	r.dword("LogPixels", 96)
	r.sz("Wallpaper", "")
	r.sz("FontSmoothing", "0")
	r.sz("DragFullWindows", "0")
	r.binary("UserPreferencesMask", "hex", []byte{0x20, 0, 0, 0})
	r.key(`HKEY_CURRENT_USER\Control Panel\Colors`)
	for _, c := range [][2]string{{"Scrollbar", "192 192 192"}, {"Background", "192 192 192"}, {"ActiveTitle", "0 0 128"}, {"InactiveTitle", "255 255 255"},
		{"Menu", "255 255 255"}, {"Window", "255 255 255"}, {"WindowFrame", "0 0 0"}, {"MenuText", "0 0 0"}, {"WindowText", "0 0 0"},
		{"TitleText", "255 255 255"}, {"ActiveBorder", "192 192 192"}, {"InactiveBorder", "192 192 192"}, {"AppWorkspace", "255 255 255"},
		{"Hilight", "0 0 128"}, {"HilightText", "255 255 255"}, {"ButtonFace", "192 192 192"}, {"ButtonShadow", "128 128 128"},
		{"GrayText", "128 128 128"}, {"ButtonText", "0 0 0"}, {"InactiveTitleText", "0 0 0"}, {"ButtonHilight", "255 255 255"},
		// that Windows 3.1 has no names for, but Wine reads
		{"GradientActiveTitle", "0 0 128"}, {"GradientInactiveTitle", "255 255 255"}, {"ButtonAlternateFace", "192 192 192"},
		{"ButtonDkShadow", "0 0 0"}, {"ButtonLight", "192 192 192"}, {"InfoText", "0 0 0"}, {"InfoWindow", "255 255 255"},
		{"HotTrackingColor", "0 0 128"}, {"MenuHilight", "0 0 128"}, {"MenuBar", "255 255 255"}} {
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
	r.sz("Version", "win31") // that of its 16-bit programs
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
	r.sz("Times", "Times New Roman")
	r.sz("Helvetica", "Arial")
	p.importText(r.b.String(), true)
}

func (p *prefix) wfw311Record(current string) {
	replaceText(filepath.Join(p.path, ".wfw311-registry-version"), fmt.Sprintf("%d %s\n", wfw311Version, current))
}

func newWfw311Prefix(path, wine string) *prefix {
	p := newPrefix(path, wine, "en")
	p.env = winerun.Env(p.env, "WIN4WINE_SHELL_VERSION=wfw311")
	return p
}

func checkWfw311Assets(assets string) {
	for _, name := range []string{"windows/progman.exe", "windows/winfile.exe", "system/commdlg.dll", "resources/user32-win2k.dll", "resources/about.dll", "settings/win.src"} {
		if !isFile(pypath.Join(assets, name)) {
			panic(exit.Fail("Missing %s in %s: extract again with w4w extract-wfw311", name, assets))
		}
	}
}

func createWfw311(assets, dest, home, wine string) {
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
	checkWfw311Assets(assets)
	p := newWfw311Prefix(dest, wine)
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
		p.wfw311Place(assets)
		p.wfw311Settings(assets)
		p.wfw311Registrations(assets)
		p.deactivateTheme(true)
		p.wfw311Appearance()
	}()
	p.wfw311Record(p.nt4Timestamp())
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", "en")
	writeFile(filepath.Join(dest, wfw311Marker), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func stageWfw311(dest, wine string) {
	config := object(loadJSON(filepath.Join(dest, wfw311Marker)), "config")
	value := func(key string) string {
		v, ok := config.Get(key)
		if !ok {
			panic(fmt.Errorf("no %q in %s", key, wfw311Marker))
		}
		return pyStr(v)
	}
	if wine == "" {
		wine = value("wine")
	}
	assets := value("assets")
	checkWfw311Assets(assets)
	p := newWfw311Prefix(dest, wine)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	info, err := os.Stat(inf)
	current := err == nil && p.nt4Timestamp() == strconv.FormatInt(info.ModTime().Unix(), 10)
	var applied []string
	if file := filepath.Join(dest, ".wfw311-registry-version"); isFile(file) {
		applied = pystr.Fields(readText(file))
	}
	if current && len(applied) == 2 && applied[0] == strconv.Itoa(wfw311Version) && applied[1] == p.nt4Timestamp() {
		p.wfw311Place(assets)
		return
	}
	fmt.Println("Updating the Windows for Workgroups 3.11 shell prefix")
	defer p.stop()
	if !current {
		p.runWith(runOpts{timeout: 900 * time.Second}, "wineboot", "-u")
		p.wait(120 * time.Second)
	}
	p.nt4Fonts(assets)
	p.wfw311Place(assets)
	p.wfw311Registrations(assets)
	p.deactivateTheme(false)
	p.wfw311Record(p.nt4Timestamp())
}

// MainWfw311 runs `w4w wfw311 create|stage ...`.
func MainWfw311(args []string) int {
	return mainNT("w4w wfw311", wfw311Description, wfw311Marker, "Windows for Workgroups 3.11", createWfw311, stageWfw311, args)
}
