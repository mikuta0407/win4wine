package win7

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
	"time"

	"win4wine/w4w/internal/files"
	"win4wine/w4w/internal/jsonfile"
	"win4wine/w4w/internal/number"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
)

func uiLanguage(assets string) string {
	return jsonfile.String(jsonfile.Read(filepath.Join(assets, "media.json")), "ui_language")
}

func sha256Hex(data []byte) string {
	sum := sha256.Sum256(data)
	return hex.EncodeToString(sum[:])
}

func readFile(path string) []byte {
	data, err := os.ReadFile(path)
	shellprefix.Must(err)
	return data
}

// stem is Path(path).stem.
func stem(path string) string {
	name := filepath.Base(path)
	return strings.TrimSuffix(name, filepath.Ext(name))
}

// attrib runs Wine's attrib with FLAG on PATH, check=False.
func (p *prefix) attrib(flag, path string) { p.Try("attrib", flag, path) }

// markSystem marks the folder at PATH (a Windows path) a system folder and
// its desktop.ini hidden and system.
func (p *prefix) markSystem(path string) {
	p.attrib("+s", path)
	p.attrib("+h", path+`\desktop.ini`)
	p.attrib("+s", path+`\desktop.ini`)
}

// systemIcons places Windows 7's user32.dll, read only for its icons.
func systemIcons(dest, assets string) {
	source, target := filepath.Join(assets, "cursors/user32.dll"), filepath.Join(dest, "drive_c/w7/res/user32-w7.dll")
	if files.IsFile(source) && !files.IsFile(target) {
		shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
		files.Copy(source, target)
	}
}

// notepadStrings places Windows 7's notepad.exe.mui, read only for the text file's type names.
func notepadStrings(dest, assets string) {
	langDir := jsonfile.StringOr(jsonfile.Read(filepath.Join(assets, "media.json")), "ui_language", "")
	source, target := filepath.Join(assets, "res", langDir, "notepad.exe.mui"), filepath.Join(dest, "drive_c/w7/res/notepad.exe.mui")
	if langDir != "" && files.IsFile(source) && !files.IsFile(target) {
		shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
		files.Copy(source, target)
	}
}

// Windows 7's desktop.ini of the user's Documents and Libraries folders.
var profileINI = map[string]string{
	"Documents": "[.ShellClassInfo]\r\nLocalizedResourceName=@%SystemRoot%\\system32\\shell32.dll,-21770\r\n" +
		"IconResource=%SystemRoot%\\system32\\imageres.dll,-112\r\nIconFile=%SystemRoot%\\system32\\shell32.dll\r\n" +
		"IconIndex=-235\r\n",
	"AppData/Roaming/Microsoft/Windows/Libraries": "\r\n[.ShellClassInfo]\r\n\r\n[LocalizedFileNames]\r\n" +
		"Documents.library-ms=@@%SystemRoot%\\system32\\shell32.dll,-34575\r\n" +
		"Pictures.library-ms=@@%SystemRoot%\\system32\\shell32.dll,-34595\r\n" +
		"Videos.library-ms=@@%SystemRoot%\\system32\\shell32.dll,-34620\r\n" +
		"Music.library-ms=@@%SystemRoot%\\system32\\shell32.dll,-34584\r\n",
}
var profileFolders = []string{"Documents", "Desktop", "Favorites", "Links", "Contacts", "Saved Games", "Searches", "Videos",
	"Music", "Pictures", "AppData/Roaming/Microsoft/Windows/Libraries"}

func writeINI(path, text string) {
	shellprefix.Must(os.WriteFile(path, append([]byte{0xff, 0xfe}, textenc.UTF16LEBytes(text)...), 0o666))
}

// profileFolders gives the user's folders and libraries their localized names.
func profileFoldersINI(p *prefix, user string) {
	home := filepath.Join(p.Path, "drive_c/users", user)
	for _, name := range profileFolders {
		folder := filepath.Join(home, name)
		if !files.IsDir(folder) || files.IsSymlink(folder) {
			continue
		}
		ini := filepath.Join(folder, "desktop.ini")
		if text, ok := profileINI[name]; ok && !files.Exists(ini) {
			writeINI(ini, text)
			path := shellprefix.WindowsC(ini, p.driveC())
			p.attrib("+h", path)
			p.attrib("+s", path)
		}
		if files.Exists(ini) {
			p.attrib("+s", shellprefix.WindowsC(folder, p.driveC()))
		}
	}
}

// Windows 7's desktop.ini of the Links folder.
const linksINI = "[.ShellClassInfo]\r\nLocalizedResourceName=@%SystemRoot%\\system32\\shell32.dll,-21810\r\n" +
	"IconResource=%SystemRoot%\\system32\\imageres.dll,-185\r\nDefaultDropEffect=4\r\n" +
	"[LocalizedFileNames]\r\nRecentPlaces.lnk=@shell32.dll,-37217\r\nDesktop.lnk=@shell32.dll,-21769\r\n" +
	"Downloads.lnk=@shell32.dll,-21798\r\n"

// userProfile is what Windows 7 gives a new user (user-profile.exe).
func userProfile(p *prefix, user string) {
	tool := filepath.Join(winerun.Root(), ".local/bridge/user-profile.exe")
	folder := filepath.Join(p.Path, "drive_c/users", user, "Links")
	if !files.IsFile(tool) {
		fmt.Printf("Skipping the libraries and Favorites links: missing %s (run bridge-wm/build.sh)\n", tool)
		return
	}
	homeINI := filepath.Join(p.Path, "dosdevices/h:/desktop.ini")
	hadINI := files.Exists(homeINI)
	p.Try(tool)
	if !hadINI && files.IsFile(homeINI) {
		shellprefix.Must(os.Remove(homeINI))
	}
	if !files.IsDir(folder) || files.IsSymlink(folder) {
		return
	}
	ini := filepath.Join(folder, "desktop.ini")
	if files.Exists(ini) && strings.Contains(string(readFile(ini)), "L\x00o\x00c\x00a\x00l\x00i\x00z\x00e\x00d\x00F\x00i\x00l\x00e") {
		return
	}
	if files.Exists(ini) {
		shellprefix.Must(os.Remove(ini))
	}
	writeINI(ini, linksINI)
	path := shellprefix.WindowsC(ini, p.driveC())
	p.attrib("+h", path)
	p.attrib("+s", path)
	p.attrib("+s", shellprefix.WindowsC(folder, p.driveC()))
}

// startMenu gives the Start menu folders their Windows 7 names (desktop.ini).
func startMenu(p *prefix, assets, user string) {
	roots := []string{"ProgramData", "users/" + user + "/AppData/Roaming"}
	base := filepath.Join(assets, "startmenu")
	for _, source := range shellprefix.RGlob(base, "desktop.ini") {
		folder := shellprefix.Relative(filepath.Dir(source), base)
		for _, root := range roots {
			target := filepath.Join(p.Path, "drive_c", root, "Microsoft/Windows")
			target = files.Find(target, folder)
			if !files.IsDir(target) || files.Exists(filepath.Join(target, "desktop.ini")) {
				continue
			}
			files.Copy(source, filepath.Join(target, "desktop.ini"))
			p.markSystem(shellprefix.WindowsC(target, p.driveC()))
		}
	}
}

// explorerLink is Windows Explorer's Start menu item (apps/shortcuts.json).
const explorerLink = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs\Accessories\Windows Explorer.lnk`

// taskbarPins pins Windows Explorer to the taskbar at the next logon, once.
// Windows 7 pins it at a user's first logon (with Internet Explorer and
// Windows Media Player, which the prefix does not have); w4w's helper runs
// the item's "Pin to Taskbar" verb from RunOnce, once the shell is up.
func taskbarPins(p *prefix) {
	markerPath := filepath.Join(p.Path, ".w7-taskbar-pins")
	helper := filepath.Join(winerun.Root(), ".local/bridge/taskbar-pin.exe")
	if files.Exists(markerPath) || !files.IsFile(cPath(p, explorerLink)) {
		return
	}
	if !files.IsFile(helper) {
		fmt.Printf("Skipping the taskbar's Windows Explorer pin: missing %s (run bridge-wm/build.sh)\n", helper)
		return
	}
	p.place(helper, filepath.Join(p.Path, "drive_c/w7/taskbar-pin.exe"))
	func() {
		defer p.stop()
		p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\RunOnce`, "win4wine taskbar pins",
			`C:\w7\taskbar-pin.exe "`+explorerLink+`"`)
	}()
	shellprefix.WriteText(markerPath, "1\n")
}

