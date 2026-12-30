package win7

import (
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"time"
	"unicode"

	"win4wine/w4w/internal/pyint"
	"win4wine/w4w/internal/pyjson"
	"win4wine/w4w/internal/pypath"
	"win4wine/w4w/internal/pystr"
	"win4wine/w4w/internal/shellprefix"
	"win4wine/w4w/internal/textenc"
	"win4wine/w4w/internal/winerun"
	"win4wine/w4w/internal/xattr"
)

// loadJSON is json.loads(Path(path).read_text()).
func loadJSON(path string) any {
	v, err := pyjson.Loads([]byte(shellprefix.ReadText(path)))
	shellprefix.Must(err)
	return v
}

func asObject(v any) *pyjson.Object {
	o, ok := v.(*pyjson.Object)
	if !ok {
		panic(fmt.Errorf("TypeError: not a JSON object"))
	}
	return o
}

func loadObject(path string) *pyjson.Object { return asObject(loadJSON(path)) }

// item is O[KEY] (KeyError when missing).
func item(o *pyjson.Object, key string) any {
	v, ok := o.Get(key)
	if !ok {
		panic(fmt.Errorf("KeyError: %s", pystr.Repr(key)))
	}
	return v
}

func asString(v any) string {
	s, ok := v.(string)
	if !ok {
		panic(fmt.Errorf("TypeError: %v is not a string", v))
	}
	return s
}

// str is O[KEY] as a string.
func str(o *pyjson.Object, key string) string { return asString(item(o, key)) }

// getStr is O.get(KEY, FALLBACK) as a string.
func getStr(o *pyjson.Object, key, fallback string) string {
	if v, ok := o.Get(key); ok {
		return asString(v)
	}
	return fallback
}

// truthy is Python's truth of a JSON value.
func truthy(v any) bool {
	switch x := v.(type) {
	case nil:
		return false
	case bool:
		return x
	case string:
		return x != ""
	case []any:
		return len(x) > 0
	case *pyjson.Object:
		return x.Len() > 0
	case fmt.Stringer:
		f, err := strconv.ParseFloat(x.String(), 64)
		return err != nil || f != 0
	}
	return true
}

// equal is == of JSON values.
func equal(a, b any) bool {
	switch x := a.(type) {
	case *pyjson.Object:
		y, ok := b.(*pyjson.Object)
		if !ok || x.Len() != y.Len() {
			return false
		}
		for _, k := range x.Keys() {
			yv, ok := y.Get(k)
			xv, _ := x.Get(k)
			if !ok || !equal(xv, yv) {
				return false
			}
		}
		return true
	case []any:
		y, ok := b.([]any)
		if !ok || len(x) != len(y) {
			return false
		}
		for i := range x {
			if !equal(x[i], y[i]) {
				return false
			}
		}
		return true
	case fmt.Stringer:
		y, ok := b.(fmt.Stringer)
		if !ok {
			return false
		}
		fx, ex := strconv.ParseFloat(x.String(), 64)
		fy, ey := strconv.ParseFloat(y.String(), 64)
		if ex == nil && ey == nil {
			return fx == fy
		}
		return x.String() == y.String()
	}
	return a == b
}

func uiLanguage(assets string) string {
	return str(loadObject(pypath.Join(assets, "media.json")), "ui_language")
}

// isDigit is str.isdigit().
func isDigit(s string) bool {
	if s == "" {
		return false
	}
	for _, r := range s {
		if !unicode.IsDigit(r) && !strings.ContainsRune("²³¹⁰⁴⁵⁶⁷⁸⁹₀₁₂₃₄₅₆₇₈₉", r) {
			return false
		}
	}
	return true
}

// appliedAtLeast is "applied and applied[0].isdigit() and int(applied[0]) OP n".
func appliedNumber(applied []string) (int64, bool) {
	if len(applied) == 0 || !isDigit(applied[0]) {
		return 0, false
	}
	return pyint.Must(applied[0], 10), true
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
	name := pypath.Name(path)
	return strings.TrimSuffix(name, pypath.Suffix(name))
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
	source, target := pypath.Join(assets, "cursors/user32.dll"), filepath.Join(dest, "drive_c/w7/res/user32-w7.dll")
	if shellprefix.IsFile(source) && !shellprefix.IsFile(target) {
		shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
		shellprefix.CopyFile(source, target)
	}
}

