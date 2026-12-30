package win2k

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/argparse"
	"win4wine/w4w/internal/exit"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
)

// `w4w nt4`: the prefix for Windows NT 4.0's shell. Its files have Windows
// 2000's places (C:\win2k), so that the Wine changes for Windows 2000's
// shell hold for it too (WIN4WINE_SHELL=win2k; WIN4WINE_SHELL_VERSION=nt4
// tells it apart). NT 4.0's shell is much smaller: Explorer, shell32.dll,
// comctl32.dll and comdlg32.dll, without Internet Explorer's browseui.dll,
// shdocvw.dll and shlwapi.dll, and its registrations and the new user's
// settings are the registry files of the CD (w4w extract-nt4).

const nt4Description = `Create or stage a dedicated 64-bit (WoW64) prefix for Windows NT 4.0's shell.

  w4w nt4 create ASSETS PREFIX [--home DIR] [--wine WINE]
  w4w nt4 stage PREFIX [--wine WINE]

ASSETS comes from w4w extract-nt4. As w4w win2k, with Windows NT 4.0's
Explorer and shell DLLs, applets and accessories.`

const (
	nt4Marker = "nt4-shell.json"
	// nt4Version: bump when registrations() below changes; stage applies it.
	nt4Version = 1
)

// The shell's DLLs: native in Explorer and in its rundll32.
var nt4Shell = []string{"shell32", "comctl32", "comdlg32"}

// Programs that use them too, as on NT 4.0.
var nt4Hosts = []string{"w2k-explorer.exe", "win2k-rundll32.exe", "taskmgr.exe", "winfile.exe", "progman.exe", "systray.exe", "winver.exe",
	"winmsd.exe", "regedt32.exe"}

// Those which Wine has none of, and what the shell loads by name.
var nt4Modules = []string{"linkinfo", "docprop", "plustab", "syncui", "synceng", "shscrap", "fontext", "t1instal", "moricons",
	"hticons", "pifmgr", "cards", "clb", "acledit", "ntctl3d", "mfc40", "mfc40u", "mfc42", "mfc42u", "msvcirt", "msvcrt40", "netui0", "netui1", "netui2",
	"netrap", "ulib", "ureg", "ntlanman", "syssetup", "printui", "ntprint", "indicdll", "skdll", "modemui", "serialui", "msgina"}

// Applets: those that work without Windows' own services and drivers.
var nt4Applets = []string{"access", "appwiz", "console", "desk", "inetcpl", "intl", "joy", "main", "mmsys", "sysdm", "timedate"}

var nt4Programs = []string{"calc.exe", "cdplayer.exe", "charmap.exe", "clipbrd.exe", "clock.exe", "cmd.exe", "freecell.exe",
	"mplay32.exe", "mspaint.exe", "notepad.exe", "packager.exe", "pbrush.exe", "progman.exe", "regedt32.exe", "sndrec32.exe",
	"sndvol32.exe", "sol.exe", "systray.exe", "taskman.exe", "taskmgr.exe", "winfile.exe", "winmine.exe", "winmsd.exe", "winver.exe", "write.exe"}