// quickLaunch copies the default user's Quick Launch items, once.
func quickLaunch(p *prefix, assets, user string) {
	source := filepath.Join(assets, "quicklaunch")
	markerPath := filepath.Join(p.Path, ".w7-quick-launch")
	if files.Exists(markerPath) || !files.IsDir(source) {
		return
	}
	folder := filepath.Join(p.Path, "drive_c/users", user, "AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")
	shellprefix.Must(os.MkdirAll(folder, 0o777))
	items := files.List(source)
	files.Sort(items)
	for _, item := range items {
		if !files.Exists(filepath.Join(folder, filepath.Base(item))) {
			files.Copy(item, filepath.Join(folder, filepath.Base(item)))
		}
	}
	if files.IsFile(filepath.Join(folder, "desktop.ini")) {
		p.markSystem(shellprefix.WindowsC(folder, p.driveC()))
	}
	shellprefix.WriteText(markerPath, "1\n")
}

// markFolders marks the profile's and the Start menu's folders that have a
// desktop.ini as system folders again.
func markFolders(p *prefix, user string) {
	profileFoldersINI(p, user)
	for _, root := range []string{"ProgramData", "users/" + user + "/AppData/Roaming"} {
		menu := filepath.Join(p.Path, "drive_c", root, "Microsoft/Windows/Start Menu")
		if !files.IsDir(menu) {
			continue
		}
		for _, ini := range shellprefix.RGlob(menu, "desktop.ini") {
			p.attrib("+s", shellprefix.WindowsC(filepath.Dir(ini), p.driveC()))
		}
	}
}

// systemFiles places Windows 7's files that have no Wine counterpart and
// imports their registrations once per registry-FOLDER.reg.
func systemFiles(p *prefix, assets, folder, title string) {
	source := filepath.Join(assets, folder)
	registry := filepath.Join(assets, "registry-"+folder+".reg")
	if !files.IsDir(source) || !files.IsFile(registry) {
		return
	}
	ui := uiLanguage(assets)
	paths := files.List(source)
	files.Sort(paths)
	for _, path := range paths {
		if files.IsFile(path) {
			p.place(path, filepath.Join(p.system(), filepath.Base(path)))
		}
	}
	for _, path := range files.Glob(source, ui+"/*.mui") {
		p.place(path, filepath.Join(p.system(), ui, filepath.Base(path)))
	}
	markerPath := filepath.Join(p.Path, ".w7-"+folder)
	digest := sha256Hex(readFile(registry))
	if files.IsFile(markerPath) && strings.TrimSpace(shellprefix.ReadText(markerPath)) == digest {
		return
	}
	fmt.Printf("Registering %s\n", title)
	func() {
		defer p.stop()
		p.timed(600, "regedit", "/s", windowsPath(registry))
		p.wait()
	}()
	shellprefix.WriteText(markerPath, digest+"\n")
}

// systemFilesWow64 places FOLDER's 32-bit files (FOLDER/wow64) in syswow64 and
// registers them in the registry's 32-bit view.
func systemFilesWow64(p *prefix, assets, folder, title string) {
	source := filepath.Join(assets, folder, "wow64")
	registry := filepath.Join(assets, "registry-"+folder+"-wow64.reg")
	if !files.IsDir(source) || !files.IsFile(registry) {
		return
	}
	ui, target := uiLanguage(assets), filepath.Join(p.Path, "drive_c/windows/syswow64")
	paths := files.List(source)
	files.Sort(paths)
	for _, path := range paths {
		if files.IsFile(path) {
			p.place(path, filepath.Join(target, filepath.Base(path)))
		}
	}
	for _, path := range files.Glob(source, ui+"/*.mui") {
		p.place(path, filepath.Join(target, ui, filepath.Base(path)))
	}
	markerPath := filepath.Join(p.Path, ".w7-"+folder+"-wow64")
	digest := sha256Hex(readFile(registry))
	if files.IsFile(markerPath) && strings.TrimSpace(shellprefix.ReadText(markerPath)) == digest {
		return
	}
	fmt.Printf("Registering %s\n", title)
	func() {
		defer p.stop()
		p.timed(600, `C:\windows\syswow64\regedit.exe`, "/s", windowsPath(registry))
		p.wait()
	}()
	shellprefix.WriteText(markerPath, digest+"\n")
}

func devices(p *prefix, assets string) {
	if files.IsDir(filepath.Join(assets, "devices")) {
		shellprefix.Must(os.MkdirAll(filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/DeviceMetadataStore"), 0o777))
	}
	systemFiles(p, assets, "devices", "Devices and Printers")
}

func tray(p *prefix, assets string) {
	systemFiles(p, assets, "tray", "the notification area's system icons")
	if files.IsDir(filepath.Join(assets, "tray")) {
		if v, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"),
			`Software\\Wine\\AppDefaults\\SndVol.exe`)["Version"]; !ok || v != `"win7"` {
			defer p.stop()
			p.reg(`HKCU\Software\Wine\AppDefaults\SndVol.exe`, "Version", "win7")
		}
	}
}

func sounds(p *prefix, assets string) {
	source, registry := filepath.Join(assets, "media"), filepath.Join(assets, "registry-sounds.reg")
	if !files.IsDir(source) || !files.IsFile(registry) {
		return
	}
	media := filepath.Join(p.Path, "drive_c/windows/Media")
	for _, path := range shellprefix.RGlob(source, "*") {
		if files.IsFile(path) {
			p.place(path, filepath.Join(media, shellprefix.Relative(path, source)))
		}
	}
	markerPath := filepath.Join(p.Path, ".w7-sounds")
	done, have := "", false
	if data, err := os.ReadFile(markerPath); err == nil {
		done, have = strings.TrimSpace(textenc.Universal(shellprefix.StrictUTF8(data))), true
	}
	if have && done == "2" {
		return
	}
	if done != "" {
		if repair, ok := soundsOnD(filepath.Join(p.Path, "user.reg")); ok {
			fmt.Println("Moving the sound scheme to drive C:")
			fixed := filepath.Join(p.Path, "drive_c/windows/temp/w7-sounds.reg")
			shellprefix.Must(os.MkdirAll(filepath.Dir(fixed), 0o777))
			shellprefix.Must(textenc.WriteUTF16(fixed, repair))
			func() {
				defer p.stop()
				p.timed(600, "regedit", "/s", windowsPath(fixed))
				p.wait()
			}()
			_ = os.Remove(fixed)
		}
		shellprefix.WriteText(markerPath, "2\n")
		return
	}
	fmt.Println("Setting up the sound scheme")
	func() {
		defer p.stop()
		p.timed(600, "regedit", "/s", windowsPath(registry))
		p.wait()
	}()
	shellprefix.WriteText(markerPath, "2\n")
}

func pointerSchemes(p *prefix, assets string) {
	source, registry := filepath.Join(assets, "cursors"), filepath.Join(assets, "registry-cursors.reg")
	if !files.IsFile(registry) {
		return
	}
	windows := filepath.Join(p.Path, "drive_c/windows")
	cursors := filepath.Join(windows, "Cursors")
	for _, path := range files.List(windows) {
		if strings.ToLower(filepath.Base(path)) == "cursors" && files.IsDir(path) {
			cursors = path
			break
		}
	}
	paths := files.List(source)
	files.Sort(paths)
	for _, path := range paths {
		suffix := strings.ToLower(filepath.Ext(path))
		if (suffix == ".cur" || suffix == ".ani") && !files.Exists(filepath.Join(cursors, filepath.Base(path))) {
			p.place(path, filepath.Join(cursors, filepath.Base(path)))
		}
	}
	if len(shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`Software\\Microsoft\\Windows\\CurrentVersion\\Control Panel\\Cursors\\Schemes`)) > 0 {
		return
	}
	fmt.Println("Setting up the mouse pointer schemes")
	defer p.stop()
	p.timed(600, "regedit", "/s", windowsPath(registry))
	p.wait()
}

var soundOnD = regexp.MustCompile(`^(@|"[^"]*")="@?D:\\\\Windows\\\\`)