// notepadStrings places Windows 7's notepad.exe.mui, read only for the text file's type names.
func notepadStrings(dest, assets string) {
	langDir := getStr(loadObject(pypath.Join(assets, "media.json")), "ui_language", "")
	source, target := pypath.Join(assets, "res", langDir, "notepad.exe.mui"), filepath.Join(dest, "drive_c/w7/res/notepad.exe.mui")
	if langDir != "" && shellprefix.IsFile(source) && !shellprefix.IsFile(target) {
		shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
		shellprefix.CopyFile(source, target)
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
		if !shellprefix.IsDir(folder) || shellprefix.IsSymlink(folder) {
			continue
		}
		ini := filepath.Join(folder, "desktop.ini")
		if text, ok := profileINI[name]; ok && !shellprefix.Exists(ini) {
			writeINI(ini, text)
			path := shellprefix.WindowsC(ini, p.driveC())
			p.attrib("+h", path)
			p.attrib("+s", path)
		}
		if shellprefix.Exists(ini) {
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
	tool := pypath.Join(winerun.Root(), ".local/bridge/user-profile.exe")
	folder := filepath.Join(p.Path, "drive_c/users", user, "Links")
	if !shellprefix.IsFile(tool) {
		fmt.Printf("Skipping the libraries and Favorites links: missing %s (run bridge-wm/build.sh)\n", tool)
		return
	}
	homeINI := filepath.Join(p.Path, "dosdevices/h:/desktop.ini")
	hadINI := shellprefix.Exists(homeINI)
	p.Try(append([]string{tool}, profileArguments()...)...)
	if !hadINI && shellprefix.IsFile(homeINI) {
		shellprefix.Must(os.Remove(homeINI))
	}
	if !shellprefix.IsDir(folder) || shellprefix.IsSymlink(folder) {
		return
	}
	ini := filepath.Join(folder, "desktop.ini")
	if shellprefix.Exists(ini) && strings.Contains(string(readFile(ini)), "L\x00o\x00c\x00a\x00l\x00i\x00z\x00e\x00d\x00F\x00i\x00l\x00e") {
		return
	}
	if shellprefix.Exists(ini) {
		shellprefix.Must(os.Remove(ini))
	}
	writeINI(ini, linksNames())
	path := shellprefix.WindowsC(ini, p.driveC())
	p.attrib("+h", path)
	p.attrib("+s", path)
	p.attrib("+s", shellprefix.WindowsC(folder, p.driveC()))
}

// findPart is the entry of DIR named PART whatever its case (the first
// that the file system lists), else DIR/PART.
func findPart(dir, part string) string {
	if shellprefix.IsDir(dir) {
		lower := pystr.Lower(part)
		for _, p := range shellprefix.IterDir(dir) {
			if pystr.Lower(filepath.Base(p)) == lower {
				return p
			}
		}
	}
	return filepath.Join(dir, part)
}

// startMenu gives the Start menu folders their Windows 7 names (desktop.ini).
func startMenu(p *prefix, assets, user string) {
	roots := []string{"ProgramData", "users/" + user + "/AppData/Roaming"}
	base := pypath.Join(assets, "startmenu")
	for _, source := range shellprefix.RGlob(base, "desktop.ini") {
		folder := pypath.Parts(shellprefix.Relative(filepath.Dir(source), base))
		for _, root := range roots {
			target := pypath.Join(p.Path, "drive_c", root, "Microsoft/Windows")
			for _, part := range folder {
				if part == "." {
					continue
				}
				target = findPart(target, part)
			}
			if !shellprefix.IsDir(target) || shellprefix.Exists(filepath.Join(target, "desktop.ini")) {
				continue
			}
			shellprefix.CopyFile(source, filepath.Join(target, "desktop.ini"))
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
	helper := pypath.Join(winerun.Root(), ".local/bridge/taskbar-pin.exe")
	if shellprefix.Exists(markerPath) || !shellprefix.IsFile(cPath(p, explorerLink)) {
		return
	}
	if !shellprefix.IsFile(helper) {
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
	source := pypath.Join(assets, "quicklaunch")
	markerPath := filepath.Join(p.Path, ".w7-quick-launch")
	if shellprefix.Exists(markerPath) || !shellprefix.IsDir(source) {
		return
	}
	folder := filepath.Join(p.Path, "drive_c/users", user, "AppData/Roaming/Microsoft/Internet Explorer/Quick Launch")
	shellprefix.Must(os.MkdirAll(folder, 0o777))
	items := shellprefix.IterDir(source)
	shellprefix.SortPaths(items)
	for _, item := range items {
		if !shellprefix.Exists(filepath.Join(folder, filepath.Base(item))) {
			shellprefix.CopyFile(item, filepath.Join(folder, filepath.Base(item)))
		}
	}
	if shellprefix.IsFile(filepath.Join(folder, "desktop.ini")) {
		p.markSystem(shellprefix.WindowsC(folder, p.driveC()))
	}
	shellprefix.WriteText(markerPath, "1\n")
}

// userShortcuts copies Explorer's own items of a new user's Start menu and of
// the Win+X menu, once. Explorer pins its item to the taskbar at the first
// logon only: one that had none of them then has that step once more
// (StartMenuInit), unless something is pinned already.
func userShortcuts(p *prefix, assets, user string) {
	markerPath := filepath.Join(p.Path, ".w7-user-programs")
	if shellprefix.Exists(markerPath) || !shellprefix.IsDir(pypath.Join(assets, "userprograms")) {
		return
	}
	for _, f := range [][2]string{{"userprograms", "Roaming/Microsoft/Windows/Start Menu/Programs"}, {"winx", "Local/Microsoft/Windows/WinX"}} {
		source := pypath.Join(assets, f[0])
		folder := filepath.Join(p.Path, "drive_c/users", user, "AppData", f[1])
		for _, item := range shellprefix.RGlob(source, "*") {
			target := filepath.Join(folder, shellprefix.Relative(item, source))
			if !shellprefix.IsFile(item) || shellprefix.Exists(target) {
				continue
			}
			shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
			shellprefix.CopyFile(item, target)
			if filepath.Base(target) == "desktop.ini" {
				p.markSystem(shellprefix.WindowsC(filepath.Dir(target), p.driveC()))
			}
		}
	}
	if _, pinned := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"),
		`Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Taskband`)["Favorites"]; !pinned {
		p.Try("reg", "delete", `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced`, "/v", "StartMenuInit", "/f")
	}
	shellprefix.WriteText(markerPath, "1\n")
}

// markFolders marks the profile's and the Start menu's folders that have a
// desktop.ini as system folders again.
func markFolders(p *prefix, user string) {
	profileFoldersINI(p, user)
	for _, root := range []string{"ProgramData", "users/" + user + "/AppData/Roaming"} {
		menu := pypath.Join(p.Path, "drive_c", root, "Microsoft/Windows/Start Menu")
		if !shellprefix.IsDir(menu) {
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
	source := pypath.Join(assets, folder)
	registry := pypath.Join(assets, "registry-"+folder+".reg")
	if !shellprefix.IsDir(source) || !shellprefix.IsFile(registry) {
		return
	}
	ui := uiLanguage(assets)
	paths := shellprefix.IterDir(source)
	shellprefix.SortPaths(paths)
	for _, path := range paths {
		if shellprefix.IsFile(path) {
			p.place(path, filepath.Join(p.system(), filepath.Base(path)))
		}
	}
	for _, path := range shellprefix.Glob(source, ui+"/*.mui") {
		p.place(path, filepath.Join(p.system(), ui, filepath.Base(path)))
	}
	markerPath := filepath.Join(p.Path, ".w7-"+folder)
	digest := sha256Hex(readFile(registry))
	if shellprefix.IsFile(markerPath) && pystr.Strip(shellprefix.ReadText(markerPath)) == digest {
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
	source := pypath.Join(assets, folder, "wow64")
	registry := pypath.Join(assets, "registry-"+folder+"-wow64.reg")
	if !shellprefix.IsDir(source) || !shellprefix.IsFile(registry) {
		return
	}
	ui, target := uiLanguage(assets), filepath.Join(p.Path, "drive_c/windows/syswow64")
	paths := shellprefix.IterDir(source)
	shellprefix.SortPaths(paths)
	for _, path := range paths {
		if shellprefix.IsFile(path) {
			p.place(path, filepath.Join(target, filepath.Base(path)))
		}
	}
	for _, path := range shellprefix.Glob(source, ui+"/*.mui") {
		p.place(path, filepath.Join(target, ui, filepath.Base(path)))
	}
	markerPath := filepath.Join(p.Path, ".w7-"+folder+"-wow64")
	digest := sha256Hex(readFile(registry))
	if shellprefix.IsFile(markerPath) && pystr.Strip(shellprefix.ReadText(markerPath)) == digest {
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
	if shellprefix.IsDir(pypath.Join(assets, "devices")) {
		shellprefix.Must(os.MkdirAll(filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/DeviceMetadataStore"), 0o777))
	}
	systemFiles(p, assets, "devices", "Devices and Printers")
}

func tray(p *prefix, assets string) {
	systemFiles(p, assets, "tray", "the notification area's system icons")
	if shellprefix.IsDir(pypath.Join(assets, "tray")) {
		if v, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"),
			`Software\\Wine\\AppDefaults\\SndVol.exe`)["Version"]; !ok || v != `"win7"` {
			defer p.stop()
			p.reg(`HKCU\Software\Wine\AppDefaults\SndVol.exe`, "Version", "win7")
		}
	}
}

func sounds(p *prefix, assets string) {
	source, registry := pypath.Join(assets, "media"), pypath.Join(assets, "registry-sounds.reg")
	if !shellprefix.IsDir(source) || !shellprefix.IsFile(registry) {
		return
	}
	media := filepath.Join(p.Path, "drive_c/windows/Media")
	for _, path := range shellprefix.RGlob(source, "*") {
		if shellprefix.IsFile(path) {
			p.place(path, filepath.Join(media, shellprefix.Relative(path, source)))
		}
	}
	markerPath := filepath.Join(p.Path, ".w7-sounds")
	done, have := "", false
	if data, err := os.ReadFile(markerPath); err == nil {
		done, have = pystr.Strip(textenc.Universal(shellprefix.StrictUTF8(data))), true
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
	source, registry := pypath.Join(assets, "cursors"), pypath.Join(assets, "registry-cursors.reg")
	if !shellprefix.IsFile(registry) {
		return
	}
	windows := filepath.Join(p.Path, "drive_c/windows")
	cursors := filepath.Join(windows, "Cursors")
	for _, path := range shellprefix.IterDir(windows) {
		if pystr.Lower(filepath.Base(path)) == "cursors" && shellprefix.IsDir(path) {
			cursors = path
			break
		}
	}
	paths := shellprefix.IterDir(source)
	shellprefix.SortPaths(paths)
	for _, path := range paths {
		suffix := pystr.Lower(pypath.Suffix(path))
		if (suffix == ".cur" || suffix == ".ani") && !shellprefix.Exists(filepath.Join(cursors, filepath.Base(path))) {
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
	for _, line := range pystr.SplitLines(textenc.UTF8Replace(data)) {
		if strings.HasPrefix(line, "[") {
			key = ""
			if strings.HasPrefix(line, `[AppEvents\\`) {
				end := strings.LastIndex(line, "]")
				if end < 0 {
					panic(fmt.Errorf("ValueError: substring not found"))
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
	if !shellprefix.IsFile(pypath.Join(assets, "media.json")) {
		return nil
	}
	v, _ := loadObject(pypath.Join(assets, "media.json")).Get("edition")
	return v
}

// editionID gives the registry the edition of the user's media, which Wine's
// GetProductInfo reports: Explorer takes the taskbar's first pins and the text
// of Windows 10's search box from it. Wine's own is always "Professional".
func editionID(p *prefix, assets string) {
	name, ok := edition(assets).(string)
	if !ok || name == "" {
		return
	}
	const key = `Software\Microsoft\Windows NT\CurrentVersion`
	section := strings.ReplaceAll(key, `\`, `\\`)
	for value, have := range shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), section) {
		if strings.EqualFold(value, "EditionID") && have == `"`+name+`"` {
			return
		}
	}
	defer p.stop()
	p.reg(`HKLM\`+key, "EditionID", name)
	p.reg(`HKLM\Software\Wow6432Node\Microsoft\Windows NT\CurrentVersion`, "EditionID", name)
}

// aeroPolicies: what the edition's product policy says of Aero (1 on Windows 7
// Ultimate, measured there). Without CompositionAllowed, themeui.dll takes the
// edition for one without glass and does not write a theme's Composition, so
// Windows 7 Basic stayed glass; without ThumbnailsAllowed the taskbar has no
// previews. Flip 3D's and the transitions' are left out: Wine has neither.
var aeroPolicies = []string{"Microsoft-Windows-DesktopWindowManager-Core-TransparencyAllowed",
	"Microsoft-Windows-DesktopWindowManager-Core-ThumbnailsAllowed",
	"Microsoft-Windows-DesktopWindowManager-Core-LivePreviewAllowed", "explorer-AeroAnimationAllowed",
	"Microsoft-Windows-DesktopWindowManager-Core-CompositionAllowed"}

// accessoryLicenses: what the product policy of the editions with Sticky Notes
// and Snipping Tool says of them (Home Premium and higher); they end at once
// without. The lower editions do not have them.
var accessoryLicenses = []string{"StickyNotesLicensing-Enabled", "SnippingToolLicensing-Enabled"}

func licenses(p *prefix, assets string) {
	if !shellprefix.IsFile(pypath.Join(assets, "apps/accessories.json")) {
		return
	}
	switch name, _ := edition(assets).(string); strings.ToLower(name) {
	case "homepremium", "professional", "enterprise", "ultimate":
	default:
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
	if shellprefix.IsFile(pypath.Join(assets, "settings/desk.cpl")) {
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
	// install_gecko". (The shell's control.exe opens the page: Wine patch 0482.)
	if shellprefix.IsFile(pypath.Join(assets, "settings/appwiz.cpl")) {
		if v, ok := shellprefix.RegistryValues(userReg, `Software\\Wine\\DllOverrides`)["appwiz.cpl"]; !ok || v != `"native"` {
			func() {
				defer p.stop()
				p.reg(`HKCU\Software\Wine\AppDefaults\control.exe\DllOverrides`, "appwiz.cpl", "builtin")
				p.reg(`HKCU\Software\Wine\DllOverrides`, "appwiz.cpl", "native")
			}()
		}
	}
	if shellprefix.IsFile(pypath.Join(assets, "settings/desk.cpl")) {
		if _, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)[aeroPolicies[len(aeroPolicies)-1]]; !ok {
			e := edition(assets)
			func() {
				defer p.stop()
				value := int64(1)
				if e == "Starter" || e == "Home Basic" {
					value = 0
				}
				for _, name := range aeroPolicies {
					p.regDword(`HKLM\Software\Wine\LicenseInformation`, name, value)
				}
			}()
		}
	}
	if shellprefix.IsFile(pypath.Join(assets, "settings/wpccpl.dll")) {
		if _, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)["parentalcontrols-EnableFeature"]; !ok {
			func() {
				defer p.stop()
				p.regDword(`HKLM\Software\Wine\LicenseInformation`, "parentalcontrols-EnableFeature", 1)
				if shellprefix.IsFile(pypath.Join(assets, "settings/icardres.dll")) {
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
	if shellprefix.IsFile(pypath.Join(assets, "settings/intl.cpl")) {
		if v, ok := shellprefix.RegistryValues(systemReg, `Software\\Wine\\LicenseInformation`)["Kernel-MUI-Number-Allowed"]; !ok ||
			v != fmt.Sprintf("dword:%08x", allowed) {
			func() {
				defer p.stop()
				p.regDword(`HKLM\Software\Wine\LicenseInformation`, "Kernel-MUI-Number-Allowed", allowed)
			}()
		}
	}
	inetcpl := filepath.Join(p.Path, "drive_c/w7/res/inetcpl.cpl")
	if shellprefix.IsFile(pypath.Join(assets, "res/inetcpl.cpl")) && !shellprefix.IsFile(inetcpl) {
		langDir := getStr(loadObject(pypath.Join(assets, "media.json")), "ui_language", "en-US")
		p.place(pypath.Join(assets, "res/inetcpl.cpl"), inetcpl)
		if mui := pypath.Join(assets, "res", langDir, "inetcpl.cpl.mui"); shellprefix.IsFile(mui) {
			p.place(mui, pypath.Join(filepath.Dir(inetcpl), langDir, "inetcpl.cpl.mui"))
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
	if shellprefix.IsFile(pypath.Join(assets, "settings/powercpl.dll")) && len(shellprefix.RegistryValues(systemReg, flyoutKey)) == 0 {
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
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	var missing []string
	for _, h := range accountHelpers {
		if !shellprefix.IsFile(filepath.Join(bridge, h[0])) {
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

// shellManifest puts Windows' WindowsShell.Manifest where Windows' Common Controls 6 reads it: with it
// the frame of a property sheet is themed in a program without a manifest, such as dllhost.exe.
func shellManifest(p *prefix, assets string) {
	if manifest := pypath.Join(assets, "shell/WindowsShell.Manifest"); shellprefix.IsFile(manifest) {
		p.place(manifest, filepath.Join(p.Path, "drive_c/windows/WindowsShell.Manifest"))
	}
}

func network(p *prefix, assets string) {
	if !shellprefix.IsDir(pypath.Join(assets, "network")) {
		return
	}
	systemFiles(p, assets, "network", "Network Connections")
	for _, path := range shellprefix.Glob(pypath.Join(assets, "network/DriverStore"), "*/*.inf_loc") {
		p.place(path, filepath.Join(p.system(), "DriverStore", filepath.Base(filepath.Dir(path)), filepath.Base(path)))
	}
	if schema := pypath.Join(assets, "network/schemas/AvailableNetworkInfo.xsd"); shellprefix.IsFile(schema) {
		p.place(schema, filepath.Join(p.Path, "drive_c/windows/schemas/AvailableNetwork/AvailableNetworkInfo.xsd"))
	}
	for _, path := range shellprefix.Glob(pypath.Join(assets, "network/inf"), "*.inf") {
		p.place(path, filepath.Join(p.Path, "drive_c/windows/inf/win4wine", filepath.Base(path)))
	}
	if shellprefix.IsFile(pypath.Join(assets, "res/setupapi.dll")) {
		p.place(pypath.Join(assets, "res/setupapi.dll"), filepath.Join(p.Path, "drive_c/w7/res/setupapi.dll"))
	}
	markerPath := filepath.Join(p.Path, ".w7-network-wine")
	if shellprefix.IsFile(markerPath) && pystr.Strip(shellprefix.ReadText(markerPath)) == strconv.Itoa(networkVersion) {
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
	source := pypath.Join(assets, "branding")
	target := filepath.Join(p.Path, "drive_c/windows/Branding")
	ui := uiLanguage(assets)
	for _, nf := range [][2]string{{"basebrd.dll", "Basebrd"}, {ui + "/basebrd.dll.mui", "Basebrd"}, {"shellbrd.dll", "ShellBrd"}} {
		if shellprefix.IsFile(pypath.Join(source, nf[0])) {
			p.place(pypath.Join(source, nf[0]), pypath.Join(target, nf[1], nf[0]))
		}
	}
}

const zonesKey = `Software\Microsoft\Windows\CurrentVersion\Internet Settings\Zones`

func zoneNames(p *prefix, assets string) {
	media := loadObject(pypath.Join(assets, "media.json"))
	var zones []any
	if v, ok := media.Get("zones"); ok {
		list, ok := v.([]any)
		if !ok {
			panic(fmt.Errorf("TypeError: zones is not a list"))
		}
		zones = list
	}
	lines := []string{"Windows Registry Editor Version 5.00", ""}
	for zone, z := range zones {
		pair, ok := z.([]any)
		if !ok || len(pair) != 2 {
			panic(fmt.Errorf("ValueError: a zone is not a name and a description"))
		}
		var values []string
		for i, value := range []string{"DisplayName", "Description"} {
			if truthy(pair[i]) {
				values = append(values, fmt.Sprintf(`"%s"="%s"`, value, pyStr(pair[i])))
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

// pyStr is str() of a JSON value in an f-string.
func pyStr(v any) string {
	switch x := v.(type) {
	case string:
		return x
	case bool:
		if x {
			return "True"
		}
		return "False"
	case nil:
		return "None"
	case fmt.Stringer:
		return x.String()
	}
	return pyjson.Dumps(v)
}

// nativeMissing tells whether the media's files have one of the shell DLLs that the prefix was made without.
func nativeMissing(p *prefix, assets string) bool {
	for _, name := range native {
		if shellprefix.IsFile(pypath.Join(assets, "system32", name+".dll")) &&
			!shellprefix.IsFile(filepath.Join(p.Path, "drive_c/w7/native", name+".dll")) {
			return true
		}
	}
	return false
}

// nativeFiles places those of the shell DLLs in C:\w7\native that the prefix was made without.
func nativeFiles(p *prefix, assets string) {
	ui := uiLanguage(assets)
	for _, name := range native {
		source := pypath.Join(assets, "system32", name+".dll")
		target := filepath.Join(p.Path, "drive_c/w7/native", name+".dll")
		if shellprefix.IsFile(source) && !shellprefix.IsFile(target) {
			p.copy(source, pypath.Join(assets, "system32", ui, name+".dll.mui"), target)
		}
	}
}

// wow64Files places the 32-bit shell DLLs (and Common Controls 6) in C:\w7\wow64.
func wow64Files(p *prefix, assets, ui string) {
	wow64 := filepath.Join(p.Path, "drive_c/w7/wow64")
	for _, name := range append(append([]string{}, native...), "imageres", proxySource) {
		if shellprefix.IsFile(pypath.Join(assets, "syswow64", name+".dll")) {
			renamed := name
			if name == proxySource {
				renamed = proxyName
			}
			p.copy(pypath.Join(assets, "syswow64", name+".dll"), pypath.Join(assets, "syswow64", ui, name+".dll.mui"),
				filepath.Join(wow64, renamed+".dll"))
		}
	}
	// Windows 8's uxtheme.dll under a name that no program asks for: Wine's own
	// reads the colours of immersive windows from it.
	for _, item := range [][2]string{{"colors/uxtheme.dll", "drive_c/w7/native"}, {"colors/wow64/uxtheme.dll", "drive_c/w7/wow64"}} {
		if source := pypath.Join(assets, item[0]); shellprefix.IsFile(source) {
			p.copy(source, "", filepath.Join(p.Path, item[1], "uxcolors.dll"))
		}
	}
	if shellprefix.IsFile(pypath.Join(assets, "sxs/wow64/comctl32.dll")) {
		p.copy(pypath.Join(assets, "sxs/wow64/comctl32.dll"), pypath.Join(assets, "sxs/wow64", ui, "comctl32.dll.mui"),
			filepath.Join(wow64, "comctl32.dll"))
	}
}

func controlsStrings(p *prefix, assets string) {
	ui := uiLanguage(assets)
	if manifest := pypath.Join(assets, "sxs/WindowsShell.Manifest"); shellprefix.IsFile(manifest) {
		p.place(manifest, filepath.Join(p.Path, "drive_c/windows/WindowsShell.Manifest"))
	}
	for _, sf := range [][2]string{{pypath.Join(assets, "sxs", ui, "comctl32.dll.mui"), "drive_c/w7"},
		{pypath.Join(assets, "sxs/wow64", ui, "comctl32.dll.mui"), "drive_c/w7/wow64"}} {
		if shellprefix.IsFile(sf[0]) && shellprefix.IsFile(filepath.Join(p.Path, sf[1], "comctl32.dll")) {
			p.place(sf[0], pypath.Join(p.Path, sf[1], ui, "comctl32.dll.mui"))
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

// folderPictures lets the shell make its pictures of folders again: those from before Wine's PlgBlt
// had their pages upright. The files of no known type had an icon by its number, where the shell
// only knows its own plain page by the position 0.
func folderPictures(p *prefix) {
	markerPath := filepath.Join(p.Path, ".w7-folder-pictures")
	if shellprefix.Exists(markerPath) {
		return
	}
	registry := shellprefix.ReadText(filepath.Join(p.Path, "system.reg"))
	if _, section, ok := strings.Cut(registry, `[Software\\Classes\\Unknown\\DefaultIcon]`); ok {
		section, _, _ = strings.Cut(section, "\n[")
		if strings.Contains(section, `shell32.dll,-1"`) {
			p.regDefault(`HKCR\Unknown\DefaultIcon`, `%SystemRoot%\System32\shell32.dll,0`, "REG_EXPAND_SZ")
		}
	}
	p.stop()
	for _, cache := range []string{"IconCache.db", "Microsoft/Windows/Explorer/thumbcache_*.db"} {
		for _, file := range shellprefix.Glob(p.driveC(), "users/*/AppData/Local/"+cache) {
			shellprefix.Must(os.Remove(file))
		}
	}
	shellprefix.WriteText(markerPath, "1\n")
}

func startPanelDefaults(p *prefix, assets string) {
	markerPath := filepath.Join(p.Path, ".w7-start-panel")
	if shellprefix.Exists(markerPath) {
		return
	}
	options := `Microsoft\Windows\CurrentVersion\Explorer\StartMenu\StartPanel`
	probe := strings.ReplaceAll(`Software\`+options+`\ShowRun`, `\`, `\\`)
	if _, ok := shellprefix.RegistryValues(filepath.Join(p.Path, "system.reg"), probe)["DefaultValue"]; ok {
		shellprefix.WriteText(markerPath, "1\n")
		return
	}
	start := pystr.Lower(`[HKEY_LOCAL_MACHINE\SOFTWARE\` + options + `\`)
	type imp struct {
		regedit  string
		sections []string
	}
	var imports []imp
	for _, nr := range [][2]string{{"registry.reg", "regedit"}, {"registry-wow64.reg", `C:\windows\syswow64\regedit.exe`}} {
		text, ok := tryUTF16(pypath.Join(assets, nr[0]))
		if !ok {
			continue
		}
		var sections []string
		showRun := false
		for _, s := range splitSections(text, false) {
			lower := pystr.Lower(s)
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
	if shellprefix.IsDir(old) && !(shellprefix.IsDir(lowerRes) && sameFile(old, lowerRes)) {
		for _, path := range shellprefix.RGlob(old, "*") {
			if !shellprefix.IsFile(path) {
				continue
			}
			parts := pypath.Parts(shellprefix.Relative(path, old))
			if parts[0] == "Themes" {
				parts[0] = "themes"
			}
			target := filepath.Join(append([]string{windows, "resources"}, parts...)...)
			shellprefix.Must(os.MkdirAll(filepath.Dir(target), 0o777))
			if !shellprefix.Exists(target) {
				shellprefix.Must(os.Rename(path, target))
			}
		}
		shellprefix.Must(os.RemoveAll(old))
	}
	folder := func(path string) string {
		place := windows
		for _, part := range pypath.Parts(path) {
			place = findPart(place, part)
		}
		return place
	}
	for _, st := range [][2]string{{"themes", "resources/themes"}, {"ease-themes", "resources/Ease of Access Themes"},
		{"web/wallpaper", "Web/Wallpaper"}, {"mct", "Globalization/MCT"}} {
		source := pypath.Join(assets, st[0])
		if !shellprefix.IsDir(source) {
			continue
		}
		for _, path := range shellprefix.RGlob(source, "*") {
			if !shellprefix.IsFile(path) {
				continue
			}
			place := folder(pypath.Join(st[1], shellprefix.Relative(path, source)))
			if !shellprefix.Exists(place) {
				shellprefix.Must(os.MkdirAll(filepath.Dir(place), 0o777))
				shellprefix.CopyFile(path, place)
			}
			if pystr.Lower(filepath.Base(path)) == "desktop.ini" {
				dosAttributes(filepath.Dir(place), 0x1)
				dosAttributes(place, 0x2|0x4)
			}
		}
	}
}

func sameFile(a, b string) bool {
	sa, err := os.Stat(a)
	shellprefix.Must(err)
	sb, err := os.Stat(b)
	shellprefix.Must(err)
	return os.SameFile(sa, sb)
}

// dosAttributes adds FLAGS to PATH's DOS attributes as Wine stores them (user.DOSATTRIB).
func dosAttributes(path string, flags int64) {
	old := int64(0)
	if data, err := xattr.Get(path, "user.DOSATTRIB", true); err == nil {
		head := string(data)
		if i := strings.IndexByte(head, 0); i >= 0 {
			head = head[:i]
		}
		if n, err := pyint.Parse(textenc.Latin1([]byte(head)), 16); err == nil {
			old = n
		}
	}
	if old|flags != old {
		_ = xattr.Set(path, "user.DOSATTRIB", []byte(fmt.Sprintf("0x%x", old|flags)), true)
	}
}

func countryTheme(p *prefix, assets string) {
	parts := strings.Split(uiLanguage(assets), "-")
	country := strings.ToUpper(parts[len(parts)-1])
	theme := pypath.Join(assets, "mct", "MCT-"+country, "Theme", country+".theme")
	if !shellprefix.IsFile(theme) {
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
		source, target := pypath.Join(assets, fs[1], "shellstyle.dll"), filepath.Join(p.Path, "drive_c/w7", fs[0], "shellstyle.dll")
		if shellprefix.IsFile(source) && !shellprefix.IsFile(target) {
			p.copy(source, pypath.Join(assets, fs[1], ui, "shellstyle.dll.mui"), target)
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
			if !shellprefix.Exists(target) && shellprefix.IsFile(pypath.Join(assets, fs[1], name+".dll")) {
				p.copy(pypath.Join(assets, fs[1], name+".dll"), pypath.Join(assets, fs[1], ui, name+".dll.mui"), target)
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
	{systemFolder, "", `@%SystemRoot%\system32\shell32.dll,-21788`},
}

// systemFolder: Windows 8 and later have it, "Windows System" in the list of
// all apps, where it is one with the user's own.
const systemFolder = "System Tools"

// englishFolders moves the Start menu items of the Japanese folders that
// earlier versions made into programFolders and gives those their
// desktop.ini name.
func englishFolders(p *prefix) {
	programs := filepath.Join(p.Path, "drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs")
	if !shellprefix.IsDir(programs) {
		return
	}
	var marks []string
	for _, f := range programFolders {
		folder := filepath.Join(programs, filepath.FromSlash(strings.ReplaceAll(f[0], `\`, "/")))
		if f[0] == systemFolder && !shellprefix.IsDir(folder) {
			continue
		}
		if f[1] != "" {
			mergeFolder(filepath.Join(filepath.Dir(folder), f[1]), folder)
		}
		shellprefix.Must(os.MkdirAll(folder, 0o777))
		ini := filepath.Join(folder, "desktop.ini")
		text := ""
		if shellprefix.IsFile(ini) {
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
	if !shellprefix.IsDir(old) {
		return
	}
	if !shellprefix.Exists(new) {
		shellprefix.Must(os.Rename(old, new))
		return
	}
	for _, entry := range shellprefix.IterDir(old) {
		target := filepath.Join(new, filepath.Base(entry))
		switch {
		case pystr.Lower(filepath.Base(entry)) == "desktop.ini" && shellprefix.IsFile(target):
			mergeNames(entry, target)
		case !shellprefix.Exists(target):
			shellprefix.Must(os.Rename(entry, target))
		case shellprefix.IsDir(entry) && shellprefix.IsDir(target):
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
// %WINDOWS_COPYRIGHT%).
var appDefaults = map[string][][3]string{"cmd.exe": {{"", "Version", "win7"}, {`\DllOverrides`, "winbrand", "native"}}}

// Windows 7's GM collection and the synth driver.
var midiDrivers = [][3]string{{"swsynth64.dll", `C:\w7\bin\swsynth.dll`, "/reg:64"},
	{"swsynth.dll", `C:\w7\bin\wow64\swsynth.dll`, "/reg:32"}}

const midiName = "GS Wavetable SW Synth"

// cPath is the prefix's file for the Windows path PATH (C:\...), its folders matched without regard to case.
func cPath(p *prefix, path string) string {
	target := p.driveC()
	rest := string([]rune(path)[min(3, len([]rune(path))):])
	for _, part := range strings.Split(rest, `\`) {
		if shellprefix.IsDir(target) {
			lower := pystr.Lower(part)
			found := ""
			for _, e := range shellprefix.IterDir(target) {
				if pystr.Lower(filepath.Base(e)) == lower {
					found = e
					break
				}
			}
			if found != "" {
				target = found
			} else {
				target = pypath.Join(target, part)
			}
		} else {
			target = pypath.Join(target, part)
		}
	}
	return target
}

func appInfos(assets string) []string {
	return shellprefix.Glob(pypath.Join(assets, "apps"), "*.json")
}

var notepadFont = regexp.MustCompile(`(?m)^\[Software\\\\Microsoft\\\\Notepad\][^\[]*?^"lfFaceName"="System"`)

// notepadDefaults forgets the settings that Wine's Notepad left, whose font
// is System, for Windows' own Notepad. A font the user chose stays.
func notepadDefaults(p *prefix) {
	if user := filepath.Join(p.Path, "user.reg"); shellprefix.IsFile(user) && notepadFont.Match(readFile(user)) {
		p.Try("reg", "delete", `HKCU\Software\Microsoft\Notepad`, "/f")
	}
}

func apps(p *prefix, assets string) {
	if shellprefix.IsDir(pypath.Join(assets, "apps")) {
		for _, info := range appInfos(assets) {
			group := stem(info)
			data := loadObject(info)
			var overrides, programs []string
			files, ok := item(data, "files").([]any)
			if !ok {
				panic(fmt.Errorf("TypeError: files is not a list"))
			}
			for _, f := range files {
				it := asObject(f)
				file := str(it, "target")
				if own := userPrograms[1]; strings.HasPrefix(file, own+`\`) {
					file = commonPrograms + file[len(own):]
				}
				target := cPath(p, file)
				name := pystr.Lower(pypath.Name(target))
				if strings.HasSuffix(name, ".exe") {
					programs = append(programs, name)
					for _, arch := range []string{"x86_64", "i386"} {
						if shellprefix.IsFile(filepath.Join(p.WineRoot(), "lib/wine", arch+"-windows", name)) {
							overrides = append(overrides, name)
							break
						}
					}
				}
				p.place(pypath.Join(assets, str(it, "source")), target)
			}
			markerPath := filepath.Join(p.Path, ".w7-apps-"+group)
			texts := []string{pypath.Join(assets, "registry-apps-"+group+".reg"), pypath.Join(assets, "registry-apps-"+group+"-wow64.reg")}
			var all []byte
			for _, t := range texts {
				if shellprefix.IsFile(t) {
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
			if shellprefix.IsFile(markerPath) {
				if f := pystr.Fields(shellprefix.ReadText(markerPath)); len(f) > 0 && f[0] == digest {
					continue
				}
			}
			fmt.Printf("Installing %s's %s\n", product, group)
			// Explorer keeps the icons of programs that have changed since
			for _, cache := range shellprefix.Glob(p.driveC(), "users/*/AppData/Local/IconCache.db") {
				shellprefix.Must(os.Remove(cache))
			}
			func() {
				defer p.stop()
				for i, regedit := range []string{"regedit", `C:\windows\syswow64\regedit.exe`} {
					if shellprefix.IsFile(texts[i]) {
						p.timed(600, regedit, "/s", windowsPath(texts[i]))
					}
				}
				for _, name := range appOverrides[group] {
					p.reg(`HKCU\Software\Wine\DllOverrides`, name, "native,builtin")
				}
				for _, name := range sorted {
					if name == "notepad.exe" {
						notepadDefaults(p)
					}
					value := "native"
					if name == "taskmgr.exe" {
						value = "native,builtin" // syswow64 keeps Wine's: only the 64-bit one lists every program
					}
					p.reg(`HKCU\Software\Wine\DllOverrides`, name, value)
				}
				for _, name := range defaulted {
					for _, d := range appDefaults[name] {
						p.reg(`HKCU\Software\Wine\AppDefaults\`+name+d[0], d[1], d[2])
					}
				}
				if !shellprefix.IsFile(markerPath) {
					shortcuts, ok := item(data, "shortcuts").([]any)
					if !ok {
						panic(fmt.Errorf("TypeError: shortcuts is not a list"))
					}
					links(p, shortcuts)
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
	list, ok := item(loadObject(info), "shortcuts").([]any)
	if !ok {
		panic(fmt.Errorf("TypeError: shortcuts is not a list"))
	}
	return list
}

func newLinks(p *prefix, assets string) {
	listed := filepath.Join(p.Path, ".w7-apps-links")
	var shortcuts []any
	if shellprefix.IsDir(pypath.Join(assets, "apps")) {
		for _, info := range appInfos(assets) {
			for _, it := range shortcutsOf(info) {
				if _, ok := linkPath(p, asObject(it)); ok {
					shortcuts = append(shortcuts, it)
				}
			}
		}
	}
	made := map[string]bool{}
	if shellprefix.IsFile(listed) {
		for _, line := range pystr.SplitLines(shellprefix.ReadText(listed)) {
			made[line] = true
		}
	} else {
		for _, it := range shortcuts {
			link, _ := linkPath(p, asObject(it))
			if shellprefix.Exists(cPath(p, link)) {
				made[link] = true
			}
		}
	}
	var missing []any
	for _, it := range shortcuts {
		link, _ := linkPath(p, asObject(it))
		if !made[link] && shellprefix.IsFile(filepath.Join(p.Path, ".w7-apps-"+groupOf(assets, it))) {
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
		link, _ := linkPath(p, asObject(it))
		b.WriteString(link + "\n")
	}
	shellprefix.WriteText(listed, b.String())
}

// groupOf is the group of apps whose components have the Start menu item ITEM ("None" if none).
func groupOf(assets string, it any) string {
	for _, info := range appInfos(assets) {
		for _, other := range shortcutsOf(info) {
			if equal(it, other) {
				return stem(info)
			}
		}
	}
	return "None"
}

func eudc(p *prefix) {
	if !shellprefix.IsFile(filepath.Join(p.system(), "eudcedit.exe")) {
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

// commonPrograms is the Start menu that gets every item, also those that Windows
// puts into a new user's own (userPrograms; the second is Windows 10's).
const commonPrograms = `C:\ProgramData\Microsoft\Windows\Start Menu\Programs`

var userPrograms = []string{`C:\users\Default\AppData\Roaming\Microsoft\Windows\Start Menu\Programs`,
	`%USERPROFILE%\AppData\Roaming\Microsoft\Windows\Start Menu\Programs`}

// linkPath is the Windows path of the Start menu item IT, in Windows 7's folders (programFolders); false for none.
func linkPath(p *prefix, it *pyjson.Object) (string, bool) {
	folder := strings.TrimRight(str(it, "destinationPath"), `\`)
	for _, root := range append([]string{commonPrograms}, userPrograms...) {
		if strings.HasPrefix(pystr.Lower(folder), pystr.Lower(root)+`\`) {
			runes := []rune(folder)
			sub := string(runes[min(len([]rune(root))+1, len(runes)):])
			return commonPrograms + `\` + sub + `\` + str(it, "destinationName"), true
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
		it := asObject(s)
		link, ok := linkPath(p, it)
		if !ok {
			continue
		}
		folder := link[:strings.LastIndex(link, `\`)]
		target, arguments := str(it, "targetPath"), str(it, "arguments")
		icon := str(it, "iconPath")
		// Windows Explorer's item opens the shell itself, so that its
		// windows group under the item's taskbar pin as on Windows 7
		// (C:\windows\explorer.exe is Wine's).
		if pystr.Lower(target) == `c:\windows\explorer.exe` {
			target = shellPath
			if strings.HasPrefix(pystr.Lower(icon), `c:\windows\explorer.exe`) {
				icon = shellPath + icon[len(`c:\windows\explorer.exe`):]
			}
		}
		if strings.HasPrefix(pystr.Lower(target), "shell:") {
			target = icon
			if i := strings.LastIndex(icon, ","); i >= 0 {
				target = icon[:i]
			}
		}
		if i := strings.LastIndex(icon, ","); i >= 0 {
			file, index := icon[:i], icon[i+1:]
			if file != "" && isDigit(strings.TrimLeft(index, "-")) {
				icon = file + "|" + index
			}
		}
		directory := ""
		if i := strings.LastIndex(target, `\`); i >= 0 {
			directory = target[:i]
		}
		description := ""
		if t, ok := it.Get("text"); ok && truthy(t) {
			description = asString(t)
		} else if d := str(it, "description"); !strings.HasPrefix(d, "@") {
			description = d
		}
		lines = append(lines, strings.Join([]string{link, target, arguments, directory, icon, description}, "\t"))
		if n, ok := it.Get("name"); ok && truthy(n) {
			if _, ok := names[folder]; !ok {
				folders = append(folders, folder)
			}
			destName := str(it, "destinationName")
			list := names[folder]
			replaced := false
			for i := range list {
				if list[i].name == destName {
					list[i].value = asString(n)
					replaced = true
				}
			}
			if !replaced {
				list = append(list, entry{destName, asString(n)})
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
		p.Wine, pypath.Join(winerun.Root(), ".local/bridge/linux-links.exe"))
	shellprefix.Must(err)
	for _, line := range pystr.SplitLines(textenc.Universal(shellprefix.StrictUTF8(out))) {
		if strings.HasPrefix(line, "fail ") {
			fmt.Println("* Start menu item not made:", line[5:])
		}
	}
	for _, folder := range folders {
		path := cPath(p, folder)
		ini := filepath.Join(path, "desktop.ini")
		text := ""
		if shellprefix.IsFile(ini) {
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
		if !shellprefix.IsDir(path) {
			continue
		}
		shellprefix.Must(textenc.WriteUTF16(ini, text))
		p.markSystem(shellprefix.WindowsC(path, p.driveC()))
	}
}

func midi(p *prefix, assets string) {
	gm := pypath.Join(assets, "midi/gm.dls")
	if !shellprefix.IsFile(gm) {
		return
	}
	for _, system := range []string{"system32", "syswow64"} {
		p.place(gm, filepath.Join(p.Path, "drive_c/windows", system, "drivers/gm.dls"))
	}
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	var missing []string
	for _, d := range midiDrivers {
		if !shellprefix.IsFile(filepath.Join(bridge, d[0])) {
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
	if shellprefix.IsFile(markerPath) {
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
	// Windows 8's Explorer is the shell only if this names its own module,
	// which Wine's module alias calls explorer.exe.
	shell := "w7-explorer.exe"
	if shellVersion == "8" {
		shell = "explorer.exe"
	}
	for _, view := range []string{"/reg:32", "/reg:64"} {
		p.Run("reg", "add", `HKLM\Software\Microsoft\Windows NT\CurrentVersion\Winlogon`, "/v", "Shell",
			"/d", shell, "/f", view)
	}
	p.reg(`HKCU\Control Panel\Desktop`, "FontSmoothing", "2")
	p.regDword(`HKCU\Control Panel\Desktop`, "FontSmoothingType", 2)
	p.regDword(`HKCU\Control Panel\Desktop`, "LogPixels", 96)
	effects(p)
	// Windows 7's Start menu shows the Documents library. Vista's, and This PC
	// of Windows 8.1 and 10, show the folder itself, and would call a drive's
	// root by the drive's name: there Documents stays the user's own folder.
	if !ownDocuments() {
		for _, suffix := range []string{"Shell Folders", "User Shell Folders"} {
			p.reg(`HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`+suffix, "Personal", `H:\`)
		}
	}
}

func ownDocuments() bool {
	return shellVersion == "vista" || windowsVersion == "win81" || windowsVersion == "win10"
}

// documents makes Documents the user's own folder again (ownDocuments), once.
func documents(p *prefix, user string) {
	const key = `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\`
	if shellprefix.RegistryValues(filepath.Join(p.Path, "user.reg"),
		`Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders`)["Personal"] != `"H:\\"` {
		return
	}
	p.reg(key+"Shell Folders", "Personal", `C:\users\`+user+`\Documents`)
	p.Run("reg", "add", key+"User Shell Folders", "/v", "Personal", "/t", "REG_EXPAND_SZ", "/d", `%USERPROFILE%\Documents`, "/f")
}

// Windows Classic's font (classic.theme's Metrics).
var classicFonts = map[string]struct {
	face   string
	height int
}{"ja": {"MS UI Gothic", -12}, "en": {"Tahoma", -11}}

func themeEnvironment(p *prefix) []string {
	return winerun.Env(p.Env, "WIN4WINE_EXTERNAL_SHELL=1", "WIN4WINE_SHELL=win7", "WIN4WINE_SHELL_VERSION="+shellVersion)
}

// visualStyle applies aero.msstyles with its colors, sizes and fonts.
func visualStyle(p *prefix) {
	env := themeEnvironment(p)
	bridge := pypath.Join(winerun.Root(), ".local/bridge")
	p.Call(shellprefix.Call{Env: env}, filepath.Join(bridge, "theme-settings.exe"), "msstyles",
		`C:\windows\Resources\Themes\Aero\aero.msstyles`, "NormalColor", "NormalSize")
	p.wait()
	p.Call(shellprefix.Call{Env: env}, filepath.Join(bridge, "theme-fonts.exe"))
}

// appearance applies Windows 7's theme (aero; its visual style with glass), Windows
// 7 Basic (the same without) or Windows Classic. Personalization changes it later.
func appearance(p *prefix) {
	env := themeEnvironment(p)
	visualStyle(p)
	// The theme file the user has: without CurrentTheme, Windows 7's first logon
	// applies InstallTheme, which the default hive gives as classic.theme (Windows
	// setup sets aero.theme): a new Windows 7 Basic prefix came up as Windows
	// Classic after its first logon.
	themeFile := `%SystemRoot%\resources\themes\aero.theme`
	switch {
	case p.theme == "classic":
		themeFile = classicTheme
	case p.theme == "basic" && shellVersion != "vista":
		themeFile = basicTheme
	}
	// Whether the session starts with glass, as themeui.dll keeps it
	if len(themes) > 1 {
		composition := int64(0)
		if p.theme == "aero" {
			composition = 1
		}
		p.regDword(`HKCU\Software\Microsoft\Windows\DWM`, "Composition", composition)
	}
	themes := `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes`
	p.regKind(themes, "InstallTheme", themeFile, "REG_EXPAND_SZ")
	p.reg(themes, "CurrentTheme", strings.Replace(themeFile, `%SystemRoot%`, `C:\windows`, 1))
	p.userTheme()
	p.windowColor()
	if shellVersion == "vista" {
		// Vista's first logon runs this component's setup, which finds no
		// theme service in Wine and applies Windows Classic: done already.
		done := `HKCU\Software\Microsoft\Active Setup\Installed Components\{2C7339CF-2B09-4501-B3F3-F3508C9228ED}`
		p.reg(done, "Version", "1,1,1,9")
		p.reg(done, "Locale", strings.ToUpper(p.Lang))
	}
	fonts := `HKCU\Software\Wine\Fonts`
	if p.theme == "classic" {
		p.wait()
		f, ok := classicFonts[p.Lang]
		if !ok {
			panic(fmt.Errorf("KeyError: %s", pystr.Repr(p.Lang)))
		}
		p.Call(shellprefix.Call{Env: env}, pypath.Join(winerun.Root(), ".local/bridge/theme-settings.exe"), "win7-classic", f.face, strconv.Itoa(f.height))
		p.reg(fonts, "AntialiasFakeBoldOrItalic", "N")
	} else {
		p.Try("reg", "delete", fonts, "/v", "AntialiasFakeBoldOrItalic", "/f")
	}
}