// place puts the shell's files where a Wine update may have put its own.
func (p *prefix) nt4Place(assets string) {
	drive := filepath.Join(p.path, "drive_c")
	win2k := filepath.Join(drive, "win2k")
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	put := func(source, target string) {
		if isFile(source) && !(isFile(target) && sameFile(source, target)) {
			mkdirs(filepath.Dir(target))
			place(source, target)
		}
	}
	put(assets+"/windows/explorer.exe", win2k+"/w2k-explorer.exe")
	put(assets+"/resources/user32.dll", win2k+"/res/user32-win2k.dll")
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
	for _, name := range append(append([]string{}, nt4Shell...), nt4Modules...) {
		put(assets+"/system32/"+name+".dll", p.system()+"/"+name+".dll")
	}
	for _, name := range nt4Applets {
		put(assets+"/cpl/"+name+".cpl", p.system()+"/"+name+".cpl")
	}
	for _, name := range nt4Programs {
		put(assets+"/system32/"+name, p.system()+"/"+name)
		// a 64-bit program starts that of the other folder
		put(assets+"/system32/"+name, drive+"/windows/system32/"+name)
	}
	// what Multimedia's Devices page lists
	put(assets+"/system32/mmdriver.inf", p.system()+"/mmdriver.inf")
	put(assets+"/windows/welcome.exe", drive+"/windows/welcome.exe")
	for _, g := range [][2]string{{"screensavers", "windows/syswow64"}, {"help", "windows/help"}, {"cursors", "windows/Cursors"},
		{"media", "windows/Media"}, {"bitmaps", "windows"}} {
		for _, source := range globAll(pypath.Join(assets, g[0])) {
			target := filepath.Join(drive, g[1], filepath.Base(source))
			if g[0] == "bitmaps" && isFile(target) {
				continue // the user may have drawn on it
			}
			put(source, target)
		}
	}
	for _, folder := range []string{"Windows NT", "Windows NT/Accessories", "Windows NT/Pinball"} {
		for _, source := range globAll(pypath.Join(assets, "program-files", folder)) {
			if isFile(source) {
				put(source, filepath.Join(drive, "Program Files", folder, filepath.Base(source)))
			}
		}
	}
}

// nt4Fonts seeds the CD's fonts, each once.
func (p *prefix) nt4Fonts(assets string) {
	record := filepath.Join(p.path, ".nt4-seeded-fonts")
	seeded := map[string]bool{}
	if isFile(record) {
		for _, name := range pystr.Fields(readText(record)) {
			seeded[name] = true
		}
	}
	var all []string
	for _, source := range globAll(pypath.Join(assets, "fonts")) {
		name := filepath.Base(source)
		target := filepath.Join(p.path, "drive_c/windows/Fonts", name)
		if name == "marlett.ttf" {
			// Wine has a Marlett of its own
			target = filepath.Join(filepath.Dir(target), "w2k-marlett.ttf")
		}
		if !seeded[name] && !isFile(target) {
			copyFile(source, target)
		}
		all = append(all, name)
	}
	writeFile(record, []byte(strings.Join(all, "\n")+"\n"))
}

// regFile collects registry values; import writes them at once.
type regFile struct{ b strings.Builder }