// soundsOnD is the .reg text that moves the sounds of the prefix's schemes
// from "D:\Windows\" to "C:\Windows\"; false if none is on D:.
func soundsOnD(path string) (string, bool) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", false
	}
	var out []string
	key := ""
	for _, line := range textenc.Lines(textenc.UTF8Replace(data)) {
		if strings.HasPrefix(line, "[") {
			key = ""
			if strings.HasPrefix(line, `[AppEvents\\`) {
				end := strings.LastIndex(line, "]")
				if end < 0 {
					panic(fmt.Errorf("no ] in %q", line))
				}
				key = strings.ReplaceAll(line[1:end], `\\`, `\`)
			}
		} else if key != "" && isASCII(line) && soundOnD.MatchString(line) {
			out = append(out, "", `[HKEY_CURRENT_USER\`+key+"]", moveToC(line))
		}
	}
	if len(out) == 0 {
		return "", false
	}
	return strings.Join(append([]string{"Windows Registry Editor Version 5.00"}, out...), "\n") + "\n", true
}

func isASCII(s string) bool {
	for i := 0; i < len(s); i++ {
		if s[i] >= 0x80 {
			return false
		}
	}
	return true
}

// moveToC is re.sub(r'(?<=")(@?)D:\\\\Windows\\\\', r'\1C:\\\\Windows\\\\', line).
func moveToC(line string) string {
	const from, to = `D:\\Windows\\`, `C:\\Windows\\`
	var b strings.Builder
	i := 0
	for i < len(line) {
		if i > 0 && line[i-1] == '"' {
			if strings.HasPrefix(line[i:], "@"+from) {
				b.WriteString("@" + to)
				i += 1 + len(from)
				continue
			}
			if strings.HasPrefix(line[i:], from) {
				b.WriteString(to)
				i += len(from)
				continue
			}
		}
		b.WriteByte(line[i])
		i++
	}
	return b.String()
}

// Windows 7's default power plans and the battery meter's flyout key.
var defaultPlans = []string{"381b4222-f694-41f0-9685-ff5bb260df2e", "8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c",
	"a1841308-3541-4fab-bc81-f71556f20b4a"}

const flyoutKey = `Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\SysTray\\BattMeter\\Flyout`
const fontsKey = `Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts`
const internetOptionsKey = `HKCR\CLSID\{A3DD4F92-658A-410F-84FD-6FBBBEF2FFFE}`
const cardspaceKey = `HKCR\CLSID\{78CB147A-98EA-4AA6-B0DF-C8681F69341C}`

func edition(assets string) any {
	if !files.IsFile(filepath.Join(assets, "media.json")) {
		return nil
	}
	return jsonfile.Read(filepath.Join(assets, "media.json"))["edition"]
}

// accessoryLicenses: the license values without which Sticky Notes and
// Snipping Tool end at once.
var accessoryLicenses = []string{"StickyNotesLicensing-Enabled", "SnippingToolLicensing-Enabled"}

func licenses(p *prefix, assets string) {
	if !files.IsFile(filepath.Join(assets, "apps/accessories.json")) {
		return
	}
	values := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), `Software\\Wine\\LicenseInformation`)
	for _, name := range accessoryLicenses {
		if _, ok := values[name]; !ok {
			func() {
				defer p.stop()
				p.regDword(`HKLM\Software\Wine\LicenseInformation`, name, 1)
			}()
		}
	}
}

func settingsDialogs(p *prefix, assets string) {
	systemFiles(p, assets, "settings", "the settings dialogs")
	systemFilesWow64(p, assets, "settings", "the settings dialogs' 32-bit parts")
	userReg, systemReg := filepath.Join(p.Path, "user.reg"), filepath.Join(p.Path, "system.reg")
	if files.IsFile(filepath.Join(assets, "settings/desk.cpl")) {
		if v, ok := shellprefix.RegistryValues(userReg, `Software\\Wine\\DllOverrides`)["desk.cpl"]; !ok || v != `"native"` {
			func() {
				defer p.stop()
				p.reg(`HKCU\Software\Wine\DllOverrides`, "desk.cpl", "native")
				for _, name := range []string{"Personalization-Enabled", "ChangeDesktopBackground-Enabled"} {
					p.regDword(`HKLM\Software\Wine\LicenseInformation`, name, 1)
				}
			}()
		}
	}
	// Programs and Features. control.exe keeps Wine's own appwiz.cpl: Wine's
	// mshtml and mscoree install Gecko and Mono with "control.exe appwiz.cpl
	// install_gecko". (The shell's control.exe opens the page: Wine patch shell32-win7-programs-and-features.)
	if files.IsFile(filepath.Join(assets, "settings/appwiz.cpl")) {
		if v, ok := shellprefix.RegistryValues(userReg, `Software\\Wine\\DllOverrides`)["appwiz.cpl"]; !ok || v != `"native"` {
			func() {
				defer p.stop()
				p.reg(`HKCU\Software\Wine\AppDefaults\control.exe\DllOverrides`, "appwiz.cpl", "builtin")
				p.reg(`HKCU\Software\Wine\DllOverrides`, "appwiz.cpl", "native")
			}()
		}
	}
	if files.IsFile(filepath.Join(assets, "settings/desk.cpl")) {
		if _, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)["Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed"]; !ok {
			e := edition(assets)
			func() {
				defer p.stop()
				value := int64(1)
				if e == "Starter" || e == "Home Basic" {
					value = 0
				}
				p.regDword(`HKLM\Software\Wine\LicenseInformation`,
					"Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed", value)
			}()
		}
	}
	if files.IsFile(filepath.Join(assets, "settings/wpccpl.dll")) {
		if _, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)["parentalcontrols-EnableFeature"]; !ok {
			func() {
				defer p.stop()
				p.regDword(`HKLM\Software\Wine\LicenseInformation`, "parentalcontrols-EnableFeature", 1)
				if files.IsFile(filepath.Join(assets, "settings/icardres.dll")) {
					card := cardspaceKey
					resources := `%SystemRoot%\System32\icardres.dll`
					p.regDefault(card, "CardSpace", "REG_SZ")
					p.regKind(card, "LocalizedString", "@"+resources+",-4097", "REG_EXPAND_SZ")
					p.regKind(card, "InfoTip", "@"+resources+",-4098", "REG_EXPAND_SZ")
					p.reg(card, "System.ApplicationName", "Microsoft.CardSpace")
					p.regDword(card, "System.ControlPanel.Category", 9)
					p.reg(card, "System.Software.TasksFileUrl", "Internal")
					p.regDefault(card+`\DefaultIcon`, resources+",-4096", "REG_EXPAND_SZ")
				}
			}()
		}
	}
	e := edition(assets)
	allowed := int64(1)
	if e == "Ultimate" || e == "Enterprise" {
		allowed = 1000
	}
	if files.IsFile(filepath.Join(assets, "settings/intl.cpl")) {
		if v, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)["Kernel-MUI-Number-Allowed"]; !ok ||
			v != fmt.Sprintf("dword:%08x", allowed) {
			func() {
				defer p.stop()
				p.regDword(`HKLM\Software\Wine\LicenseInformation`, "Kernel-MUI-Number-Allowed", allowed)
			}()
		}
	}
	inetcpl := filepath.Join(p.Path, "drive_c/w7/res/inetcpl.cpl")
	if files.IsFile(filepath.Join(assets, "res/inetcpl.cpl")) && !files.IsFile(inetcpl) {
		langDir := jsonfile.StringOr(jsonfile.Read(filepath.Join(assets, "media.json")), "ui_language", "en-US")
		p.place(filepath.Join(assets, "res/inetcpl.cpl"), inetcpl)
		if mui := filepath.Join(assets, "res", langDir, "inetcpl.cpl.mui"); files.IsFile(mui) {
			p.place(mui, filepath.Join(filepath.Dir(inetcpl), langDir, "inetcpl.cpl.mui"))
		}
		func() {
			defer p.stop()
			key, strs := internetOptionsKey, `@C:\w7\res\inetcpl.cpl`
			p.regDefault(key, "Internet Options", "REG_SZ")
			p.regKind(key, "LocalizedString", strs+",-4312", "REG_EXPAND_SZ")
			p.regKind(key, "InfoTip", strs+",-4313", "REG_EXPAND_SZ")
			p.reg(key, "System.ApplicationName", "Microsoft.InternetOptions")
			p.regDword(key, "System.ControlPanel.Category", 3)
			p.reg(key, "System.Software.TasksFileUrl", "Internal")
			p.regDefault(key+`\DefaultIcon`, `C:\w7\res\inetcpl.cpl,-4487`, "REG_EXPAND_SZ")
			p.regDefault(key+`\Shell\Open\Command`, `%SystemRoot%\System32\rundll32.exe `+
				`%SystemRoot%\System32\shell32.dll,Control_RunDLL %SystemRoot%\System32\inetcpl.cpl`, "REG_EXPAND_SZ")
		}()
	}
	if files.IsFile(filepath.Join(assets, "settings/powercpl.dll")) && len(shellprefix.RegistryValues(systemReg, flyoutKey)) == 0 {
		func() {
			defer p.stop()
			for _, plan := range defaultPlans {
				p.reg(`HKLM\`+strings.ReplaceAll(flyoutKey, `\\`, `\`), plan, plan)
			}
		}()
	}
}

// User Accounts over the Linux users: the account provider and its helper.
var accountHelpers = [][2]string{{"linuxaccounts64.dll", "linuxaccounts.dll"}, {"account", "account"}}

const accountProvider = `C:\w7\bin\linuxaccounts.dll`

// User Account Control's settings as a new Windows 7 has them.
var uacDefaults = []struct {
	name  string
	value int64
}{{"ConsentPromptBehaviorAdmin", 5}, {"ConsentPromptBehaviorUser", 3}, {"PromptOnSecureDesktop", 1}}

const uacKey = `Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System`

func accounts(p *prefix) {
	folder := filepath.Join(p.Path, "drive_c/w7/bin")
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	var missing []string
	for _, h := range accountHelpers {
		if !files.IsFile(filepath.Join(bridge, h[0])) {
			missing = append(missing, h[0])
		}
	}
	if len(missing) > 0 {
		fmt.Printf("User Accounts left with Wine's accounts: missing %s (run bridge-wm/build.sh)\n", strings.Join(missing, ", "))
		return
	}
	for _, h := range accountHelpers {
		p.place(filepath.Join(bridge, h[0]), filepath.Join(folder, h[1]))
	}
	shellprefix.Must(os.Chmod(filepath.Join(folder, "account"), 0o755))
	systemReg := filepath.Join(p.Path, "system.reg")
	provider, have := shellprefix.RegistryValues(systemReg, `Software\\win4wine`)["AccountProvider"]
	policies := shellprefix.RegistryValues(systemReg, uacKey)
	var unset []int
	for i, d := range uacDefaults {
		if _, ok := policies[d.name]; !ok {
			unset = append(unset, i)
		}
	}
	if have && provider == `"`+strings.ReplaceAll(accountProvider, `\`, `\\`)+`"` && len(unset) == 0 {
		return
	}
	defer p.stop()
	p.reg(`HKLM\Software\win4wine`, "AccountProvider", accountProvider)
	for _, i := range unset {
		p.regDword(`HKLM\`+strings.ReplaceAll(uacKey, `\\`, `\`), uacDefaults[i].name, uacDefaults[i].value)
	}
}

// "Linux Update" (session/linux-update-folder.c) and its helper.
var linuxUpdateFiles = []string{"linux-update.dll", "linux-update"}

const (
	linuxUpdateClsid = "{84929F77-7E25-4925-B01F-CDF54658FED2}" // win4wine's own
	linuxUpdateName  = "win4wine.LinuxUpdate"
	controlPanelKey  = `HKLM\Software\Microsoft\Windows\CurrentVersion\Explorer\ControlPanel\NameSpace\`
)

// linuxUpdate has "Linux Update" in the Control Panel, under System and
// Security (category 5) as Windows Update is on Windows, while there is a
// PackageKit that lists updates; it is looked for again at each login. It is a folder of our own
// (a shell namespace extension), which opens in the Control Panel's window.
func linuxUpdate(p *prefix) {
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	folder := filepath.Join(p.Path, "drive_c/w7/bin")
	show := true
	for _, name := range linuxUpdateFiles {
		show = show && files.IsFile(filepath.Join(bridge, name))
	}
	if show {
		status, err := winerun.Run(winerun.Opts{Timeout: 15 * time.Second}, filepath.Join(bridge, "linux-update"), "--installed")
		show = err == nil && status == 0
	}
	class := `HKCR\CLSID\` + linuxUpdateClsid
	have := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`Software\\Classes\\CLSID\\`+linuxUpdateClsid)["System.ApplicationName"] == `"`+linuxUpdateName+`"`
	if show {
		for _, name := range linuxUpdateFiles {
			p.place(filepath.Join(bridge, name), filepath.Join(folder, name))
		}
		shellprefix.Must(os.Chmod(filepath.Join(folder, "linux-update"), 0o755))
	}
	if show == have {
		return
	}
	defer p.stop()
	if !show {
		p.Try("reg", "delete", controlPanelKey+linuxUpdateClsid, "/f")
		p.Try("reg", "delete", class, "/f")
		return
	}
	tip := "See which updates there are for this computer's Linux system."
	if p.Lang == "ja" {
		tip = "このコンピューターの Linux の更新を一覧で確認します。"
	}
	library := `C:\w7\bin\linux-update.dll`
	p.regDefault(class, "Linux Update", "REG_SZ")
	p.reg(class, "LocalizedString", "Linux Update")
	p.reg(class, "InfoTip", tip)
	p.regDword(class, "System.ControlPanel.Category", 5)
	p.regDefault(class+`\DefaultIcon`, library+",0", "REG_SZ")
	p.regDefault(class+`\InProcServer32`, library, "REG_SZ")
	p.reg(class+`\InProcServer32`, "ThreadingModel", "Apartment")
	p.regDword(class+`\ShellFolder`, "Attributes", 0x20000000) // SFGAO_FOLDER
	p.regDefault(controlPanelKey+linuxUpdateClsid, "Linux Update", "REG_SZ")
	// The last: the item is complete.
	p.reg(class, "System.ApplicationName", linuxUpdateName)
}

// Network Connections' classes that Wine's netman.dll serves in the process.
var netmanClasses = []string{"{BA126AD1-2166-11D1-B1D0-00805FC1270E}", "{BA126AE5-2166-11D1-B1D0-00805FC1270E}",
	"{BA126ADB-2166-11D1-B1D0-00805FC1270E}"}

const nlmClass = "{A47979D2-C419-11D9-A5B4-001185AD2B89}"

// The network components' notify objects.
var notifyObjects = [][2]string{{"{A907657F-6FDF-11D0-8EFB-00C04FD912B2}", "tcpipcfg.dll"},
	{"{0C41D1E6-9D16-41ED-9CDD-D0665039857B}", "tcpipcfg.dll"},
	{"{57C06EAA-8784-11D0-83D4-00A0C911E5DF}", "netcfgx.dll"},
	{"{7F368827-9516-11D0-83D9-00A0C911E5DF}", "netcfgx.dll"}}

const netbtKey = `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\NetBT`

// networkVersion: bump when network()'s own registrations change.
const networkVersion = 3

func network(p *prefix, assets string) {
	if !files.IsDir(filepath.Join(assets, "network")) {
		return
	}
	systemFiles(p, assets, "network", "Network Connections")
	// Wine's, in the place of Windows 7's that earlier versions put there
	if nla := filepath.Join(p.WineRoot(), "lib/wine/x86_64-windows/nlaapi.dll"); files.IsFile(nla) {
		p.place(nla, filepath.Join(p.system(), "nlaapi.dll"))
	}
	for _, path := range files.Glob(filepath.Join(assets, "network/DriverStore"), "*/*.inf_loc") {
		p.place(path, filepath.Join(p.system(), "DriverStore", filepath.Base(filepath.Dir(path)), filepath.Base(path)))
	}
	for _, path := range files.Glob(filepath.Join(assets, "network/inf"), "*.inf") {
		p.place(path, filepath.Join(p.Path, "drive_c/windows/inf/win4wine", filepath.Base(path)))
	}
	if files.IsFile(filepath.Join(assets, "res/setupapi.dll")) {
		p.place(filepath.Join(assets, "res/setupapi.dll"), filepath.Join(p.Path, "drive_c/w7/res/setupapi.dll"))
	}
	markerPath := filepath.Join(p.Path, ".w7-network-wine")
	if files.IsFile(markerPath) && strings.TrimSpace(shellprefix.ReadText(markerPath)) == strconv.Itoa(networkVersion) {
		return
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	classes := append(append([]string{}, netmanClasses...), nlmClass)
	for _, clsid := range classes {
		dll := "netman.dll"
		if clsid == nlmClass {
			dll = "netprofm.dll"
		}
		lines = append(lines, `[HKEY_LOCAL_MACHINE\Software\Classes\CLSID\`+clsid+`\InprocServer32]`,
			`@="`+dll+`"`, `"ThreadingModel"="Both"`, `"LocalServerInProcess"=""`, "")
	}
	for _, kv := range notifyObjects {
		lines = append(lines, `[HKEY_LOCAL_MACHINE\Software\Classes\CLSID\`+kv[0]+`\InprocServer32]`,
			`@="`+kv[1]+`"`, `"ThreadingModel"="Both"`, "")
	}
	lines = append(lines, `[HKEY_CURRENT_USER\Software\Wine\DllOverrides]`, `"netcfgx"="native"`, "")
	lines = append(lines, "["+netbtKey+"]", `"Start"=dword:00000003`, `"Type"=dword:00000001`,
		`"ErrorControl"=dword:00000001`, "", "["+netbtKey+`\Parameters]`, "")
	registry := filepath.Join(p.Path, "drive_c/w7/network.reg")
	shellprefix.Must(os.MkdirAll(filepath.Dir(registry), 0o777))
	shellprefix.Must(textenc.WriteUTF16(registry, strings.Join(lines, "\r\n")+"\r\n"))
	fmt.Println("Registering Network Connections' classes")
	func() {
		defer p.stop()
		p.timed(600, "regedit", "/s", windowsPath(registry))
		p.wait()
	}()
	shellprefix.Must(os.Remove(registry))
	shellprefix.WriteText(markerPath, fmt.Sprintf("%d\n", networkVersion))
}

// branding places the edition's name and logo where winbrand.dll reads them.
func branding(p *prefix, assets string) {
	source := filepath.Join(assets, "branding")
	target := filepath.Join(p.Path, "drive_c/windows/Branding")
	ui := uiLanguage(assets)
	for _, nf := range [][2]string{{"basebrd.dll", "Basebrd"}, {ui + "/basebrd.dll.mui", "Basebrd"}, {"shellbrd.dll", "ShellBrd"}} {
		if files.IsFile(filepath.Join(source, nf[0])) {
			p.place(filepath.Join(source, nf[0]), filepath.Join(target, nf[1], nf[0]))
		}
	}
}

const zonesKey = `Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones`

func zoneNames(p *prefix, assets string) {
	zones, _ := jsonfile.Read(filepath.Join(assets, "media.json"))["zones"].([]any)
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for zone, z := range zones {
		pair, ok := z.([]any)
		if !ok || len(pair) != 2 {
			panic(fmt.Errorf("a zone is not a name and a description"))
		}
		var values []string
		for i, value := range []string{"DisplayName", "Description"} {
			if pair[i] != nil && pair[i] != "" {
				values = append(values, fmt.Sprintf(`"%s"="%s"`, value, pair[i]))
			}
		}
		for _, root := range []string{"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"} {
			lines = append(lines, fmt.Sprintf(`[%s\%s\%d]`, root, zonesKey, zone))
			lines = append(lines, values...)
			lines = append(lines, "")
		}
	}
	if len(zones) == 0 {
		return
	}
	registry := filepath.Join(p.Path, "drive_c/w7/zones.reg")
	shellprefix.Must(os.MkdirAll(filepath.Dir(registry), 0o777))
	shellprefix.Must(textenc.WriteUTF16(registry, strings.Join(lines, "\r\n")+"\r\n"))
	for _, regedit := range []string{"regedit", `C:\windows\syswow64\regedit.exe`} {
		p.timed(600, regedit, "/s", windowsPath(registry))
	}
	shellprefix.Must(os.Remove(registry))
}

// wow64Files places the 32-bit shell DLLs (and Common Controls 6) in C:\w7\wow64.
func wow64Files(p *prefix, assets, ui string) {
	wow64 := filepath.Join(p.Path, "drive_c/w7/wow64")
	for _, name := range append(append([]string{}, native...), "imageres", proxySource) {
		if files.IsFile(filepath.Join(assets, "syswow64", name+".dll")) {
			renamed := name
			if name == proxySource {
				renamed = proxyName
			}
			p.copy(filepath.Join(assets, "syswow64", name+".dll"), filepath.Join(assets, "syswow64", ui, name+".dll.mui"),
				filepath.Join(wow64, renamed+".dll"))
		}
	}
	if files.IsFile(filepath.Join(assets, "sxs/wow64/comctl32.dll")) {
		p.copy(filepath.Join(assets, "sxs/wow64/comctl32.dll"), filepath.Join(assets, "sxs/wow64", ui, "comctl32.dll.mui"),
			filepath.Join(wow64, "comctl32.dll"))
	}
}

func controlsStrings(p *prefix, assets string) {
	ui := uiLanguage(assets)
	if manifest := filepath.Join(assets, "sxs/WindowsShell.Manifest"); files.IsFile(manifest) {
		p.place(manifest, filepath.Join(p.Path, "drive_c/windows/WindowsShell.Manifest"))
	}
	for _, sf := range [][2]string{{filepath.Join(assets, "sxs", ui, "comctl32.dll.mui"), "drive_c/w7"},
		{filepath.Join(assets, "sxs/wow64", ui, "comctl32.dll.mui"), "drive_c/w7/wow64"}} {
		if files.IsFile(sf[0]) && files.IsFile(filepath.Join(p.Path, sf[1], "comctl32.dll")) {
			p.place(sf[0], filepath.Join(p.Path, sf[1], ui, "comctl32.dll.mui"))
		}
	}
}

// tryUTF16 is read_text(encoding='utf-16') where a decode error is caught.
func tryUTF16(path string) (text string, ok bool) {
	data, err := os.ReadFile(path)
	if err != nil {
		return "", false
	}
	defer func() {
		if r := recover(); r != nil {
			if _, isDecode := r.(*textenc.DecodeError); !isDecode {
				panic(r)
			}
			text, ok = "", false
		}
	}()
	return textenc.Universal(textenc.UTF16(data)), true
}

func startPanelDefaults(p *prefix, assets string) {
	markerPath := filepath.Join(p.Path, ".w7-start-panel")
	if files.Exists(markerPath) {
		return
	}
	options := `Microsoft\Windows\CurrentVersion\Explorer\StartMenu\StartPanel`
	probe := strings.ReplaceAll(`Software\`+options+`\ShowRun`, `\`, `\\`)
	if _, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), probe)["DefaultValue"]; ok {
		shellprefix.WriteText(markerPath, "1\n")
		return
	}
	start := strings.ToLower(`[HKEY_LOCAL_MACHINE\SOFTWARE\` + options + `\`)
	type imp struct {
		regedit  string
		sections []string
	}
	var imports []imp
	for _, nr := range [][2]string{{"registry.reg", "regedit"}, {"registry-wow64.reg", `C:\windows\syswow64\regedit.exe`}} {
		text, ok := tryUTF16(filepath.Join(assets, nr[0]))
		if !ok {
			continue
		}
		var sections []string
		showRun := false
		for _, s := range splitSections(text, false) {
			lower := strings.ToLower(s)
			if strings.HasPrefix(lower, start) && strings.Contains(s, `"DefaultValue"=`) {
				sections = append(sections, s)
				if strings.HasPrefix(lower, start+"showrun]") {
					showRun = true
				}
			}
		}
		if showRun {
			imports = append(imports, imp{nr[1], sections})
		}
	}
	if len(imports) == 0 {
		return
	}
	fmt.Println("Adding the defaults of the Start menu's options")
	done := true
	func() {
		defer p.stop()
		temp, err := os.MkdirTemp("", "w7-start-panel-")
		shellprefix.Must(err)
		defer os.RemoveAll(temp)
		for number, im := range imports {
			file := filepath.Join(temp, fmt.Sprintf("%d.reg", number))
			shellprefix.Must(textenc.WriteUTF16(file, "Windows Registry Editor Version 5.00\n\n"+strings.Join(im.sections, "\n")+"\n"))
			done = p.Try(im.regedit, "/s", windowsPath(file)) == 0 && done
		}
		p.wait()
	}()
	if done {
		shellprefix.WriteText(markerPath, "1\n")
	}
}

// themeFiles places Personalization's themes and their backgrounds, where missing.
func themeFiles(dest, assets string) {
	windows := filepath.Join(dest, "drive_c/windows")
	old := filepath.Join(windows, "Resources")
	lowerRes := filepath.Join(windows, "resources")
	one, err1 := os.Stat(old)
	other, err2 := os.Stat(lowerRes)
	// On a file system that ignores case, both are the same folder.
	if err1 == nil && one.IsDir() && !(err2 == nil && os.SameFile(one, other)) {
		for _, path := range shellprefix.RGlob(old, "*") {
			if !files.IsFile(path) {
				continue
			}
			parts := strings.Split(shellprefix.Relative(path, old), "/")
			if parts[0] == "Themes" {
				parts[0] = "themes"
			}
			target := filepath.Join(append([]string{windows, "resources"}, parts...)...)
			shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
			if !files.Exists(target) {
				shellprefix.Must(os.Rename(path, target))
			}
		}
		shellprefix.Must(os.RemoveAll(old))
	}
	for _, st := range [][2]string{{"themes", "resources/themes"}, {"ease-themes", "resources/Ease of Access Themes"},
		{"web/wallpaper", "Web/Wallpaper"}, {"mct", "Globalization/MCT"}} {
		source := filepath.Join(assets, st[0])
		if !files.IsDir(source) {
			continue
		}
		for _, path := range shellprefix.RGlob(source, "*") {
			if !files.IsFile(path) {
				continue
			}
			place := files.Find(windows, filepath.Join(st[1], shellprefix.Relative(path, source)))
			if !files.Exists(place) {
				shellprefix.Must(os.MkdirAll(filepath.Dir(place), 0o777))
				files.Copy(path, place)
			}
			if strings.ToLower(filepath.Base(path)) == "desktop.ini" {
				dosAttributes(filepath.Dir(place), 0x1)
				dosAttributes(place, 0x2|0x4)
			}
		}
	}
}

// dosAttributes adds FLAGS to PATH's DOS attributes as Wine stores them (user.DOSATTRIB).
func dosAttributes(path string, flags int64) {
	value, _ := xattr.Get(path, "user.DOSATTRIB", true)
	text, _, _ := strings.Cut(string(value), "\x00")
	old, _ := number.Parse(text, 16)
	if old|flags != old {
		_ = xattr.Set(path, "user.DOSATTRIB", []byte(fmt.Sprintf("0x%x", old|flags)), true)
	}
}

func countryTheme(p *prefix, assets string) {
	parts := strings.Split(uiLanguage(assets), "-")
	country := strings.ToUpper(parts[len(parts)-1])
	theme := filepath.Join(assets, "mct", "MCT-"+country, "Theme", country+".theme")
	if !files.IsFile(theme) {
		return
	}
	name := `C:\Windows\Globalization\MCT\MCT-` + country + `\Theme\` + country + ".theme"
	key := `Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\InstalledThemes\\MCT`
	if len(shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"), key)) > 0 {
		return
	}
	defer p.stop()
	p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\InstalledThemes\MCT`, name, "")
}

func classicStyle(p *prefix, assets string) {
	ui := uiLanguage(assets)
	for _, fs := range [][2]string{{"native", "system32"}, {"wow64", "syswow64"}} {
		source, target := filepath.Join(assets, fs[1], "shellstyle.dll"), filepath.Join(p.Path, "drive_c/w7", fs[0], "shellstyle.dll")
		if files.IsFile(source) && !files.IsFile(target) {
			p.copy(source, filepath.Join(assets, fs[1], ui, "shellstyle.dll.mui"), target)
		}
	}
}

func shellOnlyFiles(p *prefix, assets string) bool {
	ui := uiLanguage(assets)
	missing := false
	for _, fs := range [][2]string{{"native", "system32"}, {"wow64", "syswow64"}} {
		// winbrand: earlier versions had it for the shell only.
		for _, name := range append(append([]string{}, shellOnly...), "winbrand") {
			target := filepath.Join(p.Path, "drive_c/w7", fs[0], name+".dll")
			if !files.Exists(target) && files.IsFile(filepath.Join(assets, fs[1], name+".dll")) {
				p.copy(filepath.Join(assets, fs[1], name+".dll"), filepath.Join(assets, fs[1], ui, name+".dll.mui"), target)
				missing = true
			}
		}
	}
	return missing
}

// programFolders: Windows 7's own Start menu folders (under Programs), their
// Japanese names in prefixes before VERSION 27 (the last part; empty for a
// folder that those versions did not make) and the
// translated names that their desktop.ini gives them, as on Windows. Windows
// 7 keeps these English names on disk in every language: its first logon
// seeds the list of frequently used programs with Accessories\Calculator.lnk
// and others, by these paths.
var programFolders = [][3]string{
	{"Accessories", "アクセサリ", `@%SystemRoot%\system32\shell32.dll,-21761`},
	{`Accessories\System Tools`, "システム ツール", `@%SystemRoot%\system32\shell32.dll,-21788`},
	{`Accessories\Accessibility`, "", `@%SystemRoot%\system32\shell32.dll,-21760`},
	{"Games", "ゲーム", `@%SystemRoot%\system32\shell32.dll,-21773`},
}

// englishFolders moves the Start menu items of the Japanese folders that
// earlier versions made into programFolders and gives those their
// desktop.ini name.
func englishFolders(p *prefix) {
	programs := filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
	if !files.IsDir(programs) {
		return
	}
	var marks []string
	for _, f := range programFolders {
		folder := filepath.Join(programs, filepath.FromSlash(strings.ReplaceAll(f[0], `\`, "/")))
		if f[1] != "" {
			mergeFolder(filepath.Join(filepath.Dir(folder), f[1]), folder)
		}
		shellprefix.Must(os.MkdirAll(folder, 0o777))
		ini := filepath.Join(folder, "desktop.ini")
		text := ""
		if files.IsFile(ini) {
			text = iniText(ini)
		}
		if strings.Contains(text, "LocalizedResourceName=") {
			continue
		}
		name := "LocalizedResourceName=" + f[2] + "\r\n"
		if i := strings.Index(text, "[.ShellClassInfo]\r\n"); i >= 0 {
			i += len("[.ShellClassInfo]\r\n")
			text = text[:i] + name + text[i:]
		} else {
			text = "[.ShellClassInfo]\r\n" + name + text
		}
		shellprefix.Must(textenc.WriteUTF16(ini, text))
		marks = append(marks, shellprefix.WindowsC(folder, p.driveC()))
	}
	if len(marks) > 0 {
		defer p.stop()
		for _, folder := range marks {
			p.markSystem(folder)
		}
	}
}

// iniText is the text of the desktop.ini at PATH, UTF-16 or ANSI.
func iniText(path string) string {
	data := readFile(path)
	if len(data) >= 2 && data[0] == 0xff && data[1] == 0xfe {
		return textenc.Universal(textenc.UTF16(data))
	}
	return textenc.Universal(string(data))
}

// mergeFolder moves what the folder OLD holds into NEW (the names of
// desktop.ini's [LocalizedFileNames] too) and removes OLD; items that NEW
// already has stay NEW's.
func mergeFolder(old, new string) {
	if !files.IsDir(old) {
		return
	}
	if !files.Exists(new) {
		shellprefix.Must(os.Rename(old, new))
		return
	}
	for _, entry := range files.List(old) {
		target := filepath.Join(new, filepath.Base(entry))
		switch {
		case strings.ToLower(filepath.Base(entry)) == "desktop.ini" && files.IsFile(target):
			mergeNames(entry, target)
		case !files.Exists(target):
			shellprefix.Must(os.Rename(entry, target))
		case files.IsDir(entry) && files.IsDir(target):
			mergeFolder(entry, target)
		}
	}
	shellprefix.Must(os.RemoveAll(old))
}

// mergeNames adds the [LocalizedFileNames] lines of the desktop.ini OLD that
// the desktop.ini NEW lacks to NEW.
func mergeNames(old, new string) {
	text, theirs := iniText(new), iniText(old)
	i := strings.Index(theirs, "[LocalizedFileNames]")
	if i < 0 {
		return
	}
	changed := false
	for _, line := range strings.Split(theirs[i+len("[LocalizedFileNames]"):], "\n") {
		line = strings.TrimRight(line, "\r")
		if strings.HasPrefix(line, "[") {
			break
		}
		key, _, ok := strings.Cut(line, "=")
		if !ok || regexp.MustCompile(`(?mi)^`+regexp.QuoteMeta(key)+`=`).MatchString(text) {
			continue
		}
		if !strings.Contains(text, "[LocalizedFileNames]") {
			text = strings.TrimRight(text, "\r\n") + "\r\n\r\n[LocalizedFileNames]\r\n"
		}
		text = strings.TrimRight(text, "\r\n") + "\r\n" + line + "\r\n"
		changed = true
	}
	if changed {
		shellprefix.Must(textenc.WriteUTF16(new, text))
	}
}

// Those that Wine has too: Windows 7's, where they are.
var appOverrides = map[string][]string{"data": {"msado15", "oledb32", "msdaps", "msdasql"}, "accessories": {"uiribbon"}, "console": {"mmcndmgr"}}

// appDefaults: settings of Windows 7's programs (AppDefaults\PROGRAM,
// subkey, name, value). Command Prompt's banner and ver show the Windows
// version, Windows 7's rather than the prefix's (Windows 10), and its
// copyright line comes from Windows 7's winbrand.dll (Wine's leaves
// %WINDOWS_COPYRIGHT%). Magnifier: with Windows 10's version Wine's dwmapi
// reports desktop composition, and Magnifier opens in full screen, which
// needs the desktop's own magnification (user32's
// SetMagnificationDesktopMagnification, which Wine does not have); with
// Windows 7's, it has no composition and docks at the top of the screen,
// as on Windows 7 with the Basic or Classic theme.
var appDefaults = map[string][][3]string{"cmd.exe": {{"", "Version", "win7"}, {`\DllOverrides`, "winbrand", "native"}},
	"magnify.exe": {{"", "Version", "win7"}}}

// Windows 7's GM collection and the synth driver.
var midiDrivers = [][3]string{{"swsynth64.dll", `C:\w7\bin\swsynth.dll`, "/reg:64"},
	{"swsynth.dll", `C:\w7\bin\wow64\swsynth.dll`, "/reg:32"}}

const midiName = "GS Wavetable SW Synth"

// cPath is the prefix's file for the Windows path PATH (C:\...), its folders matched without regard to case.
func cPath(p *prefix, path string) string {
	target := p.driveC()
	rest := string([]rune(path)[min(3, len([]rune(path))):])
	return files.Find(target, strings.ReplaceAll(rest, `\`, "/"))
}

func appInfos(assets string) []string {
	return files.Glob(filepath.Join(assets, "apps"), "*.json")
}

func apps(p *prefix, assets string) {
	if files.IsDir(filepath.Join(assets, "apps")) {
		for _, info := range appInfos(assets) {
			group := stem(info)
			data := jsonfile.Read(info)
			var overrides, programs []string
			for _, f := range data["files"].([]any) {
				it := f.(jsonfile.Object)
				target := cPath(p, jsonfile.String(it, "target"))
				name := strings.ToLower(filepath.Base(target))
				if strings.HasSuffix(name, ".exe") {
					programs = append(programs, name)
					for _, arch := range []string{"x86_64", "i386"} {
						if files.IsFile(filepath.Join(p.WineRoot(), "lib/wine", arch+"-windows", name)) {
							overrides = append(overrides, name)
							break
						}
					}
				}
				p.place(filepath.Join(assets, jsonfile.String(it, "source")), target)
			}
			markerPath := filepath.Join(p.Path, ".w7-apps-"+group)
			texts := []string{filepath.Join(assets, "registry-apps-"+group+".reg"), filepath.Join(assets, "registry-apps-"+group+"-wow64.reg")}
			var all []byte
			for _, t := range texts {
				if files.IsFile(t) {
					all = append(all, readFile(t)...)
				}
			}
			unique := map[string]bool{}
			var sorted []string
			for _, name := range overrides {
				if !unique[name] {
					unique[name] = true
					sorted = append(sorted, name)
				}
			}
			sort.Strings(sorted)
			// The programs made native count too: a group that gains one
			// (Command Prompt) but no registry is installed again.
			if len(sorted) > 0 {
				all = append(all, "\nnative: "+strings.Join(sorted, " ")...)
			}
			// Settings go to every program of the group with some, those
			// Wine has too (Command Prompt) and the others (Magnifier).
			var defaulted []string
			for _, name := range programs {
				if _, ok := appDefaults[name]; ok && !unique["defaults:"+name] {
					unique["defaults:"+name] = true
					defaulted = append(defaulted, name)
				}
			}
			sort.Strings(defaulted)
			for _, name := range defaulted {
				for _, d := range appDefaults[name] {
					all = append(all, "\n"+name+d[0]+": "+d[1]+"="+d[2]...)
				}
			}
			digest := sha256Hex(all)
			if files.IsFile(markerPath) {
				if f := strings.Fields(shellprefix.ReadText(markerPath)); len(f) > 0 && f[0] == digest {
					continue
				}
			}
			fmt.Printf("Installing Windows 7's %s\n", group)
			func() {
				defer p.stop()
				for i, regedit := range []string{"regedit", `C:\windows\syswow64\regedit.exe`} {
					if files.IsFile(texts[i]) {
						p.timed(600, regedit, "/s", windowsPath(texts[i]))
					}
				}
				for _, name := range appOverrides[group] {
					p.reg(`HKCU\Software\Wine\DllOverrides`, name, "native,builtin")
				}
				for _, name := range sorted {
					p.reg(`HKCU\Software\Wine\DllOverrides`, name, "native")
				}
				for _, name := range defaulted {
					for _, d := range appDefaults[name] {
						p.reg(`HKCU\Software\Wine\AppDefaults\`+name+d[0], d[1], d[2])
					}
				}
				if !files.IsFile(markerPath) {
					links(p, data["shortcuts"].([]any))
				}
				p.wait()
			}()
			shellprefix.WriteText(markerPath, digest+"\n")
		}
	}
	newLinks(p, assets)
	eudc(p)
	midi(p, assets)
}

func shortcutsOf(info string) []any {
	return jsonfile.Read(info)["shortcuts"].([]any)
}

func newLinks(p *prefix, assets string) {
	listed := filepath.Join(p.Path, ".w7-apps-links")
	var shortcuts []any
	var groups []string // the first group of apps that has each shortcut
	if files.IsDir(filepath.Join(assets, "apps")) {
		for _, info := range appInfos(assets) {
			for _, it := range shortcutsOf(info) {
				if _, ok := linkPath(p, it.(jsonfile.Object)); ok {
					group := stem(info)
					if i := slices.IndexFunc(shortcuts, func(other any) bool { return reflect.DeepEqual(it, other) }); i >= 0 {
						group = groups[i]
					}
					shortcuts, groups = append(shortcuts, it), append(groups, group)
				}
			}
		}
	}
	made := map[string]bool{}
	if files.IsFile(listed) {
		for _, line := range textenc.Lines(shellprefix.ReadText(listed)) {
			made[line] = true
		}
	} else {
		for _, it := range shortcuts {
			link, _ := linkPath(p, it.(jsonfile.Object))
			if files.Exists(cPath(p, link)) {
				made[link] = true
			}
		}
	}
	var missing []any
	for i, it := range shortcuts {
		link, _ := linkPath(p, it.(jsonfile.Object))
		if !made[link] && files.IsFile(filepath.Join(p.Path, ".w7-apps-"+groups[i])) {
			missing = append(missing, it)
		}
	}
	if len(missing) > 0 {
		func() {
			defer p.stop()
			links(p, missing)
			p.wait()
		}()
	}
	var b strings.Builder
	for _, it := range shortcuts {
		link, _ := linkPath(p, it.(jsonfile.Object))
		b.WriteString(link + "\n")
	}
	shellprefix.WriteText(listed, b.String())
}

func eudc(p *prefix) {
	if !files.IsFile(filepath.Join(p.system(), "eudcedit.exe")) {
		return
	}
	if _, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"),
		`System\\ControlSet001\\Control\\Nls\\Codepage\\EUDCCodeRange`)["932"]; ok {
		return
	}
	defer p.stop()
	key := `HKLM\SYSTEM\CurrentControlSet\Control\Nls\Codepage\EUDCCodeRange`
	for _, cr := range [][2]string{{"932", "F040-F9FC"}, {"936", "AAA1-AFFE,F8A1-FEFE,A140-A7A0"},
		{"949", "C9A1-C9FE,FEA1-FEFE"}, {"950", "FA40-FEFE,8E40-A0FE,8140-8DFE,C6A1-C8FE"},
		{"Unicode", "E000-F8FF"}} {
		p.reg(key, cr[0], cr[1])
	}
	for _, codepage := range []string{"932", "936", "949", "950"} {
		p.reg(`HKCU\EUDC\`+codepage, "SystemDefaultEUDCFont", `C:\windows\Fonts\EUDC.TTE`)
	}
}

// linkPath is the Windows path of the Start menu item IT, in Windows 7's folders (programFolders); false for none.
func linkPath(p *prefix, it jsonfile.Object) (string, bool) {
	programs := `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`
	folder := strings.TrimRight(jsonfile.String(it, "destinationPath"), `\`)
	for _, root := range []string{programs, `C:\users\Default\AppData\Roaming\Microsoft\Windows\Start Menu\Programs`} {
		if strings.HasPrefix(strings.ToLower(folder), strings.ToLower(root)+`\`) {
			runes := []rune(folder)
			sub := string(runes[min(len([]rune(root))+1, len(runes)):])
			return programs + `\` + sub + `\` + jsonfile.String(it, "destinationName"), true
		}
	}
	return "", false
}

func links(p *prefix, shortcuts []any) {
	var lines []string
	type entry struct{ name, value string }
	var folders []string
	names := map[string][]entry{}
	for _, s := range shortcuts {
		it := s.(jsonfile.Object)
		link, ok := linkPath(p, it)
		if !ok {
			continue
		}
		folder := link[:strings.LastIndex(link, `\`)]
		target, arguments := jsonfile.String(it, "targetPath"), jsonfile.String(it, "arguments")
		icon := jsonfile.String(it, "iconPath")
		// Windows Explorer's item opens the shell itself, so that its
		// windows group under the item's taskbar pin as on Windows 7
		// (C:\windows\explorer.exe is Wine's).
		if strings.ToLower(target) == `c:\windows\explorer.exe` {
			target = shellPath
			if strings.HasPrefix(strings.ToLower(icon), `c:\windows\explorer.exe`) {
				icon = shellPath + icon[len(`c:\windows\explorer.exe`):]
			}
		}
		if strings.HasPrefix(strings.ToLower(target), "shell:") {
			target = icon
			if i := strings.LastIndex(icon, ","); i >= 0 {
				target = icon[:i]
			}
		}
		if i := strings.LastIndex(icon, ","); i >= 0 {
			file, index := icon[:i], icon[i+1:]
			if _, err := strconv.Atoi(index); file != "" && err == nil {
				icon = file + "|" + index
			}
		}
		directory := ""
		if i := strings.LastIndex(target, `\`); i >= 0 {
			directory = target[:i]
		}
		description := ""
		if t := jsonfile.StringOr(it, "text", ""); t != "" {
			description = t
		} else if d := jsonfile.String(it, "description"); !strings.HasPrefix(d, "@") {
			description = d
		}
		lines = append(lines, strings.Join([]string{link, target, arguments, directory, icon, description}, "\t"))
		if n := jsonfile.StringOr(it, "name", ""); n != "" {
			if _, ok := names[folder]; !ok {
				folders = append(folders, folder)
			}
			destName := jsonfile.String(it, "destinationName")
			list := names[folder]
			replaced := false
			for i := range list {
				if list[i].name == destName {
					list[i].value = n
					replaced = true
				}
			}
			if !replaced {
				list = append(list, entry{destName, n})
			}
			names[folder] = list
		}
	}
	if len(lines) == 0 {
		return
	}
	overrides, _ := winerun.Getenv(p.Env, "WINEDLLOVERRIDES")
	env := winerun.Env(p.Env, "WINEDLLOVERRIDES="+overrides+";winemenubuilder.exe=d")
	var stderr strings.Builder
	out, _, err := winerun.Output(winerun.Opts{Env: env, Timeout: 120 * time.Second, Stderr: &stderr,
		Stdin: strings.NewReader(strings.Join(lines, "\n") + "\n")},
		p.Wine, filepath.Join(winerun.Root(), ".local/bridge/linux-links.exe"))
	shellprefix.Must(err)
	for _, line := range textenc.Lines(textenc.Universal(shellprefix.StrictUTF8(out))) {
		if strings.HasPrefix(line, "fail ") {
			fmt.Println("* Start menu item not made:", line[5:])
		}
	}
	for _, folder := range folders {
		path := cPath(p, folder)
		ini := filepath.Join(path, "desktop.ini")
		text := ""
		if files.IsFile(ini) {
			text = textenc.Universal(textenc.UTF16(readFile(ini)))
		}
		if !strings.Contains(text, "[LocalizedFileNames]") {
			sep := ""
			if text != "" {
				sep = "\r\n\r\n"
			}
			text = strings.TrimRight(text, "\r\n") + sep + "[LocalizedFileNames]\r\n"
		}
		for _, e := range names[folder] {
			line := regexp.MustCompile(`(?mi)^` + regexp.QuoteMeta(e.name) + `=.*$`)
			if line.MatchString(text) {
				text = line.ReplaceAllLiteralString(text, e.name+"="+e.value+"\r")
			} else {
				text = strings.TrimRight(text, "\r\n") + "\r\n" + e.name + "=" + e.value + "\r\n"
			}
		}
		if !files.IsDir(path) {
			continue
		}
		shellprefix.Must(textenc.WriteUTF16(ini, text))
		p.markSystem(shellprefix.WindowsC(path, p.driveC()))
	}
}

func midi(p *prefix, assets string) {
	gm := filepath.Join(assets, "midi/gm.dls")
	if !files.IsFile(gm) {
		return
	}
	for _, system := range []string{"system32", "syswow64"} {
		p.place(gm, filepath.Join(p.Path, "drive_c/windows", system, "drivers/gm.dls"))
	}
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	var missing []string
	for _, d := range midiDrivers {
		if !files.IsFile(filepath.Join(bridge, d[0])) {
			missing = append(missing, d[0])
		}
	}
	if len(missing) > 0 {
		fmt.Println("* MIDI synth not built:", strings.Join(missing, ", "))
		return
	}
	for _, d := range midiDrivers {
		p.place(filepath.Join(bridge, d[0]), cPath(p, d[1]))
	}
	markerPath := filepath.Join(p.Path, ".w7-midi")
	if files.IsFile(markerPath) {
		return
	}
	func() {
		defer p.stop()
		for _, d := range midiDrivers {
			p.Run("reg", "add", `HKLM\Software\Microsoft\Windows NT\CurrentVersion\Drivers32`, "/v", "midi1",
				"/t", "REG_SZ", "/d", d[1], "/f", d[2])
			p.Run("reg", "add", `HKLM\Software\Microsoft\DirectMusic`, "/v", "GMFilePath", "/t", "REG_SZ",
				"/d", `C:\windows\system32\drivers\gm.dls`, "/f", d[2])
		}
		p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Multimedia\MIDIMap`, "CurrentInstrument", midiName)
		p.regDword(`HKCU\Software\Microsoft\Windows\CurrentVersion\Multimedia\MIDIMap`, "UseScheme", 0)
	}()
	shellprefix.WriteText(markerPath, "1\n")
}

// effects sets Windows 7's visual effects (UserPreferencesMask).
func effects(p *prefix) {
	p.regKind(`HKCU\Control Panel\Desktop`, "UserPreferencesMask", "9e3e078012000000", "REG_BINARY")
}

// settings sets the DLL overrides, the shell, fonts and Wine settings of a new prefix.
func settings(p *prefix) {
	p.overrides()
	for _, view := range []string{"/reg:32", "/reg:64"} {
		p.Run("reg", "add", `HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`, "/v", "Shell",
			"/d", "w7-explorer.exe", "/f", view)
	}
	p.reg(`HKCU\Control Panel\Desktop`, "FontSmoothing", "2")
	p.regDword(`HKCU\Control Panel\Desktop`, "FontSmoothingType", 2)
	p.regDword(`HKCU\Control Panel\Desktop`, "LogPixels", 96)
	effects(p)
	for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
		p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`+suffix, "Personal", `H:\`)
	}
}

// Windows Classic's font (classic.theme's Metrics).
var classicFonts = map[string]struct {
	face   string
	height int
}{"ja": {"MS UI Gothic", -12}, "en": {"Tahoma", -11}}

// appearance applies Windows 7 Basic (Aero's visual style) or Windows Classic.
func appearance(p *prefix) {
	env := winerun.Env(p.Env, "WIN4WINE_EXTERNAL_SHELL=1", "WIN4WINE_SHELL=win7")
	bridge := filepath.Join(winerun.Root(), ".local/bridge")
	p.Call(shellprefix.Call{Env: env}, filepath.Join(bridge, "theme-settings.exe"), "msstyles",
		`C:\windows\Resources\Themes\Aero\aero.msstyles`, "NormalColor", "NormalSize")
	p.wait()
	p.Call(shellprefix.Call{Env: env}, filepath.Join(bridge, "theme-fonts.exe"))
	// The theme file the user has: without CurrentTheme, Windows 7's first logon
	// applies InstallTheme, which the default hive gives as classic.theme (Windows
	// setup sets aero.theme): a new Windows 7 Basic prefix came up as Windows
	// Classic after its first logon.
	themeFile := `%SystemRoot%\resources\themes\aero.theme`
	if p.theme == "classic" {
		themeFile = `%SystemRoot%\resources\Ease of Access Themes\classic.theme`
	}
	themes := `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes`
	p.regKind(themes, "InstallTheme", themeFile, "REG_EXPAND_SZ")
	p.reg(themes, "CurrentTheme", strings.Replace(themeFile, `%SystemRoot%`, `C:\windows`, 1))
	fonts := `HKCU\Software\Wine\Fonts`
	if p.theme == "classic" {
		p.wait()
		f, ok := classicFonts[p.Lang]
		if !ok {
			panic(fmt.Errorf("unknown: %q", p.Lang))
		}
		p.Call(shellprefix.Call{Env: env}, filepath.Join(bridge, "theme-settings.exe"), "win7-classic", f.face, strconv.Itoa(f.height))
		p.reg(fonts, "AntialiasFakeBoldOrItalic", "N")
	} else {
		p.Try("reg", "delete", fonts, "/v", "AntialiasFakeBoldOrItalic", "/f")
	}
}