func regQuote(s string) string {
	return `"` + strings.ReplaceAll(strings.ReplaceAll(s, `\`, `\\`), `"`, `\"`) + `"`
}

func (r *regFile) key(key string) { r.b.WriteString("\r\n[" + key + "]\r\n") }
func (r *regFile) drop(key string) {
	r.b.WriteString("\r\n[-" + key + "]\r\n")
}

func (r *regFile) left(name string) {
	if name == ve {
		r.b.WriteString("@=")
	} else {
		r.b.WriteString(regQuote(name) + "=")
	}
}

func (r *regFile) sz(name, value string) {
	r.left(name)
	r.b.WriteString(regQuote(value) + "\r\n")
}

func (r *regFile) dword(name string, value uint32) {
	r.left(name)
	fmt.Fprintf(&r.b, "dword:%08x\r\n", value)
}

func (r *regFile) binary(name, kind string, data []byte) {
	r.left(name)
	parts := make([]string, len(data))
	for i, c := range data {
		parts[i] = fmt.Sprintf("%02x", c)
	}
	r.b.WriteString(kind + ":" + strings.Join(parts, ",") + "\r\n")
}

func (r *regFile) expand(name, value string) {
	r.binary(name, "hex(2)", append(textenc.UTF16LEBytes(value), 0, 0))
}

func (r *regFile) remove(name string) {
	r.left(name)
	r.b.WriteString("-\r\n")
}

// importText has the 32-bit regedit read TEXT, so that Software is the view
// of the 32-bit shell; both writes the 64-bit view too.
func (p *prefix) importText(text string, both bool) {
	file, err := os.CreateTemp(p.path, "tmp*.reg")
	must(err)
	defer os.Remove(file.Name())
	_, err = file.Write(textenc.UTF16Bytes("Windows Registry Editor Version 5.00\r\n" + text))
	must(err)
	must(file.Close())
	name := "Z:" + strings.ReplaceAll(file.Name(), "/", `\`)
	p.run(`C:\windows\syswow64\regedit.exe`, "/s", name)
	if both {
		p.run(`C:\windows\regedit.exe`, "/s", name)
	}
}

func (p *prefix) importAsset(assets, name string) {
	if path := pypath.Join(assets, name); isFile(path) {
		p.run(`C:\windows\syswow64\regedit.exe`, "/s", "Z:"+strings.ReplaceAll(path, "/", `\`))
	}
}

const (
	nt4Explorer = `Software\Microsoft\Windows\CurrentVersion\Explorer`
	nt4Profiles = `C:\windows\Profiles`
)

// nt4UserFolders and nt4CommonFolders: a profile's folders as setup makes
// them, and the values naming them.
var nt4UserFolders = [][2]string{{"AppData", "Application Data"}, {"Desktop", "Desktop"}, {"Favorites", "Favorites"}, {"NetHood", "NetHood"},
	{"PrintHood", "PrintHood"}, {"Programs", `Start Menu\Programs`}, {"Recent", "Recent"}, {"SendTo", "SendTo"},
	{"Start Menu", "Start Menu"}, {"Startup", `Start Menu\Programs\Startup`}, {"Templates", "Templates"},
	// not NT 4.0's own; today's programs ask for them
	{"Local AppData", `Local Settings\Application Data`}, {"Cache", `Local Settings\Temporary Internet Files`},
	{"Cookies", `Local Settings\Cookies`}, {"History", `Local Settings\History`}}
var nt4CommonFolders = [][2]string{{"Common Desktop", "Desktop"}, {"Common Programs", `Start Menu\Programs`}, {"Common Start Menu", "Start Menu"},
	{"Common Startup", `Start Menu\Programs\Startup`}, {"Common AppData", "Application Data"}, {"Common Documents", "Documents"},
	{"Common Templates", "Templates"}, {"Common Favorites", "Favorites"}, {"Common Administrative Tools", `Start Menu\Programs\Administrative Tools (Common)`}}

// nt4Layout makes the profiles in %SystemRoot%\Profiles, as NT 4.0 does, and
// moves there what Wine made in C:\users.
func (p *prefix) nt4Layout(r *regFile) {
	user := winerun.LoginName()
	drive := filepath.Join(p.path, "drive_c")
	profiles := filepath.Join(drive, "windows/Profiles")
	make := func(root string, folders [][2]string) {
		for _, f := range folders {
			path := pypath.Join(root, strings.ReplaceAll(f[1], `\`, "/"))
			mkdirs(path)
			switch f[1] {
			case "Application Data", "NetHood", "PrintHood", "Recent", "SendTo", "Templates":
				setDOSAttrib(path, hidden)
			}
		}
	}
	for _, name := range []string{user, "Default User"} {
		make(filepath.Join(profiles, name), nt4UserFolders)
		mkdirs(filepath.Join(profiles, name, "Local Settings/Temp"))
		setDOSAttrib(filepath.Join(profiles, name, "Local Settings"), hidden)
		mkdirs(filepath.Join(profiles, name, "Personal"))
	}
	all := filepath.Join(profiles, "All Users")
	make(all, nt4CommonFolders)
	retireTree(filepath.Join(drive, "users"), profiles, all)
	retire(filepath.Join(drive, "ProgramData"), filepath.Join(all, "Application Data"))

	base := nt4Profiles + `\` + user
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\User Shell Folders`)
	for _, f := range nt4UserFolders {
		r.expand(f[0], `%USERPROFILE%\`+f[1])
	}
	stale := []string{"My Music", "My Videos", "My Pictures", "Administrative Tools", "{374DE290-123F-4565-9164-39C4925E467B}",
		"{4C5C32FF-BB9D-43B0-B5B4-2D72E54EAAA4}", "{56784854-C6CB-462B-8169-88E350ACB882}", "{7D1D3A04-DEBB-4115-95CF-2F29DA2920DA}",
		"{A520A1A4-1780-4FF6-BD18-167343C5AF16}", "{BFB9D5E0-C6A9-404C-B2B2-AE6DB6AF4968}"}
	for _, name := range stale {
		r.remove(name)
	}
	r.key(`HKEY_CURRENT_USER\` + nt4Explorer + `\Shell Folders`)
	for _, f := range nt4UserFolders {
		r.sz(f[0], base+`\`+f[1])
	}
	for _, name := range stale {
		r.remove(name)
	}
	r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\User Shell Folders`)
	for _, f := range nt4CommonFolders {
		r.expand(f[0], `%SystemRoot%\Profiles\All Users\`+f[1])
	}
	for _, name := range []string{"CommonMusic", "CommonPictures", "CommonVideo"} {
		r.remove(name)
	}
	r.key(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Shell Folders`)
	for _, f := range nt4CommonFolders {
		r.sz(f[0], nt4Profiles+`\All Users\`+f[1])
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\ProfileList`)
	r.expand("ProfilesDirectory", `%SystemRoot%\Profiles`)
	r.sz("AllUsersProfile", "All Users")
	r.sz("DefaultUserProfile", "Default User")
	r.remove("Public")
	r.remove("ProgramData")
	r.key(`HKEY_CURRENT_USER\Environment`)
	r.expand("TEMP", `%USERPROFILE%\Local Settings\Temp`)
	r.expand("TMP", `%USERPROFILE%\Local Settings\Temp`)
	r.key(`HKEY_CURRENT_USER\Volatile Environment`)
	r.sz("USERPROFILE", base)
	r.sz("APPDATA", base+`\Application Data`)
	r.sz("ALLUSERSPROFILE", nt4Profiles+`\All Users`)
	r.sz("HOMEDRIVE", "C:")
	r.sz("HOMEPATH", `\`)
	r.remove("LOCALAPPDATA")
}

// nt4Registrations is what a Wine update of the prefix rewrites.
func (p *prefix) nt4Registrations(assets string) {
	r := &regFile{}
	p.nt4Layout(r)
	overrides := `HKEY_CURRENT_USER\Software\Wine\DllOverrides`
	r.key(overrides)
	for _, name := range nt4Shell {
		r.sz(name, "builtin")
	}
	for _, name := range nt4Modules {
		r.sz(name, "native,builtin")
	}
	for _, name := range nt4Applets {
		r.sz(name+".cpl", "native")
	}
	for _, name := range nt4Programs {
		r.sz(name, "native,builtin")
	}
	for _, host := range nt4Hosts {
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host)
		r.sz("Version", "nt40")
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + host + `\DllOverrides`)
		for _, name := range nt4Shell {
			r.sz(name, "native")
		}
	}
	for _, program := range []string{"cmd.exe"} {
		r.key(`HKEY_CURRENT_USER\Software\Wine\AppDefaults\` + program)
		r.sz("Version", "nt40")
	}
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`)
	r.sz("Shell", "w2k-explorer.exe")
	// (as in registrations(): the applet launcher reads it)
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Setup`)
	r.remove("SharedDir")
	r.key(`HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\Run`)
	r.sz("SystemTray", "SysTray.Exe")
	// Wine's own desktop items
	for _, id := range []string{"{9D20AAE8-0625-44B0-9CA7-71889C2254D9}", "{450D8FBA-AD25-11D0-98A8-0800361B1103}", "{871C5380-42A0-1069-A2EA-08002B30309D}"} {
		r.drop(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\Desktop\NameSpace\` + id)
	}
	bin := `HKEY_LOCAL_MACHINE\` + nt4Explorer + `\BitBucket`
	r.key(bin)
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
	p.run(`C:\windows\regedit.exe`, "/s", "Z:"+strings.ReplaceAll(pypath.Join(assets, "mapping.reg"), "/", `\`))

	r = &regFile{}
	// Dial-Up Networking, which needs Windows' remote access service
	r.drop(`HKEY_LOCAL_MACHINE\` + nt4Explorer + `\MyComputer\NameSpace\{a4d92740-67cd-11cf-96f2-00aa00a11dd9}`)
	for _, v := range [][2]string{{"open", ""}, {"explore", "/e,"}} {
		r.key(`HKEY_CLASSES_ROOT\Folder\shell\` + v[0] + `\command`)
		r.sz(ve, `C:\win2k\w2k-explorer.exe `+v[1]+`"%1"`)
	}
	for _, extension := range []string{".exe", ".com"} {
		r.key(`HKEY_CLASSES_ROOT\` + extension)
		r.sz(ve, "exefile")
	}
	p.importText(r.b.String(), false)
	p.nt4Shortcuts()
}

// nt4Links is setup's Start menu (syssetup.inf and the optional
// components' INFs): All is the common profile's, else the user's.
var nt4Links = []struct {
	All                             bool
	Folder, Name, Target, Icon, Arg string
	Index                           int32
}{
	{false, `Start Menu\Programs`, "Command Prompt", `C:\windows\system32\cmd.exe`, `%SystemRoot%\system32\progman.exe`, "", 10},
	{false, `Start Menu\Programs`, "Windows NT Explorer", `C:\win2k\w2k-explorer.exe`, "", "/e", 1},
	{false, `Start Menu\Programs\Accessories`, "Notepad", `C:\windows\system32\notepad.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "Calculator", `C:\windows\system32\calc.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "Character Map", `C:\windows\system32\charmap.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "Clock", `C:\windows\system32\clock.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "Object Packager", `C:\windows\system32\packager.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "Paint", `C:\windows\system32\mspaint.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories`, "WordPad", `C:\Program Files\Windows NT\Accessories\wordpad.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Games`, "Freecell", `C:\windows\system32\freecell.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Games`, "Minesweeper", `C:\windows\system32\winmine.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Games`, "Pinball", `C:\Program Files\Windows NT\Pinball\pinball.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Games`, "Solitaire", `C:\windows\system32\sol.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Multimedia`, "CD Player", `C:\windows\system32\cdplayer.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Multimedia`, "Media Player", `C:\windows\system32\mplay32.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Multimedia`, "Sound Recorder", `C:\windows\system32\sndrec32.exe`, "", "", 0},
	{false, `Start Menu\Programs\Accessories\Multimedia`, "Volume Control", `C:\windows\system32\sndvol32.exe`, "", "", 0},
	// (User Manager, Event Viewer, Performance Monitor, Backup and Disk Administrator need
	// Windows' own services and counters)
	{true, `Start Menu\Programs\Administrative Tools (Common)`, "Windows NT Diagnostics", `C:\windows\system32\winmsd.exe`, "", "", 0},
}

// nt4Shortcuts makes each of nt4Links once.
func (p *prefix) nt4Shortcuts() {
	profiles := filepath.Join(p.path, "drive_c/windows/Profiles")
	record := filepath.Join(p.path, ".nt4-seeded-shortcuts")
	seeded := map[string]bool{}
	if isFile(record) {
		for _, line := range pystr.SplitLines(readText(record)) {
			seeded[line] = true
		}
	}
	var lines []string
	for _, l := range nt4Links {
		owner := winerun.LoginName()
		if l.All {
			owner = "All Users"
		}
		key := l.Folder + `\` + l.Name
		lines = append(lines, key)
		file := pypath.Join(profiles, owner, strings.ReplaceAll(key, `\`, "/")+".lnk")
		// (a 32-bit program's system32 is syswow64)
		local := filepath.Join(p.path, "drive_c", strings.ReplaceAll(strings.Replace(l.Target[3:], "system32", "syswow64", 1), `\`, "/"))
		if seeded[key] || isFile(file) || !isFile(local) {
			continue
		}
		mkdirs(filepath.Dir(file))
		workdir := ""
		if i := strings.LastIndex(l.Target, `\`); l.Arg == "" {
			workdir = l.Target[:i]
		}
		icon := l.Icon
		if icon == "" && l.Index != 0 {
			icon = l.Target
		}
		writeFile(file, shortcutBytes(shortcutDef{Target: l.Target, Args: l.Arg, Workdir: workdir, Icon: icon, IconIndex: l.Index}, "", false))
	}
	writeFile(record, []byte(strings.Join(lines, "\n")+"\n"))
}

// nt4Appearance is a new user's settings: NT 4.0's, with the metrics that
// user32 uses where its registry has none.
func (p *prefix) nt4Appearance(assets, home string) {
	p.importAsset(assets, "user.reg")
	p.importAsset(assets, "schemes.reg")
	r := &regFile{}
	metrics := `HKEY_CURRENT_USER\Control Panel\Desktop\WindowMetrics`
	r.key(metrics)
	for _, m := range [][2]string{{"BorderWidth", "-15"}, {"CaptionWidth", "-270"}, {"CaptionHeight", "-270"}, {"SmCaptionWidth", "-225"},
		{"SmCaptionHeight", "-225"}, {"MenuWidth", "-270"}, {"MenuHeight", "-270"}, {"ScrollWidth", "-240"}, {"ScrollHeight", "-240"},
		{"IconSpacing", "-1125"}, {"IconVerticalSpacing", "-1125"}, {"Shell Icon BPP", "16"}, {"Shell Icon Size", "32"}} {
		r.sz(m[0], m[1])
	}
	for _, f := range []struct {
		name   string
		weight int32
	}{{"CaptionFont", 700}, {"SmCaptionFont", 700}, {"MenuFont", 400}, {"StatusFont", 400}, {"MessageFont", 400}, {"IconFont", 400}} {
		r.binary(f.name, "hex", fromhex(logfont(-11, f.weight, "MS Sans Serif")))
	}
	desktop := `HKEY_CURRENT_USER\Control Panel\Desktop`
	r.key(desktop)
	r.dword("LogPixels", 96)
	r.sz("Wallpaper", "")
	r.sz("FontSmoothing", "0")
	// No effects: no gradients, no flat or fading menus, underlined menu keys.
	r.binary("UserPreferencesMask", "hex", []byte{0x20, 0, 0, 0})
	// Colours that NT 4.0 has no names for, but Wine reads
	r.key(`HKEY_CURRENT_USER\Control Panel\Colors`)
	r.sz("GradientActiveTitle", "0 0 128")
	r.sz("GradientInactiveTitle", "128 128 128")
	r.sz("ButtonAlternateFace", "192 192 192")
	r.sz("HotTrackingColor", "0 0 128")
	r.sz("MenuHilight", "0 0 128")
	r.sz("MenuBar", "192 192 192")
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

func (p *prefix) nt4Record(current string) {
	replaceText(filepath.Join(p.path, ".nt4-registry-version"), fmt.Sprintf("%d %s\n", nt4Version, current))
}

func (p *prefix) nt4Timestamp() string {
	if file := filepath.Join(p.path, ".update-timestamp"); isFile(file) {
		return pystr.Strip(readText(file))
	}
	return ""
}

func newNT4Prefix(path, wine string) *prefix {
	p := newPrefix(path, wine, "en")
	p.env = winerun.Env(p.env, "WIN4WINE_SHELL_VERSION=nt4")
	return p
}

func checkNT4Assets(assets string) {
	for _, name := range []string{"windows/explorer.exe", "system32/shell32.dll", "system32/comctl32.dll", "system32/comdlg32.dll", "machine.reg", "mapping.reg", "user.reg"} {
		if !isFile(pypath.Join(assets, name)) {
			panic(exit.Fail("Missing %s in %s: extract again with w4w extract-nt4", name, assets))
		}
	}
}

func createNT4(assets, dest, home, wine string) {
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
	checkNT4Assets(assets)
	p := newNT4Prefix(dest, wine)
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
		p.nt4Place(assets)
		p.nt4Registrations(assets)
		p.deactivateTheme(true)
		p.nt4Appearance(assets, home)
	}()
	p.nt4Record(p.nt4Timestamp())
	config := pyjson.NewObject("assets", assets, "home", home, "wine", p.wine, "lang", "en")
	writeFile(filepath.Join(dest, nt4Marker), []byte(pyjson.DumpsIndent(config, 2)+"\n"))
	fmt.Printf("Prefix ready: %s\n", dest)
}

func stageNT4(dest, wine string) {
	config := object(loadJSON(filepath.Join(dest, nt4Marker)), "config")
	value := func(key string) string {
		v, ok := config.Get(key)
		if !ok {
			panic(fmt.Errorf("no %q in %s", key, nt4Marker))
		}
		return pyStr(v)
	}
	if wine == "" {
		wine = value("wine")
	}
	assets := value("assets")
	checkNT4Assets(assets)
	p := newNT4Prefix(dest, wine)
	inf := filepath.Join(filepath.Dir(filepath.Dir(p.wine)), "share/wine/wine.inf")
	info, err := os.Stat(inf)
	current := err == nil && p.nt4Timestamp() == strconv.FormatInt(info.ModTime().Unix(), 10)
	var applied []string
	if file := filepath.Join(dest, ".nt4-registry-version"); isFile(file) {
		applied = pystr.Fields(readText(file))
	}
	if current && len(applied) == 2 && applied[0] == strconv.Itoa(nt4Version) && applied[1] == p.nt4Timestamp() {
		p.nt4Place(assets)
		return
	}
	fmt.Println("Updating the Windows NT 4.0 shell prefix")
	defer p.stop()
	if !current {
		p.runWith(runOpts{timeout: 900 * time.Second}, "wineboot", "-u")
		p.wait(120 * time.Second)
	}
	p.nt4Fonts(assets)
	p.nt4Place(assets)
	p.nt4Registrations(assets)
	p.deactivateTheme(false)
	p.nt4Record(p.nt4Timestamp())
}

// MainNT4 runs `w4w nt4 create|stage ...`.
func MainNT4(args []string) int {
	return mainNT("w4w nt4", nt4Description, nt4Marker, "Windows NT 4.0", createNT4, stageNT4, args)
}

func mainNT(command, description, marker, name string, create func(assets, dest, home, wine string), stage func(dest, wine string), args []string) int {
	parser := argparse.New(command, description)
	commands := parser.Subparsers("command", true)
	home, _ := os.UserHomeDir()
	wine, ok := os.LookupEnv("WINE")
	if !ok {
		wine = "wine"
	}
	c := commands.AddParser("create", "")
	c.Positional("assets", argparse.Arg{})
	c.Positional("prefix", argparse.Arg{})
	c.Option(argparse.Arg{Default: home}, "--home")
	c.Option(argparse.Arg{Default: wine}, "--wine")
	c = commands.AddParser("stage", "")
	c.Positional("prefix", argparse.Arg{})
	c.Option(argparse.Arg{}, "--wine")
	ns, failure := parser.Parse(args)
	if failure != nil {
		return failure.Code
	}
	if ns.String("command") == "create" {
		create(pypath.Clean(ns.String("assets")), pypath.Clean(ns.String("prefix")), pypath.Clean(ns.String("home")), ns.String("wine"))
		return 0
	}
	path, err := pypath.ResolveStrict(pypath.Clean(ns.String("prefix")))
	must(err)
	if !isFile(filepath.Join(path, marker)) {
		return exit.Report("", exit.Fail("Not a %s shell prefix", name))
	}
	stage(path, ns.String("wine"))
	return 0
}
